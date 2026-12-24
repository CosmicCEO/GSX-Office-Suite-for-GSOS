#!/usr/bin/env python3
"""GSX host bridge (MVP, Python standard library only).

  gsxbridge.py to-gsx   in.docx|xlsx|pptx|csv|txt  out.gsx
  gsxbridge.py from-gsx in.gsx  out.docx|xlsx|pptx|csv|txt
  add --craft (or set GSX_ENGINE=craft) to read and write docx/xlsx/pptx with the Craft libraries
  (bridge-rs/target/release/gsx-craft, see bridge-rs/README); csv/txt always use the built-in code.

Conversion goes OOXML <-> "gsxt" (see docs/gsxt.md) <-> GSX; the gsxt<->GSX step is the C tool
build/gsxconv, so all GSX serialisation is done by the same code that is tested on the host.
Everything that cannot be represented is listed in a loss report: printed, written next to the
output as <out>.loss.txt, and (to-gsx) embedded in the GSX file as an ancillary xRPT chunk.
"""
import os, re, struct, subprocess, sys, tempfile, zipfile
import xml.etree.ElementTree as ET
from xml.sax.saxutils import escape

HERE = os.path.dirname(os.path.abspath(__file__))
CONV = os.environ.get("GSXCONV", os.path.join(HERE, "..", "build", "gsxconv"))
TB, TI, TU = "\x02", "\x03", "\x04"

W = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
S = "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
A = "http://schemas.openxmlformats.org/drawingml/2006/main"
P = "http://schemas.openxmlformats.org/presentationml/2006/main"
R = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
PR = "http://schemas.openxmlformats.org/package/2006/relationships"


class Loss:
    def __init__(self): self.items = {}
    def add(self, cat, detail=""):
        self.items.setdefault((cat, detail), 0); self.items[(cat, detail)] += 1
    def lines(self):
        agg = {}
        for (c, d), n in self.items.items(): agg.setdefault(c, []).append((d, n))
        out = []
        for c in sorted(agg):
            tot = sum(n for _, n in agg[c]); ex = "; ".join(d for d, _ in agg[c][:3] if d)
            out.append(f"{c}: {tot}" + (f" ({ex})" if ex else ""))
        return out


def esc(s): return s.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r")
def unesc(s):
    out, i = [], 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s):
            i += 1; out.append({"t": "\t", "n": "\n", "r": "\r"}.get(s[i], s[i]))
        else: out.append(s[i])
        i += 1
    return "".join(out)
def q(ns, tag): return "{%s}%s" % (ns, tag)
def clean(s): return "".join(c for c in s if c in "\t\n" or ord(c) >= 32).replace("\x7f", "")


def run_conv(*args):
    if not os.path.exists(CONV): sys.exit(f"gsxconv not built: {CONV} (run `make build/gsxconv`)")
    p = subprocess.run([CONV, *args], capture_output=True, text=True, env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})
    losses = [l[6:] for l in p.stderr.splitlines() if l.startswith("LOSS: ")]
    if p.returncode: sys.exit("gsxconv failed: " + (p.stderr.strip() or str(p.returncode)))
    return losses


# ---------- GSX container: embed / read the loss report (xRPT, ancillary) ----------
MAGIC = b"\x89GSX\r\n\x1a\n"
def embed_report(path, lines):
    with open(path, "rb") as fh: data = fh.read()
    assert data[:8] == MAGIC and data[-8:-4] == b"ENDS", "unexpected GSX layout"
    payload = "\n".join(lines).encode("utf-8")
    assert len(payload) < (1 << 24)
    chunk = b"xRPT" + struct.pack("<I", len(payload)) + payload
    with open(path, "wb") as fh: fh.write(data[:-8] + chunk + data[-8:])

# ================= DOCX =================
M = "http://schemas.openxmlformats.org/officeDocument/2006/math"
MC = "http://schemas.openxmlformats.org/markup-compatibility/2006"
MATH = (q(M, "oMath"), q(M, "oMathPara"))
WRAPPERS = {q(W, t) for t in ("sdt", "sdtContent", "customXml", "smartTag", "dir", "bdo")}
# elements with no content of their own (or reported elsewhere)
QUIET = {q(W, t) for t in ("pPr", "rPr", "sdtPr", "sdtEndPr", "smartTagPr", "customXmlPr", "proofErr", "bookmarkEnd", "commentRangeStart",
                           "commentRangeEnd", "commentReference", "annotationRef", "permStart", "permEnd", "lastRenderedPageBreak",
                           "separator", "continuationSeparator", "softHyphen", "delText", "sectPr",
                           "moveFromRangeStart", "moveFromRangeEnd", "moveToRangeStart", "moveToRangeEnd")}

def docx_kids(el, loss):
    """children of el with wrappers opened and tracked changes accepted"""
    for ch in el:
        if ch.tag in WRAPPERS: yield from docx_kids(ch, loss)
        elif ch.tag in (q(W, "del"), q(W, "moveFrom")): loss.add("tracked-changes", "deletion dropped")
        elif ch.tag in (q(W, "ins"), q(W, "moveTo")): loss.add("tracked-changes", "insertion accepted"); yield from docx_kids(ch, loss)
        elif ch.tag not in QUIET: yield ch

def docx_drawing(el):
    """loss category of a drawing, picture or mc:AlternateContent"""
    uris = [g.get("uri", "") for g in el.iter(q(A, "graphicData"))]
    if any(u.endswith("/chart") or u.endswith("/chartex") for u in uris): return "charts"
    if any(u.endswith("/diagram") for u in uris): return "SmartArt diagrams"
    if el.tag == q(MC, "AlternateContent") or any("wordprocessing" in u for u in uris): return "shapes and text boxes"
    return "images"

def docx_marks(root, loss):
    """what hangs on properties rather than on content"""
    for el in root.iter():
        tag = el.tag
        if tag.startswith("{%s}" % W) and (tag.endswith("PrChange") or tag == q(W, "numberingChange")): loss.add("tracked-changes", "formatting change dropped")
        elif tag in (q(W, "pPr"), q(W, "trPr")):
            mark = el.find(q(W, "rPr")) if tag == q(W, "pPr") else el
            if mark is not None and any(c.tag in (q(W, "ins"), q(W, "del"), q(W, "moveFrom"), q(W, "moveTo")) for c in mark):
                loss.add("tracked-changes", "paragraph or row change not applied")
        elif tag == q(W, "sdt"): loss.add("content controls", "text kept")
        elif tag == q(W, "framePr"): loss.add("drop cap or frame", "")
        elif tag == q(W, "outlineLvl"): loss.add("outline level", "")

