#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/result.hpp"

namespace signspeak {

struct SecurityConfig {
  std::size_t min_password_length = 8;
  std::size_t max_password_length = 128;
  std::size_t min_username_length = 3;
  std::size_t max_username_length = 32;
  int max_failed_attempts = 5;
  int64_t lockout_seconds = 300;
  int64_t session_ttl_seconds = 86400;
  std::size_t session_token_bytes = 32;
  std::uint64_t argon2_opslimit = 2;
  std::size_t argon2_memlimit_kib = 32768;  // 32 MiB — safe on 2 GB RAM devices.
};

struct DefaultsConfig {
  std::string primary_language = "ta";
  std::string secondary_language = "en";
  std::vector<std::string> supported_languages = {"ta", "en"};
  std::string theme_mode = "dark";
  std::vector<std::string> supported_themes = {"dark", "light"};
  double speech_speed = 1.0;
  double min_speech_speed = 0.75;
  double max_speech_speed = 1.5;
  std::string dominant_hand = "auto";
  bool auto_speak = true;
  bool haptics = true;
  bool show_bilingual_subtitle = true;
};

struct IslConfig {
  std::string phrases_path = "data/isl_phrases.json";
  std::string lexicon_path = "data/isl_lexicon_260.json";
  std::string i18n_path = "data/i18n.json";
  std::string weights_path = "models/isl_gru_weights.bin";
  std::string labels_path = "models/labels.json";
  std::size_t sequence_length = 30;
  std::size_t feature_dim = 147;
  std::size_t min_clip_frames = 8;
  std::size_t max_clip_frames = 45;
  bool mirror_selfie_hands = true;
  float min_confidence = 0.48f;
  int debounce_frames = 3;
  std::size_t max_gloss_sequence = 6;
  float filter_min_cutoff = 1.2f;
  float filter_beta = 0.02f;
  float filter_d_cutoff = 1.0f;
  float min_landmark_visibility = 0.65f;
};

struct AlertsConfig {
  int64_t cooldown_seconds = 60;
  int hold_duration_ms = 3000;
  int min_hold_duration_ms = 2000;
  int max_hold_duration_ms = 4000;
  std::string default_country_code = "+91";
  std::string emergency_number = "112";
  std::size_t min_guardian_name_length = 2;
  std::size_t max_guardian_name_length = 60;
};

struct AppConfig {
  std::string app_name = "SignSpeak";
  std::string app_version = "1.0.0";
  std::string database_path = "signspeak_local.db";
  int busy_timeout_ms = 3000;
  SecurityConfig security;
  DefaultsConfig defaults;
  IslConfig isl;
  AlertsConfig alerts;
};

/// Loads AppConfig from a JSON file and applies optional SIGNSPEAK_DB_PATH override.
Result<AppConfig> LoadAppConfig(const std::string& path);

}  // namespace signspeak
