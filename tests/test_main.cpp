#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

#include "alerts/alert_transport.hpp"
#include "app/signspeak_app.hpp"
#include "isl/gru_classifier.hpp"
#include "isl/normalizer.hpp"
#include "isl/one_euro_filter.hpp"
#include "security/crypto_utils.hpp"
#include "storage/database.hpp"

using namespace signspeak;

static void Check(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "[FAIL] " << msg << "\n";
    std::exit(1);
  }
  std::cout << "[PASS] " << msg << "\n";
}

int main() {
  const std::string test_db = "/tmp/signspeak_test.db";
  std::remove(test_db.c_str());
  std::remove((test_db + "-wal").c_str());
  std::remove((test_db + "-shm").c_str());
  setenv("SIGNSPEAK_DB_PATH", test_db.c_str(), 1);

  auto app_res = SignSpeakApp::Create("config/app_config.json");
  Check(app_res.ok(), "App initializes cleanly from config/app_config.json");
  auto& app = *app_res.value();

  // 1. Validation & Argon2id signup.
  Check(!app.Signup("ab", "bad", "short").ok(), "Weak signup rejected");
  auto u1 = app.Signup("arun_isl", "arun@example.com", "SafePass123");
  Check(u1.ok(), "Valid signup succeeds with Argon2id hashing");
  Check(app.Signup("arun_isl", "arun2@example.com", "SafePass123").error().code ==
            ErrorCode::kConflict,
        "Duplicate username rejected");

  // 2. SQL injection neutralization & anti-enumeration error.
  auto sqli = app.Login("' OR 1=1 --", "anything");
  Check(!sqli.ok() && sqli.error().code == ErrorCode::kUnauthorized,
        "SQL injection attempt neutralized");

  // 3. Verify raw session token is NOT stored in SQLite (only SHA-256 hash).
  auto login_ok = app.Login("arun_isl", "SafePass123");
  Check(login_ok.ok() && login_ok.value().onboarding_required,
        "First login succeeds and requires language onboarding");
  {
    Database inspector;
    Check(inspector.Open(test_db, 1000).ok(), "Inspector DB opens");
    auto raw_lookup = inspector.FindSessionByHash(login_ok.value().token);
    Check(!raw_lookup.ok(), "Raw token is NOT stored in sessions table");
    auto hashed_lookup = inspector.FindSessionByHash(security::Sha256Hex(login_ok.value().token));
    Check(hashed_lookup.ok(), "SHA-256 hashed token IS stored in sessions table");
  }

  // 4. First-login onboarding (Tamil primary + English companion) & Dark/Light toggle.
  auto prefs = app.CompleteOnboarding(login_ok.value().token, "ta");
  Check(prefs.ok() && prefs.value().primary_language == "ta" &&
            prefs.value().secondary_language == "en" && prefs.value().onboarding_complete,
        "Onboarding sets Tamil primary with English companion");

  auto next_prefs = prefs.value();
  next_prefs.theme_mode = "light";
  next_prefs.speech_speed = 1.25;
  auto updated = app.UpdatePreferences(login_ok.value().token, next_prefs);
  Check(updated.ok() && updated.value().theme_mode == "light",
        "Light mode (Daylight Paper) persisted in Settings");

  // 5. ISL gloss debounce + SOV bilingual sentence resolution + SQLite history save.
  const std::string tok = login_ok.value().token;
  for (const std::string& g : {"HELLO", "I", "WATER", "NEED"}) {
    for (int f = 0; f < app.config().isl.debounce_frames; ++f) {
      auto s = app.SubmitGlossCandidate(tok, g, 0.94f, true, true, 16.0f);
      Check(s.ok(), "SubmitGlossCandidate succeeds");
    }
  }
  auto hist = app.GetHistory(tok, false, 10);
  Check(hist.ok() && hist.value().size() == 1 &&
            hist.value()[0].primary_text == "வணக்கம், எனக்குத் தண்ணீர் வேண்டும்." &&
            hist.value()[0].secondary_text == "Hello, I need water.",
        "Completed SOV sequence resolves to Tamil primary + English secondary in history");

  // 6. Per-user isolation check.
  auto u2 = app.Signup("priya_isl", "priya@example.com", "StrongPwd99");
  Check(u2.ok(), "Second user signup succeeds");
  auto login2 = app.Login("priya@example.com", "StrongPwd99");
  Check(login2.ok(), "Second user login by email succeeds");
  auto hist2 = app.GetHistory(login2.value().token, false, 10);
  Check(hist2.ok() && hist2.value().empty(), "User 2 cannot see User 1 history");

  // 7. Brute-force lockout enforcement.
  for (int i = 0; i < app.config().security.max_failed_attempts; ++i) {
    app.Login("priya_isl", "WrongPass1");
  }
  auto locked = app.Login("priya_isl", "StrongPwd99");
  Check(!locked.ok() && locked.error().code == ErrorCode::kLockedOut,
        "Account locks out after max_failed_attempts");

  // 8. Logout revokes session immediately.
  Check(app.Logout(tok).ok(), "Logout succeeds");
  Check(!app.GetPreferences(tok).ok(), "Revoked token rejected");

  // 9. Signer-invariant normalizer + missing-hand mask + 1-Euro jitter smoothing.
  isl::LandmarkFrame f_small, f_large;
  f_small.shoulders_valid = true;
  f_small.left_shoulder = {0.0f, 0.0f, 0.0f};
  f_small.right_shoulder = {1.0f, 0.0f, 0.0f};
  f_small.right_hand = {true, 0.9f, {}};
  f_small.right_hand.points[0] = {1.5f, 0.5f, 0.0f};
  f_small.left_hand = {false, 0.2f, {}};

  f_large.shoulders_valid = true;
  f_large.left_shoulder = {2.0f, 4.0f, 0.0f};
  f_large.right_shoulder = {4.0f, 4.0f, 0.0f};
  f_large.right_hand = {true, 0.95f, {}};
  f_large.right_hand.points[0] = {5.0f, 5.0f, 0.0f};

  auto ns = isl::NormalizeFrame(f_small, 0.65f);
  auto nl = isl::NormalizeFrame(f_large, 0.65f);
  Check(!ns.left_mask && ns.right_mask, "Missing hand masked explicitly");
  Check(std::fabs(ns.right[0].x - nl.right[0].x) < 1e-4f &&
            std::fabs(ns.right[0].y - nl.right[0].y) < 1e-4f,
        "Shoulder-width normalization is signer/distance invariant");

  isl::OneEuroFilter filt(1.2f, 0.02f, 1.0f);
  const float a = filt.Filter(0.0f, 0.033f);
  const float b = filt.Filter(1.0f, 0.033f);
  Check(a == 0.0f && b > 0.0f && b < 1.0f, "One-Euro filter damps sudden spike smoothly");

  // 10. Quick-speak phrases & i18n labels load from JSON.
  Check(app.QuickSpeakPhrases().size() == 4, "4 Quick Speak phrases loaded from JSON");
  Check(app.Label("speak", "ta") == "பேசு" && app.Label("speak", "en") == "Speak",
        "Bilingual i18n labels load from JSON");

  // 11. Guardian signup validation (no orphan user created on bad guardian phone).
  auto bad_g = app.SignupWithGuardian("bad_user", "badg@example.com", "SafePass123", "Amma", "123");
  Check(!bad_g.ok() && bad_g.error().code == ErrorCode::kValidationError,
        "Invalid guardian phone rejected at signup");
  Check(!app.Login("bad_user", "SafePass123").ok(),
        "Rejected guardian signup leaves no orphan account");

  // 12. Valid guardian signup normalizes Indian 10-digit phone -> +91...
  auto u3 = app.SignupWithGuardian("karthik_isl", "karthik@example.com", "SafePass123",
                                   "Lakshmi", "9876543210");
  Check(u3.ok(), "SignupWithGuardian succeeds with 10-digit Indian phone");
  auto login3 = app.Login("karthik_isl", "SafePass123");
  Check(login3.ok(), "Guardian user logs in cleanly");
  auto g3 = app.GetGuardian(login3.value().token);
  Check(g3.ok() && g3.value().name == "Lakshmi" && g3.value().phone == "+919876543210",
        "Guardian phone normalized to +91 E.164 format");

  // 13. Privacy isolation: User 2 cannot read User 3's guardian.
  auto login2_again = app.Login("priya@example.com", "StrongPwd99");
  Check(!login2_again.ok(), "Priya remains locked out");
  auto u4 = app.Signup("divya_isl", "divya@example.com", "StrongPwd99");
  auto login4 = app.Login("divya_isl", "StrongPwd99");
  Check(u4.ok() && login4.ok() && !app.GetGuardian(login4.value().token).ok(),
        "User 4 cannot read User 3 guardian");

  // 14. TriggerHelpAlert dispatches immediately with "may be in danger" text + location + cooldown.
  struct FakeSentTransport final : AlertTransport {
    int calls = 0;
    std::string last_body;
    std::string SendSms(const std::string& /*phone*/, const std::string& body) override {
      ++calls;
      last_body = body;
      return "sent";
    }
  };
  auto mock_tx = std::make_shared<FakeSentTransport>();
  app.SetAlertTransport(mock_tx);

  LocationSnapshot live_fix{true, 12.87500, 80.08300, 18.0f, false};
  auto sos = app.TriggerHelpAlert(login3.value().token, live_fix);
  const std::string expected_url = "https://maps.google.com/?q=12.87500,80.08300";
  Check(sos.ok() && sos.value().status == "sent" && mock_tx->calls == 1 &&
            sos.value().channel == "sms" &&
            sos.value().sms_uri.rfind("sms:+919876543210?body=", 0) == 0 &&
            sos.value().message_en.find("may be in danger") != std::string::npos &&
            sos.value().location_text == expected_url &&
            sos.value().location_status == "live" &&
            sos.value().sms_preview.find(expected_url) != std::string::npos &&
            sos.value().sms_preview.find("+/-18m") != std::string::npos &&
            mock_tx->last_body == sos.value().sms_preview,
        "HELP alert dispatches immediately with danger text, live GPS Maps URL, and accuracy");
  auto sos_spam = app.TriggerHelpAlert(login3.value().token);
  Check(!sos_spam.ok() && sos_spam.error().code == ErrorCode::kLockedOut,
        "Rapid second HELP alert blocked by cooldown");
  auto alerts = app.GetAlertHistory(login3.value().token, 10);
  Check(alerts.ok() && alerts.value().size() == 1 &&
            alerts.value()[0].location_text == expected_url &&
            alerts.value()[0].status == "sent",
        "Alert history persists status and location per user");

  // 14b. Stale GPS fix & invalid NaN/out-of-range coordinates handled safely on User 4.
  Check(app.UpdateGuardian(login4.value().token, "Sister", "9876501234").ok(),
        "User 4 sets guardian for location edge tests");
  LocationSnapshot stale_fix{true, 13.08268, 80.27072, 42.0f, true};
  auto sos_stale = app.TriggerHelpAlert(login4.value().token, stale_fix);
  Check(sos_stale.ok() && sos_stale.value().location_status == "last_known" &&
            sos_stale.value().sms_preview.find("Last known location") != std::string::npos,
        "Stale GPS fix labeled honestly as last_known");

  // Out-of-range / NaN coords must never drop the SOS; fallback cleanly to unavailable.
  auto u5 = app.SignupWithGuardian("sara_isl", "sara@example.com", "SafePass123",
                                   "Brother", "9123456780");
  auto login5 = app.Login("sara_isl", "SafePass123");
  Check(u5.ok() && login5.ok(), "User 5 created for invalid GPS fallback check");
  LocationSnapshot bad_fix{true, 999.0, std::numeric_limits<double>::quiet_NaN(), 0.0f, false};
  auto sos_bad = app.TriggerHelpAlert(login5.value().token, bad_fix);
  Check(sos_bad.ok() && sos_bad.value().location_status == "unavailable" &&
            sos_bad.value().location_text.empty() &&
            sos_bad.value().sms_preview.find("Location unavailable") != std::string::npos,
        "Invalid/NaN GPS coords fall back cleanly to Location unavailable without dropping SOS");

  // 15. UpdateGuardian and help_hold_ms validation (2s–4s).
  auto ug = app.UpdateGuardian(login3.value().token, "Appa", "+919988776655");
  Check(ug.ok() && ug.value().name == "Appa" && ug.value().phone == "+919988776655",
        "UpdateGuardian persists updated contact");
  auto p3 = app.GetPreferences(login3.value().token);
  auto bad_hold = p3.value();
  bad_hold.help_hold_ms = 500;
  Check(!app.UpdatePreferences(login3.value().token, bad_hold).ok(),
        "Hold duration below 2000ms rejected");
  auto good_hold = p3.value();
  good_hold.help_hold_ms = 4000;
  Check(app.UpdatePreferences(login3.value().token, good_hold).ok(),
        "Hold duration 4000ms accepted and persisted");

  // 16. Trained 35-class BiLSTM+LSTM model + (42, 3) normalization + 35-sign TA/EN lexicon.
  Check(app.IsModelLoaded() && app.ModelLabels().size() == 35,
        "35-class BiLSTM+LSTM model weights & labels loaded in C++");
  Check(app.Lexicon().size() == 35, "All 35 signs (1-9, A-Z) loaded in Tamil/English lexicon");

  isl::FeatureExtractor feat_ex(0.65f);
  isl::LandmarkFrame lf;
  lf.image_width = 400.0f;
  lf.image_height = 400.0f;
  lf.right_hand.present = true;
  lf.right_hand.visibility = 0.95f;
  for (std::size_t i = 0; i < isl::kHandLandmarkCount; ++i) {
    lf.right_hand.points[i] = {0.2f + 0.01f * static_cast<float>(i), 0.5f, 0.0f};
  }
  std::array<float, isl::kModelFeatureDim> f126{};
  Check(feat_ex.Extract(lf, false, f126) &&
            std::fabs(f126[63]) == 0.0f && std::fabs(f126[0] + 1.0f) < 1e-3f,
        "FeatureExtractor normalizes (42, 3) single hand and keeps second hand exact 0");

  // Two hands sort by wrist X (smallest first).
  lf.left_hand.present = true;
  lf.left_hand.visibility = 0.95f;
  for (std::size_t i = 0; i < isl::kHandLandmarkCount; ++i) {
    lf.left_hand.points[i] = {0.8f - 0.01f * static_cast<float>(i), 0.5f, 0.0f};
  }
  std::array<float, isl::kModelFeatureDim> f126_two{};
  Check(feat_ex.Extract(lf, false, f126_two) && f126_two[0] < f126_two[63],
        "FeatureExtractor sorts two hands by wrist X (smallest first)");

  // Feed frame through SubmitLandmarkFrame -> real BiLSTM+LSTM forward pass executes immediately!
  auto login_m = app.Login("karthik_isl", "SafePass123");
  Check(login_m.ok(), "Login succeeds for live LSTM pipeline check");
  const std::string tok_m = login_m.value().token;
  Check(app.ResetActiveSentence(tok_m).ok(), "Reset sentence clears buffer");
  auto r_live = app.SubmitLandmarkFrame(tok_m, lf, false);
  Check(r_live.ok(), "SubmitLandmarkFrame succeeds");
  float sum_top3 = 0.0f;
  for (const auto& c : r_live.value().top_k) sum_top3 += c.confidence;
  Check(r_live.value().top_k.size() == 3 && sum_top3 > 0.0f && sum_top3 <= 1.001f &&
            r_live.value().inference_ms >= 0.0f,
        "Real C++20 BiLSTM+LSTM returns valid Top-3 softmax predictions and latency");

  // Verify fingerspelling composition ("H" + "E" + "L" + "P" -> Tamil + English HELP).
  Check(app.ResetActiveSentence(tok_m).ok(), "Reset before spelling check");
  const char* spell[] = {"H", "E", "L", "P"};
  isl::TranslationSnapshot snap_spell;
  for (const char* ch : spell) {
    for (int i = 0; i < app.config().isl.debounce_frames; ++i) {
      auto rs = app.SubmitGlossCandidate(tok_m, ch, 0.94f, true, false, 1.0f);
      Check(rs.ok(), "SubmitGlossCandidate letter");
      snap_spell = rs.value();
    }
  }
  Check(snap_spell.primary_text == "உதவி வேண்டும் (HELP)" &&
            snap_spell.secondary_text == "HELP",
        "Fingerspelled H-E-L-P resolves to Tamil HELP + English HELP");

  std::remove(test_db.c_str());
  std::remove((test_db + "-wal").c_str());
  std::remove((test_db + "-shm").c_str());
  std::cout << "\nALL SIGNPEAK BACKEND TESTS PASSED.\n";
  return 0;
}
