# Test plan: GSX.SEG19 (commit 00f2733)

Mount `GSX.SEG19` and `GSX.OFFICE`. In the ORCA shell: `prefix :GSX.SEG19:SRC`, `execute compall`, `execute buildview`, `execute buildgrid`. Save the shell output and note any compile error.

## GSX-Write (`gsxwrite`; was GSX View)
1. File > New (Apple-N) opens an empty document; type text; Save As works.
2. Bold (Apple-B) with nothing selected, then type: the new text is bold; moving the caret ends it.
3. Previously passing checks still pass: selection, clipboard, table cells, styles, Save, Open.

## GSX-Grids (`gsxgrids`; was GSX Grid)
1. It opens the BUDGET sample: headers A..Z and 1..99, cells Item, Cost, Rent, 1,200.00, Food, 450.50, Total, 1,650.50. Numbers are right-aligned.
2. Click a cell: it highlights and the entry bar shows its reference and contents. Arrow keys and Tab move; scrolling and both scroll bars work.
3. Type `500` in B3 (starts an entry), Return: B3 changes and the Total in B4 recalculates.
4. Return on B4 shows `=` and the formula for editing; Escape cancels.
5. Type `=B2*2` in C2: shows 2,400.00.
6. Copy a cell, paste into another; Clear (or Delete) empties a cell.
7. Save As to the test volume, quit, reopen with File > Open...: edits are there.

Report each as PASS or FAIL with what you saw.
