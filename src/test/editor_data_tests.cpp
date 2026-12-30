#include <editor/codegen/CodeGenerator.hpp>
#include <editor/build/GamePackager.hpp>
#include <editor/pipeline/PipelineModel.hpp>
#include <editor/panels/AudioPipelineUi.hpp>
#include <editor/project/ProjectData.hpp>
#include <editor/project/ProjectJson.hpp>
#include <editor/project/ProjectSession.hpp>
#include <editor/project/ProjectValidation.hpp>
#include <editor/Strings.hpp>

#include <platform/EngineGPlatform.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <regex>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace editor;
namespace fs = std::filesystem;

int failureCount = 0;

void check(bool condition, const char* expression, int line){
    if(!condition){
        std::fprintf(stderr, "editor_data_tests:%d: check failed: %s\n", line, expression);
        ++failureCount;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

bool hasIssue(
    const ValidationResult& result,
    Severity severity,
    const std::string& text
){
    for(const ValidationIssue& issue : result.issues){
        if(issue.severity == severity &&
           issue.message.find(text) != std::string::npos){
            return true;
        }
    }
    return false;
}

bool verifyIssue(
    const ValidationResult& result,
    Severity severity,
    const std::string& text,
    int line
){
    if(hasIssue(result, severity, text)){
        return true;
    }

    std::fprintf(
        stderr,
        "editor_data_tests:%d: missing %s containing \"%s\"\n%s\n",
        line,
        severity == Severity::Error ? "error" : "warning",
        text.c_str(),
        result.summary().c_str()
    );
    ++failureCount;
    return false;
}

#define CHECK_ISSUE(result, severity, text) \
    verifyIssue((result), (severity), (text), __LINE__)

fs::path makeTempRoot(const std::string& label){
    static int counter = 0;
    const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()
    ).count();

    const fs::path root =
        fs::temp_directory_path()
        / ("engineg_editor_data_tests_" + label + "_"
           + std::to_string(stamp) + "_" + std::to_string(++counter));
    std::error_code error;
    fs::remove_all(root, error);
    return root;
}

ProjectCreateOptions makeOptions(){
    ProjectCreateOptions options;
    options.shaderTemplateDir = fs::path(ENGINEG_SOURCE_DIR) / "assets" / "shaders";
    return options;
}

std::string readText(const fs::path& path){
    std::ifstream stream(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

void writeText(const fs::path& path, const std::string& text){
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << text;
}

std::string replaceOnce(
    std::string text,
    const std::string& from,
    const std::string& to
){
    const std::size_t position = text.find(from);
    if(position != std::string::npos){
        text.replace(position, from.size(), to);
    }
    return text;
}

bool hasTemporaryFiles(const fs::path& root){
    std::error_code error;
    for(fs::recursive_directory_iterator iterator(root, error), end;
        iterator != end;
        iterator.increment(error)){
        if(error){
            return false;
        }
        if(iterator->is_regular_file() &&
           iterator->path().extension() == ".tmp"){
            return true;
        }
    }
    return false;
}

ObjectData& addChild(Project& project, ObjectData object, int parentId){
    object.id = 0;
    object.parent = parentId;
    ObjectData& added = project.addObject(std::move(object));
    const int id = added.id;
    ObjectData* parent = project.findObject(parentId);
    CHECK(parent != nullptr);
    if(parent != nullptr){
        parent->children.push_back(id);
    }
    return added;
}

void testCreateOpenAndReopen(){
    const fs::path root = makeTempRoot("create");
    ProjectCreateOptions options = makeOptions();
    options.data.name = "Demo";
    options.data.target = "Demo";
    options.data.window = WindowData{1600, 900, "Demo"};

    ProjectSession session;
    std::string error;
    const bool created = session.create(root, options, error);
    if(!created){
        std::fprintf(stderr, "create failed: %s\n", error.c_str());
    }
    CHECK(created);
    CHECK(session.isOpen());
    CHECK(session.root() == fs::absolute(root).lexically_normal());

    for(const char* directory : {
            "Assets/Images", "Assets/Models", "Assets/Shaders",
            "Assets/Fonts", "Scripts", "Bin", "Generated", "Objects"}){
        CHECK(fs::is_directory(root / directory));
    }
    for(const char* file : {
            "data.json", "Objects/engine.json", "Objects/1.json",
            "Objects/2.json", "CMakeLists.txt", ".gitignore",
            "Assets/Shaders/mesh.json", "Assets/Shaders/mesh_skin.vert.spv"}){
        CHECK(fs::is_regular_file(root / file));
    }

    const std::string dataText = readText(root / "data.json");
    CHECK(dataText.find("\"format\": \"engineg.data\"") != std::string::npos);
    CHECK(dataText.find("\"version\": 2") != std::string::npos);
    CHECK(dataText.find("\"engine\"") != std::string::npos);
    CHECK(dataText.find("\"audio\"") != std::string::npos);
    CHECK(dataText.find("\"name\": \"Demo\"") != std::string::npos);
    CHECK(dataText.find('\r') == std::string::npos);
    CHECK(!dataText.empty() && dataText.back() == '\n');

    const std::string cmakeText = readText(root / "CMakeLists.txt");
    CHECK(cmakeText.find("find_package(EngineG CONFIG REQUIRED)") != std::string::npos);
    CHECK(cmakeText.find("engineg_add_project(Demo)") != std::string::npos);

    const std::string gitignore = readText(root / ".gitignore");
    CHECK(gitignore.find("/Bin/") != std::string::npos);
    CHECK(gitignore.find("/Generated/") != std::string::npos);
    CHECK(gitignore.find("*.tmp") != std::string::npos);

    CHECK(!session.validation().hasErrors());
    CHECK(!hasIssue(session.validation(), Severity::Warning, "no 3D camera"));

    const Project& project = session.project();
    CHECK(project.data.name == "Demo");
    CHECK(project.data.target == "Demo");
    CHECK(project.data.window.width == 1600);
    CHECK(project.data.window.height == 900);
    CHECK(project.engine.format == kEngineStateFormat);
    CHECK(project.engine.world3D == 1);
    CHECK(project.engine.ui2D == 2);
    CHECK(project.engine.pipes.empty());
    CHECK(project.objects.size() == 2);
    CHECK(project.nextObjectId == 3);

    const ObjectData* root3D = project.findObject(1);
    CHECK(root3D != nullptr);
    if(root3D != nullptr){
        CHECK(root3D->id == 1);
        CHECK(root3D->name == "Root3D");
        CHECK(root3D->className == "Root3D");
        CHECK(root3D->world == World::ThreeD);
        CHECK(root3D->parent == 0);
        CHECK(root3D->children.empty());
        CHECK(root3D->transform.has_value());
        CHECK(!root3D->transform2D.has_value());
        CHECK(root3D->behaviors.empty());
    }

    const ObjectData* root2D = project.findObject(2);
    CHECK(root2D != nullptr);
    if(root2D != nullptr){
        CHECK(root2D->className == "UiRoot");
        CHECK(root2D->world == World::TwoD);
        CHECK(root2D->parent == 0);
        CHECK(!root2D->transform.has_value());
        CHECK(root2D->transform2D.has_value());
    }

    session.close();
    CHECK(!session.isOpen());

    ProjectSession reopened;
    const bool opened = reopened.open(root, error);
    if(!opened){
        std::fprintf(stderr, "reopen failed: %s\n", error.c_str());
    }
    CHECK(opened);
    CHECK(reopened.validation().errorCount() == 0);
    CHECK(reopened.project().objects.size() == 2);
    CHECK(reopened.project().nextObjectId == 3);
    CHECK(reopened.project().data.window.title == "Demo");
    const ObjectData* reopened2D = reopened.project().findObject(2);
    CHECK(reopened2D != nullptr && reopened2D->className == "UiRoot");

    ProjectSession second;
    const bool createdAgain = second.create(root, options, error);
    CHECK(!createdAgain);
    CHECK(error.find("not empty") != std::string::npos);

    std::error_code removeError;
    fs::remove_all(root, removeError);
}

void testSaveRoundTrip(){
    const fs::path root = makeTempRoot("save");
    ProjectSession session;
    std::string error;
    const bool created = session.create(root, makeOptions(), error);
    CHECK(created);

    Project& project = session.project();
    project.engine.pipes.push_back(PipeData{1});

    ObjectData cameraObject =
        makeObjectData(0, World::ThreeD, "MainCamera", "MainCamera");
    cameraObject.transform->translate = {2.4, 2.1, 3.6};
    cameraObject.transform->rotate = {0.0, 0.3826834, 0.0, 0.9238795};
    cameraObject.props.camera = CameraPropData{};
    cameraObject.props.camera->fov = 1.2;
    cameraObject.props.camera->nearPlane = 0.05;
    cameraObject.props.camera->farPlane = 500.0;
    cameraObject.props.camera->rayTracing = true;
    cameraObject.props.camera->rayTracingSupersampling = 2;
    cameraObject.props.camera->raytracingShader = "custom_rt.json";
    cameraObject.props.graphicPipeInput = GraphicPipeInputPropData{1};
    ObjectData& camera = addChild(project, std::move(cameraObject), 1);
    const int cameraId = camera.id;
    CHECK(cameraId == 3);

    ObjectData canvasObject =
        makeObjectData(0, World::TwoD, "GameCanvas", "GameCanvas");
    canvasObject.transform2D->position = {0.05, 0.05, 1.0};
    canvasObject.transform2D->width = 0.5;
    canvasObject.transform2D->height = 0.5;
    canvasObject.props.canvas = CanvasPropData{1};
    ObjectData& canvas = addChild(project, std::move(canvasObject), 2);
    const int canvasId = canvas.id;
    CHECK(canvasId == 4);
    project.engine.propertyPipes.push_back(PropertyPipeData{
        2,
        canvasId,
        "actualWidth",
        cameraId,
        "targetWidth"
    });
    project.engine.propertyPipes.push_back(PropertyPipeData{
        3,
        canvasId,
        "actualHeight",
        cameraId,
        "targetHeight"
    });

    ObjectData tableObject =
        makeObjectData(0, World::ThreeD, "Table", "Table");
    tableObject.transform->translate = {1.0, 0.0, -2.0};
    tableObject.transform->scale = {0.8, 0.8, 0.8};
    tableObject.props.mesh = MeshPropData{"tests/table.glb", {0.8, 0.7, 0.6}};
    tableObject.props.shader = ShaderPropData{"mesh.json"};
    tableObject.props.animator = AnimatorPropData{"Walk", 1.25f, false, true};
    ObjectData& table = addChild(project, std::move(tableObject), 1);
    const int tableId = table.id;
    CHECK(tableId == 5);
    CHECK(project.nextObjectId == 6);

    writeText(
        root / "Assets" / "Shaders" / "custom_rt.json",
        "{\n    \"shader\": \"rt.comp.spv\"\n}\n"
    );

    const ValidationResult beforeSave = session.validate();
    CHECK(!beforeSave.hasErrors());
    CHECK(!hasIssue(beforeSave, Severity::Warning, "raytracingShader"));

    const bool saved = session.save(error);
    if(!saved){
        std::fprintf(stderr, "save failed: %s\n", error.c_str());
    }
    CHECK(saved);

    const std::string cameraText = readText(root / "Objects" / "3.json");
    CHECK(cameraText.find("\"graphicPipeInput\"") != std::string::npos);
    CHECK(cameraText.find("\"pipe\": 1") != std::string::npos);
    CHECK(cameraText.find("\"transform2D\"") == std::string::npos);
    CHECK(cameraText.find("\"raytracingShader\": \"custom_rt.json\"") !=
          std::string::npos);

    const std::string canvasText = readText(root / "Objects" / "4.json");
    CHECK(canvasText.find("\"canvas\"") != std::string::npos);

    const std::string tableText = readText(root / "Objects" / "5.json");
    CHECK(tableText.find("\"animator\"") != std::string::npos);
    CHECK(tableText.find("\"clip\": \"Walk\"") != std::string::npos);
    CHECK(tableText.find("\"speed\": 1.25") != std::string::npos);
    CHECK(tableText.find("\"source\": \"tests/table.glb\"") != std::string::npos);

    const std::string engineText = readText(root / "Objects" / "engine.json");
    CHECK(engineText.find("\"imageWidth\"") == std::string::npos);
    CHECK(engineText.find("\"imageHeight\"") == std::string::npos);
    CHECK(engineText.find("\"propertyPipes\"") != std::string::npos);
    CHECK(engineText.find("\"sourcePort\": \"actualWidth\"") != std::string::npos);
    CHECK(engineText.find("\"targetPort\": \"targetWidth\"") != std::string::npos);

    session.close();
    ProjectSession reopened;
    const bool opened = reopened.open(root, error);
    if(!opened){
        std::fprintf(stderr, "reopen failed: %s\n", error.c_str());
    }
    CHECK(opened);
    CHECK(!reopened.validation().hasErrors());

    const Project& loaded = reopened.project();
    CHECK(loaded.nextObjectId == 6);
    CHECK(loaded.engine.pipes.size() == 1);
    if(!loaded.engine.pipes.empty()){
        CHECK(loaded.engine.pipes[0].id == 1);
    }
    CHECK(loaded.engine.propertyPipes.size() == 2);
    if(loaded.engine.propertyPipes.size() == 2){
        CHECK(loaded.engine.propertyPipes[0].id == 2);
        CHECK(loaded.engine.propertyPipes[0].sourceObject == canvasId);
        CHECK(loaded.engine.propertyPipes[0].sourcePort == "actualWidth");
        CHECK(loaded.engine.propertyPipes[0].targetObject == cameraId);
        CHECK(loaded.engine.propertyPipes[0].targetPort == "targetWidth");
    }

    const ObjectData* loadedCamera = loaded.findObject(cameraId);
    CHECK(loadedCamera != nullptr);
    if(loadedCamera != nullptr){
        CHECK(loadedCamera->parent == 1);
        CHECK(loadedCamera->props.camera.has_value());
        CHECK(loadedCamera->props.camera->rayTracing);
        CHECK(loadedCamera->props.camera->rayTracingSupersampling == 2);
        CHECK(loadedCamera->props.camera->raytracingShader == "custom_rt.json");
        CHECK(std::fabs(loadedCamera->props.camera->fov - 1.2) < 1.0e-12);
        CHECK(loadedCamera->props.camera->farPlane == 500.0);
        CHECK(loadedCamera->props.graphicPipeInput.has_value());
        CHECK(loadedCamera->props.graphicPipeInput->pipe == 1);
        CHECK(std::fabs(loadedCamera->transform->translate[1] - 2.1) < 1.0e-12);
    }

    const ObjectData* loadedCanvas = loaded.findObject(canvasId);
    CHECK(loadedCanvas != nullptr);
    if(loadedCanvas != nullptr){
        CHECK(loadedCanvas->parent == 2);
        CHECK(loadedCanvas->transform2D.has_value());
        CHECK(loadedCanvas->transform2D->width == 0.5);
        CHECK(loadedCanvas->transform2D->height == 0.5);
        CHECK(loadedCanvas->props.canvas.has_value());
        CHECK(loadedCanvas->props.canvas->pipe == 1);
    }

    const ObjectData* loadedTable = loaded.findObject(tableId);
    CHECK(loadedTable != nullptr);
    if(loadedTable != nullptr){
        CHECK(loadedTable->props.mesh.has_value());
        CHECK(loadedTable->props.mesh->source == "tests/table.glb");
        CHECK(loadedTable->props.shader.has_value());
        CHECK(loadedTable->props.shader->config == "mesh.json");
        CHECK(loadedTable->props.animator.has_value());
        CHECK(loadedTable->props.animator->clip == "Walk");
        CHECK(loadedTable->props.animator->speed == 1.25f);
        CHECK(!loadedTable->props.animator->loop);
        CHECK(loadedTable->props.animator->autoplay);
    }

    const ObjectData* loaded3DRoot = loaded.findObject(1);
    const ObjectData* loaded2DRoot = loaded.findObject(2);
    CHECK(loaded3DRoot != nullptr);
    CHECK(loaded2DRoot != nullptr);
    if(loaded3DRoot != nullptr){
        CHECK(
            loaded3DRoot->children ==
            std::vector<int>({cameraId, tableId})
        );
    }
    if(loaded2DRoot != nullptr){
        CHECK(loaded2DRoot->children == std::vector<int>({canvasId}));
    }

    // Within an open session, deleted ids are not reused.
    CHECK(reopened.project().allocateObjectId() == 6);
    reopened.project().objects.erase(tableId);
    if(loaded3DRoot != nullptr){
        ObjectData* root3D = reopened.project().findObject(1);
        CHECK(root3D != nullptr);
        if(root3D != nullptr){
            root3D->children.erase(
                std::remove(root3D->children.begin(), root3D->children.end(), tableId),
                root3D->children.end()
            );
        }
    }

    const bool savedAfterDelete = reopened.save(error);
    CHECK(savedAfterDelete);
    CHECK(!fs::exists(root / "Objects" / "5.json"));
    CHECK(!hasTemporaryFiles(root));

    ProjectSession third;
    const bool openedAgain = third.open(root, error);
    CHECK(openedAgain);
    CHECK(third.project().findObject(tableId) == nullptr);
    CHECK(third.project().objects.size() == 4);
    CHECK(third.project().nextObjectId == 5);

    std::error_code removeError;
    fs::remove_all(root, removeError);
}

void testValidationWarnings(){
    const fs::path root = makeTempRoot("warnings");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));

    Project& project = session.project();

    ObjectData animated =
        makeObjectData(0, World::ThreeD, "AnimatedOnly", "AnimatedOnly");
    animated.props.animator = AnimatorPropData{};
    addChild(project, std::move(animated), 1);

    ObjectData unshaded =
        makeObjectData(0, World::ThreeD, "UnshadedMesh", "UnshadedMesh");
    unshaded.props.mesh = MeshPropData{"bare/thing.obj", {1.0, 1.0, 1.0}};
    addChild(project, std::move(unshaded), 1);

    ObjectData rectA = makeObjectData(0, World::TwoD, "PanelA", "PanelA");
    rectA.transform2D->position = {0.1, 0.1, 0.5};
    rectA.transform2D->width = 0.2;
    rectA.transform2D->height = 0.2;
    rectA.props.rect = Rect2DPropData{{1.0, 0.0, 0.0, 0.5}};
    addChild(project, std::move(rectA), 2);

    ObjectData rectB = makeObjectData(0, World::TwoD, "PanelB", "PanelB");
    rectB.transform2D->position = {0.4, 0.1, 0.5};
    rectB.transform2D->width = 0.2;
    rectB.transform2D->height = 0.2;
    rectB.props.rect = Rect2DPropData{{0.0, 1.0, 0.0, 0.5}};
    addChild(project, std::move(rectB), 2);

    ObjectData cameraA =
        makeObjectData(0, World::ThreeD, "CameraA", "CameraA");
    cameraA.props.camera = CameraPropData{};
    addChild(project, std::move(cameraA), 1);

    ObjectData cameraB =
        makeObjectData(0, World::ThreeD, "CameraB", "CameraB");
    cameraB.props.camera = CameraPropData{};
    cameraB.props.camera->rayTracing = true;
    cameraB.props.camera->rayTracingSupersampling = 2;
    addChild(project, std::move(cameraB), 1);

    const ValidationResult result = session.validate();
    CHECK(!result.hasErrors());
    CHECK_ISSUE(result, Severity::Warning, "animator: object has no mesh");
    CHECK_ISSUE(result, Severity::Warning, "mesh but no shader");
    CHECK_ISSUE(result, Severity::Warning, "is duplicated by rect objects");
    CHECK_ISSUE(result, Severity::Warning, "camera has no graphicPipeInput");
    CHECK(!hasIssue(result, Severity::Warning, "no 3D camera"));

    std::error_code removeError;
    fs::remove_all(root, removeError);
}

void testPipelineGraphValidation(){
    const fs::path root = makeTempRoot("pipeline");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));

    Project& project = session.project();
    project.engine.pipes.push_back(PipeData{1});

    ObjectData cameraObject =
        makeObjectData(0, World::ThreeD, "PipelineCamera", "PipelineCamera");
    cameraObject.props.camera = CameraPropData{};
    cameraObject.props.graphicPipeInput = GraphicPipeInputPropData{1};
    ObjectData& camera = addChild(project, std::move(cameraObject), 1);
    const int cameraId = camera.id;

    ObjectData canvasObject =
        makeObjectData(0, World::TwoD, "PipelineCanvas", "PipelineCanvas");
    canvasObject.transform2D->width = 0.5;
    canvasObject.transform2D->height = 0.25;
    canvasObject.props.canvas = CanvasPropData{1};
    ObjectData& canvas = addChild(project, std::move(canvasObject), 2);
    const int canvasId = canvas.id;

    // Camera IO inputs (width/height) are separate required int inputs.
    ValidationResult missing = session.validate();
    CHECK(missing.hasErrors());
    CHECK_ISSUE(missing, Severity::Error, "Target Width");
    CHECK_ISSUE(missing, Severity::Error, "Target Height");

    project.engine.propertyPipes.push_back(PropertyPipeData{
        2,
        canvasId,
        "actualWidth",
        cameraId,
        "targetWidth"
    });
    project.engine.propertyPipes.push_back(PropertyPipeData{
        3,
        canvasId,
        "actualHeight",
        cameraId,
        "targetHeight"
    });

    const ValidationResult valid = session.validate();
    CHECK(!valid.hasErrors());

    const PipelineGraph graph = buildPipelineGraph(project);
    CHECK(graph.valid());
    CHECK(graph.dynamicLinks.size() == 1);
    CHECK(graph.propertyLinks.size() == 2);
    CHECK(graph.topoOrder.size() == 2);
    if(graph.topoOrder.size() == 2){
        CHECK(graph.topoOrder[0] == cameraId);
        CHECK(graph.topoOrder[1] == canvasId);
    }
    bool hasWidthOutput = false;
    bool hasHeightOutput = false;
    for(const PipelineNode& node : graph.nodes){
        if(node.objectId != canvasId){
            continue;
        }
        for(const PipelinePort& port : node.outputs){
            hasWidthOutput = hasWidthOutput || port.id == "actualWidth";
            hasHeightOutput = hasHeightOutput || port.id == "actualHeight";
        }
    }
    CHECK(hasWidthOutput);
    CHECK(hasHeightOutput);

    std::string generateError;
    const bool generated = CodeGenerator::generate(
        project,
        root,
        generateError
    );
    if(!generated){
        std::fprintf(stderr, "pipeline codegen failed: %s\n",
                     generateError.c_str());
    }
    CHECK(generated);
    const std::string generatedState =
        readText(root / "Generated" / "EngineState.cpp");
    CHECK(generatedState.find("pipelineMappingGraph") != std::string::npos);
    CHECK(generatedState.find("PipelineMappingPortKind::Image") !=
          std::string::npos);
    CHECK(generatedState.find("PipelineMappingPortKind::Integer") !=
          std::string::npos);
    CHECK(generatedState.find("\"targetWidth\"") != std::string::npos);

    // Different pipe kinds cannot connect: an image output cannot feed an int
    // IO input through an integer property pipe.
    project.engine.propertyPipes[0].sourceObject = cameraId;
    project.engine.propertyPipes[0].sourcePort = "image";
    const ValidationResult mismatch = session.validate();
    CHECK(mismatch.hasErrors());
    CHECK_ISSUE(mismatch, Severity::Error, "port type mismatch");
    project.engine.propertyPipes[0].sourceObject = canvasId;
    project.engine.propertyPipes[0].sourcePort = "actualWidth";
    CHECK(!session.validate().hasErrors());

    // Replace the direct camera -> canvas image pipe with an Invert tool.
    project.engine.pipes.clear();
    project.objects[cameraId].props.graphicPipeInput->pipe = 0;
    project.objects[canvasId].props.canvas->pipe = 0;
    PipelineToolData invert;
    invert.id = -1;
    invert.kind = PipelineToolKind::Invert;
    project.engine.pipelineTools.push_back(invert);
    project.engine.pipelineLinks.push_back(PipelineLinkData{
        4, cameraId, "image", -1, "image", true
    });
    project.engine.pipelineLinks.push_back(PipelineLinkData{
        5, -1, "image", canvasId, "image", true
    });
    const ValidationResult toolValidation = session.validate();
    CHECK(!toolValidation.hasErrors());
    const PipelineGraph toolGraph = buildPipelineGraph(project);
    CHECK(toolGraph.valid());
    CHECK(toolGraph.nodes.size() == 3);
    CHECK(toolGraph.dynamicLinks.size() == 2);
    CHECK(toolGraph.topoOrder.size() == 3);
    if(toolGraph.topoOrder.size() == 3){
        CHECK(toolGraph.topoOrder[0] == cameraId);
        CHECK(toolGraph.topoOrder[1] == -1);
        CHECK(toolGraph.topoOrder[2] == canvasId);
    }
    std::string toolGenerateError;
    CHECK(CodeGenerator::generate(project, root, toolGenerateError));
    const std::string toolState =
        readText(root / "Generated" / "EngineState.cpp");
    CHECK(toolState.find("PipelineMappingNodeKind::Invert") !=
          std::string::npos);
    CHECK(toolState.find("graph.order") != std::string::npos);

    std::error_code removeError;
    fs::remove_all(root, removeError);
}

