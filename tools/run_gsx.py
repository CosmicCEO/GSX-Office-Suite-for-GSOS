#!/usr/bin/env python3
"""Compile and test the GSX core on a (headless) IIgs: ORCA/C on GS/OS 6.x in cidergs-headless.

Thin wrapper over the generic runner of the iigs-dev skill repository (tools/cidergs-headless/tools/run_suites.py).
Check out that repository, build the emulator once (`make` in tools/cidergs-headless), then:

    python3 tools/run_gsx.py --cgh PATH/TO/GSOS-Apple-Progrogramming-Claude/tools/cidergs-headless \
        --rom ROM03 --boot-disk HARDDISK.2mg --orca-disk Byteworks.po \
        --src-disk GSX-SEG25.2mg --src-volume GSX.SEG25 --office-disk GSX-OFFICE.2mg

Expected: compall and testall without errors; smoke 37, Word 364, Grid 304, Deck 53 checks, 0 failed.
Exit status 0 when every step passed. The disks are mounted as copies; your images stay untouched.
"""
import os, subprocess, sys

SUITES = [("gsxsmoke.exe", 37), ("tword.exe", 364), ("tgrid.exe", 304), ("tdeck.exe", 53)]


def main(argv):
    if "--cgh" not in argv:
        print(__doc__); return 2
    i = argv.index("--cgh"); cgh = argv[i + 1]; rest = argv[:i] + argv[i + 2:]
    rest = ["--extra-disk" if a == "--office-disk" else a for a in rest]
    cmd = [sys.executable, os.path.join(cgh, "tools", "run_suites.py"), *rest, "--build", "execute compall", "--build", "execute testall"]
    for prog, n in SUITES: cmd += ["--suite", "%s=%d" % (prog, n)]
    return subprocess.call(cmd)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
