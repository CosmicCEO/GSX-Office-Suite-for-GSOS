#!/usr/bin/env python3
"""Time redraws of the three apps at 2.8 MHz in cidergs-headless, and compare with a saved baseline.

  measure.py VOLUME.2mg OUTDIR write|grids|slides|write-large|grids-large|slides-large|gate|all
             [--runs 3] [--save FILE.json] [--compare FILE.json]

VOLUME is a release volume (GSX.OFFICE). A time is from the input to the last screen change, in emulated
seconds. One fresh emulator session per app and run. Screenshots of the first run are kept in OUTDIR; look at
them, because a fast wrong screen also measures well. Emulator times only, not real hardware.
"gate" runs the three -large cases: the speed gate of docs/feature-plan.md, on the samples of large_samples.py.
A median over its limit is marked MISS and the exit status is 1. "open" is the time until the document area (not the
scroll bars) shows its last change, so work finished later while idle does not count.
Changes of a few pixels are ignored to hide the caret, so an app can still be busy when a time ends: Write's scroll step
shows its text at 0.37 s but holds the scroll arrow until 1.2 s.
Paths come from options or the environment: CGH_DIR, CGH_ROM, CGH_BOOT_DISK, CGH_ORCA_DISK.
"""
import argparse, json, os, statistics, struct, sys, tempfile, zlib

import large_samples

ZOOM_BOX, SLIDE_2 = (636, 65), (67, 119)      # 640x400 screen pixels
RIGHT_ARROW, DOWN_ARROW = 0x3C, 0x3D             # ADB key codes
LINE_DOWN, PAGE_DOWN = (637, 363), (637, 345)    # the vertical scroll bar's arrow, and the grey area above it


def key(c): return lambda m: m.type(c, nowait=True)
def click(p): return lambda m: m.click(*p)
def twice(p): return lambda m: m.click(*p, count=2)
def apple(c): return lambda m: m.hotkey(c, apple=True)
def tap(code): return lambda m: m.key(code)


def hold(x, item):
    """Open the menu whose title is at x and point at item number `item` (0 = first); let_go then chooses it."""
    def act(m):
        m.cmd("mouse", x=x, y=7); m.run(frames=10)
        m.cmd("mouse", x=x, y=7, button=True); m.run(seconds=3)
        m.cmd("mouse", x=x, y=38 + 24 * item, button=True); m.run(seconds=1)
    return act


def let_go(x, item): return lambda m: m.cmd("mouse", x=x, y=38 + 24 * item, button=False)


# (label, action, pixels to ignore). The ignore count hides a blinking caret.
SCRIPTS = {
    "write":  ("GSXWRITE", [("keystroke", key("a"), 100), ("return", key("\r"), 60), ("repaint", click(ZOOM_BOX), 60)]),
    "grids":  ("GSXGRIDS", [("arrow", lambda m: m.key(RIGHT_ARROW), 60), ("type", key("1"), 30),
                            ("return", key("\r"), 60), ("repaint", click(ZOOM_BOX), 60)]),
    "slides": ("GSXSLIDES", [("select", click(SLIDE_2), 200), ("show", lambda m: m.hotkey("g", apple=True), 60), ("next", key(" "), 60)]),
}

