# UI Contract & Stitch Reference Map

This file bridges the C++20 backend (`src/`) with the Stitch UI reference templates inside `ui_reference/`.

## Final Reference Screens (`ui_reference/`)

| # | Folder | Theme | Purpose |
|---|---|---|---|
| 01 | `01_home_obsidian_signal/` | Dark | Home launcher, Quick Speak deck, recent history |
| 02 | `02_live_translation_en/` | Dark | Live viewfinder + EN-primary gloss-to-speech dock |
| 03 | `03_show_speak_en/` | Dark | Listener display mode (EN primary + Flip 180°) |
| 04 | `04_history_saved/` | Dark | Date-grouped history + saved filter chips |
| 05 | `05_settings_c_engine/` | Dark | Engine card, language, speed, hand, theme toggle |
| 06 | `06_live_translation_tamil/` | Dark | Live viewfinder + Tamil-primary dock (`பேசு · Speak`) |
| 07 | `07_show_speak_tamil/` | Dark | Listener display mode (Tamil primary + `[NMM: Q]`) |
| 08 | `08_home_daylight_paper/` | Light | Outdoor high-contrast light mode (`#F4F2EC`) |

Design tokens: see `ui_reference/obsidian_signal/DESIGN.md` (Dark) and `ui_reference/daylight_paper/DESIGN.md` (Light).

## Two Additional Screens Needed in Frontend

1. **Login / Sign Up** → binds to `SignSpeakApp::Signup` and `SignSpeakApp::Login`.
   - Show generic error text on `ErrorCode::kUnauthorized`.
   - Show cooldown message on `ErrorCode::kLockedOut`.
2. **First-Login Primary Language Picker** (shown ONLY when `AuthSession::onboarding_required == true`) → binds to `SignSpeakApp::CompleteOnboarding(token, "ta" | "en")`.
   - Default selection: **Tamil (`ta`) primary + English (`en`) companion**.

## Strict Theme & Locale Binding

- `preferences.theme_mode == "dark"` → Obsidian Signal (`#09090B` / `#111113` / `#F25C2A` with dark `#09090B` text).
- `preferences.theme_mode == "light"` → Daylight Paper (`#F4F2EC` / `#ECE9E0` / `#E04318` with `#F4F2EC` text).
- `preferences.primary_language` drives hero sentence + `Label(key, primary_language)`; `secondary_language` renders right beneath when `show_bilingual_subtitle == true`.

## Low-End Android UI Rules

- Flat solid surfaces, `1dp` borders, zero backdrop blur, zero continuous animations.
- Bundle `Space Grotesk`, `DM Sans`, `JetBrains Mono`, and `Noto Sans Tamil` `.ttf` files locally in `res/font/`.
