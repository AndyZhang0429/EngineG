# EngineG Project Browser Preview and Open

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/project-browser.md)
> Status: Planning draft (updated 2026-12-30)
> Related: [Development Plan](../plan.md) · [Editor UI](editor-ui.md) · [Object, Property, and Script Editing](object-property-script-editing.md) · [Asset Workflow](asset-workflow.md) · [Project Structure Design](project-structure.md)

## Overview

The project browser (the existing **Files** panel) gains two direct actions: single-clicking a file previews it in the Inspector, and double-clicking a file opens it in an external application. Previewable asset types show their preview content together with metadata in the Inspector, including animated GIF playback and playable audio/video previews; files without a previewer show metadata only.

Double-click opening prefers Visual Studio Code for scripts and JSON files, falls back to the operating system's default open action when VS Code is unavailable or fails, and always uses the default open action for other files. Single-click selection never launches an external application.

## Design Details

### 1. Interaction model

- The browser keeps its existing tree, selection highlight, drag-and-drop payloads, tooltips, and `F2` rename workflow. Its roots remain `Assets/` and `Scripts/`.
- Single-clicking a file selects it and switches the Inspector to **file detail mode**. The Inspector shows the preview content (when the file type has a previewer) and metadata; it does not open an application.
- Single-clicking a folder selects it and shows folder metadata in the Inspector. Double-clicking a folder only expands or collapses it.
- Double-clicking a file opens it through the open router in §4. Double-click does not change the file contents or the project data.
- Pressing `Enter` while a file is selected may perform the same open action as double-click. Open is also available from the file context menu as **Open**.
- Selecting an object in Objects, Scene, 2D Layout, or another object-oriented panel returns the Inspector to object mode. The previously selected file remains selected in the browser until another file or folder is selected, but file detail is not shown at the same time as object properties.
- Closing or switching the project clears the selected file and any pending preview work. If the selected file is renamed, moved, or deleted by `F2` or another browser operation, the selection and preview follow the new path or are cleared.
- Dragging a file to an Inspector property, Behavior list, or other drop target keeps the current behavior and is not treated as a single-click open.

### 2. Inspector file detail view

File detail mode has a header with the file name, type, relative path, and an **Open** action, followed by an optional preview area and a metadata section. It has no object property add/remove controls and does not edit the file.

Previewable asset types initially include:

| Asset type | Preview content | Metadata |
| --- | --- | --- |
| Raster image | Aspect-fitted thumbnail; GIF animates automatically and loops | Dimensions, image format, animated GIF flag, file size, modified time |
| SVG | Aspect-fitted rendered SVG preview | Intrinsic size or viewBox, file size, modified time |
| Audio clip | Interactive waveform with play, pause, stop, and a draggable progress bar | Duration, sample rate, channels, format/bitrate when available, file size |
| Video | Playable preview with play, pause, stop, and a draggable progress bar | Resolution, duration, container/codec when available, file size |

Files without an initial previewer—models, fonts, shaders, scripts, JSON, text, archives, and unknown extensions—show metadata only. Scripts and JSON additionally report cheap metadata such as line count or whether the JSON parses, without rendering full content in the Inspector; opening them remains the double-click action. Folders show directory metadata such as direct child count and the folder's modified time.

Common metadata for every file includes display name, relative project path, extension/type, byte size, and last-modified time. Type-specific metadata is shown when a reader is available and omitted with a clear "not available" state otherwise; a failure to read one metadata field does not hide the remaining metadata.

- Previews are read-only. Selecting a preview never changes the asset, creates a file import, or triggers code generation.
- GIF previews start automatically when selected and loop for as long as they remain shown. They expose no stop or pause control; only selecting another file, closing the project, or closing the editor ends playback.
- Audio and video previews start on explicit user action and provide play, pause, stop, and a draggable progress bar. Dragging the progress bar seeks while playing or paused, and the displayed position and waveform/frame preview follow the pointer; releasing applies the seek. Audio previews play sound through the editor preview output; video previews play picture and, when present, their audio track through the same output. This editor preview is separate from the game's `video` property and audio graph: it does not create a project audio source, join the audio graph, or change the project's audio settings.
- Only one dynamic preview plays at a time. Starting audio/video playback, selecting another file, or leaving file detail mode stops or releases the previous playback and its decoded resources.
- Preview decoding runs off the UI thread. The Inspector shows a loading state, and stale results are discarded when the selected path changes.
- Preview and metadata caches are keyed by path, file size, and modification time, so external edits refresh on the next selection or browser refresh. Preview failures show the error beside the still-visible metadata; they never show unrelated or stale content for a different file.
- Large images and SVGs are downscaled only for the Inspector preview and are not rewritten on disk. Waveform generation and video first-frame preparation are bounded in time and memory; cancellation is allowed when the selection changes.
- The existing object Inspector remains unchanged in object mode. File detail mode is an additional Inspector state, not a replacement for object properties.

