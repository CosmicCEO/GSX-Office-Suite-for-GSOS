# GSX — interchange format for the GS/OS office suite (draft v0.1)

Status: concept draft. Nothing here has been implemented or tested. Items marked **[verify]** depend on Apple IIgs documentation I have not checked and must be confirmed before freezing the format.

## 1. Purpose and non-goals

GSX is the one native file format for three apps: **Word** (family 1), **Grid** (family 2), **Deck** (family 3). It is also the contract between those apps and the host-side bridge that converts to and from `.docx`, `.xlsx`, `.pptx`, RTF, ODT and CSV.

Goals:
1. **Cheap to read and write on a 65816**: little-endian, byte-aligned, no floating-point parsing, no text parsing, small variable-length integers, streaming-friendly.
2. **Lossless round trip of content we cannot edit.** Anything the IIgs app does not understand survives a trip through it unchanged.
3. **Honest degradation.** What the IIgs cannot show is preserved and reported, never silently dropped.
4. **Forward compatible.** New features arrive as new chunks and properties; old apps ignore or preserve them.

Non-goals: a compact on-disk form for every Office feature; charts, animations, equations, macros (these are preserved, not modeled); Unicode editing (text is Mac OS Roman).

## 2. Container

- All integers **little-endian**. Strings are **Mac OS Roman** bytes.
- Everything lives in the **data fork** only. Resource forks are lost when files pass through zip, 2MG or non-Apple hosts, so GSX never depends on one.
- GS/OS file type and auxtype identify the family. **[verify]** The AppleWorks GS family uses types $50 (word processing), $51 (spreadsheet) and a presentation/other type; auxtypes need registration with the community registry and must not collide with existing apps. The header's family field is authoritative either way.

```
file   := magic  chunk*  ENDS
magic  := 89 47 53 58 0D 0A 1A 0A          ; 0x89 'G' 'S' 'X' CR LF ^Z LF (PNG-style: detects text-mode corruption)
chunk  := tag[4]  sizeflags[4]  payload[size]
```

