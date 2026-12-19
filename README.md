# SignSpeak — Offline-First Indian Sign Language (ISL) to Bilingual Speech

**SignSpeak** is an offline-first, privacy-preserving Indian Sign Language (ISL) to bilingual **Tamil (`ta`) & English (`en`)** text and speech system built for **CODE-AI 7 (Topic 06: Sign Language to Speech)**.

It combines a pure **C++20** core engine (`signspeak_core`), a zero-dependency **260-class GRU** sequence classifier (`SSW1` binary weights), a **Kotlin + CameraX + MediaPipe + JNI Android app**, a local **Python/C-ABI web preview**, and a **zero-confirmation Emergency SOS SMS + GPS alert** workflow.

---

## Key Features

- **260-Class ISL Recognition in Pure C++20:** `isl::GruClassifier` executes a trained 2-layer GRU (`30 × 147` → `GRU(64)` → `GRU(64)` → `Dense(128, ReLU)` → `Dense(260, Softmax)`) directly in C++20 with sparse zero-skip optimization and zero external ML runtime dependencies.
- **Signer-Invariant Feature Extraction & Filtering:** `isl::FeatureExtractor` normalizes `147`-dim landmarks (left/right hands `21×3` + pose head/shoulders `7×3`) using shoulder-midpoint centering, shoulder-width scaling, a 15-frame running median shoulder fallback, and an allocation-free `isl::OneEuroFilter`.
- **Bilingual Tamil & English Translation (SOV):** `isl::GlossTranslator` debounces frame predictions (`3` frames, `conf >= 0.48`), matches curated Tamil/English SOV phrases (`data/isl_phrases.json`), and falls back to the 260-sign bilingual lexicon (`data/isl_lexicon_260.json`) with one-tap **Quick Speak** tiles and **Show & Speak (180° flip)** listener mode.
- **Zero-Confirmation Emergency SOS:** Holding **HELP** (`3s` default, `2–4s` configurable) dispatches a bilingual Tamil + English SMS with a Google Maps GPS link (`live`, `last_known`, or graceful `unavailable` fallback) to the registered primary guardian (`+91` / E.164, emergency `112`), protected by a `60s` cooldown.
- **Offline Security for Low-RAM Devices:** `libsodium` **Argon2id** password hashing (`32 MiB` memlimit for 2 GB RAM phones), 32-byte CSPRNG opaque tokens stored strictly as **SHA-256 hashes** in SQLite WAL, `sodium_memzero` buffer wiping, 5-attempt lockout, and strict per-user `user_id` data isolation.
- **Full Android App + Prebuilt Test APK:** Kotlin + CameraX + MediaPipe Tasks (`hand_landmarker.task` & `pose_landmarker_lite.task`) + Android NDK JNI bridge (`signspeak_jni.cpp`) + offline `TextToSpeech` + `SmsManager` + `LocationManager.GPS_PROVIDER` (`android/`, `dist/SignSpeak-test.apk`).
- **Dual-Theme Industrial UI:** **Obsidian Signal** (OLED dark `#09090B` / `#F25C2A`) & **Daylight Paper** (outdoor light `#F4F2EC` / `#E04318`) designed with 1px borders and zero blur for 60 FPS on budget Android hardware (`ui_reference/`).

---

## Architecture

```mermaid
flowchart LR
    Cam["CameraX / MediaPipe Landmarks<br/>(Hands 21x3 x2 + Pose 7x3)"] --> Norm["isl::FeatureExtractor<br/>147-dim Shoulder Normalization<br/>15-Frame Median Fallback"]
    Norm --> Filter["isl::OneEuroFilter<br/>Jitter Damping"]
    Filter --> GRU["isl::GruClassifier (C++20)<br/>Resample -> T=30<br/>GRU(64)->GRU(64)->Dense(128)->Softmax(260)"]
    GRU --> Trans["isl::GlossTranslator<br/>Debounce + SOV Phrases + 260 Lexicon"]
    Trans --> App["SignSpeakApp Facade (C++20)"]
    App --> DB["SQLite3 (WAL)<br/>Auth, Prefs, History, Guardians, Alerts"]
    App --> SOS["AlertService<br/>Bilingual SOS SMS + GPS + Cooldown"]
    App --> Bridges["Android JNI (libsignspeak_jni)<br/>& C ABI (libsignspeak_shared.so)"]
```

---

## Model Performance (`models/`)

| Artifact / Metric | Details |
|---|---|
| **Architecture** | `Input(30, 147)` → `GRU(64)` → `GRU(64)` → `Dense(128, ReLU)` → `Dense(260, Softmax)` |
| **Parameters** | `107,716` float32 parameters |
| **Test Accuracy (Top-1)** | **81.78%** (`0.8178`, 36 epochs — [ablation_results.csv](models/ablation_results.csv)) |
| **Macro F1-Score** | **79.50%** (`0.7950`) |
| **Top-5 Accuracy** | **95.79%** (`0.9579`) |
| **Model Weights** | [best_isl_gru.keras](models/best_isl_gru.keras) (`1.3 MB`), [isl_gru.tflite](models/isl_gru.tflite) (`613 KB`), [isl_gru_weights.bin](models/isl_gru_weights.bin) (`421 KB` `SSW1` binary) |

Training diagnostics: [learning_curves.png](models/learning_curves.png) · [confusion_matrix.png](models/confusion_matrix.png) · [feature_spec.json](models/feature_spec.json)

---

## Repository Structure

```
SignSpeak/
├── android/                  # Kotlin + CameraX + MediaPipe + NDK JNI Android app
│   ├── app/src/main/
│   │   ├── assets/           # Bundled config, data JSONs, GRU SSW1 weights, MediaPipe .task models
│   │   ├── cpp/              # CMake + signspeak_jni.cpp native bridge
│   │   └── java/com/signspeak/app/  # MainActivity, LandmarkAnalyzer, EmergencyHelper, SpeechHelper, UI
│   └── third_party/          # Vendored SQLite3, libsodium, JsonCpp for NDK builds
├── config/app_config.json    # Runtime, security, locale, theme, ISL & SOS settings
├── data/                     # Bilingual i18n strings, 14 SOV phrases, 260-sign Tamil/English lexicon
├── dist/SignSpeak-test.apk   # Prebuilt debug/test Android APK (arm64-v8a / armeabi-v7a)
├── docs/                     # UI_CONTRACT.md, ANDROID_NDK_GUIDE.md, PPT_SLIDES_README.md
├── models/                   # Keras, TFLite, SSW1 binary weights, labels.json, evaluation plots
├── preview/                  # Local web preview (server.py -> libsignspeak_shared.so via ctypes)
├── src/                      # Pure C++20 core (config, core, security, storage, preferences, isl, alerts, app)
├── tests/test_main.cpp       # C++20 unit test suite covering all layers
├── tools/export_keras_weights.py  # Exports best_isl_gru.keras -> isl_gru_weights.bin (SSW1)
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

# Or launch local web preview bridged to libsignspeak_shared.so
python3 preview/server.py 8080
```

### 2. Android APK Build
Create `android/local.properties` pointing to your Android SDK/NDK (e.g., `ndkVersion = "26.1.10909125"`), then build with Gradle:

```bash
cd android
./gradlew assembleDebug
```

A prebuilt test APK is also included at [dist/SignSpeak-test.apk](dist/SignSpeak-test.apk). See [docs/ANDROID_NDK_GUIDE.md](docs/ANDROID_NDK_GUIDE.md) and [docs/UI_CONTRACT.md](docs/UI_CONTRACT.md) for integration details.
