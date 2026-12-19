#pragma once

#include <cstdint>
#include <string>

#include "config/app_config.hpp"
#include "core/result.hpp"
#include "preferences/prefs_types.hpp"
#include "storage/database.hpp"

namespace signspeak {

/// Manages per-user primary/secondary language onboarding and Settings toggles.
class PrefsService {
 public:
  PrefsService(Database& db, const DefaultsConfig& defaults, const AlertsConfig& alerts);

  Result<UserPreferences> GetForUser(int64_t user_id);

  /// Saves the user's primary language on first login and pairs the companion language.
  Result<UserPreferences> CompleteOnboarding(int64_t user_id, const std::string& primary_lang);

  /// Validates and persists theme ("dark" | "light"), language, speed, hand, and toggles.
  Result<UserPreferences> Update(int64_t user_id, const UserPreferences& next);

 private:
  bool IsSupportedLanguage(const std::string& lang) const;
  bool IsSupportedTheme(const std::string& theme) const;
  std::string CompanionLanguage(const std::string& primary) const;

  Database& db_;
  const DefaultsConfig& defaults_;
  const AlertsConfig& alerts_;
};

}  // namespace signspeak
