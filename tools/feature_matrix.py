#!/usr/bin/env python3
"""Map the reference apps' feature catalogs (WordCraft, GridCraft, DeckCraft) onto GSX release tiers.

  python3 tools/feature_matrix.py --craft-root DIR_WITH_wordcraft_gridcraft_deckcraft [--csv docs/feature-matrix.csv] [--summary]

Reads feature NAMES only (WordCraft crates/engine/src/catalog.rs; GridCraft and DeckCraft docs/parity-checklist.md).
Writes one CSV row per feature: app, tab/area, group, feature, craft id, tier, why. The rules below are the plan
(docs/feature-plan.md); change a rule, rerun, review the diff.

Tiers: shipped (in 0.1) | 0.2 ... 0.7, 1.0, 1.5 (planned release) | stretch (wanted, unscheduled) | host (done by the host bridge,
not on the IIgs) | preserved (not editable on the IIgs; the bridge round-trips it) | out (outside the locked scope or
needs an OS service the stock system lacks).
"""
import argparse, csv, collections, os, re, sys


def rules(table, tab, group, feat):
    for rt, rg, rf, tier, why in table:
        if re.fullmatch(rt, tab) and re.fullmatch(rg, group) and re.fullmatch(rf, feat, re.I): return tier, why
    return None


# ---- WordCraft -> GSX-Write.  (tab, group, feature) regexes; first match wins ----
WORD = [
 ("File", "Backstage", "Open|Save|Save As", "shipped", ""),
 ("File", "Backstage", "New|Close", "0.2", "File > New, close with unsaved-changes prompt"),
 ("File", "Backstage", "Print", "1.0", "Print Manager output is a 1.0 deliverable"),
 ("File", "Backstage", "Properties|New from Template|Save as Template|Personal Templates", "0.7", "document properties, template documents"),
 ("File", "Backstage", "Export PDF|Export Image", "host", "bridge/host export"),
 ("Quick Access", "Toolbar", "Undo|Redo", "shipped", ""),
 ("Home", "Clipboard", "Paste|Cut|Copy", "shipped", "Scrap Manager"),
 ("Home", "Clipboard", "Paste Keep Text Only|Paste Special", "0.3", "plain-text paste"),
 ("Home", "Clipboard", "Format Painter", "0.5", ""),
 ("Home", "Font", "Bold|Italic|Underline", "shipped", ""),
 ("Home", "Font", "Font|Font Size|Increase Font Size|Decrease Font Size|Clear All Formatting", "0.2", "bitmap fonts only; sizes the installed fonts offer"),
 ("Home", "Font", "Strikethrough|Subscript|Superscript|Text Highlight Color|Font Color|Change Case", "0.4", "synthetic styles; 16-colour palette"),
 ("Home", "Paragraph", "Center", "shipped", ""),
 ("Home", "Paragraph", "Align Left|Align Right", "0.2", ""),
 ("Home", "Paragraph", "Justify|Line and Paragraph Spacing|Decrease Indent|Increase Indent", "0.3", ""),
 ("Home", "Paragraph", "Bullets|Numbering|Show/Hide ¶|Show/Hide Paragraph Marks", "0.4", "single-level lists"),
 ("Home", "Paragraph", "Sort", "0.6", "shares the table sort"),
 ("Home", "Styles", ".*", "0.3", "style palette: paragraph and character styles"),
 ("Home", "Editing", "Find|Find Next|Find Previous|Replace|Replace All|Select All", "0.3", "Select All ships earlier"),
 ("Insert", "Pages", "Page Break", "0.4", ""),
 ("Insert", "Tables", "Insert Table", "0.4", "table cells already edit; creation dialog"),
 ("Insert", "Header & Footer", ".*", "0.6", "headers, footers, page numbers"),
 ("Insert", "Symbols", "Symbol", "0.5", "Mac OS Roman character palette"),
 ("Insert", "Illustrations", "Pictures", "stretch", "host converts to SHR; no decode on device"),
 ("Layout", "Page Setup", "Margins|Orientation|Size", "0.6", ""),
 ("Layout", "Page Setup", "Breaks", "0.4", ""),
 ("Layout", "Paragraph", "Indent|Spacing", "0.3", ""),
 ("References", "Footnotes", "Insert Footnote|Next Footnote|Show Notes", "0.5", "footnotes are stories in the core"),
 ("Review", "Proofing", "Word Count", "0.4", ""),
 ("Review", "Proofing", "Spelling & Grammar|Thesaurus", "1.5", "needs a dictionary that fits; 1.5 or later"),
 ("View", "Views", "Print Layout", "shipped", "the only view"),
 ("View", "Show", "Ruler", "0.5", ""),
 ("View", "Zoom", "Zoom|100%|Page Width", "0.5", ""),
 ("Table Layout", "Rows & Columns", "Insert Above|Insert Below|Insert Left|Insert Right|Delete Rows|Delete Columns|Delete Table|Delete Cells", "0.4", ""),
 ("Table Layout", "Merge", "Merge Cells|Split Cells", "0.4", ""),
 ("Table Layout", "Cell Size", "Row Height|Column Width|AutoFit", "0.4", ""),
 ("Table Layout", "Alignment", "Alignment", "0.4", ""),
 ("Table Layout", "Table", "Select Table|Select Row|Select Column|Select Cell", "0.4", ""),
 ("Table Layout", "Data", "Repeat Header Rows", "0.6", ""),
 ("Table Layout", "Data", "Sort|Formula", "0.6", "reuses the Grids engine"),
 ("Table Design", "Borders|Table Styles", ".*", "0.5", "simple borders and shading only"),
 ("Header & Footer", ".*", ".*", "0.6", ""),
 ("Editing", "Keyboard|Navigation", ".*", "0.2", "caret movement and typing; most ships in 0.1"),
 ("Editing", "Selection", "Select Word|Select Sentence|Select Paragraph", "shipped", ""),
 ("Editing", "Selection", ".*", "0.3", ""),
 ("Tools", "Views", "Full Screen View", "0.5", ""),
 # preserved: the bridge keeps these, the IIgs cannot edit them
 ("Review", "Comments|Tracking|Changes|Compare", ".*", "preserved", "track changes and comments are out of scope; kept by the bridge"),
 ("Insert", "Comments|Links|Illustrations|Text|Media|Add-ins", ".*", "preserved", "floating objects, fields, links: kept by the bridge"),
 ("SmartArt Design|Chart Design|Equation|Picture Format|Shape Format|Outlining|Read Mode", ".*", ".*", "preserved", "charts, equations, diagrams, pictures: out of scope"),
]

