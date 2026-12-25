#!/usr/bin/env python3
"""Scripted screen tests for the three apps in cidergs-headless. Fails when a screen differs from the saved one.

  screens.py VOLUME.2mg OUTDIR [scenario ...] [--save]

VOLUME is a release volume (GSX.OFFICE). tests/screens.json holds one hash per screenshot (no images in the repo).
--save records the current screens: look at every picture in OUTDIR before you commit the hashes. After a failure,
compare OUTDIR/<name>.png with the picture from a good run. Paths come from options or the environment:
CGH_DIR, CGH_ROM, CGH_BOOT_DISK, CGH_ORCA_DISK. Emulator only, not real hardware.
"""
import argparse, hashlib, json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
GOLDEN = os.path.join(os.path.dirname(HERE), "tests", "screens.json")


# 640x400 screen pixels
def cell(col, row):
    """Centre of a Grids cell in the BUDGET sample, columns B and up, rows 2 and down."""
    return 133 + 64 * (ord(col) - ord("B")), 159 + 24 * (row - 2)


def settle(m, quiet=180):
    """Wait until only something as small as a caret still changes."""
    m.mark()
    if not m.watch(max=60 * 120, quiet=quiet, ignore=100)["settled"]:
        raise AssertionError("the screen never settled")


def menu(x, item):
    """Choose item number `item` (0 = first) of the menu whose title is at x."""
    def act(m):
        y = 38 + 24 * item
        m.cmd("mouse", x=x, y=7); m.run(frames=10)
        m.cmd("mouse", x=x, y=7, button=True); m.run(seconds=3)
        m.cmd("mouse", x=x, y=y, button=True); m.run(seconds=1)
        m.cmd("mouse", x=x, y=y, button=False)
    return act


def click(p): return lambda m: m.click(*p)
def arrows(code, n):                             # ADB key code, one at a time so each scroll is drawn
    def act(m):
        for _ in range(n): m.key(code); m.run(seconds=1)
    return act
def keys(s): return lambda m: m.type(s)
def apple(c): return lambda m: m.hotkey(c, apple=True)
def park(m): m.cmd("mouse", x=639, y=399)        # the pointer out of the picture, so that two shots can be equal
def pick(x, item):
    def act(m): menu(x, item)(m); park(m)
    return act
def twice(x, item):                              # a View item off and on again: all of the window is drawn anew
    def act(m): menu(x, item)(m); settle(m); pick(x, item)(m)
    return act
def again(act): return lambda m: (act(m), settle(m), act(m))
def edit_header(m): pick(475, 6)(m); settle(m); m.type("Top line")
def shade(m): pick(212, 11)(m); m.run(seconds=3); m.type("\r")
def number(y):                                   # Slides: numbering on or off for the paragraph at y
    def act(m): m.click(400, y); settle(m); pick(293, 5)(m)
    return act
def double(m, n):
    m.type("a\r")
    for _ in range(n):
        for k in "acvv": m.hotkey(k, apple=True); settle(m)
    park(m)
def low(act):                                    # a header has no table: its commands once wrote through a null pointer
    def checked(m):
        was = m.peek(0, 0x100)[5]; act(m); settle(m)
        if m.peek(0, 0x100)[5] != was: raise AssertionError("bank 0 was written")
    return checked


