# Handoff: you can now run the IIgs emulator yourself

For the agent working on the GSX office suite. Written 2026-12-19.

**What changed.** Earlier notes said "no agent can run the emulator; only the user mounts images and reports PASS or FAIL". That is no longer true. `tools/cidergs-headless/` in this repository is a windowless build of the CiderGS core with a Python driver for the ORCA shell. On `GSX.SEG19` (commit `00f2733`) it compiled the whole core with ORCA/C 2.3.0 B1 and ran all four suites: smoke 37/0, Word 364/0, Grid 304/0, Deck 53/0. Total wall time 12 s. Evidence level `[emu]`; nothing here ran on real hardware.

## Use it

1. Pull this repository. Open `skills/iigs-dev/references/headless.md` (the skill loads it for you) and `tools/cidergs-headless/README.md`.
2. Ask the user once for four paths: ROM 03, a GS/OS 6.0.x hard-disk image with ORCA (the TOSEC "System Software 6.0.1 Harddisk" image), `Byteworks.po`, and your staged `GSX-SEGn.2mg` plus `GSX-OFFICE.2mg`. Keep them out of repositories.
3. Build and run:

```bash
cd tools/cidergs-headless && make
python3 tools/run_gsx.py (wrapper in this repo around the skill repo's tools/cidergs-headless/tools/run_suites.py; pass --cgh) --rom ROM03 --boot-disk HARDDISK.2mg --orca-disk Byteworks.po \
    --src-disk GSX-SEGn.2mg --src-volume GSX.SEGn --office-disk GSX-OFFICE.2mg --verbose
```

Exit status 0 means every count matched. For single commands use `Orca.run("...")` (see `headless.md`).

## New workflow

Stage the commit as before (`tools/mkorca_src.py --out ../srcN --image ../GSX-SEGn.2mg --volume GSX.SEGn`), run `run_gsx.py` against that image, and only then report to the user. Report counts and what you did not check. The user is still needed for anything that needs a human eye on GSX View or GSX Grid. You can click and take screenshots yourself (`m.click`, `m.hotkey`, `m.type`, `m.png`), but no GSX click script exists yet; writing one is a good next task.

## Four things that will cost you hours if you skip them

1. Use **ZipGS 128** (`m.speed(3, zip_mhz=128)`), not the default Unlimited mode. ORCA corrupts its own shell window under Unlimited (L-024).
2. Do not detect "finished" by a typed marker or a result line such as `done`. Use `Orca.run`, which uses a unique marker in an EXEC file (L-025).
3. Images are mounted as copies. Your build output is not written back to the image (L-026). If you need the output on the image, pass `copy_disks=False` and expect it to be modified.
4. Do not commit or copy ORCA, Apple or Byte Works files, ROMs or disk images. Rules from before still apply.

## Where to record what you learn

Add lessons to `skills/iigs-dev/references/gotchas.md` (next id is L-027), keep the evidence tag, commit and push. If the driver misbehaves with your image layout, fix `tools/cidergs-headless/tools/orca.py` and note it in L-025.
