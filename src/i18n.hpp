// Interface translations. The English text is the key, like in gettext: code and
// data stay readable, and a text without a translation simply shows in English.
#pragma once

#include <initializer_list>
#include <string>
#include <vector>

namespace lik {

struct Language {
    const char* code;  // ISO 639-1
    const char* name;  // in the language itself
};
const std::vector<Language>& languages();

void set_language(int index);              // out of range selects English
int current_language();
int find_language(const std::string& code);  // -1 if unknown

// Translate, fill {0}, {1}, ... and use Windows line breaks. Result is UTF-8.
std::string T(const std::string& en, std::initializer_list<std::string> args = {});

// Long help texts, also keys for T().
extern const char* const HELP_APPS;
extern const char* const HELP_STIK_INSTALL;
extern const char* const HELP_STIK_USE;
extern const char* const HELP_CM8_SETUP;
extern const char* const HELP_PALERA1N;
extern const char* const HELP_PALEN1X;

// For the self-tests: one row per text, one column per language, English first.
const std::vector<std::vector<const char*>>& translation_table();

}  // namespace lik
