# Real-hardware checklist

Nothing in GSX Office has run on a real Apple IIgs, and none is available for 0.8. Releases say "emulator only", and this list is a 1.0 gate. Run it on a release volume and write down the machine, ROM, System version, memory and any accelerator.

| # | Check | Pass when |
|---|---|---|
| 1 | Boot, open GSXOFFICE, start each of the three apps and quit back | No crash, menus belong to the running app |
| 2 | Time each app's start and a file open, from floppy and from hard disk | Times written down; the emulator cannot show disk loading |
| 3 | Repeat the actions in `docs/measure-baseline.json` with a stopwatch at 2.8 MHz | Times written down next to the emulator figures |
| 4 | Type 400 characters fast in Write, with auto-repeat held for a few seconds | No character lost |
| 5 | Run each slide transition | No tearing that hides the text; dithered and dark slides look the same as before the show |
| 6 | Start each app on a 1.25 MB machine, then with more memory | A clear message or a working app, never a freeze |
| 7 | With an accelerator: run items 1, 4 and 5 again | Same results |
| 8 | Save a file in each app, reboot, open it | Content unchanged |
| 9 | Control-click in each app | Context menu opens |
| 10 | Close the document, then choose commands from several menus | A beep, no freeze |
