# SignSpeak — Pitch Deck & Slide Content Guide (CODE-AI 7)

> **Topic:** `06 · Sign Language to Speech` (Indian Sign Language → Tamil & English Voice)  
> **3-Minute 5-Member Split:** ~36 seconds per speaker (`Problem` → `Live Demo` → `AI & Math Moat` → `Safety & Security` → `Impact & Roadmap`)

---

## Slide 1 · Title & Hook
- **Project:** **SignSpeak** — Offline-First Indian Sign Language (ISL) to Speech
- **Tagline:** *"Your hands. Their language."* / *"உங்கள் கைகள். அவர்களின் மொழி."*
- **One-Liner:** A fast, privacy-first, bilingual (**Tamil + English**) assistive app running a **107,716-parameter C++20 GRU** locally on low-end phones, paired with a **3-second Hold-to-Send SOS SMS + GPS alert** to a trusted guardian.

---

## Slide 2 · The Problem & Real-World Need (Speaker 1 · ~35s)
- **Scale in India:** Census 2011 recorded ~**50 lakh (5 million)** citizens with hearing disability; advocacy groups (NAD India) estimate **18M–60M+** Deaf & Hard-of-Hearing Indians.
- **Acute Bottleneck:** Against millions of ISL users, India has **only a few hundred certified ISL interpreters** (ISLRTC / RPwD Act 2016 mandate). Daily hospital visits, railway counters, and emergencies hit an immediate communication wall.
- **Why Existing Demos Fail:**
  1. Most hackathon projects accidentally use **1-handed American Sign Language (ASL)** instead of **2-handed Indian Sign Language (ISL)**.
  2. Cloud-only translators break inside rural areas, hospitals, or basements and upload sensitive camera video.
  3. Generic static-image models fail when signers stand at different distances or move continuously.

---

## Slide 3 · Our Solution — SignSpeak (Speaker 2 · ~45s + Live Demo)
- **Two-Way Daily Communication:**
  1. **Live Camera Sign Recognition (`260` ISL classes):** 2-hand + face/head + shoulder landmarks → **Tamil primary** (with English alongside, or English primary) + spoken audio output (`0.75×`–`1.5×`).
  2. **Show & Speak (Flip 180°):** Full-screen high-contrast bilingual card that flips upside-down to face a doctor, cashier, or bus conductor across a counter.
  3. **Quick Speak Deck:** Instant one-tap spoken emergency & daily phrases without needing the camera.
  4. **Hold-to-Send `HELP` SOS:** 3-second rotating ring (`2s–4s` configurable, left/right-hand reachable, escalating haptics) that sends a bilingual `"may be in danger"` SMS + **Google Maps GPS link** to the registered guardian.

---

## Slide 4 · AI Model & Engineering Moat (Speaker 3 · ~40s)
*Exact verified model specifications (`models/feature_spec.json` & `models/ablation_results.csv`):*
- **Vocabulary:** **260 trained ISL signs** (`models/labels.json`), mapped 100% to a **Tamil + English bilingual lexicon** (`data/isl_lexicon_260.json`) + curated multi-sign **SOV phrases** (`data/isl_phrases.json`).
- **Architecture:** `Input (30 × 147)` → `GRU(64, return_sequences=True)` → `Dropout(0.3)` → `GRU(64)` → `Dropout(0.3)` → `Dense(128, ReLU)` → `Dense(260, Softmax)` — **107,716 parameters** (`430 KB` exported binary `isl_gru_weights.bin` + `628 KB` `isl_gru.tflite`).
- **Measured Model Accuracy (`ablation_results.csv`, 36 epochs):**
  - **Top-1 Test Accuracy:** **`81.8%`** (`0.8178`)
  - **Macro F1:** **`79.5%`** (`0.7950`)
  - **Top-5 Accuracy:** **`95.8%`** (`0.9579`)
- **Why It Works Across Different Signers & Low-End Phones:**
  - **147-dim Signer-Invariant Normalization:** Subtracts shoulder midpoint and divides by shoulder width (`left_hand 21×3` + `right_hand 21×3` + `head/face 5×3` + `shoulders 2×3`); missing hands stay exact `0.0f` and momentarily dropped shoulders fall back to a **15-frame running median**.
  - **Nearest-Index Temporal Resampling:** Resamples variable-length active sign clips cleanly to `T = 30` frames + consecutive-frame debouncing to eliminate transition noise.
  - **Pure C++20 Forward Pass (`GruClassifier`):** Zero-allocation inference loop with sparse zero-skipping — runs locally with **zero cloud video upload**.
  - *(Include `models/learning_curves.png` and `models/confusion_matrix.png` directly on your ML slide!)*

