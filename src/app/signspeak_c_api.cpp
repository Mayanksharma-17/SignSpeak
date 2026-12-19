#include "app/signspeak_c_api.h"

#include <json/json.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>

#include "app/signspeak_app.hpp"

struct SignSpeakHandle {
  std::unique_ptr<signspeak::SignSpeakApp> app;
  std::mutex mu;  // Serializes access safely across HTTP worker threads or JNI callers.
};

namespace {

char* DupString(const std::string& s) {
  char* buf = static_cast<char*>(std::malloc(s.size() + 1));
  if (!buf) return nullptr;
  std::memcpy(buf, s.c_str(), s.size() + 1);
  return buf;
}

std::string Serialize(const Json::Value& v) {
  Json::StreamWriterBuilder w;
  w["indentation"] = "";
  return Json::writeString(w, v);
}

std::string ErrorName(signspeak::ErrorCode code) {
  switch (code) {
    case signspeak::ErrorCode::kOk: return "ok";
    case signspeak::ErrorCode::kConfigError: return "config_error";
    case signspeak::ErrorCode::kStorageError: return "storage_error";
    case signspeak::ErrorCode::kValidationError: return "validation_error";
    case signspeak::ErrorCode::kUnauthorized: return "unauthorized";
    case signspeak::ErrorCode::kLockedOut: return "locked_out";
    case signspeak::ErrorCode::kConflict: return "conflict";
    case signspeak::ErrorCode::kNotFound: return "not_found";
    case signspeak::ErrorCode::kCryptoError: return "crypto_error";
  }
  return "unknown_error";
}

Json::Value FailJson(const signspeak::Error& err) {
  Json::Value out;
  out["ok"] = false;
  out["error_code"] = ErrorName(err.code);
  out["error"] = err.message;
  return out;
}

Json::Value PrefsToJson(const signspeak::UserPreferences& p) {
  Json::Value out;
  out["primary_language"] = p.primary_language;
  out["secondary_language"] = p.secondary_language;
  out["theme_mode"] = p.theme_mode;
  out["speech_speed"] = p.speech_speed;
  out["dominant_hand"] = p.dominant_hand;
  out["auto_speak"] = p.auto_speak;
  out["haptics"] = p.haptics;
  out["show_bilingual_subtitle"] = p.show_bilingual_subtitle;
  out["onboarding_complete"] = p.onboarding_complete;
  out["help_hold_ms"] = p.help_hold_ms;
  return out;
}

std::string StateName(signspeak::isl::TrackingState st) {
  switch (st) {
    case signspeak::isl::TrackingState::kIdle: return "idle";
    case signspeak::isl::TrackingState::kTracking: return "tracking";
    case signspeak::isl::TrackingState::kSignLocked: return "sign_locked";
    case signspeak::isl::TrackingState::kLowConfidence: return "low_confidence";
  }
  return "idle";
}

Json::Value SnapshotToJson(const signspeak::isl::TranslationSnapshot& s) {
  Json::Value out;
  out["ok"] = true;
  out["left_hand_ok"] = s.left_hand_ok;
  out["right_hand_ok"] = s.right_hand_ok;
  out["inference_ms"] = s.inference_ms;
  out["confidence"] = s.confidence;
  out["frames_buffered"] = static_cast<Json::UInt64>(s.frames_buffered);
  out["state"] = StateName(s.state);
  out["primary_text"] = s.primary_text;
  out["secondary_text"] = s.secondary_text;
  out["primary_lang"] = s.primary_lang;
  out["category"] = s.category;
  out["sentence_complete"] = s.sentence_complete;
  Json::Value tokens(Json::arrayValue);
  for (const auto& t : s.gloss_tokens) tokens.append(t);
  out["gloss_tokens"] = tokens;
  Json::Value topk(Json::arrayValue);
  for (const auto& c : s.top_k) {
    Json::Value item;
    item["label"] = c.label;
    item["confidence"] = c.confidence;
    topk.append(item);
  }
  out["top_k"] = topk;
  return out;
}

void ParseHand(const Json::Value& arr, signspeak::isl::HandLandmarks& hand) {
  if (!arr.isArray() || arr.size() < signspeak::isl::kHandLandmarkCount) {
    hand.present = false;
    hand.visibility = 0.0f;
    return;
  }
  hand.present = true;
  hand.visibility = 1.0f;
  for (std::size_t i = 0; i < signspeak::isl::kHandLandmarkCount; ++i) {
    const auto& pt = arr[static_cast<Json::ArrayIndex>(i)];
    if (pt.isArray() && pt.size() >= 3) {
      hand.points[i] = {pt[0].asFloat(), pt[1].asFloat(), pt[2].asFloat()};
    }
  }
}

}  // namespace

