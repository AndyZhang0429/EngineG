# 8. 2D Layout panel

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/rendering/layout-2d.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

The 2D Layout panel edits 2D placement visually. Its **Edit frame** drop-down
selects the aspect ratio of the editing frame:

`1:1 (square)`, `4:3`, `3:2`, `16:10`, `16:9`, `3:4`, `2:3`, `9:16`.

The default is `1:1 (square)`.

The edit frame is editor-only; the runtime window aspect ratio is independent.
2D coordinates are normalized, with the origin at the top-left of the edit
frame. `Position` z is used to order 2D items; avoid duplicate z values when two
items overlap.

- Click a Rect or Canvas to select it.
- Left-drag the body to move it.
- Drag any of the eight handles to resize it.
- Press `Escape` to deselect.
- **Rect** objects appear as filled color rectangles; **Canvas** objects appear
  as outlines. Camera images are not rendered in this panel; use the Game view
  for the rendered output.

Use the Inspector for exact Position, Width, and Height values. Adding 2D objects
is done in the Objects panel.

## Example — Move a canvas and add a Rect overlay

This example uses `GameCanvas` from the quick start and places it in the
upper-right area of the normalized frame.

1. Select `GameCanvas`. In Inspector **Transform**, set **Position** to
   `(0.55, 0.08, 1.0)`, **Width** to `0.4`, and **Height** to `0.4`. This is a
   0.4 × 0.4 canvas offset toward the upper-right.
2. Focus 2D Layout (`Ctrl+3`). Click the canvas outline, drag its body or a
   handle, and watch the Inspector values update. Press `Escape` to deselect.
3. To add an overlay, right-click `UiRoot`, choose **Add Child → Rect**, and set
   **Position** to `(0.05, 0.05, 2.0)`, **Width** to `0.3`, **Height** to `0.1`.
   In **Rect**, set **Color** to RGBA `(0.95, 0.55, 0.15, 0.85)`.
4. Save and press **Start**. The orange Rect is drawn as a 2D UI element over the
   frame, and `GameCanvas` shows the pipeline output at its new size.
