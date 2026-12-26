#include "ProjectData.hpp"

namespace editor {

ObjectData makeObjectData(
    int id,
    World world,
    const std::string& className,
    const std::string& name
){
    ObjectData object;
    object.id = id;
    object.name = name;
    object.className = className;
    object.world = world;
    object.parent = 0;

    if(world == World::ThreeD){
        object.transform = TransformData{};
    }else{
        object.transform2D = Transform2DData{};
    }

    return object;
}

Project makeNewProject(const ProjectData& data){
    Project project;
    project.data = data;
    EngineWindowData canonicalWindow;
    WindowData legacyWindow;
    resolveProjectWindow(data, canonicalWindow, legacyWindow);
    project.data.engine.graphics.window = canonicalWindow;
    project.data.window = legacyWindow;
    project.data.legacyWindowMirror = legacyWindow;
    project.data.version = kProjectFormatVersion;

    project.engine = EngineStateData{};
    project.engine.world3D = 1;
    project.engine.ui2D = 2;

    project.objects.emplace(
        1,
        makeObjectData(1, World::ThreeD, "Root3D", "Root3D")
    );
    project.objects.emplace(
        2,
        makeObjectData(2, World::TwoD, "UiRoot", "UiRoot")
    );
    project.nextObjectId = 3;

    return project;
}

} // namespace editor
