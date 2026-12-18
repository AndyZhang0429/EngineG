#include "EngineGPlatform.hpp"

#include <reproc++/reproc.hpp>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace engineg::platform {

namespace {

class PathGuard {
    public:
        PathGuard(const std::filesystem::path& extra, std::string& error){
            if(extra.empty()){
                return;
            }
#if defined(_WIN32)
            const DWORD needed = GetEnvironmentVariableW(L"PATH", nullptr, 0);
            if(needed > 0){
                std::wstring buffer(needed, L'\0');
                const DWORD copied = GetEnvironmentVariableW(
                    L"PATH",
                    buffer.data(),
                    needed
                );
                if(copied > 0 && copied < needed){
                    buffer.resize(copied);
                    oldPath_ = buffer;
                    hadOldPath_ = true;
                }
            }
            std::wstring newPath = extra.wstring();
            if(hadOldPath_ && !oldPath_.empty()){
                newPath += L";";
                newPath += oldPath_;
            }
            if(!SetEnvironmentVariableW(L"PATH", newPath.c_str())){
                error = "Cannot prepend the toolchain directory to PATH: " +
                    std::system_category().message(
                        static_cast<int>(GetLastError())
                    );
                return;
            }
#else
            const char* oldValue = std::getenv("PATH");
            if(oldValue != nullptr){
                oldPath_ = oldValue;
                hadOldPath_ = true;
            }
            std::string newPath = extra.string();
            if(hadOldPath_ && !oldPath_.empty()){
                newPath += ":";
                newPath += oldPath_;
            }
            if(setenv("PATH", newPath.c_str(), 1) != 0){
                error = std::string(
                    "Cannot prepend the toolchain directory to PATH: "
                ) + std::strerror(errno);
                return;
            }
#endif
            changed_ = true;
        }

        ~PathGuard(){
            if(!changed_){
                return;
            }
#if defined(_WIN32)
            SetEnvironmentVariableW(
                L"PATH",
                hadOldPath_ ? oldPath_.c_str() : nullptr
            );
#else
            if(hadOldPath_){
                setenv("PATH", oldPath_.c_str(), 1);
            }else{
                unsetenv("PATH");
            }
#endif
        }

        PathGuard(const PathGuard&) = delete;
        PathGuard& operator=(const PathGuard&) = delete;

    private:
#if defined(_WIN32)
        std::wstring oldPath_;
#else
        std::string oldPath_;
#endif
        bool hadOldPath_ = false;
        bool changed_ = false;
};

class TemporaryEnvironmentGuard {
    public:
        TemporaryEnvironmentGuard(
            const std::filesystem::path& directory,
            std::string& error
        ){
            if(directory.empty()){
                return;
            }
#if defined(_WIN32)
            const std::wstring value = directory.wstring();
            setVariable(L"TMP", value, error);
            if(error.empty()){
                setVariable(L"TEMP", value, error);
            }
            if(error.empty()){
                setVariable(L"TMPDIR", value, error);
            }
#else
            const std::string value = directory.string();
            setVariable("TMP", value, error);
            if(error.empty()){
                setVariable("TEMP", value, error);
            }
            if(error.empty()){
                setVariable("TMPDIR", value, error);
            }
#endif
        }

        ~TemporaryEnvironmentGuard(){
            for(auto entry = saved_.rbegin(); entry != saved_.rend(); ++entry){
#if defined(_WIN32)
                SetEnvironmentVariableW(
                    entry->name.c_str(),
                    entry->existed ? entry->value.c_str() : nullptr
                );
#else
                if(entry->existed){
                    setenv(entry->name.c_str(), entry->value.c_str(), 1);
                }else{
                    unsetenv(entry->name.c_str());
                }
#endif
            }
        }

        TemporaryEnvironmentGuard(const TemporaryEnvironmentGuard&) = delete;
        TemporaryEnvironmentGuard& operator=(
            const TemporaryEnvironmentGuard&
        ) = delete;

    private:
#if defined(_WIN32)
        struct Saved {
            std::wstring name;
            std::wstring value;
            bool existed = false;
        };

        void setVariable(
            const wchar_t* name,
            const std::wstring& value,
            std::string& error
        ){
            Saved saved;
            saved.name = name;
            const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
            if(needed > 0){
                std::wstring previous(needed, L'\0');
                const DWORD copied = GetEnvironmentVariableW(
                    name,
                    previous.data(),
                    needed
                );
                if(copied > 0){
                    previous.resize(copied);
                    saved.value = std::move(previous);
                    saved.existed = true;
                }
            }
            saved_.push_back(std::move(saved));
            if(!SetEnvironmentVariableW(name, value.c_str())){
                error = "Cannot set process temporary directory environment: " +
                    std::system_category().message(
                        static_cast<int>(GetLastError())
                    );
            }
        }
#else
        struct Saved {
            std::string name;
            std::string value;
            bool existed = false;
        };

