#include "scripts/ScriptCatalog.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <unordered_set>

namespace editor {

namespace {

bool endsWithCaseInsensitive(std::string value, const std::string& suffix){
    if(value.size() < suffix.size()){
        return false;
    }
    const std::size_t offset = value.size() - suffix.size();
    for(std::size_t index = 0; index < suffix.size(); ++index){
        const unsigned char left = static_cast<unsigned char>(value[offset + index]);
        const unsigned char right = static_cast<unsigned char>(suffix[index]);
        if(std::tolower(left) != std::tolower(right)){
            return false;
        }
    }
    return true;
}

std::string lowerText(std::string value){
    for(char& character : value){
        character = static_cast<char>(
            std::tolower(static_cast<unsigned char>(character))
        );
    }
    return value;
}

const std::unordered_set<std::string>& cppKeywords(){
    static const std::unordered_set<std::string> keywords = {
        "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand",
        "bitor", "bool", "break", "case", "catch", "char", "char8_t",
        "char16_t", "char32_t", "class", "compl", "concept", "const",
        "consteval", "constexpr", "constinit", "const_cast", "continue",
        "co_await", "co_return", "co_yield", "decltype", "default", "delete",
        "do", "double", "dynamic_cast", "else", "enum", "explicit", "export",
        "extern", "false", "float", "for", "friend", "goto", "if", "inline",
        "int", "long", "mutable", "namespace", "new", "noexcept", "not",
        "not_eq", "nullptr", "operator", "or", "or_eq", "private", "protected",
        "public", "register", "reinterpret_cast", "requires", "return", "short",
        "signed", "sizeof", "static", "static_assert", "static_cast", "struct",
        "switch", "template", "this", "thread_local", "throw", "true", "try",
        "typedef", "typeid", "typename", "union", "unsigned", "using",
        "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq"
    };
    return keywords;
}

} // namespace

std::string normalizeBehaviorPath(const std::string& raw){
    std::string value = raw;
    if(endsWithCaseInsensitive(value, ".hpp")){
        value.resize(value.size() - 4);
    }
    return value;
}

bool behaviorMatchesScript(
    const std::string& behavior,
    const ScriptInfo& script
){
    return lowerText(normalizeBehaviorPath(behavior)) ==
        lowerText(script.relativePath);
}

bool isValidScriptClassName(const std::string& name){
    if(name.empty() || cppKeywords().count(name) != 0){
        return false;
    }
    const auto isFirst = [](unsigned char character){
        return std::isalpha(character) != 0 || character == '_';
    };
    const auto isRest = [](unsigned char character){
        return std::isalnum(character) != 0 || character == '_';
    };
    if(!isFirst(static_cast<unsigned char>(name.front()))){
        return false;
    }
    for(std::size_t index = 1; index < name.size(); ++index){
        if(!isRest(static_cast<unsigned char>(name[index]))){
            return false;
        }
    }
    return true;
}

std::vector<ScriptInfo> collectProjectScripts(
    const std::filesystem::path& projectRoot
){
    std::vector<ScriptInfo> scripts;
    if(projectRoot.empty()){
        return scripts;
    }

    const std::filesystem::path scriptsRoot = projectRoot / "Scripts";
    std::error_code error;
    if(!std::filesystem::is_directory(scriptsRoot, error)){
        return scripts;
    }

    std::filesystem::recursive_directory_iterator iterator(
        scriptsRoot,
        std::filesystem::directory_options::skip_permission_denied,
        error
    );
    const std::filesystem::recursive_directory_iterator end;
    while(!error && iterator != end){
        const std::filesystem::directory_entry& entry = *iterator;
        std::error_code entryError;
        if(entry.is_regular_file(entryError) && !entryError &&
           endsWithCaseInsensitive(
               entry.path().extension().generic_string(),
               ".hpp"
           )){
            std::ifstream input(entry.path(), std::ios::binary);
            const std::string content{
                std::istreambuf_iterator<char>(input),
                std::istreambuf_iterator<char>()
            };
            ScriptInfo info;
            const std::filesystem::path relative =
                std::filesystem::relative(entry.path(), projectRoot, entryError);
            if(entryError){
                iterator.increment(error);
                continue;
            }
            info.relativePath = relative.generic_string();
            info.relativePath = normalizeBehaviorPath(info.relativePath);
            info.className = entry.path().stem().string();
            if(content.find("MonoBehavior2D") != std::string::npos){
                info.world = World::TwoD;
                info.worldKnown = true;
            }else if(content.find("MonoBehavior") != std::string::npos){
                info.world = World::ThreeD;
                info.worldKnown = true;
            }
            const std::filesystem::path sourcePath =
                entry.path().parent_path() /
                (entry.path().stem().string() + ".cpp");
            info.hasSourceFile =
                std::filesystem::is_regular_file(sourcePath, entryError);
            scripts.push_back(std::move(info));
        }
        iterator.increment(error);
    }

    std::sort(
        scripts.begin(),
        scripts.end(),
        [](const ScriptInfo& left, const ScriptInfo& right){
            return lowerText(left.relativePath) <
                lowerText(right.relativePath);
        }
    );
    return scripts;
}

} // namespace editor