void testValidationErrorsAndOpenWithErrors(){
    const fs::path root = makeTempRoot("errors");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));

    Project& project = session.project();
    project.engine.pipes.push_back(PipeData{1});
    project.engine.pipes.push_back(PipeData{2});

    ObjectData duplicateA =
        makeObjectData(0, World::ThreeD, "Duplicate", "DuplicateA");
    addChild(project, std::move(duplicateA), 1);
    ObjectData duplicateB =
        makeObjectData(0, World::ThreeD, "Duplicate", "DuplicateB");
    addChild(project, std::move(duplicateB), 1);

    ObjectData reserved =
        makeObjectData(0, World::ThreeD, "Mesh", "ReservedName");
    addChild(project, std::move(reserved), 1);

    // Parent set, but the parent does not list this object in children.
    ObjectData orphan =
        makeObjectData(0, World::ThreeD, "Orphan", "Orphan");
    orphan.parent = 1;
    project.addObject(std::move(orphan));

    ObjectData cameraOne =
        makeObjectData(0, World::ThreeD, "CameraOne", "CameraOne");
    cameraOne.props.camera = CameraPropData{};
    cameraOne.props.graphicPipeInput = GraphicPipeInputPropData{1};
    addChild(project, std::move(cameraOne), 1);

    ObjectData cameraTwo =
        makeObjectData(0, World::ThreeD, "CameraTwo", "CameraTwo");
    cameraTwo.props.camera = CameraPropData{};
    cameraTwo.props.graphicPipeInput = GraphicPipeInputPropData{1};
    addChild(project, std::move(cameraTwo), 1);

    ObjectData cameraThree =
        makeObjectData(0, World::ThreeD, "CameraThree", "CameraThree");
    cameraThree.props.camera = CameraPropData{};
    cameraThree.props.graphicPipeInput = GraphicPipeInputPropData{2};
    addChild(project, std::move(cameraThree), 1);

    ObjectData cameraMissingPipe =
        makeObjectData(0, World::ThreeD, "CameraMissingPipe", "CameraMissingPipe");
    cameraMissingPipe.props.camera = CameraPropData{};
    cameraMissingPipe.props.graphicPipeInput = GraphicPipeInputPropData{99};
    addChild(project, std::move(cameraMissingPipe), 1);

    ObjectData canvasOne =
        makeObjectData(0, World::TwoD, "CanvasOne", "CanvasOne");
    canvasOne.props.canvas = CanvasPropData{1};
    addChild(project, std::move(canvasOne), 2);

    ObjectData canvasTwo =
        makeObjectData(0, World::TwoD, "CanvasTwo", "CanvasTwo");
    canvasTwo.props.canvas = CanvasPropData{1};
    addChild(project, std::move(canvasTwo), 2);

    const ValidationResult result = session.validate();
    CHECK(result.hasErrors());
    CHECK_ISSUE(result, Severity::Error, "is already used by object");
    CHECK_ISSUE(result, Severity::Error, "reserved name");
    CHECK_ISSUE(result, Severity::Error, "does not list object");
    CHECK_ISSUE(result, Severity::Error, "referenced as camera input by objects");
    CHECK_ISSUE(result, Severity::Error, "GraphicPipe 99 does not exist");
    CHECK_ISSUE(result, Severity::Error, "referenced as canvas output by objects");
    CHECK_ISSUE(result, Severity::Warning, "has no canvas output");

    // Semantic validation errors are persisted and reopened for repair; they
    // are not treated as fatal load errors.
    const bool saved = session.save(error);
    CHECK(saved);
    CHECK(session.validation().hasErrors());

    session.close();
    ProjectSession reopened;
    const bool opened = reopened.open(root, error);
    if(!opened){
        std::fprintf(stderr, "open with semantic errors failed: %s\n", error.c_str());
    }
    CHECK(opened);
    CHECK(reopened.validation().hasErrors());
    CHECK_ISSUE(reopened.validation(), Severity::Error, "does not list object");

    std::error_code removeError;
    fs::remove_all(root, removeError);
}

