package com.signspeak.app.hardware

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.telephony.SmsManager
import androidx.core.content.ContextCompat

/**
 * Offline-capable satellite GPS + direct multipart cellular SMS SOS helper.
 */
object EmergencyHelper {

    data class GpsSnapshot(
        val hasFix: Boolean,
        val latitude: Double = 0.0,
        val longitude: Double = 0.0,
        val accuracyM: Float = -1f,
        val isStale: Boolean = false
    )

    @SuppressLint("MissingPermission")
    fun resolveQuickLocation(context: Context, onReady: (GpsSnapshot) -> Unit) {
        val hasFine = ContextCompat.checkSelfPermission(
            context, Manifest.permission.ACCESS_FINE_LOCATION
        ) == PackageManager.PERMISSION_GRANTED
        val hasCoarse = ContextCompat.checkSelfPermission(
            context, Manifest.permission.ACCESS_COARSE_LOCATION
        ) == PackageManager.PERMISSION_GRANTED

        if (!hasFine && !hasCoarse) {
            onReady(GpsSnapshot(hasFix = false))
            return
        }

        val lm = context.getSystemService(LocationManager::class.java)
        if (lm == null) {
            onReady(GpsSnapshot(hasFix = false))
            return
        }

        val lastGps = runCatching { lm.getLastKnownLocation(LocationManager.GPS_PROVIDER) }.getOrNull()
        val lastNet = runCatching { lm.getLastKnownLocation(LocationManager.NETWORK_PROVIDER) }.getOrNull()
        val bestLast = pickNewer(lastGps, lastNet)

        if (bestLast != null && System.currentTimeMillis() - bestLast.time <= 90_000L) {
            onReady(GpsSnapshot(true, bestLast.latitude, bestLast.longitude, bestLast.accuracy, false))
            return
        }

        val provider = when {
            hasFine && lm.isProviderEnabled(LocationManager.GPS_PROVIDER) -> LocationManager.GPS_PROVIDER
            lm.isProviderEnabled(LocationManager.NETWORK_PROVIDER) -> LocationManager.NETWORK_PROVIDER
            else -> null
        }

        if (provider == null) {
            if (bestLast != null) {
                onReady(GpsSnapshot(true, bestLast.latitude, bestLast.longitude, bestLast.accuracy, true))
            } else {
                onReady(GpsSnapshot(hasFix = false))
            }
            return
        }

        val handler = Handler(Looper.getMainLooper())
        var delivered = false
        val listener = object : LocationListener {
            override fun onLocationChanged(loc: Location) {
                if (delivered) return
                delivered = true
                runCatching { lm.removeUpdates(this) }
                onReady(GpsSnapshot(true, loc.latitude, loc.longitude, loc.accuracy, false))
            }

            @Deprecated("Deprecated in Android SDK 29")
            override fun onStatusChanged(p: String?, s: Int, b: Bundle?) {}
        }

        runCatching {
            lm.requestLocationUpdates(provider, 0L, 0f, listener, Looper.getMainLooper())
        }.onFailure {
            delivered = true
            if (bestLast != null) {
                onReady(GpsSnapshot(true, bestLast.latitude, bestLast.longitude, bestLast.accuracy, true))
            } else {
                onReady(GpsSnapshot(hasFix = false))
            }
            return
        }

        // Strict 2.2s guard so an indoor missing GPS fix never delays the emergency SMS.
        handler.postDelayed({
            if (!delivered) {
                delivered = true
                runCatching { lm.removeUpdates(listener) }
                if (bestLast != null) {
                    onReady(GpsSnapshot(true, bestLast.latitude, bestLast.longitude, bestLast.accuracy, true))
                } else {
                    onReady(GpsSnapshot(hasFix = false))
                }
            }
        }, 2200L)
    }

    fun sendDirectMultipartSms(
        context: Context,
        phone: String,
        body: String,
        onStatus: (sentOk: Boolean, message: String) -> Unit
    ) {
        val granted = ContextCompat.checkSelfPermission(
            context, Manifest.permission.SEND_SMS
        ) == PackageManager.PERMISSION_GRANTED
        if (!granted) {
            onStatus(false, "SMS permission denied — tap Send SMS manually below.")
            return
        }

        val action = "com.signspeak.app.SMS_SENT_${System.currentTimeMillis()}"
        val receiver = object : BroadcastReceiver() {
            override fun onReceive(ctx: Context?, intent: Intent?) {
                runCatching { context.applicationContext.unregisterReceiver(this) }
                if (resultCode == Activity.RESULT_OK) {
                    onStatus(true, "SOS SMS delivered to guardian over cellular network.")
                } else {
                    onStatus(false, "Cellular SMS failed (code $resultCode) — check SIM signal or tap Send SMS.")
                }
            }
        }

        val filter = IntentFilter(action)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            context.applicationContext.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED)
        } else {
            @Suppress("DEPRECATION")
            context.applicationContext.registerReceiver(receiver, filter)
        }

        val piFlags = PendingIntent.FLAG_UPDATE_CURRENT or
            (if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) PendingIntent.FLAG_IMMUTABLE else 0)
        val sentPi = PendingIntent.getBroadcast(context, 0, Intent(action), piFlags)

        runCatching {
            val smsManager: SmsManager = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                context.getSystemService(SmsManager::class.java)
            } else {
                @Suppress("DEPRECATION")
                SmsManager.getDefault()
            }
            val parts = smsManager.divideMessage(body)
            val sentList = ArrayList<PendingIntent>(parts.size).apply {
                for (i in parts.indices) add(sentPi)
            }
            smsManager.sendMultipartTextMessage(phone, null, parts, sentList, null)
        }.onFailure { err ->
            runCatching { context.applicationContext.unregisterReceiver(receiver) }
            onStatus(false, "Direct SMS error: ${err.message ?: "no active SIM"}")
        }
    }

    fun openSmsComposer(context: Context, phone: String, body: String) {
        val intent = Intent(Intent.ACTION_SENDTO, Uri.parse("smsto:${Uri.encode(phone)}")).apply {
            putExtra("sms_body", body)
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        }
        runCatching { context.startActivity(intent) }
    }

    fun openDialer(context: Context, phone: String) {
        val intent = Intent(Intent.ACTION_DIAL, Uri.parse("tel:$phone")).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        }
        runCatching { context.startActivity(intent) }
    }

    private fun pickNewer(a: Location?, b: Location?): Location? {
        if (a == null) return b
        if (b == null) return a
        return if (a.time >= b.time) a else b
    }
}
