# GSX Office Suite for GS/OS

Concept project: a native office suite for the Apple IIgs (65816, GS/OS) built on a modern, testable foundation.

## Scope (locked)

- **In:** Word processor, Spreadsheet, Slides (transitions only).
- **Out:** draw/art, page layout, telecom, database, OpenType/outline fonts, charts, slide animations.
- **Platform:** native GS/OS (System 6.x), stock Toolbox and bitmap fonts, no OS modifications.

## Architecture

- Portable C core (document model, text engine, calc engine, undo, command table, display list), testable on a modern host.
- Thin Toolbox UI layer (QuickDraw II, Window/Menu/Control Managers, Print Manager).
- One compact interchange format, **GSX**, with a preserve-unknown rule for content the IIgs cannot edit.
- Host-side bridge that maps `.docx`, `.xlsx`, `.pptx`, RTF, ODT and CSV to and from GSX.

## Documents

- [GSX interchange format, draft v0.1](docs/gsx-interchange-spec.md): concept draft, not implemented or tested; items marked **[verify]** need checking against IIgs documentation.

## Status

Concept and design only.
