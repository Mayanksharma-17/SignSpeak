#include "app/signspeak_app.hpp"

#include "security/crypto_utils.hpp"

namespace signspeak {
namespace {

std::string JoinCsv(const std::vector<std::string>& items) {
  std::string out;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i > 0) out += ',';
    out += items[i];
  }
  return out;
}

}  // namespace

SignSpeakApp::SignSpeakApp(AppConfig cfg)
    : cfg_(std::move(cfg)),
      auth_(db_, cfg_),
      prefs_(db_, cfg_.defaults, cfg_.alerts),
      extractor_(cfg_.isl.min_landmark_visibility),
      classifier_(cfg_.isl),
      translator_(cfg_.isl),
      alerts_(db_, cfg_.alerts, translator_) {}

Result<std::unique_ptr<SignSpeakApp>> SignSpeakApp::Create(const std::string& config_path) {
  auto cfg_res = LoadAppConfig(config_path);
  if (!cfg_res) {
    return Result<std::unique_ptr<SignSpeakApp>>::Fail(cfg_res.error().code,
                                                       cfg_res.error().message);
  }
  if (auto r = security::InitCrypto(); !r) {
    return Result<std::unique_ptr<SignSpeakApp>>::Fail(r.error().code, r.error().message);
  }

  auto app = std::unique_ptr<SignSpeakApp>(new SignSpeakApp(std::move(cfg_res.value())));
  if (auto r = app->db_.Open(app->cfg_.database_path, app->cfg_.busy_timeout_ms); !r) {
    return Result<std::unique_ptr<SignSpeakApp>>::Fail(r.error().code, r.error().message);
  }
  if (auto r = app->translator_.LoadVocabulary(app->cfg_.isl.phrases_path); !r) {
    return Result<std::unique_ptr<SignSpeakApp>>::Fail(r.error().code, r.error().message);
  }
  if (auto r = app->translator_.LoadLexicon(app->cfg_.isl.lexicon_path); !r) {
    return Result<std::unique_ptr<SignSpeakApp>>::Fail(r.error().code, r.error().message);
  }
  if (auto r = app->translator_.LoadI18n(app->cfg_.isl.i18n_path); !r) {
    return Result<std::unique_ptr<SignSpeakApp>>::Fail(r.error().code, r.error().message);
  }
  if (auto r = app->classifier_.Load(app->cfg_.isl.weights_path, app->cfg_.isl.labels_path); !r) {
    return Result<std::unique_ptr<SignSpeakApp>>::Fail(r.error().code, r.error().message);
  }
  return Result<std::unique_ptr<SignSpeakApp>>::Ok(std::move(app));
}

Result<int64_t> SignSpeakApp::Signup(const std::string& username, const std::string& email,
                                     std::string password) {
  return auth_.Signup(username, email, std::move(password));
}

Result<int64_t> SignSpeakApp::SignupWithGuardian(const std::string& username,
                                                 const std::string& email, std::string password,
                                                 const std::string& guardian_name,
                                                 const std::string& guardian_phone) {
  // Validate guardian before inserting user so failed validation leaves zero orphan accounts.
  auto check = alerts_.NormalizeAndValidate(guardian_name, guardian_phone);
  if (!check) {
    security::SecureClear(password);
    return Result<int64_t>::Fail(check.error().code, check.error().message);
  }
  auto uid = auth_.Signup(username, email, std::move(password));
  if (!uid) return uid;
  auto g = alerts_.SetPrimaryGuardian(uid.value(), guardian_name, guardian_phone);
  if (!g) return Result<int64_t>::Fail(g.error().code, g.error().message);
  return uid;
}

Result<GuardianRecord> SignSpeakApp::GetGuardian(const std::string& token) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) return Result<GuardianRecord>::Fail(uid.error().code, uid.error().message);
  return alerts_.GetPrimaryGuardian(uid.value());
}

Result<GuardianRecord> SignSpeakApp::UpdateGuardian(const std::string& token,
                                                    const std::string& name,
                                                    const std::string& phone) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) return Result<GuardianRecord>::Fail(uid.error().code, uid.error().message);
  return alerts_.SetPrimaryGuardian(uid.value(), name, phone);
}

void SignSpeakApp::SetAlertTransport(std::shared_ptr<AlertTransport> transport) {
  alerts_.SetTransport(std::move(transport));
}

