#!/usr/bin/env python3
"""Build the GSX Office release volume (apps + samples) from source, using the headless emulator.

The apps are compiled by ORCA/C inside the emulator (you supply ORCA, the ROM and a System 6.0.x boot disk;
none of those is stored or shipped). The linked programs are then copied out of the emulator's copy of the
source volume and written, with the sample documents, into a fresh ProDOS volume named GSX.OFFICE.

  python3 tools/build_release.py --cgh DIR --rom ROM03 --boot-disk HD.2mg --orca-disk Byteworks.po \
      --work WORKDIR [--apps gsxoffice,gsxwrite,gsxgrids,gsxslides] [--size 2M] [--version 0.7] [--suites]

Output in WORKDIR: GSX-OFFICE-<version>.po and .2mg, plus the plain exes. Evidence level of the result: [emu].
"""
import argparse, os, re, subprocess, sys, shutil, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import mkprodos
import check_omf

SRC_VOL = "GSX.REL"
SUITES = [(None, "gsxsmoke.exe")] + [("b" + t, t + ".exe") for t in ("tword", "tgrid", "tdeck", "tlayout", "tsect")]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cgh", required=True); ap.add_argument("--rom", required=True)
    ap.add_argument("--boot-disk", required=True); ap.add_argument("--orca-disk", required=True)
    ap.add_argument("--work", required=True); ap.add_argument("--apps", default="gsxoffice,gsxwrite,gsxgrids,gsxslides")
    ap.add_argument("--size", default="2M"); ap.add_argument("--version", default="0.8.1")
    ap.add_argument("--suites", action="store_true", help="also build and run the on-device test suites; each must report 0 failed")
    ap.add_argument("--reuse-build", action="store_true", help="skip the emulator; use exes already in WORK/exe")
    a = ap.parse_args()
    work = os.path.abspath(a.work); os.makedirs(work, exist_ok=True)
    exedir = os.path.join(work, "exe"); os.makedirs(exedir, exist_ok=True)
    apps = a.apps.split(",")
    py = sys.executable
    # samples first (need the host converter)
    subprocess.check_call(["make", "-C", ROOT, "build/samples/WELCOME.gsx", "build/samples/BUDGET.gsx", "build/samples/INTRO.gsx",
                           "build/samples/PLAN.gsx", "build/samples/CASE.gsx", "build/samples/PITCH.gsx"])
    if not a.reuse_build:
        stage = os.path.join(work, "stage"); shutil.rmtree(stage, ignore_errors=True)
        img = os.path.join(work, "src.2mg")
        subprocess.check_call([py, os.path.join(ROOT, "tools", "mkorca_src.py"), "--out", stage, "--image", img, "--volume", SRC_VOL])
        sys.path.insert(0, os.path.join(a.cgh, "tools"))
        from cgh import Cgh
        from orca import Orca
        # One emulator session per step: after a very large link the ORCA shell can stop finding files or hang
        # (L-030), so each app is built in a fresh session on the disk the previous one left behind.
        steps = ["compall"] + [{"gsxoffice": "buildoffice", "gsxwrite": "buildview", "gsxgrids": "buildgrid", "gsxslides": "buildslides"}[x] for x in apps]
        built = img
        t0 = time.time()
        for k, step in enumerate(steps):
            start = time.time()
            run = os.path.join(work, "run%d" % k); shutil.rmtree(run, ignore_errors=True); os.makedirs(run)
            disks = {"s7d1": a.boot_disk, "s7d2": a.orca_disk, "s7d3": built}
            with Cgh(rom=a.rom, disks=disks, speed=3, cwd=run) as m:
                o = Orca(m).start(); m.speed(3, zip_mhz=128)
                o.run("prefix :%s:SRC" % SRC_VOL)
                out = o.run("execute " + step, timeout_s=1200)
                print(step, "tail:", out[-160:].replace("\n", " | "), flush=True)
                m.run(seconds=5)
                built = m.disk_copies["s7d3"]
            print("%s: %.0f s" % (step, time.time() - start), flush=True)
            if k == 0: core = built                  # every core module compiled: what the suites link against
        if a.suites:
            failed = []
            for script, prog in SUITES:             # one session each (L-046), and one to build it: after a long link the
                start = time.time(); disk = core    # shell can still be printing when run() returns, and loses the next command
                for part, cmd in (("-build", script and "execute " + script), ("", prog)):
                    if not cmd: continue
                    run = os.path.join(work, "test-" + prog + part); shutil.rmtree(run, ignore_errors=True); os.makedirs(run)
                    with Cgh(rom=a.rom, disks={"s7d1": a.boot_disk, "s7d2": a.orca_disk, "s7d3": disk}, speed=3, cwd=run) as m:
                        o = Orca(m).start(); m.speed(3, zip_mhz=128)
                        o.run("prefix :%s:SRC" % SRC_VOL)
                        out = o.run(cmd, timeout_s=600)
                        if part: m.run(seconds=60); disk = m.disk_copies["s7d3"]
                got = re.findall(r"(\d+) checks, (\d+) failed", out)
                ok = bool(got) and got[-1][1] == "0" and got[-1][0] != "0"
                print("%-13s %s %.0f s" % (prog, "%s checks, %s failed" % got[-1] if got else "no result: " + out[-200:], time.time() - start), flush=True)
                if not ok: failed.append(prog)
            if failed: sys.exit("suites failed: " + ", ".join(failed))
        print("emulator total: %.0f s" % (time.time() - t0), flush=True)
        vol, n, files = mkprodos.verify(built, strict=False)
        have = {p.upper(): (t, x, d) for p, t, x, d in files}
        for app in apps:
            p = "/SRC/" + app.upper()
            if p not in have: sys.exit("missing %s on the built volume (build failed?)" % p)
            t, x, d = have[p]
            print("%-12s type $%02X aux $%04X %7d bytes" % (app, t, x, len(d)))
            if t != 0xB3: sys.exit("%s is type $%02X, not S16 ($B3)" % (app, t))
            if check_omf.bad_refs(d): sys.exit("%s refers to missing load segments and will not load (L-060)" % app)
            open(os.path.join(exedir, app.upper()), "wb").write(d)
    man = os.path.join(work, "manifest.txt")
    rel = lambda p: os.path.relpath(p, work)          # manifests split on spaces, so use relative paths
    with open(man, "w") as f:
        f.write("dir /SAMPLES\n")
        for app in apps: f.write("file %s /%s B3 0100\n" % (rel(os.path.join(exedir, app.upper())), app.upper()))
        f.write("file %s /README 04 0000\n" % rel(os.path.join(ROOT, "disk", "README.TXT")))
        for n, t, x in (("WELCOME", "F1", "0001"), ("BUDGET", "F2", "0002"), ("INTRO", "F3", "0003"),
                        ("PLAN", "F1", "0001"), ("CASE", "F2", "0002"), ("PITCH", "F3", "0003")):
            f.write("file %s /SAMPLES/%s %s %s\n" % (rel(os.path.join(ROOT, "build", "samples", n + ".gsx")), n, t, x))
    name = "GSX-OFFICE-%s" % a.version
    subprocess.check_call([py, os.path.join(ROOT, "tools", "mkprodos.py"), "--volume", "GSX.OFFICE", "--size", a.size, "--manifest", man,
                           "--out", os.path.join(work, name + ".po"), "--2mg", os.path.join(work, name + ".2mg")])
    subprocess.check_call([py, os.path.join(ROOT, "tools", "mkprodos.py"), "--verify", os.path.join(work, name + ".po"), "--list"])


if __name__ == "__main__":
    main()
