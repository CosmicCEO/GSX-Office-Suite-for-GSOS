#!/usr/bin/env python3
"""Bridge interop tests. Needs build/gsxconv. Uses python-docx/openpyxl/python-pptx as independent
reference implementations when installed (the bridge itself needs only the stdlib)."""
import os, subprocess, sys, tempfile, unittest, zipfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "bridge"))
import gsxbridge as B
try:
    import docx, openpyxl, pptx
    HAVE = True
except ImportError:
    HAVE = False

def conv(*a): return subprocess.run([B.CONV, *a], capture_output=True, text=True, env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})

class T(unittest.TestCase):
    def setUp(self): self.td = tempfile.TemporaryDirectory(); self.d = self.td.name
    def tearDown(self): self.td.cleanup()
    def p(self, n): return os.path.join(self.d, n)

    def test_gsxt_roundtrip_stable(self):
        for fam, body in (("word", "P\tTitle\t1\t\x02Hi\x02 there\nP\tNormal\t\ta\\tb\nT\t1\t2\nC\tx\nC\t\x03y\x03\n"),
                          ("grid", "S\tS1\nV\tA1\t1.5\nV\tA2\t=A1*2\t\nF\tA2\t0.00\nM\tC1:D2\n"),
                          ("deck", "SLIDE\t1\t3\t500\t2\nTITLE\tT\nBODY\ta\\nb\nNOTES\tn\n")):
            g = "GSXT\t1\nfamily\t%s\n%s" % (fam, body)
            open(self.p("a.gsxt"), "w", newline="").write(g)
            self.assertEqual(conv("import", self.p("a.gsxt"), self.p("a.gsx")).returncode, 0)
            self.assertEqual(conv("export", self.p("a.gsx"), self.p("b.gsxt")).returncode, 0)
            self.assertEqual(conv("import", self.p("b.gsxt"), self.p("b.gsx")).returncode, 0)
            self.assertEqual(conv("export", self.p("b.gsx"), self.p("c.gsxt")).returncode, 0)
            self.assertEqual(open(self.p("b.gsxt")).read(), open(self.p("c.gsxt")).read(), fam)   # export is a fixed point

    def test_xlsx_rules_and_filters(self):
        import xml.etree.ElementTree as ET
        g = ("GSXT\t1\nfamily\tgrid\nS\tData\nV\tA1\tItem\nV\tB1\tCost\nV\tA2\tapple\nV\tB2\t5\nV\tA3\tpear\nV\tB3\t12\nV\tA4\tfig\nV\tB4\t20\n"
             "R\tB2:B4\t0\tF00\t\t10\t\nR\tB2:B4\t2\t\t0F0\t30\t1\nR\tA2:A4\t1\t00F\tFF0\tg\t\nR\tA2:A4\t4\tF00\t\ta*\t\n"
             "L\tA1:B4\t1\nQ\t0\t5\t0\tfig\t\nQ\t1\t0\t0\t4\t\nQ\t1\t3\t1\t20\t\n")
        open(self.p("a.gsxt"), "w", newline="").write(g)
        self.assertEqual(conv("import", self.p("a.gsxt"), self.p("a.gsx")).returncode, 0)
        self.assertEqual(conv("export", self.p("a.gsx"), self.p("b.gsxt")).returncode, 0)
        out = open(self.p("b.gsxt")).read()
        self.assertIn("R\tB2:B4\t0\tF00\t\t10\t\t10\t\n", out); self.assertIn("\nL\tA1:B4\t1\n", out)
        self.assertIn("\nK\t0\t0\tapple\tpear\n", out); self.assertIn("\nH\t4\n", out)    # fig is unticked
        self.assertEqual(conv("import", self.p("b.gsxt"), self.p("b.gsx")).returncode, 0)
        self.assertEqual(conv("export", self.p("b.gsx"), self.p("c.gsxt")).returncode, 0)
        self.assertEqual(out, open(self.p("c.gsxt")).read())
        craft, B.USE_CRAFT = B.USE_CRAFT, False
        try: loss = B.from_gsx(self.p("a.gsx"), self.p("out.xlsx"))
        finally: B.USE_CRAFT = craft
        self.assertFalse(any("conditional" in l or "hidden rows" in l for l in loss), loss)
        with zipfile.ZipFile(self.p("out.xlsx")) as z:
            sheet = z.read("xl/worksheets/sheet1.xml").decode(); styles = z.read("xl/styles.xml").decode(); book = z.read("xl/workbook.xml").decode()
        for x in (sheet, styles, book): ET.fromstring(x.encode())
        for want in ('<row r="4" hidden="1">', '<autoFilter ref="A1:B4">', '<filter val="apple"/>', '<customFilter operator="greaterThan" val="4"/>',
                     'AND(ISNUMBER(B2),B2&gt;10)', 'AND(ISNUMBER(B2),B2&gt;=1,B2&lt;=30)', 'AND(ISTEXT(A2),A2&lt;"g")', 'text="a*"', 'SEARCH("a~*",A2)', 'priority="1"'):
            self.assertIn(want, sheet)
        self.assertIn('<dxfs count="4">', styles); self.assertIn('rgb="FF00FF00"', styles); self.assertIn("_xlnm._FilterDatabase", book)
        self.assertLess(sheet.index("</sheetData>"), sheet.index("<autoFilter")); self.assertLess(sheet.index("</autoFilter>"), sheet.index("<conditionalFormatting"))

    # every "preserved" row of docs/feature-matrix.csv is Word content the bridge cannot carry yet: round trip each
    # (docx -> GSX -> docx, with an edit in between): the text stays and the loss report names what went.
    def test_docx_preserved_features(self):
        run = lambda t: "<w:r><w:t>%s</w:t></w:r>" % t
        par = lambda x: "<w:p>%s</w:p>" % x
        draw = lambda uri: '<w:r><w:drawing><a:graphic xmlns:a="%s"><a:graphicData uri="%s"/></a:graphic></w:drawing></w:r>' % (B.A, uri)
        D = "http://schemas.openxmlformats.org/drawingml/2006/"
        math = "<m:oMath><m:r><m:t>x2</m:t></m:r></m:oMath>"
        cases = [  # name, body, text that must come back, start of the loss line
            ("equation", par(run("keep") + math), "keep", "equations"),
            ("display equation", par("<m:oMathPara>%s</m:oMathPara>" % math) + par(run("keep")), "keep", "equations"),
            ("link", par('<w:hyperlink w:anchor="a">%s</w:hyperlink>' % run("keep")), "keep", "links"),
            ("bookmark", par('<w:bookmarkStart w:id="1" w:name="here"/>%s<w:bookmarkEnd w:id="1"/>' % run("keep")), "keep", "bookmarks"),
            ("chart", par(run("keep") + draw(D + "chart")), "keep", "charts"),
            ("smartart", par(run("keep") + draw(D + "diagram")), "keep", "SmartArt"),
            ("picture", par(run("keep") + draw(D + "picture")), "keep", "images"),
            ("shape or text box", par(run("keep") + "<w:r><mc:AlternateContent><mc:Choice>%s</mc:Choice></mc:AlternateContent></w:r>"
                % "<w:drawing/>"), "keep", "shapes"),
            ("ole object", par(run("keep") + "<w:r><w:object/></w:r>"), "keep", "embedded objects"),
            ("drop cap", par('<w:pPr><w:framePr w:dropCap="drop"/></w:pPr>' + run("keep")), "keep", "drop cap"),
            ("outline level", par('<w:pPr><w:outlineLvl w:val="2"/></w:pPr>' + run("keep")), "keep", "outline level"),
            ("symbol", par(run("keep") + '<w:r><w:sym w:font="Symbol" w:char="F061"/></w:r>'), "keep", "symbols"),
            ("non-breaking hyphen", par("<w:r><w:t>e</w:t><w:noBreakHyphen/><w:t>mail</w:t></w:r>"), "e-mail", None),
            ("moved text", par('<w:moveFrom w:id="1">%s</w:moveFrom>' % run("old")) + par('<w:moveTo w:id="2">%s</w:moveTo>' % run("keep")), "keep", "tracked-changes"),
            ("format change", par('<w:r><w:rPr><w:b/><w:rPrChange w:id="1"/></w:rPr><w:t>keep</w:t></w:r>'), "keep", "tracked-changes"),
            ("deleted mark", par('<w:pPr><w:rPr><w:del w:id="1"/></w:rPr></w:pPr>' + run("keep")), "keep", "tracked-changes"),
            ("content control", "<w:sdt><w:sdtPr/><w:sdtContent>%s</w:sdtContent></w:sdt>" % par(run("keep")), "keep", "content controls"),
            ("custom xml in line", par('<w:customXml w:element="e">%s</w:customXml>' % run("keep")), "keep", None),
            ("control in a cell", "<w:tbl><w:sdt><w:sdtContent><w:tr><w:tc><w:sdt><w:sdtContent>%s</w:sdtContent></w:sdt></w:tc></w:tr></w:sdtContent></w:sdt></w:tbl>" % par(run("keep")), "keep", "content controls"),
            ("nested table", "<w:tbl><w:tr><w:tc><w:tbl><w:tr><w:tc>%s</w:tc></w:tr></w:tbl><w:p/></w:tc></w:tr></w:tbl>" % par(run("keep")), "keep", "table"),
            ("unknown inline", par(run("keep") + "<w:subDoc/>"), "keep", "content"),
        ]
        ns = 'xmlns:w="%s" xmlns:m="http://schemas.openxmlformats.org/officeDocument/2006/math" xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006"' % B.W
        craft, B.USE_CRAFT = B.USE_CRAFT, False
        try:
            for name, body, keep, line in cases:
                with self.subTest(name):
                    with zipfile.ZipFile(self.p("in.docx"), "w") as z: z.writestr("word/document.xml", "<w:document %s><w:body>%s</w:body></w:document>" % (ns, body))
                    loss = B.to_gsx(self.p("in.docx"), self.p("o.gsx"))
                    if line: self.assertTrue(any(l.startswith(line) for l in loss), loss)
                    else: self.assertEqual(loss, [])
                    self.assertEqual(conv("export", self.p("o.gsx"), self.p("o.gsxt")).returncode, 0)
                    g = open(self.p("o.gsxt")).read(); self.assertIn(keep, g)
                    open(self.p("e.gsxt"), "w", newline="").write(g.replace(keep, keep + " edited"))
                    self.assertEqual(conv("import", self.p("e.gsxt"), self.p("e.gsx")).returncode, 0)
                    B.from_gsx(self.p("e.gsx"), self.p("out.docx"))
                    with zipfile.ZipFile(self.p("out.docx")) as z: self.assertIn(keep + " edited", z.read("word/document.xml").decode())
        finally: B.USE_CRAFT = craft

    def test_rejects_garbage(self):
        open(self.p("g.gsx"), "wb").write(b"not a gsx file at all")
        self.assertNotEqual(conv("export", self.p("g.gsx"), self.p("o")).returncode, 0)
        open(self.p("g.gsxt"), "w").write("hello")
        self.assertNotEqual(conv("import", self.p("g.gsxt"), self.p("o")).returncode, 0)

    @unittest.skipUnless(HAVE, "reference libraries not installed")
    def test_docx(self):
        d = docx.Document(); d.add_heading("Report", 1); par = d.add_paragraph("plain "); r = par.add_run("bold"); r.bold = True
        r2 = par.add_run(" it"); r2.italic = True; par.add_run(" caf\u00e9")
        t = d.add_table(rows=2, cols=2); t.cell(0, 0).text = "a"; t.cell(0, 1).text = "b"; t.cell(1, 0).text = "c"; t.cell(1, 1).text = "d"
        d.add_paragraph("A line", style="Title"); d.save(self.p("in.docx"))
        loss = B.to_gsx(self.p("in.docx"), self.p("o.gsx")); B.from_gsx(self.p("o.gsx"), self.p("out.docx"))
        o = docx.Document(self.p("out.docx"))
        texts = [p.text for p in o.paragraphs]
        self.assertIn("plain bold it caf\u00e9", texts)
        self.assertEqual(o.paragraphs[0].style.name.lower(), "heading 1")
        runs = [(r.text, bool(r.bold), bool(r.italic)) for r in [p for p in o.paragraphs if p.text.startswith("plain")][0].runs]
        self.assertIn(("bold", True, False), runs); self.assertIn((" it", False, True), runs)
        self.assertEqual([[c.text for c in r.cells] for r in o.tables[0].rows], [["a", "b"], ["c", "d"]])
        data = open(self.p("o.gsx"), "rb").read(); self.assertTrue(data.endswith(b"ENDS\0\0\0\0"))

    @unittest.skipUnless(HAVE, "reference libraries not installed")
    def test_docx_loss_reported(self):
        d = docx.Document(); d.add_paragraph("x", style="List Bullet"); d.save(self.p("in.docx"))
        loss = B.to_gsx(self.p("in.docx"), self.p("o.gsx"))
        self.assertTrue(any(l.startswith("style") for l in loss), loss)
        self.assertIn(b"xRPT", open(self.p("o.gsx"), "rb").read())
        # a loaded + resaved file keeps the xRPT chunk (ancillary preservation) and still loads
        self.assertEqual(conv("export", self.p("o.gsx"), self.p("o.gsxt")).returncode, 0)

    @unittest.skipUnless(HAVE, "reference libraries not installed")
    def test_xlsx(self):
        wb = openpyxl.Workbook(); ws = wb.active; ws.title = "Data"
        for i, v in enumerate([10, 20, 30.5], 1): ws.cell(i, 1, v)
        ws["B1"] = "text"; ws["B2"] = "007"; ws["A4"] = "=SUM(A1:A3)"; ws["A5"] = "=A4*2"; ws["C1"] = 0.256; ws["C1"].number_format = "0.0%"
        ws["D1"] = 1234.5; ws["D1"].number_format = "#,##0.00"; ws.merge_cells("E1:F2"); ws["G1"] = True
        ws2 = wb.create_sheet("Two"); ws2["A1"] = "=Data!A4+1"; wb.save(self.p("in.xlsx"))
        loss = B.to_gsx(self.p("in.xlsx"), self.p("o.gsx")); B.from_gsx(self.p("o.gsx"), self.p("out.xlsx"))
        o = openpyxl.load_workbook(self.p("out.xlsx")); v = openpyxl.load_workbook(self.p("out.xlsx"), data_only=True)
        self.assertEqual(o.sheetnames, ["Data", "Two"])
        s, sv = o["Data"], v["Data"]
        self.assertEqual([s["A1"].value, s["A2"].value, s["A3"].value], [10, 20, 30.5])
        self.assertEqual(s["A4"].value, "=SUM(A1:A3)"); self.assertEqual(sv["A4"].value, 60.5); self.assertEqual(sv["A5"].value, 121)
        self.assertEqual(s["B2"].value, "007"); self.assertEqual(s["C1"].number_format, "0.0%"); self.assertEqual(s["D1"].number_format, "#,##0.00")
        self.assertEqual(sv["C1"].value, 0.256); self.assertEqual(s["G1"].value, True)
        self.assertIn("E1:F2", [str(m) for m in s.merged_cells.ranges]); self.assertEqual(v["Two"]["A1"].value, 61.5)

    @unittest.skipUnless(HAVE, "reference libraries not installed")
    def test_xlsx_dates_roundtrip(self):
        import datetime
        wb = openpyxl.Workbook(); ws = wb.active; ws["A1"] = datetime.date(2024, 1, 2); ws["A2"] = datetime.datetime(2024, 1, 2, 18, 30)
        ws["A2"].number_format = "yyyy-mm-dd hh:mm"; ws["A3"] = 0.75; ws["A3"].number_format = "[h]:mm:ss"; wb.save(self.p("in.xlsx"))
        loss = B.to_gsx(self.p("in.xlsx"), self.p("o.gsx"))
        self.assertFalse(any("date/time" in l for l in loss), loss)            # dates are kept now
        self.assertTrue(any(l.startswith("number-format") and "elapsed" in l for l in loss), loss)   # [h]:mm:ss is not supported
        B.from_gsx(self.p("o.gsx"), self.p("out.xlsx"))
        w2 = openpyxl.load_workbook(self.p("out.xlsx")).active
        self.assertEqual(w2["A1"].value, datetime.datetime(2024, 1, 2)); self.assertEqual(w2["A2"].value, datetime.datetime(2024, 1, 2, 18, 30))
        self.assertEqual(w2["A2"].number_format, "yyyy-mm-dd hh:mm")

    @unittest.skipUnless(HAVE, "reference libraries not installed")
    def test_pptx(self):
        pr = pptx.Presentation(); s = pr.slides.add_slide(pr.slide_layouts[1]); s.shapes.title.text = "Hello"
        s.placeholders[1].text = "one\ntwo"; s.notes_slide.notes_text_frame.text = "note"
        s2 = pr.slides.add_slide(pr.slide_layouts[0]); s2.shapes.title.text = "Cover"; s2.placeholders[1].text = "sub"
        pr.save(self.p("in.pptx"))
        loss = B.to_gsx(self.p("in.pptx"), self.p("o.gsx")); B.from_gsx(self.p("o.gsx"), self.p("out.pptx"))
        o = pptx.Presentation(self.p("out.pptx")); self.assertEqual(len(o.slides), 2)
        sh = {x.placeholder_format.type: x.text_frame.text for x in o.slides[0].shapes if x.is_placeholder}
        self.assertIn("Hello", sh.values()); self.assertIn("one\ntwo", sh.values())
        self.assertIn("Cover", [x.text_frame.text for x in o.slides[1].shapes if x.is_placeholder])
        self.assertEqual(o.slides[0].notes_slide.notes_text_frame.text, "note")     # notes are written back
        self.assertFalse(o.slides[1].has_notes_slide)
        self.conv_txt = conv("export", self.p("o.gsx"), self.p("o.gsxt")); self.assertIn("NOTES\tnote", open(self.p("o.gsxt")).read())

    def test_csv_txt(self):
        open(self.p("a.csv"), "w", encoding="utf-8").write("n,v\nx,1\ny,2.5\n\"q,r\",=1+1\n")
        loss = B.to_gsx(self.p("a.csv"), self.p("c.gsx")); B.from_gsx(self.p("c.gsx"), self.p("b.csv"))
        self.assertEqual(open(self.p("b.csv")).read().replace("\r\n", "\n"), "n,v\nx,1\ny,2.5\n\"q,r\",=1+1\n")
        self.assertTrue(any(l.startswith("csv-formula") for l in loss))
        open(self.p("a.txt"), "w", encoding="utf-8").write("one\ntwo\n"); B.to_gsx(self.p("a.txt"), self.p("t.gsx")); B.from_gsx(self.p("t.gsx"), self.p("b.txt"))
        self.assertTrue(open(self.p("b.txt")).read().startswith("one\ntwo"))

    def test_hostile_ooxml(self):
        with zipfile.ZipFile(self.p("bad.docx"), "w") as z: z.writestr("word/document.xml", "<not xml")
        with self.assertRaises(Exception): B.to_gsx(self.p("bad.docx"), self.p("o.gsx"))

if __name__ == "__main__": unittest.main(verbosity=1)
