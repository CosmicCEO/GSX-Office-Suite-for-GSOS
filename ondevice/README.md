GSX on-device compile test
==========================
This volume holds the portable core as ORCA/C sources, renamed for ProDOS (no underscores), in the SRC folder.
Needs a complete ORCA/C install (see the main README).
From the ORCA shell, with the SRC folder as the prefix (e.g. prefix :GSX.SEG7:SRC):
  execute compall     compiles the core and links gsxsmoke.exe
  gsxsmoke.exe        expect: 37 checks, 0 failed
  execute btword      builds one test (also btgrid, btdeck, btlayout)
  tword.exe           run it in a new shell session: 477 checks, 0 failed
  tgrid 1055, tdeck 92, tlayout 2385. One build and one run per session (lessons L-053).
Run each .exe by name. EXEC is not the command that runs a script.
