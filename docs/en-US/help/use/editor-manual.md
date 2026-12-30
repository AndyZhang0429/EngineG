# EngineG Editor User Manual

> Language: English (United States) · [简体中文](../../../zh-CN/help/use/editor-manual.md)
> Updated: 2026-12-25
> Applies to the current development build of EngineG Editor.

The EngineG Editor is the authoring tool for EngineG projects. You build a
project from 3D and 2D objects, attach properties and scripts, connect cameras
and canvases through the Pipeline graph, preview the result, and generate and
run the project as a real EngineG runtime.

A typical workflow:

1. Create or open a project.
2. Add objects and edit their properties and behaviors.
3. Connect cameras, canvases, and optional image tools in the Pipeline panel.
4. Preview in Scene, Game, and 2D Layout.
5. Save the project.
6. Build the project, or press **Start** in the Game panel to build and run it.

For internal architecture and file formats, see [developer documentation](../../README.md#developer-documentation).

Worked examples use Windows-style paths and the example project
`D:\Projects\MyFirstProject` with target `MyFirstGame`; replace them with paths
and names that match your machine. Examples that need a model use the sample
model `assets/models/ninja_head.obj` from the EngineG source tree; a fresh
project has no model files, so you can substitute another model under
`Assets/Models/` or skip the optional mesh steps.

For a complete runnable walkthrough, start with
[Quick start: a camera-to-canvas scene](getting-started/quick-start.md).
The later sections explain each panel and include smaller task-focused examples.

## Contents

This manual is organized into the following categories. Select a category to open its start page:

- [Getting Started](getting-started/README.md): quick start, projects, and editor workspace.
- [Editing](editing/README.md): objects, Inspector, and Files panel.
- [Scripting](scripting/README.md): Scripts panel, scripting guide, prefabs, and mouse and keyboard input.
- [Rendering and Views](rendering/README.md): Pipeline, 2D Layout, Scene view, and Game view.
- [Building](building/README.md): builds, code generation, and validation.
- [Reference](reference/README.md): shortcuts, input, limitations, and troubleshooting.

## Related documentation

- [Editor Design](../../design/details/editor.md)
- [Project Structure Design](../../design/details/project-structure.md)
- [Code Generation Specification](../../design/details/codegen-spec.md)
- [Script Design](../../design/details/script.md)
- [Scripting Guide](scripting/scripting.md)
- [Skeletal Animation System Design (Engine Side)](../../design/details/skeletal-animation.md)
- [Development Plan](../../design/plan.md)
