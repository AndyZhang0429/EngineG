# EngineG Git Review Panel

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/git-review.md)
> Status: Planning draft (updated 2026-12-28)
> Related: [Development Plan](../plan.md) · [Editor Design](editor.md) · [Editor UI](editor-ui.md) · [Project Structure Design](project-structure.md) · [Properties and Items](properties.md) · [Object, Property, and Script Editing](object-property-script-editing.md)

## Overview

The Git Review panel brings a Git workflow comparable to the core Source Control experience in VS Code into the editor: viewing repository status, staging and committing changes, inspecting text, image, and binary diffs, managing branches and history, synchronizing with remotes, and handling conflicts from merge, rebase, cherry-pick, and revert.

Beyond ordinary diffs, the panel provides **item-level semantic diffs** for EngineG project data. It compares values by item structure, whole-item additions and removals, property additions and removals, and property modifications instead of showing only JSON text lines. The panel performs Git operations only when the user explicitly starts them; diff views are read-only, and item-level diffs neither merge automatically nor write back to the project, and do not replace editor undo/redo.

## Design Details

### 1. Goals and boundaries

Goals:

- Complete everyday Git review and commits without leaving the current project.
- Use the same base/target content for ordinary diffs and item-level diffs, so a UI refresh never combines different versions on the two sides.
- Let Git operations use Git's own configuration, hooks, and signing flow; the editor only provides the entry points, displays results, and prevents conflicts with editor state.
- No Git operation loses unsaved editor work. After project data changes outside the editor, the editor loads only a complete, validated state.

Initial scope:

- Repository detection and initialization, status refresh, and a summary of branch, upstream, and in-progress operations.
- Groups for conflicts, staged changes, modified files, and untracked files; file-level stage, unstage, and discard.
- Commit and amend; branch creation, switch, rename, and deletion; commit history and ref comparisons.
- `fetch`, `pull`, `push`, and `stash`, plus `merge`, `rebase`, `cherry-pick`, `revert`, and their continue, skip, and abort actions.
- Text, image, binary, and large-file diffs; a text three-way merge view for conflicts.
- Item-level diffs for structure, whole items, item fields, property additions and removals and modifications, and project/engine data.

Not included initially:

- Cloning repositories; opening or managing multiple repositories, submodules, worktrees, and nested repositories.
- Hunk/line staging, interactive rebase, hosted pull requests and code review, and Git LFS.
- Configuration UI for credentials, proxies, SSH, GPG signing, and hooks. These continue to use the machine's Git configuration; the editor does not store credentials.
- Editing or applying patches from a diff view, and automatic item-level merging or conflict resolution.

Features that VS Code provides through extensions or hosted services but that fall outside the list above are not initial goals.

### 2. Repository and refresh

- Starting at the current project root, Git determines the repository root that contains it. The project may be a subdirectory of the repository.
- When the repository root differs from the project root, the panel still shows the whole repository by default (as in VS Code) and offers a **Current Project** filter. Item-level diffs process only data files inside the current project.
- The repository is detected automatically after the project opens. If none is found, the panel offers **Initialize Repository**, which runs `git init` only in the current project root after showing and confirming the directory. The action is unavailable when the project is already inside another repository.
- The initial version manages one repository that contains the current project. Nested repositories and submodules have no operation entry points; Git may still report them in repository status, but they cannot be expanded or operated on inside the panel.
- The panel uses a locally installed Git; the executable path can be set in Preferences. If Git is missing or lacks a required capability, the panel explains why and disables the dependent actions without affecting other panels.
- Status and diff reads run on background threads. Refreshes are triggered by changes in project/repository files, completed panel operations, the window regaining focus, and manual refresh, with debouncing. The UI thread only consumes results.
- Write operations are serialized per repository. Read-only queries may run in parallel, but their results carry generation numbers so stale results never replace newer state. The panel does not rewrite ignore rules; file visibility follows the repository's `.gitignore`, exclude rules, and tracked state.
- Refreshes cover the working tree, index, HEAD, branches, tags, upstream, and in-progress Git operations. If a refresh fails, the last successful state is retained and the error is shown; failure is not treated as "no changes".

### 3. Panel and diff views

