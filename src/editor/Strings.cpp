#include "Strings.hpp"

#include <platform/EngineGPlatform.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace Strings {

namespace {

namespace fs = std::filesystem;

using Catalog = std::unordered_map<std::string, std::string>;

constexpr const char* kCatalogFormat = "engineg.strings";
constexpr int kCatalogVersion = 1;
constexpr const char* kEditorConfigFileName = "editor.json";
constexpr const char* kLanguageConfigKey = "uiLanguage";

struct State {
    bool initialized = false;
    bool fallbackLoaded = false;
    Language current = kDefaultLanguage;
    Catalog fallback;
    Catalog active;
};

State& state(){
    static State instance;
    return instance;
}

std::mutex& stateMutex(){
    static std::mutex instance;
    return instance;
}

void warn(const std::string& message){
    std::fprintf(stderr, "[engineg.strings] %s\n", message.c_str());
}

std::string compactLanguageCode(std::string_view code){
    std::string compact;
    compact.reserve(code.size());
    for(const char character : code){
        if(character == '-' || character == '_' || character == ' '){
            continue;
        }
        compact.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(character))
        ));
    }
    return compact;
}

const char* catalogFileName(Language language){
    switch(language){
        case Language::Chinese:
            return "strings_zh_cn.json";
        case Language::English:
        default:
            return "strings_en.json";
    }
}

std::vector<fs::path> candidateAssetsJsonDirectories(){
    std::vector<fs::path> candidates;

    if(const char* configured = std::getenv("ENGINEG_ASSETS_JSON_DIR");
       configured != nullptr && *configured != '\0'){
        candidates.emplace_back(configured);
    }
    if(const char* assets = std::getenv("ENGINEG_ASSETS_DIR");
       assets != nullptr && *assets != '\0'){
        candidates.push_back(fs::path(assets) / "json");
    }

#ifdef ENGINEG_SOURCE_DIR
    candidates.push_back(
        fs::path(ENGINEG_SOURCE_DIR) / "assets" / "json"
    );
#endif

    std::error_code error;
    const fs::path current = fs::current_path(error);
    if(!error){
        candidates.push_back(current / "assets" / "json");
        candidates.push_back(current.parent_path() / "assets" / "json");
        candidates.push_back(
            current.parent_path().parent_path() / "assets" / "json"
        );
    }
    return candidates;
}

bool hasCatalogFile(const fs::path& directory){
    std::error_code error;
    const bool present = fs::is_regular_file(
        directory / catalogFileName(Language::English),
        error
    );
    return !error && present;
}

fs::path assetsJsonDirectory(){
    const std::vector<fs::path> candidates = candidateAssetsJsonDirectories();
    for(const fs::path& candidate : candidates){
        if(hasCatalogFile(candidate)){
            return candidate;
        }
    }
    if(!candidates.empty()){
        return candidates.front();
    }
    return fs::path("assets") / "json";
}

bool loadCatalogFile(Language language, Catalog& catalog, std::string& error){
    catalog.clear();
    const fs::path file = assetsJsonDirectory() / catalogFileName(language);
    std::ifstream stream(file, std::ios::binary);
    if(!stream){
        error = "Cannot open string catalog '" + file.generic_string() + "'.";
        return false;
    }

    try{
        nlohmann::json document;
        stream >> document;
        if(!document.is_object()){
            error = "String catalog '" + file.generic_string() +
                "' must contain a JSON object.";
            return false;
        }
        const auto format = document.find("format");
        if(format == document.end() || !format->is_string() ||
           format->get<std::string>() != kCatalogFormat){
            error = "String catalog '" + file.generic_string() +
                "' has an invalid or missing 'format' (expected '" +
                kCatalogFormat + "').";
            return false;
        }
        const auto version = document.find("version");
        if(version != document.end() &&
           (!version->is_number_integer() ||
            version->get<int>() != kCatalogVersion)){
            error = "String catalog '" + file.generic_string() +
                "' has an unsupported version (expected " +
                std::to_string(kCatalogVersion) + ").";
            return false;
        }
        const auto strings = document.find("strings");
        if(strings == document.end() || !strings->is_object()){
            error = "String catalog '" + file.generic_string() +
                "' is missing the 'strings' object.";
            return false;
        }
        for(const auto& entry : strings->items()){
            if(!entry.value().is_string()){
                error = "String catalog '" + file.generic_string() +
                    "' contains a non-string value for key '" +
                    entry.key() + "'.";
                return false;
            }
            catalog.emplace(entry.key(), entry.value().get<std::string>());
        }
    }catch(const nlohmann::json::exception& exception){
        error = "Cannot parse string catalog '" + file.generic_string() +
            "': " + exception.what();
        return false;
    }
    return true;
}

