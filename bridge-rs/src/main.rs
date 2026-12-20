//! gsx-craft: read a .docx with the Craft libraries and write gsxt (see docs/gsxt.md) on stdout or to a file.
//!
//!   gsx-craft docx2gsxt in.docx [out.gsxt]
//!
//! Mapping mirrors the Python bridge (bridge/gsxbridge.py): paragraphs with style (Title, Heading 1/2),
//! centre alignment, inline bold/italic/underline toggles, and simple tables. Everything else is counted as loss.
use craft_wordmodel::props::{Align, Underline};
use craft_wordmodel::{Block, Blocks, Document, Paragraph};
use std::collections::BTreeMap;
use std::fmt::Write as _;

#[derive(Default)]
struct Loss(BTreeMap<String, usize>);
impl Loss {
    fn add(&mut self, k: &str) { *self.0.entry(k.to_string()).or_insert(0) += 1; }
}

fn esc(s: &str) -> String {
    let mut o = String::with_capacity(s.len());
    for c in s.chars() {
        match c { '\\' => o.push_str("\\\\"), '\t' => o.push_str("\\t"), '\n' => o.push_str("\\n"), '\r' => o.push_str("\\r"), _ => o.push(c) }
    }
    o
}

fn emit(out: &mut String, st: &mut [bool; 3], seg: &str, now: [bool; 3]) {
    for k in 0..3 {
        if now[k] != st[k] { out.push(['\u{2}', '\u{3}', '\u{4}'][k]); st[k] = now[k]; }
    }
    out.push_str(seg);
}

fn para_text(p: &Paragraph, loss: &mut Loss) -> String {
    let mut out = String::new();
    let mut st = [false; 3];
    let mut pos = 0usize;
    let text = &p.text;
    if p.runs.is_empty() {
        emit(&mut out, &mut st, text, [false; 3]);
    } else {
        for r in &p.runs {
            let end = (pos + r.len).min(text.len());
            let seg = text.get(pos..end).unwrap_or("");
            let now = [
                r.props.bold.unwrap_or(false),
                r.props.italic.unwrap_or(false),
                matches!(r.props.underline, Some(x) if x != Underline::None),
            ];
            emit(&mut out, &mut st, seg, now);
            pos = end;
        }
        if pos < text.len() { let keep = st; emit(&mut out, &mut st, &text[pos..], keep); }
    }
    for k in 0..3 { if st[k] { out.push(['\u{2}', '\u{3}', '\u{4}'][k]); } }
    if !p.objects.is_empty() { loss.add("inline-object"); }
    out
}

fn style_name(p: &Paragraph, loss: &mut Loss) -> &'static str {
    let s = p.props.style.clone().unwrap_or_default();
    let n = s.to_lowercase().replace(' ', "");
    match n.as_str() {
        "" | "normal" | "defaultparagraphfont" => "Normal",
        "title" => "Title",
        "heading1" => "Heading 1",
        "heading2" => "Heading 2",
        _ => { loss.add(&format!("style:{}", s)); "Normal" }
    }
}

fn emit_blocks(blocks: &Blocks, out: &mut String, loss: &mut Loss) {
    for blk in blocks {
        match &**blk {
            Block::Para(p) => {
                let align = if p.props.align == Some(Align::Center) { "1" } else { "" };
                if matches!(p.props.align, Some(Align::Right) | Some(Align::Justify) | Some(Align::Distribute)) { loss.add("alignment"); }
                let _ = writeln!(out, "P\t{}\t{}\t{}", style_name(p, loss), align, esc(&para_text(p, loss)));
            }
            Block::Table(t) => {
                let cols = t.rows.iter().map(|r| r.cells.len()).max().unwrap_or(0);
                if t.rows.is_empty() || cols == 0 { continue; }
                let _ = writeln!(out, "T\t{}\t{}", t.rows.len(), cols);
                for r in &t.rows {
                    for c in 0..cols {
                        let text = match r.cells.get(c) {
                            Some(cell) => cell.blocks.iter().filter_map(|b| b.as_para()).map(|p| para_text(p, loss)).collect::<Vec<_>>().join("\n"),
                            None => String::new(),
                        };
                        let _ = writeln!(out, "C\t{}", esc(&text));
                    }
                }
            }
        }
    }
}