| Area | Content |
| --- | --- |
| Repository bar | Repository path, branch or detached HEAD, upstream and ahead/behind counts, in-progress merge/rebase operations, and continue/skip/abort entry points. |
| Changes list | Conflict, staged, modified, and untracked groups; tree or flat list; status and multi-selection; stage, unstage, discard, and open file/diff. |
| Commit area | Commit message, amend toggle, staged-file count, commit button, and hook output summary. |
| History area | Commit list, branch/tag labels, parents and merge relationships; select a commit to view its files and open a commit or ref comparison. |
| Diff view | Read-only view in the central dock, tabbed by file; base side on the left and target side on the right; text views switch between **Text** and **Items**, with image comparison plus binary and oversized-file notices. |
| Conflict view | Text three-way merge; choose current, incoming, or both per conflict; explicitly mark resolved and continue or abort the Git operation. |
| Status and output | Background-operation progress, failure reasons, raw Git output, and retry entry points; errors are not shown only as transient toasts. |

Interaction constraints:

- The panel is dockable and its dock position persists with the layout. The **View** menu provides an entry, and the panel participates in the existing panel-focus mechanism and Preferences.
- The file list supports single selection, multi-selection, and group actions. Each action explains why it is unavailable, for example no upstream, unresolved conflicts, or another write operation in progress.
- Opening a diff from the changes list fixes the two sides to the snapshots at open time. If the content later changes, the tab is marked stale and offers a reload; content is never silently replaced while the user is reading.
- Diff views are read-only. Write operations such as stage, unstage, discard, and continue/abort are started only from explicit buttons or menus.
- Item mode is available only for applicable project data files. When it is unavailable, the text diff remains and the switch shows the specific reason.
- Empty and error states cover no open project, no repository, a clean repository, missing Git, and authentication failures.

### 4. Git operations

| Operation | Requirements |
| --- | --- |
| Stage and unstage | The initial version works per file and supports added, deleted, modified, and renamed files (staging/unstaging a rename includes both paths). Hunk and line staging are deferred. |
| Discard changes | Applies to unstaged content; the confirmation lists the paths that will be lost, and untracked files are deleted after confirmation. Staged content must be unstaged before it can be discarded. The editor undo stack cannot restore discarded content. |
| Commit and amend | A commit requires a non-empty message and committable staged content. Amend can change only the most recent commit's message or include currently staged content, without requiring additional staged content. Both rerun Git's hook and signing configuration; if a hook fails, the message and index state are retained and the output is shown. Commits do not push automatically. |
| Branches | List local and remote branches; switch, create, rename, and delete. Switching from a remote branch creates a tracking branch according to Git's rules. Deleting an unmerged branch requires explicitly selecting force deletion and confirming again. |
| History and comparison | Show commits with their refs and parents; compare a commit with its parent, any two commits/branches/tags, or a ref with the current working tree. In the initial version, tags are used only for display and comparison. |
| Remote synchronization | `fetch`, `pull`, and `push`; the first push may set an upstream. Authentication uses Git credential helpers; the editor neither collects nor stores passwords or tokens. `pull` uses the merge/rebase strategy configured in the repository. `push` adds no force argument by default; forced pushes are available only through an explicit command with confirmation and prefer `--force-with-lease`. |
| Integration and revert | `merge`, non-interactive `rebase`, `cherry-pick`, and `revert`. Git state determines which continue, skip, and abort entry points apply to an in-progress operation. Interactive rebase is not provided. |
| Stash | `stash push`, apply, pop, and drop; dropping requires confirmation. Conflicts from apply or pop enter the conflict state. |
| Cancellation and failure | Git processes that write to the working tree, index, or HEAD are not forcibly terminated, to avoid leaving lock files or half-finished states. Failures show raw output and refresh repository state; network errors do not affect local uncommitted content. |

Git identity, remotes, proxies, and commit signing use the local Git configuration. A missing identity or signing failure shows Git's error instead of introducing a separate configuration in the editor. Hooks run as usual; the initial version provides no hook editor or disable switch.

### 5. Differences and conflicts

