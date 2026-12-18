#!/usr/bin/env python3
"""Stage the portable core for an ORCA/C compile test and build a ProDOS image of it.

  mkorca_src.py --out build/orca [--image build/gsx-src.2mg]

ProDOS names cannot contain '_', so gsx_base.c -> GSXBASE.CC, gsx_grid_int.h -> GSXGRIDINT.H, and
the #include lines are rewritten to match. Text is converted to CR line endings (the Apple II
convention). Files are typed $B0 (source): aux $0008 = C, $0006 = shell EXEC script.
Nothing from ORCA is read or copied; this only emits our own sources.
"""
import argparse, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORE = ["gsx_base", "gsx_story", "gsx_common", "gsx_word", "gsx_layout", "gsx_grid", "gsx_formula", "gsx_deck"]


def pname(fn):
    base, ext = os.path.splitext(fn)
    ext = {".c": ".CC", ".h": ".H", ".inc": ".INC"}[ext]
    n = base.replace("_", "").upper() + ext
    assert len(n) <= 15, n
    return n


def stage(text):
    def inc(m): return '#include "%s"' % pname(m.group(1))
    text = re.sub(r'#include "([a-z_]+\.(?:h|inc))"', inc, text)
    assert "\r" not in text
    assert all(ord(ch) < 128 for ch in text), "non-ASCII source"
    return text.replace("\n", "\r")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True); ap.add_argument("--image")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    files = []   # (staged name, type, aux)
    srcs = [os.path.join(ROOT, "core", f) for f in sorted(os.listdir(os.path.join(ROOT, "core"))) if f.endswith((".c", ".h", ".inc"))]
    srcs.append(os.path.join(ROOT, "ondevice", "gsxsmoke.c"))
    for p in srcs:
        fn = os.path.basename(p)
        if fn == "gsxsmoke.c": name = "GSXSMOKE.CC"
        else: name = pname(fn)
        open(os.path.join(a.out, name), "w", newline="").write(stage(open(p).read()))
        files.append((name, "B0", "0008"))
    objs = [pname(c + ".c")[:-3] for c in CORE]        # GSXBASE etc. (no extension)
    lines = ["* COMPALL: compile every GSX core file with ORCA/C, then the smoke test",
             "* Run from the shell:  exec compall   (the volume holding these files must be the prefix)",
             "* [verify] command names and keep= syntax were written from memory"]
    for o in objs:
        lines += ["echo --- compiling %s" % o, "compile %s.cc keep=%s" % (o.lower(), o.lower())]
    lines += ["echo --- compiling GSXSMOKE", "compile gsxsmoke.cc keep=gsxsmoke"]
    lines += ["echo --- linking", "link gsxsmoke " + " ".join(o.lower() for o in objs) + " keep=gsxsmoke.exe",
              "echo --- done. run with:  gsxsmoke.exe"]
    open(os.path.join(a.out, "COMPALL"), "w", newline="").write("\r".join(lines) + "\r")
    files.append(("COMPALL", "B0", "0006"))
    # Single-file variant per module so a failure in one does not hide the rest.
    open(os.path.join(a.out, "READ.ME"), "w", newline="").write(stage(open(os.path.join(ROOT, "ondevice", "README.md")).read()) if os.path.exists(os.path.join(ROOT, "ondevice", "README.md")) else "")
    files.append(("READ.ME", "04", "0000"))
    man = os.path.join(a.out, "manifest.txt")
    with open(man, "w") as m:
        for n, t, x in files: m.write("file %s /%s %s %s\n" % (n, n, t, x))
    print("staged %d files in %s" % (len(files), a.out))
    if a.image:
        subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "mkprodos.py"), "--volume", "GSX.SRC", "--size", "8M",
                               "--manifest", man, "--out", a.image.replace(".2mg", ".po"), "--2mg", a.image])
        subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "mkprodos.py"), "--verify", a.image, "--list"])


if __name__ == "__main__":
    main()
