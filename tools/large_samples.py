#!/usr/bin/env python3
"""Make the large fictional samples for the speed gate, and a release volume that holds them.

  large_samples.py VOLUME.2mg OUTDIR      writes OUTDIR/large.2mg: VOLUME plus BIGPLAN, BIGGRID and BIGDECK

They are for measuring only and are not shipped. The text and numbers follow from the tables below, without random
numbers, so every run gives the same bytes.
  BIGPLAN  Write: the PLAN sample (137 paragraphs, 12 tables)
  BIGGRID  Grids: a yearly budget, 3 sheets. Two reach row 93 of the 99 rows the app shows; every month figure feeds
           a row total, a group subtotal, a grand total and the third sheet
  BIGDECK  Slides: 40 slides with five bullets and speaker notes, a talk of about 40 minutes
"""
import os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import mkprodos

GROUPS = ["Orchard trials", "Robot build", "Vision software", "Gripper bench", "Field service", "Sales", "Office", "Safety"]
ITEMS = ["Wages", "Contract help", "Parts", "Tools", "Travel", "Fuel and power", "Rent", "Insurance", "Training", "Repairs"]
MONTHS = "Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec".split()
FIRST, LAST = 4, 91                                # rows of the groups: ten items and a subtotal each
WHO = ["The crew lead", "Each robot", "The growers", "A second operator", "The field team", "Our bench rig", "The scheduler"]
DOES = ["checks", "records", "compares", "reports", "repeats", "measures", "plans", "reviews"]
WHAT = ["the fruit count per tree", "every row before noon", "the gripper wear", "battery use on slopes", "the cost of a lost day",
        "bruising after harvest", "spare parts on site", "the weather window", "training for new staff"]
WHEN = ["in the first week", "at the end of the day", "before the next block", "with the grower present", "for two seasons"]
TOPICS = ["Trial plan", "Field results", "Cost per tree", "Service calls", "Safety record", "Next season", "Hiring", "Parts supply"]


def grid():
    out = ["GSXT\t1", "family\tgrid"]

    def put(ref, value, number=False):
        out.append("V\t%s\t%s" % (ref, value))
        if number: out.append("F\t%s\t#,##0" % ref)

    for n, sheet in enumerate(("Budget", "Actual")):
        out.append("S\t" + sheet)
        out.extend(["W\t0\t960"] + ["W\t%d\t400" % c for c in range(1, 14)])
        put("A1", "Kestrelune Robotics, %s by month (fictional)" % sheet.lower())
        for c, head in enumerate(["Item"] + MONTHS + ["Year"]): put("%c3" % (65 + c), head)
        row = FIRST
        for g, group in enumerate(GROUPS):
            for i, item in enumerate(ITEMS):
                put("A%d" % row, item)
                for m in range(12): put("%c%d" % (66 + m, row), 200 + (g * 131 + i * i * 37 + m * 53 + n * (m * 7 + i * 11)) % 900, True)
                put("N%d" % row, "=SUM(B%d:M%d)" % (row, row), True)
                row += 1
            put("A%d" % row, group + ", total")
            for c in range(13): put("%c%d" % (66 + c, row), "=SUM(%c%d:%c%d)" % (66 + c, row - 10, 66 + c, row - 1), True)
            row += 1
        assert row == LAST + 1
        put("A93", "All groups")
        for c in range(13): put("%c93" % (66 + c), "=" + "+".join("%c%d" % (66 + c, FIRST + 10 + 11 * g) for g in range(8)), True)
    out.extend(["S\tCompare", "W\t0\t1200"])
    for c, head in enumerate(["Group", "Budget", "Actual", "Difference"]): put("%c1" % (65 + c), head)
    for g, group in enumerate(GROUPS + ["All groups"]):
        r, src = g + 2, FIRST + 10 + 11 * g if g < 8 else 93
        put("A%d" % r, group)
        put("B%d" % r, "=Budget!N%d" % src, True); put("C%d" % r, "=Actual!N%d" % src, True); put("D%d" % r, "=C%d-B%d" % (r, r), True)
    return "\n".join(out) + "\n"


def deck(slides=40):
    def say(k): return "%s %s %s %s" % (WHO[k % 7], DOES[k % 8], WHAT[k % 9], WHEN[k % 5])      # repeats after 2,520
    out = ["GSXT\t1", "family\tdeck", "SLIDE\t0\t2\t500\t0", "TITLE\tKestrelune field report", "SUB\tA fictional talk\\nMade for measuring GSX Office"]
    for s in range(1, slides):
        out.append("SLIDE\t1\t%d\t500\t%d" % (2 + s % 7, s % 4))
        out.append("TITLE\t%s, part %d" % (TOPICS[s % 8], 1 + s // 8))
        out.append("BODY\t" + "\\n".join(say(s * 8 + b) for b in range(5)))
        out.append("NOTES\t" + ". ".join(say(s * 8 + b) for b in range(5, 8)) + ".")
    return "\n".join(out) + "\n"


def volume(release, outdir):
    """A copy of the release volume with the large samples in its top folder. Returns its path."""
    work = os.path.join(outdir, "large"); os.makedirs(work, exist_ok=True)
    conv = os.path.join(ROOT, "build", "gsxconv")
    subprocess.check_call(["make", "-s", "-C", ROOT, "build/gsxconv"], stderr=subprocess.DEVNULL)
    _, _, files = mkprodos.verify(release)
    for name, text in (("BIGGRID", grid()), ("BIGDECK", deck())):
        with open(os.path.join(work, name + ".gsxt"), "w") as f: f.write(text)
        done = subprocess.run([conv, "import", name + ".gsxt", name + ".gsx"], cwd=work, stderr=subprocess.PIPE, text=True)
        if done.returncode or "LOSS" in done.stderr: sys.exit("%s: %s" % (name, done.stderr))
        files.append(("/" + name, 0xF2 if name == "BIGGRID" else 0xF3, 2 if name == "BIGGRID" else 3, open(os.path.join(work, name + ".gsx"), "rb").read()))
    files.append(("/BIGPLAN", 0xF1, 1, next(d for p, _, _, d in files if p == "/SAMPLES/PLAN")))
    with open(os.path.join(work, "manifest.txt"), "w") as f:
        for i, (path, kind, aux, data) in enumerate(files):
            with open(os.path.join(work, "file%d" % i), "wb") as g: g.write(data)
            f.write("file file%d %s %02X %04X\n" % (i, path, kind, aux))
    out = os.path.join(outdir, "large.2mg")
    subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "mkprodos.py"), "--volume", "GSX.OFFICE", "--size", "4M", "--manifest",
                           os.path.join(work, "manifest.txt"), "--out", os.path.join(work, "large.po"), "--2mg", out], stdout=subprocess.DEVNULL)
    return out


if __name__ == "__main__":
    if len(sys.argv) != 3: sys.exit(__doc__)
    print(volume(*sys.argv[1:]))