void testFatalLoadErrors(){
    std::string error;

    {
        const fs::path root = makeTempRoot("version");
        ProjectSession session;
        CHECK(session.create(root, makeOptions(), error));
        session.close();
        std::string data = readText(root / "data.json");
        data = replaceOnce(data, "\"version\": 2", "\"version\": 3");
        writeText(root / "data.json", data);

        ProjectSession reopened;
        CHECK(!reopened.open(root, error));
        CHECK(error.find("unsupported version 3") != std::string::npos);

        std::error_code removeError;
        fs::remove_all(root, removeError);
    }

    {
        const fs::path root = makeTempRoot("id_mismatch");
        ProjectSession session;
        CHECK(session.create(root, makeOptions(), error));
        session.close();
        std::string objectText = readText(root / "Objects" / "1.json");
        objectText = replaceOnce(objectText, "\"id\": 1", "\"id\": 99");
        writeText(root / "Objects" / "1.json", objectText);

        ProjectSession reopened;
        CHECK(!reopened.open(root, error));
        CHECK(error.find("does not match file name") != std::string::npos);

        std::error_code removeError;
        fs::remove_all(root, removeError);
    }

    {
        const fs::path root = makeTempRoot("invalid_json");
        ProjectSession session;
        CHECK(session.create(root, makeOptions(), error));
        session.close();
        writeText(root / "Objects" / "engine.json", "{ not it");

        ProjectSession reopened;
        CHECK(!reopened.open(root, error));
        CHECK(error.find("invalid JSON") != std::string::npos);

        std::error_code removeError;
        fs::remove_all(root, removeError);
    }

    {
        const fs::path root = makeTempRoot("bad_name");
        ProjectSession session;
        CHECK(session.create(root, makeOptions(), error));
        session.close();
        fs::copy_file(root / "Objects" / "1.json", root / "Objects" / "01.json");

        ProjectSession reopened;
        CHECK(!reopened.open(root, error));
        CHECK(error.find("object file name must be <id>.json") != std::string::npos);

        std::error_code removeError;
        fs::remove_all(root, removeError);
    }
}

void testFailedSessionOperationsPreserveProject(){
    const fs::path root = makeTempRoot("preserve");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));

    const fs::path openRoot = session.root();
    const std::size_t objectCount = session.project().objects.size();

    CHECK(!session.open(root / "does-not-exist", error));
    CHECK(session.isOpen());
    CHECK(session.root() == openRoot);
    CHECK(session.project().objects.size() == objectCount);
    CHECK(session.project().engine.world3D == 1);

    CHECK(!session.create(root, makeOptions(), error));
    CHECK(error.find("not empty") != std::string::npos);
    CHECK(session.isOpen());
    CHECK(session.root() == openRoot);
    CHECK(session.project().objects.size() == objectCount);
    CHECK(session.project().engine.world3D == 1);

    std::error_code removeError;
    fs::remove_all(root, removeError);
}

void testJsonDefaultsAndErrors(){
    const std::string objectText =
        "{\n"
        "  \"id\": 3,\n"
        "  \"name\": \"Animated\",\n"
        "  \"class\": \"Animated\",\n"
        "  \"world\": \"3d\",\n"
        "  \"parent\": 1,\n"
        "  \"children\": [],\n"
        "  \"transform\": {\n"
        "    \"translate\": [0, 0, 0],\n"
        "    \"rotate\": [0, 0, 0, 1],\n"
        "    \"scale\": [1, 1, 1]\n"
        "  },\n"
        "  \"props\": {\n"
        "    \"graphicPipeInput\": {},\n"
        "    \"animator\": {}\n"
        "  },\n"
        "  \"behavior\": []\n"
        "}\n";

    ValidationResult issues;
    ObjectData object;
    const bool parsed = parseObject(objectText, object, issues, "Objects/3.json");
    CHECK(parsed);
    CHECK(issues.issues.empty());
    CHECK(object.props.animator.has_value());
    if(object.props.animator.has_value()){
        CHECK(object.props.animator->clip.empty());
        CHECK(object.props.animator->speed == 1.0f);
        CHECK(object.props.animator->loop);
        CHECK(object.props.animator->autoplay);
    }
    CHECK(object.props.graphicPipeInput.has_value());
    if(object.props.graphicPipeInput.has_value()){
        CHECK(object.props.graphicPipeInput->pipe == 0);
    }

    const std::string unknownPropText = replaceOnce(
        objectText,
        "\"animator\": {}",
        "\"animator\": {}, \"bogus\": {}"
    );
    issues = ValidationResult{};
    ObjectData rejected;
    CHECK(!parseObject(unknownPropText, rejected, issues, "Objects/3.json"));
    CHECK_ISSUE(issues, Severity::Error, "unknown property");

    const std::string wrongTypeText = replaceOnce(
        objectText,
        "\"transform\": {",
        "\"transform\": \"invalid\", \"unused\": {"
    );
    issues = ValidationResult{};
    CHECK(!parseObject(wrongTypeText, rejected, issues, "Objects/3.json"));

    issues = ValidationResult{};
    ProjectData data;
    CHECK(!parseProjectData("{\"format\":\"engineg.data\"}", data, issues, "data.json"));
    CHECK(issues.hasErrors());

    issues = ValidationResult{};
    EngineStateData engine;
    CHECK(!parseEngineState(
        "{\"format\":\"engineg.engine\",\"version\":1,"
        "\"roots\":{\"world3D\":1,\"ui2D\":2},"
        "\"pipes\":[{\"id\":1,\"name\":\"Main\",\"imageWidth\":1280,"
        "\"imageHeight\":720}]}",
        engine,
        issues,
        "Objects/engine.json"
    ));
    CHECK_ISSUE(issues, Severity::Error, "pipes[0].name: unknown field");
}

void testCodeGeneratorBasics(){
    const fs::path root = makeTempRoot("codegen");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));

    const bool generated = CodeGenerator::generate(
        session.project(),
        root,
        error
    );
    if(!generated){
        std::fprintf(stderr, "codegen failed: %s\n", error.c_str());
    }
    CHECK(generated);
    CHECK(fs::is_regular_file(root / "Generated" / "Classes" / "Root3D.hpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "Classes" / "Root3D.cpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "Classes" / "UiRoot.hpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "Classes" / "UiRoot.cpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "EngineState.hpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "EngineState.cpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "main.cpp"));
    CHECK(fs::is_regular_file(root / "Generated" / ".manifest.json"));

    const std::string rootHeader =
        readText(root / "Generated" / "Classes" / "Root3D.hpp");
    CHECK(rootHeader.find("class Root3D final") != std::string::npos);
    CHECK(rootHeader.find("public BasicObject") != std::string::npos);

    const std::string uiHeader =
        readText(root / "Generated" / "Classes" / "UiRoot.hpp");
    CHECK(uiHeader.find("class UiRoot final") != std::string::npos);
    CHECK(uiHeader.find("public Root2D") != std::string::npos);

    const std::string engineStateHeader =
        readText(root / "Generated" / "EngineState.hpp");
    CHECK(engineStateHeader.find("class EngineState") != std::string::npos);
    CHECK(engineStateHeader.find("BasicObject* root3D()") != std::string::npos);
    CHECK(engineStateHeader.find("BasicObject2D* root2D()") != std::string::npos);
    CHECK(engineStateHeader.find("pipelineMappingGraph") != std::string::npos);

    const std::string mainSource = readText(root / "Generated" / "main.cpp");
    CHECK(mainSource.find("state.root3D()") != std::string::npos);
    CHECK(mainSource.find("state.root2D()") != std::string::npos);
    CHECK(mainSource.find("setPipelineMappingGraph") != std::string::npos);
    CHECK(mainSource.find("executableDirectory(argc, argv)") !=
          std::string::npos);
    CHECK(mainSource.find("projectRoot.parent_path() / \"Assets\"") !=
          std::string::npos);

    session.project().findObject(2)->className = "Mesh";
    error.clear();
    const bool rejected = CodeGenerator::generate(
        session.project(),
        root,
        error
    );
    CHECK(!rejected);
    CHECK(error.find("validation errors") != std::string::npos);

    std::error_code removeError;
    fs::remove_all(root, removeError);
}