fn docx_to_gsxt(bytes: &[u8]) -> Result<String, String> {
    let doc: Document = craft_docx::read(bytes).map_err(|e| format!("docx: {e}"))?;
    let mut out = String::from("GSXT\t1\nfamily\tword\n");
    let mut loss = Loss::default();
    // Word needs a paragraph after a final table; it carries no content, so drop it (as the Python bridge does).
    let mut body = doc.body.clone();
    if body.len() >= 2 {
        let last_empty = matches!(&**body.last().unwrap(), Block::Para(p) if p.text.is_empty());
        if last_empty && matches!(&*body[body.len() - 2], Block::Table(_)) { body.pop(); }
    }
    emit_blocks(&body, &mut out, &mut loss);
    for (k, n) in &loss.0 { let _ = writeln!(out, "LOSS\t{}\t{}", k, n); }
    Ok(out)
}


fn needs_quote(s: &str) -> bool {
    let up = s.to_uppercase();
    up == "TRUE" || up == "FALSE" || s.chars().next().map_or(false, |c| "='+-.0123456789".contains(c))
}

fn xlsx_to_gsxt(bytes: &[u8]) -> Result<String, String> {
    use craft_xlsx::{CellValue, Document as XDoc, Limits};
    let d = XDoc::read(bytes, &Limits::default()).map_err(|e| format!("xlsx: {e}"))?;
    let mut out = String::from("GSXT\t1\nfamily\tgrid\n");
    let mut loss = Loss::default();
    for (i, entry) in d.workbook.sheets.iter().enumerate() {
        let Some(Some(ws)) = d.worksheets.get(i) else { loss.add("sheet-not-read"); continue };
        let _ = writeln!(out, "S\t{}", esc(&entry.name));
        for c in &ws.part.columns {
            let Some(w) = c.width else { continue };
            for ci in c.first..=c.last.min(255) { let _ = writeln!(out, "W\t{}\t{}", ci, (w * 42.0).round() as i64); }
        }
        for row in &ws.rows {
            for cell in &row.cells {
                let r = cell.at.a1();
                if let Some(st) = &d.styles {
                    if let Some(xf) = st.cell_xfs.get(cell.style as usize) {
                        if xf.num_fmt_id != 0 {
                            match st.number_format(xf.num_fmt_id) {
                                Some(code) if code != "General" => { let _ = writeln!(out, "F\t{}\t{}", r, esc(code)); }
                                Some(_) => {}
                                None => loss.add("number-format"),
                            }
                        }
                    }
                }
                let text_of = |v: &CellValue| -> Option<(String, &'static str)> {
                    match v {
                        CellValue::Number(n) => Some((format!("{}", n), "n:")),
                        CellValue::Shared(i) => d.shared_strings.get(*i as usize).map(|s| (s.text.to_string(), "s:")),
                        CellValue::Text(t) => Some((t.to_string(), "s:")),
                        CellValue::Inline(s) => Some((s.text.to_string(), "s:")),
                        CellValue::Bool(b) => Some((if *b { "TRUE" } else { "FALSE" }.to_string(), "b:")),
                        CellValue::Error(e) => Some((e.as_str().to_string(), "e:")),
                        CellValue::Date(s) => Some((s.clone(), "s:")),
                        CellValue::Empty | CellValue::Invalid(_) => None,
                    }
                };
                if let Some(f) = &cell.formula {
                    if f.text.is_empty() { loss.add("formula-shared-body"); }
                    let cached = text_of(&cell.value).map(|(t, k)| format!("{}{}", k, t)).unwrap_or_default();
                    if cached.is_empty() { let _ = writeln!(out, "V\t{}\t{}", r, esc(&format!("={}", f.text))); }
                    else { let _ = writeln!(out, "V\t{}\t{}\t{}", r, esc(&format!("={}", f.text)), esc(&cached)); }
                } else if let Some((t, k)) = text_of(&cell.value) {
                    let line = match k {
                        "n:" => t,
                        "b:" => t,
                        "e:" => { loss.add("error-value"); format!("'{}", t) }
                        _ => if needs_quote(&t) { format!("'{}", t) } else { t },
                    };
                    let _ = writeln!(out, "V\t{}\t{}", r, esc(&line));
                }
            }
        }
        for m in &ws.part.merges { let _ = writeln!(out, "M\t{}", m.a1()); }
    }
    for (k, n) in &loss.0 { let _ = writeln!(out, "LOSS\t{}\t{}", k, n); }
    Ok(out)
}

