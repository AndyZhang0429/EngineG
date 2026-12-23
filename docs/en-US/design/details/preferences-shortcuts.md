# EngineG Preferences and Shortcuts

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/preferences-shortcuts.md)
> Updated: 2026-12-23
> Related: [Development Plan](../plan.md) · [Editor Design](editor-design.md) · [Editor User Manual](../../help/use/editor-manual.md)

## Overview

Preferences and shortcuts cover the editor settings window, panel focus shortcut mapping, and configuration persistence.

## Items

- [x] **File → Preferences...** (`Ctrl+,`) opens a non-modal Preferences window.
- [x] **Panel Focus Shortcuts** maps each `Ctrl+1`-`Ctrl+0` slot to a panel, **Reset Layout**, or **None**. Defaults are Scene, Game, 2D Layout, Pipeline, Scripts, Files, Objects, Inspector, Project, and Reset Layout respectively.
- [x] Shortcut changes take effect immediately and are persisted in `editor.json`; **Restore Defaults** restores the default mapping.
- [x] `F2` is assigned to object/file/folder rename.
