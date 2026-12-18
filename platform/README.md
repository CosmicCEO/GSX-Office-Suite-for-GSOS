# Platform front end (UNTESTED)

`gsxword.c` is a design sketch of the GS/OS Toolbox front end, written without ORCA/C, a IIgs or an
emulator. It has **never been compiled**. It shows how the tested portable core (`../core`) would be
driven from an event loop: Standard File open, `gx_wdoc_load`, `gx_layout_doc` with a QuickDraw
character-width callback, and a draw loop.

To make it real (needs the lab Mac with ORCA/C and CiderGS):
1. Install ORCA/C and compile `core/*.c` plus `platform/gsxword.c`; fix header and call mismatches.
2. Replace the startup placeholders with the real tool startup/shutdown sequence.
3. Check the core builds under ORCA/C (16-bit `int`; the core uses fixed-width `gx_u8/u16/u32`, but
   `size_t`, `memmove` of large blocks and 64 KB bank limits are unverified).
4. Add editing, scroll bars, menus per `docs` look-and-feel mockup, then Grid and Slides windows.
