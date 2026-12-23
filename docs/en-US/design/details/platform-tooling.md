# EngineG Platform and Tooling

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/platform-tooling.md)
> Updated: 2026-12-23
> Related: [Development Plan](../plan.md) · [Editor Design](editor-design.md) · [Project Structure Design](project-structure.md)

## Overview

Platform and tooling describe folder selection, child-process execution, runtime loading, and cross-platform helpers used by the editor.

## Items

- [x] Folder selection uses portable-file-dialogs.
- [x] Child process execution and logging use reproc.
- [x] Runtime module loading/unloading uses dylib.
- [x] Platform-specific code is limited to configuration paths, file naming, and atomic replacement helpers.
- [x] Editor layout, model, codegen, and project-data tests are automated through the existing test targets.
