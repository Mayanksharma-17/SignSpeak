# Android NDK Integration Guide

Because `java`, `gradle`, the Android SDK, and the Android NDK are not yet installed on this Linux machine, the backend is built and verified natively via CMake + GCC first. Every layer inside `src/` is pure C++20 with zero desktop GUI dependencies so it drops cleanly into Android Studio later.

## Recommended Low-End Architecture

- **UI Layer:** Thin native Kotlin (**XML Views** for minimum RAM or lightweight **Jetpack Compose** without blur/shadows).
- **Camera Pipeline:** CameraX `ImageAnalysis` (YUV_420_888, `STRATEGY_KEEP_ONLY_LATEST`, low resolution e.g. `480x640`).
- **Native Engine (`libsignspeak.so`):** Cross-compile `signspeak_core` with Android NDK CMake (`arm64-v8a` + `armeabi-v7a`).
- **Bridge:** Single thin JNI wrapper exposing flat C structs matching `isl::TranslationSnapshot` — zero exceptions thrown across JNI (use `Result<T>` error codes).
- **Model Plug-in Point:** Replace CLI gloss injection with MediaPipe Hand/Pose Landmarker + quantized INT8 LiteRT/TFLite sequence classifier feeding `isl::NormalizeFrame` → `isl::OneEuroFilter` → `SignSpeakApp::SubmitGlossCandidate`.
- **Voice Output:** Android `TextToSpeech` using bundled offline `ta-IN` / `en-IN` voices scaled by `UserPreferences::speech_speed`.

## Permissions & Zero-Confirmation Emergency SMS (Android APK)

Declare in `AndroidManifest.xml`:
```xml
<uses-permission android:name="android.permission.CAMERA" />
<uses-permission android:name="android.permission.SEND_SMS" />
<uses-permission android:name="android.permission.ACCESS_FINE_LOCATION" />
<uses-permission android:name="android.permission.RECORD_AUDIO" /> <!-- optional: future reverse speech -->
<uses-permission android:name="android.permission.VIBRATE" />
```

Request once after language selection with `ActivityResultContracts.RequestMultiplePermissions()`.

Plug into `SignSpeakApp::SetAlertTransport(...)` so holding **HELP** for `3s` sends immediately over cellular tower signal with **zero extra confirmation** (must use `divideMessage` + `sendMultipartTextMessage` because Tamil Unicode uses UCS-2 / 70 chars per segment):
```kotlin
fun sendEmergencySms(phone: String, body: String) {
  val sms = getSystemService(SmsManager::class.java)
  sms.sendMultipartTextMessage(phone, null, sms.divideMessage(body), null, null)
}
```

For escalating hold haptics on low-end Android phones:
```kotlin
val timings = longArrayOf(0, 20, 980, 35, 965, 55, 945, 120, 50, 180)
vibrator.vibrate(VibrationEffect.createWaveform(timings, -1))
```

## Offline Satellite GPS for Emergency SMS (`LocationManager.GPS_PROVIDER`)

`LocationManager.GPS_PROVIDER` reads satellite fixes with **zero internet** and **zero Google Play Services**. Use a `2.5s` timeout guard and fall back to `getLastKnownLocation` so the SOS SMS never stalls:
```kotlin
fun resolveSosCoordinates(lm: LocationManager, onReady: (Location?, Boolean) -> Unit) {
  val last = lm.getLastKnownLocation(LocationManager.GPS_PROVIDER)
  if (last != null && System.currentTimeMillis() - last.time <= 120_000L) {
    onReady(last, false) // Fresh fix
    return
  }
  // Request single update with 2.5s timeout; on timeout call onReady(last, true)
}
```

*Play Store note:* Sideloaded APKs send SMS immediately; for public Google Play release, declare the *Personal Safety / Assistive* exception for `SEND_SMS`.