# name: (program, [(shot name, action)]). The first shot is the app just opened.
SCENARIOS = {
    "write-type": ("GSXWRITE", [("typed", keys("Hello\r"))]),
    "write-scroll": ("GSXWRITE", [("returns", keys("\r" * 12)), ("back", keys("\x7f" * 3 + "end"))]),
    # A full relayout and repaint. It once overflowed the stack and left the window undrawn, with every suite passing.
    "write-zoom": ("GSXWRITE", [("typed", keys("Hello\r")), ("zoomed", click((636, 65))), ("back", click((636, 65)))]),
    "write-nodoc": ("GSXWRITE", [("closed", apple("w")), ("menu", menu(310, 0)), ("typed", keys("a\r\x7f")), ("new", apple("n"))]),
    "grids-type": ("GSXGRIDS", [("value", lambda m: (m.click(*cell("B", 3)), m.type("500\r"))),
                                ("formula", lambda m: (m.click(*cell("C", 2)), m.type("=B2*2\r")))]),
    # a scroll draws only what moved into view: "repainted" (Calculate Now) must show the same picture
    "grids-scroll": ("GSXGRIDS", [("down", arrows(0x3D, 12)), ("repainted", apple("k")),
                                  ("right", arrows(0x3C, 10)), ("again", apple("k"))]),
    "grids-nodoc": ("GSXGRIDS", [("closed", apple("w")), ("menu", menu(310, 0)), ("new", apple("n"))]),
    "slides-show": ("GSXSLIDES", [("show", apple("g")), ("next", keys(" "))]),
    # the panel's drop-downs: open one, then choose a line
    "write-panel": ("GSXWRITE", [("list", click((53, 39))), ("chosen", click((28, 90)))]),
    "grids-panel": ("GSXGRIDS", [("list", click((148, 39))), ("chosen", click((165, 178)))]),
    "slides-panel": ("GSXSLIDES", [("list", click((63, 39))), ("chosen", click((60, 90))), ("undone", apple("z"))]),
    "write-hidden": ("GSXWRITE", [("off", menu(118, 6)), ("on", menu(118, 6))]),
    # what a command on the paragraph with the caret leaves on the screen must be what "repainted" draws
    "write-pars": ("GSXWRITE", [("typed", lambda m: (park(m), m.type("Seven words are here for the lines. " * 5))), ("justified", apple("j")), ("repainted", twice(118, 11)),
                                ("bordered", pick(212, 10)), ("repainted2", twice(118, 11)), ("shaded", shade), ("repainted3", twice(118, 11))]),
    # to row 27700 of the window, then past 32767: drawing below 16383 once crashed
    "write-long": ("GSXWRITE", [("long", lambda m: double(m, 7)), ("typed", keys("The end")), ("returned", keys("\rabc")), ("scrolled", again(click((634, 112)))), ("clicked", lambda m: (m.click(300, 200), m.type("Z"), park(m))),
                                ("redrawn", twice(118, 11)), ("longer", lambda m: double(m, 1)), ("more", keys("x")),
                                ("undone", lambda m: [(m.hotkey("z", apple=True), settle(m)) for _ in range(3)]), ("repainted", twice(118, 11))]),
    # past line 861, where an int index wrapped: "typed" is on the last line and must look the same drawn anew
    "write-lines": ("GSXWRITE", [("lines", lambda m: (m.hotkey("a", apple=True), pick(372, 0)(m), settle(m), m.type("a"), double(m, 6), [m.hotkey(k, apple=True) for k in "ac" + "v" * 14])),
                                 ("typed", keys("The end")), ("repainted", twice(118, 11))]),
    # the line below a table: typing there once wiped the table's bottom line
    "write-table": ("GSXWRITE", [("below", lambda m: (m.click(634, 340), settle(m), m.click(300, 276), m.type("yes"), park(m))), ("repainted", twice(118, 11))]),
    "write-header": ("GSXWRITE", [("typed", edit_header), ("bordered", low(pick(212, 10))), ("shaded", low(shade)), ("left", keys("\x1b"))]),
    "write-about": ("GSXWRITE", [("typed", keys("Hello")), ("asked", pick(22, 0)), ("cancelled", keys("\x1b")), ("more", keys(" again"))]),
    # two equal steps are two steps: "undone" must be the picture of "typed"
    "grids-twice": ("GSXGRIDS", [("typed", lambda m: (m.click(*cell("B", 2)), m.type("1300\r"), settle(m), m.click(*cell("B", 2)), park(m))), ("inserted", again(pick(296, 0))),
                                 ("undone", again(apple("z"))), ("untyped", apple("z"))]),
    # a result in larger letters is drawn again without its neighbours: "repainted" (Calculate Now) must show the same picture
    "grids-big": ("GSXGRIDS", [("sized", lambda m: (m.click(*cell("B", 4)), settle(m), pick(204, 11)(m), settle(m), pick(204, 11)(m))), ("typed", lambda m: (m.click(*cell("B", 3)), m.type("500\r"), park(m))),
                               ("repainted", apple("k"))]),
    "slides-numbers": ("GSXSLIDES", [("slide", click((80, 119))), ("first", number(172)), ("second", number(195)), ("third", number(218)), ("off", number(172)),
                                     ("undone", apple("z")), ("repainted", twice(121, 0))]),
    "slides-nodoc": ("GSXSLIDES", [("closed", apple("w")), ("menu", menu(310, 0)), ("new", apple("n"))]),
}