- Text diffs offer side-by-side and unified layouts, context lines, an ignore-whitespace option, navigation between change blocks, and word-level highlighting within a block. Text diffs follow Git's newline conversion and attributes rules.
- Git's rename detection supplies renames; file mode changes appear as separate metadata notices.
- Images show base/target comparison; when one side is added or deleted, only the existing side is shown. Other binary files show type, size, and a "cannot be compared inline" notice, with an option to open in the system application.
- Files above the size threshold show only a summary and an open action by default, with no inline comparison; recognized project data is not item-parsed either. The threshold is configurable.
- Conflicted files use a three-way text merge that shows the base, current side (ours), and incoming side (theirs) together. Each conflict block can take the current side, incoming side, or both, and the result can be edited directly. After saving, a file is staged only when the user explicitly **Marks as Resolved**; once all conflicts are resolved, the Git operation's continue entry point completes the flow.
- Conflict merging is textual. Even when a conflicted file is `Objects/<id>.json`, there is no automatic item-level merge; resolve it in the conflict view, then use item diffs after it is resolved and staged.
- When the conditions for item mode are not met, for example strict JSON parsing fails or conflict markers are present, the text diff remains and the reason is shown; no guessed repaired content is produced.

### 6. Item-level differences

#### 6.1 Objects and scope

Item-level diffs parse both sides as JSON and then compare them using EngineG's data model. This document follows the request's terminology: one entry in `Objects/<id>.json` is an **item**, corresponding to one entry in the Objects tree; each key of `props` is a **property component**, and the keys inside a component are **property fields**. `name`, `class`, `world`, `parent`, `children`, `transform`/`transform2D`, and `behavior` are intrinsic item fields or structural data.

Applicable files:

- `Objects/<id>.json`: compared as items.
- `Objects/engine.json`: compared as project engine data; `roots` is classified as a structure change.
- `data.json`: compared as project properties and engine defaults.
- `Assets/`, `Scripts/`, and other files use file diffs only. When the project data is in a repository subdirectory, only the files above inside the project root take part in item-level diffs.

Both sides come directly from Git blobs or working-tree files on the base and target sides. The editor's in-memory object model is not read, field defaults are not materialized, and format migrations are not applied. The diff therefore reflects the actual persisted content and can show deleted items or items from other branches or historical commits. Unknown keys and fields in `props` are retained and shown with their raw values; property components and fields added in later versions can show additions and modifications without separate diff algorithms.

#### 6.2 Identity matching

- Each side first collects all object files into an item map keyed by `id`. Item identity is `id`, not the path, `class`, or `name`; renaming or moving a file, or replacing a class of the same name, does not change identity.
- An `id` present on both sides is compared; an item present on only one side is recorded as a whole-item addition or removal. Renaming a file without changing its content produces no item-level change, while the file list still shows the rename.
- When a file is not strict JSON, contains conflict markers, cannot be recognized as an object record, lacks `id`, repeats an `id` on the same side, or exceeds the semantic parse limit, that file falls back to a text diff. Fallback is per file; other files in the same diff still use item mode.
- `Objects/engine.json` and `data.json` do not use item identity matching and are compared directly by JSON path; they also fall back to text diffs when they cannot be parsed.

#### 6.3 Change categories

| Category | Content |
| --- | --- |
| Structure | Root membership in `roots`; changes to an item's `parent`; changes to sibling order in `children`; changes to `world`. |
| Whole items | An entire item is added or removed. When a subtree is added or removed, each item in the subtree counts separately. |
| Item fields | Changes to `name`, `class`, `transform`/`transform2D`, and `behavior`. |
| Properties | Addition or removal of property components; addition, removal, and modification of property fields inside existing components. |
| Project/engine data | The remaining fields of `data.json` and the data in `engine.json` other than root membership, such as pipes, property pipes, image/audio tools and links, and window and audio defaults. |

Classification rules:

- A parent change is recorded once; parent-child edges that change only because items were added or removed are not counted again as structure changes. Sibling order compares only items present on both sides that remain siblings, so relative-position changes caused by additions or removals are not counted separately as reordering.
- Adding a property component counts as one component change; its fields are not each counted as additions, and likewise for removal. Fields are still expanded inside the component, while field additions and removals inside existing components are counted separately.
- Each change belongs to exactly one most-specific category. For example, `roots` belongs to structure and is not counted again under project/engine data; `world` belongs to structure, and the item detail shows both the old and new value.
- All counts and filters use these categories and the change types (added, removed, modified, reordered).