void testSkyboxData(){
    const fs::path root = makeTempRoot("skybox");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));
    CHECK(fs::is_directory(root / "Assets" / "Skyboxes"));

    ObjectData cameraObject =
        makeObjectData(0, World::ThreeD, "SkyCamera", "SkyCamera");
    cameraObject.props.camera = CameraPropData{};
    cameraObject.props.camera->skyboxMode = SkyboxMode::Shader;
    cameraObject.props.camera->skybox = "test-shader.json";
    cameraObject.props.camera->skyboxTime =
        std::numeric_limits<std::int32_t>::min();
    cameraObject.props.camera->skyboxVariant = 123456789;
    cameraObject.props.camera->clearColor = {0.25, 0.5, 0.75, 1.0};
    ObjectData& camera = addChild(
        session.project(),
        std::move(cameraObject),
        1
    );
    const int cameraId = camera.id;

    const fs::path skyboxRoot = root / "Assets" / "Skyboxes";
    writeText(skyboxRoot / "frag.spv", "not real SPIR-V");
    writeText(
        skyboxRoot / "test-shader.json",
        R"({
  "format": "engineg.skybox.shader",
  "version": 1,
  "fragment": "frag.spv"
})"
    );

    CHECK(session.save(error));
    ProjectSession reopened;
    CHECK(reopened.open(root, error));
    const ObjectData* loadedCamera =
        reopened.project().findObject(cameraId);
    CHECK(loadedCamera != nullptr);
    if(loadedCamera != nullptr){
        CHECK(loadedCamera->props.camera.has_value());
        if(loadedCamera->props.camera.has_value()){
            const CameraPropData& cameraData =
                *loadedCamera->props.camera;
            CHECK(cameraData.skyboxMode == SkyboxMode::Shader);
            CHECK(cameraData.skybox == "test-shader.json");
            CHECK(cameraData.skyboxTime ==
                  std::numeric_limits<std::int32_t>::min());
            CHECK(cameraData.skyboxVariant == 123456789);
            CHECK(cameraData.clearColor[0] == 0.25);
            CHECK(cameraData.clearColor[1] == 0.5);
            CHECK(cameraData.clearColor[2] == 0.75);
            CHECK(cameraData.clearColor[3] == 1.0);
        }
    }

    const ValidationResult valid = reopened.validate();
    CHECK(!valid.hasErrors());
    CHECK(!hasIssue(valid, Severity::Warning, "skybox"));

    CHECK(CodeGenerator::generate(
        reopened.project(),
        root,
        error
    ));
    const std::string generatedCamera = readText(
        root / "Generated" / "Classes" / "SkyCamera.cpp"
    );
    CHECK(generatedCamera.find(
        "camera.skyboxMode = SkyboxMode::Shader;"
    ) != std::string::npos);
    CHECK(generatedCamera.find(
        "camera.skybox = \"test-shader.json\";"
    ) != std::string::npos);
    CHECK(generatedCamera.find(
        "camera.skyboxTime = (-2147483647 - 1);"
    ) != std::string::npos);
    CHECK(generatedCamera.find(
        "camera.skyboxVariant = 123456789;"
    ) != std::string::npos);
    CHECK(generatedCamera.find(
        "camera.clearColor = Vec4{0.25, 0.5, 0.75, 1};"
    ) != std::string::npos);

    ObjectData* mutableCamera =
        reopened.project().findObject(cameraId);
    if(mutableCamera != nullptr &&
       mutableCamera->props.camera.has_value()){
        mutableCamera->props.camera->clearColor[3] = 1.5;
        const ValidationResult invalid = reopened.validate();
        CHECK_ISSUE(
            invalid,
            Severity::Error,
            "clearColor: alpha must be in the range"
        );
    }

    reopened.close();
    std::error_code removeError;
    fs::remove_all(skyboxRoot, removeError);
    ProjectSession reopenedAgain;
    CHECK(reopenedAgain.open(root, error));
    CHECK(fs::is_directory(skyboxRoot));

    fs::remove_all(root, removeError);
}

void testGamePackaging(){
    const fs::path root = makeTempRoot("package");
    const fs::path project = root / "Project";
    const fs::path destination = root / "Package";

    const std::string executableName =
        engineg::platform::executableFileName("Game");
#if defined(_WIN32)
    const std::string engineLibraryName = "engineg.dll";
    const std::string extraLibraryName = "extra.dll";
    const std::string runtimeModuleName = "GameRuntime.dll";
#elif defined(__APPLE__)
    const std::string engineLibraryName = "libengineg.dylib";
    const std::string extraLibraryName = "libextra.dylib";
    const std::string runtimeModuleName = "GameRuntime.dylib";
#else
    const std::string engineLibraryName = "libengineg.so";
    const std::string extraLibraryName = "libextra.so";
    const std::string runtimeModuleName = "GameRuntime.so";
#endif

    std::error_code filesystemError;
    fs::create_directories(project / "Bin", filesystemError);
    fs::create_directories(
        project / "Assets" / "Shaders",
        filesystemError
    );
    fs::create_directories(destination, filesystemError);
    writeText(project / "Bin" / executableName, "game");
    writeText(project / "Bin" / engineLibraryName, "engine");
    writeText(project / "Bin" / extraLibraryName, "extra");
    writeText(project / "Bin" / runtimeModuleName, "editor runtime");
    writeText(
        project / "Assets" / "Shaders" / "mesh.json",
        "{\"fragment\": \"mesh.frag.spv\"}\n"
    );
    writeText(project / "Assets" / "notes.txt", "asset");

    std::string error;
    CHECK(validateGamePackageDestination(project, destination, error));
    CHECK(packageGameBinary(project, "Game", destination, error));
    CHECK(fs::is_regular_file(
        destination / executableName
    ));
    CHECK(fs::is_regular_file(
        destination / engineLibraryName
    ));
    CHECK(fs::is_regular_file(
        destination / extraLibraryName
    ));
    CHECK(!fs::exists(destination / runtimeModuleName));
    CHECK(fs::is_regular_file(
        destination / "Assets" / "Shaders" / "mesh.json"
    ));
    CHECK(fs::is_regular_file(
        destination / "Assets" / "notes.txt"
    ));

    error.clear();
    CHECK(!packageGameBinary(project, "Game", destination, error));
    CHECK(error.find("must be empty") != std::string::npos);

    const fs::path emptyInsideProject = project / "Empty";
    fs::create_directories(emptyInsideProject, filesystemError);
    error.clear();
    CHECK(!validateGamePackageDestination(
        project,
        emptyInsideProject,
        error
    ));
    CHECK(error.find("outside the project") != std::string::npos);

    fs::remove_all(root, filesystemError);
}

void testStrings(){
    const fs::path catalogDirectory =
        fs::path(ENGINEG_SOURCE_DIR) / "assets" / "json";
    const nlohmann::json english = nlohmann::json::parse(
        readText(catalogDirectory / "strings_en-US.json")
    );
    const nlohmann::json chinese = nlohmann::json::parse(
        readText(catalogDirectory / "strings_zh-CN.json")
    );
    CHECK(english["format"] == "engineg.strings");
    CHECK(chinese["format"] == "engineg.strings");
    CHECK(english["version"] == 1);
    CHECK(chinese["version"] == 1);
    const nlohmann::json& englishStrings = english["strings"];
    const nlohmann::json& chineseStrings = chinese["strings"];
    CHECK(englishStrings.size() == chineseStrings.size());
    const std::regex specifier("%[-+ #0-9.]*[A-Za-z]");
    for(const auto& entry : englishStrings.items()){
        CHECK(chineseStrings.contains(entry.key()));
        if(!chineseStrings.contains(entry.key()) ||
           !entry.value().is_string() ||
           !chineseStrings[entry.key()].is_string()){
            continue;
        }
        const std::string& en = entry.value().get_ref<const std::string&>();
        const std::string& zh =
            chineseStrings[entry.key()].get_ref<const std::string&>();
        CHECK(!en.empty());
        CHECK(!zh.empty());
        std::vector<std::string> enSpecifiers;
        std::vector<std::string> zhSpecifiers;
        for(std::sregex_iterator it(en.begin(), en.end(), specifier), end;
            it != end;
            ++it){
            enSpecifiers.push_back(it->str());
        }
        for(std::sregex_iterator it(zh.begin(), zh.end(), specifier), end;
            it != end;
            ++it){
            zhSpecifiers.push_back(it->str());
        }
        CHECK(enSpecifiers == zhSpecifiers);
    }

    Strings::Language parsed = Strings::Language::English;
    CHECK(Strings::tryLanguageFromCode("zh_CN", parsed));
    CHECK(parsed == Strings::Language::Chinese);
    CHECK(Strings::tryLanguageFromCode("en-US", parsed));
    CHECK(parsed == Strings::Language::English);
    CHECK(Strings::tryLanguageFromCode("en_US", parsed));
    CHECK(parsed == Strings::Language::English);
    CHECK(!Strings::tryLanguageFromCode("fr", parsed));
    CHECK(
        std::string(Strings::languageCode(Strings::Language::Chinese)) ==
        "zh-CN"
    );
    CHECK(
        std::string(Strings::languageCode(Strings::Language::English)) ==
        "en-US"
    );

    Strings::setLanguage(Strings::Language::English, false);
    CHECK(Strings::getString("engineg.preferences.title") == "Preferences");
    CHECK(Strings::getString("engineg.language.chinese") == "简体中文");
    CHECK(Strings::format("engineg.editor.window_title_project", "Demo") ==
          "EngineG Editor - Demo");
    CHECK(Strings::getString("engineg.missing.key") == "engineg.missing.key");

    Strings::setLanguage(Strings::Language::Chinese, false);
    CHECK(Strings::getString("engineg.preferences.title") == "首选项");
    CHECK(Strings::getString("engineg.language.english") ==
          "English (United States)");
    CHECK(Strings::format("engineg.editor.window_title_project", "Demo") ==
          "EngineG 编辑器 - Demo");
    Strings::setLanguage(Strings::Language::English, false);
}

