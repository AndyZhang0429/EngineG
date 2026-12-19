// Editor localization: language selection and UTF-8 string lookup by key.
//
// Every user-facing editor string lives in assets/json/strings_<language>.json.
// Keys use dotted, lower-case names such as
// "engineg.preferences.key_bindings.action.scene". The active language defaults to
// the "uiLanguage" field of %APPDATA%/EngineG/editor.json and falls back to
// English when that file or field is missing.
#ifndef EDITOR_STRINGS_HPP
#define EDITOR_STRINGS_HPP

#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace Strings {

enum class Language {
    English = 0,
    Chinese = 1,
    SimplifiedChinese = Chinese
};

inline constexpr Language kDefaultLanguage = Language::English;

// Loads the catalogs and the language saved in AppData. Called automatically
// on the first getString()/getLanguage() call; calling it explicitly at
// startup makes the initial language deterministic before any UI is built.
void initialize();

Language getLanguage();

// Switches the active language and (by default) saves it to AppData so the
// next editor start uses it. Pass persist=false for in-memory switches.
void setLanguage(Language language);
void setLanguage(Language language, bool persistToConfig);

const char* languageCode(Language language);
bool tryLanguageFromCode(std::string_view code, Language& language);
Language languageFromCode(std::string_view code);
const std::vector<Language>& languages();

// Returns the UTF-8 text for key in the active language. Missing translations
// fall back to English, then to the key itself so callers never crash.
std::string getString(std::string key);

// Replaces {0}, {1}, ... in a translated pattern with the supplied arguments.
std::string formatText(
    const std::string& pattern,
    std::initializer_list<std::string> arguments
);
std::string formatString(
    const std::string& key,
    std::initializer_list<std::string> arguments
);

inline std::string toString(const std::string& value){
    return value;
}
inline std::string toString(const char* value){
    return value != nullptr ? std::string(value) : std::string{};
}
inline std::string toString(std::string_view value){
    return std::string(value);
}
inline std::string toString(int value){
    return std::to_string(value);
}
inline std::string toString(unsigned int value){
    return std::to_string(value);
}
inline std::string toString(long value){
    return std::to_string(value);
}
inline std::string toString(unsigned long value){
    return std::to_string(value);
}
inline std::string toString(long long value){
    return std::to_string(value);
}
inline std::string toString(unsigned long long value){
    return std::to_string(value);
}
inline std::string toString(float value){
    return std::to_string(value);
}
inline std::string toString(double value){
    return std::to_string(value);
}

template<typename... Args>
std::string format(const std::string& key, const Args&... arguments){
    return formatString(key, {toString(arguments)...});
}

} // namespace Strings

#endif
