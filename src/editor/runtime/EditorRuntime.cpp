// In-process game runtime activation/shutdown. The editor loads generated
// project code as a shared module and owns its behavior lifecycle on the UI
// thread.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <exception>
#include <filesystem>
#include <string>
#include <system_error>

namespace editor {

namespace {
void attachEngineRecursive(BasicObject* object, Engine& engine){
    if(object == nullptr){
        return;
    }
    object->attachEngine(engine);
    for(BasicObject* child : object->const_children){
        attachEngineRecursive(child, engine);
    }
    for(BasicObject* child : object->dynamic_children){
        attachEngineRecursive(child, engine);
    }
}

void initBehaviorsRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }
    object->initBehaviors();
    for(BasicObject* child : object->const_children){
        initBehaviorsRecursive(child);
    }
    for(BasicObject* child : object->dynamic_children){
        initBehaviorsRecursive(child);
    }
}

void startBehaviorsRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }
    object->startBehaviors();
    for(BasicObject* child : object->const_children){
        startBehaviorsRecursive(child);
    }
    for(BasicObject* child : object->dynamic_children){
        startBehaviorsRecursive(child);
    }
}

void destroyBehaviorsRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }
    object->destroyBehaviors();
    for(BasicObject* child : object->const_children){
        destroyBehaviorsRecursive(child);
    }
    for(BasicObject* child : object->dynamic_children){
        destroyBehaviorsRecursive(child);
    }
}

void detachEngineRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }
    object->detachEngine();
    for(BasicObject* child : object->const_children){
        detachEngineRecursive(child);
    }
    for(BasicObject* child : object->dynamic_children){
        detachEngineRecursive(child);
    }
}

void attachEngineRecursive(BasicObject2D* object, Engine& engine){
    if(object == nullptr){
        return;
    }
    object->attachEngine(engine);
    for(BasicObject2D* child : object->const_children){
        attachEngineRecursive(child, engine);
    }
    for(BasicObject2D* child : object->dynamic_children){
        attachEngineRecursive(child, engine);
    }
}

void initBehaviorsRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }
    object->initBehaviors();
    for(BasicObject2D* child : object->const_children){
        initBehaviorsRecursive(child);
    }
    for(BasicObject2D* child : object->dynamic_children){
        initBehaviorsRecursive(child);
    }
}

void startBehaviorsRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }
    object->startBehaviors();
    for(BasicObject2D* child : object->const_children){
        startBehaviorsRecursive(child);
    }
    for(BasicObject2D* child : object->dynamic_children){
        startBehaviorsRecursive(child);
    }
}

void destroyBehaviorsRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }
    object->destroyBehaviors();
    for(BasicObject2D* child : object->const_children){
        destroyBehaviorsRecursive(child);
    }
    for(BasicObject2D* child : object->dynamic_children){
        destroyBehaviorsRecursive(child);
    }
}

void detachEngineRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }
    object->detachEngine();
    for(BasicObject2D* child : object->const_children){
        detachEngineRecursive(child);
    }
    for(BasicObject2D* child : object->dynamic_children){
        detachEngineRecursive(child);
    }
}

} // namespace