void testAudioProjectData(){
    // v1 data migrates to v2 in memory: top-level window becomes
    // engine.graphics.window and audio takes its defaults.
    {
        ValidationResult issues;
        ProjectData legacy;
        const bool parsed = parseProjectData(
            R"({
  "format": "engineg.data",
  "version": 1,
  "name": "Legacy",
  "target": "Legacy",
  "window": { "width": 800, "height": 600, "title": "Legacy Window" }
})",
            legacy,
            issues,
            "data.json"
        );
        CHECK(parsed);
        CHECK(legacy.version == 2);
        CHECK(legacy.engine.graphics.window.width == 800);
        CHECK(legacy.engine.graphics.window.height == 600);
        CHECK(legacy.engine.graphics.window.title == "Legacy Window");
        CHECK(!legacy.engine.graphics.window.x.has_value());
        CHECK(!legacy.engine.graphics.window.y.has_value());
        CHECK(legacy.engine.graphics.window.resizable);
        CHECK(std::fabs(legacy.engine.audio.masterVolume - 0.85) < 1.0e-9);
        CHECK(!legacy.engine.audio.muted);
        CHECK(legacy.window.title == "Legacy Window");
    }

    // v2 round trip, including null x/y and non-default audio defaults.
    {
        ProjectData data;
        data.name = "V2";
        data.target = "V2";
        data.engine.graphics.window.x = 120;
        data.engine.graphics.window.y = std::nullopt;
        data.engine.graphics.window.width = 1024;
        data.engine.graphics.window.height = 768;
        data.engine.graphics.window.title = "V2 Title";
        data.engine.graphics.window.resizable = false;
        data.engine.audio.masterVolume = 0.5;
        data.engine.audio.muted = true;

        const std::string text = serializeProjectData(data);
        CHECK(text.find("\"version\": 2") != std::string::npos);
        CHECK(text.find("\"x\": 120") != std::string::npos);
        CHECK(text.find("\"y\": null") != std::string::npos);
        CHECK(text.find("\"resizable\": false") != std::string::npos);
        CHECK(text.find("\"masterVolume\": 0.5") != std::string::npos);
        CHECK(text.find("\"muted\": true") != std::string::npos);
        CHECK(text.find("\"engine\"") != std::string::npos);

        ValidationResult issues;
        ProjectData parsed;
        CHECK(parseProjectData(text, parsed, issues, "data.json"));
        CHECK(issues.issues.empty());
        CHECK(parsed.engine.graphics.window.x.has_value() &&
              *parsed.engine.graphics.window.x == 120);
        CHECK(!parsed.engine.graphics.window.y.has_value());
        CHECK(parsed.engine.graphics.window.width == 1024);
        CHECK(parsed.engine.graphics.window.height == 768);
        CHECK(parsed.engine.graphics.window.title == "V2 Title");
        CHECK(!parsed.engine.graphics.window.resizable);
        CHECK(std::fabs(parsed.engine.audio.masterVolume - 0.5) < 1.0e-9);
        CHECK(parsed.engine.audio.muted);
    }

    // v2 rejects the legacy top-level window and unknown audio fields.
    {
        ValidationResult issues;
        ProjectData rejected;
        CHECK(!parseProjectData(
            R"({
  "format": "engineg.data",
  "version": 2,
  "name": "Bad",
  "target": "Bad",
  "window": { "width": 800, "height": 600, "title": "Bad" }
})",
            rejected,
            issues,
            "data.json"
        ));
        CHECK(issues.hasErrors());

        issues = ValidationResult{};
        CHECK(!parseProjectData(
            R"({
  "format": "engineg.data",
  "version": 2,
  "name": "Bad",
  "target": "Bad",
  "engine": {
    "audio": { "pipeline": "Audio/pipeline.json", "masterVolume": 0.5, "bogus": 1 }
  }
})",
            rejected,
            issues,
            "data.json"
        ));
        CHECK_ISSUE(issues, Severity::Error, "engine.audio.bogus: unknown field");
    }

    // New project template contains audio folders, but no pipeline.json asset:
    // global audio settings live in Objects/engine.json.
    const fs::path root = makeTempRoot("audio");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));
    CHECK(!fs::exists(root / "Assets" / "Audio" / "pipeline.json"));
    CHECK(fs::is_directory(root / "Assets" / "Audio" / "Clips"));
    CHECK(session.project().data.version == 2);
    CHECK(session.project().engine.audioPipeline.maxVoices == 64);
    CHECK(std::fabs(session.project().data.engine.audio.masterVolume - 0.85) < 1.0e-9);

    writeText(root / "Assets" / "Audio" / "Clips" / "test.wav", "RIFF");
    writeText(root / "Assets" / "Audio" / "Clips" / "ui.wav", "RIFF");

    ObjectData emitterData = makeObjectData(
        0, World::ThreeD, "AudioEmitter", "AudioEmitter");
    emitterData.props.audioEmitter = AudioEmitterPropData{};
    emitterData.props.audioEmitter->clip = "Clips/test.wav";
    emitterData.props.audioEmitter->autoplay = false;
    emitterData.props.audioEmitter->loop = false;
    emitterData.props.audioEmitter->volume = 0.75f;
    emitterData.props.audioEmitter->pitch = 1.25f;
    emitterData.props.audioEmitter->attenuationModel = "linear";
    emitterData.props.audioEmitter->minDistance = 2.0f;
    emitterData.props.audioEmitter->maxDistance = 40.0f;
    emitterData.props.audioEmitter->rolloff = 0.5f;
    emitterData.props.audioEmitter->innerAngle = 60.0f;
    emitterData.props.audioEmitter->outerAngle = 180.0f;
    emitterData.props.audioEmitter->outerGain = 0.25f;
    emitterData.props.audioEmitter->doppler = 0.5f;
    emitterData.props.audioEmitter->occlusion = false;
    emitterData.props.audioEmitter->reflections = false;
    emitterData.props.acoustic = AcousticPropData{};
    emitterData.props.acoustic->geometry = "box";
    emitterData.props.acoustic->absorption = {0.1, 0.2, 0.3};
    emitterData.props.acoustic->transmission = {0.05, 0.04, 0.03};
    emitterData.props.acoustic->scattering = 0.4;
    emitterData.props.recorder = RecorderPropData{};
    ObjectData& emitter = addChild(
        session.project(), std::move(emitterData), 1);
    const int emitterId = emitter.id;

    ObjectData sourceData = makeObjectData(
        0, World::TwoD, "UiSound", "UiSound");
    sourceData.props.audioSource2D = AudioSource2DPropData{};
    sourceData.props.audioSource2D->clip = "Clips/ui.wav";
    sourceData.props.audioSource2D->autoplay = false;
    sourceData.props.audioSource2D->loop = false;
    sourceData.props.audioSource2D->pan = 0.5f;
    ObjectData& source = addChild(
        session.project(), std::move(sourceData), 2);
    const int sourceId = source.id;

    CHECK(session.save(error));
    session.close();

    ProjectSession reopened;
    CHECK(reopened.open(root, error));
    const ObjectData* loadedEmitter = reopened.project().findObject(emitterId);
    const ObjectData* loadedSource = reopened.project().findObject(sourceId);
    CHECK(loadedEmitter != nullptr);
    CHECK(loadedSource != nullptr);
    if(loadedEmitter != nullptr){
        CHECK(loadedEmitter->props.audioEmitter.has_value());
        CHECK(loadedEmitter->props.acoustic.has_value());
        CHECK(loadedEmitter->props.recorder.has_value());
        if(loadedEmitter->props.audioEmitter.has_value()){
            const AudioEmitterPropData& loaded = *loadedEmitter->props.audioEmitter;
            CHECK(loaded.clip == "Clips/test.wav");
            CHECK(!loaded.autoplay);
            CHECK(!loaded.loop);
            CHECK(std::fabs(loaded.volume - 0.75f) < 1.0e-6f);
            CHECK(std::fabs(loaded.pitch - 1.25f) < 1.0e-6f);
            CHECK(loaded.attenuationModel == "linear");
            CHECK(std::fabs(loaded.minDistance - 2.0f) < 1.0e-6f);
            CHECK(std::fabs(loaded.maxDistance - 40.0f) < 1.0e-6f);
            CHECK(std::fabs(loaded.rolloff - 0.5f) < 1.0e-6f);
            CHECK(std::fabs(loaded.innerAngle - 60.0f) < 1.0e-6f);
            CHECK(std::fabs(loaded.outerAngle - 180.0f) < 1.0e-6f);
            CHECK(std::fabs(loaded.outerGain - 0.25f) < 1.0e-6f);
            CHECK(std::fabs(loaded.doppler - 0.5f) < 1.0e-6f);
            CHECK(!loaded.occlusion);
            CHECK(!loaded.reflections);
        }
        if(loadedEmitter->props.acoustic.has_value()){
            const AcousticPropData& loaded = *loadedEmitter->props.acoustic;
            CHECK(loaded.geometry == "box");
            CHECK(std::fabs(loaded.absorption[1] - 0.2) < 1.0e-9);
            CHECK(std::fabs(loaded.transmission[2] - 0.03) < 1.0e-9);
            CHECK(std::fabs(loaded.scattering - 0.4) < 1.0e-9);
        }
    }
    if(loadedSource != nullptr && loadedSource->props.audioSource2D.has_value()){
        const AudioSource2DPropData& loaded = *loadedSource->props.audioSource2D;
        CHECK(loaded.clip == "Clips/ui.wav");
        CHECK(!loaded.autoplay);
        CHECK(!loaded.loop);
        CHECK(std::fabs(loaded.pan - 0.5f) < 1.0e-6f);
    }

    const ValidationResult valid = validateProject(reopened.project(), root);
    // Once the project has audio graph content, every used input must be
    // connected; unused inputs are filled with an Empty audio node.
    CHECK_ISSUE(valid, Severity::Error, "input port");
    // The 2D source has no graph route yet, so it is reported as silent.
    CHECK_ISSUE(valid, Severity::Warning, "not connected to Left or Right");

    // The project audio graph mirrors the image pipeline flow: tools and
    // links live in engine.json and source/recorder nodes are derived from
    // audio components.
    {
        AudioToolData echo;
        echo.id = kFirstAudioEffectNodeId;
        echo.effect.type = "echo";
        echo.effect.params["delay"] = 0.05;
        echo.effect.params["feedback"] = 0.4;
        reopened.project().engine.audioTools.push_back(echo);
        AudioToolData copy;
        copy.id = kFirstAudioEffectNodeId - 1;
        copy.effect.type = "copy";
        reopened.project().engine.audioTools.push_back(copy);
        AudioToolData emptyAudio;
        emptyAudio.id = kFirstAudioEffectNodeId - 2;
        emptyAudio.effect.type = "empty";
        reopened.project().engine.audioTools.push_back(emptyAudio);
        const int sourceNode = audioComponentNodeId(
            sourceId, AudioComponentKind::Source2D
        );
        reopened.project().engine.audioLinks.push_back(
            AudioLinkData{sourceNode, copy.id, "outL", "in"}
        );
        reopened.project().engine.audioLinks.push_back(
            AudioLinkData{copy.id, echo.id, "out1", "in"}
        );
        reopened.project().engine.audioLinks.push_back(
            AudioLinkData{copy.id, kAudioLeftOutputNodeId, "out2", "in"}
        );
        reopened.project().engine.audioLinks.push_back(
            AudioLinkData{echo.id, kAudioRightOutputNodeId, "out", "in"}
        );
        reopened.project().engine.audioLinks.push_back(
            AudioLinkData{
                emptyAudio.id,
                audioComponentNodeId(
                    emitterId, AudioComponentKind::Recorder
                ),
                "out",
                "in"
            }
        );
        reopened.project().engine.audioPipeline.maxVoices = 24;
        reopened.project().engine.audioPipeline.acoustics.quality = "low";
        CHECK(reopened.save(error));

        const std::string engineText = readText(
            root / "Objects" / "engine.json"
        );
        CHECK(engineText.find("\"audioTools\"") != std::string::npos);
        CHECK(engineText.find("\"audioLinks\"") != std::string::npos);
        CHECK(engineText.find("\"audioPipeline\"") != std::string::npos);
        EngineStateData parsedEngine;
        ValidationResult engineIssues;
        CHECK(parseEngineState(
            engineText,
            parsedEngine,
            engineIssues,
            "Objects/engine.json"
        ));
        CHECK(parsedEngine.audioTools.size() == 3);
        if(!parsedEngine.audioTools.empty()){
            CHECK(parsedEngine.audioTools[0].id == kFirstAudioEffectNodeId);
            CHECK(parsedEngine.audioTools[0].effect.type == "echo");
            const auto delayIt =
                parsedEngine.audioTools[0].effect.params.find("delay");
            CHECK(delayIt != parsedEngine.audioTools[0].effect.params.end());
            if(delayIt != parsedEngine.audioTools[0].effect.params.end()){
                CHECK(std::fabs(delayIt->second - 0.05) < 1.0e-9);
            }
            CHECK(parsedEngine.audioTools[2].effect.type == "empty");
        }
        CHECK(parsedEngine.audioLinks.size() == 5);
        CHECK(parsedEngine.audioPipeline.maxVoices == 24);
        CHECK(parsedEngine.audioPipeline.acoustics.quality == "low");
        if(parsedEngine.audioLinks.size() == 5){
            CHECK(parsedEngine.audioLinks[1].sourcePort == "out1");
            CHECK(parsedEngine.audioLinks[2].sourcePort == "out2");
        }

        const ValidationResult graphValid = validateProject(
            reopened.project(), root
        );
        CHECK(!hasIssue(graphValid, Severity::Error, "audio"));
    }

    // Code generation: EngineProperties header, runtime setup and audio props.
    error.clear();
    const bool generated = CodeGenerator::generate(
        reopened.project(), root, error);
    if(!generated){
        std::fprintf(stderr, "audio codegen failed: %s\n", error.c_str());
    }
    CHECK(generated);
    CHECK(fs::is_regular_file(root / "Generated" / "EngineProperties.hpp"));
    const std::string propertiesHeader =
        readText(root / "Generated" / "EngineProperties.hpp");
    CHECK(propertiesHeader.find("projectEngineProperties()") != std::string::npos);
    CHECK(propertiesHeader.find("properties.graphics.window.width = 1600;") !=
          std::string::npos);
    CHECK(propertiesHeader.find("properties.graphics.window.height = 900;") !=
          std::string::npos);
    CHECK(propertiesHeader.find("properties.audio.masterVolume = 0.85f;") !=
          std::string::npos);
    CHECK(propertiesHeader.find("properties.audio.muted = false;") !=
          std::string::npos);
    const std::string engineHeader = readText(
        root / "Generated" / "EngineState.hpp"
    );
    CHECK(engineHeader.find("AudioGraph audioGraph()") != std::string::npos);
    CHECK(engineHeader.find("AudioPipeline audioPipeline()") !=
          std::string::npos);
    const std::string engineSource = readText(
        root / "Generated" / "EngineState.cpp"
    );
    CHECK(engineSource.find("EngineState::audioGraph()") != std::string::npos);
    CHECK(engineSource.find("EngineState::audioPipeline()") !=
          std::string::npos);
    CHECK(engineSource.find("pipeline.maxVoices = 24;") !=
          std::string::npos);
    CHECK(engineSource.find("AudioGraphNodeKind::Output") != std::string::npos);
    CHECK(engineSource.find("node.effect.type = \"echo\"") != std::string::npos);
    CHECK(engineSource.find("node.effect.type = \"copy\"") != std::string::npos);
    CHECK(engineSource.find("\"out1\"") != std::string::npos);
    CHECK(engineSource.find("\"out2\"") != std::string::npos);
    // 3D emitters stay on their spatial path and are not audio graph nodes.
    CHECK(engineSource.find("AudioGraphNodeKind::Emitter") == std::string::npos);
    const std::string mainSource = readText(root / "Generated" / "main.cpp");
    CHECK(mainSource.find("#include \"EngineProperties.hpp\"") != std::string::npos);
    CHECK(mainSource.find("engineg::setAssetRoot(projectRoot / \"Assets\");") !=
          std::string::npos);
    CHECK(mainSource.find("projectEngineProperties()") != std::string::npos);
    CHECK(mainSource.find("engine.setAudioGraph(state.audioGraph());") !=
          std::string::npos);
    CHECK(mainSource.find("engine.setAudioPipeline(state.audioPipeline());") !=
          std::string::npos);

    const std::string emitterHeader =
        readText(root / "Generated" / "Classes" / "AudioEmitter.hpp");
    CHECK(emitterHeader.find("registerProperty(AudioEmitterProp)") != std::string::npos);
    CHECK(emitterHeader.find("registerProperty(AcousticProp)") != std::string::npos);
    CHECK(emitterHeader.find("registerProperty(RecorderProp)") != std::string::npos);
    CHECK(emitterHeader.find("<engine/objects/properties/AudioEmitterProp.hpp>") !=
          std::string::npos);
    const std::string emitterSource =
        readText(root / "Generated" / "Classes" / "AudioEmitter.cpp");
    CHECK(emitterSource.find("AudioEmitterProp::clip = \"Clips/test.wav\";") !=
          std::string::npos);
    CHECK(emitterSource.find("AudioEmitterProp::attenuationModel = "
                             "AudioEmitterProp::AttenuationModel::Linear;") !=
          std::string::npos);
    CHECK(emitterSource.find("AcousticProp::geometry = AcousticProp::Geometry::Box;") !=
          std::string::npos);
    const std::string sourceHeader =
        readText(root / "Generated" / "Classes" / "UiSound.hpp");
    CHECK(sourceHeader.find("registerProperty(AudioSource2DProp)") != std::string::npos);
    const std::string sourceSource =
        readText(root / "Generated" / "Classes" / "UiSound.cpp");
    CHECK(sourceSource.find("AudioSource2DProp::pan = 0.5f;") != std::string::npos);
    const std::string manifest =
        readText(root / "Generated" / ".manifest.json");
    CHECK(manifest.find("EngineProperties.hpp") != std::string::npos);

    // One output port can connect only once; branching needs a Copy node.
    {
        const int sourceNode = audioComponentNodeId(
            sourceId, AudioComponentKind::Source2D
        );
        reopened.project().engine.audioLinks.push_back(
            AudioLinkData{
                sourceNode, kAudioLeftOutputNodeId, "outL", "in"
            }
        );
        const ValidationResult fanout = validateProject(
            reopened.project(), root
        );
        CHECK_ISSUE(
            fanout,
            Severity::Error,
            "output port is connected more than once"
        );
        reopened.project().engine.audioLinks.pop_back();
    }

    // Audio validation: bad acoustic material and world mismatch are reported.
    ObjectData* mutableEmitter = reopened.project().findObject(emitterId);
    ObjectData* mutableSource = reopened.project().findObject(sourceId);
    CHECK(mutableEmitter != nullptr);
    CHECK(mutableSource != nullptr);
    if(mutableEmitter != nullptr && mutableSource != nullptr){
        mutableEmitter->props.acoustic->absorption = {0.8, 0.15, 0.15};
        mutableEmitter->props.acoustic->transmission = {0.5, 0.0, 0.0};
        mutableSource->props.audioEmitter = AudioEmitterPropData{};
        const ValidationResult invalid =
            validateProject(reopened.project(), root);
        CHECK_ISSUE(invalid, Severity::Error,
                    "acoustic.absorption + acoustic.transmission");
        CHECK_ISSUE(invalid, Severity::Error,
                    "audioEmitter: only allowed on 3D objects");
        mutableSource->props.audioEmitter.reset();
    }

    // Global audio settings live in engine.json and are validated there.
    const int previousMaxVoices =
        reopened.project().engine.audioPipeline.maxVoices;
    reopened.project().engine.audioPipeline.maxVoices = 0;
    const ValidationResult invalidPipeline = validateProject(
        reopened.project(), root
    );
    CHECK_ISSUE(
        invalidPipeline,
        Severity::Error,
        "audioPipeline.maxVoices: must be between 1 and 1024"
    );
    reopened.project().engine.audioPipeline.maxVoices = previousMaxVoices;

    std::error_code removeError;
    fs::remove_all(root, removeError);
}