def docx_to_gsxt(path, loss):
    z = zipfile.ZipFile(path)
    root = ET.fromstring(z.read("word/document.xml"))
    names = z.namelist()
    for n, what in (("word/footnotes.xml", "footnotes"), ("word/comments.xml", "comments")):
        if n in names: loss.add(what, "dropped")
    if any(n.startswith("word/header") or n.startswith("word/footer") for n in names): loss.add("header/footer", "dropped")
    if any(n.startswith("word/media/") for n in names): loss.add("images", "dropped")
    styles = {}
    if "word/styles.xml" in names:
        for st in ET.fromstring(z.read("word/styles.xml")).iter(q(W, "style")):
            nm = st.find(q(W, "name"))
            if nm is not None: styles[st.get(q(W, "styleId"))] = nm.get(q(W, "val"))
    def style_name(ppr):
        sid = None
        if ppr is not None and ppr.find(q(W, "pStyle")) is not None: sid = ppr.find(q(W, "pStyle")).get(q(W, "val"))
        nm = (styles.get(sid, sid) or "").lower()
        if nm == "title": return "Title"
        if nm in ("heading 1", "heading1"): return "Heading 1"
        if nm in ("heading 2", "heading2"): return "Heading 2"
        if nm and nm not in ("normal", "default paragraph font"): loss.add("style", styles.get(sid, sid) or "")
        return "Normal"
    def on(rpr, tag):
        e = rpr.find(q(W, tag)) if rpr is not None else None
        return e is not None and e.get(q(W, "val"), "true") not in ("0", "false", "none")
    def para_text(p):
        out = []; state = [False, False, False]
        def face(b, i, u):
            nonlocal state
            for k, (cur, want, tg) in enumerate(zip(state, (b, i, u), (TB, TI, TU))):
                if cur != want: out.append(tg)
            state = [b, i, u]
        def walk(node):
            for ch in docx_kids(node, loss):
                if ch.tag == q(W, "r"):
                    rpr = ch.find(q(W, "rPr")); b, i, u = on(rpr, "b"), on(rpr, "i"), on(rpr, "u")
                    for c in ch:
                        if c.tag == q(W, "t"): face(b, i, u); out.append(clean(c.text or ""))
                        elif c.tag in (q(W, "tab"), q(W, "ptab")): out.append("\t")
                        elif c.tag in (q(W, "br"), q(W, "cr")): out.append("\x0b")
                        elif c.tag == q(W, "noBreakHyphen"): face(b, i, u); out.append("-")
                        elif c.tag in (q(W, "drawing"), q(W, "pict"), q(MC, "AlternateContent")): loss.add(docx_drawing(c), "inline")
                        elif c.tag == q(W, "object"): loss.add("embedded objects", "")
                        elif c.tag == q(W, "sym"): loss.add("symbols", "")
                        elif c.tag in (q(W, "footnoteReference"), q(W, "endnoteReference")): loss.add("footnotes", "reference")
                        elif c.tag in (q(W, "fldChar"), q(W, "instrText")): loss.add("fields", "")
                        elif c.tag not in QUIET: loss.add("content", c.tag.split("}")[-1])
                elif ch.tag == q(W, "hyperlink"): loss.add("links", "text kept"); walk(ch)
                elif ch.tag == q(W, "fldSimple"): loss.add("fields", ""); walk(ch)
                elif ch.tag in MATH: loss.add("equations", "dropped")
                elif ch.tag == q(W, "bookmarkStart"):
                    if ch.get(q(W, "name")) != "_GoBack": loss.add("bookmarks", "")      # _GoBack: Word's own cursor mark
                else: loss.add("content", ch.tag.split("}")[-1])
        walk(p); face(False, False, False)
        return "".join(out)
    def cell_paras(el):
        for x in docx_kids(el, loss):
            if x.tag == q(W, "p"): yield x
            elif x.tag == q(W, "tbl"):
                loss.add("table", "nested table flattened")
                for tr in docx_kids(x, loss):
                    if tr.tag == q(W, "tr"):
                        for tc in docx_kids(tr, loss):
                            if tc.tag == q(W, "tc"): yield from cell_paras(tc)
            elif x.tag in MATH: loss.add("equations", "dropped")
    lines = []
    docx_marks(root, loss)
    for el in docx_kids(root.find(q(W, "body")), loss):
        if el.tag == q(W, "p"):
            ppr = el.find(q(W, "pPr")); jc = ppr.find(q(W, "jc")) if ppr is not None else None
            align = "1" if jc is not None and jc.get(q(W, "val")) == "center" else ""
            if jc is not None and jc.get(q(W, "val")) not in (None, "center", "left", "start"): loss.add("alignment", jc.get(q(W, "val")))
            lines.append("P\t%s\t%s\t%s" % (style_name(ppr), align, esc(para_text(el))))
        elif el.tag == q(W, "tbl"):
            rows = [r for r in docx_kids(el, loss) if r.tag == q(W, "tr")]
            grid = [[c for c in docx_kids(r, loss) if c.tag == q(W, "tc")] for r in rows]
            ncols = max((len(cells) for cells in grid), default=0)
            if not rows or not ncols: continue
            lines.append("T\t%d\t%d" % (len(rows), ncols))
            for cells in grid:
                for c in range(ncols):
                    if c < len(cells):
                        cell = cells[c]
                        if cell.find(".//" + q(W, "gridSpan")) is not None or cell.find(".//" + q(W, "vMerge")) is not None: loss.add("table", "merged cells flattened")
                        lines.append("C\t" + esc(" ".join(para_text(p) for p in cell_paras(cell))))
                    else: lines.append("C\t")
        elif el.tag in MATH: loss.add("equations", "dropped")
        elif el.tag == q(W, "bookmarkStart"): loss.add("bookmarks", "")
        else: loss.add("block", el.tag.split("}")[-1])
    # Word needs a paragraph after a final table; it carries no content (the Rust bridge drops it too).
    if len(lines) >= 2 and lines[-1] == "P\tNormal\t\t" and lines[-2].startswith("C\t"):
        lines.pop()
    return "GSXT\t1\nfamily\tword\n" + "\n".join(lines) + "\n"

def gsxt_fields(line): return [unesc(f) for f in line.split("\t")]

def run_xml(text):
    """marked text -> list of <w:r> xml"""
    out, b, i, u, buf = [], False, False, False, []
    def flush():
        if not buf: return
        rpr = ("<w:b/>" if b else "") + ("<w:i/>" if i else "") + ('<w:u w:val="single"/>' if u else "")
        parts = "".join(buf); buf.clear()
        xml = ""
        for seg in re.split(r"(\t|\x0b)", parts):
            if seg == "\t": xml += "<w:tab/>"
            elif seg == "\x0b": xml += "<w:br/>"
            elif seg: xml += '<w:t xml:space="preserve">%s</w:t>' % escape(seg)
        out.append("<w:r>%s%s</w:r>" % ("<w:rPr>%s</w:rPr>" % rpr if rpr else "", xml))
    for ch in text:
        if ch in (TB, TI, TU):
            flush()
            if ch == TB: b = not b
            elif ch == TI: i = not i
            else: u = not u
        else: buf.append(ch)
    flush(); return "".join(out)

