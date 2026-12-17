#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include "EngineGPlatform.hpp"

#include <windows.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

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

std::wstring toWide(const std::string& value){
    if(value.empty()){
        return {};
    }
    const int length = MultiByteToWideChar(
        CP_UTF8,
        0,
        value.c_str(),
        -1,
        nullptr,
        0
    );
    if(length <= 0){
        return {};
    }
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(
        CP_UTF8,
        0,
        value.c_str(),
        -1,
        result.data(),
        length
    );
    result.resize(static_cast<std::size_t>(length - 1));
    return result;
}

std::wstring quoteArgument(const std::wstring& argument){
    if(argument.empty()){
        return L"\"\"";
    }
    if(argument.find_first_of(L" \t\n\v\"") == std::wstring::npos){
        return argument;
    }
    std::wstring result;
    result.push_back(L'"');
    std::size_t backslashes = 0;
    for(const wchar_t character : argument){
        if(character == L'\\'){
            ++backslashes;
        }else if(character == L'"'){
            result.append(backslashes * 2 + 1, L'\\');
            result.push_back(L'"');
            backslashes = 0;
        }else{
            if(backslashes > 0){
                result.append(backslashes, L'\\');
                backslashes = 0;
            }
            result.push_back(character);
        }
    }
    if(backslashes > 0){
        result.append(backslashes * 2, L'\\');
    }
    result.push_back(L'"');
    return result;
}

template <typename Function>
Function resolveFunction(HMODULE module, const char* name){
    const FARPROC raw = GetProcAddress(module, name);
    Function function = nullptr;
    static_assert(
        sizeof(function) == sizeof(raw),
        "Unexpected function pointer size"
    );
    std::memcpy(&function, &raw, sizeof(function));
    return function;
}

class PathGuard {
    public:
        PathGuard(const std::filesystem::path& extra, std::string& error){
            if(extra.empty()){
                return;
            }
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
                    win32Message(GetLastError());
                return;
            }
            changed_ = true;
        }

        ~PathGuard(){
            if(changed_){
                SetEnvironmentVariableW(
                    L"PATH",
                    hadOldPath_ ? oldPath_.c_str() : nullptr
                );
            }
        }

        PathGuard(const PathGuard&) = delete;
        PathGuard& operator=(const PathGuard&) = delete;

    private:
        std::wstring oldPath_;
        bool hadOldPath_ = false;
        bool changed_ = false;
};

} // namespace

struct RuntimeLibrary::Impl {
    using CreateFn = void* (*)();
    using DestroyFn = void (*)(void*);
    using RootFn = void* (*)(void*);
    using ErrorFn = const char* (*)();
    using ConfigureFn = void (*)(void*, void*);

    HMODULE module = nullptr;
    CreateFn create = nullptr;
    DestroyFn destroy = nullptr;
    RootFn root3d = nullptr;
    RootFn root2d = nullptr;
    ErrorFn lastError = nullptr;
    ConfigureFn configurePipeline = nullptr;

    ~Impl(){
        unload();
    }

    void unload(){
        if(module != nullptr){
            FreeLibrary(module);
            module = nullptr;
        }
        create = nullptr;
        destroy = nullptr;
        root3d = nullptr;
        root2d = nullptr;
        lastError = nullptr;
        configurePipeline = nullptr;
    }
};

RuntimeLibrary::RuntimeLibrary() : impl_(std::make_unique<Impl>()){}

RuntimeLibrary::~RuntimeLibrary() = default;

bool RuntimeLibrary::load(
    const std::filesystem::path& path,
    std::string& error
){
    error.clear();
    if(impl_->module != nullptr){
        error = "Runtime module is already loaded.";
        return false;
    }

    HMODULE module = LoadLibraryW(path.c_str());
    if(module == nullptr){
        error = "Cannot load " + path.generic_string() + ": " +
            win32Message(GetLastError());
        return false;
    }

    impl_->module = module;
    impl_->create = resolveFunction<Impl::CreateFn>(
        module,
        "engineg_runtime_create"
    );
    impl_->destroy = resolveFunction<Impl::DestroyFn>(
        module,
        "engineg_runtime_destroy"
    );
    impl_->root3d = resolveFunction<Impl::RootFn>(
        module,
        "engineg_runtime_root3d"
    );
    impl_->root2d = resolveFunction<Impl::RootFn>(
        module,
        "engineg_runtime_root2d"
    );
    impl_->lastError = resolveFunction<Impl::ErrorFn>(
        module,
        "engineg_runtime_last_error"
    );
    impl_->configurePipeline = resolveFunction<Impl::ConfigureFn>(
        module,
        "engineg_runtime_configure_pipeline"
    );

    if(impl_->create == nullptr ||
       impl_->destroy == nullptr ||
       impl_->root3d == nullptr ||
       impl_->root2d == nullptr){
        impl_->unload();
        error = "Runtime module is missing required exports.";
        return false;
    }
    return true;
}

