// Background code generation/build worker and its progress UI.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include "codegen/CodeGenerator.hpp"
#include "editor/build/GamePackager.hpp"

#include <imgui.h>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

#ifndef ENGINEG_CMAKE_EXECUTABLE
#define ENGINEG_CMAKE_EXECUTABLE "cmake"
#endif

#ifndef ENGINEG_TOOLCHAIN_DIR
#define ENGINEG_TOOLCHAIN_DIR ""
#endif

#ifndef ENGINEG_CMAKE_GENERATOR
#define ENGINEG_CMAKE_GENERATOR ""
#endif

namespace editor {

namespace {

struct BuildProcessOutcome {
    bool success = false;
    std::string error;
    std::string log;
};

std::string readBuildLog(const std::filesystem::path& path){
    std::ifstream stream(path, std::ios::binary);
    if(!stream){
        return {};
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    std::string text = buffer.str();
    if(text.size() > 120000){
        text = text.substr(text.size() - 120000);
    }
    return text;
}

std::filesystem::path engineShaderTemplateDirectory(){
#ifdef ENGINEG_SOURCE_DIR
    return std::filesystem::path(ENGINEG_SOURCE_DIR) /
        "assets" / "shaders";
#else
    return std::filesystem::current_path() / "assets" / "shaders";
#endif
}

void syncEngineShaderFiles(
    const std::filesystem::path& projectRoot
){
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path templateDirectory =
        engineShaderTemplateDirectory();
    if(!fs::is_directory(templateDirectory, error) || error){
        return;
    }
    const fs::path destinationDirectory =
        projectRoot / "Assets" / "Shaders";
    fs::create_directories(destinationDirectory, error);
    if(error){
        return;
    }
    for(const fs::directory_entry& entry :
        fs::directory_iterator(templateDirectory, error)){
        if(error){
            break;
        }
        std::error_code entryError;
        if(!entry.is_regular_file(entryError) ||
           entryError ||
           entry.path().extension() != ".spv"){
            continue;
        }
        const fs::path destination =
            destinationDirectory / entry.path().filename();
        const bool forceUpdate =
            entry.path().filename() == "rt.comp.spv" ||
            entry.path().filename() == "rt_hw.comp.spv" ||
            entry.path().filename() == "mesh.frag.spv" ||
            entry.path().filename() == "mesh_oit.frag.spv";
        if(!forceUpdate &&
           fs::exists(destination, entryError) &&
           !entryError){
            continue;
        }
        fs::copy_file(
            entry.path(),
            destination,
            forceUpdate
                ? fs::copy_options::overwrite_existing
                : fs::copy_options::skip_existing,
            entryError
        );
    }
}

std::string buildLogTail(const std::string& log, std::size_t maxCharacters){
    if(log.size() <= maxCharacters){
        return log;
    }
    return log.substr(log.size() - maxCharacters);
}

BuildProcessOutcome runProjectBuildProcess(
    const std::filesystem::path& projectRoot,
    const std::string& projectTarget,
    const std::string& cmakeTarget
){
    BuildProcessOutcome outcome;
    namespace fs = std::filesystem;
    const fs::path binDir = projectRoot / "Bin";
    const fs::path logPath = binDir / "build.log";
    const fs::path tempDir = binDir / "build" / "tmp";

    std::error_code filesystemError;
    fs::create_directories(binDir, filesystemError);
    if(filesystemError){
        outcome.error = Strings::format(
            "engineg.build.error.create_bin",
            filesystemError.message()
        );
        return outcome;
    }

    const std::string cmake = ENGINEG_CMAKE_EXECUTABLE;
    const fs::path toolchainDir(ENGINEG_TOOLCHAIN_DIR);
    const std::string generator = ENGINEG_CMAKE_GENERATOR;
    const std::string configDir = pathText(
        fs::path(ENGINEG_SOURCE_DIR) / "cmake"
    );

    std::vector<std::string> configureArguments{
        cmake,
        "-S",
        ".",
        "-B",
        "Bin/build"
    };
    if(!generator.empty()){
        configureArguments.push_back("-G");
        configureArguments.push_back(generator);
    }
    configureArguments.push_back("-DEngineG_DIR=" + configDir);

    int exitCode = 0;
    if(!engineg::platform::runProcess(
           configureArguments,
           projectRoot,
           logPath,
           false,
           toolchainDir,
           tempDir,
           exitCode,
           outcome.error
       )){
        outcome.log = readBuildLog(logPath);
        return outcome;
    }
    if(exitCode != 0){
        outcome.error = Strings::format(
            "engineg.build.error.configure_failed",
            exitCode
        );
        outcome.log = readBuildLog(logPath);
        return outcome;
    }

    std::vector<std::string> buildArguments{
        cmake,
        "--build",
        "Bin/build"
    };
    if(!cmakeTarget.empty()){
        buildArguments.push_back("--target");
        buildArguments.push_back(cmakeTarget);
    }
    buildArguments.push_back("--parallel");
    buildArguments.push_back("4");

    if(!engineg::platform::runProcess(
           buildArguments,
           projectRoot,
           logPath,
           true,
           toolchainDir,
           tempDir,
           exitCode,
           outcome.error
       )){
        outcome.log = readBuildLog(logPath);
        return outcome;
    }
    outcome.log = readBuildLog(logPath);
    if(exitCode != 0){
        outcome.error = Strings::format(
            "engineg.build.error.build_command_failed",
            exitCode
        );
        return outcome;
    }

    if(cmakeTarget.empty()){
        const fs::path executable =
            binDir /
            engineg::platform::executableFileName(projectTarget);
        if(!fs::is_regular_file(executable)){
            outcome.error = Strings::format(
                "engineg.build.error.output_missing",
                pathText(executable)
            );
            return outcome;
        }
    }

    outcome.success = true;
    return outcome;
}

void runBuildJob(
    std::shared_ptr<BuildJob> job,
    Project project,
    std::filesystem::path projectRoot
){
    try{
        if(job->codegenAttempted){
            job->stage.store(
                BuildJob::Generating,
                std::memory_order_release
            );
            std::string codegenError;
            if(job->fullGeneration){
                job->codegenSuccess = CodeGenerator::generate(
                    project,
                    projectRoot,
                    codegenError
                );
            }else{
                job->codegenSuccess = true;
                for(const int objectId : job->objectIds){
                    if(!CodeGenerator::generateObject(
                           project,
                           projectRoot,
                           objectId,
                           codegenError
                       )){
                        job->codegenSuccess = false;
                        break;
                    }
                }
            }
            if(!job->codegenSuccess){
                job->error = codegenError.empty()
                    ? Strings::getString(
                          "engineg.build.error.codegen_failed"
                      )
                    : codegenError;
                job->success = false;
                job->done.store(true, std::memory_order_release);
                return;
            }
        }

        if(job->rebuild){
            std::error_code cleanError;
            const std::filesystem::path buildDir =
                projectRoot / "Bin" / "build";
            std::filesystem::remove_all(buildDir, cleanError);
            if(cleanError){
                job->error = Strings::format(
                    "engineg.build.error.cannot_clean",
                    buildDir.generic_string(),
                    cleanError.message()
                );
                job->success = false;
                job->done.store(true, std::memory_order_release);
                return;
            }
        }

        job->stage.store(
            BuildJob::Compiling,
            std::memory_order_release
        );
        syncEngineShaderFiles(projectRoot);
        job->buildAttempted = true;
        const std::string cmakeTarget = job->startRuntime
            ? job->projectTarget + "Runtime"
            : std::string{};
        BuildProcessOutcome outcome = runProjectBuildProcess(
            projectRoot,
            job->projectTarget,
            cmakeTarget
        );
        job->buildSuccess = outcome.success;
        job->buildLog = outcome.log;
        job->error = outcome.error;
        job->success = job->codegenSuccess && outcome.success;
        if(job->package && job->success){
            job->stage.store(
                BuildJob::Packaging,
                std::memory_order_release
            );
            job->packageAttempted = true;
            job->packageSuccess = packageGameBinary(
                projectRoot,
                job->projectTarget,
                job->packageRoot,
                job->packageError
            );
            if(!job->packageSuccess){
                job->success = false;
            }
        }
    }catch(const std::exception& exception){
        job->error = Strings::format(
            "engineg.build.error.job_failed",
            exception.what()
        );
        job->success = false;
    }catch(...){
        job->error = Strings::getString(
            "engineg.build.error.job_failed_generic"
        );
        job->success = false;
    }
    job->done.store(true, std::memory_order_release);
}


} // namespace

void EditorApp::buildProject(){
    if(hasValidationErrors()){
        setStatus(Strings::getString("engineg.build.status.blocked"));
        return;
    }
    if(!session_.isOpen() || buildJob_){
        return;
    }

    if(runtimeActive_){
        stopGameRuntime();
    }
    beginBuild(false);
}

void EditorApp::rebuildProject(){
    if(hasValidationErrors()){
        setStatus(Strings::getString("engineg.build.status.rebuild_blocked"));
        return;
    }
    if(!session_.isOpen() || buildJob_){
        return;
    }

    if(runtimeActive_){
        stopGameRuntime();
    }
    beginBuild(false, true);
}

void EditorApp::packageGameTo(){
    if(!session_.isOpen() || buildJob_){
        return;
    }
    if(hasValidationErrors()){
        setStatus(Strings::getString("engineg.build.status.package_blocked"));
        return;
    }

    std::filesystem::path destination;
    std::string error;
    if(!engineg::platform::pickFolder(
           session_.root().parent_path(),
           destination,
           error,
           Strings::getString("engineg.dialog.select_package_destination")
       )){
        if(!error.empty()){
            scheduleMessage(
                Strings::getString("engineg.package.title"),
                error
            );
        }
        return;
    }

    std::string destinationError;
    if(!validateGamePackageDestination(
           session_.root(),
           destination,
           destinationError
       )){
        scheduleMessage(
            Strings::getString("engineg.package.title"),
            destinationError
        );
        return;
    }

    if(runtimeActive_){
        stopGameRuntime();
    }
    beginBuild(false, false, true, destination);
}

void EditorApp::beginBuild(
    bool startRuntime,
    bool rebuild,
    bool package,
    const std::filesystem::path& packageRoot
){
    if(!session_.isOpen() || buildJob_){
        return;
    }
    if(hasValidationErrors()){
        setStatus(Strings::getString("engineg.build.status.blocked"));
        return;
    }
    if(buildThread_.joinable()){
        buildThread_.join();
    }

    auto job = std::make_shared<BuildJob>();
    job->startRuntime = startRuntime;
    job->rebuild = rebuild;
    job->package = package;
    job->packageRoot = packageRoot;
    job->projectTarget = session_.project().data.target;
    job->selectedObjectId = selectedObjectId_;

    if(startRuntime){
        // Usually only the selected/dirty classes are refreshed here. The
        // generated-code check also scans Generated/ for stale classes (for
        // example, a camera deleted while the editor was closed); that falls
        // back to a full regeneration, which deletes stale files and rewrites
        // EngineState. Unchanged files are left untouched by writeText().
        const bool fullGeneration =
            rebuild || codegenFullDirty_ || generatedCodeMissing();
        job->fullGeneration = fullGeneration;
        if(!fullGeneration){
            if(selectedObjectId_ > 0){
                job->objectIds.push_back(selectedObjectId_);
            }
            for(const int objectId : codegenDirtyObjects_){
                if(objectId != selectedObjectId_){
                    job->objectIds.push_back(objectId);
                }
            }
        }
        job->codegenAttempted =
            job->fullGeneration || !job->objectIds.empty();
    }else{
        job->fullGeneration = true;
        job->codegenAttempted = true;
    }

    job->stage.store(BuildJob::Generating, std::memory_order_release);
    Project snapshot = session_.project();
    gameRunning_ = false;
    buildJob_ = job;
    buildPopupRequested_ = true;
    buildThread_ = std::thread(
        runBuildJob,
        job,
        std::move(snapshot),
        session_.root()
    );
}

void EditorApp::pollBuildJob(){
    if(!buildJob_ ||
       !buildJob_->done.load(std::memory_order_acquire)){
        return;
    }

    if(buildThread_.joinable()){
        buildThread_.join();
    }
    auto job = buildJob_;
    buildJob_.reset();

    if(job->codegenAttempted){
        if(job->codegenSuccess){
            if(job->fullGeneration){
                codegenFullDirty_ = false;
                codegenDirtyObjects_.clear();
            }else{
                for(const int objectId : job->objectIds){
                    codegenDirtyObjects_.erase(objectId);
                }
            }
            codegenFailed_ = false;
            codegenError_.clear();
            lastCodegenSelectionId_ = job->selectedObjectId;
        }else{
            codegenFailed_ = true;
            codegenError_ = job->error;
        }
    }

    const auto appendBuildLog = [&](std::string& body){
        if(job->buildAttempted && !job->buildLog.empty()){
            body += "\n\n";
            body += buildLogTail(job->buildLog, 3500);
        }
    };

    if(job->package){
        if(job->success){
            setStatus(Strings::format(
                "engineg.build.status.packaged",
                pathText(job->packageRoot)
            ));
            scheduleMessage(
                Strings::getString(
                    "engineg.build.message.package_complete"
                ),
                Strings::format(
                    "engineg.build.message.packaged_to",
                    pathText(job->packageRoot)
                )
            );
        }else if(job->packageAttempted){
            std::string body = job->packageError;
            if(body.empty()){
                body = job->error.empty()
                    ? Strings::getString(
                          "engineg.build.error.packaging_failed"
                      )
                    : job->error;
            }
            setStatus(
                Strings::getString("engineg.build.status.package_failed")
            );
            scheduleMessage(
                Strings::getString(
                    "engineg.build.message.package_failed"
                ),
                body
            );
        }else{
            std::string body = job->error;
            appendBuildLog(body);
            setStatus(Strings::getString("engineg.build.status.build_failed"));
            scheduleMessage(
                Strings::getString("engineg.build.message.build_failed"),
                body
            );
        }
        return;
    }

    if(job->startRuntime){
        if(job->success){
            std::string activationError;
            if(!activateGameRuntime(activationError)){
                gameRunning_ = false;
                setStatus(Strings::getString(
                    "engineg.build.status.game_start_failed"
                ));
                scheduleMessage(
                    Strings::getString(
                        "engineg.build.message.game_start_failed"
                    ),
                    activationError
                );
            }
        }else{
            gameRunning_ = false;
            std::string body = job->error;
            appendBuildLog(body);
            setStatus(Strings::getString(
                "engineg.build.status.game_build_failed"
            ));
            scheduleMessage(
                Strings::getString(
                    "engineg.build.message.game_start_failed"
                ),
                body
            );
        }
    }else{
        if(job->success){
            setStatus(Strings::format(
                "engineg.build.status.built",
                engineg::platform::executableFileName(
                    job->projectTarget
                )
            ));
        }else{
            std::string body = job->error;
            appendBuildLog(body);
            setStatus(Strings::getString("engineg.build.status.build_failed"));
            scheduleMessage(
                Strings::getString("engineg.build.message.build_failed"),
                body
            );
        }
    }
}

void EditorApp::drawBuildModal(){
    if(!ImGui::BeginPopupModal(
           uiTitle(kPopupBuilding).c_str(),
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    if(!buildJob_){
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    const int stage = buildJob_->stage.load(
        std::memory_order_acquire
    );
    const bool compiling = stage == BuildJob::Compiling;
    const bool packaging = stage == BuildJob::Packaging;
    const std::string stageText = packaging
        ? Strings::getString("engineg.build.stage.packaging")
        : (compiling
            ? Strings::getString("engineg.build.stage.compiling")
            : Strings::getString("engineg.build.stage.generating"));

    ImGui::TextUnformatted(stageText.c_str());

    if(packaging){
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.build.packaging_hint").c_str()
        );
    }else if(compiling && session_.isOpen()){
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.build.log_label").c_str()
        );
        const std::filesystem::path logPath =
            session_.root() / "Bin" / "build.log";
        const std::string log = readBuildLog(logPath);
        ImGui::BeginChild(
            "##buildProgressLog",
            ImVec2(520.0f, 180.0f),
            true
        );
        if(log.empty()){
            ImGui::TextDisabled(
                "%s",
                Strings::getString(
                    "engineg.build.waiting_for_compiler"
                ).c_str()
            );
        }else{
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(
                buildLogTail(log, 4000).c_str()
            );
            ImGui::PopTextWrapPos();
        }
        ImGui::EndChild();
    }else{
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.build.responsive_hint").c_str()
        );
    }

    ImGui::EndPopup();
}


} // namespace editor
