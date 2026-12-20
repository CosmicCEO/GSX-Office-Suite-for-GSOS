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
    emit_blocks(&doc.body, &mut out, &mut loss);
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
            for ci in c.first..=c.last.min(255) { let _ = writeln!(out, "W\t{}\t{}", ci, (w * 42.0) as i64); }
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
        let layout = if !sub.is_empty() || (!title.is_empty() && body.is_empty()) { 0 } else { 1 };
        let _ = writeln!(out, "SLIDE\t{}\t{}\t500\t0", layout, kind);
        if !title.is_empty() { let _ = writeln!(out, "TITLE\t{}", esc(&title.join(" "))); }
        if !sub.is_empty() { let _ = writeln!(out, "SUB\t{}", esc(&sub.join("\n"))); }
        if !body.is_empty() { let _ = writeln!(out, "BODY\t{}", esc(&body.join("\n"))); }
        let notes = body_paras(&slide.notes);
        if notes.iter().any(|n| !n.is_empty()) { let _ = writeln!(out, "NOTES\t{}", esc(&notes.join("\n"))); }
    }
    for (k, n) in &loss.0 { let _ = writeln!(out, "LOSS\t{}\t{}", k, n); }
    Ok(out)
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    if a.len() < 3 || (a[1] != "docx2gsxt" && a[1] != "xlsx2gsxt" && a[1] != "pptx2gsxt") {
        eprintln!("usage: gsx-craft docx2gsxt|xlsx2gsxt|pptx2gsxt in.(docx|xlsx|pptx) [out.gsxt]");
        std::process::exit(2);
    }
    let bytes = std::fs::read(&a[2]).unwrap_or_else(|e| { eprintln!("{}: {e}", a[2]); std::process::exit(1) });
    match (match a[1].as_str() { "docx2gsxt" => docx_to_gsxt(&bytes), "xlsx2gsxt" => xlsx_to_gsxt(&bytes), _ => pptx_to_gsxt(&bytes) }) {
        Ok(s) => match a.get(3) { Some(p) => std::fs::write(p, s).expect("write"), None => print!("{s}") },
        Err(e) => { eprintln!("{e}"); std::process::exit(1) }
    }
}
