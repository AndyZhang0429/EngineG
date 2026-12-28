# EngineG Editor Functional Design

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/editor-function.md)
> Status: v4 draft (updated 2026-12-28). v4 supersedes v3.
> Code documentation: [src/editor](../../help/develop/src/editor/README.md)
> Related: [Editor Design](editor.md) · [Editor UI](editor-ui.md) · [Development Plan](../plan.md)

## Overview

Editor functionality is built around code-generated 3D/2D projects: the user creates or opens a project, edits objects, properties, behavior scripts, and the pipeline graph, previews in Scene, Game, and 2D Layout views, and then builds and runs the generated runtime. The functional design covers the project lifecycle, object and script editing, pipeline and image tools, preview and runtime, build and distribution, and engine/SDK integration.

## Design Details

- The editor uses objects and engine state as project source data; the code generator produces a buildable project from that source and behavior scripts.
- Build and run execute in the background; Start and Stop control the generated runtime inside the editor.
- Scene uses the editor camera, Game uses the project runtime camera, and 2D Layout uses the project canvases and 2D objects.
- Objects, Inspector, and editing views share the current selection; file and script operations update known project references.
- The Pipeline graph connects cameras, canvases, and image tools; validation stops invalid graphs from entering build or run.
- Scripts, skeletal animation, audio, cameras, skyboxes, and other systems integrate through shared property and generation contracts.
- Project archive export/import, SDK packaging, and game packages belong to the project distribution flow and are delivered in stages.
- Preferences, shortcuts, and interface language are local editor settings.
- The Git Review Panel uses local Git for repository operations and compares project data by structure, whole items, property additions and removals, and property modifications in addition to ordinary file diffs (planned).

## Features

- [Project lifecycle: create, open, save, close, exit, recent projects, and unsaved-change prompts.](lifecycle.md)
- [Object, property-component, and behavior-script editing, plus the Files panel and reference updates after renames.](object-property-script-editing.md)
- [Pipeline graph, image tools, camera/canvas ports, and validation.](pipeline-image-tools.md)
- [Scene, Game, and 2D Layout previews, plus starting/stopping the in-editor runtime.](preview-runtime.md)
- [Code generation, asynchronous builds, full rebuilds, and automatic generation synchronization.](build-codegen-runtime.md)
- [Project archive export/import and SDK/game packages (planned).](project-distribution.md)
- [Script system integration.](script.md)
- [Skeletal animation system integration.](skeletal-animation.md)
- [Audio system integration.](audio.md)
- [Camera and skybox system integration.](skybox.md)
- [Editor preferences and shortcuts.](preferences-shortcuts.md)
- [Editor localization settings.](editor-localization.md)
- [Git Review Panel: repository operations and item-level diffs for project data (planned).](git-review.md)
