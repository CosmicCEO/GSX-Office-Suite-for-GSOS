# gsx-craft: GSX host bridge on the Craft libraries

Reads and writes `.docx`, `.xlsx` and `.pptx` with the shared crates of [craft-libs](https://github.com/storytold/craft-libs)
(`craft-docx`, `craft-wordmodel`, `craft-xlsx`, `craft-pptx`) and exchanges the **gsxt** text form (`docs/gsxt.md`).
`build/gsxconv` turns gsxt into GSX and back, so all GSX bytes still come from the tested C core.

```
gsx-craft docx2gsxt|xlsx2gsxt|pptx2gsxt  in.(docx|xlsx|pptx)  [out.gsxt]     # Office file -> gsxt (+ LOSS lines)
gsx-craft gsxt2docx|gsxt2xlsx|gsxt2pptx  in.gsxt  out.(docx|xlsx|pptx)       # gsxt -> Office file
```

Use it through the normal bridge: `python3 bridge/gsxbridge.py --craft to-gsx in.docx out.gsx` (or `GSX_ENGINE=craft`).

## Build

craft-libs must sit next to this repository (`../craft-libs`, revision in `CRAFT_LIBS_REV`):

```
git clone https://github.com/storytold/craft-libs ../craft-libs && git -C ../craft-libs checkout $(cat CRAFT_LIBS_REV)
cd bridge-rs && cargo build --release
```

## What is mapped

| Family | Read | Write |
|---|---|---|
| Word | Title, Heading 1/2, Normal; centre alignment; bold/italic/underline; simple tables; soft breaks | same; tables get single borders ("TableGrid") |
| Grid | values, formulas (+ cached result), number formats, merges, column widths, several sheets | same; built-in format ids are reused, others become custom formats |
| Deck | title, subtitle, body, notes, transition kind and direction (wipe/push/cover/uncover: 0 left, 1 right, 2 up, 3 down) | placeholders with explicit boxes and sizes on a plain master; transitions through `mc:AlternateContent` |

Everything else is counted in `LOSS` lines (shown in the bridge's loss report). Reading a deck always reports `master/theme`
because the GSX deck has one built-in look.

## Tests

`python3 tests/test_craft_bridge.py` (needs the built binary; skipped otherwise): for the three sample documents the Python and Rust bridges read the
same file the same way, and a file *written by craft* reads back to the original gsxt through both readers. Written files were also opened with
python-docx, openpyxl, python-pptx and LibreOffice (PDF conversion) while developing.