void loadFallbackLocked(State& currentState){
    if(currentState.fallbackLoaded){
        return;
    }
    currentState.fallbackLoaded = true;
    std::string error;
    Catalog fallback;
    if(!loadCatalogFile(Language::English, fallback, error)){
        warn(error);
        return;
    }
    currentState.fallback = std::move(fallback);
}

fs::path editorConfigPath(){
    return engineg::platform::userConfigPath("EngineG", kEditorConfigFileName);
}

bool readSavedLanguage(Language& language){
    std::ifstream stream(editorConfigPath(), std::ios::binary);
    if(!stream){
        return false;
    }
    try{
        nlohmann::json document;
        stream >> document;
        if(!document.is_object()){
            return false;
        }
        // "uiLanguage" is the canonical field; accept "language" as a legacy
        // alias so older configuration files keep working.
        for(const char* key : {kLanguageConfigKey, "language"}){
            const auto entry = document.find(key);
            if(entry == document.end() || !entry->is_string()){
                continue;
            }
            Language parsed = kDefaultLanguage;
            if(tryLanguageFromCode(entry->get<std::string>(), parsed)){
                language = parsed;
                return true;
            }
        }
    }catch(const nlohmann::json::exception&){
        return false;
    }
    return false;
}

void persistLanguage(Language language){
    const fs::path path = editorConfigPath();
    nlohmann::json document = nlohmann::json::object();
    {
        std::ifstream input(path, std::ios::binary);
        if(input){
            try{
                nlohmann::json existing;
                input >> existing;
                if(existing.is_object()){
                    document = std::move(existing);
                }
            }catch(const nlohmann::json::exception&){
                // A damaged config is replaced by a minimal valid one.
            }
        }
    }
    document[kLanguageConfigKey] = languageCode(language);

    std::error_code error;
    if(!path.parent_path().empty()){
        fs::create_directories(path.parent_path(), error);
        if(error){
            warn(
                "Cannot create editor config directory '" +
                path.parent_path().generic_string() + "': " +
                error.message()
            );
            return;
        }
    }

    fs::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if(!output){
            warn(
                "Cannot write editor config '" + temporary.generic_string() +
                "'."
            );
            return;
        }
        output << document.dump(4, ' ', false) << '\n';
        if(!output){
            warn(
                "Cannot write editor config '" + temporary.generic_string() +
                "'."
            );
            return;
        }
    }

    std::string replaceError;
    if(!engineg::platform::replaceFileAtomically(
           temporary,
           path,
           replaceError
       )){
        warn(replaceError);
        std::error_code removeError;
        fs::remove(temporary, removeError);
    }
}

void ensureInitializedLocked(State& currentState){
    if(currentState.initialized){
        return;
    }
    currentState.initialized = true;
    loadFallbackLocked(currentState);

    Language configured = kDefaultLanguage;
    readSavedLanguage(configured);
    currentState.current = configured;
    if(configured == Language::English){
        currentState.active = currentState.fallback;
        return;
    }

    std::string error;
    Catalog catalog;
    if(loadCatalogFile(configured, catalog, error)){
        currentState.active = std::move(catalog);
    }else{
        warn(error);
        currentState.active = currentState.fallback;
    }
}

Language normalizeLanguage(Language language){
    return language == Language::Chinese
        ? Language::Chinese
        : Language::English;
}

} // namespace

