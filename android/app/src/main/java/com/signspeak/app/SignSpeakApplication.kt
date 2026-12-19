package com.signspeak.app

import android.app.Application
import com.signspeak.app.nativebridge.SignSpeakBridge

class SignSpeakApplication : Application() {
    override fun onCreate() {
        super.onCreate()
        SignSpeakBridge.ensureInitialized(this)
    }
}
