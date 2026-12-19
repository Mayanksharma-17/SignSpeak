#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "config/app_config.hpp"
#include "core/result.hpp"
#include "isl/isl_types.hpp"

namespace signspeak::isl {

struct LexiconWord {
  std::string ta;
  std::string en;
  std::string category = "daily";
};

/// JSON-driven ISL gloss-sequence buffer, debouncer, and bilingual (ta/en) resolver.
/// Supports curated SOV sentences (isl_phrases.json) + full 260-sign lexicon (isl_lexicon_260.json).
class GlossTranslator {
 public:
  explicit GlossTranslator(const IslConfig& cfg);

  Result<void> LoadVocabulary(const std::string& phrases_path);
  Result<void> LoadLexicon(const std::string& lexicon_path);
  Result<void> LoadI18n(const std::string& i18n_path);

  /// Feeds a single frame's predicted gloss token + confidence into the debounce buffer.
  TranslationSnapshot PushGlossCandidate(const std::string& gloss, float confidence,
                                         bool left_hand_ok, bool right_hand_ok, float inference_ms,
                                         const std::string& primary_lang,
                                         const std::string& secondary_lang);

  /// Builds a snapshot of the current active sequence without adding new frames.
  TranslationSnapshot CurrentSnapshot(const std::string& primary_lang,
                                      const std::string& secondary_lang) const;

  /// Clears active gloss buffer (e.g., after "Clear" or "End" in the UI).
  void Reset();

  /// Returns localized phrase entries marked for one-tap Quick Speak on Home.
  std::vector<PhraseEntry> QuickSpeakPhrases() const;

  /// Returns all 260 lexicon keys + localized labels for manual/autocomplete lookup.
  const std::unordered_map<std::string, LexiconWord>& Lexicon() const { return lexicon_; }

  /// Looks up a UI string by key in the requested language, falling back safely.
  std::string LocalizedLabel(const std::string& key, const std::string& lang) const;

 private:
  static std::string NormalizeToken(std::string s);
  const PhraseEntry* MatchSequence() const;
  void PopulateTextFromSequence(TranslationSnapshot& snap, const std::string& primary_lang,
                                const std::string& secondary_lang) const;
  static std::string PickText(const PhraseEntry& entry, const std::string& lang);

  IslConfig cfg_;
  std::vector<PhraseEntry> phrases_;
  std::unordered_map<std::string, LexiconWord> lexicon_;
  std::unordered_map<std::string, LexiconWord> spelled_words_;
  std::unordered_map<std::string, std::unordered_map<std::string, std::string>> i18n_;

  std::string candidate_gloss_;
  int candidate_streak_ = 0;
  std::vector<std::string> sequence_;
};

}  // namespace signspeak::isl