#### 6.4 Comparison rules

- JSON object key order and whitespace do not affect results; arrays are compared in order. The order of `children` is structural information, and the order of `behavior` is item-field information.
- Numbers compare by numeric value, so `1` equals `1.0`; strings, booleans, and null compare by value; a missing field differs from a null field. No numeric tolerance is applied, and equivalent but different representations (for example, quaternions `q` and `-q`) are not normalized.
- Only persisted key values are compared; defaults are not materialized, version migrations are not applied, and numbers are not truncated to display precision. Property components are compared as objects; the order of component keys does not constitute a modification.
- Property fields are compared recursively by JSON path. Fields known to the schema use readable names; unknown fields show their raw path and value. Array elements are identified by zero-based indexes.
- Duplicate JSON keys are treated as invalid input and fall back to a text diff, avoiding silently dropping one of the values.

#### 6.5 View

- The top of the diff view provides a **Text / Items** switch; **Items** is enabled only when the current file qualifies and both sides parse successfully. The header summarizes changes, including added/removed/modified items, structure changes, added/removed/modified property components and property fields, and project/engine data changes.
- The left side shows affected items: items that still exist on the target side are arranged by the target hierarchy with the necessary parent context, while deleted items are arranged by the base hierarchy. Each row has an added, deleted, modified, or moved marker; unchanged items can be toggled on for full context.
- The right side shows the selected item's details. Structure changes give the old/new parent, old/new path, and old/new order; item fields give old/new values; each property component is grouped as added, removed, or modified. Added and removed items show their full content. Property components and fields appear as collapsible blocks, and modified entries show both values.
- Project/engine data has no item tree and is grouped by JSON path. `roots`, which overlaps with structure, is shown in the structure area.
- Items that still exist on the target side and are visible in the current project can be located from the diff page in the Objects panel and Inspector; deleted items and versions from historical commits show read-only details only. The initial version does not provide an "open historical inspector".
- Item diff pages are read-only and provide no buttons for applying fields, merging items, or modifying file content.

### 7. Coordination with editor state

- The panel may read status at any time. When the editor has unsaved content, the panel indicates that diffs come from disk; stage, unstage, commit, and amend are disabled until the project save completes.
- Operations that rewrite project files, check out another branch or commit, or begin merge/rebase/cherry-pick/revert/stash-apply additionally require that no build or code-generation task is reading project files and that no game test is running; those tasks are stopped first when needed. After an operation, the project is reloaded only when affected paths fall inside the project directory.
- Reloading uses one complete disk snapshot. On success it updates objects, the Inspector, and previews, clears the editor undo/redo history and save point, and preserves the current selection by `id` where possible. Partially parsed data must never be loaded into the editor.
- When project data files have unresolved conflicts, or validation fails after reload, partial data is not used as the current project: project editing, previews, builds, and runs are disabled while the Git Review panel, conflict view, and errors remain available until conflicts are resolved, the continue/abort finishes, or repairs are complete. When conflicts are in other files, project data can still load, be viewed, and be edited, but builds and runs remain disabled as long as any conflict is unresolved.
- While conflicts are unresolved, code generation, builds, and game-test starts are forbidden, so scripts, assets, or project data with conflict markers never enter the runtime. After all conflicts are resolved and the operation is continued or aborted, the project is parsed, validated, and loaded again before related entry points are restored.
- Git operations do not enter the editor's undo/redo history. After a branch switch, merge, rebase, stash pop, or similar operation reloads the project, the old undo stack must be invalidated so edit commands from the old project cannot be applied to new content.
- Git operations performed outside the editor are detected through file changes in the same way. If the editor has unsaved content, the user is prompted first and the reload is not performed silently; without unsaved content, the same reload and validation flow applies.
- Diff pages retain the snapshot from open time. When repository status refresh changes either side's content, the page is marked stale; a reload must update both sides and never mix an old base with a new target.
- While a write operation is executing, editor writes to project data are queued or blocked within the same mutual-exclusion scope, so Git reads one consistent snapshot for staging or committing.

### 8. Modules and interfaces