fn body_paras(t: &craft_pptx::TextBody) -> Vec<String> {
    t.paragraphs.iter().map(|p| p.runs.iter().map(|r| r.text.as_str()).collect::<String>()).collect()
}

fn pptx_to_gsxt(bytes: &[u8]) -> Result<String, String> {
    use craft_pptx::{PhType, ShapeKind};
    let pres = craft_pptx::import(bytes, &craft_pptx::Plain).map_err(|e| format!("pptx: {e}"))?;
    let mut out = String::from("GSXT\t1\nfamily\tdeck\n");
    let mut loss = Loss::default();
    for slide in &pres.slides {
        let (mut title, mut sub, mut body): (Vec<String>, Vec<String>, Vec<String>) = (vec![], vec![], vec![]);
        for sh in &slide.shapes {
            match &sh.kind {
                ShapeKind::Picture { .. } => { loss.add("images"); continue; }
                ShapeKind::Group { .. } => { loss.add("groups"); continue; }
                ShapeKind::Connector { .. } => { loss.add("connectors"); continue; }
                _ => {}
            }
            let paras = sh.text.as_ref().map(body_paras).unwrap_or_default();
            match sh.ph.as_ref().map(|p| &p.kind) {
                Some(PhType::Title) | Some(PhType::CtrTitle) => title.push(paras.join(" ")),
                Some(PhType::SubTitle) => sub.extend(paras),
                Some(PhType::Body) | Some(PhType::Obj) => body.extend(paras.into_iter().filter(|p| !p.is_empty())),
                Some(PhType::Date) | Some(PhType::Footer) | Some(PhType::SlideNum) => loss.add("footer-placeholder"),
                Some(_) => loss.add("placeholder"),
                None => if paras.iter().any(|p| !p.is_empty()) { loss.add("shape-text"); body.extend(paras.into_iter().filter(|p| !p.is_empty())); },
            }
        }
        if !slide.animations.is_empty() { loss.add("animations"); }
        let kind = match &slide.transition {
            Some(t) => match t.kind.as_str() {
                "cut" => 1, "fade" | "dissolve" => 2, "wipe" => 3, "push" => 4, "cover" => 5, "pull" | "uncover" => 6,
                "split" => 7, "blinds" => 8, "none" | "" => 0, _ => { loss.add("transition"); 0 }
            },
            None => 0,
        };
        let dir = match &slide.transition {
            Some(t) if matches!(t.kind.as_str(), "wipe" | "push" | "cover" | "pull" | "uncover") => match t.option.as_str() { "r" => 1, "u" => 2, "d" => 3, _ => 0 },
            _ => 0,
        };
        let layout = if !sub.is_empty() || (!title.is_empty() && body.is_empty()) { 0 } else { 1 };
        let _ = writeln!(out, "SLIDE\t{}\t{}\t500\t{}", layout, kind, dir);
        if !title.is_empty() { let _ = writeln!(out, "TITLE\t{}", esc(&title.join(" "))); }
        if !sub.is_empty() { let _ = writeln!(out, "SUB\t{}", esc(&sub.join("\n"))); }
        if !body.is_empty() { let _ = writeln!(out, "BODY\t{}", esc(&body.join("\n"))); }
        let notes = body_paras(&slide.notes);
        if notes.iter().any(|n| !n.is_empty()) { let _ = writeln!(out, "NOTES\t{}", esc(&notes.join("\n"))); }
    }
    if !pres.masters.is_empty() { loss.add("master/theme"); }
    for (k, n) in &loss.0 { let _ = writeln!(out, "LOSS\t{}\t{}", k, n); }
    Ok(out)
}

// ---------------------------------------------------------------- gsxt -> docx

fn unesc(s: &str) -> String {
    let mut o = String::with_capacity(s.len());
    let mut it = s.chars();
    while let Some(c) = it.next() {
        if c != '\\' { o.push(c); continue; }
        match it.next() { Some('t') => o.push('\t'), Some('n') => o.push('\n'), Some('r') => o.push('\r'), Some('\\') => o.push('\\'), Some(x) => { o.push('\\'); o.push(x) }, None => o.push('\\') }
    }
    o
}