void testAudioEqCurveData(){
    AudioEffectConfig equalizer;
    equalizer.type = "equalizer";
    equalizer.params = defaultEffectParams("equalizer");
    CHECK(equalizer.params.count("lowCutoff") != 0);
    CHECK(equalizer.params.count("mid1Center") != 0);
    CHECK(equalizer.params.count("mid2Width") != 0);
    CHECK(equalizer.params.count("highCutoff") != 0);
    CHECK(validateAudioEffectConfig(equalizer, "equalizer").empty());
    CHECK(std::fabs(audioEqGainDb(equalizer, 1000.0)) < 1.0e-9);

    equalizer.params["mid1Gain"] = 4.0;
    CHECK(audioEqGainDb(equalizer, 500.0) > 6.0);
    CHECK(audioEqGainDb(equalizer, 1000.0) < audioEqGainDb(equalizer, 500.0));

    AudioToolData singlePoint;
    singlePoint.effect.type = "equalizer";
    singlePoint.effect.params = defaultEffectParams("equalizer");
    singlePoint.eqCurve = {AudioEqPointData{1000.0, -6.0}};
    CHECK(std::fabs(audioEqCurveGainDb(singlePoint.eqCurve, 100.0) + 6.0) <
          1.0e-9);
    CHECK(std::fabs(audioEqCurveGainDb(singlePoint.eqCurve, 10000.0) + 6.0) <
          1.0e-9);
    audioEqCurveApply(singlePoint);
    CHECK(std::fabs(singlePoint.effect.params["lowGain"] - 1.0) < 1.0e-9);
    CHECK(std::fabs(singlePoint.effect.params["mid1Gain"] - 1.0) < 1.0e-9);
    CHECK(std::fabs(singlePoint.effect.params["mid2Gain"] - 1.0) < 1.0e-9);
    CHECK(std::fabs(singlePoint.effect.params["highGain"] - 1.0) < 1.0e-9);

    AudioToolData eqTool;
    eqTool.id = kFirstAudioEffectNodeId - 1;
    eqTool.effect.type = "equalizer";
    eqTool.effect.params = defaultEffectParams("equalizer");
    eqTool.eqCurve = {
        AudioEqPointData{20.0, 0.0},
        AudioEqPointData{500.0, 0.0},
        AudioEqPointData{1000.0, 12.0},
        AudioEqPointData{2000.0, 0.0},
        AudioEqPointData{20000.0, 0.0}
    };
    CHECK(audioEqCurveGainDb(eqTool.eqCurve, 1000.0) > 11.5);
    audioEqCurveApply(eqTool);
    CHECK(eqTool.effect.params["mid1Center"] > 700.0);
    CHECK(eqTool.effect.params["mid1Center"] < 1400.0);
    CHECK(eqTool.effect.params["mid1Gain"] > 2.0);

    EngineStateData engine;
    engine.world3D = 1;
    engine.ui2D = 2;
    engine.audioTools.push_back(eqTool);
    const std::string engineText = serializeEngineState(engine);
    CHECK(engineText.find("\"curve\"") != std::string::npos);
    EngineStateData parsedEngine;
    ValidationResult engineIssues;
    CHECK(parseEngineState(
        engineText,
        parsedEngine,
        engineIssues,
        "Objects/engine.json"
    ));
    CHECK(parsedEngine.audioTools.size() == 1);
    if(!parsedEngine.audioTools.empty()){
        CHECK(parsedEngine.audioTools[0].eqCurve.size() == 5);
        if(parsedEngine.audioTools[0].eqCurve.size() == 5){
            CHECK(std::fabs(
                parsedEngine.audioTools[0].eqCurve[2].frequency - 1000.0
            ) < 1.0e-9);
            CHECK(std::fabs(
                parsedEngine.audioTools[0].eqCurve[2].gainDb - 12.0
            ) < 1.0e-9);
        }
    }
}