# ---- GridCraft -> GSX-Grids ----
GRID = [
 ("File", "File", "Open|Save|Save As", "shipped", ""),
 ("File", "File", "New|Close", "0.3", ""),
 ("File", "File", "Print", "1.0", "printing is a 1.0 deliverable"),
 ("File", "Info|Options", ".*", "0.7", ""),
 ("File", "Export", "CSV", "host", ""),
 ("File", "Export", ".*", "host", ""),
 ("Home", "Clipboard", "Cut|Copy|Paste", "0.3", "Scrap Manager as text"),
 ("Home", "Clipboard", "Paste Special", "0.5", "values only"),
 ("Home", "Font", "Bold|Italic|Underline", "0.3", ""),
 ("Home", "Font", "Font|Font Size|Increase Font Size|Decrease Font Size", "0.4", ""),
 ("Home", "Alignment", "Align Left|Center|Align Right|Merge & Center|Merge Cells|Unmerge Cells", "0.3", "merges already load"),
 ("Home", "Alignment", "Wrap Text|Increase Indent|Decrease Indent", "0.5", ""),
 ("Home", "Number", ".*", "0.3", "number format core exists; commands and a format dialog"),
 ("Home", "Styles", "Cell Styles|Format as Table", "0.6", ""),
 ("Home", "Cells", "Insert Sheet Rows|Insert Sheet Columns|Delete Sheet Rows|Delete Sheet Columns|Row Height|Column Width|Insert Cells|Delete Cells", "0.3", ""),
 ("Home", "Cells", "AutoFit Row Height|AutoFit Column Width|Hide & Unhide|Hide Rows|Hide Columns|Unhide Rows|Unhide Columns", "0.5", ""),
 ("Home", "Cells", "Insert Sheet|Delete Sheet|Rename Sheet|Move or Copy Sheet", "0.5", "multiple sheets"),
 ("Home", "Editing", "AutoSum|Fill Down|Fill Right|Clear All|Clear Formats|Clear Contents", "0.3", ""),
 ("Home", "Editing", "Sort & Filter|Sort A to Z|Sort Z to A|Custom Sort|Find & Select|Find|Replace|Go To", "0.4", ""),
 ("Home", "Editing", "Series|Fill Up|Fill Left", "0.6", ""),
 ("Insert", "Tables", "Table", "0.6", "shared table structure"),
 ("Insert", "Text", "Header & Footer", "0.7", ""),
 ("Page Layout", ".*", "Margins|Orientation|Size|Print Area|Print Titles|Breaks|Print Gridlines|Print Headings|Scale to Fit", "1.0", "page layout for printing"),
 ("Formulas", "Function Library", "Insert Function", "0.4", "function picker"),
 ("Formulas", "Function Library", ".*", "0.3", "see the function tiers in docs/feature-plan.md"),
 ("Formulas", "Defined Names", ".*", "0.6", ""),
 ("Formulas", "Calculation", ".*", "0.4", ""),
 ("Formulas", "Formula Auditing", "Show Formulas", "0.4", ""),
 ("Data", "Sort & Filter", ".*", "0.4", ""),
 ("Data", "Data Tools", "Remove Duplicates", "0.6", ""),
 ("Data", "Data Tools", "Text to Columns", "0.7", ""),
 ("Data", "Data Tools", "Data Validation", "0.7", ""),
 ("View", "Window", "Freeze Panes|Freeze Top Row|Freeze First Column|Unfreeze Panes", "0.5", ""),
 ("View", "Zoom|Show", ".*", "0.6", ""),
 ("View", "Workbook Views", "Normal", "shipped", ""),
 ("Table Design", ".*", ".*", "0.6", "banded rows, header row, total row"),
 ("Review|Chart Design|PivotTable Analyze|PivotTable Design|Format|Automate|Developer|Draw", ".*", ".*", "out", "outside the locked scope (charts, pivots, macros, ink, review tools)"),
 ("Insert", "Charts|Sparklines|Filters|Illustrations|Cell Controls", ".*", "out", "charts and pivots are out of scope"),
 ("Data", "Get & Transform Data|Queries & Connections|Forecast|Outline|Analysis|Data Types", ".*", "out", "outside the locked scope"),
 ("Page Layout", "Themes|Arrange|Sheet Options", ".*", "out", "themes and floating objects"),
]

