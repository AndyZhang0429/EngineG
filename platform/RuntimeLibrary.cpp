#include "EngineGPlatform.hpp"

#include <dylib.hpp>

#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace engineg::platform {

namespace {

template <typename Function>
Function* optionalSymbol(
    dylib::library& library,
    const char* name
){
    try{
        return library.get_function<Function>(name);
    }catch(const dylib::symbol_not_found&){
        return nullptr;
    }
}

} // namespace

struct RuntimeLibrary::Impl {
    using CreateFn = void*();
    using DestroyFn = void(void*);
    using RootFn = void*(void*);
    using ErrorFn = const char*();
    using ConfigureFn = void(void*, void*);

    std::unique_ptr<dylib::library> library;
    CreateFn* create = nullptr;
    DestroyFn* destroy = nullptr;
    RootFn* root3d = nullptr;
    RootFn* root2d = nullptr;
    ErrorFn* lastError = nullptr;
    ConfigureFn* configurePipeline = nullptr;

    ~Impl(){
        unload();
    }

    void unload(){
        create = nullptr;
        destroy = nullptr;
        root3d = nullptr;
        root2d = nullptr;
        lastError = nullptr;
        configurePipeline = nullptr;
        library.reset();
    }
};

RuntimeLibrary::RuntimeLibrary() : impl_(std::make_unique<Impl>()){}

RuntimeLibrary::~RuntimeLibrary() = default;

bool RuntimeLibrary::load(
    const std::filesystem::path& path,
    std::string& error
){
    error.clear();
    if(impl_->library != nullptr){
        error = "Runtime module is already loaded.";
        return false;
    }

    try{
        auto library = std::make_unique<dylib::library>(path.string());
        impl_->create = library->get_function<Impl::CreateFn>(
            "engineg_runtime_create"
        );
        impl_->destroy = library->get_function<Impl::DestroyFn>(
            "engineg_runtime_destroy"
        );
        impl_->root3d = library->get_function<Impl::RootFn>(
            "engineg_runtime_root3d"
        );
        impl_->root2d = library->get_function<Impl::RootFn>(
            "engineg_runtime_root2d"
        );
        impl_->lastError = optionalSymbol<Impl::ErrorFn>(
            *library,
            "engineg_runtime_last_error"
        );
        impl_->configurePipeline = optionalSymbol<Impl::ConfigureFn>(
            *library,
            "engineg_runtime_configure_pipeline"
        );
        impl_->library = std::move(library);
    }catch(const dylib::symbol_not_found&){
        impl_->unload();
        error = "Runtime module is missing required exports.";
        return false;
    }catch(const std::exception& exception){
        impl_->unload();
        error = "Cannot load " + path.generic_string() + ": " +
            exception.what();
        return false;
    }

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
    return impl_->library != nullptr;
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

void RuntimeLibrary::applyPipelineMappingGraph(
    void* state,
    void* engine
) const{
    if(impl_->configurePipeline != nullptr &&
       state != nullptr &&
       engine != nullptr){
        impl_->configurePipeline(state, engine);
    }
}

} // namespace engineg::platform
