#!/usr/bin/env python3
"""Cross-check: the Rust bridge on the Craft libraries must read a .docx the same way as the Python bridge.
Skipped when bridge-rs/target/release/gsx-craft has not been built (cd bridge-rs && cargo build --release)."""
import os, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "bridge"))
import gsxbridge as g
BIN = os.path.join(ROOT, "bridge-rs", "target", "release", "gsx-craft")

def norm(t): return [l for l in t.replace("\r", "").split("\n") if l and not l.startswith("LOSS")]

def main():
    if not os.path.exists(BIN):
        print("craft bridge: skipped (binary not built)"); return 0
    bad = 0
    for name in ("welcome", "intro"):
        src = os.path.join(ROOT, "disk", "samples", name + ".gsxt")
        t = open(src).read()
        if "family\tword" not in t: continue
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, name + ".docx"); g.gsxt_to_docx(t, p)
            want = norm(g.docx_to_gsxt(p, g.Loss() if hasattr(g, "Loss") else type("L", (), {"add": lambda s, *a: None})()))
            got = norm(subprocess.run([BIN, "docx2gsxt", p], capture_output=True, text=True, check=True).stdout)
        if want != got:
            bad += 1; print("MISMATCH", name); print("python:", want); print("craft: ", got)
        else: print("craft bridge: %s ok (%d lines)" % (name, len(got)))
    print("craft bridge: %d mismatches" % bad)
    return 1 if bad else 0

if __name__ == "__main__": sys.exit(main())