def picture_hash(m, path):
    """Save the screen to path and hash the 640x400 picture. A blinking caret gives two pictures: sample a whole
    second and keep the smallest, so both phases give the same answer."""
    import struct, zlib
    seen = []
    for _ in range(6):
        m.png(path)
        d = open(path, "rb").read(); i = d.index(b"IDAT")
        raw = zlib.decompress(d[i + 4:i + 4 + struct.unpack(">I", d[i - 4:i])[0]])
        row = 1 + 704 * 3
        seen.append(b"".join(raw[y * row + 97:y * row + 2017] for y in range(32, 432)))
        m.run(frames=10)
    return hashlib.sha256(min(seen)).hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("volume"); ap.add_argument("outdir"); ap.add_argument("scenario", nargs="*")
    ap.add_argument("--save", action="store_true")
    for name, env in (("cgh", "CGH_DIR"), ("rom", "CGH_ROM"), ("boot-disk", "CGH_BOOT_DISK"), ("orca-disk", "CGH_ORCA_DISK")):
        ap.add_argument("--" + name, default=os.environ.get(env), required=env not in os.environ)
    a = ap.parse_args()
    unknown = set(a.scenario) - set(SCENARIOS)
    if unknown: ap.error("unknown scenario: %s (have: %s)" % (", ".join(unknown), ", ".join(SCENARIOS)))
    sys.path.insert(0, os.path.join(a.cgh, "tools"))
    from cgh import Cgh
    from orca import Orca
    os.makedirs(a.outdir, exist_ok=True)
    golden = json.load(open(GOLDEN)) if os.path.exists(GOLDEN) else {}
    failed = []
    for name in a.scenario or SCENARIOS:
        program, steps = SCENARIOS[name]
        disks = {"s7d1": a.boot_disk, "s7d2": a.orca_disk, "s7d3": a.volume}
        with Cgh(rom=a.rom, disks=disks, speed=3) as m:     # one session each (L-038)
            o = Orca(m).start(); m.speed(3, zip_mhz=128); o.clear()
            m.type(":GSX.OFFICE:%s\r" % program); settle(m, quiet=600)
            for shot, act in [("open", None)] + steps:
                if act: act(m); settle(m)
                key = "%s-%s" % (name, shot)
                got = picture_hash(m, os.path.join(a.outdir, key + ".png"))
                if a.save: golden[key] = got
                state = "saved" if a.save else "ok" if golden.get(key) == got else "NEW" if key not in golden else "DIFFERENT"
                if state in ("NEW", "DIFFERENT"): failed.append(key)
                print("%-22s %s" % (key, state), flush=True)
    if a.save: json.dump(golden, open(GOLDEN, "w"), indent=1, sort_keys=True)
    if failed: sys.exit("%d screen(s) differ or are new: %s" % (len(failed), ", ".join(failed)))


if __name__ == "__main__":
    main()