| Module | Responsibility |
| --- | --- |
| `GitRepository` | Locates the repository, reads status and refs, tracks in-progress Git operations, and queues and executes write operations. It does not depend on ImGui or directly modify the editor's project model. |
| Git command runner | Starts Git child processes with argument arrays and collects exit codes, standard output, and standard error. It does not build shell command lines, disables the pager, uses stable/machine-readable formats for read outputs, and preserves Git configuration semantics for writes. |
| `GitReviewPanel` | Repository bar, changes list, commit area, history area, and action menus. It reads state and submits operations only through the repository interface and never starts Git processes directly. |
| `GitDiffPanel` and merge view | Shows text, image, binary, and item diffs tabbed by file, and provides three-way conflict merging. They depend on the diff source and item-diff model and do not perform Git writes themselves. |
| `GitDiffSource` | Resolves working-tree, index, commit, and ref-range content into base/target sides, supplying both path names, binary detection, large-file limits, and staleness detection. |
| `ItemDiff` | Performs a pure semantic comparison of two project-data byte sequences and outputs the categories, counts, paths, and two-side values from §6.3, plus fallback reasons. It reuses the existing property schemas for readable field names but does not depend on Git, the file system, ImGui, or the editor's current objects. |
| Editor integration | Save barrier, background-task checks, project reload, selection and undo-stack handling, conflict-safe state, and the write mutual-exclusion scope during Git operations. |

`ItemDiff` does not take the current project objects as input, so it can compute the same item diff for any two commits, working tree, or index; identical input must produce a deterministic result. Item mode never changes files, the index, or HEAD.

### 9. Tests and acceptance

- Cover, with temporary repositories: a repository at the project root and in an ancestor directory, initializing without a repository, detached HEAD, a repository with no commits, a missing Git executable, and failed repository operations.
- Cover staging, unstaging, discarding, renaming, deleting, and untracked files; confirm discard affects only selected paths and repeated refreshes do not lose grouping.
- Cover commit, amend, empty messages, no staged content, hook failures, and signing failures; confirm that after failure the message and index state follow §4.
- Use a local bare repository as a remote to cover fetch/pull/push, upstream setup, pushing without an upstream, authentication failure, non-forced pushes, and explicit force-push confirmation.
- Cover branch switching and conflicts, continue, skip, and abort for merge/rebase/cherry-pick/revert/stash, plus choosing current, incoming, or both in the conflict view.
- Text diffs cover whitespace, renames, mode changes, binary files, images, and oversized files; files with conflict markers must not enter item mode.
- Item diffs cover: item addition/removal; parent changes, sibling reordering, root membership, and `world` changes; property-component addition/removal; field addition/removal/modification within existing components; changes to `name`, `class`, `transform`, `transform2D`, and `behavior`; arbitrary JSON path changes in `data.json` and `engine.json`.
- Edge inputs for item diffs cover different key order, `1` versus `1.0`, a missing field versus null, array reordering, unknown properties/fields, sample properties added later, file renames, invalid JSON, conflict markers, and duplicate `id`s. Invalid JSON, conflict markers, and duplicate `id`s must fall back to text diffs with a reason.
- Editor coordination covers: disabling write operations while unsaved; blocking project-rewriting operations during build, code generation, or game tests; invalidating undo after branch switches; external Git changes not overwriting unsaved content; and disabling project editing, previews, builds, and runs during conflicts and validation failures as specified in §7, then restoring them after recovery.

Automated tests focus on pure item-diff functions, project integration, and temporary-repository operations. Remote and UI flows that require real credentials, network access, or a graphical interface are checked manually against the verification checklist.

## Items

- [ ] Implement repository detection, initialization, status refresh, and background Git command execution.
- [ ] Implement change groups, file-level stage/unstage/discard, commit, and amend.
- [ ] Implement text, image, and binary diffs and the text three-way conflict merge view.
- [ ] Implement branches, commit history and comparison, remote synchronization, stash, and the merge/rebase/cherry-pick/revert flows.
- [ ] Implement the item-level diff model and view categorized as structure, whole items, item fields, property additions/removals, and property modifications.
- [ ] Integrate the save barrier, reload, undo-stack handling, conflict-safe state, and write mutual exclusion during Git operations.
- [ ] Add automated tests, verification-checklist entries, and user-manual documentation.
