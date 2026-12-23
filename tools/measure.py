#!/usr/bin/env python3
"""Time redraws of the three apps at 2.8 MHz in cidergs-headless, and compare with a saved baseline.

  measure.py VOLUME.2mg OUTDIR write|grids|slides|all [--runs 3] [--save FILE.json] [--compare FILE.json]

VOLUME is a release volume (GSX.OFFICE). A time is from the input to the last screen change, in emulated
seconds. One fresh emulator session per app and run. Screenshots of the first run are kept in OUTDIR; look at
them, because a fast wrong screen also measures well. Emulator times only, not real hardware.
Paths come from options or the environment: CGH_DIR, CGH_ROM, CGH_BOOT_DISK, CGH_ORCA_DISK.
"""
import argparse, json, os, statistics, sys

ZOOM_BOX, START_SHOW, SLIDE_2 = (636, 65), (574, 39), (67, 119)      # 640x400 screen pixels
RIGHT_ARROW = 0x3C                               # ADB key code


def key(c): return lambda m: m.type(c, nowait=True)
def click(p): return lambda m: m.click(*p)


# (label, action, pixels to ignore). The ignore count hides a blinking caret.
SCRIPTS = {
    "write":  ("GSXWRITE", [("keystroke", key("a"), 100), ("return", key("\r"), 60), ("repaint", click(ZOOM_BOX), 60)]),
    "grids":  ("GSXGRIDS", [("arrow", lambda m: m.key(RIGHT_ARROW), 60), ("type", key("1"), 30),
                            ("return", key("\r"), 60), ("repaint", click(ZOOM_BOX), 60)]),
    "slides": ("GSXSLIDES", [("select", click(SLIDE_2), 200), ("show", click(START_SHOW), 60), ("next", key(" "), 60)]),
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


def timed(m, act, ignore):
    """Seconds from act to the last change, or None when nothing changed or it never settled."""
    m.mark()
    act(m)
    r = m.watch(max=60 * 120, quiet=300, ignore=ignore)
    return None if r["last"] < 0 or not r["settled"] else r["last"] / 60.0


def one_run(a, app, shots):
    from cgh import Cgh
    from orca import Orca
    program, steps = SCRIPTS[app]
    disks = {"s7d1": a.boot_disk, "s7d2": a.orca_disk, "s7d3": a.volume}
    times = {}
    with Cgh(rom=a.rom, disks=disks, speed=3) as m:
        o = Orca(m).start(); m.speed(3, zip_mhz=128); o.clear()
        m.type(":GSX.OFFICE:%s" % program)
        m.speed(2)
        times["launch"] = timed(m, key("\r"), 60)
        if shots: m.png(os.path.join(shots, "%s-launch.png" % app))
        for label, act, ignore in steps:
            times[label] = timed(m, act, ignore)
            if shots: m.png(os.path.join(shots, "%s-%s.png" % (app, label)))
    return times


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("volume"); ap.add_argument("outdir"); ap.add_argument("app", choices=[*SCRIPTS, "all"])
    ap.add_argument("--runs", type=int, default=3); ap.add_argument("--save"); ap.add_argument("--compare")
    for name, env in (("cgh", "CGH_DIR"), ("rom", "CGH_ROM"), ("boot-disk", "CGH_BOOT_DISK"), ("orca-disk", "CGH_ORCA_DISK")):
        ap.add_argument("--" + name, default=os.environ.get(env), required=env not in os.environ)
    a = ap.parse_args()
    sys.path.insert(0, os.path.join(a.cgh, "tools"))
    os.makedirs(a.outdir, exist_ok=True)
    result = {}
    for app in (SCRIPTS if a.app == "all" else [a.app]):
        runs = [one_run(a, app, a.outdir if k == 0 else None) for k in range(a.runs)]
        for label in runs[0]:
            got = [r[label] for r in runs if r[label] is not None]
            t = {"median": round(statistics.median(got), 2) if got else None,
                 "spread": round(max(got) - min(got), 2) if got else None, "runs": len(got)}
            result["%s.%s" % (app, label)] = t
            print("%-18s %s s  (spread %s, %d of %d)" % (app + "." + label, t["median"], t["spread"], t["runs"], a.runs), flush=True)
    if a.save: json.dump(result, open(a.save, "w"), indent=1, sort_keys=True)
    if a.compare: print("\n".join(compare(json.load(open(a.compare)), result)))


if __name__ == "__main__":
    main()
