#include "isl/translator.hpp"

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <fstream>

namespace signspeak::isl {

GlossTranslator::GlossTranslator(const IslConfig& cfg) : cfg_(cfg) {}

std::string GlossTranslator::NormalizeToken(std::string s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    if (c == '_' || c == ' ' || c == '-') continue;
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

Result<void> GlossTranslator::LoadVocabulary(const std::string& phrases_path) {
  std::ifstream file(phrases_path);
  if (!file.is_open()) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Cannot open phrases file: " + phrases_path);
  }
  Json::Value root;
  Json::CharReaderBuilder builder;
  std::string errs;
  if (!Json::parseFromStream(builder, file, &root, &errs) || !root["phrases"].isArray()) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Invalid phrases JSON: " + errs);
  }

  phrases_.clear();
  for (const auto& item : root["phrases"]) {
    PhraseEntry e;
    e.id = item.get("id", "").asString();
    e.ta = item.get("ta", "").asString();
    e.en = item.get("en", "").asString();
    e.category = item.get("category", "daily").asString();
    e.quick_speak = item.get("quick_speak", false).asBool();
    if (item["gloss"].isArray()) {
      for (const auto& g : item["gloss"]) {
        if (g.isString()) e.gloss.push_back(NormalizeToken(g.asString()));
      }
    }
    if (!e.id.empty() && !e.gloss.empty() && !e.ta.empty() && !e.en.empty()) {
      phrases_.push_back(std::move(e));
    }
  }
  return Result<void>::Ok();
}

Result<void> GlossTranslator::LoadLexicon(const std::string& lexicon_path) {
  std::ifstream file(lexicon_path);
  if (!file.is_open()) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Cannot open lexicon JSON: " + lexicon_path);
  }
  Json::Value root;
  Json::CharReaderBuilder builder;
  std::string errs;
  if (!Json::parseFromStream(builder, file, &root, &errs) || !root["signs"].isObject()) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Invalid lexicon JSON: " + errs);
  }

  lexicon_.clear();
  spelled_words_.clear();
  const auto& signs = root["signs"];
  for (const auto& key : signs.getMemberNames()) {
    const auto& obj = signs[key];
    if (!obj.isObject()) continue;
    LexiconWord w;
    w.ta = obj.get("ta", "").asString();
    w.en = obj.get("en", "").asString();
    w.category = obj.get("category", "daily").asString();
    if (!w.ta.empty() && !w.en.empty()) {
      lexicon_[NormalizeToken(key)] = std::move(w);
    }
  }
  const auto& spelled = root["spelled_words"];
  if (spelled.isObject()) {
    for (const auto& key : spelled.getMemberNames()) {
      const auto& obj = spelled[key];
      if (!obj.isObject()) continue;
      LexiconWord w;
      w.ta = obj.get("ta", "").asString();
      w.en = obj.get("en", "").asString();
      w.category = obj.get("category", "daily").asString();
      if (!w.ta.empty() && !w.en.empty()) {
        spelled_words_[NormalizeToken(key)] = std::move(w);
      }
    }
  }
  return Result<void>::Ok();
}

Result<void> GlossTranslator::LoadI18n(const std::string& i18n_path) {
  std::ifstream file(i18n_path);
  if (!file.is_open()) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Cannot open i18n file: " + i18n_path);
  }
  Json::Value root;
  Json::CharReaderBuilder builder;
  std::string errs;
  if (!Json::parseFromStream(builder, file, &root, &errs) || !root["strings"].isObject()) {
    return Result<void>::Fail(ErrorCode::kConfigError, "Invalid i18n JSON: " + errs);
  }

  i18n_.clear();
  const auto& strings = root["strings"];
  for (const auto& key : strings.getMemberNames()) {
    const auto& locales = strings[key];
    if (!locales.isObject()) continue;
    for (const auto& lang : locales.getMemberNames()) {
      i18n_[key][lang] = locales[lang].asString();
    }
  }
  return Result<void>::Ok();
}

std::string GlossTranslator::PickText(const PhraseEntry& entry, const std::string& lang) {
  return lang == "ta" ? entry.ta : entry.en;
}

const PhraseEntry* GlossTranslator::MatchSequence() const {
  if (sequence_.empty()) return nullptr;
  for (const auto& p : phrases_) {
    if (p.gloss == sequence_) return &p;
  }
  // Check trailing suffix match (e.g., last 2 signs form a known phrase).
  if (sequence_.size() >= 2) {
    std::vector<std::string> tail(sequence_.end() - 2, sequence_.end());
    for (const auto& p : phrases_) {
      if (p.gloss == tail) return &p;
    }
  }
  const std::string& last = sequence_.back();
  for (const auto& p : phrases_) {
    if (p.gloss.size() == 1 && p.gloss[0] == last) return &p;
  }
  return nullptr;
}