# ---- DeckCraft -> GSX-Slides ----
DECK = [
 ("Files", "Native file format.*|Open PowerPoint.*|Save as PowerPoint.*", "host", "bridge"),
 ("Files", "New blank presentation|Document properties", "0.4", ""),
 ("Files", "Export.*|Save as template", "host", ""),
 ("Files", "Print.*", "1.0", "printing is a 1.0 deliverable"),
 ("Slides", "New slide by layout|Duplicate.*|Reorder.*|Delete.*|Slide layouts|Reset slide", "0.4", "slide list pane, not thumbnails"),
 ("Slides", "Slides from outline", "0.5", "core has gx_deck_from_outline"),
 ("Views", "Normal.*|Slide sorter.*|Slide show.*", "0.4", ""),
 ("Views", "Notes Page", "0.5", "notes stories exist in the core"),
 ("Slide show", "Start.*|Advance.*|Full.*|Navigation", "0.4", "full-screen show, key and click advance"),
 ("Transitions", ".*", "0.4", "kinds and direction already in the core and the bridge"),
 ("Masters & themes", ".*", "0.5", "one master, a few layouts"),
 ("Text", ".*", "0.4", "same story engine as Write"),
 ("Tables", ".*", "0.5", "same grid structure as Write"),
 ("Shapes", ".*", "0.6", "rectangle, ellipse, line only"),
 ("Format", ".*", "0.6", "fill and line, 16 colours"),
 ("Arrange", ".*", "0.6", "move, size, order"),
 ("Pictures", ".*", "stretch", "host converts to SHR"),
 ("Undo & clipboard", ".*", "0.4", ""),
 ("Application shell", "Keyboard shortcuts.*|Status bar.*|Quick Access.*", "0.4", ""),
 ("Application shell|Platforms.*|Automation.*|Draw|Review|Charts|SmartArt|Media|Animations", ".*", "out", "outside the locked scope or not stock GS/OS"),
]