void initialize(){
    std::lock_guard<std::mutex> lock(stateMutex());
    ensureInitializedLocked(state());
}

Language getLanguage(){
    std::lock_guard<std::mutex> lock(stateMutex());
    State& currentState = state();
    ensureInitializedLocked(currentState);
    return currentState.current;
}

void setLanguage(Language language){
    setLanguage(language, true);
}

void setLanguage(Language language, bool persistToConfig){
    const Language normalized = normalizeLanguage(language);
    {
        std::lock_guard<std::mutex> lock(stateMutex());
        State& currentState = state();
        loadFallbackLocked(currentState);

        Catalog catalog;
        bool loaded = true;
        std::string error;
        if(normalized == Language::English){
            catalog = currentState.fallback;
        }else{
            loaded = loadCatalogFile(normalized, catalog, error);
            if(!loaded){
                warn(error);
                catalog = currentState.fallback;
            }
        }
        currentState.active = std::move(catalog);
        currentState.current = normalized;
        currentState.initialized = true;
    }

    if(persistToConfig){
        persistLanguage(normalized);
    }
}

const char* languageCode(Language language){
    switch(normalizeLanguage(language)){
        case Language::Chinese:
            return "zh-CN";
        case Language::English:
        default:
            return "en";
    }
}

bool tryLanguageFromCode(std::string_view code, Language& language){
    const std::string compact = compactLanguageCode(code);
    if(compact == "en" || compact == "enus" || compact == "engb" ||
       compact == "english"){
        language = Language::English;
        return true;
    }
    if(compact == "zh" || compact == "zhcn" || compact == "zhhans" ||
       compact == "zhhanscn" || compact == "chinese" ||
       compact == "simplifiedchinese"){
        language = Language::Chinese;
        return true;
    }
    return false;
}

Language languageFromCode(std::string_view code){
    Language language = kDefaultLanguage;
    tryLanguageFromCode(code, language);
    return language;
}

const std::vector<Language>& languages(){
    static const std::vector<Language> supported{
        Language::English,
        Language::Chinese
    };
    return supported;
}

std::string getString(std::string key){
    std::lock_guard<std::mutex> lock(stateMutex());
    State& currentState = state();
    ensureInitializedLocked(currentState);

    const auto active = currentState.active.find(key);
    if(active != currentState.active.end()){
        return active->second;
    }
    const auto fallback = currentState.fallback.find(key);
    if(fallback != currentState.fallback.end()){
        return fallback->second;
    }
    return key;
}

std::string formatText(
    const std::string& pattern,
    std::initializer_list<std::string> arguments
){
    const std::vector<std::string> values(arguments);
    std::string result;
    result.reserve(pattern.size());

    for(std::size_t index = 0; index < pattern.size(); ++index){
        const char character = pattern[index];
        if(character == '{'){
            if(index + 1 < pattern.size() && pattern[index + 1] == '{'){
                result.push_back('{');
                ++index;
                continue;
            }
            std::size_t end = index + 1;
            std::size_t argumentIndex = 0;
            bool hasDigits = false;
            while(end < pattern.size() &&
                  pattern[end] >= '0' && pattern[end] <= '9'){
                hasDigits = true;
                argumentIndex =
                    argumentIndex * 10 +
                    static_cast<std::size_t>(pattern[end] - '0');
                ++end;
            }
            if(hasDigits && end < pattern.size() && pattern[end] == '}'){
                if(argumentIndex < values.size()){
                    result += values[argumentIndex];
                }else{
                    result.append(pattern, index, end - index + 1);
                }
                index = end;
                continue;
            }
        }else if(character == '}' && index + 1 < pattern.size() &&
                 pattern[index + 1] == '}'){
            result.push_back('}');
            ++index;
            continue;
        }
        result.push_back(character);
    }
    return result;
}

std::string formatString(
    const std::string& key,
    std::initializer_list<std::string> arguments
){
    return formatText(getString(key), arguments);
}

} // namespace Strings