void RuntimeLibrary::unload(){
    impl_->unload();
}

bool RuntimeLibrary::loaded() const{
    return impl_->module != nullptr;
}

void* RuntimeLibrary::createState(std::string& error){
    error.clear();
    if(impl_->create == nullptr){
        error = "Runtime module is not loaded.";
        return nullptr;
    }
    void* state = impl_->create();
    if(state == nullptr){
        if(impl_->lastError != nullptr){
            const char* detail = impl_->lastError();
            if(detail != nullptr){
                error = detail;
            }
        }
        if(error.empty()){
            error = "Failed to create project runtime state.";
        }
    }
    return state;
}

void RuntimeLibrary::destroyState(void* state){
    if(impl_->destroy != nullptr && state != nullptr){
        impl_->destroy(state);
    }
}

void* RuntimeLibrary::root3D(void* state) const{
    return impl_->root3d != nullptr && state != nullptr
        ? impl_->root3d(state)
        : nullptr;
}

void* RuntimeLibrary::root2D(void* state) const{
    return impl_->root2d != nullptr && state != nullptr
        ? impl_->root2d(state)
        : nullptr;
}

void RuntimeLibrary::applyPipelineMappingGraph(void* state, void* engine) const{
    if(impl_->configurePipeline != nullptr &&
       state != nullptr &&
       engine != nullptr){
        impl_->configurePipeline(state, engine);
    }
}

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

bool runProcess(
    const std::vector<std::string>& arguments,
    const std::filesystem::path& workingDirectory,
    const std::filesystem::path& outputLog,
    bool appendLog,
    const std::filesystem::path& extraPathDirectory,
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

    std::wstring commandLine;
    for(const std::string& argument : arguments){
        const std::wstring wide = toWide(argument);
        if(!commandLine.empty()){
            commandLine.push_back(L' ');
        }
        commandLine += quoteArgument(wide);
    }

    const DWORD disposition = appendLog ? OPEN_ALWAYS : CREATE_ALWAYS;
    HANDLE logHandle = CreateFileW(
        outputLog.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        disposition,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if(logHandle == INVALID_HANDLE_VALUE){
        error = "Cannot open build log: " + win32Message(GetLastError());
        return false;
    }
    if(appendLog){
        LARGE_INTEGER zero{};
        SetFilePointerEx(logHandle, zero, nullptr, FILE_END);
    }
    if(!SetHandleInformation(
           logHandle,
           HANDLE_FLAG_INHERIT,
           HANDLE_FLAG_INHERIT
       )){
        error = "Cannot share build log with child process: " +
            win32Message(GetLastError());
        CloseHandle(logHandle);
        return false;
    }

    HANDLE nullInput = CreateFileW(
        L"NUL",
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if(nullInput != INVALID_HANDLE_VALUE){
        SetHandleInformation(
            nullInput,
            HANDLE_FLAG_INHERIT,
            HANDLE_FLAG_INHERIT
        );
    }

    PathGuard pathGuard(extraPathDirectory, error);
    if(!error.empty()){
        if(nullInput != INVALID_HANDLE_VALUE){
            CloseHandle(nullInput);
        }
        CloseHandle(logHandle);
        return false;
    }

    STARTUPINFOW startupInfo{};
    startupInfo.cb = sizeof(startupInfo);
    startupInfo.dwFlags = STARTF_USESTDHANDLES;
    startupInfo.hStdInput =
        nullInput != INVALID_HANDLE_VALUE ? nullInput : nullptr;
    startupInfo.hStdOutput = logHandle;
    startupInfo.hStdError = logHandle;

    PROCESS_INFORMATION processInfo{};
    const std::wstring working = workingDirectory.wstring();
    const BOOL created = CreateProcessW(
        nullptr,
        commandLine.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        working.c_str(),
        &startupInfo,
        &processInfo
    );
    if(!created){
        error = "Cannot start process: " + win32Message(GetLastError());
        if(nullInput != INVALID_HANDLE_VALUE){
            CloseHandle(nullInput);
        }
        CloseHandle(logHandle);
        return false;
    }

    const DWORD waitResult = WaitForSingleObject(
        processInfo.hProcess,
        INFINITE
    );
    if(waitResult == WAIT_FAILED){
        error = "Cannot wait for process: " + win32Message(GetLastError());
    }else{
        DWORD code = 0;
        if(GetExitCodeProcess(processInfo.hProcess, &code)){
            exitCode = static_cast<int>(code);
        }else{
            error = "Cannot read process exit code: " +
                win32Message(GetLastError());
        }
    }

    CloseHandle(processInfo.hThread);
    CloseHandle(processInfo.hProcess);
    if(nullInput != INVALID_HANDLE_VALUE){
        CloseHandle(nullInput);
    }
    CloseHandle(logHandle);
    return error.empty();
}

} // namespace engineg::platform