# ---- planned for 0.2-0.5 and not built (checked against the 0.5 menus and key handlers). (app, group or area, feature, new tier) ----
# Grids and Slides undo (0.6) are not rows in the catalogs; see docs/feature-plan.md.
DEFERRED = [
 ("GSX-Write", "Keyboard", "Line Break|Tab|Tab Character|Delete Next Word", "0.6"),
 ("GSX-Write", "Keyboard", "Column Break|Move Paragraph Up|Move Paragraph Down|Promote|Demote", "0.7"),
 ("GSX-Write", "Keyboard", "Toggle Unicode Character|Spike|Insert Spike", "out"),
 ("GSX-Write", "Navigation", "Page Up|Page Down", "0.6"),
 ("GSX-Write", "Navigation", "Go Back", "0.7"),
 ("GSX-Write", "Font", "Clear All Formatting", "0.6"),
 ("GSX-Write", "Selection", "Extend Selection.*|Column Selection", "0.7"),
 ("GSX-Write", "Clipboard", "Paste Special", "0.7"),
 ("GSX-Write", "Editing", "Replace|Find Previous", "0.6"),
 ("GSX-Write", "Styles", "Heading 3", "0.6"),
 ("GSX-Write", "Styles", "Styles Gallery|Create a Style|Modify Style|New Documents.*|Update Style.*|Delete Style|Styles Pane|Style Inspector|Manage Styles|Apply Styles|Character Style", "0.7"),
 ("GSX-Write", "Rows & Columns", "Delete Cells", "0.7"),
 ("GSX-Write", "Table", "Select .*", "0.6"),
 ("GSX-Write", "Footnotes", "Next Footnote", "0.6"),
 ("GSX-Write", "Borders", "Border Painter", "0.7"),
 ("GSX-Write", "Table Styles", "Table Styles|New Table Style|Modify Table Style|Delete Table Style", "0.7"),
 ("GSX-Write", "Zoom", "Page Width", "0.6"),
 ("GSX-Grids", "Function Library", "Recently Used|Financial|Logical|Text|Date & Time|Lookup & Reference|Math & Trig|More Functions", "0.6"),
 ("GSX-Grids", "Alignment", "Merge & Center|Merge Cells|Unmerge Cells|Increase Indent|Decrease Indent", "0.6"),
 ("GSX-Grids", "Cells", "Insert Cells|Delete Cells", "0.7"),
 ("GSX-Grids", "Editing", "Clear All|Clear Formats", "0.6"),
 ("GSX-Grids", "Editing", "Custom Sort", "0.6"),
 ("GSX-Grids", "Sort & Filter", "Advanced", "0.7"),
 ("GSX-Slides", "Files", "Document properties", "0.7"),
 ("GSX-Slides", "Slides", ".*hide.*|Reset slide", "0.6"),
 ("GSX-Slides", "Text", "Spelling check|Thesaurus", "1.5"),
 ("GSX-Slides", "Text", "Picture bullets.*|Text outline.*|Text direction|AutoCorrect.*|Equations|Right-to-left.*|East Asian text", "out"),
 ("GSX-Slides", "Text", "Font, size.*|Font colour.*|Change case.*|Paragraph alignment.*|Bullets and numbering|Find and replace.*", "0.6"),
 ("GSX-Slides", "Text", "(?!In-place|Date/time).*", "0.7"),
 ("GSX-Slides", "Transitions", "Effect options.*|Advance on click.*", "0.6"),
 ("GSX-Slides", "Transitions", "Transition sounds|Morph", "out"),
 ("GSX-Slides", "Undo & clipboard", ".*", "0.6"),
 ("GSX-Slides", "Views", "Slide Sorter", "0.7"),
 ("GSX-Slides", "Masters & themes", "Browse themes.*|Designer.*", "out"),
 ("GSX-Slides", "Masters & themes", "(?!Header).*", "0.7"),
 ("GSX-Slides", "Tables", "Draw table|Table styles.*|Merge and split cells|Distribute.*|Cell fill.*", "0.7"),
 ("GSX-Slides", "Tables", "Insert/delete rows and columns", "0.6"),
]


# ---- approved order for the rest of 0.6 (docs/feature-plan.md): only these 0.6 rows stay, the rest are 0.7 ----
def stays_06(app, tab, group, feat):
    if app == "GSX-Write": return group == "Keyboard" and feat in ("Line Break", "Tab", "Tab Character")
    return app == "GSX-Slides" and tab not in ("Tables", "Transitions")


def defer(row):
    app, tab, group, feat, cid, tier, why = row
    if tier in ("0.2", "0.3", "0.4", "0.5"):
        for a, g, f, new in DEFERRED:
            if a == app and g == (group or tab) and re.fullmatch(f, feat, re.I):
                if new == "0.6" and not stays_06(app, tab, group, feat): new = "0.7"
                return app, tab, group, feat, cid, new, "not built in " + tier + (": outside what the machine can do well" if new == "out" else "; moved")
    if cid in ("table.summarizePivot", "table.insertSlicer"):   # approved 2026-12-22: pivots are out of scope
        return app, tab, group, feat, cid, "out", "charts and pivots are out of scope"
    if tier == "0.6" and not stays_06(app, tab, group, feat): return app, tab, group, feat, cid, "0.7", why
    return row