        void setVariable(
            const char* name,
            const std::string& value,
            std::string& error
        ){
            Saved saved;
            saved.name = name;
            const char* previous = std::getenv(name);
            if(previous != nullptr){
                saved.value = previous;
                saved.existed = true;
            }
            saved_.push_back(std::move(saved));
            if(setenv(name, value.c_str(), 1) != 0){
                error = std::string(
                    "Cannot set process temporary directory environment: "
                ) + std::strerror(errno);
            }
        }
#endif

        std::vector<Saved> saved_;
};

FILE* openLogFile(
    const std::filesystem::path& path,
    bool append,
    std::string& error
){
#if defined(_WIN32)
    FILE* file = append
        ? _wfopen(path.c_str(), L"r+b")
        : _wfopen(path.c_str(), L"wb");
    if(file == nullptr && append){
        file = _wfopen(path.c_str(), L"wb");
    }
#else
    FILE* file = append
        ? std::fopen(path.string().c_str(), "r+b")
        : std::fopen(path.string().c_str(), "wb");
    if(file == nullptr && append){
        file = std::fopen(path.string().c_str(), "wb");
    }
#endif
    if(file != nullptr && append){
        std::fseek(file, 0, SEEK_END);
    }
    if(file == nullptr){
        error = "Cannot open build log: " + path.generic_string() +
            ": " + std::strerror(errno);
    }
    return file;
}

} // namespace

bool runProcess(
    const std::vector<std::string>& arguments,
    const std::filesystem::path& workingDirectory,
    const std::filesystem::path& outputLog,
    bool appendLog,
    const std::filesystem::path& extraPathDirectory,
    const std::filesystem::path& tempDirectory,
    int& exitCode,
    std::string& error
){
    exitCode = -1;
    error.clear();
    if(arguments.empty()){
        error = "No process command was specified.";
        return false;
    }

    std::error_code filesystemError;
    if(!outputLog.parent_path().empty()){
        std::filesystem::create_directories(
            outputLog.parent_path(),
            filesystemError
        );
        if(filesystemError){
            error = "Cannot create log directory: " +
                filesystemError.message();
            return false;
        }
    }

    static std::mutex processEnvironmentMutex;
    std::lock_guard<std::mutex> environmentLock(processEnvironmentMutex);

    PathGuard pathGuard(extraPathDirectory, error);
    if(!error.empty()){
        return false;
    }

    std::filesystem::path resolvedTempDirectory = tempDirectory;
    if(!resolvedTempDirectory.empty() &&
       resolvedTempDirectory.is_relative()){
        resolvedTempDirectory = workingDirectory / resolvedTempDirectory;
    }
    if(!resolvedTempDirectory.empty()){
        resolvedTempDirectory = std::filesystem::absolute(
            resolvedTempDirectory,
            filesystemError
        );
        if(filesystemError){
            error = "Cannot resolve process temporary directory: " +
                filesystemError.message();
            return false;
        }
        std::filesystem::create_directories(
            resolvedTempDirectory,
            filesystemError
        );
        if(filesystemError){
            error = "Cannot create process temporary directory: " +
                filesystemError.message();
            return false;
        }
    }

    TemporaryEnvironmentGuard tempEnvironmentGuard(
        resolvedTempDirectory,
        error
    );
    if(!error.empty()){
        return false;
    }

    FILE* logFile = openLogFile(outputLog, appendLog, error);
    if(logFile == nullptr){
        return false;
    }

    const std::string working = workingDirectory.u8string();
    reproc::options options;
    options.working_directory = working.c_str();
    options.redirect.in.type = reproc::redirect::discard;
    options.redirect.file = logFile;

    reproc::process process;
    const std::error_code startError = process.start(arguments, options);
    if(startError){
        error = "Cannot start process: " + startError.message();
        std::fclose(logFile);
        return false;
    }

    const auto result = process.wait(reproc::infinite);
    std::fclose(logFile);
    if(result.second){
        error = "Cannot wait for process: " + result.second.message();
        return false;
    }
    exitCode = result.first;
    return true;
}

} // namespace engineg::platform
