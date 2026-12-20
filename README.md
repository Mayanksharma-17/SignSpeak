# SignSpeak — Offline-First Indian Sign Language (ISL) to Bilingual Speech

**SignSpeak** is an offline-first, privacy-preserving Indian Sign Language (ISL) to bilingual **Tamil (`ta`) & English (`en`)** text and speech system built for **CODE-AI 7 (Topic 06: Sign Language to Speech)**.

It combines a pure **C++20** core engine (`signspeak_core`), a zero-dependency **35-class BiLSTM+LSTM** classifier (`1–9`, `A–Z`, `SSL1` binary weights), a **Kotlin + CameraX + MediaPipe + JNI Android app**, a local **Python/C-ABI web preview** with live 21-point hand tracking, quick **Tamil/English output toggling + TTS**, and a **zero-confirmation Emergency SOS SMS + GPS alert** workflow.

---

## Key Features

- **35-Class ISL Recognition in Pure C++20 (`1–9`, `A–Z`):** `isl::LstmClassifier` executes a trained **Bidirectional LSTM(128) → LSTM(64) → Dense(128, ReLU) → Dense(35, Softmax)** network directly in C++20 with zero external ML runtime dependencies (`230,179` float32 params, `900 KB` `SSL1` binary weights).
- **Two-Hand `(42, 3)` Normalization & Filtering:** `isl::FeatureExtractor` converts up to two 21-landmark MediaPipe hands into pixel units (`X = x·w`, `Y = y·h`, `Z = z·w`), sorts hands by wrist `X` (smallest first, zero-padding a missing hand), centers at the mean of detected points, and divides by `max(|x − centre|) + 1e-6` ([normalization.json](models/normalization.json)).
- **Bilingual Tamil & English Output + Quick Toggle & TTS:**
  - `isl::GlossTranslator` debounces frame predictions (`3` frames, `conf >= 0.45`, up to `12` tokens), resolves curated phrases ([isl_phrases.json](data/isl_phrases.json) — 14 entries including 4 Quick Speak tiles), and composes fingerspelled words from [isl_lexicon_35.json](data/isl_lexicon_35.json) (`35` signs + `12` spelled words).
  - Compact **`தமிழ்` | `EN`** pill toggles on Live Translation, Show & Speak (`180°` flip), and Android top bar/caption card immediately swap primary/secondary text and keep spoken output synced.
  - **Speech Output:** Web preview uses `/api/tts` (`ta` / `en-IN` MP3 with automatic browser `speechSynthesis` fallback on error); Android uses native offline `TextToSpeech` (`ta-IN` / `en-IN`) via `SpeechHelper.kt`.
- **Zero-Confirmation Emergency SOS:** Holding **HELP** (`3s` default, `2–4s` configurable) dispatches a bilingual Tamil + English SMS with a Google Maps GPS link (`live`, `last_known`, or graceful `unavailable` fallback) to the registered primary guardian (`+91` / E.164, emergency `112`), protected by a `60s` cooldown.
- **Offline Security for Low-RAM Devices:** `libsodium` **Argon2id** password hashing (`opslimit = 2`, `16 MiB` memlimit = `16384 KiB`), 32-byte CSPRNG opaque tokens stored strictly as **SHA-256 hashes** in SQLite WAL, `sodium_memzero` buffer wiping, 5-attempt lockout, and strict per-user `user_id` isolation.
- **Dual-Theme Industrial UI:** **Obsidian Signal** (OLED dark `#09090B` / `#F25C2A`) & **Daylight Paper** (outdoor light `#F4F2EC` / `#E04318`) with 1px borders and zero blur for 60 FPS on budget Android hardware ([ui_reference/](ui_reference/)).

---

## Architecture

```mermaid
flowchart LR
    Cam["CameraX / Web Camera<br/>MediaPipe Hand Landmarker (21x3 x2)"] --> Norm["isl::FeatureExtractor<br/>Pixel Units -> Wrist-X Sort<br/>Mean Center & Max-Abs Scale (42x3)"]
    Norm --> LSTM["isl::LstmClassifier (C++20)<br/>BiLSTM(128) -> LSTM(64)<br/>Dense(128, ReLU) -> Softmax(35)"]
    LSTM --> Trans["isl::GlossTranslator<br/>Debounce (3 frames, conf >= 0.45)<br/>SOV Phrases + 35-Sign Lexicon"]
    Trans --> App["SignSpeakApp Facade (C++20)"]
    App --> DB["SQLite3 (WAL)<br/>Auth, Prefs, History, Guardians, Alerts"]
    App --> SOS["AlertService<br/>Bilingual SOS SMS + GPS + Cooldown"]
    App --> Bridges["Android JNI (libsignspeak_jni)<br/>& C ABI (libsignspeak_shared.so)"]
    Bridges --> TTS["Tamil (ta-IN) & English (en-IN) TTS<br/>Quick Toggle + Show & Speak"]
```

