# EngineG Build, Code Generation, and Runtime Modules

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/build-codegen-runtime.md)
> Updated: 2026-12-23
> Related: [Development Plan](../plan.md) · [Editor Design](editor-design.md) · [Code Generation Specification](codegen-spec.md) · [Project Structure Design](project-structure.md)

## Overview

Build, code generation, and runtime modules describe asynchronous builds, full rebuilds, generated-file scans, and in-editor runtime loading.

## Items

- [x] Build and Start run asynchronously on a background worker thread with a modal build log; the editor stays responsive.
- [x] **Build** performs full code generation and an incremental CMake build.
- [x] **Rebuild (full)** performs full code generation, removes `Bin/build`, and rebuilds the project from scratch.
- [x] **Start** automatically generates/compiles as needed and runs the generated runtime module in the editor.
- [x] Before Start, the editor scans `Generated/` against the current object set and manifest and triggers a full regeneration when it finds a difference.
- [x] Rewrite generated files only when their content changes, keeping CMake incremental compilation effective.
- [x] Build subprocesses use a project-local temporary directory.
- [x] Build errors are reported in the editor with the build log; the full log is written to `Bin/build.log`.
