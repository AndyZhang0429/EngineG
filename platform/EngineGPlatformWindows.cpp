#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include "EngineGPlatform.hpp"

#include <windows.h>

#include <cstdlib>
#include <string>

namespace engineg::platform {

namespace {

std::string win32Message(DWORD code){
    char* buffer = nullptr;
    const DWORD length = FormatMessageA(
        FORMAT_MESSAGE_ALLOCATE_BUFFER |
            FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        code,
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPSTR>(&buffer),
        0,
        nullptr
    );
    if(length == 0 || buffer == nullptr){
        if(buffer != nullptr){
            LocalFree(buffer);
        }
        return "error " + std::to_string(static_cast<unsigned long>(code));
    }
    std::string message(buffer, length);
    LocalFree(buffer);
    while(!message.empty() &&
          (message.back() == '\r' ||
           message.back() == '\n' ||
           message.back() == ' ')){
        message.pop_back();
    }
    return message;
}

} // namespace

std::string sharedLibraryFileName(const std::string& baseName){
    return baseName + ".dll";
}

std::string executableFileName(const std::string& baseName){
    return baseName + ".exe";
}

std::filesystem::path userConfigPath(
    const std::string& application,
    const std::string& fileName
){
    if(const char* appData = std::getenv("APPDATA");
       appData != nullptr && *appData != '\0'){
        return std::filesystem::path(appData) / application / fileName;
    }
    return std::filesystem::current_path() / fileName;
}

bool replaceFileAtomically(
    const std::filesystem::path& temporary,
    const std::filesystem::path& target,
    std::string& error
){
    error.clear();
    if(!MoveFileExW(
           temporary.c_str(),
           target.c_str(),
           MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH
       )){
        error = "Cannot replace " + target.generic_string() + ": " +
            win32Message(GetLastError());
        return false;
    }
    return true;
}

} // namespace engineg::platform
