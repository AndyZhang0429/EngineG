# 10. Game view and runtime

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/rendering/game-view.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

The Game panel contains **Start** and **Stop**.

- When stopped, Game shows a preview of the project scene with project cameras,
  canvases, and pipeline mapping. Project behavior scripts do not execute in this
  preview. Every camera is forced to rasterization in this stopped preview, even
  when its **Ray tracing** setting is on. Animation playback can still be
  previewed.
- **Start** validates the project, generates and compiles code automatically, and
  loads the generated runtime module into the editor. The Game view then runs the
  generated scene and behavior scripts.
- **Stop** unloads the runtime and returns to the stopped preview.
- **Start** is disabled while validation has errors, while a build is running, or
  while the game is already running.
- If the build or runtime load fails, the editor shows a **Game Start Failed**
  dialog containing the error and build log.

The Scene and Game panels can be docked separately to view both at the same
time. In that arrangement, Scene keeps the editor camera while Game uses the
project/runtime camera.

## Packaging a game

**Project → Package Game (To...)** builds a runnable package for the current
platform. It is a folder package, not a single-file executable.

1. Choose an empty destination folder outside the project. The folder must be
   writable by the editor.
2. The editor runs a full code generation and build, then copies the game
   executable, the runtime libraries, and `Assets/` into that folder. The
   in-editor `<target>Runtime` module, `Generated/`, `Scripts/`, `Objects/`,
   CMake files, compilers, and the editor itself are not copied.
3. Run the executable from the package folder. It locates `Assets/` next to
   itself (a package) or in the parent folder (the project `Bin/` layout).

The package layout is:

```text
<target>.exe
engineg.dll + runtime dependencies
Assets/
```

The current platform's build output is used; cross-platform packaging is not
performed. Packaging stops the in-editor runtime, and the menu item is disabled
while a build or package job is running. A sandboxed or otherwise restricted
editor session may be unable to write outside its writable workspace: choose a
destination inside that workspace, or run the editor with normal file
permissions for arbitrary destinations.
