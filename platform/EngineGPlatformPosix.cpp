#include "EngineGPlatform.hpp"

#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <fcntl.h>
#include <memory>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include <dlfcn.h>

namespace engineg::platform {

namespace {

template <typename Function>
Function resolveFunction(void* module, const char* name){
    void* symbol = dlsym(module, name);
    Function function = nullptr;
    static_assert(
        sizeof(function) == sizeof(symbol),
        "Unexpected function pointer size"
    );
    std::memcpy(&function, &symbol, sizeof(function));
    return function;
}

std::string lastSystemError(const char* action){
    return std::string(action) + ": " + std::strerror(errno);
}

class PathGuard {
    public:
        PathGuard(const std::filesystem::path& extra, std::string& error){
            if(extra.empty()){
                return;
            }
            const char* value = std::getenv("PATH");
            if(value != nullptr){
                oldPath_ = value;
                hadOldPath_ = true;
            }
            std::string newPath = extra.string();
            if(hadOldPath_ && !oldPath_.empty()){
                newPath += ":";
                newPath += oldPath_;
            }
            if(setenv("PATH", newPath.c_str(), 1) != 0){
                error = lastSystemError("Cannot prepend the toolchain directory to PATH");
                return;
            }
            changed_ = true;
        }

        ~PathGuard(){
            if(changed_){
                if(hadOldPath_){
                    setenv("PATH", oldPath_.c_str(), 1);
                }else{
                    unsetenv("PATH");
                }
            }
        }

        PathGuard(const PathGuard&) = delete;
        PathGuard& operator=(const PathGuard&) = delete;

    private:
        std::string oldPath_;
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

    void* module = nullptr;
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
            dlclose(module);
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

    dlerror();
    void* module = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if(module == nullptr){
        const char* detail = dlerror();
        error = "Cannot load " + path.generic_string() + ": " +
            (detail != nullptr ? detail : "unknown error");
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

    PathGuard pathGuard(extraPathDirectory, error);
    if(!error.empty()){
        return false;
    }

    std::vector<char*> argv;
    argv.reserve(arguments.size() + 1);
    for(const std::string& argument : arguments){
        argv.push_back(const_cast<char*>(argument.c_str()));
    }
    argv.push_back(nullptr);

    const std::string working = workingDirectory.string();
    const std::string log = outputLog.string();

    const pid_t child = fork();
    if(child < 0){
        error = lastSystemError("Cannot fork");
        return false;
    }
    if(child == 0){
        if(chdir(working.c_str()) != 0){
            _exit(127);
        }
        int flags = O_WRONLY | O_CREAT;
        flags |= appendLog ? O_APPEND : O_TRUNC;
        const int logFd = open(log.c_str(), flags, 0644);
        if(logFd < 0){
            _exit(127);
        }
        dup2(logFd, STDOUT_FILENO);
        dup2(logFd, STDERR_FILENO);
        close(logFd);

        const int nullFd = open("/dev/null", O_RDONLY);
        if(nullFd >= 0){
            dup2(nullFd, STDIN_FILENO);
            close(nullFd);
        }
        execvp(argv[0], argv.data());
        _exit(127);
    }

    int status = 0;
    while(waitpid(child, &status, 0) < 0){
        if(errno != EINTR){
            error = lastSystemError("Cannot wait for child process");
            return false;
        }
    }
    if(WIFEXITED(status)){
        exitCode = WEXITSTATUS(status);
    }else if(WIFSIGNALED(status)){
        exitCode = 128 + WTERMSIG(status);
    }
    return true;
}

} // namespace engineg::platform
