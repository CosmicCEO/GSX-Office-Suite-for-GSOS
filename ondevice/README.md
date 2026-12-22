GSX on-device compile test
==========================
This volume holds the portable core as ORCA/C sources, renamed for ProDOS (no underscores), in the SRC folder.
Needs a complete ORCA/C install (see the main README).
From the ORCA shell, with the SRC folder as the prefix (e.g. prefix :GSX.SEG7:SRC):
  execute compall     compiles the core and links gsxsmoke.exe
  gsxsmoke.exe        expect: 37 checks, 0 failed
  execute testall     compiles and links tword, tgrid, tdeck
  tword.exe tgrid.exe tdeck.exe     expect 396, 849 and 53 checks, 0 failed
Run each .exe by name. EXEC is not the command that runs a script.
