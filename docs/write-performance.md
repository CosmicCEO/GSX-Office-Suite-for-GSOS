# GSX-Write performance on large documents

2026-12-24. Emulator only (CiderGS, 2.8 MHz, ROM 03, System 6.0.1), not real hardware. Document: the `PLAN` sample (39 KB file, about 14,000 characters, 12 tables). One run each, timed with tick counters inside the app.

## Summary

The worst delays were not text handling. They were a few loops whose cost grows with the square of the document's size or with the whole document when only the screen matters. Four small fixes are on branch `perf/write-click` (not merged):

| Action | Before | After |
|---|---|---|
| Click in text | 20 s | 0.13 s |
| Select All | 18 s | 0.4 s |
| Bold on the whole document | about 98 s | about 30 s |
| Open the document | about 94 s | about 50 s |

Host tests and device suites report 0 failed, screen checks pass, and a click into a table cell was checked on screen. Typing, Return, repaint and launch on the small sample are unchanged or 0.02 s faster.

Shift-click uses the same hit test as a click. It was not timed separately.

## Causes found

| Cause | Where | Cost | Fix on the branch |
|---|---|---|---|
| Every click tested every cell of every table, and each test searched all the lines for the table | `CellHit`, `platform/gsxview.c` | 20 s per click | Test only the table row under the pointer |
| Highlighting a selection measured every selected character, including those off screen | `InvertCaret`, `platform/gsxview.c` | 18 s per draw of a full selection | Measure only lines in the window |
| Each table cell's text was found by searching all text blocks from the start | `gx_common_find_story`, `core/gsx_common.c` | part of open and of every layout | Look just after the last answer first |
| Loading compared every text block with every other | `gx_wdoc_load`, `core/gsx_word.c` | 20 s of open (with the cell lookups) | Skip when the numbers rise, as files are written |
| Loading searched the paragraph list once for every paragraph end | `gx_story_check`, `core/gsx_story.c` | part of open | Count the paragraph ends |
| Layout found the font family by name for every character | `Measure`, `platform/gsxview.c` | 7 s of each layout | Keep the width table of the last look |

The memory allocator was measured and ruled out (0.8 ms a block, flat up to 1,500 blocks).

## Why our tests missed it

`tools/measure.py` uses the small sample and never clicks in text. Add three cases on `PLAN`: open, click, Select All. Without them this can return unnoticed.

## What is still slow

| Action | Now | Main cost |
|---|---|---|
| Open | about 50 s | 30 s layout, 18 s load |
| Bold, alignment or style change | about 30 s | the whole document is laid out again |
| Undo in a document with several sections | about 43 s (issue #6) | the same |

## Recommended next steps

Times in this table are estimates, not measurements.

| Order | Work | Expected gain | Size and risk |
|---|---|---|---|
| 1 | After a formatting change, lay out only the changed paragraphs (`gx_layout_splice`, added for undo) | one-paragraph changes from 30 s to 1–2 s | Small to medium. Tests can compare with a full layout |
| 2 | Pass the width table to the layout loop for plain text, instead of a function call and checks per character | layout perhaps a third to a half faster | Medium |
| 3 | Keep table row heights, and recompute only the changed cell's row | up to 10 s off each full layout | Medium |
| 4 | Load without copying the file into a tree first | part of the 18 s load | Medium |
| 5 | Lay out the visible part first and the rest while idle | open in a few seconds | Large. Page count, scroll size and "go to" must cope with an unfinished layout |

Not recommended now: a new text store (gap buffer or piece table). Typing takes 0.25 s, so inserting text is not the bottleneck.

## What the research says

The general methods match the findings. Nothing specific to IIgs word processors turned up.

- Redisplay only what changed and is visible, and do not spend more computing the saving than it saves: [Finseth, *The Craft of Text Editing*, chapter 7](https://web.mit.edu/~yandros/doc/craft-text-editing/Chapter-7.html).
- Do the visible part first and the rest later: the line wrapper in [xi-editor](https://docs.rs/xi-core-lib/0.3.0/src/xi_core_lib/linewrap.rs.html).
- Cache line breaks per paragraph and redo only changed ones: [ftui-text](https://docs.rs/ftui-text/0.2.1/ftui_text/incremental_break).
- Text store choice (gap buffer, piece table) depends on the editing pattern: [Crowley, *Data Structures for Text Sequences*](https://cs.unm.edu/~crowley/papers/sds.pdf).

## Not checked

Real hardware. Memory use. Right-click in a table. Selecting across tables with the mouse. Slides and Grids for the same patterns (`gx_common_find_story` is shared, so both gain from that fix).
