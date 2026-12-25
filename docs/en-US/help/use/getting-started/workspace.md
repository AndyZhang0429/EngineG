# 2. Editor workspace

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/getting-started/workspace.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

The default layout uses dockable panels:

| Panel | Purpose |
| --- | --- |
| **Objects** | 3D/2D object hierarchy and object creation/deletion. |
| **Inspector** | Built-in Transform, optional property components, and attached behavior scripts for the selected object. |
| **Scripts** | Create, list, attach, and delete behavior scripts. |
| **Files** | Tree of `Assets/` and `Scripts/` for selection, drag-and-drop assignment, and F2 rename. |
| **Project** | Project summary, save/close/build controls, and validation results. |
| **Scene** | 3D editing viewport with the editor camera and object gizmos. |
| **Game** | Project/game viewport with **Start** and **Stop**. |
| **2D Layout** | Visual editor for 2D rectangles and canvases. |
| **Pipeline** | Node graph for cameras, canvases, image tools, and integer property pipes. |

Panels can be dragged, split, resized, and tabbed. Use **View → Reset Layout** to
restore the default arrangement.

The **View** menu focuses panels. The shortcuts shown are the defaults:

| Item | Default shortcut |
| --- | --- |
| Scene | `Ctrl+1` |
| Game | `Ctrl+2` |
| 2D Layout | `Ctrl+3` |
| Pipeline | `Ctrl+4` |
| Scripts | `Ctrl+5` |
| Files | `Ctrl+6` |
| Objects | `Ctrl+7` |
| Inspector | `Ctrl+8` |
| Project | `Ctrl+9` |
| Reset Layout | `Ctrl+0` |

Panel-focus shortcuts require an open project, and keyboard shortcuts are
suppressed while a popup is open.

## 2.1 Preferences window

Use **File → Preferences...** (`Ctrl+,`) to open the Preferences window. The
**Panel Focus Shortcuts** section maps each `Ctrl+number` slot to a panel,
**Reset Layout**, or **None**:

- Choose **Restore Defaults** to return to the table above.
- Changes take effect immediately and are saved to `editor.json`.
- Function keys `F1`-`F12` are not assigned to panel focus. `F2` is the rename
  key for the selected object or file.

### Example — Move the Objects shortcut

This example assumes a project is open; panel-focus shortcuts are inactive
without one. It starts from the default shortcut table above.

1. Open **File → Preferences...** (`Ctrl+,`).
2. In **Panel Focus Shortcuts**, open the drop-down next to `Ctrl+4` and choose
   **Objects**.
3. Press **Close**. `Objects` is now bound to `Ctrl+4`; its previous slot
   (`Ctrl+7`) now shows **None**.
4. Focus the editor and press `Ctrl+4`. The Objects panel receives focus, and
   **View → Objects** shows the new shortcut.
5. Reopen Preferences and press **Restore Defaults** to restore the table
   above.

The preference file is `editor.json`; changes are written immediately and
survive an editor restart.
