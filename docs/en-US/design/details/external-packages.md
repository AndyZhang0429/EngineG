# EngineG Game Project External Packages

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/external-packages.md)
> Status: Planning draft (updated 2026-12-30)
> Related: [Development Plan](../plan.md) · [Project Structure Design](project-structure.md) · [Editor UI](editor-ui.md) · [Build, Code Generation, and Runtime Modules](build-codegen-runtime.md) · [Project Distribution](project-distribution.md)

## Overview

Game projects need third-party libraries that are not part of EngineG itself. This feature adds an **External Packages** panel to the editor. The panel controls whether a game project uses LibraryLoader, manages the packages that the game project loads by name, and synchronizes the project's `CMakeLists.txt` and LibraryLoader Git submodule.

The feature is independent of the dependencies used to build EngineG and the editor. A game project that does not enable LibraryLoader has no external-package include, load, link, or DLL-copy statements in its CMakeLists.txt; its source code cannot use the packages managed by this panel. A project that enables LibraryLoader downloads and registers the LibraryLoader submodule, loads the selected packages through LibraryLoader, and makes their targets available to the generated game and its runtime module.

The panel never shows a LibraryLoader directory picker. Missing packages are automatically downloaded or reported as errors in the panel and build log.

## Design Details

### 1. Scope and boundaries

Initial scope:

- A dockable **External Packages** panel with one LibraryLoader checkbox, a package list, and Add/Delete controls.
- Persistent per-project settings for whether LibraryLoader is enabled and which packages the game project loads.
- Adding packages by name, duplicate checks, and validation against LibraryLoader recipes.
- Generation of a managed block in the game project's `CMakeLists.txt`.
- Enabling LibraryLoader by adding a Git submodule; disabling it by changing CMakeLists.txt and detaching the submodule registration while keeping the LibraryLoader files.
- Linking selected packages to both the game target and its generated runtime module, and deploying package runtime DLLs.
- Non-interactive operation: adding packages or building a game must not open LibraryLoader dialogs.

Not included initially:

- Version ranges, package features, build options, or target selection in the panel.
- Browsing, installing, uninstalling, or deleting packages outside the project list.
- Package dependency graph editing; LibraryLoader resolves dependencies.
- Changing EngineG's own dependency list from this panel.
- Deleting the LibraryLoader working directory when the project disables it.
- Using LibraryLoader packages from a game whose LibraryLoader setting is disabled.

### 2. Project settings

The setting is stored in `Objects/engine.json` under `externalPackages`:

```json
{
  "externalPackages": {
    "useLibraryLoader": false,
    "packages": []
  }
}
```

- `useLibraryLoader` is a bool and defaults to `false`, including for existing projects that do not contain the object.
- `packages` is an ordered array of canonical LibraryLoader recipe names. It defaults to an empty array.
- The package list is retained when `useLibraryLoader` is unchecked. The panel shows it disabled, and no package is loaded or linked until LibraryLoader is enabled again.
- Names are trimmed, use the recipe directory name as the canonical form, and are unique in the list. LibraryLoader package names are case-insensitive; the panel stores the canonical directory name.
- The panel and project validation read package information from `external/libraryloader/cmake/packages/<name>/package.cmake` when LibraryLoader is available. Displayable information includes the package name, version, imported targets, and whether the recipe has a download source or is local-only.
- An existing project without `externalPackages` loads with LibraryLoader disabled and no packages.

### 3. Panel layout and interaction

The panel is a dockable editor window titled **External Packages**. It participates in the layout persistence and the editor's panel-focus mechanism.

```text
[ ] Use LibraryLoader

+-------------+------------------+---------+------------------+
| Package     | Source / state   | Version | Targets          |
| ffmpeg      | download         | 9.1     | ffmpeg::avcodec  |
| ...         |                  |         |                  |
+-------------+------------------+---------+------------------+
Package name: [__________________]  [Add]  [Delete selected]
```

- At the top is one checkbox that controls whether the game project uses LibraryLoader.
- The list is enabled only when the checkbox is checked. When unchecked, the list, package-name input, Add, and Delete are disabled; the checkbox remains enabled.
- Each row shows package information. At minimum it shows the package name; recipe metadata supplies version, imported targets, and source/state when available. A package with no recipe information is shown as unavailable.
- The bottom row contains a package-name input, **Add**, and **Delete selected**. Add requires a non-empty package name that matches a recipe shipped by the project's LibraryLoader; Delete removes the selected row or reports that no row is selected.
- Adding an empty name, a path, a name with unsupported characters, a duplicate, or a name without a LibraryLoader recipe fails. The list and CMakeLists.txt remain unchanged, and the panel shows the failure reason.
- Successful Add and Delete update the project settings and regenerate the managed CMakeLists block. Removing the last package keeps LibraryLoader enabled and leaves an empty package list.
- The panel reports submodule operations, CMakeLists changes, and LibraryLoader failures as persistent status text with details; it does not depend on transient toasts.

### 4. CMakeLists.txt rules

The panel owns one clearly delimited block in the game project's `CMakeLists.txt`. It updates only that block and leaves unrelated user CMake commands untouched:

```cmake
cmake_minimum_required(VERSION 3.20)
project(Demo LANGUAGES CXX)

find_package(EngineG CONFIG REQUIRED)

# BEGIN ENGINEG LIBRARY LOADER
# Managed by the External Packages panel. Do not edit by hand.
set(PACKAGE_PROMPT OFF CACHE BOOL "Disable LibraryLoader interactive prompts" FORCE)
include("${CMAKE_CURRENT_SOURCE_DIR}/external/libraryloader/cmake/LibraryLoader.cmake")
load_package(ffmpeg NONE NONE)
load_package(zlib NONE NONE)
# END ENGINEG LIBRARY LOADER

engineg_add_project(Demo)

# BEGIN ENGINEG EXTERNAL PACKAGES
link_packages(Demo PRIVATE ffmpeg zlib)
link_packages(DemoRuntime PRIVATE ffmpeg zlib)
copy_package_dlls(Demo)
copy_package_dlls(DemoRuntime)
# END ENGINEG EXTERNAL PACKAGES
```

