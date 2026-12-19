#include "config/app_config.hpp"

#include <json/json.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace signspeak {
namespace {

std::vector<std::string> ReadStringArray(const Json::Value& node,
                                         const std::vector<std::string>& fallback) {
  if (!node.isArray() || node.empty()) return fallback;
  std::vector<std::string> out;
  for (const auto& item : node) {
    if (item.isString()) out.push_back(item.asString());
  }
  return out.empty() ? fallback : out;
}

bool Contains(const std::vector<std::string>& list, const std::string& value) {
  return std::find(list.begin(), list.end(), value) != list.end();
}

}  // namespace

Result<AppConfig> LoadAppConfig(const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) {
    return Result<AppConfig>::Fail(ErrorCode::kConfigError, "Cannot open config file: " + path);
  }

  Json::Value root;
  Json::CharReaderBuilder builder;
  std::string errs;
  if (!Json::parseFromStream(builder, file, &root, &errs)) {
    return Result<AppConfig>::Fail(ErrorCode::kConfigError, "Invalid config JSON: " + errs);
  }

  AppConfig cfg;
  if (const auto& app = root["app"]; app.isObject()) {
    cfg.app_name = app.get("name", cfg.app_name).asString();
    cfg.app_version = app.get("version", cfg.app_version).asString();
  }

  if (const auto& st = root["storage"]; st.isObject()) {
    cfg.database_path = st.get("database_path", cfg.database_path).asString();
    cfg.busy_timeout_ms = st.get("busy_timeout_ms", cfg.busy_timeout_ms).asInt();
  }
  if (const char* env_db = std::getenv("SIGNSPEAK_DB_PATH"); env_db && *env_db) {
    cfg.database_path = env_db;
  }

  if (const auto& sec = root["security"]; sec.isObject()) {
    auto& s = cfg.security;
    s.min_password_length = sec.get("min_password_length", static_cast<Json::UInt64>(s.min_password_length)).asUInt64();
    s.max_password_length = sec.get("max_password_length", static_cast<Json::UInt64>(s.max_password_length)).asUInt64();
    s.min_username_length = sec.get("min_username_length", static_cast<Json::UInt64>(s.min_username_length)).asUInt64();
    s.max_username_length = sec.get("max_username_length", static_cast<Json::UInt64>(s.max_username_length)).asUInt64();
    s.max_failed_attempts = sec.get("max_failed_attempts", s.max_failed_attempts).asInt();
    s.lockout_seconds = sec.get("lockout_seconds", static_cast<Json::Int64>(s.lockout_seconds)).asInt64();
    s.session_ttl_seconds = sec.get("session_ttl_seconds", static_cast<Json::Int64>(s.session_ttl_seconds)).asInt64();
    s.session_token_bytes = sec.get("session_token_bytes", static_cast<Json::UInt64>(s.session_token_bytes)).asUInt64();
    s.argon2_opslimit = sec.get("argon2_opslimit", static_cast<Json::UInt64>(s.argon2_opslimit)).asUInt64();
    s.argon2_memlimit_kib = sec.get("argon2_memlimit_kib", static_cast<Json::UInt64>(s.argon2_memlimit_kib)).asUInt64();
  }

  if (const auto& def = root["defaults"]; def.isObject()) {
    auto& d = cfg.defaults;
    d.supported_languages = ReadStringArray(def["supported_languages"], d.supported_languages);
    d.supported_themes = ReadStringArray(def["supported_themes"], d.supported_themes);
    d.primary_language = def.get("primary_language", d.primary_language).asString();
    d.secondary_language = def.get("secondary_language", d.secondary_language).asString();
    d.theme_mode = def.get("theme_mode", d.theme_mode).asString();
    d.speech_speed = def.get("speech_speed", d.speech_speed).asDouble();
    d.min_speech_speed = def.get("min_speech_speed", d.min_speech_speed).asDouble();
    d.max_speech_speed = def.get("max_speech_speed", d.max_speech_speed).asDouble();
    d.dominant_hand = def.get("dominant_hand", d.dominant_hand).asString();
    d.auto_speak = def.get("auto_speak", d.auto_speak).asBool();
    d.haptics = def.get("haptics", d.haptics).asBool();
    d.show_bilingual_subtitle = def.get("show_bilingual_subtitle", d.show_bilingual_subtitle).asBool();
  }

  if (const auto& isl = root["isl"]; isl.isObject()) {
    auto& i = cfg.isl;
    i.phrases_path = isl.get("phrases_path", i.phrases_path).asString();
    i.lexicon_path = isl.get("lexicon_path", i.lexicon_path).asString();
    i.i18n_path = isl.get("i18n_path", i.i18n_path).asString();
    i.weights_path = isl.get("weights_path", i.weights_path).asString();
    i.labels_path = isl.get("labels_path", i.labels_path).asString();
    i.sequence_length = isl.get("sequence_length", static_cast<Json::UInt64>(i.sequence_length)).asUInt64();
    i.feature_dim = isl.get("feature_dim", static_cast<Json::UInt64>(i.feature_dim)).asUInt64();
    i.min_clip_frames = isl.get("min_clip_frames", static_cast<Json::UInt64>(i.min_clip_frames)).asUInt64();
    i.max_clip_frames = isl.get("max_clip_frames", static_cast<Json::UInt64>(i.max_clip_frames)).asUInt64();
    i.mirror_selfie_hands = isl.get("mirror_selfie_hands", i.mirror_selfie_hands).asBool();
    i.min_confidence = isl.get("min_confidence", i.min_confidence).asFloat();
    i.debounce_frames = isl.get("debounce_frames", i.debounce_frames).asInt();
    i.max_gloss_sequence = isl.get("max_gloss_sequence", static_cast<Json::UInt64>(i.max_gloss_sequence)).asUInt64();
    i.filter_min_cutoff = isl.get("filter_min_cutoff", i.filter_min_cutoff).asFloat();
    i.filter_beta = isl.get("filter_beta", i.filter_beta).asFloat();
    i.filter_d_cutoff = isl.get("filter_d_cutoff", i.filter_d_cutoff).asFloat();
    i.min_landmark_visibility = isl.get("min_landmark_visibility", i.min_landmark_visibility).asFloat();
  }

  if (const auto& al = root["alerts"]; al.isObject()) {
    auto& a = cfg.alerts;
    a.cooldown_seconds = al.get("cooldown_seconds", static_cast<Json::Int64>(a.cooldown_seconds)).asInt64();
    a.hold_duration_ms = al.get("hold_duration_ms", a.hold_duration_ms).asInt();
    a.min_hold_duration_ms = al.get("min_hold_duration_ms", a.min_hold_duration_ms).asInt();
    a.max_hold_duration_ms = al.get("max_hold_duration_ms", a.max_hold_duration_ms).asInt();
    a.default_country_code = al.get("default_country_code", a.default_country_code).asString();
    a.emergency_number = al.get("emergency_number", a.emergency_number).asString();
    a.min_guardian_name_length =
        al.get("min_guardian_name_length", static_cast<Json::UInt64>(a.min_guardian_name_length)).asUInt64();
    a.max_guardian_name_length =
        al.get("max_guardian_name_length", static_cast<Json::UInt64>(a.max_guardian_name_length)).asUInt64();
  }

  // Sanity-check key invariants early instead of failing mid-session.
  if (cfg.security.min_password_length < 8 || cfg.security.session_token_bytes < 16 ||
      cfg.security.max_failed_attempts < 1 || cfg.security.argon2_memlimit_kib < 8192) {
    return Result<AppConfig>::Fail(ErrorCode::kConfigError, "Insecure security configuration.");
  }
  if (cfg.alerts.min_hold_duration_ms < 1000 ||
      cfg.alerts.max_hold_duration_ms > 10000 ||
      cfg.alerts.hold_duration_ms < cfg.alerts.min_hold_duration_ms ||
      cfg.alerts.hold_duration_ms > cfg.alerts.max_hold_duration_ms ||
      cfg.alerts.cooldown_seconds < 0) {
    return Result<AppConfig>::Fail(ErrorCode::kConfigError, "Invalid alerts configuration.");
  }
  if (!Contains(cfg.defaults.supported_languages, cfg.defaults.primary_language) ||
      !Contains(cfg.defaults.supported_themes, cfg.defaults.theme_mode)) {
    return Result<AppConfig>::Fail(ErrorCode::kConfigError, "Default locale or theme unsupported.");
  }
  return Result<AppConfig>::Ok(std::move(cfg));
}

}  // namespace signspeak