# The speed gate, seconds: a click or keystroke, one scroll step, an edit or format, open to the first screen.
KEY, SCROLL, EDIT, OPEN = 0.5, 1.0, 2.0, 10.0
CELLS_MENU = 288
# (label, action, limit). Label None: a step that only gets the next one ready.
GATE = {
    "write-large": ("GSXWRITE", "BIGPLAN", [
        ("scroll", click(LINE_DOWN), SCROLL), ("page", click(PAGE_DOWN), SCROLL)] + [(None, click(PAGE_DOWN), None)] * 4 + [
        ("click", click((200, 170)), KEY), ("key", key("a"), KEY), ("return", key("\r"), EDIT), ("undo", apple("z"), EDIT),
        (None, twice((200, 170)), None), ("bold", apple("b"), EDIT),
        ("cell-click", click((420, 300)), KEY), ("cell-key", key("1"), KEY),
        (None, apple("a"), None), ("cell-bold", apple("b"), EDIT), (None, click((200, 170)), None),
        ("select-all", apple("a"), KEY), ("bold-all", apple("b"), EDIT), ("undo-all", apple("z"), EDIT)]),
    "grids-large": ("GSXGRIDS", "BIGGRID", [
        ("scroll", click(LINE_DOWN), SCROLL), ("page", click(PAGE_DOWN), SCROLL),
        ("click", click((250, 275)), KEY), ("arrow", tap(RIGHT_ARROW), KEY), ("key", key("1"), KEY), ("return", key("\r"), EDIT),
        ("bold", apple("b"), EDIT), ("undo", apple("z"), EDIT),
        (None, hold(CELLS_MENU, 0), None), ("insert-row", let_go(CELLS_MENU, 0), EDIT)]),
    "slides-large": ("GSXSLIDES", "BIGDECK", [
        ("click", click((80, 359)), KEY), ("scroll", tap(DOWN_ARROW), SCROLL),
        ("text-click", click((400, 250)), KEY), ("first-key", key("a"), KEY), ("key", key("b"), KEY), ("return", key("\r"), EDIT),
        ("select-all", apple("a"), KEY), ("bold", apple("b"), EDIT), ("undo", apple("z"), EDIT),
        ("new-slide", apple("m"), EDIT), ("undo-slide", apple("z"), EDIT)]),
}


def compare(base, now, tolerance=0.05, floor=0.1):
    """Lines for every time, marked when it moved by more than tolerance and more than floor seconds."""
    out = []
    for name, t in sorted(now.items()):
        old = base.get(name, {}).get("median")
        if old is None or t["median"] is None:
            out.append("%-18s %s -> %s" % (name, old, t["median"])); continue
        d = t["median"] - old
        mark = "" if abs(d) <= max(floor, old * tolerance) else (" SLOWER" if d > 0 else " faster")
        out.append("%-18s %6.2f -> %6.2f s%s" % (name, old, t["median"], mark))
    return out


assert compare({"a": {"median": 10.0}, "b": {"median": 1.0}}, {"a": {"median": 11.0}, "b": {"median": 1.04}}) == \
    ["a                   10.00 ->  11.00 s SLOWER", "b                    1.00 ->   1.04 s"]


def late(result):
    """Names of the gate times over their limit or never seen."""
    limits = {"%s.%s" % (app, s[0]): s[2] for app, g in GATE.items() for s in [("open", None, OPEN)] + g[2] if s[0]}
    return [name for name, t in result.items() if name in limits and (t["median"] is None or t["median"] > limits[name])]


assert late({"write-large.open": {"median": 10.0}, "write-large.key": {"median": 0.51}, "write.launch": {"median": 99.0}}) == ["write-large.key"]


def timed(m, act, ignore, still=300):
    """Seconds from act to the last change, or None when nothing changed or it never settled."""
    m.mark()
    act(m)
    r = m.watch(max=60 * 120 + 4 * still, quiet=still, ignore=ignore)
    return None if r["last"] < 0 or not r["settled"] else r["last"] / 60.0


STILL = 60 * 240       # frames: a slow command can leave the screen still for over a minute before it draws


def document_area(m):
    """The pixels inside the document window, without its title, scroll bars and the button panel. Relies on cgh's
    own PNG writer: one IDAT, no row filters."""
    with tempfile.TemporaryDirectory() as d:
        m.png(os.path.join(d, "s.png")); data = open(os.path.join(d, "s.png"), "rb").read()
    i = data.index(b"IDAT")
    raw = zlib.decompress(data[i + 4:i + 4 + struct.unpack(">I", data[i - 4:i])[0]])
    return b"".join(raw[y * 2113 + 1 + 3 * (32 + 12):y * 2113 + 1 + 3 * (32 + 624)] for y in range(32 + 78, 32 + 374))