- When LibraryLoader is disabled, both managed blocks and all LibraryLoader includes, `load_package`, `link_packages`, and package `copy_package_dlls` calls are removed. The file returns to the ordinary `find_package(EngineG)` plus `engineg_add_project` form.
- When LibraryLoader is enabled but the package list is empty, the LibraryLoader include block remains and the package link/copy block is empty or omitted.
- `PACKAGE_PROMPT` is forced off before LibraryLoader is included. The editor also passes `-DPACKAGE_PROMPT=OFF` to CMake. LibraryLoader must never open its directory picker while a game project is configured, built, or tested; if a package cannot be resolved automatically, the panel and build log show the error.
- The generated `load_package` calls use the recipe name with `NONE NONE` version bounds because the initial panel has no version fields. LibraryLoader resolves package dependencies and chooses download, cache, or local discovery.
- Both the game target and its generated runtime module link the packages. Package DLLs and registered runtime directories are copied next to both outputs so the game and editor-hosted game tests can load them.
- The panel does not require users to edit the generated CMakeLists.txt manually. If a user moves or edits the markers, the panel treats the block as malformed and reports an error instead of overwriting unrelated content.

### 5. LibraryLoader submodule lifecycle

- The game project keeps LibraryLoader at `external/libraryloader`, the same submodule layout used by the EngineG source tree. The submodule URL is the LibraryLoader repository configured for the SDK/editor build and is recorded in `.gitmodules` and the Git index.
- Enabling LibraryLoader is an explicit action:
  - If the project is a Git repository and the submodule is not registered, the editor runs a Git submodule add for `external/libraryloader` and registers it.
  - If the directory exists from an earlier enablement and is a valid LibraryLoader checkout, the editor re-registers it and reuses it without requiring a fresh clone.
  - If the project is not a Git repository, the submodule add fails and the checkbox stays off with an error; the editor does not initialize or rewrite the user's repository automatically.
  - If the Git command fails, the checkbox stays off, no LibraryLoader block is written, and the error is shown.
- Disabling LibraryLoader:
  - Removes the managed CMakeLists blocks and leaves external headers and libraries unavailable to the game.
  - Detaches the submodule registration: removes the entry from the Git index and `.gitmodules` while keeping the `external/libraryloader` working directory and its Git metadata on disk.
  - Does not delete the LibraryLoader directory, its clone cache, or package caches. Re-enabling can reuse the existing checkout.
  - Keeps the saved package list so a later enablement restores it, but the disabled project ignores that list.
- Submodule operations affect only the game project's LibraryLoader entry. Other submodules, unrelated Git changes, and the EngineG repository's own LibraryLoader submodule are untouched.
- If a submodule operation cannot complete cleanly, the editor rolls back its own CMakeLists and setting changes where possible and reports the Git error.

### 6. Build, runtime, and validation

- With LibraryLoader enabled, a game build runs CMake with the LibraryLoader block, downloads or resolves the listed recipes, and links them to the game and runtime targets. The normal generated-code and game-test flow remains unchanged.
- With LibraryLoader disabled, external packages are unavailable even if packages are stored in `externalPackages.packages`. Source files that include unavailable headers fail to build; the panel is not a silent fallback to EngineG's own libraries.
- Project validation reports errors for a LibraryLoader-enabled project when the submodule is missing, a listed package has no valid recipe, or the CMakeLists managed block is malformed. Those errors block build and game test with a link to the External Packages panel.
- Build and configure output is shown in the existing build log. LibraryLoader diagnostics are not hidden; failures name the package and the missing dependency or command.
- Package resolution and the editor's own EngineG dependency setup are separate. Enabling packages in a game does not change the EngineG editor binary's dependencies.

### 7. Tests and verification

- Project data tests cover the `externalPackages` default, JSON round-trip, package ordering, duplicate handling, and retaining the package list while disabled.
- Panel logic tests cover disabled controls, valid Add, invalid/duplicate Add, Delete, and selected-row behavior.
- CMake generation tests compare enabled, disabled, empty-list, and multi-package CMakeLists output and verify that unrelated CMake text is preserved.
- Git tests use a temporary repository and a temporary local LibraryLoader checkout to verify enabling, disabling, re-enabling without a new clone, and keeping files after disable.
- CMake integration verifies that `PACKAGE_PROMPT` is off before LibraryLoader is included and that no interactive picker is required while loading the selected packages.
- Runtime integration verifies that a game and its runtime module can include and link a selected package and that package DLLs are deployed next to both outputs.

## Items

- [ ] Add `externalPackages` settings with `useLibraryLoader` and the ordered package list.
- [ ] Add the **External Packages** panel with the enable checkbox, package list, package information, package-name input, Add, and Delete.
- [ ] Validate package names against LibraryLoader recipes and reject empty, invalid, duplicate, and unknown names.
- [ ] Generate and update the managed CMakeLists blocks for enabled, disabled, and empty package lists while preserving unrelated CMake content.
- [ ] Implement LibraryLoader Git submodule enable, disable, detach, and reuse without deleting the working directory.
- [ ] Force non-interactive LibraryLoader operation and surface missing packages in the panel and build log.
- [ ] Link packages to the game and runtime targets and deploy their runtime DLLs.
- [ ] Add project validation errors for invalid LibraryLoader state and tests for the panel, CMake output, Git lifecycle, and runtime package use.