Result<AlertDispatchResult> SignSpeakApp::TriggerHelpAlert(
    const std::string& token, const LocationSnapshot& location,
    const std::string& fallback_location_text) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) return Result<AlertDispatchResult>::Fail(uid.error().code, uid.error().message);
  auto user = db_.FindUserById(uid.value());
  const std::string display_name = user ? user.value().username : "SignSpeak user";
  return alerts_.TriggerSmsAlert(uid.value(), display_name, location, fallback_location_text);
}

Result<std::vector<EmergencyAlertRecord>> SignSpeakApp::GetAlertHistory(const std::string& token,
                                                                        int limit) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) {
    return Result<std::vector<EmergencyAlertRecord>>::Fail(uid.error().code, uid.error().message);
  }
  return alerts_.GetHistory(uid.value(), limit);
}

Result<AuthSession> SignSpeakApp::Login(const std::string& login, std::string password) {
  return auth_.Login(login, std::move(password));
}

Result<void> SignSpeakApp::Logout(const std::string& token) { return auth_.Logout(token); }

Result<UserPreferences> SignSpeakApp::CompleteOnboarding(const std::string& token,
                                                         const std::string& primary_lang) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) return Result<UserPreferences>::Fail(uid.error().code, uid.error().message);
  return prefs_.CompleteOnboarding(uid.value(), primary_lang);
}

Result<UserPreferences> SignSpeakApp::GetPreferences(const std::string& token) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) return Result<UserPreferences>::Fail(uid.error().code, uid.error().message);
  return prefs_.GetForUser(uid.value());
}

Result<UserPreferences> SignSpeakApp::UpdatePreferences(const std::string& token,
                                                        const UserPreferences& next) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) return Result<UserPreferences>::Fail(uid.error().code, uid.error().message);
  return prefs_.Update(uid.value(), next);
}

Result<isl::TranslationSnapshot> SignSpeakApp::SubmitLandmarkFrame(
    const std::string& token, const isl::LandmarkFrame& frame, bool swap_hands) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) {
    return Result<isl::TranslationSnapshot>::Fail(uid.error().code, uid.error().message);
  }
  auto p = prefs_.GetForUser(uid.value());
  if (!p) return Result<isl::TranslationSnapshot>::Fail(p.error().code, p.error().message);

  const bool left_ok = (swap_hands ? frame.right_hand : frame.left_hand).present;
  const bool right_ok = (swap_hands ? frame.left_hand : frame.right_hand).present;

  std::array<float, isl::kModelFeatureDim> features{};
  if (!extractor_.Extract(frame, swap_hands, features)) {
    // No hands active -> keep sequence intact but pause active clip accumulation.
    classifier_.ResetClip();
    auto snap = translator_.CurrentSnapshot(p.value().primary_language, p.value().secondary_language);
    snap.left_hand_ok = left_ok;
    snap.right_hand_ok = right_ok;
    snap.state = isl::TrackingState::kIdle;
    return Result<isl::TranslationSnapshot>::Ok(std::move(snap));
  }

  auto pred = classifier_.PushAndPredict(features);
  if (!pred.ready) {
    auto snap = translator_.CurrentSnapshot(p.value().primary_language, p.value().secondary_language);
    snap.left_hand_ok = left_ok;
    snap.right_hand_ok = right_ok;
    snap.frames_buffered = pred.frames_buffered;
    snap.state = isl::TrackingState::kTracking;
    return Result<isl::TranslationSnapshot>::Ok(std::move(snap));
  }

  auto snap = translator_.PushGlossCandidate(pred.top_label, pred.top_confidence, left_ok, right_ok,
                                             pred.inference_ms, p.value().primary_language,
                                             p.value().secondary_language);
  snap.frames_buffered = pred.frames_buffered;
  snap.top_k = std::move(pred.top_k);
  if (snap.sentence_complete && !snap.primary_text.empty()) {
    TranslationRecord rec;
    rec.user_id = uid.value();
    rec.gloss_csv = JoinCsv(snap.gloss_tokens);
    rec.primary_text = snap.primary_text;
    rec.secondary_text = snap.secondary_text;
    rec.primary_lang = snap.primary_lang;
    rec.confidence = snap.confidence;
    rec.category = snap.category;
    rec.created_at = security::NowEpochSeconds();
    db_.InsertTranslation(rec);
  }
  return Result<isl::TranslationSnapshot>::Ok(std::move(snap));
}

