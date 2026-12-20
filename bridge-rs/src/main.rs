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

fn main() {
    let a: Vec<String> = std::env::args().collect();
    if a.len() < 3 || a[1] != "docx2gsxt" {
        eprintln!("usage: gsx-craft docx2gsxt in.docx [out.gsxt]");
        std::process::exit(2);
    }
    let bytes = std::fs::read(&a[2]).unwrap_or_else(|e| { eprintln!("{}: {e}", a[2]); std::process::exit(1) });
    match docx_to_gsxt(&bytes) {
        Ok(s) => match a.get(3) { Some(p) => std::fs::write(p, s).expect("write"), None => print!("{s}") },
        Err(e) => { eprintln!("{e}"); std::process::exit(1) }
    }
}
