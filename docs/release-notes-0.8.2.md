# GSX Office 0.8.2

A speed and reliability release. Pre-release. Tested in an emulator only (CiderGS, ROM 03, System 6.0.1,
2.8 MHz), not on real hardware. All documents used for timing are fictional.

## Screenshots

Taken on 0.8.1; 0.8.2 does not change the look. The sample company is fictional.

![GSX-Write](https://raw.githubusercontent.com/CosmicCEO/GSX-Office-Suite-for-GSOS/v0.8.2/docs/screenshots/write.png)
![GSX-Grids](https://raw.githubusercontent.com/CosmicCEO/GSX-Office-Suite-for-GSOS/v0.8.2/docs/screenshots/grids.png)
![GSX-Slides](https://raw.githubusercontent.com/CosmicCEO/GSX-Office-Suite-for-GSOS/v0.8.2/docs/screenshots/slides.png)

## Speed

Seconds on large samples (Write 39 KB, Grids 3 sheets and 2,562 cells, Slides 40 slides). "Limit" is the
[1.0 speed gate](feature-plan.md#speed-gate-10). Those marked * are still over it: 15 of 36.

| GSX-Write | Limit | 0.8.1 | 0.8.2 |
|---|---|---|---|
| Open | 10 | 50.0 | 11.9 * |
| Bold one word | 2 | 33.7 | 0.87 |
| Bold in a table cell | 2 | 30.8 | 0.38 |
| Bold all | 2 | 34.8 | 3.5 * |
| Undo bold all | 2 | 8.0 | 4.8 * |
| Undo | 2 | 4.5 | 2.5 * |
| Return | 2 | 2.7 | 2.2 * |
| Key | 0.5 | 0.60 | 0.40 |
| Key in a table cell | 0.5 | 1.55 | 0.27 |
| Click in a table cell | 0.5 | 0.92 | 0.82 * |
| Click | 0.5 | about 0.6 | 0.60 * |
| Page scroll | 1 | 1.35 | 0.67 |
| Select All | 0.5 | 1.13 | 0.50 |

Click is measured ignoring the blinking pointer; the gate's own figure (3.9) counts it.

| GSX-Grids | Limit | 0.8.1 | 0.8.2 |
|---|---|---|---|
| Open | 10 | 85.1 | 17.0 * |
| Bold | 2 | 86.1 | 0.60 |
| Undo bold | 2 | 101.8 | 0.60 |
| Insert a row | 2 | 156.6 | 5.6 * |
| Page scroll | 1 | 10.1 | 3.0 * |
| Scroll one step | 1 | 2.4 | 1.0 |
| Return | 2 | 3.9 | 2.03 * |

| GSX-Slides | Limit | 0.8.1 | 0.8.2 |
|---|---|---|---|
| Open | 10 | 16.6 | 6.8 |
| New slide | 2 | 9.1 | 0.95 |
| Undo new slide | 2 | 24.5 | 1.7 |
| First key in a box | 0.5 | 10.1 | 0.57 * |
| Next key | 0.5 | 2.4 | 0.48 |
| Return | 2 | 2.7 | 0.62 |
| Select All | 0.5 | 3.2 | 0.43 |
| Click a slide | 0.5 | 2.8 | 1.4 * |
| Scroll the list | 1 | 2.5 | 1.12 * |
| Click in text | 0.5 | 3.7 | 0.53 * |

Also: GSX-Write shows the first screen before layout is finished, and long operations show a watch pointer.

Of the 15 over the limit, five are close enough to move to 1.x and ten are planned for later 0.x releases:
[0.8.x next steps](0.8.x-next-steps.md).

## Fixes to faults that are in 0.8.1

- Write crashed into the monitor or hung, losing unsaved work, once a document passed about page 21, or 861 lines.
- Write's About threw away an unsaved document without asking.
- Write: shading or borders while editing a header or footer used a missing table. It now beeps.
- A damaged file could make the app read past the end of its memory, or be accepted when it should be refused.
- Write: repainting a line erased a neighbour's border or shading, or a table's bottom line.
- Grids: large letters erased the grid line below the cell.

## Changes in behaviour

- Grids opens with the formula results stored in the file instead of recalculating. A file saved by an earlier
  release is recalculated once, so its first open is slow. Going back to an earlier release is not supported: a
  file edited in 0.8.1 in manual calculation mode can show out-of-date results until recalculated.
- Slides: adding or resetting a slide no longer restores bullets removed from other slides.
- Grids: inserting or deleting in an empty area is an undo step.
- Write: the scroll bar starts from an estimate and corrects itself.

## Known limits

- Write text beyond about page 41 at 100% (page 20 at 200%) is kept and saved but cannot be scrolled to.
- Slides list numbers cover the first letter of each item (also in 0.8.1).
- Not tested: real hardware, running out of memory during idle layout.

## Known issues

| Severity | Problem | Issue |
|---|---|---|
| Medium | Save can fail when memory is very low; not retested for this release | [#5](https://github.com/CosmicCEO/GSX-Office-Suite-for-GSOS/issues/5) |
| Medium | Undo in a large Write document with more than one section took about 43 s; not retested for this release | [#6](https://github.com/CosmicCEO/GSX-Office-Suite-for-GSOS/issues/6) |

## Install

Mount `GSX-OFFICE-0.8.2.2mg` (or the `.po`) next to your GS/OS 6.0.x system, or copy the files to a hard disk. Run
`GSXOFFICE`. Keep the volume name `GSX.OFFICE` so the samples open at start-up. System software is not included. No
printing yet (planned for 1.0). Checksums are in `SHA256.txt`.