void GlossTranslator::PopulateTextFromSequence(TranslationSnapshot& snap,
                                               const std::string& primary_lang,
                                               const std::string& secondary_lang) const {
  snap.gloss_tokens = sequence_;
  if (sequence_.empty()) return;

  if (const PhraseEntry* matched = MatchSequence(); matched != nullptr) {
    snap.primary_text = PickText(*matched, primary_lang);
    snap.secondary_text = PickText(*matched, secondary_lang);
    snap.category = matched->category;
    snap.sentence_complete = (matched->gloss == sequence_);
    return;
  }

  // Assemble fingerspelled characters (1-9, A-Z) seamlessly into words/numbers when all tokens are 1 char.
  bool all_single_chars = !sequence_.empty();
  for (const auto& tok : sequence_) {
    if (tok.size() != 1) {
      all_single_chars = false;
      break;
    }
  }
  if (all_single_chars) {
    std::string word_en;
    for (const auto& tok : sequence_) {
      word_en.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(tok[0]))));
    }
    const std::string word_key = NormalizeToken(word_en);
    if (auto sit = spelled_words_.find(word_key); sit != spelled_words_.end()) {
      snap.primary_text = (primary_lang == "ta") ? sit->second.ta : sit->second.en;
      snap.secondary_text = (secondary_lang == "ta") ? sit->second.ta : sit->second.en;
      snap.category = sit->second.category;
      snap.sentence_complete = true;
      return;
    }
    std::string ta_text = word_en;
    std::string cat = "letter";
    if (sequence_.size() == 1) {
      if (auto it = lexicon_.find(sequence_[0]); it != lexicon_.end()) {
        ta_text = it->second.ta + " (" + word_en + ")";
        cat = it->second.category;
      }
    }
    snap.primary_text = (primary_lang == "ta") ? ta_text : word_en;
    snap.secondary_text = (secondary_lang == "ta") ? ta_text : word_en;
    snap.category = cat;
    snap.sentence_complete = false;
    return;
  }

  // Multi-word lexicon fallback.
  std::string ta_joined;
  std::string en_joined;
  std::string cat = "daily";
  for (const auto& tok : sequence_) {
    auto it = lexicon_.find(tok);
    const std::string ta_w = (it != lexicon_.end()) ? it->second.ta : tok;
    const std::string en_w = (it != lexicon_.end()) ? it->second.en : tok;
    if (it != lexicon_.end() && it->second.category != "daily") cat = it->second.category;
    if (!ta_joined.empty()) ta_joined += ' ';
    if (!en_joined.empty()) en_joined += ' ';
    ta_joined += ta_w;
    en_joined += en_w;
  }
  snap.primary_text = (primary_lang == "ta") ? ta_joined : en_joined;
  snap.secondary_text = (secondary_lang == "ta") ? ta_joined : en_joined;
  snap.category = cat;
  snap.sentence_complete = false;
}

TranslationSnapshot GlossTranslator::CurrentSnapshot(const std::string& primary_lang,
                                                     const std::string& secondary_lang) const {
  TranslationSnapshot snap;
  snap.primary_lang = primary_lang;
  PopulateTextFromSequence(snap, primary_lang, secondary_lang);
  return snap;
}

TranslationSnapshot GlossTranslator::PushGlossCandidate(const std::string& raw_gloss,
                                                        float confidence, bool left_hand_ok,
                                                        bool right_hand_ok, float inference_ms,
                                                        const std::string& primary_lang,
                                                        const std::string& secondary_lang) {
  TranslationSnapshot snap;
  snap.left_hand_ok = left_hand_ok;
  snap.right_hand_ok = right_hand_ok;
  snap.inference_ms = inference_ms;
  snap.confidence = confidence;
  snap.primary_lang = primary_lang;

  const std::string gloss = NormalizeToken(raw_gloss);
  if (gloss.empty() || (!left_hand_ok && !right_hand_ok)) {
    candidate_streak_ = 0;
    snap.state = TrackingState::kIdle;
    PopulateTextFromSequence(snap, primary_lang, secondary_lang);
    return snap;
  }

  if (confidence < cfg_.min_confidence) {
    candidate_streak_ = 0;
    snap.state = TrackingState::kLowConfidence;
    PopulateTextFromSequence(snap, primary_lang, secondary_lang);
    return snap;
  }

  // Require consecutive agreeing frames before committing a gloss (prevents transition noise).
  if (gloss == candidate_gloss_) {
    ++candidate_streak_;
  } else {
    candidate_gloss_ = gloss;
    candidate_streak_ = 1;
  }

  snap.state = TrackingState::kTracking;
  bool committed_new_token = false;
  if (candidate_streak_ >= cfg_.debounce_frames) {
    if (sequence_.empty() || sequence_.back() != gloss) {
      if (sequence_.size() >= cfg_.max_gloss_sequence) sequence_.erase(sequence_.begin());
      sequence_.push_back(gloss);
      committed_new_token = true;
    }
    snap.state = TrackingState::kSignLocked;
  }

  PopulateTextFromSequence(snap, primary_lang, secondary_lang);
  if (!committed_new_token) snap.sentence_complete = false;
  return snap;
}

void GlossTranslator::Reset() {
  candidate_gloss_.clear();
  candidate_streak_ = 0;
  sequence_.clear();
}

std::vector<PhraseEntry> GlossTranslator::QuickSpeakPhrases() const {
  std::vector<PhraseEntry> out;
  for (const auto& p : phrases_) {
    if (p.quick_speak) out.push_back(p);
  }
  return out;
}

std::string GlossTranslator::LocalizedLabel(const std::string& key, const std::string& lang) const {
  const auto it = i18n_.find(key);
  if (it == i18n_.end()) return key;
  if (const auto lit = it->second.find(lang); lit != it->second.end()) return lit->second;
  if (const auto eit = it->second.find("en"); eit != it->second.end()) return eit->second;
  return key;
}

}  // namespace signspeak::isl
