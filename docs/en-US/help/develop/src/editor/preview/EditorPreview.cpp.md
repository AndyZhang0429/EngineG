# EditorPreview.cpp

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/preview/EditorPreview.cpp.md)
> Source: [EditorPreview.cpp](../../../../../../../src/editor/preview/EditorPreview.cpp)
> Directory: [src/editor/preview](README.md)

## Overview

Implements preview-world selection, editor-camera handling, and the shared Scene/Game multi-camera render path.

## Code comments

```cpp
// Preview-world selection, the editor camera, and the shared Scene/Game
// multi-camera path used when both views are visible.

    // Leaving the Game view for a Scene-only view stops the running project,
    // matching the previous tab behavior. If neither view is visible (the
    // 2D Layout tab is selected), leave the runtime alive in the background.

        // Scene-only runtime was stopped above. With no Scene/Game view
        // visible, keep the current runtime roots and hidden rendering.

        // Use our own anchor position for the left-drag orbit. This avoids a
        // first-frame jump when the cursor enters the viewport and the click
        // arrives in the same poll as a large cursor movement.
```