`sizeflags` is a u32: **bits 0–23 = payload size** (max 16 MiB − 1, matching the 65816's 24-bit address space), **bits 24–31 = chunk flags**:

| Flag | Bit | Meaning |
|---|---|---|
| ANCHORED | 24 | Payload begins with a `u32` anchor object id. If that object is deleted, the chunk is dropped. |
| VOLATILE | 25 | Drop the chunk on any edit to the document (caches). |
| GROUP | 26 | Payload is itself a sequence of chunks (nesting depth ≤ 8). |

**Tag case rule:** if the tag's first letter is **uppercase the chunk is critical**: a reader that does not understand it must refuse the file. A **lowercase first letter is ancillary**: unknown ones are skipped on read **and copied verbatim on write** (subject to ANCHORED/VOLATILE). Tags are 4 ASCII letters.

Ordering: `HEAD` first, `ENDS` last. Otherwise order within a group is significant only where stated.

## 3. Primitive types

| Name | Encoding |
|---|---|
| `u8 u16 u32`, `s16 s32` | Little-endian two's complement |
| `vu` | Unsigned varint: 7 bits per byte, low group first, high bit = continue; 1–5 bytes, decoder may reject > 32 bits |
| `pstr` | `u8 length` + bytes (Mac OS Roman), ≤ 255 |
| `lstr` | `vu length` + bytes |
| `oid` | `u32` object id, unique in the document, never reused, 0 = none |
| `len` | **Eighth-points** (1/576 inch) as `s16`/`u16`. A US Letter page is 4896 × 6336. Range ±56 inches fits `s16`. |
| `col` | Index into the document palette `COLR` (u8) |
| `f64` | IEEE-754 binary64 little-endian **[verify]** matches SANE's in-memory double on the 65816 so a load needs no byte swap |

## 4. Required and common chunks (all families)

### `HEAD` (critical, first)
```
u8   major        ; incompatible changes; reader refuses if > supported
u8   minor        ; additive changes
u16  family       ; 1 Word, 2 Grid, 3 Deck
u32  features     ; bitmap of features the file USES; reader refuses if it lacks a bit it needs
u32  flags        ; bit0 = has foreign anchors, bit1 = has unicode markers
                  ; bits 8-15 (Grid): number of the calculation rules whose results are stored and current;
                  ; 0 = unknown, the reader recalculates, as it does for a number it does not have. A writer
                  ; that changes cells without recalculating must write 0.
```

Feature bits (v0.1): 0 tables, 1 footnotes, 2 fields, 3 headers/footers, 4 lists, 5 images, 6 formulas, 7 merged cells, 8 transitions, 9 speaker notes, 10 masters.

### `COLR` (critical if any `col` is used)
Document palette: `u8 count` (≤ 32), then `count × u16` in **IIgs $0RGB** form (4 bits per channel). The bridge quantizes RGB888 to 4 bits per channel and builds the palette; the app maps entries to the current SHR palette at display time.

### `FONT` (critical if fonts are referenced)
Font table: `u8 count`, then per font: `pstr family`, `u8 substitutes` followed by that many `pstr` fallbacks. Fonts are referenced by name, never by number, because font ids differ per installation. Resolve names against the Font Manager's installed families at load time and pick the nearest installed size for each request.

### `STYL` (critical if styles exist)
```
u8 count
repeat count:
  u8   styleId        ; 0 = default, 1..254 user, 255 reserved
  u8   kind           ; 0 paragraph, 1 character, 2 table, 3 cell
  u8   basedOn        ; styleId or 255
  u8   nextStyle      ; paragraph only; styleId or 255
  pstr name
  lstr props          ; TLV list, see §4.1
```

**4.1 Property lists (TLV).** `u8 propId, vu length, value[length]` repeated. Unknown ids are skipped and preserved when the list is rewritten as-is. Initial ids:

| Id | Name | Value |
|---|---|---|
| 1 | font | `u8` index into FONT |
| 2 | size | `u16` eighth-points |
| 3 | face | `u8` bits equal to the QuickDraw II text-face bits: bold 1, italic 2, underline 4, outline 8, shadow 16 **[verify]**; strikethrough 32, superscript 64, subscript 128 (not QuickDraw bits) |
| 4 | color | `col` (`u8` index into COLR) |
| 5 | background | `col` |
| 10 | align | `u8` 0 left, 1 center, 2 right, 3 justify |
| 11 | indent-left, 12 indent-right, 13 indent-first | `s16` len |
| 14 | space-before, 15 space-after | `u16` len |
| 16 | line-spacing | `u16`, percent (100 = single) |
| 17 | tabs | `u8 n`, then `n × {s16 pos, u8 kind}` (kind: 0 left, 1 center, 2 right, 3 decimal) |
| 18 | keep-with-next, 19 page-break-before | `u8` bool |
| 20 | list | `u8 kind` (0 none, 1 bullet, 2 decimal, 3 lower-alpha, 4 upper-alpha, 5 lower-roman, 6 upper-roman), `u8 level` |
| 30 | border | `u8 sides`, `u8 width`, `col` |
| 32 | shading | `col` |

### `meta` (ancillary)
`pstr title`, `pstr author`, `u32 created`, `u32 modified` (GS/OS date-time-compatible or Unix-seconds, to be fixed in v0.2), plus a 16-byte document UUID.

### `IMAG` (critical if used)
```
oid  id
u8   kind        ; 1 = native bitmap, 2 = foreign original (not displayable, preserved only)
-- kind 1:
u16  width, height (pixels)
u8   mode        ; 0 = 320x200, 4-bit, 16 colors; 1 = 640x200, 2-bit dithered 4-color
u16  palette[16] ; $0RGB, SHR palette entries
u8   packed      ; 0 raw, 1 PackBytes-compatible RLE **[verify]** the Miscellaneous Tools UnPackBytes call
data[]           ; rows, top to bottom
-- kind 2:
pstr mime        ; e.g. "image/png"
data[]
```
A picture normally appears twice: a **kind 1 preview** the IIgs displays and a **kind 2 original** the bridge restores on export. By default originals stay in the host's sidecar store (see §7) and only previews travel in the file. This keeps files small.

### `ENDS` (critical, last)
Empty payload. Everything after is ignored.

## 5. Word family (`family = 1`)

### 5.1 Story model
A document is a set of **stories**: the body, each table cell, each footnote, each header and footer. A story is a GROUP chunk `STRY`:

```
STRY  (GROUP, payload:)
  SHDR   oid, u8 role   ; role: 0 body, 1 cell, 2 footnote, 3 header, 4 footer
  TEXT   bytes          ; Mac OS Roman; paragraph break = 0x0D
  PARS   paragraph table
  RUNS   character-format runs
  MRKS   marker table
  pADT?  (ancillary) anything else is preserved
```

**Text byte conventions:** 0x0D paragraph end, 0x09 tab, 0x0B forced line break, 0x0C page break, 0x1F optional hyphen. **Marker bytes** (side-table driven, see below): 0x01 foreign character, 0x1C object (table or image), 0x1D footnote reference, 0x1E field.

**`PARS`:** one record per paragraph, in order: `vu byteLength` (text bytes, including the 0x0D), `u8 styleId`, `vu propLen`, `props[propLen]` (TLV direct overrides, §4.1).

**`RUNS`:** covers the whole text: records `vu byteLength`, `u8 charStyleId` (0 = none), `vu propLen`, `props` (direct character overrides). Adjacent runs with equal formatting must be merged by the writer.

**`MRKS`:** the *i*-th marker byte in the story's TEXT corresponds to the *i*-th record. Order-based mapping keeps the file compact and means no offsets to patch on edit; the app keeps its marker list in step with the text.

| Marker | Record |
|---|---|
| 0x01 foreign char | `lstr utf8` (the real character; display a placeholder box) |
| 0x1C object | `oid` of a `TABL` or `IMAG` |
| 0x1D footnote | `oid` of the footnote's story |
| 0x1E field | `u8 type` (1 page number, 2 page count, 3 date, 4 title), `u8 format`, `vu argLen`, `args` |

A table or standalone image occupies **its own paragraph** containing a single 0x1C marker. Inline images are allowed and treated like one wide character. Floating images and text wrap are **out of scope**: the bridge converts them to inline or to a preserved anchored blob.

### 5.2 Tables: `TABL` (GROUP)
```
THDR  oid, u8 styleId, u8 flags (bit0 header row repeats), vu cols, vu rows
COLW  cols × u16 len
ROWS  per row: u8 flags (bit0 header), u16 minHeight len (0 = auto), then per cell:
        oid cellStory,   ; a STRY with role 1
        vu colSpan, vu rowSpan, u8 flags (bit0 = covered by a merge), vlen cellPropLen, cellProps
```
Cell properties are TLV: borders, shading (`col`), vertical alignment, margins.

### 5.3 Section: `SECT`
`len pageWidth, pageHeight, marginTop, marginBottom, marginLeft, marginRight`, `u8 columns`, `len columnGap`, `oid headerStory`, `oid footerStory`, `u8 flags` (bit0 different first page). One `SECT` per document in v0.1; multi-section documents are flattened by the bridge, with the original structure preserved as an anchored foreign blob.

Since 0.7.2 the Write `SECT` encoding ends with `u8 pageBorder` (0 none, 1 single, 2 double, 3 thick, 4 shadow); a shorter section has no border. As implemented (this differs from the table in 4.1), paragraph property `list` (20) is `u8 kind, u8 level`, kind 1 bullet, 2 number (1. a. i. by level), 3 outline (1. 1.1. 1.1.1.). Property `tabs` (17) is three bytes a stop: `u16 position` in eighth-points from the start of the line's text, `u8 kind` (0 left, 1 center, 2 right, 3 decimal).

## 6. Grid family (`family = 2`)

```
GRID (GROUP)
  SSTR   shared strings: vu count, then count × (u8 enc, lstr); enc 0 = Mac OS Roman, 1 = UTF-8 (used when the text has characters outside Mac OS Roman)
  NFMT   number formats: vu count, then count × lstr (spreadsheet-style format code, e.g. "#,##0.00")
  XFMT   cell formats: vu count, then per format: u8 fontIdx, vu sizeEighthPts, u8 face, col fg, col bg,
         u8 hAlign, u8 vAlign, vu numFmtIdx, u8 borders (4 × 2-bit weights)
                hAlign: 0 general (numbers right, text left), 1 left, 2 centre, 3 right
  SHET   (GROUP, one per sheet)
         SHDR  oid, pstr name, vu usedRows, vu usedCols
         COLS  run-length column widths: vu runs, then runs × {vu count, u16 width}
         ROWS  run-length row heights: same layout
         CELL  sparse rows (below)
         MERG  vu n, then n × {vu r1, vu c1, vu r2, vu c2}
         FRZN  vu rows, vu cols (freeze panes)
         SORT  last sort key, optional
         tabl  vu n, then n x {pstr name, vu r1, vu c1, vu r2, vu c2, u8 flags, u8 style}   ; flags: 1 header row, 2 total row (r2), 4 banded rows, 8 first column, 16 last column, 32 banded columns
         dval  vu n, then n x {vu r1, vu c1, vu r2, vu c2, pstr rule}   ; rule "whole 1..10 ? prompt ! message"; types whole decimal list date time length custom
         cfmt  highlight rules (0.7.2): vu n, then n x {vu r1, vu c1, vu r2, vu c2, u8 op, u8 fg, u8 bg, pstr a, pstr b}   ; op: 0 greater than a, 1 less than a, 2 between a and b, 3 equals a, 4 text contains a; fg, bg palette index, 0 = unchanged; a later rule wins; n <= 128, a and b <= 31 bytes
         filt  column filters (0.7.2): same record; r1..r2 is the filtered list, c1 = c2 the column, fg 1 = the list has no heading row, bg unused; op as above or 5 = hide this shown text. Hidden rows are also marked in ROWS. Both chunks are ancillary: older readers keep them unchanged
         hdft  pstr header, pstr footer   ; each "left|center|right"
  name   (in GRID) defined names: vu n, then n x {pstr name, u8 sheet, vu r1, vu c1, vu r2, vu c2}
```

Column widths and row heights: bit 15 (0x8000) marks a hidden column or row; the other bits keep its size. Cell format `vAlign` bit 7 (0x80) means wrap text.

**`CELL`:** one record per **non-empty** row: `vu rowIndex`, `vu cellCount`, then per cell: `vu colDelta` (from the previous cell in the row, starting at −1), `vu xfmtIdx`, `u8 type`, and a payload.

| Type | Payload |
|---|---|
| 0 styled blank | none |
| 1 number | `f64` |
| 2 string | `vu sstrIdx` |
| 3 boolean | `u8` |
| 4 error | `u8` (0 #DIV/0!, 1 #N/A, 2 #NAME?, 3 #NULL!, 4 #NUM!, 5 #REF!, 6 #VALUE!) |
| 5 formula | `vu tokenLen`, tokens, cached value (a type 1–4 record without styling) |

**Formula tokens (RPN, stack-based):** `0x01 f64`, `0x02 vu sstrIdx`, `0x03 {u16 col, u16 row, u8 absFlags}` (cell ref), `0x04 {ref, ref}` (range), `0x05 {u16 funcId, u8 argc}`, `0x06 {pstr name, u8 argc}` (function by name, **evaluates to #NAME?** but round-trips), `0x0B pstr` (a defined or table name; unknown names evaluate to #NAME?; added in 0.7, older readers cannot evaluate or show formulas that use it), operators `0x10..0x1F` (+ − × ÷ ^ & comparison…, unary −, %). Function ids come from a published registry; v0.1 supports a core set (arithmetic, SUM/AVERAGE/MIN/MAX/COUNT, IF/AND/OR/NOT, ROUND family, text basics, simple lookup; no date functions in v0.1; number formats do cover date and time codes, shown from the Excel 1900 serial system, display only). Cross-sheet refs add a `u8 sheetIdx` token prefix. Tables-as-ranges and structured references are flattened to plain ranges by the bridge.

Cached values are always present so a file opens instantly and a bridge can show results without recomputing.

## 7. Deck family (`family = 3`)

```
DECK (GROUP)
  DHDR   len slideWidth, len slideHeight
  MAST   (GROUP) one or more masters: oid, col background, boxes (as BOXS records)
  LAYT   (GROUP) layouts: oid, oid master, placeholder list:
         per placeholder: u8 role (1 title, 2 body, 3 subtitle, 4 footer, 5 slide-number, 6 image),
         len x, y, w, h, oid defaultStyleStory
  SLID   (GROUP, repeated, in presentation order)
         SHDR  oid, oid layout
         BOXS  box records
         NOTE  oid of a speaker-notes story
         TRAN  transition
```

**Box record:** `oid`, `u8 kind` (1 text, 2 image, 3 rectangle, 4 rounded rectangle, 5 ellipse, 6 line, 7 table), `len x, y, w, h`, `col fill` (255 = none), `col line`, `u8 lineWidth`, `u8 role` (placeholder role or 0), `oid story|image`. Text lives in a normal `STRY` so the Word text engine edits it. A table (kind 7, since 0.5) is a story: each paragraph is a row and tabs separate its cells; readers before 0.5 reject a deck that has one. Shapes beyond these are **flattened to a preview `IMAG` and a preserved original**.

**`TRAN`:** `u8 kind`, `u16 durationMs`, `u8 advance` (0 on click, 1 after delay), `u16 delayMs`, `u8 dir`. Kinds in v0.1 are the ones that suit SHR and a 2.8 MHz blitter: 0 none, 1 cut, 2 fade/dissolve, 3 wipe, 4 push, 5 cover, 6 uncover, 7 split, 8 blinds. `dir` is the direction of movement: 0 left, 1 right, 2 up, 3 down. The bridge maps unsupported kinds to the nearest one and records the original in an anchored foreign chunk. **Animations are not modeled; they are preserved only.**

## 8. Preserve-unknown and round-trip

Three layers cooperate.

**(a) Ancillary chunks.** Any unknown lowercase-first-letter chunk is skipped on read and re-emitted on write (§2). If it has the ANCHORED flag and its anchor object is deleted, it is dropped.

**(b) Anchored foreign blobs: `xANC`.**
```
xANC (ANCHORED): oid anchor, u8 format (1 docx, 2 xlsx, 3 pptx, 4 odf, 5 rtf), pstr partKind, data[]
```
Holds the foreign fragment for one object (a chart, a text-wrap setting, a comment, an animation). The app never reads it; it only keeps it attached to its object.

**(c) Source map and sidecar: `xSRC` and `xMAP`.** For large originals, GSX stores identity, not content:
```
xSRC: 16-byte UUID, u8 format, u32 size, 32-byte SHA-256 of the original file
xMAP: vu n, then n × { oid, pstr locator }   ; locator names the foreign node (e.g. "word/document.xml#p[12]")
```
The bridge keeps the original package in a **sidecar store** keyed by UUID (a folder beside the file, or the bridge's own store). Both are ancillary, so apps preserve them untouched.

**Per-object `MOD` flag.** Every object record that has an `oid` also has a `u8 objFlags`: bit0 **MOD** (edited since import), bit1 **NEW** (created on the IIgs). Where a chunk layout above shows no flags byte, v0.2 will add it to the record header; the semantics are fixed now: apps set MOD on any edit, never clear it.

**Export back to a modern format (bridge):**
1. Read GSX, look up UUID in the sidecar store.
2. For each object: **not MOD** and found in `xMAP` → copy the original foreign fragment unchanged; **MOD** → regenerate from the GSX object, keeping foreign properties the IIgs doesn't model; **NEW** → generate fresh; **in xMAP but missing from GSX** → delete.
3. Structure and order come from GSX.
4. If the sidecar is missing, fall back to embedded `xANC` blobs and generate the rest, with a loss report.

**Loss report: `xRPT`** (ancillary, VOLATILE-free). A list of `{severity, category u8, pstr message}` the app can show on open: for example "Chart on slide 4 kept but not shown", "Theme font mapped to Times", "Tracked changes accepted". Categories in v0.1: 1 font substitution, 2 color quantized, 3 layout flattened (floating to inline), 4 object preserved not shown (chart, SmartArt, equation, shape), 5 review content (comments, tracked changes), 6 right-to-left or complex-script text kept but not displayed correctly, 7 media or sound dropped to sidecar, 8 unknown spreadsheet function or formula form kept by name, 9 animation or transition effect mapped to the nearest supported kind.

## 9. What the bridge maps, and how it degrades

| Modern feature | In GSX | On the IIgs | On export |
|---|---|---|---|
| Fonts (any) | Name + fallbacks | Nearest installed bitmap font and size | Original name restored |
| Theme colors, RGB | Palette entry (RGB444) | Nearest of the SHR palette | Original color restored if not MOD |
| Styles | `STYL` | Full | Full |
| Tables, merges | `TABL`, `MERG` | Full | Full |
| Footnotes, page-number fields | Markers | Full | Full |
| Images | `IMAG` preview + original (sidecar) | Dithered preview | Original restored |
| Floating images and text wrap | Inline, original in `xANC` | Inline | Original restored |
| Charts, SmartArt, equations | Placeholder box + `xANC` | Placeholder | Restored byte-for-byte |
| Comments, tracked changes | `xANC` or accepted, with `xRPT` | Hidden / accepted | Restored or reported |
| Macros, embedded objects | Sidecar | Not available | Restored |
| Animations and transition sounds | `xANC` | Not available (transition kind mapped to nearest) | Restored |
| Right-to-left and complex-script text | Text bytes kept, direction recorded as a property | Not laid out correctly | Restored |
| Python cells, dynamic-array and LET/LAMBDA formulas | Token 0x06 by name, cached value | Shows cached value | Original restored |
| Non-Roman characters | 0x01 marker + UTF-8 | Placeholder box | Restored |
| Spreadsheet functions beyond the core set | Token 0x06 by name, cached value | Shows cached value, recalculation gives #NAME? | Original formula restored |

**Bridge stability note.** The bridge is built against a pinned revision of the shared craft-libs crates and keeps its mapping layer thin and fixture-driven, because upstream models keep growing (tracked table edits, anchored-object sizing, right-to-left text, PivotTable details). New upstream feature kinds should land as new loss-report categories and anchored blobs, never as new required chunks.

## 10. Size and robustness rules

- A single chunk payload is ≤ 16 MiB. Apps should hold documents as many small handles, not one block; a story's `TEXT`, `PARS` and `RUNS` are independent and can be paged.
- Readers must bounds-check every length, cap recursion at depth 8, cap counts (styles ≤ 254, fonts ≤ 255, palette ≤ 32, sheet dimensions ≤ 65,535 × 255), and stop on malformed input rather than crash. The host side should fuzz the reader against the Rust and C implementations in parallel.
- Writers emit chunks in the order shown and merge adjacent equal runs.
- Optional integrity: an ancillary `xCRC` chunk with a CRC-32 of everything before it. Skip on the IIgs unless the user asks for verification.

## 11. Versioning

- **Major** changes break readers (refuse). **Minor** changes are additive (new chunks, new TLV ids, new feature bits). Apps must tolerate higher minors.
- Property ids and function ids are append-only; never reuse.

## 12. Worked example: a one-paragraph Word document, "Hi"

```
89 47 53 58 0D 0A 1A 0A                      magic
48 45 41 44  0C 00 00 00                     HEAD, 12 bytes
   00 01  01 00  00 00 00 00  00 00 00 00      v0.1, family 1, no features, no flags
53 54 52 59  18 00 00 04                     STRY, size 24, flags GROUP (0x04 at bit 26)
   53 48 44 52  05 00 00 00  01 00 00 00 00        SHDR oid 1, role 0 (body)
   54 45 58 54  03 00 00 00  48 69 0D               TEXT "Hi\r"
45 4E 44 53  00 00 00 00                     ENDS
```
A minimal reader loads this with no `PARS` or `RUNS` (default style, one run); `SHDR` is required. Real files add `PARS`, `RUNS` and `SECT`. (This byte sequence is checked by `tests/test_word.c`.)

## 13. Open questions

1. **File type and auxtype allocation** for the three families. **[verify]** against the GS/OS File Type Notes and the community registry.
2. **Date encoding** in `meta`.
3. **SANE double compatibility** (§3 `f64`) and the cost of conversion to SANE extended for calculation.
4. **PackBytes availability** as the image codec, and whether image data should use plain RLE instead.
5. **Per-object flag placement:** v0.2 should put `objFlags` in each record header.
6. **Size budget of previews vs originals** and where the sidecar store lives so it survives copying the document to another disk.
7. **Marker order vs offsets:** order-based markers are compact but fragile if an editor loses sync; consider a checksum of the marker count per story.
8. **Distribution image:** volume size and format (ProDOS 32 MB vs HFS), the file types and auxtypes shown in the Finder, and System 6.x redistribution rights.
9. **Number format subset** the IIgs engine supports, and the fallback rule for unsupported codes.

## 14. Implementation notes (host core, MVP)

- Ancillary chunks are preserved at the top level and inside `STRY`, `TABL`, `SHET` and `SLID` only. Unknown ancillary chunks elsewhere are dropped on load.
- `GM_OBJECT` marker payload (Word) is the 4-byte table oid, stored without a length prefix.
- Deck chunks as implemented: `DHDR` (u16 w, u16 h, eighth-points), `MAST` group of `MSTR` (oid, bg, boxes), `LAYT` group of `LYUT` (oid, master, placeholders), `SLID` groups of `SHDR` / `BOXS` / `NOTE` / `TRAN`. A box record is `oid u32, kind u8, x s16, y s16, w u16, h u16, fill u8, line u8, lineWidth u8, role u8, ref u32`; `BOXS` is `u16 count` plus records.
- File types for GSX files on disk are not allocated; the sample volume uses `$F1/$F2/$F3` (aux 1/2/3) as placeholders.