### 3. Preview handlers

- Previewers are registered by file category and extension, not by hard-coded paths, so later asset types can add a handler without changing browser selection logic.
- Image previews accept the formats already supported by image import. GIF uses the image previewer's animated playback path and starts automatically. SVG uses the existing librsvg static renderer; SVG text and filters follow the same support as the `svg` property, and SVG animation is not played.
- Audio preview reads the clip with the existing audio decoding capabilities and combines the waveform with transport controls. Video preview uses the same FFmpeg decoder capabilities as the `video` property, displays frames, and plays the file's audio track through the preview output.
- A type with no registered handler is metadata-only. A registered handler that cannot read a particular file still falls back to metadata-only and displays the reason.
- Preview content does not become a renderable project asset unless the user uses the existing drag/drop or property-selection workflows.

### 4. Open routing

Open routing applies to double-click and the context-menu **Open** action:

1. **Scripts and JSON:** if Visual Studio Code can be resolved, launch it with the selected file path; otherwise use the operating system's default open action. If the VS Code launch fails, fall back to the default open action and report the fallback.
2. **All other files:** use the operating system's default open action directly.

Script and JSON detection is by file role and extension:

- Script source files, including `.hpp`, `.cpp`, `.h`, and other text source files under `Scripts/`, prefer VS Code.
- Files with the `.json` extension prefer VS Code regardless of their asset folder.
- The fallback opens the same file, not a copy or a generated file.

VS Code resolution order:

- An explicitly configured VS Code executable path in editor preferences, when present and valid.
- `code` (or `code.cmd` on Windows) on `PATH`.
- Standard stable VS Code installation locations for the current platform.

Opening launches the application with the file path as an argument, without blocking the editor and without changing the project data. Errors (missing file, invalid executable, launch failure, unavailable default handler) are shown in the browser/status area and do not crash or close the selected preview. The editor does not store credentials or change file associations.

The default open action uses the platform association mechanism—`ShellExecute` on Windows, `open` on macOS, and `xdg-open` on Linux—and does not assume a particular application for a file type.

### 5. Browser and project state

- File detail is selected state, not project data; it is not written to `Objects/` or `data.json` and does not mark the project modified.
- A browser refresh, external file change, or preview-cache invalidation refreshes the selected detail on the next interaction; it does not rescan every asset on every frame.
- If the selected file disappears, clear the file detail view and keep the parent folder selected when possible.
- `F2` rename, delete, drag/drop, and other existing browser operations keep their current semantics. Renaming or moving the selected file updates the Inspector path; a preview that cannot resolve the new path clears.
- The browser remains usable while preview work is loading. Selection, double-click open, and drag/drop are not blocked by a slow preview.

### 6. Tests and verification

- Clicking a file once updates the Inspector; no external process is launched. Double-clicking invokes the open router once.
- Raster image, SVG, audio, and video fixtures show preview content plus common and type-specific metadata; an unsupported file type shows metadata only.
- A broken image/SVG/audio/video file shows an error plus metadata and does not show another file's cached preview.
- Scripts and JSON prefer a configured or detected VS Code path; when VS Code is missing or launch fails, the default open action is used.
- Other file types use the default open action without consulting VS Code.
- Folder double-click only expands or collapses. Selecting an object returns the Inspector to object mode.
- Renaming and deleting the selected file updates or clears file detail and cancels stale preview work.
- GIF previews animate and loop automatically and have no stop or pause control. Audio and video previews play, pause, stop, and seek by dragging the progress bar while playing or paused; only one dynamic preview plays at a time, and changing selection stops the previous playback.
- Video preview audio plays through the preview output without creating a project audio source or joining the audio graph; leaving file detail stops audio playback.
- The browser and Inspector remain responsive while a large preview is loading.

## Items

- [ ] Add single-click file selection that opens Inspector file detail mode and never launches an application.
- [ ] Add double-click file open and the context-menu **Open** action through the open router.
- [ ] Add Inspector file detail mode with common metadata and type-specific metadata.
- [ ] Add read-only previewers for raster images, SVG, playable audio waveforms, playable video, and automatically looping GIFs, with metadata-only fallback and error states.
- [ ] Add transport controls for audio/video previews including a draggable progress bar for seeking while playing or paused, GIF auto-play without a stop control, and single-playback teardown when selection changes.
- [ ] Add VS Code detection/configuration and the script/JSON preference with default-open fallback.
- [ ] Add default platform open actions for other files.
- [ ] Add asynchronous preview/metadata loading, cache invalidation, selection cleanup, and rename/delete handling.
- [ ] Add tests and verification for selection, previews, metadata, open routing, fallbacks, and browser responsiveness.
