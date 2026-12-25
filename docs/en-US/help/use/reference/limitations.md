# 13. Limitations and troubleshooting

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/reference/limitations.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

## 13.1 Current limitations

- There is no undo/redo command. Object and script deletion is permanent.
- F2 renames update known project references and script class names, but they do
  not rewrite references to a renamed script class inside other C++ script files,
  or paths embedded inside model files.
- Image-tool graphs currently render through the raster offscreen path. They do
  not include ray-tracing results or OIT transparency.
- The **Image** fixed input has a manual path field and accepts drag from Files,
  but there is no filtered asset picker. Tool nodes have no thumbnail previews.
- The editor does not compile GLSL. Shader configs must reference existing
  compiled SPIR-V files.
- Project zip export/import, distributable SDK packaging, and `.egm`
  skeleton/animation editing are not available as editor UI workflows yet.
- The shader catalog is loaded when the editor starts and is not reloaded when
  a project is opened or shader files are added. The in-editor preview and
  in-editor runtime use that catalog. To verify shader files in the project's
  `Assets/Shaders/` folder, build the project and run the standalone executable
  in `Bin/` (or the equivalent output on non-Windows platforms).

## 13.2 Common fixes

- **Build is disabled:** check the Project panel's Validation section and fix
  all errors. Warnings do not block builds.
- **A camera is missing from Pipeline:** add **Graphic Pipe Input** in the
  Inspector, or use **Add Graphic Pipe Input to Cameras** in the Pipeline panel.
- **A camera or canvas does not show up at runtime:** connect the required
  Pipeline ports (camera `image` to canvas `image`, and canvas actual size to
  camera target size) and fix the validation messages.
- **A script cannot be attached:** the script must have a matching 3D/2D world, a
  valid `.cpp` file, and must be compatible with the selected object's world.
- **A deleted camera still appears in Game:** click **Rebuild (full)** to clear
  `Bin/build` and force a clean rebuild, then click Start again. A normal Start
  scans and removes stale generated classes automatically.
- **A build fails:** inspect the build log shown in the dialog or
  `Bin/build.log`. Fix the first compiler or CMake error and rebuild.