---

## Active Model Artifacts (`models/`)

| Artifact | Size | Details |
|---|---|---|
| [isl_lstm_weights.bin](models/isl_lstm_weights.bin) | `900 KB` | `SSL1` binary: `BiLSTM(128) → LSTM(64) → Dense(128) → Dense(35)` (`230,179` float32 params) |
| [labels.json](models/labels.json) | `175 B` | 35 output classes: `"1"`–`"9"` and `"A"`–`"Z"` |
| [normalization.json](models/normalization.json) | `713 B` | Exact `(1, 42, 3)` preprocessing spec for both C++ and Android |
| [hand_landmarker.task](models/hand_landmarker.task) | `7.5 MB` | MediaPipe Hand Landmarker model (21 3D landmarks per hand, up to 2 hands) |

Weight export tool: [tools/export_lstm_weights.py](tools/export_lstm_weights.py)

---

## Repository Structure

```
SignSpeak/
├── android/                  # Kotlin + CameraX + MediaPipe + NDK JNI Android app
│   ├── app/src/main/
│   │   ├── assets/           # Bundled config, data JSONs, isl_lstm_weights.bin, labels.json, hand_landmarker.task
│   │   ├── cpp/              # CMake + signspeak_jni.cpp native bridge
│   │   └── java/com/signspeak/app/  # MainActivity, LandmarkAnalyzer, EmergencyHelper, SpeechHelper, UI
│   └── third_party/          # Vendored SQLite3, libsodium, JsonCpp for NDK builds
├── config/app_config.json    # Runtime, security, locale, theme, ISL & SOS settings
├── data/                     # i18n.json, isl_phrases.json (14 phrases / 4 Quick Speak), isl_lexicon_35.json (35 signs + 12 words)
├── dist/SignSpeak-test.apk   # Prebuilt Android test APK (28 MB; arm64-v8a, armeabi-v7a, x86_64)
├── docs/                     # UI_CONTRACT.md, ANDROID_NDK_GUIDE.md, PPT_SLIDES_README.md
├── models/                   # isl_lstm_weights.bin, labels.json, normalization.json, hand_landmarker.task
├── preview/                  # Local web preview (index.html, server.py -> libsignspeak_shared.so, /api/tts, /apk, /stitch)
├── src/                      # Pure C++20 core (config, core, security, storage, preferences, isl, alerts, app)
├── tests/test_main.cpp       # C++20 unit test suite covering all layers
├── tools/export_lstm_weights.py  # Exports Keras 3 BiLSTM+LSTM weights -> isl_lstm_weights.bin (SSL1)
└── ui_reference/             # 8 Stitch exported screens + Obsidian Signal & Daylight Paper specs
```

---

## Build & Run

### 1. Linux C++20 Backend, Tests & Web Preview
Requires `cmake`, `ninja`, `g++`/`clang++` (C++20), `sqlite3`, `libsodium`, and `jsoncpp`.

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure

# Run interactive CLI
./build/signspeak_cli

# Launch local web preview (bridged to libsignspeak_shared.so; add --lan for phone access)
python3 preview/server.py 8080 --lan
```

Web preview routes:
- `/` — Full app with live camera 21-point hand overlay, Tamil/English output toggle & TTS
- `/apk` — Local download page for `dist/SignSpeak-test.apk`
- `/stitch` — Reference UI gallery

### 2. Android APK Build & USB Install
Create `android/local.properties` pointing to your Android SDK/NDK (`ndkVersion = "26.1.10909125"`), then build:

```bash
cd android
gradle assembleRelease --no-daemon
```

Install over USB (**Developer options → USB debugging** enabled):

```bash
adb uninstall com.signspeak.app   # ensures newly updated model assets are copied fresh
adb install -r android/app/build/outputs/apk/release/app-release.apk
```

> **Note:** When replacing bundled model assets in an existing install without uninstalling, bump `targetVersion` in [SignSpeakBridge.kt](android/app/src/main/java/com/signspeak/app/nativebridge/SignSpeakBridge.kt) so the app re-copies `models/isl_lstm_weights.bin` into private storage. See [docs/ANDROID_NDK_GUIDE.md](docs/ANDROID_NDK_GUIDE.md) and [docs/UI_CONTRACT.md](docs/UI_CONTRACT.md) for more details.