void testExtendedProperties(){
    const fs::path root = makeTempRoot("extended_properties");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));
    CHECK(error.empty());

    {
        std::ofstream image(root / "Assets" / "Images" / "card.png", std::ios::binary);
        image << "not-a-real-png";
        std::ofstream svg(root / "Assets" / "Images" / "icon.svg", std::ios::binary);
        svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"32\" height=\"16\" viewBox=\"0 0 32 16\">"
               "<rect x=\"1\" y=\"1\" width=\"30\" height=\"14\" fill=\"#ff8800\"/>"
               "</svg>";
        std::ofstream particles(root / "Assets" / "Images" / "spark.png", std::ios::binary);
        particles << "not-a-real-png";
        std::ofstream video(root / "Assets" / "Videos" / "intro.mp4", std::ios::binary);
        video << "not-a-real-video";
    }

    SpritePropData sprite;
    sprite.source = "card.png";
    sprite.color = {0.5, 0.75, 1.0, 0.8};
    sprite.uv = {0.1, 0.2, 0.9, 0.8};
    sprite.filter = "nearest";
    sprite.flipX = true;

    SvgPropData svg;
    svg.source = "icon.svg";
    svg.color = {0.25, 0.5, 0.75, 0.9};

    VideoPropData video;
    video.source = "intro.mp4";
    video.loop = false;
    video.autoplay = false;
    video.speed = 1.5;
    video.opacity = 0.75;
    video.fit = "cover";

    ParticleSystem2DPropData particles2D;
    particles2D.texture = "spark.png";
    particles2D.maxParticles = 128;
    particles2D.duration = 2.0;
    particles2D.loop = false;
    particles2D.burstCount = 8;
    particles2D.emissionRate = 12.0;
    particles2D.lifetime = {0.25, 0.75};
    particles2D.startSpeed = {0.02, 0.08};
    particles2D.startSize = {0.01, 0.03};
    particles2D.startColor = {1.0, 0.5, 0.25, 1.0};
    particles2D.endColor = {0.2, 0.1, 0.0, 0.0};
    particles2D.gravity = {0.0, 0.2};
    particles2D.shape = "circle";
    particles2D.shapeSize = {0.1, 0.0};
    particles2D.simulateInWorldSpace = false;
    particles2D.blendMode = "additive";
    particles2D.seed = -7;

    ParticleSystemPropData particles3D;
    particles3D.texture = "spark.png";
    particles3D.shape = "sphere";
    particles3D.shapeSize = {0.2, 0.0, 0.0};
    particles3D.gravity = {0.0, -1.5, 0.0};
    particles3D.blendMode = "additive";
    particles3D.seed = 42;
    particles3D.autoplay = false;

    ObjectData imageObject =
        makeObjectData(0, World::TwoD, "CardImage", "CardImage");
    imageObject.props.sprite = sprite;
    imageObject.hidden = true;
    ObjectData svgObject =
        makeObjectData(0, World::TwoD, "VectorIcon", "VectorIcon");
    svgObject.props.svg = svg;
    ObjectData videoObject =
        makeObjectData(0, World::TwoD, "IntroVideo", "IntroVideo");
    videoObject.props.video = video;
    ObjectData particleObject =
        makeObjectData(0, World::TwoD, "Sparks2D", "Sparks2D");
    particleObject.props.particleSystem2D = particles2D;
    ObjectData particle3DObject =
        makeObjectData(0, World::ThreeD, "Sparks3D", "Sparks3D");
    particle3DObject.props.particleSystem = particles3D;

    const std::string imageJson = serializeObject(imageObject);
    ObjectData parsedImage;
    ValidationResult parseIssues;
    CHECK(parseObject(imageJson, parsedImage, parseIssues, "Objects/image.json"));
    CHECK(parsedImage.props.sprite.has_value());
    CHECK(parsedImage.hidden);
    if(parsedImage.props.sprite.has_value()){
        const SpritePropData& loaded = *parsedImage.props.sprite;
        CHECK(loaded.source == "card.png");
        CHECK(loaded.filter == "nearest");
        CHECK(loaded.flipX);
        CHECK(!loaded.flipY);
        CHECK(std::fabs(loaded.uv[2] - 0.9) < 1.0e-9);
        CHECK(std::fabs(loaded.color[3] - 0.8) < 1.0e-9);
    }

    ObjectData parsedVideo;
    CHECK(parseObject(
        serializeObject(videoObject), parsedVideo, parseIssues, "Objects/video.json"
    ));
    CHECK(parsedVideo.props.video.has_value());
    if(parsedVideo.props.video.has_value()){
        const VideoPropData& loaded = *parsedVideo.props.video;
        CHECK(loaded.source == "intro.mp4");
        CHECK(!loaded.loop);
        CHECK(!loaded.autoplay);
        CHECK(std::fabs(loaded.speed - 1.5) < 1.0e-9);
        CHECK(std::fabs(loaded.opacity - 0.75) < 1.0e-9);
        CHECK(loaded.fit == "cover");
    }

    ObjectData parsedSvg;
    CHECK(parseObject(
        serializeObject(svgObject), parsedSvg, parseIssues, "Objects/svg.json"
    ));
    CHECK(parsedSvg.props.svg.has_value());
    if(parsedSvg.props.svg.has_value()){
        const SvgPropData& loaded = *parsedSvg.props.svg;
        CHECK(loaded.source == "icon.svg");
        CHECK(std::fabs(loaded.color[0] - 0.25) < 1.0e-9);
        CHECK(std::fabs(loaded.color[3] - 0.9) < 1.0e-9);
    }

    ObjectData parsedParticles;
    CHECK(parseObject(
        serializeObject(particleObject),
        parsedParticles,
        parseIssues,
        "Objects/particles.json"
    ));
    CHECK(parsedParticles.props.particleSystem2D.has_value());
    if(parsedParticles.props.particleSystem2D.has_value()){
        const ParticleSystem2DPropData& loaded =
            *parsedParticles.props.particleSystem2D;
        CHECK(loaded.texture == "spark.png");
        CHECK(loaded.maxParticles == 128);
        CHECK(!loaded.loop);
        CHECK(loaded.burstCount == 8);
        CHECK(std::fabs(loaded.gravity[1] - 0.2) < 1.0e-9);
        CHECK(loaded.shape == "circle");
        CHECK(!loaded.simulateInWorldSpace);
        CHECK(loaded.blendMode == "additive");
        CHECK(loaded.seed == -7);
    }

    ObjectData parsedParticles3D;
    CHECK(parseObject(
        serializeObject(particle3DObject),
        parsedParticles3D,
        parseIssues,
        "Objects/particles3d.json"
    ));
    CHECK(parsedParticles3D.props.particleSystem.has_value());
    if(parsedParticles3D.props.particleSystem.has_value()){
        const ParticleSystemPropData& loaded =
            *parsedParticles3D.props.particleSystem;
        CHECK(loaded.shape == "sphere");
        CHECK(std::fabs(loaded.gravity[1] + 1.5) < 1.0e-9);
        CHECK(loaded.seed == 42);
    }

    Project& project = session.project();
    addChild(project, std::move(imageObject), project.engine.ui2D);
    addChild(project, std::move(svgObject), project.engine.ui2D);
    addChild(project, std::move(videoObject), project.engine.ui2D);
    addChild(project, std::move(particleObject), project.engine.ui2D);
    addChild(project, std::move(particle3DObject), project.engine.world3D);

    {
        ObjectData conflicting =
            makeObjectData(0, World::TwoD, "TwoPrimary", "TwoPrimary");
        conflicting.props.rect = Rect2DPropData{};
        conflicting.props.sprite = SpritePropData{"card.png"};
        addChild(project, std::move(conflicting), project.engine.ui2D);

        ObjectData badVideo =
            makeObjectData(0, World::TwoD, "BadVideo", "BadVideo");
        badVideo.props.video = VideoPropData{};
        badVideo.props.video->source = "missing.mp4";
        badVideo.props.video->speed = 0.0;
        badVideo.props.video->opacity = 2.0;
        badVideo.props.video->fit = "zoom";
        addChild(project, std::move(badVideo), project.engine.ui2D);

        ObjectData conflictingSvg =
            makeObjectData(0, World::TwoD, "TwoPrimarySvg", "TwoPrimarySvg");
        conflictingSvg.props.rect = Rect2DPropData{};
        conflictingSvg.props.svg = SvgPropData{"icon.svg"};
        addChild(project, std::move(conflictingSvg), project.engine.ui2D);

        ObjectData brokenSvgObject =
            makeObjectData(0, World::TwoD, "BrokenSvg", "BrokenSvg");
        brokenSvgObject.props.svg = SvgPropData{"missing.svg"};
        addChild(project, std::move(brokenSvgObject), project.engine.ui2D);

        ObjectData wrongWorldSvg =
            makeObjectData(0, World::ThreeD, "WrongSvg", "WrongSvg");
        wrongWorldSvg.props.svg = SvgPropData{"icon.svg"};
        addChild(project, std::move(wrongWorldSvg), project.engine.world3D);

        ObjectData badParticles =
            makeObjectData(0, World::TwoD, "BadParticles", "BadParticles");
        badParticles.props.particleSystem2D = ParticleSystem2DPropData{};
        badParticles.props.particleSystem2D->maxParticles = 0;
        badParticles.props.particleSystem2D->duration = 0.0;
        badParticles.props.particleSystem2D->lifetime = {2.0, 1.0};
        badParticles.props.particleSystem2D->shape = "sphere";
        badParticles.props.particleSystem2D->blendMode = "multiply";
        addChild(project, std::move(badParticles), project.engine.ui2D);

        ObjectData wrongWorld =
            makeObjectData(0, World::ThreeD, "WrongParticles", "WrongParticles");
        wrongWorld.props.particleSystem2D = ParticleSystem2DPropData{};
        addChild(project, std::move(wrongWorld), project.engine.world3D);

        const ValidationResult validation = validateProject(project, root);
        CHECK_ISSUE(validation, Severity::Error, "only one 2D primary-content");
        CHECK_ISSUE(validation, Severity::Error, "svg.source: SVG file is missing");
        CHECK_ISSUE(validation, Severity::Error, "svg: only allowed on 2D objects");
        CHECK_ISSUE(validation, Severity::Error, "video.source");
        CHECK_ISSUE(validation, Severity::Error, "video.speed");
        CHECK_ISSUE(validation, Severity::Error, "video.opacity");
        CHECK_ISSUE(validation, Severity::Error, "video.fit");
        CHECK_ISSUE(validation, Severity::Error, "particles.maxParticles");
        CHECK_ISSUE(validation, Severity::Error, "particles.duration");
        CHECK_ISSUE(validation, Severity::Error, "particles.lifetime");
        CHECK_ISSUE(validation, Severity::Error, "particles.shape");
        CHECK_ISSUE(validation, Severity::Error, "particles.blendMode");
        CHECK_ISSUE(validation, Severity::Error, "particleSystem2D: only allowed on 2D");
        // Remove the intentionally invalid objects before code generation.
        for(auto it = project.objects.begin(); it != project.objects.end();){
            if(it->second.name == "TwoPrimary" || it->second.name == "BadVideo" ||
               it->second.name == "BadParticles" ||
               it->second.name == "WrongParticles" ||
               it->second.name == "TwoPrimarySvg" ||
               it->second.name == "BrokenSvg" ||
               it->second.name == "WrongSvg"){
                it = project.objects.erase(it);
            }else{
                ++it;
            }
        }
    }

    for(auto& entry : project.objects){
        entry.second.children.erase(
            std::remove_if(
                entry.second.children.begin(),
                entry.second.children.end(),
                [&](int childId){ return project.objects.count(childId) == 0; }
            ),
            entry.second.children.end()
        );
    }

    const ValidationResult valid = validateProject(project, root);
    CHECK(!hasIssue(valid, Severity::Error, "sprite"));
    CHECK(!hasIssue(valid, Severity::Error, "video"));
    CHECK(!hasIssue(valid, Severity::Error, "particle"));

    error.clear();
    const bool extendedGenerated = CodeGenerator::generate(project, root, error);
    if(!extendedGenerated){
        std::fprintf(stderr, "extended codegen failed: %s\n", error.c_str());
    }
    CHECK(extendedGenerated);
    const std::string imageHeader = readText(
        root / "Generated" / "Classes" / "CardImage.hpp"
    );
    CHECK(imageHeader.find("registerProperty(SpriteProp)") != std::string::npos);
    CHECK(imageHeader.find("<engine/objects/properties/SpriteProp.hpp>") !=
          std::string::npos);
    const std::string imageSource = readText(
        root / "Generated" / "Classes" / "CardImage.cpp"
    );
    CHECK(imageSource.find("hidden = true;") != std::string::npos);
    CHECK(imageSource.find("SpriteProp::source = \"card.png\";") !=
          std::string::npos);
    CHECK(imageSource.find("SpriteProp::filter = SpriteProp::Filter::Nearest;") !=
          std::string::npos);
    CHECK(imageSource.find("SpriteProp::flipX = true;") != std::string::npos);

    const std::string svgHeader = readText(
        root / "Generated" / "Classes" / "VectorIcon.hpp"
    );
    CHECK(svgHeader.find("registerProperty(SvgProp)") != std::string::npos);
    const std::string svgSource = readText(
        root / "Generated" / "Classes" / "VectorIcon.cpp"
    );
    CHECK(svgSource.find("SvgProp::source = \"icon.svg\";") != std::string::npos);
    CHECK(svgSource.find("SvgProp::color = Vec4{0.25, 0.5, 0.75,") !=
          std::string::npos);

    const std::string videoSource = readText(
        root / "Generated" / "Classes" / "IntroVideo.cpp"
    );
    CHECK(videoSource.find("registerProperty(VideoProp)") == std::string::npos);
    CHECK(videoSource.find("VideoProp::source = \"intro.mp4\";") !=
          std::string::npos);
    CHECK(videoSource.find("VideoProp::fit = VideoProp::Fit::Cover;") !=
          std::string::npos);
    CHECK(videoSource.find("VideoProp::speed = 1.5;") != std::string::npos);
    const std::string videoHeader = readText(
        root / "Generated" / "Classes" / "IntroVideo.hpp"
    );
    CHECK(videoHeader.find("registerProperty(VideoProp)") != std::string::npos);

    const std::string particleSource = readText(
        root / "Generated" / "Classes" / "Sparks2D.cpp"
    );
    CHECK(particleSource.find(
        "ParticleSystem2DProp::shape = ParticleSystem2DProp::Shape::Circle;"
    ) != std::string::npos);
    CHECK(particleSource.find(
        "ParticleSystem2DProp::blendMode = ParticleSystem2DProp::BlendMode::Additive;"
    ) != std::string::npos);
    CHECK(particleSource.find("ParticleSystem2DProp::seed = -7;") !=
          std::string::npos);
    const std::string particle3DSource = readText(
        root / "Generated" / "Classes" / "Sparks3D.cpp"
    );
    CHECK(particle3DSource.find(
        "ParticleSystemProp::gravity = Vec3{0, -1.5, 0};"
    ) != std::string::npos);

    session.close();
    std::error_code removeError;
    fs::remove_all(root, removeError);
}