bool EditorApp::activateGameRuntime(std::string& error){
    if(!session_.isOpen()){
        error = "No project is open.";
        return false;
    }
    if(runtimeActive_){
        return true;
    }

    namespace fs = std::filesystem;
    const fs::path projectRoot = session_.root();
    const fs::path modulePath = projectRoot / "Bin" /
        engineg::platform::sharedLibraryFileName(
            session_.project().data.target + "Runtime"
        );
    std::error_code filesystemError;
    if(!fs::is_regular_file(modulePath, filesystemError)){
        error = "Build finished but runtime module was not produced: " +
            pathText(modulePath);
        return false;
    }

    const fs::path previousCwd = fs::current_path(filesystemError);
    if(filesystemError){
        error = "Cannot read current directory: " + filesystemError.message();
        return false;
    }
    fs::current_path(projectRoot, filesystemError);
    if(filesystemError){
        error = "Cannot enter project folder: " + filesystemError.message();
        return false;
    }

    if(!runtimeLibrary_.load(modulePath, error)){
        fs::current_path(previousCwd, filesystemError);
        return false;
    }
    runtimePreviousCwd_ = previousCwd;

    runtimeState_ = runtimeLibrary_.createState(error);
    if(runtimeState_ == nullptr){
        runtimeLibrary_.unload();
        runtimePreviousCwd_.clear();
        fs::current_path(previousCwd, filesystemError);
        return false;
    }

    runtimeRoot3D_ = static_cast<BasicObject*>(
        runtimeLibrary_.root3D(runtimeState_)
    );
    runtimeRoot2D_ = static_cast<BasicObject2D*>(
        runtimeLibrary_.root2D(runtimeState_)
    );
    if(runtimeRoot3D_ == nullptr){
        runtimeLibrary_.destroyState(runtimeState_);
        runtimeState_ = nullptr;
        runtimeRoot3D_ = nullptr;
        runtimeRoot2D_ = nullptr;
        runtimeLibrary_.unload();
        runtimePreviousCwd_.clear();
        fs::current_path(previousCwd, filesystemError);
        error = "Runtime module returned no 3D root.";
        return false;
    }

    bool rootSwitched = false;
    const auto rollback = [&](const std::string& message) -> bool {
        try{
            destroyBehaviorsRecursive(runtimeRoot3D_);
        }catch(...){
        }
        try{
            destroyBehaviorsRecursive(runtimeRoot2D_);
        }catch(...){
        }
        try{
            detachEngineRecursive(runtimeRoot3D_);
        }catch(...){
        }
        try{
            detachEngineRecursive(runtimeRoot2D_);
        }catch(...){
        }
        if(rootSwitched){
            engine_.setSceneRoots(
                gamePreview_.root3D(),
                gamePreview_.root2D()
            );
            engine_.setPreviewCamera(nullptr, false);
            engine_.setPipelineMappingGraph(PipelineMappingGraph{});
            try{
                engine_.reloadSceneAssets();
            }catch(...){
            }
        }
        if(runtimeState_ != nullptr){
            try{
                runtimeLibrary_.destroyState(runtimeState_);
            }catch(...){
            }
            runtimeState_ = nullptr;
        }
        runtimeRoot3D_ = nullptr;
        runtimeRoot2D_ = nullptr;
        runtimeLibrary_.unload();
        if(!runtimePreviousCwd_.empty()){
            std::error_code restoreError;
            fs::current_path(runtimePreviousCwd_, restoreError);
            runtimePreviousCwd_.clear();
        }
        runtimeActive_ = false;
        gameRunning_ = false;
        error = message;
        return false;
    };

    try{
        attachEngineRecursive(runtimeRoot3D_, engine_);
        initBehaviorsRecursive(runtimeRoot3D_);
        attachEngineRecursive(runtimeRoot2D_, engine_);
        initBehaviorsRecursive(runtimeRoot2D_);

        engine_.setSceneRoots(runtimeRoot3D_, runtimeRoot2D_);
        engine_.setPreviewCamera(nullptr, false);
        rootSwitched = true;
        engine_.setPipelineMappingGraph(PipelineMappingGraph{});
        runtimeLibrary_.applyPipelineMappingGraph(runtimeState_, &engine_);
        engine_.reloadSceneAssets();

        startBehaviorsRecursive(runtimeRoot3D_);
        startBehaviorsRecursive(runtimeRoot2D_);
    }catch(const std::exception& exception){
        return rollback(
            std::string("Game runtime initialization failed: ") +
            exception.what()
        );
    }catch(...){
        return rollback("Game runtime initialization failed.");
    }

    runtimeActive_ = true;
    gameRunning_ = true;
    gameStopRequested_ = false;
    setStatus("Running " + session_.project().data.name + " runtime");
    return true;
}

void EditorApp::stopGameRuntime(){
    if(!runtimeActive_ &&
       runtimeState_ == nullptr &&
       !runtimeLibrary_.loaded()){
        return;
    }

    detachSceneViewportFromRuntime();

    std::string warning;
    try{
        destroyBehaviorsRecursive(runtimeRoot3D_);
    }catch(const std::exception& exception){
        warning = exception.what();
    }catch(...){
        warning = "Unknown error while destroying runtime behaviors.";
    }
    try{
        destroyBehaviorsRecursive(runtimeRoot2D_);
    }catch(...){
    }
    try{
        detachEngineRecursive(runtimeRoot3D_);
    }catch(...){
    }
    try{
        detachEngineRecursive(runtimeRoot2D_);
    }catch(...){
    }

    engine_.setSceneRoots(
        gamePreview_.root3D(),
        gamePreview_.root2D()
    );
    engine_.setPreviewCamera(nullptr, false);
    engine_.setContentViewport(0.0f, 0.0f, 1.0f, 1.0f);
    engine_.setPipelineMappingGraph(PipelineMappingGraph{});
    try{
        engine_.reloadSceneAssets();
    }catch(const std::exception& exception){
        if(warning.empty()){
            warning = exception.what();
        }
    }catch(...){
    }

    if(runtimeState_ != nullptr){
        try{
            runtimeLibrary_.destroyState(runtimeState_);
        }catch(...){
        }
        runtimeState_ = nullptr;
    }
    runtimeLibrary_.unload();
    runtimeRoot3D_ = nullptr;
    runtimeRoot2D_ = nullptr;
    if(!runtimePreviousCwd_.empty()){
        std::error_code filesystemError;
        std::filesystem::current_path(
            runtimePreviousCwd_,
            filesystemError
        );
        runtimePreviousCwd_.clear();
    }

    runtimeActive_ = false;
    gameRunning_ = false;
    gameStopRequested_ = false;
    gameSignature_ = "<stale>";
    if(!warning.empty()){
        scheduleMessage("Runtime Stop Warning", warning);
    }else if(session_.isOpen()){
        setStatus("Stopped " + session_.project().data.name + " runtime");
    }
}



} // namespace editor