def gsxt_to_docx(gsxt, path):
    ns = 'xmlns:w="%s"' % W; body = []
    L = gsxt.split("\n"); idx = 2
    while idx < len(L):
        if not L[idx]: idx += 1; continue
        f = gsxt_fields(L[idx]); idx += 1
        if f[0] == "P":
            sid = {"Title": "Title", "Heading 1": "Heading1", "Heading 2": "Heading2"}.get(f[1])
            ppr = ("<w:pStyle w:val=\"%s\"/>" % sid if sid else "") + ('<w:jc w:val="center"/>' if len(f) > 2 and f[2] == "1" else "")
            body.append("<w:p>%s%s</w:p>" % ("<w:pPr>%s</w:pPr>" % ppr if ppr else "", run_xml(f[3] if len(f) > 3 else "")))
        elif f[0] == "T":
            rows, cols = int(f[1]), int(f[2]); t = ['<w:tbl><w:tblPr><w:tblBorders>' + "".join('<w:%s w:val="single" w:sz="4" w:space="0" w:color="000000"/>' % s for s in ("top", "left", "bottom", "right", "insideH", "insideV")) + '</w:tblBorders></w:tblPr><w:tblGrid>' + "<w:gridCol/>" * cols + "</w:tblGrid>"]
            for r in range(rows):
                t.append("<w:tr>")
                for c in range(cols):
                    cf = gsxt_fields(L[idx]); idx += 1
                    t.append("<w:tc><w:p>%s</w:p></w:tc>" % run_xml(cf[1] if len(cf) > 1 else ""))
                t.append("</w:tr>")
            t.append("</w:tbl><w:p/>"); body.append("".join(t))
    while body and body[-1] == "<w:p></w:p>": body.pop()
    doc = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:document %s><w:body>%s</w:body></w:document>' % (ns, "".join(body))
    styles = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:styles %s>' % ns +
      '<w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/></w:style>'
      '<w:style w:type="paragraph" w:styleId="Title"><w:name w:val="Title"/><w:basedOn w:val="Normal"/><w:pPr><w:jc w:val="center"/></w:pPr><w:rPr><w:b/><w:sz w:val="48"/></w:rPr></w:style>'
      '<w:style w:type="paragraph" w:styleId="Heading1"><w:name w:val="heading 1"/><w:basedOn w:val="Normal"/><w:rPr><w:b/><w:sz w:val="32"/></w:rPr></w:style>'
      '<w:style w:type="paragraph" w:styleId="Heading2"><w:name w:val="heading 2"/><w:basedOn w:val="Normal"/><w:rPr><w:b/><w:sz w:val="26"/></w:rPr></w:style></w:styles>')
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", '<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/><Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml"/></Types>')
        z.writestr("_rels/.rels", '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/officeDocument" Target="word/document.xml"/></Relationships>' % (PR, R))
        z.writestr("word/_rels/document.xml.rels", '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/styles" Target="styles.xml"/></Relationships>' % (PR, R))
        z.writestr("word/document.xml", doc); z.writestr("word/styles.xml", styles)

# ================= XLSX =================
BUILTIN_FMT = {0: "General", 1: "0", 2: "0.00", 3: "#,##0", 4: "#,##0.00", 9: "0%", 10: "0.00%",
               14: "m/d/yyyy", 15: "d-mmm-yy", 16: "d-mmm", 17: "mmm-yy", 18: "h:mm AM/PM", 19: "h:mm:ss AM/PM", 20: "h:mm", 21: "h:mm:ss", 22: "m/d/yyyy h:mm", 45: "mm:ss", 46: "[h]:mm:ss"}
def col_name(c):
    s = ""; c += 1
    while c: c, r = divmod(c - 1, 26); s = chr(65 + r) + s
    return s
def split_ref(ref):
    m = re.match(r"([A-Z]+)(\d+)$", ref); col = 0
    for ch in m.group(1): col = col * 26 + ord(ch) - 64
    return col - 1, int(m.group(2)) - 1

def xlsx_to_gsxt(path, loss):
    z = zipfile.ZipFile(path); names = z.namelist()
    sst = []
    if "xl/sharedStrings.xml" in names:
        for si in ET.fromstring(z.read("xl/sharedStrings.xml")).findall(q(S, "si")):
            sst.append("".join(t.text or "" for t in si.iter(q(S, "t"))))
    fmts = {}; xf_fmt = []
    if "xl/styles.xml" in names:
        st = ET.fromstring(z.read("xl/styles.xml"))
        for nf in st.iter(q(S, "numFmt")): fmts[int(nf.get("numFmtId"))] = nf.get("formatCode")
        cx = st.find(q(S, "cellXfs"))
        if cx is not None: xf_fmt = [int(x.get("numFmtId", "0")) for x in cx.findall(q(S, "xf"))]
    wb = ET.fromstring(z.read("xl/workbook.xml"))
    rels = {r.get("Id"): r.get("Target") for r in ET.fromstring(z.read("xl/_rels/workbook.xml.rels"))}
    if wb.find(q(S, "definedNames")) is not None: loss.add("defined-names", "dropped")
    out = []
    for sh in wb.find(q(S, "sheets")):
        tgt = rels[sh.get(q(R, "id"))]; tgt = tgt.lstrip("/"); tgt = tgt if tgt.startswith("xl/") else "xl/" + tgt
        out.append("S\t" + esc(sh.get("name")))
        root = ET.fromstring(z.read(tgt))
        for tag, what in (("conditionalFormatting", "conditional-formatting"), ("dataValidations", "data-validation"), ("drawing", "charts/drawings"), ("legacyDrawing", "comments")):
            if root.find(q(S, tag)) is not None: loss.add(what, sh.get("name"))
        cols = root.find(q(S, "cols"))
        if cols is not None:
            for c in cols:
                try: wch = float(c.get("width", "0"))
                except ValueError: continue
                for ci in range(int(c.get("min")) - 1, min(int(c.get("max")), 256)): out.append("W\t%d\t%d" % (ci, round(wch * 42)))   # ~5.25 pt per Excel char unit = 42 eighth-points
        for row in root.iter(q(S, "row")):
            for c in row.findall(q(S, "c")):
                ref = c.get("r"); t = c.get("t", "n"); v = c.find(q(S, "v")); f = c.find(q(S, "f")); val = v.text if v is not None and v.text is not None else None
                if t == "inlineStr": val = "".join(x.text or "" for x in c.iter(q(S, "t"))); t = "str"
                sxf = int(c.get("s", "0")); fid = xf_fmt[sxf] if sxf < len(xf_fmt) else 0
                code = fmts.get(fid, BUILTIN_FMT.get(fid))
                if fid and code is None: loss.add("number-format", "builtin id %d" % fid)
                elif code and code != "General":
                    if "[" in re.sub(r'"[^"]*"|\\.', "", code) and re.search(r"\[[hms]", code, re.I):
                        loss.add("number-format", "elapsed-time %s shown as number" % code)
                    else: out.append("F\t%s\t%s" % (ref, esc(code)))
                if f is not None and (f.text or f.get("t") == "shared"):
                    if f.get("t") in ("shared", "array") and not f.text: loss.add("formula", "shared formula body missing"); 
                    ftxt = "=" + (f.text or "")
                    cached = ""
                    if val is not None:
                        cached = {"n": "n:", "str": "s:", "b": "b:", "e": "e:", "s": "s:"}.get(t, "n:") + (sst[int(val)] if t == "s" else ("TRUE" if t == "b" and val == "1" else "FALSE" if t == "b" else val))
                    out.append("V\t%s\t%s\t%s" % (ref, esc(ftxt), esc(cached)))
                elif val is not None:
                    if t == "s": s = sst[int(val)]; out.append("V\t%s\t%s" % (ref, esc(("'" if re.match(r"^[='+\-.0-9]", s) or s.upper() in ("TRUE", "FALSE") else "") + s)))
                    elif t == "str": out.append("V\t%s\t%s" % (ref, esc(("'" if re.match(r"^[='+\-.0-9]", val) else "") + val)))
                    elif t == "b": out.append("V\t%s\t%s" % (ref, "TRUE" if val == "1" else "FALSE"))
                    elif t == "e": out.append("V\t%s\t%s" % (ref, esc("'" + val))); loss.add("error-value", val)
                    else: out.append("V\t%s\t%s" % (ref, val))
        mc = root.find(q(S, "mergeCells"))
        if mc is not None:
            for m in mc: out.append("M\t" + m.get("ref"))
    return "GSXT\t1\nfamily\tgrid\n" + "\n".join(out) + "\n"

