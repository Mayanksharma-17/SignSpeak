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
import android.telephony.SubscriptionManager
import androidx.core.content.ContextCompat
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger

/**
 * Offline-capable satellite/network GPS + direct multipart cellular SMS SOS helper.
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

        if (bestLast != null && System.currentTimeMillis() - bestLast.time <= 60_000L) {
            onReady(GpsSnapshot(true, bestLast.latitude, bestLast.longitude, bestLast.accuracy, false))
            return
        }

        val providers = mutableListOf<String>()
        if (hasFine && runCatching { lm.isProviderEnabled(LocationManager.GPS_PROVIDER) }.getOrDefault(false)) {
            providers.add(LocationManager.GPS_PROVIDER)
        }
        if (runCatching { lm.isProviderEnabled(LocationManager.NETWORK_PROVIDER) }.getOrDefault(false)) {
            providers.add(LocationManager.NETWORK_PROVIDER)
        }

        if (providers.isEmpty()) {
            if (bestLast != null) {
                onReady(GpsSnapshot(true, bestLast.latitude, bestLast.longitude, bestLast.accuracy, true))
            } else {
                onReady(GpsSnapshot(hasFix = false))
            }
            return
        }

        val handler = Handler(Looper.getMainLooper())
        var delivered = false
        var bestLive: Location? = null
        val listeners = mutableListOf<LocationListener>()

        fun finish(loc: Location?, stale: Boolean) {
            if (delivered) return
            delivered = true
            for (l in listeners) {
                runCatching { lm.removeUpdates(l) }
            }
            if (loc != null) {
                onReady(GpsSnapshot(true, loc.latitude, loc.longitude, loc.accuracy, stale))
            } else {
                onReady(GpsSnapshot(hasFix = false))
            }
        }

        for (prov in providers) {
            val listener = object : LocationListener {
                override fun onLocationChanged(loc: Location) {
                    if (delivered) return
                    if (prov == LocationManager.GPS_PROVIDER) {
                        finish(loc, false)
                    } else {
                        bestLive = pickNewer(bestLive, loc)
                    }
                }

                @Deprecated("Deprecated in Android SDK 29")
                override fun onStatusChanged(p: String?, s: Int, b: Bundle?) {}
            }
            val ok = runCatching {
                lm.requestLocationUpdates(prov, 0L, 0f, listener, Looper.getMainLooper())
            }.isSuccess
            if (ok) listeners.add(listener)
        }

        if (listeners.isEmpty()) {
            finish(bestLast, bestLast != null)
            return
        }

        // Strict 2.5s guard so an indoor missing GPS fix never stalls the emergency SMS.
        handler.postDelayed({
            if (bestLive != null) {
                finish(bestLive, false)
            } else {
                finish(bestLast, bestLast != null)
            }
        }, 2500L)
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
            onStatus(false, "SMS permission denied — allow SMS permission in Settings or tap Open SMS App.")
            return
        }

        val appCtx = context.applicationContext
        val smsManager = runCatching { resolveSmsManager(appCtx) }.getOrElse { err ->
            onStatus(false, "Direct SMS unavailable: ${err.message ?: "no active SIM"}")
            return
        }

        val parts = safeDivideMessage(smsManager, body)
        if (parts.isEmpty()) {
            onStatus(false, "SMS body is empty.")
            return
        }

        val action = "com.signspeak.app.SMS_SENT_${System.currentTimeMillis()}"
        val remaining = AtomicInteger(parts.size)
        val anyFailed = AtomicBoolean(false)
        val firstErrCode = AtomicInteger(0)
        val finished = AtomicBoolean(false)
        val handler = Handler(Looper.getMainLooper())

        lateinit var receiver: BroadcastReceiver
        fun cleanupAndReport(ok: Boolean, msg: String) {
            if (!finished.compareAndSet(false, true)) return
            runCatching { appCtx.unregisterReceiver(receiver) }
            onStatus(ok, msg)
        }

        receiver = object : BroadcastReceiver() {
            override fun onReceive(ctx: Context?, intent: Intent?) {
                if (resultCode != Activity.RESULT_OK) {
                    if (anyFailed.compareAndSet(false, true)) {
                        firstErrCode.set(resultCode)
                    }
                }
                if (remaining.decrementAndGet() <= 0) {
                    if (!anyFailed.get()) {
                        cleanupAndReport(true, "SOS SMS sent directly over cellular network (${parts.size} part${if (parts.size == 1) "" else "s"}).")
                    } else {
                        cleanupAndReport(false, "Cellular SMS failed (code ${firstErrCode.get()}) — check SIM signal or tap Open SMS App.")
                    }
                }
            }
        }

        val filter = IntentFilter(action)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            appCtx.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED)
        } else {
            @Suppress("DEPRECATION")
            appCtx.registerReceiver(receiver, filter)
        }

        val baseReq = (System.currentTimeMillis() and 0x0FFF_FFFFL).toInt()
        val piFlags = PendingIntent.FLAG_UPDATE_CURRENT or
            (if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) PendingIntent.FLAG_IMMUTABLE else 0)

        handler.postDelayed({
            if (!finished.get()) {
                cleanupAndReport(
                    !anyFailed.get(),
                    if (!anyFailed.get()) {
                        "SOS SMS handed to cellular carrier (waiting for network ack)."
                    } else {
                        "Cellular SMS failed (code ${firstErrCode.get()}) — tap Open SMS App."
                    }
                )
            }
        }, 15_000L)

        runCatching {
            if (parts.size == 1) {
                val sentPi = PendingIntent.getBroadcast(appCtx, baseReq, Intent(action), piFlags)
                smsManager.sendTextMessage(phone, null, parts[0], sentPi, null)
            } else {
                val sentList = ArrayList<PendingIntent>(parts.size).apply {
                    for (i in parts.indices) {
                        add(PendingIntent.getBroadcast(appCtx, baseReq + i, Intent(action), piFlags))
                    }
                }
                smsManager.sendMultipartTextMessage(phone, null, parts, sentList, null)
            }
        }.onFailure { err ->
            val msg = err.message.orEmpty()
            val friendly = if (msg.contains("getGroupIdLevel1", ignoreCase = true)) {
                "SMS blocked by Android (getGroupIdLevel1) — allow Phone permission or tap Open SMS App."
            } else {
                "Direct SMS error: ${msg.ifBlank { "no active SIM" }}"
            }
            cleanupAndReport(false, friendly)
        }
    }

    @SuppressLint("MissingPermission")
    private fun resolveSmsManager(context: Context): SmsManager {
        val subId = runCatching {
            val defaultSub = SubscriptionManager.getDefaultSmsSubscriptionId()
            if (SubscriptionManager.isValidSubscriptionId(defaultSub)) {
                defaultSub
            } else {
                val hasPhoneState = ContextCompat.checkSelfPermission(
                    context, Manifest.permission.READ_PHONE_STATE
                ) == PackageManager.PERMISSION_GRANTED
                if (hasPhoneState) {
                    val sm = context.getSystemService(SubscriptionManager::class.java)
                    sm?.activeSubscriptionInfoList?.firstOrNull()?.subscriptionId
                        ?: SubscriptionManager.INVALID_SUBSCRIPTION_ID
                } else {
                    SubscriptionManager.INVALID_SUBSCRIPTION_ID
                }
            }
        }.getOrDefault(SubscriptionManager.INVALID_SUBSCRIPTION_ID)

        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val base = context.getSystemService(SmsManager::class.java)
            if (SubscriptionManager.isValidSubscriptionId(subId)) {
                base.createForSubscriptionId(subId)
            } else {
                base
            }
        } else {
            @Suppress("DEPRECATION")
            if (SubscriptionManager.isValidSubscriptionId(subId)) {
                SmsManager.getSmsManagerForSubscriptionId(subId)
            } else {
                SmsManager.getDefault()
            }
        }
    }

    /**
     * Uses SmsManager.divideMessage when allowed, falling back to safe GSM/UCS-2 splitting
     * if Android 12–16 throws SecurityException (e.g., getGroupIdLevel1) without READ_PHONE_STATE.
     */
    private fun safeDivideMessage(smsManager: SmsManager, body: String): ArrayList<String> {
        val divided = runCatching { smsManager.divideMessage(body) }.getOrNull()
        if (!divided.isNullOrEmpty()) return divided
        return splitSmsFallback(body)
    }

    private fun splitSmsFallback(text: String): ArrayList<String> {
        val out = ArrayList<String>()
        if (text.isEmpty()) return out

        val isAsciiOnly = text.all { it.code <= 0x7E }
        val singleLimit = if (isAsciiOnly) 160 else 70
        val multiLimit = if (isAsciiOnly) 153 else 67

        if (text.length <= singleLimit) {
            out.add(text)
            return out
        }

        var idx = 0
        while (idx < text.length) {
            var end = minOf(idx + multiLimit, text.length)
            if (end < text.length && Character.isHighSurrogate(text[end - 1])) {
                end -= 1
            }
            if (end <= idx) end = minOf(idx + 1, text.length)
            out.add(text.substring(idx, end))
            idx = end
        }
        return out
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
