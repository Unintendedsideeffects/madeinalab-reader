#include "features/stardict_dictionary/Registration.h"

#include <FeatureFlags.h>

#include "core/features/FeatureCatalog.h"

#if ENABLE_DICTIONARY_LOOKUP && ENABLE_STARDICT_DICTIONARY
#include "features/stardict_dictionary/DictionaryStore.h"
#endif

namespace features::stardict_dictionary {

void registerFeature() {}

bool hasAvailableDictionary() {
#if ENABLE_DICTIONARY_LOOKUP && ENABLE_STARDICT_DICTIONARY
  if (!core::FeatureCatalog::isEnabled("stardict_dictionary")) {
    return false;
  }
  DICTIONARIES.ensureScanned();
  return DICTIONARIES.hasActiveDictionary() || !DICTIONARIES.getEntries().empty();
#else
  return false;
#endif
}

bool lookupWord(const std::string& word, std::string& outDefinition) {
#if ENABLE_DICTIONARY_LOOKUP && ENABLE_STARDICT_DICTIONARY
  if (!core::FeatureCatalog::isEnabled("stardict_dictionary")) {
    return false;
  }
  DICTIONARIES.ensureScanned();
  if (!DICTIONARIES.hasActiveDictionary() && !DICTIONARIES.getEntries().empty()) {
    DICTIONARIES.setActiveIndex(0);
  }
  if (!DICTIONARIES.hasActiveDictionary()) {
    return false;
  }
  if (!DICTIONARIES.prepareActive()) {
    return false;
  }
  const auto res = DICTIONARIES.lookup(word, true);
  if (res.status == DictionaryLookupResult::Status::Found && !res.definition.empty()) {
    outDefinition.clear();
    if (!res.headword.empty()) {
      outDefinition += res.headword;
      if (!res.dictionaryName.empty()) {
        outDefinition += " [" + res.dictionaryName + "]";
      }
      outDefinition += " — ";
    }
    outDefinition += res.definition;
    DICTIONARIES.addHistory(res.headword.empty() ? word : res.headword);
    return true;
  }
  if (!res.suggestions.empty()) {
    outDefinition = "Not found. Did you mean: ";
    for (size_t i = 0; i < res.suggestions.size(); ++i) {
      if (i > 0) outDefinition += ", ";
      outDefinition += res.suggestions[i];
    }
    return true;
  }
  return false;
#else
  (void)word;
  (void)outDefinition;
  return false;
#endif
}

}  // namespace features::stardict_dictionary
