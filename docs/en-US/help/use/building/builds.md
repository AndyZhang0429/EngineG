# 11. Builds, code generation, and validation

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/building/builds.md)
> Updated: 2026-12-30
> Manual: [Editor User Manual](../editor-manual.md)

## 11.1 Project panel

The Project panel shows the project settings and build controls:

- Project folder, name, target, default window settings, logic frame rate, object count, and pipe count.
- **Saved** / **Unsaved changes**.
- **Save** and **Close Project** buttons.
- The **Build** split button with its drop-down arrow.
- Validation results.

Validation uses the same rules as the code generator. Errors block Build,
Rebuild, and Start; warnings are informational and do not block them. Validation
messages include the affected location and description. Typical errors include
invalid property values, missing required pipeline connections, incompatible
pipeline types, missing behavior scripts, and invalid class names. Typical
warnings include missing camera or canvas bindings, meshes without a shader, and
missing or incomplete shader configs.

## 11.2 Build, Rebuild, and Start

| Action | How to invoke | Behavior |
| --- | --- | --- |
| **Build** | Main Build button, drop-down **Build**, **Project → Build Project**, `Ctrl+B` | Full code generation, then an incremental CMake build. Stops a running game first. |
| **Rebuild (full)** | Build drop-down, **Project → Rebuild Project (full)**, `Ctrl+Shift+B` | Full code generation, removes `Bin/build`, then configures and rebuilds the project from scratch. Stops a running game first. |
| **Start** | **Start** in the Game panel | Performs the code-generation and build steps automatically, then loads and runs the generated project runtime. |

The Build button's main area performs a normal Build; its arrow opens the
drop-down with **Build** and **Rebuild (full)**.

### Example — Build, run, and clean-rebuild

1. Save with `Ctrl+S`, then press `Ctrl+B` (or click the main Build button). The
   Build modal runs code generation and an incremental CMake build, but does not
   start the runtime.
2. Click **Start** in the Game panel to build if needed and run the generated
   project.
3. If a scene still shows a deleted object after a normal Start, press
   `Ctrl+Shift+B` (**Rebuild (full)**) to remove `Bin/build`, then click
   **Start** again. Rebuild also regenerates all generated code and removes
   stale generated classes.

## 11.3 Code generation and stale files

- **Build** and **Rebuild** perform full code generation. Changed files are
  written; unchanged generated files are left untouched so CMake can avoid
  recompiling them.
- **Start** uses incremental generation when possible. Before building, it scans
  `Generated/` against the current object set and manifest. If it finds stale
  generated classes (for example, classes for objects deleted while the editor
  was closed), missing files, or a manifest mismatch, it performs a full
  regeneration: stale files are deleted and `EngineState` is rewritten.
- **Rebuild** additionally removes the `Bin/build` directory, forcing a complete
  recompile of the project.
- Project builds copy runtime DLLs incrementally per file: a copy rule runs only
  when the DLL is missing from `Bin/` or its source DLL is newer, so unchanged
  DLLs are not touched. The executable and `Runtime` targets share the same DLL
  copy rules, so a running game does not block a build merely because an
  unchanged DLL is locked.
- Generated source lives under `Generated/`; build products and the build log
  live under `Bin/`. Do not edit generated files by hand.

## 11.4 Build output and errors

Build and Start run on a background thread; the editor remains responsive. A
modal shows the current stage and the tail of the compiler output. The full build
log is written to `Bin/build.log`.

If a build fails, the editor displays a **Build Failed** or **Game Start Failed**
dialog with the error and compiler log. Fix the reported errors and run the build
again.
