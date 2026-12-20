# UI decisions for v1 (proposed defaults)

These answer the four open questions from the mockup review. Nobody has vetoed them; they are the
working defaults and can change. All on-device behaviour is **[verify]**: nothing has run on a IIgs yet.

| Question | Decision | Why |
|---|---|---|
| Default video mode | **640 only.** No 320-mode support in v1. | Text needs the width; the mockup and font metrics assume it. 640 colour is dithered pairs, so the UI is black, white and two grays by design. |
| Toolbar | **None.** Menu bar plus Apple-key shortcuts. A ruler strip only if Word needs it later. | Saves screen height (200 lines), memory and redraw time on a 2.8 MHz CPU. Matches the classic GS/OS look. |
| Printing | **Superseded: printing is a 1.0 deliverable (see docs/feature-plan.md).** Originally: not in v1. Documents print by converting on a modern machine (the bridge exports DOCX, XLSX, PPTX). | The Print Manager and printer drivers are a large surface to test without hardware. The suite's job in v1 is to create and edit documents. |
| Slide sorter | **A slide list, not thumbnails.** Titles in a left pane; Move Up / Move Down in the menu. Transition is a per-slide dialog. | Thumbnails cost memory and render time. The deck model already has `move_slide`. |

## Consequences
- Nothing in the file format changes. Printing and a sorter can be added later without touching GSX v0.1.
- The mockup already shows these choices (640 look, menus only, slide list).
- If any default is wrong, change it here first, then the mockup, then the front end.

## Release policy: real hardware

Decided 2026-12-20: real-hardware testing is not required for point releases (0.x). It is a gate for the first whole-number release (1.0). Until then all device results are emulator results (`[emu]`) and reports do not repeat "real hardware not tested"; the README status line still says emulator only.