Result<isl::TranslationSnapshot> SignSpeakApp::SubmitGlossCandidate(
    const std::string& token, const std::string& gloss, float confidence, bool left_hand_ok,
    bool right_hand_ok, float inference_ms) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) {
    return Result<isl::TranslationSnapshot>::Fail(uid.error().code, uid.error().message);
  }
  auto p = prefs_.GetForUser(uid.value());
  if (!p) return Result<isl::TranslationSnapshot>::Fail(p.error().code, p.error().message);

  auto snap = translator_.PushGlossCandidate(gloss, confidence, left_hand_ok, right_hand_ok,
                                             inference_ms, p.value().primary_language,
                                             p.value().secondary_language);
  if (snap.sentence_complete && !snap.primary_text.empty()) {
    TranslationRecord rec;
    rec.user_id = uid.value();
    rec.gloss_csv = JoinCsv(snap.gloss_tokens);
    rec.primary_text = snap.primary_text;
    rec.secondary_text = snap.secondary_text;
    rec.primary_lang = snap.primary_lang;
    rec.confidence = snap.confidence;
    rec.category = snap.category;
    rec.created_at = security::NowEpochSeconds();
    db_.InsertTranslation(rec);
  }
  return Result<isl::TranslationSnapshot>::Ok(std::move(snap));
}

Result<TranslationRecord> SignSpeakApp::CommitActiveSentence(const std::string& token) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) return Result<TranslationRecord>::Fail(uid.error().code, uid.error().message);
  auto p = prefs_.GetForUser(uid.value());
  if (!p) return Result<TranslationRecord>::Fail(p.error().code, p.error().message);

  auto snap = translator_.CurrentSnapshot(p.value().primary_language, p.value().secondary_language);
  if (snap.gloss_tokens.empty() || snap.primary_text.empty()) {
    return Result<TranslationRecord>::Fail(ErrorCode::kValidationError, "No active sentence.");
  }

  TranslationRecord rec;
  rec.user_id = uid.value();
  rec.gloss_csv = JoinCsv(snap.gloss_tokens);
  rec.primary_text = snap.primary_text;
  rec.secondary_text = snap.secondary_text;
  rec.primary_lang = snap.primary_lang;
  rec.confidence = snap.confidence;
  rec.category = snap.category;
  rec.created_at = security::NowEpochSeconds();
  auto id_res = db_.InsertTranslation(rec);
  if (!id_res) return Result<TranslationRecord>::Fail(id_res.error().code, id_res.error().message);
  rec.id = id_res.value();
  return Result<TranslationRecord>::Ok(std::move(rec));
}

Result<void> SignSpeakApp::ResetActiveSentence(const std::string& token) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) return Result<void>::Fail(uid.error().code, uid.error().message);
  extractor_.Reset();
  classifier_.ResetClip();
  translator_.Reset();
  return Result<void>::Ok();
}

std::vector<isl::PhraseEntry> SignSpeakApp::QuickSpeakPhrases() const {
  return translator_.QuickSpeakPhrases();
}

const std::unordered_map<std::string, isl::LexiconWord>& SignSpeakApp::Lexicon() const {
  return translator_.Lexicon();
}

const std::vector<std::string>& SignSpeakApp::ModelLabels() const {
  return classifier_.labels();
}

std::string SignSpeakApp::Label(const std::string& key, const std::string& lang) const {
  return translator_.LocalizedLabel(key, lang);
}

Result<std::vector<TranslationRecord>> SignSpeakApp::GetHistory(const std::string& token,
                                                                bool saved_only, int limit) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) {
    return Result<std::vector<TranslationRecord>>::Fail(uid.error().code, uid.error().message);
  }
  return db_.ListTranslations(uid.value(), saved_only, limit);
}

Result<void> SignSpeakApp::SetSaved(const std::string& token, int64_t translation_id, bool saved) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) return Result<void>::Fail(uid.error().code, uid.error().message);
  return db_.SetTranslationSaved(uid.value(), translation_id, saved);
}

Result<void> SignSpeakApp::DeleteHistoryItem(const std::string& token, int64_t translation_id) {
  auto uid = auth_.ValidateSession(token);
  if (!uid) return Result<void>::Fail(uid.error().code, uid.error().message);
  return db_.DeleteTranslation(uid.value(), translation_id);
}

}  // namespace signspeak