---

## Slide 5 · Security, Privacy & Offline-First Architecture (Speaker 4 · ~35s)
- **Built Like a Real Shipped Product (`C++20` + `SQLite WAL` + `libsodium`):**
  - **Argon2id Password Hashing:** Tuned to a **32 MiB low-RAM profile** (`argon2_memlimit_kib: 32768`) so it runs smoothly even on 2 GB RAM phones.
  - **Hashed Session Tokens:** 32-byte CSPRNG tokens — **only SHA-256 hashes touch SQLite** (`sessions.token_hash`), protecting active sessions against DB dumps.
  - **Brute-Force Protection & Isolation:** Persistent account lockout after 5 failed attempts (`300s`), generic anti-enumeration errors, parameterized SQL (zero SQLi), `sodium_memzero` RAM wiping, and strict per-user `WHERE user_id = ?` data isolation.
  - **Zero Hardcoding:** All thresholds, security limits, phrases, and UI i18n strings live cleanly in `config/app_config.json`, `data/i18n.json`, `data/isl_phrases.json`, and `data/isl_lexicon_260.json`.

---

## Slide 6 · Accessible UX & Dual-Theme Design (Speaker 5 · ~30s)
- **Two Purpose-Built High-Contrast Themes:**
  - **Dark — Obsidian Signal** (`#09090B` OLED canvas, `#F25C2A` Signal Vermilion, `#22C58B` Jade)
  - **Light — Daylight Paper** (`#F4F2EC` warm paper, `#E04318` Vermilion, `#0D7A56` Jade) for bright sunny Indian streets
- **Inclusive Low-End Ergonomics:**
  - **Tamil-primary + English companion** onboarding on first login
  - **Zero heavy blur/shadows**, GPU-only slide transitions (`transform` + `opacity`)
  - **Bidirectional scroll** (`Home ↔ History`) + **Left/Right handed** `HELP` ring placement

---

## Slide 7 · System Architecture Diagram (Copy into Slide)

```
Camera / Landmarks (21L + 21R + 5 Head + 2 Shoulders)
        │
        ▼
C++20 FeatureExtractor (Shoulder-width invariant + 15-frame running median + Selfie mirror fix)
        │  [30 × 147 float32]
        ▼
C++20 GruClassifier (107,716 params · 2×GRU64 + Dense128 + Softmax260 · ~430 KB)
        │  [Top-3 + Confidence]
        ▼
GlossTranslator (Debounce + Curated SOV Phrases + 260-word TA/EN Lexicon)
        ├──► Bilingual Text (Tamil Primary + English) + Voice Output (0.75×–1.5×)
        ├──► SQLite WAL History (per-user encrypted-session isolated)
        └──► Hold-to-Send HELP (3s SVG Ring + Haptics + GPS Maps Link + SMS Alert)
```

---

## Slide 8 · Honest Limitations & Next-Step Roadmap
*(Judges value engineering honesty over exaggerated claims!)*
1. **Current Demo Status:** Full **C++20 backend (`70/70` automated unit tests passing)** + **260-class GRU** + **local web preview** are verified live. Native Android APK packaging (`CameraX` + NDK `SmsManager.sendMultipartTextMessage` + offline `LocationManager.GPS_PROVIDER`) is documented in `docs/ANDROID_NDK_GUIDE.md` ready for Android Studio.
2. **Browser TTS Note:** Desktop browsers without a Tamil voice pack rely on system TTS availability; Android phones ship `ta-IN` offline Google TTS natively.
3. **Roadmap:**
   - Package native Android APK (`arm64-v8a` / `armeabi-v7a`) with offline MediaPipe `.task` bundled inside assets.
   - Add **Non-Manual Marker (NMM)** facial cues (eyebrow raise for questions/negation) to expand grammatical ISL coverage beyond 260 signs.
   - Co-validate real-world sentence sets with local Deaf community & ISLRTC standards.
