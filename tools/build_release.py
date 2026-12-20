#!/usr/bin/env python3
"""Build the GSX Office release volume (apps + samples) from source, using the headless emulator.

The apps are compiled by ORCA/C inside the emulator (you supply ORCA, the ROM and a System 6.0.x boot disk;
none of those is stored or shipped). The linked programs are then copied out of the emulator's copy of the
source volume and written, with the sample documents, into a fresh ProDOS volume named GSX.OFFICE.

  python3 tools/build_release.py --cgh DIR --rom ROM03 --boot-disk HD.2mg --orca-disk Byteworks.po \
      --work WORKDIR [--apps gsxoffice,gsxwrite,gsxgrids,gsxslides] [--size 1M] [--version 0.1]

Output in WORKDIR: GSX-OFFICE-<version>.po and .2mg, plus the plain exes. Evidence level of the result: [emu].
"""
import argparse, os, subprocess, sys, shutil

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import mkprodos

SRC_VOL = "GSX.REL"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cgh", required=True); ap.add_argument("--rom", required=True)
    ap.add_argument("--boot-disk", required=True); ap.add_argument("--orca-disk", required=True)
    ap.add_argument("--work", required=True); ap.add_argument("--apps", default="gsxoffice,gsxwrite,gsxgrids,gsxslides")
    ap.add_argument("--size", default="1M"); ap.add_argument("--version", default="0.1")
    ap.add_argument("--reuse-build", action="store_true", help="skip the emulator; use exes already in WORK/exe")
    a = ap.parse_args()
    work = os.path.abspath(a.work); os.makedirs(work, exist_ok=True)
    exedir = os.path.join(work, "exe"); os.makedirs(exedir, exist_ok=True)
    apps = a.apps.split(",")
    py = sys.executable
    # samples first (need the host converter)
    subprocess.check_call(["make", "-C", ROOT, "build/samples/WELCOME.gsx", "build/samples/BUDGET.gsx", "build/samples/INTRO.gsx"])
    if not a.reuse_build:
        stage = os.path.join(work, "stage"); shutil.rmtree(stage, ignore_errors=True)
        img = os.path.join(work, "src.2mg")
        subprocess.check_call([py, os.path.join(ROOT, "tools", "mkorca_src.py"), "--out", stage, "--image", img, "--volume", SRC_VOL])
        sys.path.insert(0, os.path.join(a.cgh, "tools"))
        from cgh import Cgh
        from orca import Orca
        run = os.path.join(work, "run"); shutil.rmtree(run, ignore_errors=True); os.makedirs(run)
        disks = {"s7d1": a.boot_disk, "s7d2": a.orca_disk, "s7d3": img}
        with Cgh(rom=a.rom, disks=disks, speed=3, cwd=run) as m:
            o = Orca(m).start(); m.speed(3, zip_mhz=128)
            o.run("prefix :%s:SRC" % SRC_VOL)
            o.run("execute compall", timeout_s=900)
            # Slides last: after `execute buildslides` the ORCA shell fails every later command (L-030).
            for app in sorted(apps, key=lambda x: x == "gsxslides"):
                build = {"gsxoffice": "buildoffice", "gsxwrite": "buildview", "gsxgrids": "buildgrid", "gsxslides": "buildslides"}[app]
                out = o.run("execute " + build, timeout_s=900)
                print(app, "build tail:", out[-160:].replace("\n", " | "))
            m.run(seconds=5)
        built = os.path.join(run, "s7d3-" + os.path.basename(img))
        vol, n, files = mkprodos.verify(built, strict=False)
        have = {p.upper(): (t, x, d) for p, t, x, d in files}
        for app in apps:
            p = "/SRC/" + app.upper()
            if p not in have: sys.exit("missing %s on the built volume (build failed?)" % p)
            t, x, d = have[p]
            print("%-12s type $%02X aux $%04X %7d bytes" % (app, t, x, len(d)))
            if t != 0xB3: sys.exit("%s is type $%02X, not S16 ($B3)" % (app, t))
            open(os.path.join(exedir, app.upper()), "wb").write(d)
    man = os.path.join(work, "manifest.txt")
    rel = lambda p: os.path.relpath(p, work)          # manifests split on spaces, so use relative paths
    with open(man, "w") as f:
        f.write("dir /SAMPLES\n")
        for app in apps: f.write("file %s /%s B3 0100\n" % (rel(os.path.join(exedir, app.upper())), app.upper()))
        f.write("file %s /README 04 0000\n" % rel(os.path.join(ROOT, "disk", "README.TXT")))
        for n, t, x in (("WELCOME", "F1", "0001"), ("BUDGET", "F2", "0002"), ("INTRO", "F3", "0003")):
            f.write("file %s /SAMPLES/%s %s %s\n" % (rel(os.path.join(ROOT, "build", "samples", n + ".gsx")), n, t, x))
    name = "GSX-OFFICE-%s" % a.version
    subprocess.check_call([py, os.path.join(ROOT, "tools", "mkprodos.py"), "--volume", "GSX.OFFICE", "--size", a.size, "--manifest", man,
                           "--out", os.path.join(work, name + ".po"), "--2mg", os.path.join(work, name + ".2mg")])
    subprocess.check_call([py, os.path.join(ROOT, "tools", "mkprodos.py"), "--verify", os.path.join(work, name + ".po"), "--list"])


if __name__ == "__main__":
    main()