fn fields(line: &str) -> Vec<String> { line.split('\t').map(unesc).collect() }

/// Marked text (U+0002/3/4 toggles) to a Paragraph with runs.
fn marked_para(text: &str) -> Paragraph {
    use craft_wordmodel::{CharProps, Run};
    let mut p = Paragraph::new();
    let (mut b, mut i, mut u) = (false, false, false);
    let mut seg = String::new();
    let flush = |p: &mut Paragraph, seg: &mut String, b: bool, i: bool, u: bool| {
        if seg.is_empty() { return; }
        let mut cp = CharProps::default();
        if b { cp.bold = Some(true); }
        if i { cp.italic = Some(true); }
        if u { cp.underline = Some(Underline::Single); }
        p.runs.push(Run { len: seg.len(), props: cp });
        p.text.push_str(seg); seg.clear();
    };
    for c in text.chars() {
        match c {
            '\u{2}' | '\u{3}' | '\u{4}' => {
                flush(&mut p, &mut seg, b, i, u);
                match c { '\u{2}' => b = !b, '\u{3}' => i = !i, _ => u = !u }
            }
            _ => seg.push(c),
        }
    }
    flush(&mut p, &mut seg, b, i, u);
    p
}

fn gsxt_to_docx(gsxt: &str) -> Result<Vec<u8>, String> {
    use craft_wordmodel::{para_block, Table};
    use std::sync::Arc;
    let mut doc = Document::new();
    doc.body.clear();
    let lines: Vec<&str> = gsxt.split('\n').collect();
    let mut idx = 2;
    while idx < lines.len() {
        let line = lines[idx]; idx += 1;
        if line.is_empty() { continue; }
        let f = fields(line);
        match f[0].as_str() {
            "P" => {
                let mut p = marked_para(f.get(3).map(|s| s.as_str()).unwrap_or(""));
                p.props.style = match f.get(1).map(|s| s.as_str()) {
                    Some("Title") => Some("Title".into()),
                    Some("Heading 1") => Some("Heading1".into()),
                    Some("Heading 2") => Some("Heading2".into()),
                    _ => None,
                };
                if f.get(2).map(|s| s.as_str()) == Some("1") { p.props.align = Some(Align::Center); }
                doc.body.push(para_block(p));
            }
            "T" => {
                let rows: usize = f.get(1).and_then(|s| s.parse().ok()).unwrap_or(0);
                let cols: usize = f.get(2).and_then(|s| s.parse().ok()).unwrap_or(0);
                if rows == 0 || cols == 0 { continue; }
                let mut t = Table::new(rows, cols, 468.0);
                for r in 0..rows {
                    for c in 0..cols {
                        let cl = lines.get(idx).copied().unwrap_or(""); idx += 1;
                        let cf = fields(cl);
                        let text = cf.get(1).cloned().unwrap_or_default();
                        let mut paras: Vec<_> = text.split('\n').map(|l| para_block(marked_para(l))).collect();
                        if paras.is_empty() { paras.push(para_block(Paragraph::new())); }
                        t.rows[r].cells[c].blocks = paras;
                    }
                }
                doc.body.push(Arc::new(Block::Table(t)));
                doc.body.push(para_block(Paragraph::new()));
            }
            _ => {}
        }
    }
    craft_docx::write(&doc).map_err(|e| format!("docx write: {e}"))
}

// ---------------------------------------------------------------- gsxt -> xlsx

fn xml_esc(s: &str) -> String {
    s.replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;").replace('"', "&quot;")
}

