#pragma once

#include <cstdint>
#include <string>

namespace signspeak {

/// Per-user language, theme, and recognition preferences persisted in SQLite.
struct UserPreferences {
  int64_t user_id = 0;
  std::string primary_language = "ta";    // Overridden by app_config.json defaults.
  std::string secondary_language = "en";  // Companion language shown alongside primary.
  std::string theme_mode = "dark";        // "dark" (Obsidian Signal) | "light" (Daylight Paper).
  double speech_speed = 1.0;
  std::string dominant_hand = "auto";     // "auto" | "right" | "left".
  bool auto_speak = true;
  bool haptics = true;
  bool show_bilingual_subtitle = true;
  bool onboarding_complete = false;
  int help_hold_ms = 3000;                // Configurable 2s–4s hold timer for HELP button.
};

}  // namespace signspeak
