# Files panel

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/editing/files.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

The Files panel shows a tree of:

- `Assets/` (including `Models`, `Shaders`, `Skyboxes`, and `Images`)
- `Scripts/`

Hover a file to see its project-relative path and where it can be dropped. Drag
files to these targets:

| Source | Drop target |
| --- | --- |
| `Assets/Models/...` | Mesh **Source** field |
| `Assets/Shaders/...json` | Shader **Config** field, or Camera **Raytracing shader** field |
| `Assets/Skyboxes/...json` | Camera **Skybox JSON** field |
| `Assets/Images/...` | **Image Path** field of an Image fixed-input node |
| `Scripts/...hpp` | **Behaviors** section of an object |

Click a file or folder to select it, then press `F2` while Files is focused to
rename the selected file or folder. The rename field is focused with the current
name selected; press Enter to confirm or Escape to cancel. Rename updates known
project references, like Unity's project-window rename:

- References in the project are updated: Mesh **Source**, Shader **Config**,
  Camera **Raytracing shader**, Camera **Skybox JSON**, Image tool paths, and
  **Behaviors** are rewritten when they point into the renamed file or folder.
- Renaming a script `.hpp`/`.cpp` file also renames its paired source file,
  updates the class name inside the files, and rewrites **Behaviors** entries to
  the new script path.
- Renaming a `.spv` shader updates matching shader-config references under
  `Assets/Shaders/`.
- Renaming a skybox face image or skybox `.spv` updates the matching relative
  paths inside the JSON files under `Assets/Skyboxes/`.
- The required folders `Assets/Models`, `Assets/Shaders`, `Assets/Skyboxes`,
  `Assets/Images`, and the project roots `Assets` and `Scripts` cannot be
  renamed. Target-name collisions are refused.
- References inside model files and C++ references to a renamed script class in
  other script files are not rewritten automatically.

## Example — Rename a referenced model with F2

This example uses the quick start scene and the sample model. If you skipped the
mesh, use any referenced file in your project instead.

1. Save, select `Ninja`, and note that **Mesh → Source** reads `ninja_head.obj`.
2. Focus Files (`Ctrl+6`), expand **Assets → Models**, click
   `ninja_head.obj`, press `F2`, type `ninja.obj`, and press Enter.
3. Select `Ninja` again. **Mesh → Source** should now read `ninja.obj`. Every
   object whose Mesh Source used `ninja_head.obj` is updated.
4. Save and press **Start** to confirm that the mesh still loads.

The same mechanics apply to a model in a subfolder or to a folder rename: the
project-relative prefix of every matching Mesh Source is rewritten.

## Example — Rename a script and its class

This example assumes the `Bob` script from the [Scripts panel](../scripting/scripts-panel.md) walkthrough is attached to `Ninja`.

1. Save, focus Files (`Ctrl+6`), and expand `Scripts/`.
2. Select `Bob.hpp`, press `F2`, type `Bobbing.hpp`, and press Enter. Selecting
   `Bob.cpp` works the same way.
3. Both `Bob.hpp` and `Bob.cpp` are renamed to `Bobbing.*`. The class name,
   constructor/method definitions, and header include inside those files are
   rewritten as well. In the Inspector, the **Behaviors** entry changes from
   `Scripts/Bob` to `Scripts/Bobbing`.
4. Save and press **Start**. The mesh should still exhibit the same motion, now
   from `Bobbing`.

The rename updates the script pair and project **Behaviors** paths. If other C++
files include or reference `Bob` by name, update those files manually; their
code is not rewritten.

## Example — Rename a shader SPIR-V file

1. Save, focus Files (`Ctrl+6`), expand **Assets → Shaders**, select
   `mesh.vert.spv`, press `F2`, type `mesh_vertex.spv`, and press Enter.
2. Open `Assets/Shaders/mesh.json` in an external editor. Its `vertex` entry is
   now `mesh_vertex.spv`; any other shader JSON that referenced the same file is
   updated too.
3. The editor loads its shader catalog at startup. Restart the editor before
   checking the in-editor preview or pressing Start. To verify without
   restarting, use **Build** and run the generated executable in `Bin/`.

The panel does not create, edit, or delete files. Create scripts through the
Scripts panel and edit project files with external tools.
