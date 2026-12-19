package com.signspeak.app.nativebridge

import android.content.Context
import android.content.res.AssetManager
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream

/**
 * Thread-safe Kotlin bridge to the C++20 SignSpeak engine (libsignspeak_jni.so).
 * Extracts model/config/lexicon assets into app-private storage once so C++ file paths match desktop.
 */
object SignSpeakBridge {
    init {
        System.loadLibrary("signspeak_jni")
    }

    @Volatile
    private var handle: Long = 0L
    private val lock = Any()

    @JvmStatic
    private external fun nativeCreate(baseDir: String, configRelPath: String): Long

    @JvmStatic
    private external fun nativeCallJson(handlePtr: Long, reqJson: String): String

    @JvmStatic
    private external fun nativeDestroy(handlePtr: Long)

    fun ensureInitialized(context: Context): Boolean {
        synchronized(lock) {
            if (handle != 0L) return true
            val baseDir = File(context.filesDir, "signspeak")
            syncAssetsIfNeeded(context, baseDir)
            handle = nativeCreate(baseDir.absolutePath, "config/app_config.json")
            return handle != 0L
        }
    }

    fun call(action: String, builder: JSONObject.() -> Unit = {}): JSONObject {
        val req = JSONObject().apply {
            put("action", action)
            builder()
        }
        val ptr = synchronized(lock) { handle }
        if (ptr == 0L) {
            return JSONObject().put("ok", false).put("error", "SignSpeak backend not initialized.")
        }
        val raw = nativeCallJson(ptr, req.toString())
        return runCatching { JSONObject(raw) }.getOrElse {
            JSONObject().put("ok", false).put("error", "Malformed backend response.")
        }
    }

    private fun syncAssetsIfNeeded(context: Context, baseDir: File) {
        val versionMarker = File(baseDir, ".asset_version")
        val targetVersion = "2.0.0-lstm35"
        if (versionMarker.exists() && versionMarker.readText().trim() == targetVersion &&
            File(baseDir, "models/isl_lstm_weights.bin").exists()
        ) {
            return
        }
        val assets = context.assets
        val filesToCopy = listOf(
            "config/app_config.json",
            "data/i18n.json",
            "data/isl_phrases.json",
            "data/isl_lexicon_35.json",
            "models/isl_lstm_weights.bin",
            "models/labels.json"
        )
        for (rel in filesToCopy) {
            copyAssetFile(assets, rel, File(baseDir, rel))
        }
        baseDir.mkdirs()
        versionMarker.writeText(targetVersion)
    }

    private fun copyAssetFile(assets: AssetManager, assetPath: String, outFile: File) {
        outFile.parentFile?.mkdirs()
        assets.open(assetPath).use { input ->
            FileOutputStream(outFile).use { output ->
                val buf = ByteArray(16384)
                while (true) {
                    val read = input.read(buf)
                    if (read <= 0) break
                    output.write(buf, 0, read)
                }
            }
        }
    }
}
