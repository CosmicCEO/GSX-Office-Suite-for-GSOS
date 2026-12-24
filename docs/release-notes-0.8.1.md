# GSX Office 0.8.1

Tested in an emulator only (CiderGS, ROM 03, System 6.0.1), not on real hardware.

## Screenshots

In an emulator. The sample company is fictional.

![GSX-Write](screenshots/write.png)
![GSX-Grids](screenshots/grids.png)
![GSX-Slides](screenshots/slides.png)
![Style list](screenshots/write-list.png)

## Fixes

- A document over 60,000 bytes can be opened again (#1).
- Typing in GSX-Write after closing the document no longer crashes it (#2).
- A formula nested more than 16 deep is refused instead of crashing (#3).
- A save that fails, for example on a full disk, keeps the earlier file and shows a message (#4).

## Panel

- The first control is a list: the style in Write and Grids, the layout in Slides. It shows the current value.
- Lists for bullets and numbering (Write, Slides) and number format (Grids).
- Alignment, table and shape buttons have drawn icons. Each app's own tools are at the right.
- Buttons show the state at the caret or cell. They update a quarter second after you stop typing or moving.
- New, Open, Save, Cut, Copy, Paste and Undo left the panel; use the menus or Apple keys.
- New: choosing a layout in Slides changes the current slide's layout. Undo restores it.

## Speed

Emulated seconds, `tools/measure.py`, three runs, 0.8 against 0.8.1.

| Action | 0.8 | 0.8.1 |
|---|---|---|
| Write: open | 9.10 | 9.37 |
| Grids: open | 8.28 | 8.55 |
| Slides: open | 6.67 | 7.23 |
| Slides: select a slide | 0.95 | 1.23 |
| Grids: Return | 0.30 | 0.33 |
| Grids: arrow | 0.13 | 0.15 |

Other measured actions are unchanged or faster. The extra time is the panel drawing and updating.