# ---------- highlight rules and column filters (gsxt R, L, Q, K lines; see docs/gsxt.md) ----------
OP_GT, OP_LT, OP_BETWEEN, OP_EQ, OP_CONTAINS, OP_NOT = range(6)
def attr(s): return escape(clean(s), {'"': "&quot;"})
def quoted(s): return '"%s"' % s.replace('"', '""')
def literal(s): return re.sub(r"([~*?])", r"~\1", s)        # spreadsheet wildcards taken as themselves

def conditional_xml(sh, dxfs):
    out, total = [], len(sh["rules"])
    for i, (rng, op, fg, bg, a, b, na, nb) in enumerate(sh["rules"]):
        op = int(op); first = rng.split(":")[0]
        rgb = lambda h: "FF" + "".join(ch * 2 for ch in h.upper().zfill(3))
        d = "<dxf>"
        if fg: d += '<font><color rgb="%s"/></font>' % rgb(fg)
        if bg: d += '<fill><patternFill patternType="solid"><bgColor rgb="%s"/></patternFill></fill>' % rgb(bg)
        dxfs.append(d + "</dxf>")
        head = 'dxfId="%d" priority="%d"' % (len(dxfs) - 1, total - i)        # a later rule wins, as on the IIgs
        val = lambda n, s: n if n else quoted(s)
        if op == OP_EQ:
            rule = '<cfRule type="cellIs" operator="equal" %s><formula>%s</formula></cfRule>' % (head, escape(val(na, a)))
        elif op == OP_CONTAINS:
            f = "NOT(ISERROR(SEARCH(%s,%s)))" % (quoted(literal(a)), first)
            rule = '<cfRule type="containsText" operator="containsText" text="%s" %s><formula>%s</formula></cfRule>' % (attr(a), head, escape(f))
        else:        # written out, so that numbers meet only numbers and text only text
            kind = "ISNUMBER" if na else "ISTEXT"
            if op == OP_BETWEEN:
                lo, hi = sorted([na, nb], key=float) if na else sorted([a, b], key=str.upper)
                lo, hi = (lo, hi) if na else (quoted(lo), quoted(hi))
                test = "%s>=%s,%s<=%s" % (first, lo, first, hi)
            else: test = "%s%s%s" % (first, ">" if op == OP_GT else "<", val(na, a))
            rule = '<cfRule type="expression" %s><formula>%s</formula></cfRule>' % (head, escape("AND(%s(%s),%s)" % (kind, first, test)))
        out.append('<conditionalFormatting sqref="%s">%s</conditionalFormatting>' % (rng, rule))
    return "".join(out)

def custom_filter(q):
    """One <customFilter> for a condition, or None when it takes two (between)."""
    op, _, a, _, na, _ = q; op = int(op)
    if op == OP_CONTAINS: return '<customFilter operator="equal" val="%s"/>' % attr("*%s*" % literal(a))
    name = {OP_GT: "greaterThan", OP_LT: "lessThan", OP_EQ: "equal"}.get(op)
    return name and '<customFilter operator="%s" val="%s"/>' % (name, attr(na or literal(a)))

def auto_filter(sh):
    left = split_ref(sh["list"].split(":")[0])[0]; out = []
    for col, qs in sorted(sh["q"].items()):
        ops = [int(q[0]) for q in qs]; parts = []
        if len(qs) == 1 and ops[0] == OP_BETWEEN:
            _, _, a, b, na, nb = qs[0]
            lo, hi = sorted([na, nb], key=float) if na else sorted([a, b], key=str.upper)
            parts = ['<customFilter operator="greaterThanOrEqual" val="%s"/>' % attr(lo), '<customFilter operator="lessThanOrEqual" val="%s"/>' % attr(hi)]; both = True
        elif len(qs) <= 2 and OP_NOT not in ops and ops != [OP_EQ]:
            parts = [custom_filter(q) for q in qs]; both = len(qs) == 2 and qs[1][1] != "1"
            if None in parts: parts = []
        if parts: body = '<customFilters%s>%s</customFilters>' % (' and="1"' if both else "", "".join(parts))
        else:        # ticked values, and whatever a custom filter cannot say: the values that pass
            blank, values = sh["k"].get(col, (False, []))
            body = '<filters%s>%s</filters>' % (' blank="1"' if blank else "", "".join('<filter val="%s"/>' % attr(v) for v in values))
        out.append('<filterColumn colId="%d">%s</filterColumn>' % (col - left, body))
    return '<autoFilter ref="%s">%s</autoFilter>' % (sh["list"], "".join(out))

def filter_names(sheets):
    out = []
    for i, sh in enumerate(sheets):
        if not sh["list"]: continue
        a, b = ["$%s$%s" % re.match(r"([A-Z]+)(\d+)$", p).groups() for p in sh["list"].split(":")]
        ref = "'%s'!%s:%s" % (sh["name"].replace("'", "''"), a, b)
        out.append('<definedName name="_xlnm._FilterDatabase" localSheetId="%d" hidden="1">%s</definedName>' % (i, escape(ref)))
    return "<definedNames>%s</definedNames>" % "".join(out) if out else ""

