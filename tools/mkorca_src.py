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
CORE = ["gsx_base", "gsx_story", "gsx_common", "gsx_word", "gsx_style", "gsx_table", "gsx_tform", "gsx_layout", "gsx_sect", "gsx_grid", "gsx_formula", "gsx_func", "gsx_funcb", "gsx_edit", "gsx_ref", "gsx_deck", "gsx_deckx", "gsx_dtable"]


def pname(fn):
    base, ext = os.path.splitext(fn)
    ext = {".c": ".CC", ".h": ".H", ".inc": ".INC"}[ext]
    n = base.replace("_", "").upper() + ext
    assert len(n) <= 15, n
    return n


SEGS = {"gsx_base": "GXBASE", "gsx_story": "GXSTORY", "gsx_common": "GXCOMMON", "gsx_word": "GXWORD", "gsx_style": "GXSTYLE",
        "gsx_layout": "GXLAYOUT", "gsx_sect": "GXSECT", "gsx_grid": "GXGRID", "gsx_formula": "GXFORMULA", "gsx_func": "GXFUNC", "gsx_funcb": "GXFUNCB", "gsx_table": "GXTABLE", "gsx_tform": "GXTFORM", "gsx_edit": "GXEDIT", "gsx_ref": "GXREF", "gsx_deck": "GXDECK", "gsx_deckx": "GXDECKX", "gsx_dtable": "GXDTABLE", "gsxsmoke": "GXSMOKE", "gsxview": "GXVIEW", "gsxgrid": "GXGRIDUI", "gsxslides": "GXSLIDES", "gsxoffice": "GXOFFICE", "test_word": "GXTWORD", "test_grid": "GXTGRID", "test_deck": "GXTDECK", "test_layout_update": "GXTLAYUP", "test_sect": "GXTSECT"}
SPLIT = {"gsxview": 4, "gsxslides": 4, "gsx_deckx": 2, "gsx_grid": 2, "gsx_formula": 2, "test_grid": 4, "test_word": 2, "test_deck": 2, "gsx_funcb": 2, "gsx_edit": 3, "gsxgrid": 4}      # object code per file is ~50-60 KB; a segment may not pass 64 KB


def add_segments(stem, text):
    """Put each file in its own code segment (ORCA/C `segment "NAME";`), splitting big files at function
    boundaries. Needed because the 65816 linker cannot place more than 64 KB of code in one segment."""
    name = SEGS[stem]; n = SPLIT.get(stem, 1)
    lines = text.split("\n"); cuts = []
    if n > 1:
        cand = [i for i in range(1, len(lines)) if lines[i - 1] == "}" and lines[i] and lines[i][0] not in " \t#/}"]
        for k in range(1, n):
            target = len(lines) * k // n
            cuts.append(min(cand, key=lambda i: abs(i - target)))
    out = []
    for i, ln in enumerate(lines):
        if i in cuts: out.append('segment "%s%d";' % (name[:9], cuts.index(i) + 2))
        out.append(ln)
    # first segment statement goes after the leading #include lines so the headers stay plain
    last_inc = max((i for i, l in enumerate(out[:40]) if l.startswith("#include")), default=-1)
    out.insert(last_inc + 1, 'segment "%s";' % name)
    # 1 peephole + 4 registers + 16 common subexpressions. Not -1: bit 32 miscompiles gsx_edit.c, bit 8 hangs the Grid suite.
    out.insert(last_inc + 2, "#pragma optimize 21")
    return "\n".join(out)


# Names the Toolbox headers already use (skill lessons L-009, L-047, L-050, L-056). ORCA/C fails on them with a
# misleading message or hangs; host compilers say nothing. Add a name here when a new one bites.
TOOLBOX_NAMES = ("ok", "family", "topMost", "black", "white", "Line", "Region")
DECL = r"\b(?:void|int|char|long|unsigned|short|Rect|gx_\w+)\s+\**(%s)\b" % "|".join(TOOLBOX_NAMES)


# shortcut: sees one-line signatures only; the compiler still catches the rest, just later
def lint(fn, text):
    """Mistakes that cost a long emulator build to find. Returns a list of messages."""
    code = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"', lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    out, seen = [], {}
    for n, line in enumerate(code.split("\n"), 1):
        for m in re.finditer(DECL, line): out.append("%s:%d: '%s' is a Toolbox name" % (fn, n, m.group(1)))
        m = re.match(r"(?!typedef)[A-Za-z_][\w \*]*?\b(\w+)\([^;]*\)\s*\{", line)       # a definition at file scope
        if m:
            if m.group(1) in seen: out.append("%s:%d: '%s' is already defined at line %d" % (fn, n, m.group(1), seen[m.group(1)]))
            seen[m.group(1)] = n
    return out


