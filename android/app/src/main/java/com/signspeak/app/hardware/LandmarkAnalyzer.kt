package com.signspeak.app.hardware

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Matrix
import android.os.SystemClock
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.ImageProxy
import com.google.mediapipe.framework.image.BitmapImageBuilder
import com.google.mediapipe.tasks.core.BaseOptions
import com.google.mediapipe.tasks.core.Delegate
import com.google.mediapipe.tasks.vision.core.RunningMode
import com.google.mediapipe.tasks.vision.handlandmarker.HandLandmarker
import com.signspeak.app.nativebridge.SignSpeakBridge
import org.json.JSONArray
import org.json.JSONObject

/**
 * Throttled CameraX analyzer running offline MediaPipe HandLandmarker (2 hands x 21 points)
 * from models/hand_landmarker.task and streaming coordinates to C++20 LstmClassifier.
 */
class LandmarkAnalyzer(
    context: Context,
    private val isFrontCamera: () -> Boolean,
    private val shouldMirrorSelfie: () -> Boolean,
    private val sessionToken: () -> String,
    private val onPrediction: (JSONObject) -> Unit,
    private val onError: (String) -> Unit
) : ImageAnalysis.Analyzer {

    private var handLandmarker: HandLandmarker? = null
    private var lastProcessMs = 0L

    @Volatile
    var paused: Boolean = false

    init {
        runCatching {
            val baseOpts = BaseOptions.builder()
                .setModelAssetPath("models/hand_landmarker.task")
                .setDelegate(Delegate.CPU)
                .build()
            val handOpts = HandLandmarker.HandLandmarkerOptions.builder()
                .setBaseOptions(baseOpts)
                .setNumHands(2)
                .setMinHandDetectionConfidence(0.45f)
                .setMinHandPresenceConfidence(0.45f)
                .setMinTrackingConfidence(0.45f)
                .setRunningMode(RunningMode.IMAGE)
                .build()
            handLandmarker = HandLandmarker.createFromOptions(context, handOpts)
        }.onFailure { err ->
            onError("Hand model warning (camera still active): ${err.message}")
        }
    }

    override fun analyze(imageProxy: ImageProxy) {
        try {
            val token = sessionToken()
            val hl = handLandmarker
            val now = SystemClock.uptimeMillis()
            if (paused || token.isBlank() || hl == null || now - lastProcessMs < 100L) {
                return
            }
            lastProcessMs = now

            val rawBmp = imageProxy.toBitmap()
            val rot = imageProxy.imageInfo.rotationDegrees.toFloat()
            val scaled = rotateAndScale(rawBmp, rot, 360)
            if (scaled !== rawBmp) rawBmp.recycle()

            val imgW = scaled.width.toDouble()
            val imgH = scaled.height.toDouble()
            val mpImage = BitmapImageBuilder(scaled).build()
            val handRes = hl.detect(mpImage)
            scaled.recycle()

            val hLandmarks = handRes.landmarks()
            if (hLandmarks.isEmpty()) {
                val res = SignSpeakBridge.call("predict_landmarks") {
                    put("token", token)
                    put("timestamp_ms", System.currentTimeMillis())
                    put("image_width", imgW)
                    put("image_height", imgH)
                    put("swap_hands", isFrontCamera() && shouldMirrorSelfie())
                }
                if (res.optBoolean("ok", false)) onPrediction(res)
                return
            }

            fun toJsonPts(list: List<com.google.mediapipe.tasks.components.containers.NormalizedLandmark>): JSONArray {
                val pts = JSONArray()
                for (pt in list) {
                    pts.put(JSONArray().put(pt.x().toDouble()).put(pt.y().toDouble()).put(pt.z().toDouble()))
                }
                return pts
            }

            val leftPts = toJsonPts(hLandmarks[0])
            val rightPts = if (hLandmarks.size > 1) toJsonPts(hLandmarks[1]) else JSONObject.NULL

            val res = SignSpeakBridge.call("predict_landmarks") {
                put("token", token)
                put("timestamp_ms", System.currentTimeMillis())
                put("image_width", imgW)
                put("image_height", imgH)
                put("swap_hands", isFrontCamera() && shouldMirrorSelfie())
                put("left_hand", leftPts)
                put("right_hand", rightPts)
            }
            if (res.optBoolean("ok", false)) {
                onPrediction(res)
            }
        } catch (_: Throwable) {
            // Keep camera feed alive if a transient MediaPipe frame drops.
        } finally {
            imageProxy.close()
        }
    }

    private fun rotateAndScale(src: Bitmap, degrees: Float, maxEdge: Int): Bitmap {
        val m = Matrix()
        val curMax = maxOf(src.width, src.height).coerceAtLeast(1)
        val scale = if (curMax > maxEdge) maxEdge.toFloat() / curMax else 1f
        if (scale < 1f) m.postScale(scale, scale)
        if (degrees != 0f) m.postRotate(degrees)
        return if (degrees == 0f && scale >= 1f) src else {
            Bitmap.createBitmap(src, 0, 0, src.width, src.height, m, false)
        }
    }

    fun close() {
        runCatching { handLandmarker?.close() }
        handLandmarker = null
    }
}
