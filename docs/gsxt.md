# gsxt: the host-side text form of GSX

`gsxt` is a line-oriented UTF-8 text format that sits between the bridge (Python, OOXML) and the C core
(`build/gsxconv`). The bridge never writes GSX bytes itself except to append the loss report; all GSX is
produced and read by the tested C core.

First line `GSXT<TAB>1`, second line `family<TAB>word|grid|deck`. Fields are TAB-separated; inside a
field `\\`, `\t`, `\n`, `\r` are escapes. Unknown lines are skipped and reported as `LOSS: unknown-line`.

| Family | Lines |
|---|---|
| word | `P<TAB>style<TAB>align<TAB>text` (align `1` = centre, empty = style default). `T<TAB>rows<TAB>cols` is followed by rows×cols `C<TAB>text` lines. Inline toggles in text: U+0002 bold, U+0003 italic, U+0004 underline. `\n` in a field is a soft line break. |
| grid | `S<TAB>name` starts a sheet; `V<TAB>A1<TAB>input[<TAB>cached]` (input as typed: number, `=formula`, `TRUE`/`FALSE`, `'text`); `F<TAB>A1<TAB>numberformat`; `M<TAB>A1:B2`; `W<TAB>col<TAB>width` (eighth-points). Export adds a typed cached value (`n:`, `s:`, `b:`, `e:`) to formula cells. Highlight rules: `R<TAB>range<TAB>op<TAB>fg<TAB>bg<TAB>a<TAB>b<TAB>numA<TAB>numB` (op 0 greater, 1 less, 2 between, 3 equal, 4 contains; colours `$0RGB` hex or empty; `numA`, `numB` empty when the value is text). Column filters: `L<TAB>range<TAB>headings(1/0)`, then `Q<TAB>col<TAB>op<TAB>or<TAB>a<TAB>b<TAB>numA<TAB>numB` per condition (op 5: hide this shown text). Export also writes `K<TAB>col<TAB>blanks<TAB>value...` (shown values a filtered column lets through) and `H<TAB>row` (rows a filter hid); import ignores both and filters again. |
| deck | `SLIDE<TAB>layout<TAB>transKind<TAB>ms<TAB>dir`, then `TITLE`, `SUB`, `BODY`, `NOTES` lines (multi-line text uses `\n`). Layout 0 = title slide, 1 = title+body. `dir` (0-3) is where a wipe/push/cover/uncover comes from: 0 left, 1 right, 2 up, 3 down (PowerPoint's `l/r/u/d`); other kinds ignore it. |

Characters outside Mac OS Roman become `?` on import and are counted as a `charset` loss.
Import re-parses every formula in the C core, so formulas it cannot parse are kept as text and listed as `formula-unparsed`.

CLI: `gsxconv import in.gsxt out.gsx`, `gsxconv export in.gsx out.gsxt`, `gsxconv info in.gsx`.