def first_screen(m, act, ignore=100):
    """Seconds from act to the last change in the document area, to a tenth. Changes elsewhere do not count."""
    before, frame, last = document_area(m), 0, 0
    act(m)
    while frame - last < STILL:
        m.mark(); frame += 6
        if m.watch(max=6, quiet=6, ignore=0)["first"] < 0: continue
        now = document_area(m)
        if sum(now[x:x + 3] != before[x:x + 3] for x in range(0, len(now), 3)) > ignore: before, last = now, frame
    return last / 60.0 if last else None


def one_run(a, app, shots):
    from cgh import Cgh
    from orca import Orca
    program, document, steps = GATE[app] if app in GATE else (SCRIPTS[app][0], None, SCRIPTS[app][1])
    disks = {"s7d1": a.boot_disk, "s7d2": a.orca_disk, "s7d3": a.large if document else a.volume}
    times = {}
    with Cgh(rom=a.rom, disks=disks, speed=3) as m:
        o = Orca(m).start(); m.speed(3, zip_mhz=128)
        if document: o.run("prefix :GSX.OFFICE")               # the folder the Open dialog starts in
        o.clear()
        m.type(":GSX.OFFICE:%s" % program)
        if document:
            m.type("\r"); m.run(seconds=20)
            m.hotkey("o", apple=True); m.run(seconds=8); m.type(document); m.run(seconds=3)
        m.speed(2)
        start = "open" if document else "launch"
        times[start] = first_screen(m, key("\r")) if document else timed(m, key("\r"), 60)
        if shots: m.png(os.path.join(shots, "%s-%s.png" % (app, start)))
        for label, act, x in steps:                            # x: pixels to ignore, or for the gate the limit
            t = timed(m, act, 100, STILL) if document else timed(m, act, x)
            if not label: continue
            times[label] = t
            if shots: m.png(os.path.join(shots, "%s-%s.png" % (app, label)))
    return times


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("volume"); ap.add_argument("outdir"); ap.add_argument("app", choices=[*SCRIPTS, *GATE, "gate", "all"])
    ap.add_argument("--runs", type=int, default=3); ap.add_argument("--save"); ap.add_argument("--compare")
    for name, env in (("cgh", "CGH_DIR"), ("rom", "CGH_ROM"), ("boot-disk", "CGH_BOOT_DISK"), ("orca-disk", "CGH_ORCA_DISK")):
        ap.add_argument("--" + name, default=os.environ.get(env), required=env not in os.environ)
    a = ap.parse_args()
    sys.path.insert(0, os.path.join(a.cgh, "tools"))
    os.makedirs(a.outdir, exist_ok=True)
    result = {}
    apps = {"all": [*SCRIPTS, *GATE], "gate": [*GATE]}.get(a.app, [a.app])
    if any(app in GATE for app in apps): a.large = large_samples.volume(a.volume, a.outdir)
    for app in apps:
        runs = [one_run(a, app, a.outdir if k == 0 else None) for k in range(a.runs)]
        for label in runs[0]:
            got = [r[label] for r in runs if r[label] is not None]
            t = {"median": round(statistics.median(got), 2) if got else None,
                 "spread": round(max(got) - min(got), 2) if got else None, "runs": len(got)}
            result["%s.%s" % (app, label)] = t
            name = app + "." + label
            print("%-24s %s s  (spread %s, %d of %d)%s" % (name, t["median"], t["spread"], t["runs"], a.runs, "  MISS" if late({name: t}) else ""), flush=True)
    if a.save: json.dump(result, open(a.save, "w"), indent=1, sort_keys=True)
    if a.compare: print("\n".join(compare(json.load(open(a.compare)), result)))
    if late(result): sys.exit("speed gate: %d of %d times over the limit" % (len(late(result)), sum(n.split(".")[0] in GATE for n in result)))


if __name__ == "__main__":
    main()