void testTextProperties(){
    CHECK(TextPropData{}.fontSize == 24.0);
    CHECK(Text3DPropData{}.fontSize == 24.0);
    const fs::path root = makeTempRoot("text_properties");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));
    CHECK(error.empty());

    {
        fs::create_directories(root / "Assets" / "Fonts");
        std::ofstream font(
            root / "Assets" / "Fonts" / "Demo.ttf", std::ios::binary
        );
        font << "not-a-real-font";
    }

    TextPropData text;
    text.text = u8"\u4f60\u597d\nEngineG";
    text.font = "Assets/Fonts/Demo.ttf";
    text.fontSize = 0.08;
    text.color = {0.9, 0.8, 0.7, 0.6};
    text.hAlign = "center";
    text.vAlign = "middle";
    text.lineSpacing = 1.5;
    text.maxWidth = 0.5;

    Text3DPropData text3D;
    text3D.text = u8"\u00e9\u2014\nWorld";
    text3D.font = "Assets/Fonts/Demo.ttf";
    text3D.fontSize = 0.25;
    text3D.color = {0.1, 0.2, 0.3, 0.4};
    text3D.hAlign = "right";
    text3D.vAlign = "bottom";
    text3D.lineSpacing = 1.3;
    text3D.maxWidth = 2.0;
    text3D.billboard = true;

    ObjectData textObject =
        makeObjectData(0, World::TwoD, "PlainText", "PlainText");
    textObject.props.text = text;
    ObjectData text3DObject =
        makeObjectData(0, World::ThreeD, "WorldText", "WorldText");
    text3DObject.props.text3D = text3D;

    ObjectData parsedText;
    ValidationResult parseIssues;
    CHECK(parseObject(
        serializeObject(textObject), parsedText, parseIssues, "Objects/text.json"
    ));
    CHECK(parsedText.props.text.has_value());
    if(parsedText.props.text.has_value()){
        const TextPropData& loaded = *parsedText.props.text;
        CHECK(loaded.text == text.text);
        CHECK(loaded.font == "Assets/Fonts/Demo.ttf");
        CHECK(std::fabs(loaded.fontSize - 0.08) < 1.0e-9);
        CHECK(loaded.hAlign == "center");
        CHECK(loaded.vAlign == "middle");
        CHECK(std::fabs(loaded.lineSpacing - 1.5) < 1.0e-9);
        CHECK(std::fabs(loaded.maxWidth - 0.5) < 1.0e-9);
    }

    ObjectData parsedText3D;
    CHECK(parseObject(
        serializeObject(text3DObject), parsedText3D, parseIssues, "Objects/text3d.json"
    ));
    CHECK(parsedText3D.props.text3D.has_value());
    if(parsedText3D.props.text3D.has_value()){
        const Text3DPropData& loaded = *parsedText3D.props.text3D;
        CHECK(loaded.text == text3D.text);
        CHECK(loaded.billboard);
        CHECK(loaded.hAlign == "right");
        CHECK(loaded.vAlign == "bottom");
        CHECK(std::fabs(loaded.maxWidth - 2.0) < 1.0e-9);
    }

    Project& project = session.project();
    const int textId = addChild(project, std::move(textObject), 2).id;
    const int text3DId = addChild(project, std::move(text3DObject), 1).id;
    project.findObject(textId)->className = "PlainText";
    project.findObject(text3DId)->className = "WorldText";

    const ValidationResult valid = validateProject(project, root);
    if(valid.hasErrors()){
        std::fprintf(stderr, "text validation: %s\n", valid.summary().c_str());
    }
    CHECK(!valid.hasErrors());

    // Plain text competes with rect for the 2D primary-content slot.
    ObjectData conflict =
        makeObjectData(0, World::TwoD, "TextAndRect", "TextAndRect");
    conflict.props.text = text;
    conflict.props.rect = Rect2DPropData{};
    const int conflictId = addChild(project, std::move(conflict), 2).id;
    CHECK(hasIssue(
        validateProject(project, root),
        Severity::Error,
        "only one 2D primary-content property"
    ));
    {
        std::vector<int>& children = project.findObject(2)->children;
        children.erase(
            std::remove(children.begin(), children.end(), conflictId),
            children.end()
        );
        project.objects.erase(conflictId);
    }

    // Font files must be project-relative TTF/OTF paths under Assets/Fonts/.
    project.findObject(textId)->props.text->font = "../Escape.ttf";
    CHECK(hasIssue(
        validateProject(project, root),
        Severity::Error,
        ".font: must be a project-relative TTF/OTF path"
    ));
    project.findObject(textId)->props.text->font = "Assets/Other/Demo.ttf";
    CHECK(hasIssue(
        validateProject(project, root),
        Severity::Error,
        ".font: must be a project-relative TTF/OTF path"
    ));
    project.findObject(textId)->props.text->font = "Demo.ttf";
    CHECK(hasIssue(
        validateProject(project, root),
        Severity::Error,
        ".font: must be a project-relative TTF/OTF path"
    ));
    project.findObject(textId)->props.text->font = "Assets/Fonts/Demo.ttf";
    project.findObject(text3DId)->props.text3D->fontSize = 0.0;
    CHECK(hasIssue(
        validateProject(project, root),
        Severity::Error,
        "fontSize"
    ));
    project.findObject(text3DId)->props.text3D->fontSize = 0.25;

    CHECK(CodeGenerator::generate(project, root, error));
    const std::string textHeader =
        readText(root / "Generated" / "Classes" / "PlainText.hpp");
    CHECK(textHeader.find("TextProp") != std::string::npos);
    CHECK(textHeader.find("<engine/objects/properties/TextProp.hpp>") !=
          std::string::npos);
    const std::string textSource =
        readText(root / "Generated" / "Classes" / "PlainText.cpp");
    CHECK(textSource.find("maxWidth") != std::string::npos);
    CHECK(textSource.find("HAlign::Center") != std::string::npos);
    CHECK(textSource.find("VAlign::Middle") != std::string::npos);
    const std::string text3DSource =
        readText(root / "Generated" / "Classes" / "WorldText.cpp");
    CHECK(text3DSource.find("Text3DProp") != std::string::npos);
    CHECK(text3DSource.find("billboard = true") != std::string::npos);
    CHECK(text3DSource.find("HAlign::Right") != std::string::npos);
    CHECK(text3DSource.find("VAlign::Bottom") != std::string::npos);

    std::error_code removeError;
    fs::remove_all(root, removeError);
}

void testLogicFrameRateData(){
    // Missing logic data defaults to 60 Hz.
    {
        ValidationResult issues;
        ProjectData data;
        CHECK(parseProjectData(
            R"({
  "format": "engineg.data",
  "version": 2,
  "name": "Logic",
  "target": "Logic",
  "engine": { "audio": { "masterVolume": 0.5, "muted": false } }
})",
            data,
            issues,
            "data.json"
        ));
        CHECK(issues.issues.empty());
        CHECK(data.engine.logic.frameRate == 60.0);
    }

    // Unknown fields inside engine.logic are rejected.
    {
        ValidationResult issues;
        ProjectData data;
        CHECK(!parseProjectData(
            R"({
  "format": "engineg.data",
  "version": 2,
  "name": "Logic",
  "target": "Logic",
  "engine": { "logic": { "frameRate": 30, "bogus": 1 } }
})",
            data,
            issues,
            "data.json"
        ));
        CHECK_ISSUE(issues, Severity::Error, "engine.logic.bogus: unknown field");
    }

    const fs::path root = makeTempRoot("logic_fps");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));
    CHECK(session.project().data.engine.logic.frameRate == 60.0);
    session.project().data.engine.logic.frameRate = 30.5;
    CHECK(session.save(error));

    ProjectSession reopened;
    CHECK(reopened.open(root, error));
    CHECK(reopened.project().data.engine.logic.frameRate == 30.5);
    CHECK(!hasIssue(validateProject(reopened.project(), root), Severity::Error, "engine.logic"));

    CHECK(CodeGenerator::generate(reopened.project(), root, error));
    const std::string propertiesHeader =
        readText(root / "Generated" / "EngineProperties.hpp");
    CHECK(propertiesHeader.find("properties.logic.frameRate = 30.5;") !=
          std::string::npos);
    const std::string mainSource = readText(root / "Generated" / "main.cpp");
    CHECK(mainSource.find(
        "logicFrameLoop(engine, projectEngineProperties().logic.frameRate);") !=
        std::string::npos);
    CHECK(mainSource.find("engine.advance(fixedDelta);") != std::string::npos);
    CHECK(mainSource.find("engine.pollEvents();") != std::string::npos);

    reopened.project().data.engine.logic.frameRate = 0.0;
    CHECK(hasIssue(validateProject(reopened.project(), root), Severity::Error, "engine.logic"));
    reopened.project().data.engine.logic.frameRate = -0.5;
    CHECK(hasIssue(validateProject(reopened.project(), root), Severity::Error, "engine.logic"));
    reopened.project().data.engine.logic.frameRate = 0.5;
    CHECK(!hasIssue(validateProject(reopened.project(), root), Severity::Error, "engine.logic"));
    reopened.project().data.engine.logic.frameRate = 1001.25;
    CHECK(!hasIssue(validateProject(reopened.project(), root), Severity::Error, "engine.logic"));
    reopened.project().data.engine.logic.frameRate = 1.0e9;
    CHECK(!hasIssue(validateProject(reopened.project(), root), Severity::Error, "engine.logic"));
    reopened.project().data.engine.logic.frameRate = std::numeric_limits<double>::quiet_NaN();
    CHECK(hasIssue(validateProject(reopened.project(), root), Severity::Error, "engine.logic"));
    reopened.project().data.engine.logic.frameRate = 1.0;
    CHECK(!hasIssue(validateProject(reopened.project(), root), Severity::Error, "engine.logic"));
    reopened.project().data.engine.logic.frameRate = 1000.0;
    CHECK(!hasIssue(validateProject(reopened.project(), root), Severity::Error, "engine.logic"));
    CHECK(sanitizeEngineLogicFrameRate(0.0) == 60.0);
    CHECK(sanitizeEngineLogicFrameRate(-1.0) == 60.0);
    CHECK(sanitizeEngineLogicFrameRate(std::numeric_limits<double>::infinity()) == 60.0);
    CHECK(sanitizeEngineLogicFrameRate(std::numeric_limits<double>::quiet_NaN()) == 60.0);
    CHECK(sanitizeEngineLogicFrameRate(0.5) == 0.5);

    std::error_code removeError;
    fs::remove_all(root, removeError);
}

} // namespace

int main(){
    // Diagnostics asserted below use the English catalog.
    Strings::setLanguage(Strings::Language::English, false);
    testCreateOpenAndReopen();
    testSaveRoundTrip();
    testValidationWarnings();
    testPipelineGraphValidation();
    testValidationErrorsAndOpenWithErrors();
    testFatalLoadErrors();
    testFailedSessionOperationsPreserveProject();
    testJsonDefaultsAndErrors();
    testCodeGeneratorBasics();
    testSkyboxData();
    testAudioProjectData();
    testLogicFrameRateData();
    testAudioEqCurveData();
    testExtendedProperties();
    testTextProperties();
    testGamePackaging();
    testStrings();

    if(failureCount != 0){
        std::fprintf(stderr, "editor_data_tests: %d check(s) failed\n", failureCount);
        return 1;
    }

    std::printf("editor_data_tests: all checks passed\n");
    return 0;
}
