// In-process game runtime activation/shutdown. The editor loads generated
// project code as a shared module and owns its behavior lifecycle on the UI
// thread.
#include "Editor.hpp"
#include <engine/audio/AudioControl.hpp>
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
        error = Strings::getString("engineg.error.no_project_open");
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
        error = Strings::format(
            "engineg.runtime.error.module_missing",
            pathText(modulePath)
        );
        return false;
    }

    const fs::path previousCwd = fs::current_path(filesystemError);
    if(filesystemError){
        error = Strings::format(
            "engineg.runtime.error.cwd_read",
            filesystemError.message()
        );
        return false;
    }
    fs::current_path(projectRoot, filesystemError);
    if(filesystemError){
        error = Strings::format(
            "engineg.runtime.error.cwd_enter",
            filesystemError.message()
        );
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
        error = Strings::getString("engineg.runtime.error.no_root3d");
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
            engine_.setAudioGraph(AudioGraph{});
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
        engine_.audio().setMuted(true);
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
        engine_.setAudioGraph(AudioGraph{});
        runtimeLibrary_.applyPipelineMappingGraph(runtimeState_, &engine_);
        // Always apply the current project audio settings; this also covers a
        // runtime module built before the setter was part of the configure hook.
        engine_.setAudioPipeline(session_.project().engine.audioPipeline);
        engine_.reloadSceneAssets();
        engine_.audio().setMuted(false);

        startBehaviorsRecursive(runtimeRoot3D_);
        startBehaviorsRecursive(runtimeRoot2D_);
    }catch(const std::exception& exception){
        return rollback(Strings::format(
            "engineg.runtime.error.init_failed",
            exception.what()
        ));
    }catch(...){
        return rollback(Strings::getString(
            "engineg.runtime.error.init_failed_generic"
        ));
    }

    runtimeActive_ = true;
    gameRunning_ = true;
    gameStopRequested_ = false;
    setStatus(Strings::format(
        "engineg.runtime.status.running",
        session_.project().data.name
    ));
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
        warning = Strings::getString(
            "engineg.runtime.error.destroy_unknown"
        );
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
    engine_.setAudioGraph(AudioGraph{});
    try{
        engine_.reloadSceneAssets();
    }catch(const std::exception& exception){
        if(warning.empty()){
            warning = exception.what();
        }
    }catch(...){
    }

    engine_.audio().setMuted(true);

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
        scheduleMessage(
            Strings::getString("engineg.runtime.stop_warning_title"),
            warning
        );
    }else if(session_.isOpen()){
        setStatus(Strings::format(
            "engineg.runtime.status.stopped",
            session_.project().data.name
        ));
    }
}



} // namespace editor