assert len(lint("t.c", "int a(void) {\n}\nint a(void) {\n}\n  int ok;\n/* int white; */\n")) == 2


def stage(text):
    def inc(m): return '#include "%s"' % pname(m.group(1))
    text = re.sub(r'#include "(?:\.\./core/)?([a-z_]+\.(?:h|inc))"', inc, text)
    assert "\r" not in text
    assert all(ord(ch) < 128 for ch in text), "non-ASCII source"
    return text.replace("\n", "\r")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True); ap.add_argument("--image"); ap.add_argument("--volume", default="GSX.SRC")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    files = []   # (staged name, type, aux)
    srcs = [os.path.join(ROOT, "core", f) for f in sorted(os.listdir(os.path.join(ROOT, "core"))) if f.endswith((".c", ".h", ".inc"))]
    srcs.append(os.path.join(ROOT, "ondevice", "gsxsmoke.c"))
    srcs.append(os.path.join(ROOT, "platform", "gsxtext.h"))
    srcs.append(os.path.join(ROOT, "platform", "gsxcolor.h"))
    srcs.append(os.path.join(ROOT, "platform", "gsxpanel.h"))
    srcs.append(os.path.join(ROOT, "platform", "gsxfile.h"))
    checked = srcs + [os.path.join(ROOT, "platform", f) for f in ("gsxview.c", "gsxgrid.c", "gsxslides.c", "gsxoffice.c")]
    bad = [m for p in checked for m in lint(os.path.relpath(p, ROOT), open(p).read())]
    if bad: sys.exit("\n".join(bad))
    for p in srcs:
        fn = os.path.basename(p)
        if fn == "gsxsmoke.c": name = "GSXSMOKE.CC"
        else: name = pname(fn)
        text = open(p).read()
        stem = fn[:-2] if fn.endswith(".c") else None
        if stem in SEGS: text = add_segments(stem, text)
        open(os.path.join(a.out, name), "w", newline="").write(stage(text))
        files.append((name, "B0", "0008"))
    for t in ("test_word", "test_grid", "test_deck", "test_layout_update", "test_sect"):
        tx = open(os.path.join(ROOT, "tests", t + ".c")).read()
        tx = add_segments(t, tx.replace('#include "t.h"', '#include "T.H"'))
        nm = "T" + t.split("_")[1].upper() + ".CC"
        open(os.path.join(a.out, nm), "w", newline="").write(stage(tx)); files.append((nm, "B0", "0008"))
    open(os.path.join(a.out, "T.H"), "w", newline="").write(stage(open(os.path.join(ROOT, "ondevice", "t.h")).read())); files.append(("T.H", "B0", "0008"))
    objs = [pname(c + ".c")[:-3] for c in CORE]        # GSXBASE etc. (no extension)
    def linked(*mods):                                   # each app links only the core modules it calls (memory and disk)
        return " ".join(pname("gsx_" + m + ".c")[:-3].lower() for m in mods)
    # Plain commands only: no comments and no dashed echo text (the shell reads a leading '-' as a flag).
    lines = []
    for o in objs:
        lines += ["echo compiling %s" % o.lower(), "compile %s.cc keep=%s" % (o.lower(), o.lower())]
    lines += ["echo compiling gsxsmoke", "compile gsxsmoke.cc keep=gsxsmoke"]
    lines += ["echo linking", "link gsxsmoke " + " ".join(o.lower() for o in objs) + " keep=gsxsmoke.exe", "echo done"]
    vtxt = add_segments("gsxview", open(os.path.join(ROOT, "platform", "gsxview.c")).read())
    open(os.path.join(a.out, "GSXVIEW.CC"), "w", newline="").write(stage(vtxt)); files.append(("GSXVIEW.CC", "B0", "0008"))
    vl = ["echo compiling gsxview", "compile gsxview.cc keep=gsxview",
          "link gsxview " + linked("base", "story", "common", "word", "style", "table", "tform", "layout", "sect", "grid", "formula", "func", "funcb", "ref") + " keep=gsxwrite", "filetype gsxwrite S16", "echo done"]
    open(os.path.join(a.out, "BUILDVIEW"), "w", newline="").write("\r".join(vl) + "\r"); files.append(("BUILDVIEW", "B0", "0006"))
    gtxt = add_segments("gsxgrid", open(os.path.join(ROOT, "platform", "gsxgrid.c")).read())
    open(os.path.join(a.out, "GRIDAPP.CC"), "w", newline="").write(stage(gtxt)); files.append(("GRIDAPP.CC", "B0", "0008"))
    gl = ["echo compiling gridapp", "compile gridapp.cc keep=gridapp",
          "link gridapp " + linked("base", "story", "common", "grid", "formula", "func", "funcb", "edit", "ref") + " keep=gsxgrids", "filetype gsxgrids S16", "echo done"]
    open(os.path.join(a.out, "BUILDGRID"), "w", newline="").write("\r".join(gl) + "\r"); files.append(("BUILDGRID", "B0", "0006"))
    stxt = add_segments("gsxslides", open(os.path.join(ROOT, "platform", "gsxslides.c")).read())
    open(os.path.join(a.out, "SLIDEAPP.CC"), "w", newline="").write(stage(stxt)); files.append(("SLIDEAPP.CC", "B0", "0008"))
    sl = ["echo compiling slideapp", "compile slideapp.cc keep=slideapp",
          "link slideapp " + linked("base", "story", "common", "deck", "deckx", "dtable", "word", "style", "table", "layout", "sect") + " keep=gsxslides", "filetype gsxslides S16", "echo done"]
    open(os.path.join(a.out, "BUILDSLIDES"), "w", newline="").write("\r".join(sl) + "\r"); files.append(("BUILDSLIDES", "B0", "0006"))
    otxt = add_segments("gsxoffice", open(os.path.join(ROOT, "platform", "gsxoffice.c")).read())
    open(os.path.join(a.out, "OFFICEAPP.CC"), "w", newline="").write(stage(otxt)); files.append(("OFFICEAPP.CC", "B0", "0008"))
    ol = ["echo compiling officeapp", "compile officeapp.cc keep=officeapp", "link officeapp keep=gsxoffice", "filetype gsxoffice S16", "echo done"]
    open(os.path.join(a.out, "BUILDOFFICE"), "w", newline="").write("\r".join(ol) + "\r"); files.append(("BUILDOFFICE", "B0", "0006"))
    # tgrid.exe with all of the core has grown too big for the System Loader ("Loader: Not found"): only what the Grids program links
    need = lambda t: linked("base", "story", "common", "grid", "formula", "func", "funcb", "edit", "ref") if t == "tgrid" else " ".join(o.lower() for o in objs)
    tl = []
    for t in ("tword", "tgrid", "tdeck", "tlayout", "tsect"):
        tl += ["echo compiling " + t, "compile %s.cc keep=%s" % (t, t), "link %s %s keep=%s.exe" % (t, need(t), t)]
    for t in ("tword", "tgrid", "tdeck", "tlayout", "tsect"):       # one test per session: TESTALL outgrows the shell
        one = ["compile %s.cc keep=%s" % (t, t), "link %s %s keep=%s.exe" % (t, need(t), t), "echo done"]
        nm = "B" + t.upper()
        open(os.path.join(a.out, nm), "w", newline="").write("\r".join(one) + "\r"); files.append((nm, "B0", "0006"))
    tl.append("echo done")
    open(os.path.join(a.out, "TESTALL"), "w", newline="").write("\r".join(tl) + "\r"); files.append(("TESTALL", "B0", "0006"))
    open(os.path.join(a.out, "COMPALL"), "w", newline="").write("\r".join(lines) + "\r")
    files.append(("COMPALL", "B0", "0006"))
    # Single-file variant per module so a failure in one does not hide the rest.
    open(os.path.join(a.out, "READ.ME"), "w", newline="").write(stage(open(os.path.join(ROOT, "ondevice", "README.md")).read()) if os.path.exists(os.path.join(ROOT, "ondevice", "README.md")) else "")
    files.append(("READ.ME", "04", "0000"))
    man = os.path.join(a.out, "manifest.txt")
    with open(man, "w") as m:
        # Everything goes in /SRC: a ProDOS root directory holds at most 51 entries and compile output fills it.
        m.write("dir /SRC\n")
        for n, t, x in files: m.write("file %s /SRC/%s %s %s\n" % (n, n, t, x))
    print("staged %d files in %s" % (len(files), a.out))
    if a.image:
        subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "mkprodos.py"), "--volume", a.volume, "--size", "8M",
                               "--manifest", man, "--out", a.image.replace(".2mg", ".po"), "--2mg", a.image])
        subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "mkprodos.py"), "--verify", a.image, "--list"])


if __name__ == "__main__":
    main()