fn gsxt_to_xlsx(gsxt: &str) -> Result<Vec<u8>, String> {
    use craft_xlsx::{builtin_format_id, Cell, CellError, CellFormula, CellRef, CellValue, Column, Document as XDoc, Limits, Range, Row, Styles};
    struct Sh { name: String, cells: BTreeMap<(u32, u32), Vec<String>>, fmt: BTreeMap<(u32, u32), String>, merges: Vec<String>, widths: BTreeMap<u32, i64> }
    let mut sheets: Vec<Sh> = Vec::new();
    for line in gsxt.split('\n').skip(2) {
        if line.is_empty() { continue; }
        let f = fields(line);
        let at = |i: usize| f.get(i).and_then(|r| CellRef::parse(r)).map(|c| (c.row, c.col));
        match f[0].as_str() {
            "S" => sheets.push(Sh { name: f.get(1).cloned().unwrap_or_default(), cells: BTreeMap::new(), fmt: BTreeMap::new(), merges: vec![], widths: BTreeMap::new() }),
            "V" => if let (Some(sh), Some(k)) = (sheets.last_mut(), at(1)) { sh.cells.insert(k, f[2..].to_vec()); },
            "F" => if let (Some(sh), Some(k)) = (sheets.last_mut(), at(1)) { sh.fmt.insert(k, f.get(2).cloned().unwrap_or_default()); },
            "M" => if let Some(sh) = sheets.last_mut() { sh.merges.push(f.get(1).cloned().unwrap_or_default()); },
            "W" => if let Some(sh) = sheets.last_mut() { if let (Some(c), Some(w)) = (f.get(1).and_then(|x| x.parse().ok()), f.get(2).and_then(|x| x.parse().ok())) { sh.widths.insert(c, w); } },
            _ => {}
        }
    }
    if sheets.is_empty() { return Err("no sheets".into()); }
    // number formats -> styles part (cellXfs index per distinct code)
    let mut custom: Vec<String> = Vec::new();
    let mut xf_ids: Vec<u32> = vec![0];            // cellXfs numFmtId, index 0 = General
    let mut xf_of: BTreeMap<String, u32> = BTreeMap::new();
    for sh in &sheets {
        for code in sh.fmt.values() {
            if xf_of.contains_key(code) { continue; }
            let id = match builtin_format_id(code) { Some(i) => i, None => { custom.push(code.clone()); 163 + custom.len() as u32 } };
            xf_of.insert(code.clone(), xf_ids.len() as u32); xf_ids.push(id);
        }
    }
    let mut sx = String::from(r#"<styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">"#);
    if !custom.is_empty() {
        let _ = write!(sx, r#"<numFmts count="{}">"#, custom.len());
        for (i, c) in custom.iter().enumerate() { let _ = write!(sx, r#"<numFmt numFmtId="{}" formatCode="{}"/>"#, 164 + i, xml_esc(c)); }
        sx.push_str("</numFmts>");
    }
    sx.push_str(r#"<fonts count="1"><font><sz val="11"/><name val="Calibri"/></font></fonts><fills count="2"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill></fills><borders count="1"><border><left/><right/><top/><bottom/><diagonal/></border></borders><cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs>"#);
    let _ = write!(sx, r#"<cellXfs count="{}">"#, xf_ids.len());
    for id in &xf_ids { let _ = write!(sx, r#"<xf numFmtId="{}" fontId="0" fillId="0" borderId="0" xfId="0"{}/>"#, id, if *id != 0 { r#" applyNumberFormat="1""# } else { "" }); }
    sx.push_str(r#"</cellXfs><cellStyles count="1"><cellStyle name="Normal" xfId="0" builtinId="0"/></cellStyles></styleSheet>"#);
    // skeleton workbook, then fill the model
    let names: Vec<String> = sheets.iter().map(|s| xml_esc(&s.name)).collect();
    let skel: Vec<(&str, &str)> = names.iter().map(|n| (n.as_str(), "")).collect();
    let bytes = craft_xlsx::testing::workbook(&skel, &[]).map_err(|e| format!("xlsx skeleton: {e}"))?;
    let mut d = XDoc::read(&bytes, &Limits::default()).map_err(|e| format!("xlsx skeleton read: {e}"))?;
    let root = craft_xml::parse(sx.as_bytes()).map_err(|e| format!("styles: {e}"))?;
    d.styles = Some(Styles::read(root));
    for (i, sh) in sheets.iter().enumerate() {
        let Some(Some(ws)) = d.worksheets.get_mut(i) else { return Err("skeleton sheet missing".into()) };
        let mut keys: Vec<(u32, u32)> = sh.cells.keys().chain(sh.fmt.keys()).copied().collect();
        keys.sort(); keys.dedup();
        let mut rows: Vec<Row> = Vec::new();
        for (r, c) in keys {
            if rows.last().map_or(true, |x| x.index != r) { rows.push(Row { index: r, ..Default::default() }); }
            let mut cell = Cell { at: CellRef::new(r, c), ..Default::default() };
            if let Some(code) = sh.fmt.get(&(r, c)) { cell.style = *xf_of.get(code).unwrap_or(&0); }
            if let Some(v) = sh.cells.get(&(r, c)) {
                let input = v.first().map(|s| s.as_str()).unwrap_or("");
                if let Some(ftxt) = input.strip_prefix('=') {
                    cell.formula = Some(CellFormula { text: ftxt.to_string(), ..Default::default() });
                    if let Some(cached) = v.get(1) {
                        let (k, body) = (cached.get(..2).unwrap_or(""), cached.get(2..).unwrap_or(""));
                        cell.value = match k {
                            "n:" => body.parse::<f64>().map(CellValue::Number).unwrap_or(CellValue::Empty),
                            "s:" => CellValue::Text(body.into()),
                            "b:" => CellValue::Bool(body == "TRUE"),
                            "e:" => CellError::parse(body).map(CellValue::Error).unwrap_or(CellValue::Empty),
                            _ => CellValue::Empty,
                        };
                    }
                } else if input == "TRUE" || input == "FALSE" {
                    cell.value = CellValue::Bool(input == "TRUE");
                } else if let Some(t) = input.strip_prefix('\'') {
                    cell.value = CellValue::Text(t.into());
                } else if let Some(p) = input.strip_suffix('%').and_then(|x| x.parse::<f64>().ok()) {
                    cell.value = CellValue::Number(p / 100.0);
                } else if let Ok(n) = input.parse::<f64>() {
                    if n.is_finite() && !input.starts_with('+') { cell.value = CellValue::Number(n); } else { cell.value = CellValue::Text(input.into()); }
                } else if !input.is_empty() {
                    cell.value = CellValue::Text(input.into());
                }
            }
            rows.last_mut().unwrap().cells.push(cell);
        }
        ws.rows = rows;
        ws.part.columns = sh.widths.iter().map(|(c, w)| Column { first: *c, last: *c, width: Some((*w as f64 / 42.0).max(1.0)), custom_width: true, ..Default::default() }).collect();
        ws.part.merges = sh.merges.iter().filter_map(|m| Range::parse(m)).collect();
    }
    d.write().map_err(|e| format!("xlsx write: {e}"))
}

// ---------------------------------------------------------------- gsxt -> pptx

fn gsxt_to_pptx(gsxt: &str) -> Result<Vec<u8>, String> {
    use craft_pptx::{text, Defaults, LayoutId, PhType, Placeholder, Presentation, Shape, ShapeId, Slide, SlideId, Transition, Xfrm};
    use std::sync::Arc;
    struct S { lay: String, kind: u32, ms: u32, dir: u32, title: String, sub: String, body: String, notes: Option<String> }
    let mut slides: Vec<S> = Vec::new();
    for line in gsxt.split('\n').skip(2) {
        if line.is_empty() { continue; }
        let f = fields(line);
        let val = f.get(1).cloned().unwrap_or_default();
        match f[0].as_str() {
            "SLIDE" => slides.push(S { lay: val, kind: f.get(2).and_then(|x| x.parse().ok()).unwrap_or(0), ms: f.get(3).and_then(|x| x.parse().ok()).unwrap_or(500), dir: f.get(4).and_then(|x| x.parse().ok()).unwrap_or(0), title: String::new(), sub: String::new(), body: String::new(), notes: None }),
            "TITLE" => if let Some(s) = slides.last_mut() { s.title = val },
            "SUB" => if let Some(s) = slides.last_mut() { s.sub = val },
            "BODY" => if let Some(s) = slides.last_mut() { s.body = val },
            "NOTES" => if let Some(s) = slides.last_mut() { s.notes = Some(val) },
            _ => {}
        }
    }
    let mut pres = Presentation::default();
    let (master, layout_id) = craft_pptx::Plain.master(pres.slide_size, pres.next_id);
    pres.next_id = layout_id + 1;
    pres.masters.push(Arc::new(master));
    // Text with explicit size so the plain blank layout still gives a readable deck.
    let body_text = |t: &str, size: f64, bold: bool, center: bool| {
        let mut tb = text::TextBody::from_text(t);
        for p in &mut tb.paragraphs {
            if center { p.props.align = Some(text::Align::Center); }
            for r in &mut p.runs { r.props.size = Some(size); if bold { r.props.bold = Some(true); } }
        }
        tb
    };
    let kinds = ["none", "cut", "fade", "wipe", "push", "cover", "uncover", "split", "blinds"];
    for s in &slides {
        let mut sl = Slide::default();
        pres.next_id += 1; sl.id = SlideId(pres.next_id);
        sl.layout = LayoutId(layout_id);
        let mut shapes: Vec<Shape> = Vec::new();
        let mut add = |name: &str, kind: PhType, idx: u32, x: f64, y: f64, w: f64, h: f64, tb: text::TextBody, pres: &mut Presentation| {
            pres.next_id += 1;
            shapes.push(Shape { id: ShapeId(pres.next_id), name: name.into(), xfrm: Some(Xfrm { x, y, w, h, rot: 0.0, flip_h: false, flip_v: false }),
                ph: Some(Placeholder { kind, idx, ..Default::default() }), text: Some(tb), ..Default::default() });
        };
        let title_slide = s.lay == "0";
        if !s.title.is_empty() || title_slide {
            if title_slide { add("Title", PhType::CtrTitle, 0, 72.0, 150.0, 816.0, 110.0, body_text(&s.title, 44.0, true, true), &mut pres); }
            else { add("Title", PhType::Title, 0, 48.0, 28.0, 864.0, 90.0, body_text(&s.title, 36.0, true, false), &mut pres); }
        }
        if !s.sub.is_empty() { add("Subtitle", PhType::SubTitle, 1, 72.0, 280.0, 816.0, 120.0, body_text(&s.sub, 24.0, false, true), &mut pres); }
        if !s.body.is_empty() { add("Content", PhType::Body, 1, 48.0, 130.0, 864.0, 370.0, body_text(&s.body, 28.0, false, false), &mut pres); }
        sl.shapes = shapes;
        if let Some(k) = kinds.get(s.kind as usize).filter(|k| **k != "none") {
            let option = if matches!(*k, "wipe" | "push" | "cover" | "uncover") { ["l", "r", "u", "d"][(s.dir as usize).min(3)] } else { "" };
            sl.transition = Some(Transition { kind: (*k).into(), option: option.into(), duration_ms: s.ms.max(100), ..Default::default() });
        }
        if let Some(n) = &s.notes { sl.notes = text::TextBody::from_text(n); sl.has_notes_slide = true; }
        pres.slides.push(Arc::new(sl));
    }
    craft_pptx::export(&pres, &craft_pptx::Plain).map_err(|e| format!("pptx write: {e}"))
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let cmd = a.get(1).map(|s| s.as_str()).unwrap_or("");
    let reads = ["docx2gsxt", "xlsx2gsxt", "pptx2gsxt"];
    let writes = ["gsxt2docx", "gsxt2xlsx", "gsxt2pptx"];
    if a.len() < 3 || !(reads.contains(&cmd) || writes.contains(&cmd)) {
        eprintln!("usage: gsx-craft docx2gsxt|xlsx2gsxt|pptx2gsxt in.(docx|xlsx|pptx) [out.gsxt]\n       gsx-craft gsxt2docx|gsxt2xlsx|gsxt2pptx in.gsxt out.(docx|xlsx|pptx)");
        std::process::exit(2);
    }
    let bytes = std::fs::read(&a[2]).unwrap_or_else(|e| { eprintln!("{}: {e}", a[2]); std::process::exit(1) });
    if writes.contains(&cmd) {
        let Some(out) = a.get(3) else { eprintln!("missing output path"); std::process::exit(2) };
        let text = String::from_utf8(bytes).unwrap_or_else(|e| { eprintln!("not utf-8: {e}"); std::process::exit(1) });
        let r = match cmd { "gsxt2docx" => gsxt_to_docx(&text), "gsxt2xlsx" => gsxt_to_xlsx(&text), "gsxt2pptx" => gsxt_to_pptx(&text), _ => unreachable!() };
        match r { Ok(b) => std::fs::write(out, b).expect("write"), Err(e) => { eprintln!("{e}"); std::process::exit(1) } }
        return;
    }
    match (match cmd { "docx2gsxt" => docx_to_gsxt(&bytes), "xlsx2gsxt" => xlsx_to_gsxt(&bytes), _ => pptx_to_gsxt(&bytes) }) {
        Ok(s) => match a.get(3) { Some(p) => std::fs::write(p, s).expect("write"), None => print!("{s}") },
        Err(e) => { eprintln!("{e}"); std::process::exit(1) }
    }
}
