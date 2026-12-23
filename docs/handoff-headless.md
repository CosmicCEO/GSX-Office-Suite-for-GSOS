# Handoff: you can now run the IIgs emulator yourself

For the agent working on the GSX office suite. Written 2026-12-19.

**What changed.** Earlier notes said "no agent can run the emulator; only the user mounts images and reports PASS or FAIL". That is no longer true. `tools/cidergs-headless/` in this repository is a windowless build of the CiderGS core with a Python driver for the ORCA shell. On `GSX.SEG19` (commit `00f2733`) it compiled the whole core with ORCA/C 2.3.0 B1 and ran all four suites: smoke 37/0, Word 364/0, Grid 304/0, Deck 53/0. Total wall time 12 s. Evidence level `[emu]`; nothing here ran on real hardware.

## Use it

1. Pull this repository. Open `skills/iigs-dev/references/headless.md` (the skill loads it for you) and `tools/cidergs-headless/README.md`.
2. Ask the user once for four paths: ROM 03, a GS/OS 6.0.x hard-disk image with ORCA (the TOSEC "System Software 6.0.1 Harddisk" image), `Byteworks.po`, and your staged `GSX-SEGn.2mg` plus `GSX-OFFICE.2mg`. Keep them out of repositories.
3. Build and run:

```bash
python3 tools/build_release.py --cgh PATH/TO/tools/cidergs-headless --rom ROM03 --boot-disk HARDDISK.2mg \
    --orca-disk Byteworks.po --work WORKDIR --suites
```

That stages this checkout, builds the four apps, runs every suite (each must report 0 failed) and writes the release volume. Then run `tools/screens.py` and, for speed work, `tools/measure.py` on that volume. Report what you ran and what you did not check. The user is still needed for anything that needs a human eye.

## Four things that will cost you hours if you skip them

1. Use **ZipGS 128** (`m.speed(3, zip_mhz=128)`), not the default Unlimited mode. ORCA corrupts its own shell window under Unlimited (L-024).
2. Do not detect "finished" by a typed marker or a result line such as `done`. Use `Orca.run`, which uses a unique marker in an EXEC file (L-025).
3. Images are mounted as copies. Your build output is not written back to the image (L-026). If you need the output on the image, pass `copy_disks=False` and expect it to be modified.
4. Do not commit or copy ORCA, Apple or Byte Works files, ROMs or disk images. Rules from before still apply.

## Where to record what you learn

Add lessons to `skills/iigs-dev/references/gotchas.md` (next id is L-027), keep the evidence tag, commit and push. If the driver misbehaves with your image layout, fix `tools/cidergs-headless/tools/orca.py` and note it in L-025.
