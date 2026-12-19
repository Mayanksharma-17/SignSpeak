#include "preferences/prefs_service.hpp"

#include <algorithm>

namespace signspeak {

PrefsService::PrefsService(Database& db, const DefaultsConfig& defaults, const AlertsConfig& alerts)
    : db_(db), defaults_(defaults), alerts_(alerts) {}

bool PrefsService::IsSupportedLanguage(const std::string& lang) const {
  return std::find(defaults_.supported_languages.begin(), defaults_.supported_languages.end(),
                   lang) != defaults_.supported_languages.end();
}

bool PrefsService::IsSupportedTheme(const std::string& theme) const {
  return std::find(defaults_.supported_themes.begin(), defaults_.supported_themes.end(), theme) !=
         defaults_.supported_themes.end();
}

std::string PrefsService::CompanionLanguage(const std::string& primary) const {
  for (const auto& lang : defaults_.supported_languages) {
    if (lang != primary) return lang;
  }
  return primary;
}

Result<UserPreferences> PrefsService::GetForUser(int64_t user_id) {
  auto res = db_.GetPreferences(user_id);
  if (res) return res;
  if (res.error().code != ErrorCode::kNotFound) return res;

  UserPreferences p;
  p.user_id = user_id;
  p.primary_language = defaults_.primary_language;
  p.secondary_language = defaults_.secondary_language;
  p.theme_mode = defaults_.theme_mode;
  p.speech_speed = defaults_.speech_speed;
  p.dominant_hand = defaults_.dominant_hand;
  p.auto_speak = defaults_.auto_speak;
  p.haptics = defaults_.haptics;
  p.show_bilingual_subtitle = defaults_.show_bilingual_subtitle;
  p.onboarding_complete = false;
  p.help_hold_ms = alerts_.hold_duration_ms;
  if (auto r = db_.UpsertPreferences(p); !r) {
    return Result<UserPreferences>::Fail(r.error().code, r.error().message);
  }
  return Result<UserPreferences>::Ok(std::move(p));
}

Result<UserPreferences> PrefsService::CompleteOnboarding(int64_t user_id,
                                                         const std::string& primary_lang) {
  if (!IsSupportedLanguage(primary_lang)) {
    return Result<UserPreferences>::Fail(ErrorCode::kValidationError, "Unsupported language.");
  }
  auto cur = GetForUser(user_id);
  if (!cur) return cur;

  UserPreferences p = cur.value();
  p.primary_language = primary_lang;
  p.secondary_language = CompanionLanguage(primary_lang);
  p.onboarding_complete = true;
  if (auto r = db_.UpsertPreferences(p); !r) {
    return Result<UserPreferences>::Fail(r.error().code, r.error().message);
  }
  return Result<UserPreferences>::Ok(std::move(p));
}

Result<UserPreferences> PrefsService::Update(int64_t user_id, const UserPreferences& next) {
  if (!IsSupportedLanguage(next.primary_language)) {
    return Result<UserPreferences>::Fail(ErrorCode::kValidationError, "Unsupported language.");
  }
  if (!IsSupportedTheme(next.theme_mode)) {
    return Result<UserPreferences>::Fail(ErrorCode::kValidationError, "Unsupported theme mode.");
  }
  if (next.speech_speed < defaults_.min_speech_speed ||
      next.speech_speed > defaults_.max_speech_speed) {
    return Result<UserPreferences>::Fail(ErrorCode::kValidationError, "Speech speed out of range.");
  }
  if (next.dominant_hand != "auto" && next.dominant_hand != "right" &&
      next.dominant_hand != "left") {
    return Result<UserPreferences>::Fail(ErrorCode::kValidationError, "Invalid dominant hand.");
  }
  if (next.help_hold_ms < alerts_.min_hold_duration_ms ||
      next.help_hold_ms > alerts_.max_hold_duration_ms) {
    return Result<UserPreferences>::Fail(ErrorCode::kValidationError,
                                         "Help hold duration out of range.");
  }

  UserPreferences clean = next;
  clean.user_id = user_id;
  clean.secondary_language = CompanionLanguage(clean.primary_language);
  if (auto r = db_.UpsertPreferences(clean); !r) {
    return Result<UserPreferences>::Fail(r.error().code, r.error().message);
  }
  return Result<UserPreferences>::Ok(std::move(clean));
}

}  // namespace signspeak
