package com.signspeak.app.hardware

import android.content.Context
import android.speech.tts.TextToSpeech
import java.util.Locale

/**
 * Offline-friendly native Android TextToSpeech wrapper supporting Tamil (ta-IN) and English (en-IN).
 */
class SpeechHelper(
    context: Context,
    private val onStatusWarning: (String) -> Unit
) : TextToSpeech.OnInitListener {

    private var tts: TextToSpeech? = TextToSpeech(context.applicationContext, this)
    private var ready = false
    private var tamilMissingWarned = false

    override fun onInit(status: Int) {
        ready = (status == TextToSpeech.SUCCESS)
    }

    fun speak(text: String, primaryLang: String, speed: Float = 1.0f) {
        val engine = tts ?: return
        if (!ready || text.isBlank()) return

        val isTamil = primaryLang == "ta"
        val targetLocale = if (isTamil) Locale("ta", "IN") else Locale("en", "IN")
        var avail = engine.setLanguage(targetLocale)
        if (isTamil && (avail == TextToSpeech.LANG_MISSING_DATA || avail == TextToSpeech.LANG_NOT_SUPPORTED)) {
            avail = engine.setLanguage(Locale("ta"))
        }
        if (!isTamil && (avail == TextToSpeech.LANG_MISSING_DATA || avail == TextToSpeech.LANG_NOT_SUPPORTED)) {
            engine.setLanguage(Locale.US)
        }

        if (isTamil && (avail == TextToSpeech.LANG_MISSING_DATA || avail == TextToSpeech.LANG_NOT_SUPPORTED)) {
            if (!tamilMissingWarned) {
                tamilMissingWarned = true
                onStatusWarning("Install Google Tamil (ta-IN) voice data in Android TTS settings for spoken Tamil.")
            }
            return
        }

        engine.setSpeechRate(speed.coerceIn(0.75f, 1.5f))
        engine.speak(text, TextToSpeech.QUEUE_FLUSH, null, "signspeak_utterance")
    }

    fun shutdown() {
        tts?.stop()
        tts?.shutdown()
        tts = null
    }
}