def gsxt_to_xlsx(gsxt, path):
    sheets = []; fmts = {}; xfs = [0]; cur = None
    for line in gsxt.split("\n")[2:]:
        if not line: continue
        f = gsxt_fields(line)
        if f[0] == "S": cur = {"name": f[1], "cells": {}, "fmt": {}, "merges": [], "w": {}, "rules": [], "list": None, "q": {}, "k": {}, "hidden": set()}; sheets.append(cur)
        elif f[0] == "R": cur["rules"].append(f[1:])
        elif f[0] == "L": cur["list"] = f[1]
        elif f[0] == "Q": cur["q"].setdefault(int(f[1]), []).append(f[2:])
        elif f[0] == "K": cur["k"][int(f[1])] = (f[2] == "1", f[3:])
        elif f[0] == "H": cur["hidden"].add(int(f[1]) - 1)
        elif f[0] == "V": cur["cells"][split_ref(f[1])[::-1]] = f[2:]
        elif f[0] == "F": cur["fmt"][split_ref(f[1])[::-1]] = f[2]
        elif f[0] == "M": cur["merges"].append(f[1])
        elif f[0] == "W": cur["w"][int(f[1])] = int(f[2])
    fmt_ids = {}
    for sh in sheets:
        for code in sh["fmt"].values():
            if code not in fmt_ids and code not in BUILTIN_FMT.values(): fmt_ids[code] = 164 + len(fmt_ids)
    xf_list = [0]; xf_of = {}
    def xf_for(code):
        fid = fmt_ids.get(code) or {v: k for k, v in BUILTIN_FMT.items()}.get(code, 0)
        if fid not in xf_of: xf_of[fid] = len(xf_list); xf_list.append(fid)
        return xf_of[fid]
    sstl, ssti = [], {}
    def si(s):
        if s not in ssti: ssti[s] = len(sstl); sstl.append(s)
        return ssti[s]
    sheet_xml = []; dxfs = []
    for sh in sheets:
        rows = {}
        for (r, c), v in sh["cells"].items(): rows.setdefault(r, {})[c] = v
        for (r, c) in sh["fmt"]: rows.setdefault(r, {}).setdefault(c, None)
        for r in sh["hidden"]: rows.setdefault(r, {})
        x = ['<?xml version="1.0" encoding="UTF-8" standalone="yes"?><worksheet xmlns="%s">' % S]
        if sh["w"]: x.append("<cols>" + "".join('<col min="%d" max="%d" width="%.2f" customWidth="1"/>' % (c + 1, c + 1, max(w / 42.0, 1)) for c, w in sorted(sh["w"].items())) + "</cols>")
        x.append("<sheetData>")
        for r in sorted(rows):
            x.append('<row r="%d"%s>' % (r + 1, ' hidden="1"' if r in sh["hidden"] else ""))
            for c in sorted(rows[r]):
                v = rows[r][c]; ref = "%s%d" % (col_name(c), r + 1); sattr = ' s="%d"' % xf_for(sh["fmt"][(r, c)]) if (r, c) in sh["fmt"] else ""
                if v is None: x.append('<c r="%s"%s/>' % (ref, sattr))
                elif v[0].startswith("="):
                    cached = v[1] if len(v) > 1 else ""; t, cv = (cached[:1], cached[2:]) if cached[1:2] == ":" else ("", "")
                    tattr = {"s": ' t="str"', "b": ' t="b"', "e": ' t="e"'}.get(t, "")
                    if t == "b": cv = "1" if cv == "TRUE" else "0"
                    x.append('<c r="%s"%s%s><f>%s</f>%s</c>' % (ref, sattr, tattr, escape(v[0][1:]), "<v>%s</v>" % escape(cv) if cached else ""))
                elif v[0] in ("TRUE", "FALSE"): x.append('<c r="%s"%s t="b"><v>%d</v></c>' % (ref, sattr, v[0] == "TRUE"))
                else:
                    try: float(v[0]); isnum = not v[0].lower().startswith(("inf", "nan", "+")) and "%" not in v[0]
                    except ValueError: isnum = False
                    if isnum: x.append('<c r="%s"%s><v>%s</v></c>' % (ref, sattr, v[0]))
                    elif v[0].endswith("%") and re.match(r"^-?[\d.]+%$", v[0]): x.append('<c r="%s"%s><v>%s</v></c>' % (ref, sattr, repr(float(v[0][:-1]) / 100)))
                    else: x.append('<c r="%s"%s t="s"><v>%d</v></c>' % (ref, sattr, si(v[0][1:] if v[0].startswith("'") else v[0])))
            x.append("</row>")
        x.append("</sheetData>")
        if sh["list"]: x.append(auto_filter(sh))
        if sh["merges"]: x.append('<mergeCells count="%d">%s</mergeCells>' % (len(sh["merges"]), "".join('<mergeCell ref="%s"/>' % m for m in sh["merges"])))
        x.append(conditional_xml(sh, dxfs))
        x.append("</worksheet>"); sheet_xml.append("".join(x))
    styles = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><styleSheet xmlns="%s">' % S
    if fmt_ids: styles += '<numFmts count="%d">%s</numFmts>' % (len(fmt_ids), "".join('<numFmt numFmtId="%d" formatCode="%s"/>' % (i, escape(c, {'"': "&quot;"})) for c, i in fmt_ids.items()))
    styles += '<fonts count="1"><font><sz val="11"/><name val="Calibri"/></font></fonts><fills count="2"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill></fills><borders count="1"><border><left/><right/><top/><bottom/><diagonal/></border></borders><cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs>'
    styles += '<cellXfs count="%d">%s</cellXfs><cellStyles count="1"><cellStyle name="Normal" xfId="0" builtinId="0"/></cellStyles></styleSheet>' % (len(xf_list), "".join('<xf numFmtId="%d" fontId="0" fillId="0" borderId="0" xfId="0"%s/>' % (i, ' applyNumberFormat="1"' if i else "") for i in xf_list))
    if dxfs: styles = styles.replace("</styleSheet>", '<dxfs count="%d">%s</dxfs></styleSheet>' % (len(dxfs), "".join(dxfs)))
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        ct = '<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/><Override PartName="/xl/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml"/><Override PartName="/xl/sharedStrings.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sharedStrings+xml"/>'
        ct += "".join('<Override PartName="/xl/worksheets/sheet%d.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/>' % (i + 1) for i in range(len(sheets))) + "</Types>"
        z.writestr("[Content_Types].xml", ct)
        z.writestr("_rels/.rels", '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/officeDocument" Target="xl/workbook.xml"/></Relationships>' % (PR, R))
        z.writestr("xl/workbook.xml", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><workbook xmlns="%s" xmlns:r="%s"><sheets>%s</sheets>%s</workbook>' % (S, R, "".join('<sheet name="%s" sheetId="%d" r:id="rId%d"/>' % (escape(s["name"], {'"': "&quot;"}), i + 1, i + 1) for i, s in enumerate(sheets)), filter_names(sheets)))
        rel = "".join('<Relationship Id="rId%d" Type="%s/worksheet" Target="worksheets/sheet%d.xml"/>' % (i + 1, R, i + 1) for i in range(len(sheets)))
        rel += '<Relationship Id="rId%d" Type="%s/styles" Target="styles.xml"/><Relationship Id="rId%d" Type="%s/sharedStrings" Target="sharedStrings.xml"/>' % (len(sheets) + 1, R, len(sheets) + 2, R)
        z.writestr("xl/_rels/workbook.xml.rels", '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s">%s</Relationships>' % (PR, rel))
        for i, x in enumerate(sheet_xml): z.writestr("xl/worksheets/sheet%d.xml" % (i + 1), x)
        z.writestr("xl/styles.xml", styles)
        z.writestr("xl/sharedStrings.xml", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><sst xmlns="%s" count="%d" uniqueCount="%d">%s</sst>' % (S, len(sstl), len(sstl), "".join('<si><t xml:space="preserve">%s</t></si>' % escape(clean(s)) for s in sstl)))

# ================= PPTX =================
TRANS = {"cut": 1, "fade": 2, "dissolve": 2, "wipe": 3, "push": 4, "cover": 5, "pull": 6, "split": 7, "blinds": 8}
def pptx_to_gsxt(path, loss):
    z = zipfile.ZipFile(path); names = z.namelist()
    pres = ET.fromstring(z.read("ppt/presentation.xml"))
    rels = {r.get("Id"): r.get("Target") for r in ET.fromstring(z.read("ppt/_rels/presentation.xml.rels"))}
    out = []
    for sid in pres.find(q(P, "sldIdLst")):
        tgt = rels[sid.get(q(R, "id"))]; spath = "ppt/" + tgt if not tgt.startswith("/") else tgt[1:]
        root = ET.fromstring(z.read(spath)); title = []; body = []; sub = []
        for sp in root.iter(q(P, "sp")):
            ph = sp.find(".//" + q(P, "ph")); tx = sp.find(q(P, "txBody"))
            paras = []
            if tx is not None:
                for p in tx.findall(q(A, "p")):
                    paras.append("".join(clean(t.text or "") for t in p.iter(q(A, "t"))))
            typ = ph.get("type", "body") if ph is not None else None
            if typ in ("title", "ctrTitle"): title.append(" ".join(paras))
            elif typ == "subTitle": sub.extend(paras)
            elif typ in (None, "body", "obj") and any(paras):
                body.extend(paras)
                if typ is None: loss.add("shape-text", "non-placeholder text appended to body")
            elif typ in ("sldNum", "dt", "ftr"): loss.add("footer-placeholder", typ)
        for tag, what in (("pic", "images"), ("graphicFrame", "tables/charts"), ("grpSp", "groups"), ("cxnSp", "connectors")):
            n = len(list(root.iter(q(P, tag))))
            if n: loss.add(what, "%d" % n)
        if root.find(q(P, "timing")) is not None: loss.add("animations", "dropped")
        tr = root.find(q(P, "transition")); kind = 0; tdir = 0
        if tr is None: tr = next(root.iter(q(P, "transition")), None)     # inside mc:AlternateContent (PowerPoint, craft)
        if tr is not None:
            for ch in tr:
                nm = ch.tag.split("}")[1]
                if nm in ("AlternateContent",) or "}" in ch.tag and not ch.tag.startswith("{" + P + "}"): continue
                kind = TRANS.get(nm, 0)
                if not kind: loss.add("transition", nm)
                elif nm in ("wipe", "push", "cover", "pull"): tdir = {"r": 1, "u": 2, "d": 3}.get(ch.get("dir"), 0)
        lay = 0 if (sub or (title and not body)) else 1
        out.append("SLIDE\t%d\t%d\t500\t%d" % (lay, kind, tdir))
        if title: out.append("TITLE\t" + esc(" ".join(title)))
        if sub: out.append("SUB\t" + esc("\n".join(sub)))
        if body: out.append("BODY\t" + esc("\n".join(body)))
        rp = "ppt/slides/_rels/%s.rels" % os.path.basename(spath)
        if rp in names:
            for r in ET.fromstring(z.read(rp)):
                if r.get("Type", "").endswith("/notesSlide"):
                    np = os.path.normpath(os.path.join(os.path.dirname(spath), r.get("Target"))).replace("\\", "/")
                    nroot = ET.fromstring(z.read(np)); notes = []
                    for sp in nroot.iter(q(P, "sp")):
                        ph = sp.find(".//" + q(P, "ph"))
                        if ph is not None and ph.get("type") == "body":
                            notes += ["".join(t.text or "" for t in p.iter(q(A, "t"))) for p in sp.iter(q(A, "p"))]
                    if any(notes): out.append("NOTES\t" + esc("\n".join(notes)))
    if "ppt/slideMasters/slideMaster1.xml" in names: loss.add("master/theme", "replaced by GSX default master")
    return "GSXT\t1\nfamily\tdeck\n" + "\n".join(out) + "\n"

def gsxt_to_pptx(gsxt, path):
    slides = []
    for line in gsxt.split("\n")[2:]:
        if not line: continue
        f = gsxt_fields(line)
        if f[0] == "SLIDE": slides.append({"lay": f[1], "kind": int(f[2]) if len(f) > 2 else 0, "dir": int(f[4]) if len(f) > 4 else 0, "TITLE": "", "BODY": "", "SUB": "", "NOTES": None})
        elif slides and f[0] in ("TITLE", "BODY", "SUB", "NOTES"): slides[-1][f[0]] = f[1] if len(f) > 1 else ""
    NS = 'xmlns:a="%s" xmlns:r="%s" xmlns:p="%s"' % (A, R, P)
    def sp(i, name, typ, x, y, cx, cy, text, bullets=False):
        paras = "".join('<a:p><a:r><a:rPr lang="en-US" dirty="0"/><a:t>%s</a:t></a:r></a:p>' % escape(clean(t)) for t in (text.split("\n") if text else [""]))
        ph = '<p:ph type="%s"%s/>' % (typ, ' idx="1"' if typ in ("body", "subTitle") else "")
        return '<p:sp><p:nvSpPr><p:cNvPr id="%d" name="%s"/><p:cNvSpPr><a:spLocks noGrp="1"/></p:cNvSpPr><p:nvPr>%s</p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x="%d" y="%d"/><a:ext cx="%d" cy="%d"/></a:xfrm></p:spPr><p:txBody><a:bodyPr/><a:lstStyle/>%s</p:txBody></p:sp>' % (i, name, ph, x, y, cx, cy, paras)
    tree = lambda inner: '<p:cSld><p:spTree><p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>%s</p:spTree></p:cSld>' % inner
    TRN = {1: "<p:cut/>", 2: "<p:fade/>", 3: "<p:wipe/>", 4: "<p:push/>", 5: "<p:cover/>", 6: "<p:pull/>", 7: "<p:split/>", 8: "<p:randomBar/>"}
    has_notes = any(sl["NOTES"] for sl in slides)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        ct = '<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/ppt/presentation.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml"/><Override PartName="/ppt/slideMasters/slideMaster1.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slideMaster+xml"/><Override PartName="/ppt/slideLayouts/slideLayout1.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slideLayout+xml"/><Override PartName="/ppt/theme/theme1.xml" ContentType="application/vnd.openxmlformats-officedocument.theme+xml"/>'
        if has_notes: ct += '<Override PartName="/ppt/notesMasters/notesMaster1.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.notesMaster+xml"/><Override PartName="/ppt/theme/theme2.xml" ContentType="application/vnd.openxmlformats-officedocument.theme+xml"/>' + "".join('<Override PartName="/ppt/notesSlides/notesSlide%d.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.notesSlide+xml"/>' % (i + 1) for i, sl in enumerate(slides) if sl["NOTES"])
        ct += "".join('<Override PartName="/ppt/slides/slide%d.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slide+xml"/>' % (i + 1) for i in range(len(slides))) + "</Types>"
        z.writestr("[Content_Types].xml", ct)
        z.writestr("_rels/.rels", '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/officeDocument" Target="ppt/presentation.xml"/></Relationships>' % (PR, R))
        z.writestr("ppt/presentation.xml", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><p:presentation %s><p:sldMasterIdLst><p:sldMasterId id="2147483648" r:id="rId1"/></p:sldMasterIdLst>%s<p:sldIdLst>%s</p:sldIdLst><p:sldSz cx="9144000" cy="6858000"/><p:notesSz cx="6858000" cy="9144000"/></p:presentation>' % (NS, '<p:notesMasterIdLst><p:notesMasterId r:id="rId%d"/></p:notesMasterIdLst>' % (len(slides) + 2) if has_notes else "", "".join('<p:sldId id="%d" r:id="rId%d"/>' % (256 + i, i + 2) for i in range(len(slides)))))
        z.writestr("ppt/_rels/presentation.xml.rels", '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/slideMaster" Target="slideMasters/slideMaster1.xml"/>%s</Relationships>' % (PR, R, "".join('<Relationship Id="rId%d" Type="%s/slide" Target="slides/slide%d.xml"/>' % (i + 2, R, i + 1) for i in range(len(slides))) + ('<Relationship Id="rId%d" Type="%s/notesMaster" Target="notesMasters/notesMaster1.xml"/>' % (len(slides) + 2, R) if has_notes else "")))
        z.writestr("ppt/slideMasters/slideMaster1.xml", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><p:sldMaster %s>%s<p:clrMap bg1="lt1" tx1="dk1" bg2="lt2" tx2="dk2" accent1="accent1" accent2="accent2" accent3="accent3" accent4="accent4" accent5="accent5" accent6="accent6" hlink="hlink" folHlink="folHlink"/><p:sldLayoutIdLst><p:sldLayoutId id="2147483649" r:id="rId1"/></p:sldLayoutIdLst></p:sldMaster>' % (NS, tree("")))
        z.writestr("ppt/slideMasters/_rels/slideMaster1.xml.rels", '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/slideLayout" Target="../slideLayouts/slideLayout1.xml"/><Relationship Id="rId2" Type="%s/theme" Target="../theme/theme1.xml"/></Relationships>' % (PR, R, R))
        z.writestr("ppt/slideLayouts/slideLayout1.xml", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><p:sldLayout %s type="obj">%s</p:sldLayout>' % (NS, tree("")))
        z.writestr("ppt/slideLayouts/_rels/slideLayout1.xml.rels", '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/slideMaster" Target="../slideMasters/slideMaster1.xml"/></Relationships>' % (PR, R))
        clr = lambda n, v: '<a:%s><a:srgbClr val="%s"/></a:%s>' % (n, v, n)
        z.writestr("ppt/theme/theme1.xml", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><a:theme xmlns:a="%s" name="GSX"><a:themeElements><a:clrScheme name="GSX">%s</a:clrScheme><a:fontScheme name="GSX"><a:majorFont><a:latin typeface="Helvetica"/><a:ea typeface=""/><a:cs typeface=""/></a:majorFont><a:minorFont><a:latin typeface="Helvetica"/><a:ea typeface=""/><a:cs typeface=""/></a:minorFont></a:fontScheme><a:fmtScheme name="GSX"><a:fillStyleLst><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:fillStyleLst><a:lnStyleLst><a:ln w="9525"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln><a:ln w="9525"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln><a:ln w="9525"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln></a:lnStyleLst><a:effectStyleLst><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle></a:effectStyleLst><a:bgFillStyleLst><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:bgFillStyleLst></a:fmtScheme></a:themeElements></a:theme>' % (A, clr("dk1", "000000") + clr("lt1", "FFFFFF") + clr("dk2", "000000") + clr("lt2", "FFFFFF") + "".join(clr("accent%d" % i, "808080") for i in range(1, 7)) + clr("hlink", "0000FF") + clr("folHlink", "800080")))
        for i, s in enumerate(slides):
            shapes = []; n = 2
            if s["TITLE"] or s["lay"] == "0": shapes.append(sp(n, "Title", "ctrTitle" if s["lay"] == "0" else "title", 457200, 365125 if s["lay"] != "0" else 2130425, 8229600, 1325563, s["TITLE"])); n += 1
            if s["SUB"]: shapes.append(sp(n, "Subtitle", "subTitle", 457200, 3602038, 8229600, 1655762, s["SUB"])); n += 1
            if s["BODY"]: shapes.append(sp(n, "Content", "body", 457200, 1825625, 8229600, 4351338, s["BODY"])); n += 1
            trn = ""
            if s["kind"] in TRN:
                t = TRN[s["kind"]]
                if s["kind"] in (3, 4, 5, 6): t = t.replace("/>", ' dir="%s"/>' % "lrud"[min(s["dir"], 3)])
                trn = "<p:transition>%s</p:transition>" % t
            z.writestr("ppt/slides/slide%d.xml" % (i + 1), '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><p:sld %s>%s%s</p:sld>' % (NS, tree("".join(shapes)), trn))
            nrel = '<Relationship Id="rId2" Type="%s/notesSlide" Target="../notesSlides/notesSlide%d.xml"/>' % (R, i + 1) if s["NOTES"] else ""
            z.writestr("ppt/slides/_rels/slide%d.xml.rels" % (i + 1), '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/slideLayout" Target="../slideLayouts/slideLayout1.xml"/>%s</Relationships>' % (PR, R, nrel))
            if s["NOTES"]:
                body = '<p:sp><p:nvSpPr><p:cNvPr id="2" name="Notes"/><p:cNvSpPr><a:spLocks noGrp="1"/></p:cNvSpPr><p:nvPr><p:ph type="body" idx="1"/></p:nvPr></p:nvSpPr><p:spPr/><p:txBody><a:bodyPr/><a:lstStyle/>%s</p:txBody></p:sp>' % "".join('<a:p><a:r><a:rPr lang="en-US"/><a:t>%s</a:t></a:r></a:p>' % escape(clean(t)) for t in s["NOTES"].split("\n"))
                z.writestr("ppt/notesSlides/notesSlide%d.xml" % (i + 1), '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><p:notes %s>%s</p:notes>' % (NS, tree(body)))
                z.writestr("ppt/notesSlides/_rels/notesSlide%d.xml.rels" % (i + 1), '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/notesMaster" Target="../notesMasters/notesMaster1.xml"/><Relationship Id="rId2" Type="%s/slide" Target="../slides/slide%d.xml"/></Relationships>' % (PR, R, R, i + 1))
        if has_notes:
            z.writestr("ppt/notesMasters/notesMaster1.xml", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><p:notesMaster %s>%s<p:clrMap bg1="lt1" tx1="dk1" bg2="lt2" tx2="dk2" accent1="accent1" accent2="accent2" accent3="accent3" accent4="accent4" accent5="accent5" accent6="accent6" hlink="hlink" folHlink="folHlink"/></p:notesMaster>' % (NS, tree("")))
            z.writestr("ppt/notesMasters/_rels/notesMaster1.xml.rels", '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/theme" Target="../theme/theme2.xml"/></Relationships>' % (PR, R))
            z.writestr("ppt/theme/theme2.xml", z.read("ppt/theme/theme1.xml"))

# ================= CSV / TXT =================
def csv_to_gsxt(path, loss):
    import csv
    out = ["S\tSheet1"]
    with open(path, newline="", encoding="utf-8-sig") as fh:
        for r, row in enumerate(csv.reader(fh)):
            for c, v in enumerate(row):
                if v == "": continue
                risky = re.match(r"^[='+\-.0-9]", v) or v.upper() in ("TRUE", "FALSE")
                try: float(v); risky = False if not v.lower().startswith(("inf", "nan", "+")) else True
                except ValueError: pass
                if v.startswith("="): loss.add("csv-formula", "kept as text"); risky = True
                out.append("V\t%s%d\t%s" % (col_name(c), r + 1, esc(("'" + v) if risky and not re.match(r"^-?\d+(\.\d+)?$", v) else v)))
    return "GSXT\t1\nfamily\tgrid\n" + "\n".join(out) + "\n"
def txt_to_gsxt(path, loss):
    out = []
    for line in open(path, encoding="utf-8-sig").read().splitlines():
        out.append("P\tNormal\t\t" + esc(clean(line)))
    return "GSXT\t1\nfamily\tword\n" + "\n".join(out) + "\n"

# ================= driver =================
CRAFT_BIN = os.path.join(HERE, "..", "bridge-rs", "target", "release", "gsx-craft")
USE_CRAFT = os.environ.get("GSX_ENGINE") == "craft"

CRAFT_LOSS_DETAIL = {"master/theme": "replaced by GSX default master"}

def craft(*args):
    if not os.path.exists(CRAFT_BIN): sys.exit("craft engine requested but %s is not built (cd bridge-rs && cargo build --release)" % CRAFT_BIN)
    r = subprocess.run([CRAFT_BIN, *args], capture_output=True, text=True)
    if r.returncode: sys.exit("gsx-craft: " + (r.stderr.strip() or "failed"))
    return r.stdout

def craft_to_gsxt(sub, src, loss):
    """gsx-craft <docx|xlsx|pptx>2gsxt: split its trailing LOSS lines (key<TAB>count) into the loss report."""
    keep = []
    for l in craft(sub, src).split("\n"):
        if l.startswith("LOSS\t"):
            f = l.split("\t"); loss.items[(f[1], CRAFT_LOSS_DETAIL.get(f[1], ""))] = int(f[2]) if len(f) > 2 and f[2].isdigit() else 1
        else: keep.append(l)
    return "\n".join(keep)

def to_gsx(src, dst):
    ext = os.path.splitext(src)[1].lower(); loss = Loss()
    if USE_CRAFT and ext in (".docx", ".xlsx", ".pptx"): g = craft_to_gsxt(ext[1:] + "2gsxt", src, loss)
    elif ext == ".docx": g = docx_to_gsxt(src, loss)
    elif ext == ".xlsx": g = xlsx_to_gsxt(src, loss)
    elif ext == ".pptx": g = pptx_to_gsxt(src, loss)
    elif ext == ".csv": g = csv_to_gsxt(src, loss)
    elif ext == ".txt": g = txt_to_gsxt(src, loss)
    else: sys.exit("unsupported input type " + ext)
    with tempfile.TemporaryDirectory() as td:
        t = os.path.join(td, "x.gsxt")
        with open(t, "w", encoding="utf-8", newline="") as fh: fh.write(g)
        for l in run_conv("import", t, dst):
            cat, _, d = l.partition(": "); loss.add(cat, d)
    lines = loss.lines()
    if lines: embed_report(dst, lines)
    return lines

def from_gsx(src, dst):
    ext = os.path.splitext(dst)[1].lower(); loss = Loss()
    with tempfile.TemporaryDirectory() as td:
        t = os.path.join(td, "x.gsxt")
        for l in run_conv("export", src, t):
            cat, _, d = l.partition(": "); loss.add(cat, d)
        with open(t, encoding="utf-8", newline="") as fh: g = fh.read()
    fam = g.split("\n")[1]
    ok = {".docx": "family\tword", ".xlsx": "family\tgrid", ".pptx": "family\tdeck"}
    if USE_CRAFT and ok.get(ext) == fam:
        with tempfile.TemporaryDirectory() as td:
            t = os.path.join(td, "x.gsxt")
            with open(t, "w", encoding="utf-8", newline="") as fh: fh.write(g)
            craft("gsxt2" + ext[1:], t, dst)
        if ext == ".xlsx" and re.search(r"(?m)^[RL]\t", g): loss.add("conditional formatting and column filters", "not written by the Craft engine")
    elif ext == ".docx" and fam == "family\tword": gsxt_to_docx(g, dst)
    elif ext == ".xlsx" and fam == "family\tgrid": gsxt_to_xlsx(g, dst)
    elif ext == ".pptx" and fam == "family\tdeck": gsxt_to_pptx(g, dst)
    elif ext == ".txt" and fam == "family\tword": open(dst, "w", encoding="utf-8").write("\n".join(gsxt_fields(l)[3] if l.startswith("P\t") else "" for l in g.split("\n")[2:]).replace(TB, "").replace(TI, "").replace(TU, ""))
    elif ext == ".csv" and fam == "family\tgrid":
        import csv
        cells = {}
        for l in g.split("\n")[2:]:
            f = gsxt_fields(l)
            if f[0] == "S" and cells: break
            if f[0] == "V":
                c, r = split_ref(f[1]); v = f[2]
                if v.startswith("="): v = f[3][2:] if len(f) > 3 and f[3][1:2] == ":" else ""
                elif v.startswith("'"): v = v[1:]
                cells[(r, c)] = v
        with open(dst, "w", newline="", encoding="utf-8") as fh:
            w = csv.writer(fh)
            for r in range(max((k[0] for k in cells), default=-1) + 1): w.writerow([cells.get((r, c), "") for c in range(max(k[1] for k in cells) + 1)])
    else: sys.exit("cannot convert %s content (%s) to %s" % (os.path.basename(src), fam.split("\t")[1], ext))
    return loss.lines()

def main(argv):
    global USE_CRAFT
    if "--craft" in argv: USE_CRAFT = True; argv = [a for a in argv if a != "--craft"]
    if len(argv) != 4 or argv[1] not in ("to-gsx", "from-gsx"): print(__doc__); return 2
    lines = (to_gsx if argv[1] == "to-gsx" else from_gsx)(argv[2], argv[3])
    if lines:
        print("Loss report:"); [print("  " + l) for l in lines]
        with open(argv[3] + ".loss.txt", "w") as fh: fh.write("\n".join(lines) + "\n")
    else: print("No loss.")
    return 0

if __name__ == "__main__": sys.exit(main(sys.argv))