# ---- built after the tiers above were set (docs/0.7-scope.md, docs/0.7.2-scope.md): (app, feature regex, tier, note) ----
BUILT = [
 ("GSX-Write", "Multilevel List|Multilevel List Library|Change List Level|Show/Hide Marks|Tabs|Page Borders|Indent|Spacing", "0.7.2", ""),
 ("GSX-Write", "Date & Time", "0.7.2", "inserted as plain text"),
 ("GSX-Grids", "Format Painter|Strikethrough|Borders|Fill Color|Font Color|(Top|Middle|Bottom) Align|Conditional Formatting|Filter|Clear Filter|Number Format|Accounting Number Format|Row Height|Column Width|Replace", "0.7.2", ""),
 ("GSX-Grids", "Move or Copy Sheet", "0.7.2", "Copy Sheet"),
 ("GSX-Slides", "Date/time and slide number fields|Size and position|Nudge, duplicate with repeat offset|Find and replace, replace fonts|Solid fill and transparency", "0.7.2", ""),
 ("GSX-Slides", "Line colour, width, dash, compound, cap, join", "0.7.2", "no compound lines"),
 ("GSX-Slides", "Format Painter", "0.7.2", "Edit > Copy Format and Paste Format"),
]


def built(row):
    app, tab, group, feat, cid, tier, why = row
    for a, f, new, note in BUILT:
        if a == app and tab not in ("Picture Format", "Read Mode", "PivotTable Analyze") and re.fullmatch(f, feat): return app, tab, group, feat, cid, new, note
    if app == "GSX-Slides" and tier == "0.7" and "not built" in why: return app, tab, group, feat, cid, tier, ""
    return row


def word_rows(root):
    s = open(os.path.join(root, "wordcraft/crates/engine/src/catalog.rs")).read()
    body = s.split('pub const CATALOG: &str = "\\\n', 1)[1].split('";', 1)[0]
    for line in body.split("\n"):
        p = line.rstrip("\\").split("|")
        if len(p) >= 4: yield p[0], p[1], p[2], p[3]


def grid_rows(root):
    s = open(os.path.join(root, "gridcraft/docs/parity-checklist.md")).read()
    for sec in re.split(r"\n## ", s)[1:]:
        tab = sec.split(" (")[0].strip()
        for cid, name, grp in re.findall(r"- `([^`]+)` (.+?) \(([^)]*)\)\s*$", sec, re.M): yield tab, grp, name, cid


def deck_rows(root):
    s = open(os.path.join(root, "deckcraft/docs/parity-checklist.md")).read()
    for m in re.finditer(r"^\| ([^|]+) \| ([^|]+) \| (P\d) \|", s, re.M):
        if m.group(1).strip() not in ("Area",): yield m.group(1).strip(), "", re.sub(r"\s*\(.*", "", m.group(2).strip()), m.group(2).strip()[:60]


def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--craft-root", required=True)
    ap.add_argument("--csv"); ap.add_argument("--summary", action="store_true")
    a = ap.parse_args(); out = []
    for tab, grp, name, cid in word_rows(a.craft_root):
        r = rules(WORD, tab, grp, name) or ("out", "outside the locked scope (mail merge, ink, add-ins, cloud, accessibility tools)")
        out.append(("GSX-Write", tab, grp, name, cid, *r))
    for tab, grp, name, cid in grid_rows(a.craft_root):
        r = rules(GRID, tab, grp, name) or ("out", "outside the locked scope")
        out.append(("GSX-Grids", tab, grp, name, cid, *r))
    for area, grp, name, full in deck_rows(a.craft_root):
        tier, why = "out", "outside the locked scope"
        for ra, rf, t, w in DECK:
            if re.fullmatch(ra, area) and re.fullmatch(rf, name, re.I): tier, why = t, w; break
        out.append(("GSX-Slides", area, grp, name, "", tier, why))
    out = [built(defer(r)) for r in out]
    if a.csv:
        with open(a.csv, "w", newline="") as f:
            w = csv.writer(f); w.writerow(["app", "tab", "group", "feature", "craft_id", "gsx_tier", "note"]); w.writerows(out)
    if a.summary or not a.csv:
        cnt = collections.defaultdict(collections.Counter)
        for r in out: cnt[r[0]][r[5]] += 1
        order = ["shipped", "0.2", "0.3", "0.4", "0.5", "0.6", "0.7", "0.7.2", "1.0", "1.5", "stretch", "host", "preserved", "out"]
        print("| App | Features | " + " | ".join(order) + " |"); print("|---|---|" + "---|" * len(order))
        for app, c in cnt.items(): print("| %s | %d | " % (app, sum(c.values())) + " | ".join(str(c.get(t, 0)) for t in order) + " |")


if __name__ == "__main__":
    main()
