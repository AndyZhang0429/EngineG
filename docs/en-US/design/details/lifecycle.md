# EngineG Project Lifecycle

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/lifecycle.md)
> Updated: 2026-12-23
> Related: [Development Plan](../plan.md) · [Editor Design](editor-design.md) · [Project Structure Design](project-structure.md) · [Editor User Manual](../../help/use/editor-manual.md)

## Overview

The project lifecycle covers creating, opening, saving, closing, and exiting projects, along with project files and local state.

## Items

- [x] New Project dialog with name, target, window default title, window default width and height, parent folder, and a native folder chooser.
- [x] Open/save/close/exit flows, a recent-project list, and unsaved-change prompts with **Save & Continue**, **Discard**, and **Cancel**.
- [x] Standard project folders, root objects, CMake files, `.gitignore`, and SDK shader template copying for new projects.
- [x] `Generated/` is treated as generated output; stale generated classes are detected and removed during regeneration.
