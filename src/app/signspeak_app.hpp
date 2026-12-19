#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "alerts/alert_service.hpp"
#include "config/app_config.hpp"
#include "core/result.hpp"
#include "isl/isl_types.hpp"
#include "isl/lstm_classifier.hpp"
#include "isl/normalizer.hpp"
#include "isl/translator.hpp"
#include "preferences/prefs_service.hpp"
#include "security/auth_service.hpp"
#include "storage/database.hpp"

namespace signspeak {

/// Single UI-agnostic backend entry point shared by the CLI demo and future Android JNI layer.
class SignSpeakApp {
 public:
  ~SignSpeakApp() = default;

  /// Loads JSON config, initializes libsodium, opens SQLite (WAL), and loads ISL/i18n tables.
  static Result<std::unique_ptr<SignSpeakApp>> Create(const std::string& config_path);

  const AppConfig& config() const { return cfg_; }

  // --- Auth & Security ---
  Result<int64_t> Signup(const std::string& username, const std::string& email,
                         std::string password);
  Result<int64_t> SignupWithGuardian(const std::string& username, const std::string& email,
                                     std::string password, const std::string& guardian_name,
                                     const std::string& guardian_phone);
  Result<AuthSession> Login(const std::string& login, std::string password);
  Result<void> Logout(const std::string& token);

  // --- Guardians & Emergency SOS SMS ---
  Result<GuardianRecord> GetGuardian(const std::string& token);
  Result<GuardianRecord> UpdateGuardian(const std::string& token, const std::string& name,
                                        const std::string& phone);
  void SetAlertTransport(std::shared_ptr<AlertTransport> transport);
  Result<AlertDispatchResult> TriggerHelpAlert(const std::string& token,
                                               const LocationSnapshot& location = {},
                                               const std::string& fallback_location_text = "");
  Result<std::vector<EmergencyAlertRecord>> GetAlertHistory(const std::string& token,
                                                            int limit = 20);

  // --- First-login Language Onboarding & Settings (Tamil primary + English, Dark/Light) ---
  Result<UserPreferences> CompleteOnboarding(const std::string& token,
                                             const std::string& primary_lang);
  Result<UserPreferences> GetPreferences(const std::string& token);
  Result<UserPreferences> UpdatePreferences(const std::string& token,
                                            const UserPreferences& next);

  // --- ISL Translation Pipeline ---
  /// Runs live LandmarkFrame -> (42, 3) normalizer -> 35-class LSTM -> bilingual snapshot.
  Result<isl::TranslationSnapshot> SubmitLandmarkFrame(const std::string& token,
                                                       const isl::LandmarkFrame& frame,
                                                       bool swap_hands);

  /// Processes a predicted gloss candidate + landmark status, saving completed sentences to SQLite.
  Result<isl::TranslationSnapshot> SubmitGlossCandidate(const std::string& token,
                                                        const std::string& gloss, float confidence,
                                                        bool left_hand_ok, bool right_hand_ok,
                                                        float inference_ms);
  /// Commits the currently active sign sequence into SQLite History on user demand.
  Result<TranslationRecord> CommitActiveSentence(const std::string& token);
  Result<void> ResetActiveSentence(const std::string& token);
  std::vector<isl::PhraseEntry> QuickSpeakPhrases() const;
  const std::unordered_map<std::string, isl::LexiconWord>& Lexicon() const;
  const std::vector<std::string>& ModelLabels() const;
  bool IsModelLoaded() const { return classifier_.is_loaded(); }
  std::string Label(const std::string& key, const std::string& lang) const;

  // --- History (strictly scoped to authenticated user) ---
  Result<std::vector<TranslationRecord>> GetHistory(const std::string& token, bool saved_only,
                                                    int limit = 50);
  Result<void> SetSaved(const std::string& token, int64_t translation_id, bool saved);
  Result<void> DeleteHistoryItem(const std::string& token, int64_t translation_id);

 private:
  explicit SignSpeakApp(AppConfig cfg);

  AppConfig cfg_;
  Database db_;
  AuthService auth_;
  PrefsService prefs_;
  isl::FeatureExtractor extractor_;
  isl::LstmClassifier classifier_;
  isl::GlossTranslator translator_;
  AlertService alerts_;
};

}  // namespace signspeak