extern "C" {

SignSpeakHandle* ss_create(const char* config_path) {
  if (!config_path) return nullptr;
  auto res = signspeak::SignSpeakApp::Create(config_path);
  if (!res) return nullptr;
  auto* h = new SignSpeakHandle();
  h->app = std::move(res.value());
  return h;
}

void ss_destroy(SignSpeakHandle* h) { delete h; }

char* ss_call_json(SignSpeakHandle* h, const char* request_json) {
  Json::Value out;
  if (!h || !h->app || !request_json) {
    out["ok"] = false;
    out["error"] = "Invalid handle or request.";
    return DupString(Serialize(out));
  }

  Json::Value req;
  Json::CharReaderBuilder rb;
  std::string errs;
  std::istringstream iss(request_json);
  if (!Json::parseFromStream(rb, iss, &req, &errs) || !req.isObject()) {
    out["ok"] = false;
    out["error"] = "Malformed JSON request.";
    return DupString(Serialize(out));
  }

  std::lock_guard<std::mutex> lock(h->mu);
  auto& app = *h->app;
  const std::string action = req.get("action", "").asString();
  const std::string token = req.get("token", "").asString();

  if (action == "bootstrap") {
    out["ok"] = true;
    out["app_name"] = app.config().app_name;
    out["version"] = app.config().app_version;
    out["default_primary"] = app.config().defaults.primary_language;
    out["default_theme"] = app.config().defaults.theme_mode;
    out["debounce_frames"] = app.config().isl.debounce_frames;
    out["default_hold_ms"] = app.config().alerts.hold_duration_ms;
    out["emergency_number"] = app.config().alerts.emergency_number;
    out["model_loaded"] = app.IsModelLoaded();
    out["model_classes"] = static_cast<Json::UInt64>(app.ModelLabels().size());
    out["mirror_selfie_hands"] = app.config().isl.mirror_selfie_hands;
    out["min_clip_frames"] = static_cast<Json::UInt64>(app.config().isl.min_clip_frames);
    out["sequence_length"] = static_cast<Json::UInt64>(app.config().isl.sequence_length);
    Json::Value quick(Json::arrayValue);
    for (const auto& p : app.QuickSpeakPhrases()) {
      Json::Value item;
      item["id"] = p.id;
      item["ta"] = p.ta;
      item["en"] = p.en;
      item["category"] = p.category;
      quick.append(item);
    }
    out["quick_speak"] = quick;
    Json::Value lex(Json::arrayValue);
    const auto& lexicon = app.Lexicon();
    for (const auto& lbl : app.ModelLabels()) {
      Json::Value entry;
      entry["gloss"] = lbl;
      auto it = lexicon.find(lbl);
      if (it != lexicon.end()) {
        entry["ta"] = it->second.ta;
        entry["en"] = it->second.en;
        entry["category"] = it->second.category;
      } else {
        entry["ta"] = lbl;
        entry["en"] = lbl;
        entry["category"] = "daily";
      }
      lex.append(entry);
    }
    out["lexicon"] = lex;
    return DupString(Serialize(out));
  }

  if (action == "labels") {
    const std::string lang = req.get("lang", app.config().defaults.primary_language).asString();
    const char* keys[] = {"app_tagline", "offline_badge", "start_camera", "speak",
                          "flip_listener", "choose_primary_language", "sign_in", "sign_up",
                          "theme_dark", "theme_light", "nav_translate", "nav_history",
                          "nav_settings", "help_button", "help_hold_hint",
                          "guardian_name", "guardian_phone", "bystander_help_title",
                          "perm_title", "perm_camera", "perm_sms", "perm_location",
                          "perm_mic", "perm_continue"};
    out["ok"] = true;
    Json::Value map;
    for (const char* k : keys) map[k] = app.Label(k, lang);
    out["labels"] = map;
    return DupString(Serialize(out));
  }

  if (action == "signup") {
    const std::string g_name = req.get("guardian_name", "").asString();
    const std::string g_phone = req.get("guardian_phone", "").asString();
    auto r = app.SignupWithGuardian(req.get("username", "").asString(),
                                    req.get("email", "").asString(),
                                    req.get("password", "").asString(), g_name, g_phone);
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    out["user_id"] = static_cast<Json::Int64>(r.value());
    return DupString(Serialize(out));
  }

  if (action == "get_guardian") {
    auto r = app.GetGuardian(token);
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    Json::Value g;
    g["id"] = static_cast<Json::Int64>(r.value().id);
    g["name"] = r.value().name;
    g["phone"] = r.value().phone;
    out["guardian"] = g;
    return DupString(Serialize(out));
  }

  if (action == "update_guardian") {
    auto r = app.UpdateGuardian(token, req.get("name", "").asString(),
                                req.get("phone", "").asString());
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    Json::Value g;
    g["id"] = static_cast<Json::Int64>(r.value().id);
    g["name"] = r.value().name;
    g["phone"] = r.value().phone;
    out["guardian"] = g;
    return DupString(Serialize(out));
  }

  if (action == "trigger_help") {
    signspeak::LocationSnapshot loc;
    if (req["latitude"].isNumeric() && req["longitude"].isNumeric()) {
      loc.has_fix = true;
      loc.latitude = req["latitude"].asDouble();
      loc.longitude = req["longitude"].asDouble();
      if (req["accuracy_m"].isNumeric()) loc.accuracy_m = req["accuracy_m"].asFloat();
      loc.is_stale = req.get("location_stale", false).asBool();
    }
    auto r = app.TriggerHelpAlert(token, loc, req.get("location_text", "").asString());
    if (!r) return DupString(Serialize(FailJson(r.error())));
    const auto& a = r.value();
    out["ok"] = true;
    out["alert_id"] = static_cast<Json::Int64>(a.alert_id);
    out["guardian_name"] = a.guardian_name;
    out["guardian_phone"] = a.guardian_phone;
    out["emergency_number"] = a.emergency_number;
    out["channel"] = a.channel;
    out["status"] = a.status;
    out["message_ta"] = a.message_ta;
    out["message_en"] = a.message_en;
    out["location_text"] = a.location_text;
    out["location_status"] = a.location_status;
    out["sms_preview"] = a.sms_preview;
    out["sms_uri"] = a.sms_uri;
    return DupString(Serialize(out));
  }

  if (action == "alert_history") {
    auto r = app.GetAlertHistory(token, req.get("limit", 20).asInt());
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    Json::Value items(Json::arrayValue);
    for (const auto& a : r.value()) {
      Json::Value it;
      it["id"] = static_cast<Json::Int64>(a.id);
      it["channel"] = a.channel;
      it["status"] = a.status;
      it["guardian_phone"] = a.guardian_phone;
      it["message_ta"] = a.message_ta;
      it["message_en"] = a.message_en;
      it["location_text"] = a.location_text;
      it["created_at"] = static_cast<Json::Int64>(a.created_at);
      items.append(it);
    }
    out["items"] = items;
    return DupString(Serialize(out));
  }

  if (action == "login") {
    auto r = app.Login(req.get("login", "").asString(), req.get("password", "").asString());
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    out["user_id"] = static_cast<Json::Int64>(r.value().user_id);
    out["username"] = r.value().username;
    out["token"] = r.value().token;
    out["expires_at"] = static_cast<Json::Int64>(r.value().expires_at);
    out["onboarding_required"] = r.value().onboarding_required;
    return DupString(Serialize(out));
  }

  if (action == "logout") {
    auto r = app.Logout(token);
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    return DupString(Serialize(out));
  }

  if (action == "onboard") {
    auto r = app.CompleteOnboarding(token, req.get("primary_language", "ta").asString());
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    out["preferences"] = PrefsToJson(r.value());
    return DupString(Serialize(out));
  }

  if (action == "get_prefs") {
    auto r = app.GetPreferences(token);
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    out["preferences"] = PrefsToJson(r.value());
    return DupString(Serialize(out));
  }

  if (action == "update_prefs") {
    auto cur = app.GetPreferences(token);
    if (!cur) return DupString(Serialize(FailJson(cur.error())));
    auto p = cur.value();
    if (req.isMember("primary_language")) p.primary_language = req["primary_language"].asString();
    if (req.isMember("theme_mode")) p.theme_mode = req["theme_mode"].asString();
    if (req.isMember("speech_speed")) p.speech_speed = req["speech_speed"].asDouble();
    if (req.isMember("dominant_hand")) p.dominant_hand = req["dominant_hand"].asString();
    if (req.isMember("auto_speak")) p.auto_speak = req["auto_speak"].asBool();
    if (req.isMember("haptics")) p.haptics = req["haptics"].asBool();
    if (req.isMember("show_bilingual_subtitle")) {
      p.show_bilingual_subtitle = req["show_bilingual_subtitle"].asBool();
    }
    if (req.isMember("help_hold_ms")) {
      p.help_hold_ms = req["help_hold_ms"].asInt();
    }
    auto r = app.UpdatePreferences(token, p);
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    out["preferences"] = PrefsToJson(r.value());
    return DupString(Serialize(out));
  }

  if (action == "predict_landmarks") {
    signspeak::isl::LandmarkFrame frame;
    frame.timestamp_ms = req.get("timestamp_ms", 0).asInt64();
    ParseHand(req["left_hand"], frame.left_hand);
    ParseHand(req["right_hand"], frame.right_hand);
    const auto& head = req["pose_head"];
    if (head.isArray() && head.size() >= signspeak::isl::kPoseHeadLandmarkCount) {
      for (std::size_t i = 0; i < signspeak::isl::kPoseHeadLandmarkCount; ++i) {
        const auto& pt = head[static_cast<Json::ArrayIndex>(i)];
        if (pt.isArray() && pt.size() >= 3) {
          frame.pose_head_valid[i] = true;
          frame.pose_head[i] = {pt[0].asFloat(), pt[1].asFloat(), pt[2].asFloat()};
        }
      }
    }
    const auto& ls = req["left_shoulder"];
    const auto& rs = req["right_shoulder"];
    if (ls.isArray() && ls.size() >= 3 && rs.isArray() && rs.size() >= 3) {
      frame.shoulders_valid = true;
      frame.left_shoulder = {ls[0].asFloat(), ls[1].asFloat(), ls[2].asFloat()};
      frame.right_shoulder = {rs[0].asFloat(), rs[1].asFloat(), rs[2].asFloat()};
    }
    const bool swap_hands = req.get("swap_hands", app.config().isl.mirror_selfie_hands).asBool();
    auto r = app.SubmitLandmarkFrame(token, frame, swap_hands);
    if (!r) return DupString(Serialize(FailJson(r.error())));
    return DupString(Serialize(SnapshotToJson(r.value())));
  }

  if (action == "commit_sentence") {
    auto r = app.CommitActiveSentence(token);
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    out["id"] = static_cast<Json::Int64>(r.value().id);
    return DupString(Serialize(out));
  }

  if (action == "submit_gloss") {
    const std::string gloss = req.get("gloss", "").asString();
    const float conf = req.get("confidence", 0.92f).asFloat();
    const int repeat = std::max(1, std::min(10, req.get("repeat", 4).asInt()));
    signspeak::Result<signspeak::isl::TranslationSnapshot> last =
        signspeak::Result<signspeak::isl::TranslationSnapshot>::Fail(
            signspeak::ErrorCode::kValidationError, "No frames");
    for (int i = 0; i < repeat; ++i) {
      last = app.SubmitGlossCandidate(token, gloss, conf, req.get("left_hand_ok", true).asBool(),
                                      req.get("right_hand_ok", true).asBool(),
                                      req.get("inference_ms", 16.0f).asFloat());
      if (!last) return DupString(Serialize(FailJson(last.error())));
    }
    return DupString(Serialize(SnapshotToJson(last.value())));
  }

  if (action == "reset_sentence") {
    auto r = app.ResetActiveSentence(token);
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    return DupString(Serialize(out));
  }

  if (action == "history") {
    auto r = app.GetHistory(token, req.get("saved_only", false).asBool(), req.get("limit", 50).asInt());
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    Json::Value items(Json::arrayValue);
    for (const auto& row : r.value()) {
      Json::Value it;
      it["id"] = static_cast<Json::Int64>(row.id);
      it["gloss_csv"] = row.gloss_csv;
      it["primary_text"] = row.primary_text;
      it["secondary_text"] = row.secondary_text;
      it["primary_lang"] = row.primary_lang;
      it["confidence"] = row.confidence;
      it["saved"] = row.saved;
      it["category"] = row.category;
      it["created_at"] = static_cast<Json::Int64>(row.created_at);
      items.append(it);
    }
    out["items"] = items;
    return DupString(Serialize(out));
  }

  if (action == "set_saved") {
    auto r = app.SetSaved(token, req.get("id", 0).asInt64(), req.get("saved", false).asBool());
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    return DupString(Serialize(out));
  }

  if (action == "delete_history") {
    auto r = app.DeleteHistoryItem(token, req.get("id", 0).asInt64());
    if (!r) return DupString(Serialize(FailJson(r.error())));
    out["ok"] = true;
    return DupString(Serialize(out));
  }

  out["ok"] = false;
  out["error_code"] = "unknown_action";
  out["error"] = "Unknown action: " + action;
  return DupString(Serialize(out));
}

void ss_free_string(char* str) { std::free(str); }

}  // extern "C"
