#include "EngineGPlatform.hpp"

#include <cstdlib>
#include <string>

namespace engineg::platform {

std::string sharedLibraryFileName(const std::string& baseName){
#if defined(__APPLE__)
    return baseName + ".dylib";
#else
    return baseName + ".so";
#endif
}

std::string executableFileName(const std::string& baseName){
    return baseName;
}

std::filesystem::path userConfigPath(
    const std::string& application,
    const std::string& fileName
){
    if(const char* xdg = std::getenv("XDG_CONFIG_HOME");
       xdg != nullptr && *xdg != '\0'){
        return std::filesystem::path(xdg) / application / fileName;
    }
    if(const char* home = std::getenv("HOME");
       home != nullptr && *home != '\0'){
        return std::filesystem::path(home) / ".config" / application / fileName;
    }
    return std::filesystem::current_path() / fileName;
}

bool replaceFileAtomically(
    const std::filesystem::path& temporary,
    const std::filesystem::path& target,
    std::string& error
){
    error.clear();
    std::error_code filesystemError;
    std::filesystem::rename(temporary, target, filesystemError);
    if(filesystemError){
        error = "Cannot replace " + target.generic_string() + ": " +
            filesystemError.message();
        return false;
    }
    return true;
}

} // namespace engineg::platform
