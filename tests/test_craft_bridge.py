#!/usr/bin/env python3
"""Cross-check the Rust bridge on the Craft libraries against the Python bridge, both directions:
  read:  the Python-written file is read the same way by both bridges;
  write: a file written by craft (gsxt2docx/xlsx/pptx) is read by the independent Python reader and by craft, and must give the
         same gsxt as the original sample (xlsx lines compared as a set: line order within a sheet carries no meaning).
Skipped when bridge-rs/target/release/gsx-craft has not been built (cd bridge-rs && cargo build --release)."""
import os, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "bridge"))
import gsxbridge as g
BIN = os.path.join(ROOT, "bridge-rs", "target", "release", "gsx-craft")

def norm(t): return [l.rstrip("\t") for l in t.replace("\r", "").split("\n") if l and not l.startswith("LOSS")]

def main():
    if not os.path.exists(BIN):
        print("craft bridge: skipped (binary not built)"); return 0
    bad = 0
    L = lambda: g.Loss() if hasattr(g, "Loss") else type("L", (), {"add": lambda s, *a: None})()
    for name in ("welcome", "budget", "intro"):
        src = os.path.join(ROOT, "disk", "samples", name + ".gsxt")
        t = open(src).read()
        fam = "word" if "family\tword" in t else "grid" if "family\tgrid" in t else "deck"
        ext = {"word": "docx", "grid": "xlsx", "deck": "pptx"}[fam]
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, name + "." + ext)
            getattr(g, "gsxt_to_" + ext)(t, p)
            want = norm(getattr(g, ext + "_to_gsxt")(p, L()))
            got = norm(subprocess.run([BIN, ext + "2gsxt", p], capture_output=True, text=True, check=True).stdout)
        # write direction
        with tempfile.TemporaryDirectory() as d:
            src_path = os.path.join(d, name + ".gsxt"); out = os.path.join(d, name + "-craft." + ext)
            open(src_path, "w").write(t)
            subprocess.run([BIN, "gsxt2" + ext, src_path, out], check=True)
            back_py = norm(getattr(g, ext + "_to_gsxt")(out, L()))
            back_rs = norm(subprocess.run([BIN, ext + "2gsxt", out], capture_output=True, text=True, check=True).stdout)
        orig = norm(t); key = (lambda x: sorted(x)) if fam == "grid" else (lambda x: x)
        for who, b in (("python-read", back_py), ("craft-read", back_rs)):
            if key(b) != key(orig):
                bad += 1; print("WRITE MISMATCH", name, who); print("orig:", key(orig)); print("got: ", key(b))
        if want != got:
            bad += 1; print("MISMATCH", name); print("python:", want); print("craft: ", got)
        else: print("craft bridge: %s ok (%d lines, read + write round trip)" % (name, len(got)))
    print("craft bridge: %d mismatches" % bad)
    return 1 if bad else 0

if __name__ == "__main__": sys.exit(main())
