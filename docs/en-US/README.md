# EngineG Documentation

The English (United States) documentation is kept in sync with the
[Simplified Chinese documentation](../zh-CN/README.md). Both language sets use
the same directory layout, file names, and section structure.

## Design documents

- [Development Plan](design/plan.md)
- [Project Structure Design](design/details/project-structure.md)
- [Project Properties and Engine Composition](design/details/project-properties.md)
- [Properties and Items](design/details/properties.md)
- [Editor Design](design/details/editor.md)
- [Editor Functional Design](design/details/editor-function.md)
- [Editor UI](design/details/editor-ui.md)
- [Editor Localization (Strings)](design/details/editor-localization.md)
- [Git Review Panel](design/details/git-review.md)
- [Game Project External Packages](design/details/external-packages.md)
- [Project Browser Preview and Open](design/details/project-browser.md)
- [Code Generation Specification](design/details/codegen-spec.md)
- [Script Design](design/details/script.md)
- [Skeletal Animation System Design (Engine Side)](design/details/skeletal-animation.md)
- [Audio System Design](design/details/audio.md)
- [Audio/Video Export Design](design/details/audio-video-export.md)
- [Skybox and Camera Background Design](design/details/skybox.md)

Detailed descriptions of the functions in the plan live in `design/details/` and
are reachable from the [Development Plan](design/plan.md).

## User documentation

- [Editor User Manual](help/use/editor-manual.md)
- [Scripting Guide](help/use/scripting/scripting.md)
- [Prefabs and dynamic_children](help/use/scripting/prefab.md)
- [Mouse and keyboard input](help/use/scripting/input.md)

## Developer documentation

- [Developer Documentation](help/develop/README.md)
- [Engine Code Documentation](help/develop/src/engine/README.md)
- [Editor Code Documentation](help/develop/src/editor/README.md)

## Conventions

- Design documents live in `design/` and `design/details/` and keep overviews,
  design details, and functions; implementation code lives in source files.
- Every entry in a Features section must be a link to an external document;
  features that cannot be linked go under Items, design details go under Design
  Details, and summary-only content goes under Overview.
- Design Details may contain design explanations, Mermaid diagrams, tables,
  JSON/data structures, and algorithm summaries; source files are the truth for
  implementation code.
- Items use positive, actionable wording for the work to do; avoid
  incomplete-status phrasing such as “not yet done” or “still needs work.”
- User documentation lives in `help/use/`; the editor manual chapter pages are
  grouped into one-level category folders under `help/use/`, each entered
  through its `README.md` start page, and the scripting guide lives in the
  scripting category folder. `help/use/editor-manual.md` is the manual's
  category entry page. Developer documentation lives in `help/develop/`, covers
  `src/editor` and `src/engine`, and is organized by source folder, file pair,
  and header type.
- Developer documentation contains folder/file/class overviews, source comments,
  and usage examples; overviews use the page language, while source comments and
  examples keep their original text.
- Every document has a Simplified Chinese and an English (United States) version
  with the same base file name. The language is identified by the `en-US/` or
  `zh-CN/` folder.
- Links point to documents in the same language. Each document has a language
  switch in its header.
- File names describe the document topic, avoid wording that signals unfinished
  or finished status, and do not contain `design`.
- All files are Markdown in UTF-8 without BOM.
