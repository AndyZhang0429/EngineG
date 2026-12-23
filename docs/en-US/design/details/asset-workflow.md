# EngineG Asset Workflow

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/asset-workflow.md)
> Updated: 2026-12-23
> Related: [Development Plan](../plan.md) · [Editor Design](editor-design.md) · [Project Structure Design](project-structure.md)

## Overview

Asset workflow records known gaps in image/model selection, shader compilation, and asset import.

## Items

- [ ] Provide a filtered asset picker for the **Image** fixed input.
- [ ] Compile GLSL to SPIR-V inside the editor.
- [ ] Load and reload the project's `Assets/Shaders/` catalog in in-editor preview/runtime, matching the standalone generated executable.
- [ ] Provide editor UI workflows for project/model import, skeleton/clip metadata, and animation editing.
- [ ] When renaming, update C++ references in other script files and paths embedded in model files.
