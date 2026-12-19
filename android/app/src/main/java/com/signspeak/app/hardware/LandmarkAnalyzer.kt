package com.signspeak.app.hardware

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Matrix
import android.os.SystemClock
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.ImageProxy
import com.google.mediapipe.framework.image.BitmapImageBuilder
import com.google.mediapipe.tasks.core.BaseOptions
import com.google.mediapipe.tasks.vision.core.RunningMode
import com.google.mediapipe.tasks.vision.handlandmarker.HandLandmarker
import com.google.mediapipe.tasks.vision.poselandmarker.PoseLandmarker
import org.json.JSONArray
import org.json.JSONObject

/**
 * Throttled CameraX analyzer extracting 2-hand (21x3) + head/shoulder pose (5+2) landmarks
 * completely offline from APK assets and forwarding them to C++20 GruClassifier.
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
    private var poseLandmarker: PoseLandmarker? = null
    private var lastProcessMs = 0L

    @Volatile
    var paused: Boolean = false

    init {
        runCatching {
            val handOpts = HandLandmarker.HandLandmarkerOptions.builder()
                .setBaseOptions(
                    BaseOptions.builder().setModelAssetPath("models/hand_landmarker.task").build()
                )
                .setNumHands(2)
                .setMinHandDetectionConfidence(0.45f)
                .setMinHandPresenceConfidence(0.45f)
                .setMinTrackingConfidence(0.45f)
                .setRunningMode(RunningMode.IMAGE)
                .build()
            handLandmarker = HandLandmarker.createFromOptions(context, handOpts)

            val poseOpts = PoseLandmarker.PoseLandmarkerOptions.builder()
                .setBaseOptions(
                    BaseOptions.builder().setModelAssetPath("models/pose_landmarker_lite.task").build()
                )
                .setNumPoses(1)
                .setMinPoseDetectionConfidence(0.45f)
                .setMinPosePresenceConfidence(0.45f)
                .setRunningMode(RunningMode.IMAGE)
                .build()
            poseLandmarker = PoseLandmarker.createFromOptions(context, poseOpts)
        }.onFailure { err ->
            onError("Offline MediaPipe init error: ${err.message}")
        }
    }

    override fun analyze(imageProxy: ImageProxy) {
        try {
            val token = sessionToken()
            val hl = handLandmarker
            val pl = poseLandmarker
            val now = SystemClock.uptimeMillis()
            if (paused || token.isBlank() || hl == null || pl == null || now - lastProcessMs < 110L) {
                return
            }
            lastProcessMs = now

            val rawBmp = imageProxy.toBitmap()
            val rot = imageProxy.imageInfo.rotationDegrees.toFloat()
            val scaled = rotateAndScale(rawBmp, rot, 360)
            if (scaled !== rawBmp) rawBmp.recycle()

            val mpImage = BitmapImageBuilder(scaled).build()
            val handRes = hl.detect(mpImage)
            val poseRes = pl.detect(mpImage)
            scaled.recycle()

            var leftHand: JSONArray? = null
            var rightHand: JSONArray? = null

            val hLandmarks = handRes.landmarks()
            val hCats = handRes.handednesses()
            for (i in hLandmarks.indices) {
                val side = hCats.getOrNull(i)?.firstOrNull()?.categoryName() ?: "Right"
                val pts = JSONArray()
                for (pt in hLandmarks[i]) {
                    pts.put(JSONArray().put(pt.x().toDouble()).put(pt.y().toDouble()).put(pt.z().toDouble()))
                }
                if (side == "Left" && leftHand == null) {
                    leftHand = pts
                } else if (rightHand == null) {
                    rightHand = pts
                } else if (leftHand == null) {
                    leftHand = pts
                }
            }

            val req = JSONObject()
            req.put("action", "predict_landmarks")
            req.put("token", token)
            req.put("timestamp_ms", System.currentTimeMillis())
            req.put("swap_hands", isFrontCamera() && shouldMirrorSelfie())
            req.put("left_hand", leftHand ?: JSONObject.NULL)
            req.put("right_hand", rightHand ?: JSONObject.NULL)

            val pose = poseRes.landmarks().firstOrNull()
            if (pose != null && pose.size > 12) {
                val headIndices = intArrayOf(0, 7, 8, 9, 10)
                val headArr = JSONArray()
                for (idx in headIndices) {
                    val p = pose[idx]
                    headArr.put(JSONArray().put(p.x().toDouble()).put(p.y().toDouble()).put(p.z().toDouble()))
                }
                req.put("pose_head", headArr)
                val ls = pose[11]
                val rs = pose[12]
                req.put("left_shoulder", JSONArray().put(ls.x().toDouble()).put(ls.y().toDouble()).put(ls.z().toDouble()))
                req.put("right_shoulder", JSONArray().put(rs.x().toDouble()).put(rs.y().toDouble()).put(rs.z().toDouble()))
            }

            val res = com.signspeak.app.nativebridge.SignSpeakBridge.call("predict_landmarks") {
                req.keys().forEach { k -> put(k, req.get(k)) }
            }
            if (res.optBoolean("ok", false)) {
                onPrediction(res)
            }
        } catch (_: Throwable) {
            // Keep analyzer resilient on transient camera shutdown frames.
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
        runCatching { poseLandmarker?.close() }
        handLandmarker = null
        poseLandmarker = null
    }
}
