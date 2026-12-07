#pragma once

#include <string>

namespace features::stardict_dictionary {

void registerFeature();
bool hasAvailableDictionary();
bool lookupWord(const std::string& word, std::string& outDefinition);

}  // namespace features::stardict_dictionary
