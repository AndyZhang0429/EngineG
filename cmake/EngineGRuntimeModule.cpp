// Small C ABI bridge compiled into a generated project's runtime DLL. The
// editor loads that DLL for in-editor Game preview and drives the same
// generated object classes and scripts as the standalone executable.

#include "EngineState.hpp"

#include <exception>
#include <string>

#if defined(_WIN32)
#define ENGINE_RUNTIME_API __declspec(dllexport)
#else
#define ENGINE_RUNTIME_API __attribute__((visibility("default")))
#endif

namespace {

std::string runtimeError;

} // namespace

extern "C" ENGINE_RUNTIME_API void* engineg_runtime_create(){
    runtimeError.clear();
    try{
        return new EngineState();
    }catch(const std::exception& exception){
        runtimeError = exception.what();
    }catch(...){
        runtimeError = "Unknown error while creating EngineState";
    }
    return nullptr;
}

extern "C" ENGINE_RUNTIME_API void engineg_runtime_destroy(void* state){
    delete static_cast<EngineState*>(state);
}

extern "C" ENGINE_RUNTIME_API void* engineg_runtime_root3d(void* state){
    EngineState* engineState = static_cast<EngineState*>(state);
    return engineState != nullptr ? engineState->root3D() : nullptr;
}

extern "C" ENGINE_RUNTIME_API void* engineg_runtime_root2d(void* state){
    EngineState* engineState = static_cast<EngineState*>(state);
    return engineState != nullptr ? engineState->root2D() : nullptr;
}

extern "C" ENGINE_RUNTIME_API const char* engineg_runtime_last_error(){
    return runtimeError.c_str();
}
