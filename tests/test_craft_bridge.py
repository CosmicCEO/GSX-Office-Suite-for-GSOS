#!/usr/bin/env python3
"""Cross-check: the Rust bridge on the Craft libraries must read a .docx the same way as the Python bridge.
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
        if want != got:
            bad += 1; print("MISMATCH", name); print("python:", want); print("craft: ", got)
        else: print("craft bridge: %s ok (%d lines)" % (name, len(got)))
    print("craft bridge: %d mismatches" % bad)
    return 1 if bad else 0

if __name__ == "__main__": sys.exit(main())
