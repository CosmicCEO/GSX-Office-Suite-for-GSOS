/* GSX-Grids: the spreadsheet front end for the GSX Office Suite. Opens a GSX-Grids file with the portable core,
 * shows a sheet with column letters and row numbers, lets you pick a cell, type a value or formula, and saves.
 *
 * Scrolling grid; a cell or a rectangle selected by click, Shift-click and (Shift-)arrow keys; entry bar;
 * Cut/Copy/Paste/Clear and Fill Down/Right through the Scrap Manager (formulas copied inside this program move
 * their relative references); bold, italic, underline, alignment, number formats; insert and delete rows and
 * columns, column widths and row heights; AutoSum; New, Open, Save, Save As, with a prompt before changes are lost.
 * Sort, find, go to, function menu, manual calculation, show formulas, fonts and sizes.
 * Several sheets, frozen panes, hidden and auto-fitted rows and columns, wrapped text, paste values.
 * Undo and redo of every change (saved copies of the whole document).
 * Merged cells, tables, defined names, validation, advanced filter, remove duplicates, text to columns, the function
 * library, header and footer text, document properties and options.
 *
 * Written against the ORCA/C 2.3 Toolbox headers; same program shape as gsxview.c. Untested on a device until
 * run in an emulator (see docs/on-device-notes.md for the results so far). */

#pragma stacksize 8192       /* formula evaluation and menu handling are deeper than the 4 KB default */

#include <orca.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include <types.h>
#include <quickdraw.h>
#include <qdaux.h>
#include <misctool.h>
#include <event.h>
#include <control.h>
#include <window.h>
#include <menu.h>
#include <desk.h>
#include <lineedit.h>
#include <dialog.h>
#include <stdfile.h>
#include <scrap.h>
#include <memory.h>
#include <font.h>
#include <locator.h>

#include "gsx_grid.h"
#include "gsxcolor.h"

#define apple_About  257
#define file_Close   255
#define file_Quit    256
#define file_Open    258      /* Open Sample */
#define file_OpenDlg 259
#define file_Save    261
#define file_SaveAs  262
#define file_New     263
#define CLIP_MAX     8000

#define SAMPLE_PATH ":GSX.OFFICE:SAMPLES:BUDGET"
#define COL_W       64        /* pixels per column */
#define ROW_H       12
#define HDR_W       28        /* row-number gutter */
#define HDR_H       12        /* column-letter strip */
#define BAR_H       14        /* entry bar at the top of the visible area */
static int showBar = 1, showRul = 0;        /* View > Formula Bar and Ruler */
static int gzoom = 100;                     /* view zoom, percent */
#define RUL_H       12
#define BAR_SHOWN   (showBar ? BAR_H : 0)
#define TOP_Y       (BAR_SHOWN + (showRul ? RUL_H : 0) + 2)   /* document y where the column letters start */
#define NCOLS       26
#define NROWS       99
#define ENTRY_MAX   78

static int done;
static WmTaskRec lastEvent;
static GrafPortPtr docWindow = NULL;
#include "gsxpanel.h"
#include "gsxfile.h"
#define DOC_TOP 25             /* the document window's content, without the panel */
static void PanelCommand(int item);
static char winTitle[] = "\pGSX-Grids";

static gx_grid *grid = NULL;
static gx_sheet *sheet = NULL;
static char curPath[132] = "";
static int curIsSample = 0;
static gx_u32 selR = 0;
static gx_u16 selC = 0;
static int selShown = 0;              /* the selected cell is inverted on screen */
static int editing = 0;
static char entry[ENTRY_MAX + 2];
static int entryLen = 0;
static int entryAt = 0;                /* the caret in entry */
static const char *message = NULL;    /* shown instead of a grid when set */
static int dirty = 0;
static gx_u32 ancR = 0;               /* the other corner of the selection (selR/selC is the active cell) */
static gx_u16 ancC = 0;
static int colX[NCOLS + 1], rowY[NROWS + 1];   /* cell edges in the window, from the sheet's sizes */
/* The copy buffers are allocated at the first Copy: the first load segment, which holds static data, is full. */
static char *clip;                     /* what we last put on the Scrap, and where it came from */
static char *clipVal;                  /* the same cells as their values, for Paste Values */
static int clipValLen = 0;
static gx_u32 cur = 0;                /* which sheet is shown */
static int clipLen = -1;
static gx_u32 clipR = 0;
static gx_u16 clipC = 0;
#define CLIP_XF 512
static gx_u32 *clipXf;
static int clipCols = 0, clipCells = 0;
static const char *askMsg = "Save changes to this sheet?";
static const char *askLabel[3] = { "Save", "Don't Save", "Cancel" };
static GrafPortPtr askWin = NULL;
static int manualCalc = 0, showFormulas = 0;
#define FIND_MAX 40
static char findText[FIND_MAX + 1], gotoText[FIND_MAX + 1], replText[FIND_MAX + 1];
static const char *textPrompt; static char *textBuf;

static gx_hist hist;                   /* undo and redo */
static gx_brush brush;                 /* Format Painter: what was picked up */
static int painting = 0;
static int showLines = 1, enterDown = 1;    /* File > Options */
#define NRECENT 8
static char recent[NRECENT][14];            /* function names, newest first */

/* Table styles as dithered screen colours: heading row and banded rows or columns. */
#define NSTYLES 6
static char *styleName[NSTYLES] = { "Green", "Rose", "Gold", "Blue", "Gray", "Plain" };   /* the first is the default */
static const int styleHead[NSTYLES] = { 11, 7, 14, 13, 3, 15 }, styleBand[NSTYLES] = { 14, 14, 14, 13, 3, 15 };

/* What a table adds to a cell's own look. */
static void TableLook(const gx_tbl *t, gx_u32 r, gx_u16 c, int *face, int *bg, int *border) {
  int s = t->style < NSTYLES ? t->style : 0, f = t->flags;
  if (r == t->r1) { if (f & GX_TB_HEADER) { *face |= GF_BOLD; *bg = styleHead[s]; *border = 2; } return; }
  if ((f & GX_TB_TOTAL) && r == t->r2) { *face |= GF_BOLD; *border = 2; return; }
  if (((f & GX_TB_BANDR) && !((r - t->r1 - 1) & 1)) || ((f & GX_TB_BANDC) && !((c - t->c1) & 1))) *bg = styleBand[s];
  if (((f & GX_TB_FIRST) && c == t->c1) || ((f & GX_TB_LAST) && c == t->c2)) *face |= GF_BOLD;
}

/* ---- document ----------------------------------------------------------------------------- */

/* The watch, for what takes about a second or more. The event loops and dialogs bring the arrow back. */
static int busy = 0;
static void Busy(void) { if (!busy && QDAuxStatus()) { WaitCursor(); busy = 1; } }
static void Ready(void) { if (busy) { InitCursor(); busy = 0; } }
#define BUSY_DRAW  16                  /* cells drawn in that time */
#define BUSY_CELLS 200                 /* saving takes about 5 ms a cell at 2.8 MHz, calculating a formula far more */
static void BusyIfLarge(void) {
  gx_u32 i, n = 0;
  for (i = 0; i < grid->nsheets; i++) n += grid->sheets[i]->ncells;
  if (n > BUSY_CELLS) Busy();
}

static void FreeGrid(void) {
  if (grid) { gx_grid_free(grid); grid = NULL; sheet = NULL; }
  selR = 0; selC = 0; ancR = 0; ancC = 0; selShown = 0; editing = 0; entryLen = 0; entry[0] = 0;
  dirty = 0; curPath[0] = 0; curIsSample = 0; clipLen = -1;
  painting = 0; CheckMItem(0, 615);
  gx_hist_clear(&hist);
}

static void LoadGrid(const char *path) {
  FILE *f; unsigned char *buf; long size; size_t n; gx_grid *g = NULL; int rc;
  FreeGrid();
  message = NULL;
  f = fopen(path, "rb");
  if (!f) { message = "Could not open that file."; return; }
  {                                             /* ask for only what the file needs: memory is short */
    if (fseek(f, 0L, SEEK_END) || (size = ftell(f)) < 0) size = 0;
    rewind(f);
    buf = (unsigned char *)malloc((size_t)size + 1); }
  if (!buf) { fclose(f); message = "Out of memory."; return; }
  if (size > 10L * BUSY_CELLS) Busy();
  n = fread(buf, 1, (size_t)size, f);
  fclose(f);
  rc = gx_grid_load(buf, (gx_u32)n, &g);
  free(buf);
  if (rc != 0 || !g || g->nsheets == 0) { if (g) gx_grid_free(g); message = "This is not a GSX-Grids file."; return; }
  grid = g; sheet = g->sheets[0]; cur = 0;
  if (!g->calc_ok) gx_grid_recalc(grid);        /* the stored results are out of date, or change with time */
  strncpy(curPath, path, sizeof curPath - 1); curPath[sizeof curPath - 1] = 0;
  curIsSample = (strcmp(path, SAMPLE_PATH) == 0);
}

/* ---- geometry and cell text ---------------------------------------------------------------- */

/* Sizes are stored in eighth-points; one point is shown as one pixel. */
static int Zoomed(int px) { return gzoom == 100 ? px : (int)((long)px * gzoom / 100); }
static int RawColW(int c) { gx_u16 v = sheet ? sheet->colw[c] : 0; if (v & GX_HIDDEN) return 0; return v / 8 ? v / 8 : COL_W; }
static int RawRowH(int r) { gx_u16 v = (sheet && (gx_u32)r < sheet->nrowh) ? sheet->rowh[r] : 0; if (v & GX_HIDDEN) return 0; return v / 8 ? v / 8 : ROW_H; }
static int ColW(int c) { return Zoomed(RawColW(c)); }
static int RowH(int r) { return Zoomed(RawRowH(r)); }
static int FrozenR(void) { return sheet && sheet->frozen_rows < 12 ? (int)sheet->frozen_rows : 0; }
static int FrozenC(void) { return sheet && sheet->frozen_cols < 6 ? (int)sheet->frozen_cols : 0; }
static int orgX = 0, orgY = 0;        /* scroll position: headers and frozen panes move with it */

static void Layout(void) {
  int i;
  colX[0] = HDR_W; for (i = 0; i < NCOLS; i++) colX[i + 1] = colX[i] + ColW(i);
  rowY[0] = TOP_Y + HDR_H; for (i = 0; i < NROWS; i++) rowY[i + 1] = rowY[i] + RowH(i);
}

/* A cell of a merged block has the rectangle of the whole block. */
static void CellRect(gx_u32 r, gx_u16 c, Rect *b) {
  int dy = (int)r < FrozenR() ? orgY : 0, dx = (int)c < FrozenC() ? orgX : 0;
  const gx_merge *m = sheet && sheet->nmerges ? gx_sheet_merge_at(sheet, r, c) : NULL;
  gx_u32 r2 = r; gx_u16 c2 = c;
  if (m) { r = m->r1; c = m->c1; r2 = m->r2 < NROWS ? m->r2 : NROWS - 1; c2 = m->c2 < NCOLS ? m->c2 : NCOLS - 1; }
  b->v1 = rowY[(int)r] + dy; b->v2 = rowY[(int)r2 + 1] + 1 + dy;
  b->h1 = colX[c] + dx;      b->h2 = colX[c2 + 1] + 1 + dx;
}

static int Covered(gx_u32 r, gx_u16 c) {        /* hidden under the first cell of its merged block */
  const gx_merge *m = sheet->nmerges ? gx_sheet_merge_at(sheet, r, c) : NULL;
  return m && (r != m->r1 || c != m->c1);
}

static int DataW(void) { return colX[NCOLS] + 2; }
static int DataH(void) { return rowY[NROWS] + 4; }

/* the selected rectangle */
static gx_u32 R1(void) { return selR < ancR ? selR : ancR; }
static gx_u32 R2(void) { return selR < ancR ? ancR : selR; }
static gx_u16 C1(void) { return selC < ancC ? selC : ancC; }
static gx_u16 C2(void) { return selC < ancC ? ancC : selC; }

/* Copies up to max-1 printable ASCII bytes of w into out; others become '?'. Returns the length. */
static int FromWbuf(const gx_wbuf *w, char *out, int max) {
  int n = 0; gx_u32 i;
  for (i = 0; i < w->len && n < max - 1; i++) {
    unsigned char ch = w->p[i];
    out[n++] = (ch >= 32 && ch < 127) ? (char)ch : '?';
  }
  out[n] = 0;
  return n;
}

static int IsNumeric(const gx_gcell *c) {
  return c && (c->type == GC_NUM || (c->type == GC_FORMULA && c->ctype == GC_NUM));
}

/* gx_sheet_cell for drawing, which asks for the same cell several times and then for the next one: look there before searching. */
static const gx_gcell *CellAt(gx_u32 r, gx_u16 c) {
  static const gx_gcell *base = NULL, *p = NULL, *end; static gx_u32 n = 0; int k;
  if (!sheet->ncells) return NULL;
#define BEFORE(x) ((x)->row < r || ((x)->row == r && (x)->col < c))
  if (base == sheet->cells && n == sheet->ncells) {
    for (k = 0; k < 2; k++, p++) {
      if ((p == base || BEFORE(p - 1)) && (p == end || !BEFORE(p))) return p != end && p->row == r && p->col == c ? p : NULL;
      if (p == end) break;
    }
  }
#undef BEFORE
  base = sheet->cells; n = sheet->ncells; end = base + n; p = base + gx_sheet_lower(sheet, r, c);
  return p != end && p->row == r && p->col == c ? p : NULL;
}

/* Shown text of a cell. Returns the length. */
static int CellText(gx_u32 r, gx_u16 c, char *out, int max) {
  const gx_gcell *cell = CellAt(r, c);
  gx_wbuf w; int n;
  out[0] = 0;
  if (!cell || cell->type == GC_BLANK) return 0;
  gx_wb_init(&w);
  if (gx_grid_display(grid, sheet, cell, &w) == 0 && !w.err) n = FromWbuf(&w, out, max); else n = 0;
  gx_wb_free(&w);
  return n;
}

/* The text you edit: "=formula" for formulas, else the displayed value. */
static int EditText(gx_u32 r, gx_u16 c, char *out, int max) {
  const gx_gcell *cell = gx_sheet_cell(sheet, r, c);
  gx_wbuf w; int n = 0;
  out[0] = 0;
  if (!cell || cell->type == GC_BLANK) return 0;
  if (cell->type == GC_FORMULA) {
    gx_wb_init(&w);
    if (gx_grid_formula_text(grid, cell, &w) == 0 && !w.err) { out[0] = '='; n = 1 + FromWbuf(&w, out + 1, max - 1); }
    gx_wb_free(&w);
    return n;
  }
  if (cell->type == GC_NUM) { gx_grid_edit_number(grid, cell, out, (size_t)max); return (int)strlen(out); }   /* a date reads as a date, the rest as a plain number */
  n = CellText(r, c, out + 1, max - 1);
  if (cell->type == GC_STR) {                       /* a string that would be read back as something else */
    if (out[1] == '=' || out[1] == '\'' || (n > 0 && gx_grid_reads_as_number(out + 1))) { out[0] = '\''; return n + 1; }
  }
  memmove(out, out + 1, (size_t)n + 1);
  return n;
}

/* ---- fonts ---------------------------------------------------------------------------------- */

/* Font 0 at 10 points is what an untouched cell has: it uses the system font. Font 0 at another size is Helvetica. */
static const char *famName[5] = { "Helvetica", "Geneva", "Times", "Courier", "Venice" };
static const Word famNum[5] = { helvetica, geneva, times, courier, venice };

/* The QuickDraw font is per window, so forget what is selected whenever drawing starts in a window. */
static long curFont = -1;
static void UseFont(Word fam, int pt) {
  long key = fam ? ((long)fam << 8) | pt : 0;
  if (key == curFont) return;
  curFont = key;
  if (!fam) SetFont(GetSysFont());
  else { FontID id; id.fidRec.famNum = fam; id.fidRec.fontStyle = 0; id.fidRec.fontSize = (Byte)pt; InstallFont(id, 0); }
}

static void CellFont(const gx_xf *x) {
  int i; Word fam = 0;
  if (x && x->font && x->font < grid->c.nfonts) {
    for (i = 0; i < 5; i++) if (strcmp(grid->c.fonts[x->font].name, famName[i]) == 0) fam = famNum[i];
  } else if ((x && x->size8 != 80) || gzoom != 100) fam = helvetica;       /* the system font has one size */
  UseFont(fam, Zoomed(x ? x->size8 / 8 : 10));
}

/* ---- drawing -------------------------------------------------------------------------------- */

static void DrawClipped(const char *s, int n, int x0, int x1, int y, int right) {
  int w = 0, i, fit = n;
  for (i = 0; i < n; i++) {
    w += CharWidth((int)(unsigned char)s[i]);
    if (w > x1 - x0 - 4) { fit = i; break; }
  }
  if (fit < n) { right = 0; w = 0; for (i = 0; i < fit; i++) w += CharWidth((int)(unsigned char)s[i]); }
  MoveTo(right ? x1 - 3 - w : x0 + 3, y);
  DrawText((Pointer)s, fit);
}

static int LineH(const gx_gcell *cell) {
  int pt = cell && cell->xf < grid->nxfs ? grid->xfs[cell->xf].size8 / 8 : 10;
  return Zoomed(pt > 10 ? pt + 2 : 10);
}

/* Where the line starting at i ends: at the last space that fits, else at the last character that fits. */
static int WrapEnd(const char *s, int n, int i, int room) {
  int w = 0, k, space = -1;
  for (k = i; k < n; k++) {
    w += CharWidth((int)(unsigned char)s[k]);
    if (w > room && k > i) return space > i ? space + 1 : k;
    if (s[k] == ' ') space = k;
  }
  return n;
}

static void WrapCell(const Rect *b, const char *s, int n, int lh, int va) {
  int i = 0, y = b->v1 + lh - 1, end, lines = 0, room;
  if (va == GX_VA_MIDDLE || va == GX_VA_BOTTOM) {               /* wrapped text starts at the top unless asked otherwise */
    for (end = 0; end < n; lines++) end = WrapEnd(s, n, end, b->h2 - b->h1 - 6);
    room = b->v2 - b->v1 - 2 - lines * lh;
    if (room > 0) y += va == GX_VA_MIDDLE ? room / 2 : room;
  }
  while (i < n && y < b->v2) {
    end = WrapEnd(s, n, i, b->h2 - b->h1 - 6);
    MoveTo(b->h1 + 3, y); DrawText((Pointer)(s + i), end - i);
    i = end; y += lh;
  }
}

static void Borders(const Rect *b, int kind) {          /* GX_BD_* */
  Rect in = *b;
  InsetRect(&in, 1, 1);
  if (kind & GX_BD_ALL) FrameRect(&in);
  if (kind & GX_BD_HEAVY_BOTTOM) { MoveTo(b->h1, b->v2 - 2); LineTo(b->h2 - 1, b->v2 - 2); }
  if (kind & GX_BD_TOP) { MoveTo(b->h1, in.v1); LineTo(b->h2 - 1, in.v1); }
  if (kind & GX_BD_BOTTOM) { MoveTo(b->h1, in.v2 - 1); LineTo(b->h2 - 1, in.v2 - 1); }
  if (kind & GX_BD_LEFT) { MoveTo(in.h1, b->v1); LineTo(in.h1, b->v2 - 1); }
  if (kind & GX_BD_RIGHT) { MoveTo(in.h2 - 1, b->v1); LineTo(in.h2 - 1, b->v2 - 1); }
}

/* The cell's background: the white inside it takes the colour. */
static void Fill(const Rect *b, int bg) {
  Rect in = *b;
  if (bg == 15) return;
  InsetRect(&in, 1, 1);
  SetPenMode(modeBIC); Dither(15 - bg); PaintRect(&in); SetPenMode(modeCopy); SetSolidPenPat(0);
}

/* Colour a cell drawn black on white. Inside t the black pixels become fg and the white ones bg (OR then XOR, exact for
 * every pair); the rest of the cell takes bg with BIC, so grid lines and borders stay black. */
static void ColorCell(const Rect *b, const Rect *t, int fg, int bg) {
  Rect in = *b, a, s;
  if (!fg) { Fill(b, bg); return; }
  InsetRect(&in, 1, 1);
  a = *t;
  if (a.v1 < in.v1 + 1) a.v1 = in.v1 + 1;                /* a pixel further in, so a border line keeps its own colour */
  if (a.v2 > in.v2 - 1) a.v2 = in.v2 - 1;
  if (a.h1 < in.h1) a.h1 = in.h1;
  if (a.h2 > in.h2) a.h2 = in.h2;
  if (a.h1 >= a.h2 || a.v1 >= a.v2) { Fill(b, bg); return; }
  SetPenMode(modeOR); Dither(fg ^ (15 - bg)); PaintRect(&a);
  if (bg != 15) {
    Dither(15 - bg);
    SetPenMode(modeXOR); PaintRect(&a);
    SetPenMode(modeBIC);
    SetRect(&s, in.h1, in.v1, in.h2, a.v1); PaintRect(&s);
    SetRect(&s, in.h1, a.v2, in.h2, in.v2); PaintRect(&s);
    SetRect(&s, in.h1, a.v1, a.h1, a.v2); PaintRect(&s);
    SetRect(&s, a.h2, a.v1, in.h2, a.v2); PaintRect(&s);
  }
  SetPenMode(modeCopy); SetSolidPenPat(0);
}

static int blank = 0;                  /* DrawSheet has just erased this place and drawn its grid lines */
static void DrawCell(gx_u32 r, gx_u16 c) {
  Rect b; char buf[ENTRY_MAX + 2]; int n, w, i, x, y, skip = 0, red = 0, fg = 0, ruleFg = -1, face, plain, align = 0, bg = 15, border; const gx_gcell *cell; const gx_xf *xf; const gx_tbl *t;
  if (!ColW((int)c) || !RowH((int)r) || Covered(r, c)) return;
  CellRect(r, c, &b);
  if (!blank) { EraseRect(&b); if (showLines) FrameRect(&b); }
  cell = CellAt(r, c);
  xf = &grid->xfs[cell && cell->xf < grid->nxfs ? (unsigned)cell->xf : 0];
  face = xf->face; border = xf->borders;
  if (xf->bg != GX_NOCOLOR) bg = QDColorIn(&grid->c, xf->bg, 15);
  if (sheet->ntables && (t = gx_sheet_table_at(sheet, r, c)) != NULL) {
    int tb = 15; TableLook(t, r, c, &face, &tb, &border); if (bg == 15) bg = tb;
  }
  if (sheet->cond.n) {
    int cfg = 0, cbg = 0;
    gx_grid_cond_look(grid, sheet, r, c, &cfg, &cbg);
    if (cbg) bg = QDColorIn(&grid->c, (gx_u8)cbg, 15);
    if (cfg) ruleFg = QDColorIn(&grid->c, (gx_u8)cfg, 0);
  }
  if (border) Borders(&b, border);
  if (showFormulas && cell && cell->type == GC_FORMULA) { n = EditText(r, c, buf, ENTRY_MAX); align = 1; }
  else n = CellText(r, c, buf, ENTRY_MAX);
  if (n <= 0) { Fill(&b, bg); return; }
  if (!align) align = xf->halign;
  if (!align) align = IsNumeric(cell) ? 3 : 1;
  CellFont(cell && cell->xf < grid->nxfs ? xf : NULL);
  if (cell && xf->fg != GX_NOCOLOR) fg = QDColorIn(&grid->c, xf->fg, 0);
  if (ruleFg >= 0) fg = ruleFg;
  plain = !(face & ~(GF_UNDERLINE | GF_STRIKE));
  if (!plain) SetTextFace(face & ~(GF_UNDERLINE | GF_STRIKE));
  if (cell && cell->xf < grid->nxfs && (xf->valign & GX_WRAP) && !IsNumeric(cell)) {
    WrapCell(&b, buf, n, LineH(cell), xf->valign & GX_VALIGN_MASK);
    SetTextFace(0); UseFont(0, 0);
    { Rect t = b; InsetRect(&t, 3, 2); ColorCell(&b, &t, fg, bg); }
    return;
  }
  w = TextWidth((Pointer)buf, n); i = n;
  if (w > b.h2 - b.h1 - 4) for (w = i = 0; i < n; i++) {      /* clip to the cell */
    int cw = CharWidth((int)(unsigned char)buf[i]);
    if (w + cw > b.h2 - b.h1 - 4) break;
    w += cw;
  }
  if (i < n) {
    if (IsNumeric(cell) && !(showFormulas && cell->type == GC_FORMULA)) {                                    /* a cut-off number reads as a different number */
      int cw = CharWidth('#');
      for (i = 0, w = 0; i < ENTRY_MAX && w + cw <= b.h2 - b.h1 - 4; i++, w += cw) buf[i] = '#';
    }
    align = 1;
  }
  x = align == 3 ? b.h2 - 3 - w : align == 2 ? b.h1 + (b.h2 - b.h1 - w) / 2 : b.h1 + 3;
  if (cell && cell->xf < grid->nxfs && align != 2) {            /* indent: from the side the text sits on */
    int in = 8 * (int)((xf->valign & GX_INDENT_MASK) >> GX_INDENT_SHIFT);
    if (in && w + in < b.h2 - b.h1 - 4) x += align == 3 ? -in : in;
  }
  y = b.v2 - 3;
  if (cell) {
    int va = xf->valign & GX_VALIGN_MASK, room = b.v2 - b.v1 - LineH(cell);
    if (room > 0 && va == GX_VA_TOP) y -= room; else if (room > 1 && va == GX_VA_MIDDLE) y -= room / 2;
    if (cell->type != GC_STR && xf->numfmt < grid->nfmts) {
      const char *f = grid->fmts[xf->numfmt];
      if (cell->type == GC_NUM && cell->num < 0 && strstr(f, "[Red]")) red = 1;
      if (align == 3 && buf[0] == ' ' && buf[1] == '$' && strstr(f, "* ")) {     /* accounting: the sign stays at the left edge */
        MoveTo(b.h1 + 4, y); DrawChar('$'); skip = 2; w -= CharWidth(' ') + CharWidth('$'); x = b.h2 - 3 - w;
      }
    }
  }
  MoveTo(x, y);
  DrawText((Pointer)(buf + skip), i - skip);
  if (!plain) SetTextFace(0);
  if (face & GF_UNDERLINE) { MoveTo(x, y + 1); LineTo(x + w, y + 1); }
  if (face & GF_STRIKE) { MoveTo(x, y - 3); LineTo(x + w, y - 3); }
  UseFont(0, 0);
  if (red && ruleFg < 0) fg = 4;
  { Rect t; SetRect(&t, x, b.v1 + 1, x + w, b.v2 - 1); ColorCell(&b, &t, fg, bg); }
}

static int Filtered(int c) {
  gx_u32 i;
  for (i = 0; i < sheet->filt.n; i++) if ((int)sheet->filt.v[i].c1 == c) return 1;
  return 0;
}

static void DrawHeaders(const Rect *vis) {          /* only those in sight: each one is slow */
  Rect b; int r, c, pass, under = orgX || orgY, fr = FrozenR(); char t[8];   /* unscrolled, no cell is under a header to erase */
  for (pass = 0; pass < 2 && vis->v1 < orgY + TOP_Y + HDR_H + 1; pass++)   /* scrolling ones first, frozen ones over them */
    for (c = 0; c < NCOLS; c++) {
      if ((c < FrozenC()) != pass || !ColW(c)) continue;
      b.v1 = TOP_Y + orgY; b.v2 = b.v1 + HDR_H + 1; b.h1 = colX[c] + (pass ? orgX : 0); b.h2 = b.h1 + ColW(c) + 1;
      if (b.h1 >= vis->h2) { if (pass) continue; break; }
      if (b.h2 <= vis->h1) continue;
      if (under) EraseRect(&b);
      FrameRect(&b);
      t[0] = (char)('A' + c); t[1] = Filtered(c) ? '*' : 0;
      MoveTo((b.h1 + b.h2) / 2 - 3, b.v2 - 3); DrawText((Pointer)t, t[1] ? 2 : 1);
    }
  for (pass = 0; pass < 2 && vis->h1 < orgX + HDR_W + 1; pass++)
    for (r = 0; r < NROWS; r++) {
      int n;
      if ((r < fr) != pass || rowY[r + 1] == rowY[r]) continue;
      b.v1 = rowY[r] + (pass ? orgY : 0); b.v2 = b.v1 + (rowY[r + 1] - rowY[r]) + 1; b.h1 = orgX; b.h2 = orgX + HDR_W + 1;
      if (b.v1 >= vis->v2) { if (pass) continue; break; }
      if (b.v2 <= vis->v1) continue;
      if (under) EraseRect(&b);
      FrameRect(&b);
      n = 0;                                       /* by hand: sprintf shows up in a repaint */
      if (r >= 9) t[n++] = (char)('0' + (r + 1) / 10);
      t[n++] = (char)('0' + (r + 1) % 10);
      MoveTo(orgX + HDR_W - 4 - n * 6, b.v2 - 3); DrawText((Pointer)t, n);
    }
  SetRect(&b, orgX, TOP_Y + orgY, orgX + HDR_W + 1, TOP_Y + orgY + HDR_H + 1); EraseRect(&b); FrameRect(&b);
  if (vis->v1 >= orgY + TOP_Y + HDR_H + 1) return;             /* what follows is all above that */
  SetRect(&b, orgX, orgY + BAR_SHOWN, orgX + 640, orgY + TOP_Y); EraseRect(&b);   /* the gap under the entry bar, last: a row number scrolled half way up reaches into it */
  if (showRul) {                                             /* inches across the sheet, at 72 pixels each */
    int k, base = orgY + BAR_SHOWN + RUL_H - 1;
    MoveTo(orgX, base); LineTo(orgX + 640, base);
    for (k = 0; k < 200; k++) {
      int x = HDR_W + Zoomed(k * 9);
      if (x > orgX + 640) break;
      if (x < orgX + HDR_W) continue;
      MoveTo(x, base); LineTo(x, base - (k % 8 == 0 ? 6 : k % 4 == 0 ? 4 : 2));
      if (k && k % 8 == 0) { int n = sprintf(t, "%d", k / 8); MoveTo(x + 2, base - 1); DrawText((Pointer)t, n); }
    }
  }
}

/* Is this part of the cell on screen, not under the headers or a frozen pane? */
static int Shows(int r, int c, const Rect *b, const Rect *vis) {
  if (b->v2 <= vis->v1 || b->v1 >= vis->v2 || b->h2 <= vis->h1 || b->h1 >= vis->h2) return 0;
  if (r >= FrozenR() && b->v1 < rowY[FrozenR()] + orgY) return 0;
  if (c >= FrozenC() && b->h1 < colX[FrozenC()] + orgX) return 0;
  return 1;
}

/* Cell by cell, because frozen and scrolling cells of one selection are apart on screen. */
static void InvertSelection(void) {
  Rect b, vis; int r, c;
  GetPortRect(&vis);
  for (r = (int)R1(); r <= (int)R2(); r++) for (c = (int)C1(); c <= (int)C2(); c++) {
    if (!ColW(c) || !RowH(r) || Covered((gx_u32)r, (gx_u16)c)) continue;
    CellRect((gx_u32)r, (gx_u16)c, &b);
    if (!Shows(r, c, &b, &vis)) continue;
    b.v1++; b.h1++; b.v2--; b.h2--;
    InvertRect(&b);
  }
  selShown = !selShown;
}

/* The text being typed with its caret, from x to the edge at `right`; scrolls so the caret stays in sight. */
static void DrawEntry(int x, int right, int base) {
  int from = 0, i, w = 0, n;
  for (i = 0; i < entryAt; i++) w += CharWidth((int)(unsigned char)entry[i]);
  while (from < entryAt && x + w > right - 2) w -= CharWidth((int)(unsigned char)entry[from++]);
  for (n = entryAt, i = x + w; n < entryLen && i + CharWidth((int)(unsigned char)entry[n]) <= right; n++) i += CharWidth((int)(unsigned char)entry[n]);
  MoveTo(x, base); DrawText((Pointer)(entry + from), n - from);
  MoveTo(x + w, base - 8); LineTo(x + w, base + 1);
}

/* while typing, the cell itself shows the entry and the caret too */
static void DrawEditCell(void) {
  Rect b;
  CellRect(selR, selC, &b);
  EraseRect(&b); FrameRect(&b);
  DrawEntry(b.h1 + 3, b.h2 - 2, b.v2 - 3);
}

static void DrawBar(const Rect *vis) {
  Rect bar; char ref[16]; gx_wbuf w; int n;
  if (!showBar) return;
  bar.v1 = vis->v1; bar.v2 = vis->v1 + BAR_H; bar.h1 = vis->h1; bar.h2 = vis->h2;
  EraseRect(&bar);
  FrameRect(&bar);
  gx_wb_init(&w);
  gx_grid_cell_ref(&w, selR, selC);
  n = FromWbuf(&w, ref, 12);
  gx_wb_free(&w);
  MoveTo(bar.h1 + 4, bar.v2 - 4); DrawText((Pointer)ref, n);
  if (grid->nsheets > 1) {                                      /* sheet name and place, at the right */
    char tab[48]; int k = sprintf(tab, "%.31s  %u of %u", sheet->name, (unsigned)cur + 1, (unsigned)grid->nsheets);
    MoveTo(bar.h2 - 8 * k - 8, bar.v2 - 4); DrawText((Pointer)tab, k);
  }
  MoveTo(bar.h1 + 40, bar.v2 - 4);
  if (painting) { MoveTo(bar.h1 + 40, bar.v2 - 4); DrawText((Pointer)"Painting: click a cell, or press Return (Esc: stop)", 51); return; }
  if (editing) {
    DrawEntry(bar.h1 + 40, bar.h2 - 4, bar.v2 - 4);
  } else {
    char buf[ENTRY_MAX + 2]; int k = EditText(selR, selC, buf, ENTRY_MAX);
    DrawText((Pointer)buf, k);
  }
  if (!editing && sheet->ndvals) {
    const gx_dval *v = gx_sheet_dval_at(sheet, selR, selC);
    const char *p = v ? strstr(v->rule, " ? ") : NULL, *q;
    if (p) {
      p += 3; q = strstr(p, " ! ");
      MoveTo(bar.h1 + 300, bar.v2 - 4); DrawText((Pointer)p, q ? (int)(q - p) : (int)strlen(p));
    }
  }
}

/* StartDrawing leaves the document's port origin at the scroll position. The Window Manager must find it at
 * (0,0): otherwise it computes visRgn and scrolls in the wrong place and the sheet stops drawing. */
static void Park(void) { if (docWindow) { StartDrawing(docWindow); SetOrigin(0, 0); } }
static void ScrollTo(int x, int y) { Park(); SetContentOrigin(x, y, docWindow); StartDrawing(docWindow); }

/* Is all of the content on screen? Pixels off it cannot be moved into sight. */
static int Whole(const Rect *port) {
  const Region *v = *GetVisHandle();
  const Rect *b = (const Rect *)((const char *)v + 2);
  return v->rgnSize == 10 && b->v1 <= port->v1 && b->h1 <= port->h1 && b->v2 >= port->v2 && b->h2 >= port->h2;
}

static int scrolling = 0;             /* Select is scrolling and will draw what that uncovers itself */
static int keptX = 0, keptY = 0;       /* how far ScrollKeep moved the pixels; 0, 0: repaint */
static int drawnX = 0, drawnY = 0, drawnW = 0, drawnH = 0;    /* the window as last drawn */

/* Moves only the pixels that scroll, so the headers and frozen panes need no redraw (SetContentOrigin moves them too). */
static void ScrollKeep(int x, int y) {
  static RegionHndl gap = NULL;
  Rect port, body; int dx = x - drawnX, dy = y - drawnY;
  keptX = keptY = 0;
  Park();
  GetPortRect(&port);
  if (!gap) gap = NewRgn();
  SetRect(&body, dx ? colX[FrozenC()] + 1 : port.h1, dy ? rowY[FrozenR()] + 1 : TOP_Y, port.h2, port.v2);
  /* sideways only by multiples of 8 (the dithered colours); a merged block may lie on both sides of a frozen edge */
  if (!Whole(&port) || (dx && dy) || (dx & 7) || port.h2 - port.h1 != drawnW || port.v2 - port.v1 != drawnH ||
      abs(dx) >= body.h2 - body.h1 || abs(dy) >= body.v2 - body.v1 || (sheet->nmerges && (FrozenR() || FrozenC()))) {
    SetContentOrigin(x, y, docWindow); StartDrawing(docWindow); return;
  }
  ScrollRect(&body, -dx, -dy, gap);
  keptX = dx; keptY = dy;
  SetContentOrigin2(0, x, y, docWindow);
  StartDrawing(docWindow);
}

/* The width leaves a multiple of 8 to scroll, so the last step to the right moves pixels too (ScrollKeep). */
static void DataSize(void) {
  Rect port;
  if (!docWindow) return;
  Park(); GetPortRect(&port);
  SetDataSize(DataW() + ((port.h2 - port.h1 - DataW()) & 7), DataH(), docWindow); StartDrawing(docWindow);
}

/* The grid lines of the empty cells, each drawn once: framing them one by one took a third of a repaint. */
static void GridLines(const Rect *d) {
  int i, x1 = colX[0], x2 = colX[NCOLS], y1 = rowY[0], y2 = rowY[NROWS];
  if (x1 < d->h1) x1 = d->h1;
  if (x2 > d->h2) x2 = d->h2;
  if (y1 < d->v1) y1 = d->v1;
  if (y2 > d->v2) y2 = d->v2;
  if (x1 > x2 || y1 > y2) return;
  for (i = 0; i <= NROWS && rowY[i] <= y2; i++) if (rowY[i] >= y1) { MoveTo(x1, rowY[i]); LineTo(x2, rowY[i]); }
  for (i = 0; i <= NCOLS && colX[i] <= x2; i++) if (colX[i] >= x1) { MoveTo(colX[i], y1); LineTo(colX[i], y2); }
}

/* Can a scrolling cell be left to the erased window and GridLines? */
static int Plain(int r, int c) {
  const gx_xf *x = &grid->xfs[0];
  return showLines && !sheet->ntables && !sheet->cond.n && x->bg == GX_NOCOLOR && !x->borders &&
         !(sheet->nmerges && gx_sheet_merge_at(sheet, (gx_u32)r, (gx_u16)c)) && !CellAt((gx_u32)r, (gx_u16)c);
}

/* Might the cell's text reach outside it, so that the empty cells drawn after it have to be erased after all? */
static int Spills(int r, int c) {
  const gx_gcell *cell = CellAt((gx_u32)r, (gx_u16)c);
  const gx_xf *x;
  if (!cell || cell->xf >= grid->nxfs) return gzoom != 100;
  x = &grid->xfs[cell->xf];
  return gzoom != 100 || x->font || x->size8 != 80 || (x->face & GF_ITALIC) || (x->valign & GX_WRAP);
}

/* Everything in the window except the selection. vis is the window, d the part of it to draw. */
static void DrawSheet(const Rect *vis, Rect *d) {
  int i, j, pass, seen, spilled = 0, fr = FrozenR(), fc = FrozenC(), pinY = orgY + rowY[fr], pinX = orgX + colX[fc];
  int in = showLines ? 1 : 0;                          /* a neighbour that shares only a grid line with d need not be drawn */
  if (sheet->ncells > BUSY_DRAW && (long)(d->v2 - d->v1) * (d->h2 - d->h1) > (long)BUSY_DRAW * ROW_H * COL_W) Busy();
  seen = Whole(d);
  EraseRect(d);
  if (showLines) GridLines(d);
  for (pass = 0; pass < 4; pass++) for (i = 0; i < NROWS; i++) {   /* scrolling cells, frozen rows, frozen columns, corner */
    int top, left;
    if ((i < fr) != (pass == 1 || pass == 3) || rowY[i + 1] == rowY[i]) continue;    /* no calls here: 400 turns */
    top = rowY[i] + (i < fr ? orgY : 0);              /* a merged block is drawn from its first cell: it may start above */
    if (top >= d->v2 - in) { if (i < fr) continue; break; }          /* further rows are further down */
    if (!sheet->nmerges && (rowY[i + 1] + 1 - in + top - rowY[i] <= d->v1 || (i >= fr && rowY[i + 1] <= pinY))) continue;   /* or wholly under what is pinned */
    for (j = 0; j < NCOLS; j++) {
      Rect b;
      if ((j < fc) != (pass >= 2) || colX[j + 1] == colX[j]) continue;
      left = colX[j] + (j < fc ? orgX : 0);
      if (left >= d->h2 - in) { if (j < fc) continue; break; }
      if (!sheet->nmerges && (colX[j + 1] + 1 - in + left - colX[j] <= d->h1 || (j >= fc && colX[j + 1] <= pinX))) continue;
      if (!pass && !spilled && Plain(i, j)) continue;
      CellRect((gx_u32)i, (gx_u16)j, &b);
      /* an update is clipped to the newly shown edge: the rest is not worth the work */
      if (b.v2 > d->v1 && b.v1 < d->v2 && b.h2 > d->h1 && b.h1 < d->h2 && (seen || RectInRgn(&b, GetVisHandle()))) {
        blank = !pass && !spilled && !sheet->nmerges;
        DrawCell((gx_u32)i, (gx_u16)j);
        blank = 0;
        if (!pass && !spilled) spilled = Spills(i, j);
      }
    }
  }
  DrawHeaders(d);
  if (d->v1 < vis->v1 + BAR_H) DrawBar(vis);
}

static Rect edge;                      /* what DrawContents drew last, from the window's corner */
static void DrawContents(void) {
  Rect r, d; const Rect *box;
  if (scrolling) return;
  curFont = -1; UseFont(0, 0);
  GetPortRect(&r);
  selShown = 0;
  if (!grid || message) {
    EraseRect(&r);
    MoveTo(r.h1 + 10, r.v1 + 24);
    { const char *m = message ? message : "No grid open."; DrawText((Pointer)m, (int)strlen(m)); }
    return;
  }
  Layout();
  orgX = r.h1; orgY = r.v1;
  box = (const Rect *)((char *)*GetVisHandle() + 2);   /* a scroll draws only the new edge: do not walk the rest */
  d = r;
  if (box->v1 > d.v1) d.v1 = box->v1;
  if (box->h1 > d.h1) d.h1 = box->h1;
  if (box->v2 < d.v2) d.v2 = box->v2;
  if (box->h2 < d.h2) d.h2 = box->h2;
  SetRect(&edge, d.h1 - r.h1, d.v1 - r.v1, d.h2 - r.h1, d.v2 - r.v1);
  DrawSheet(&r, &d);
  if (editing) DrawEditCell(); else InvertSelection();
}

/* drawnX.. record where the pinned parts are on screen. TaskMaster's own update after a scroll also runs DrawContents, but
 * clipped to the newly shown edge, so orgX and orgY cannot tell the event loop whether they are still owed a redraw. */
static void Drawn(const Rect *vis) { drawnX = vis->h1; drawnY = vis->v1; drawnW = vis->h2 - vis->h1; drawnH = vis->v2 - vis->v1; }
static void RedrawAll(void) {
  Rect vis;
  if (!docWindow) return;
  StartDrawing(docWindow);
  DrawContents();
  GetPortRect(&vis); Drawn(&vis);
  ValidRect(&vis);                                     /* or a pending update event draws it all again */
}

/* Draws one part of the window after a scroll, with what was inverted or being typed there. */
static void DrawPart(const Rect *vis, int h1, int v1, int h2, int v2) {
  Rect d, open;
  SetRect(&d, h1, v1, h2, v2);
  ClipRect(&d);
  curFont = -1; UseFont(0, 0);
  DrawSheet(vis, &d);
  if (editing) DrawEditCell(); else if (selShown) { InvertSelection(); selShown = 1; }
  SetRect(&open, -16000, -16000, 16000, 16000); ClipRect(&open);   /* nothing else clips a window's port */
  ValidRect(&d);
}

/* TaskMaster scrolled: all the pixels moved and it drew the new edge, pinned parts included. Draw the parts that stay put
 * (the bar, headers and frozen panes, which moved too) where it did not. Anything else is repainted whole.
 * With the button held it scrolls several times first: only the last edge is right, the pinned parts in the others moved on. */
static void ScrollPaint(void) {
  static RegionHndl gap = NULL;
  Rect vis, pin; int dx, dy, x, y, i, from;
  if (!docWindow) return;
  StartDrawing(docWindow);
  GetPortRect(&vis);
  dx = vis.h1 - drawnX; dy = vis.v1 - drawnY;
  /* the dithered colours depend on the column a pixel is in, so only multiples of 8 keep them right sideways */
  if (!grid || message || !Whole(&vis) || (dx && dy) || (dx & 7) || vis.h2 - vis.h1 != drawnW || vis.v2 - vis.v1 != drawnH ||
      dx >= drawnW || -dx >= drawnW || dy >= drawnH || -dy >= drawnH) { RedrawAll(); return; }
  Layout();
  orgX = vis.h1; orgY = vis.v1;
  if (dy) {
    y = rowY[FrozenR()] + orgY + 1; from = vis.v1;
    if (dy < 0) {                                            /* above from is the last new edge */
      y -= dy; if (!edge.v1 && !edge.h1 && edge.h2 >= drawnW) from += edge.v2 < -dy ? edge.v2 : -dy;
    }
    else if (dy <= TOP_Y) {                                  /* the letters and frozen rows are still on screen, a little higher */
      SetRect(&pin, vis.h1, vis.v1 + TOP_Y - dy, vis.h2, y);
      if (!gap) gap = NewRgn();
      ScrollRect(&pin, 0, dy, gap);
      DrawPart(&vis, vis.h1, vis.v1, vis.h2, vis.v1 + TOP_Y);
      from = y;
    }
    for (i = FrozenR(); i < NROWS; i++) if (rowY[i] < y - 1 && rowY[i + 1] + 1 > y) { y = rowY[i + 1] + 1; break; }   /* no row half drawn */
    if (from < y) DrawPart(&vis, vis.h1, from, vis.h2, y);
  } else {
    DrawPart(&vis, vis.h1, vis.v1, vis.h2, vis.v1 + TOP_Y);
    x = colX[FrozenC()] + orgX + 1; from = vis.h1;
    if (dx < 0) { x -= dx; if (!edge.v1 && !edge.h1 && edge.v2 >= drawnH) from += edge.h2 < -dx ? edge.h2 : -dx; }
    for (i = FrozenC(); i < NCOLS; i++) if (colX[i] < x - 1 && colX[i + 1] + 1 > x) { x = colX[i + 1] + 1; break; }
    DrawPart(&vis, from, vis.v1 + TOP_Y, x, vis.v2);
  }
  Drawn(&vis);
}

/* After ScrollKeep: draw the uncovered edge and the bar. */
static void ScrollEdge(void) {
  Rect vis;
  if (!keptX && !keptY) { RedrawAll(); return; }
  StartDrawing(docWindow);
  GetPortRect(&vis);
  Layout();
  orgX = vis.h1; orgY = vis.v1;
  if (keptX) DrawPart(&vis, vis.h1, vis.v1, vis.h2, vis.v1 + TOP_Y);    /* the ruler does not move with the pixels */
  else { Rect bar; curFont = -1; UseFont(0, 0); DrawBar(&vis); SetRect(&bar, vis.h1, vis.v1, vis.h2, vis.v1 + BAR_H); ValidRect(&bar); }
  if (keptY > 0) DrawPart(&vis, vis.h1, vis.v2 - keptY, vis.h2, vis.v2);
  if (keptY < 0) DrawPart(&vis, vis.h1, rowY[FrozenR()] + orgY + 1, vis.h2, rowY[FrozenR()] + orgY + 1 - keptY);
  if (keptX > 0) DrawPart(&vis, vis.h2 - keptX, vis.v1 + TOP_Y, vis.h2, vis.v2);
  if (keptX < 0) DrawPart(&vis, colX[FrozenC()] + orgX + 1, vis.v1 + TOP_Y, colX[FrozenC()] + orgX + 1 - keptX, vis.v2);
  Drawn(&vis);
  InvertSelection();
}

static void SelHide(void) { if (docWindow && selShown) { StartDrawing(docWindow); InvertSelection(); } }

static void RefreshBar(void) {
  Rect vis;
  StartDrawing(docWindow);
  curFont = -1; UseFont(0, 0);
  GetPortRect(&vis);
  DrawBar(&vis);
  if (editing) DrawEditCell();
}

static void EnsureSelVisible(void) {
  Rect vis, b; int nx, ny;
  GetPortRect(&vis);
  CellRect(selR, selC, &b);
  nx = vis.h1; ny = vis.v1;
  if ((int)selC >= FrozenC()) { if (b.h1 - colX[FrozenC()] < vis.h1) nx = b.h1 - colX[FrozenC()]; else if (b.h2 > vis.h2) nx = b.h2 - (vis.h2 - vis.h1); }
  if ((int)selR >= FrozenR()) { if (b.v1 - rowY[FrozenR()] < vis.v1) ny = b.v1 - rowY[FrozenR()]; else if (b.v2 > vis.v2) ny = b.v2 - (vis.v2 - vis.v1); }
  nx = nx > vis.h1 ? (nx + 7) & ~7 : nx & ~7;            /* ScrollKeep moves pixels sideways only by multiples of 8 */
  if (nx < 0) nx = 0;
  if (ny < 0) ny = 0;
  if (nx != vis.h1 || ny != vis.v1) { if (scrolling) ScrollKeep(nx, ny); else ScrollTo(nx, ny); }
}

/* Check marks of Table > Header Row .. Banded Columns follow the table under the cursor. */
static void TableChecks(void) {
  static const int bit[6] = { GX_TB_HEADER, GX_TB_TOTAL, GX_TB_BANDR, GX_TB_FIRST, GX_TB_LAST, GX_TB_BANDC };
  const gx_tbl *t = sheet ? gx_sheet_table_at(sheet, selR, selC) : NULL; int i;
  for (i = 0; i < 6; i++) CheckMItem(t && (t->flags & bit[i]), 555 + i);
}

/* The sheet on screen is current and nothing is inverted: the bar and the selection are all that is left to draw. */
static void ShowSelection(void) { RefreshBar(); InvertSelection(); }

static void Select(gx_u32 r, gx_u16 c, int extend) {
  int cancelled = editing, x = orgX, y = orgY; Rect vis;
  if (!grid) return;
  if (r >= NROWS) r = NROWS - 1;
  if (c >= NCOLS) c = NCOLS - 1;
  if (editing) { editing = 0; entryLen = 0; entry[0] = 0; }
  if (sheet->nmerges) { const gx_merge *m = gx_sheet_merge_at(sheet, r, c); if (m) { r = m->r1; c = m->c1; } }
  SelHide();
  selR = r; selC = c;
  if (!extend) { ancR = r; ancC = c; }
  StartDrawing(docWindow);
  scrolling = 1; EnsureSelVisible(); scrolling = 0;
  TableChecks();
  GetPortRect(&vis);
  if (cancelled) { RedrawAll(); return; }
  if (vis.h1 != x || vis.v1 != y) ScrollEdge();
  else ShowSelection();
}

static void SelectCell(gx_u32 r, gx_u16 c) { Select(r, c, 0); }

/* ---- editing -------------------------------------------------------------------------------- */

/* shortcut: in manual mode a newly typed formula shows nothing until Calculate Now. */
static void Recalc(void) { if (manualCalc) grid->calc_ok = 0; else { BusyIfLarge(); gx_grid_recalc(grid); } }
/* The same after an edit of the cells in a only. */
static void RecalcArea(const gx_area *a) { if (manualCalc) grid->calc_ok = 0; else { BusyIfLarge(); gx_grid_recalc_area(grid, a); } }

static int quiet = 0;                  /* the same command changes more: draw after its last change */
static void Shown(void);
static void Changed(void) { Recalc(); Shown(); }
/* The same after a core edit that calculated what it changed. rc: it refused, or stopped half way. */
static void Edited(int rc) { if (rc) { SysBeep(); Changed(); } else Shown(); }
/* The document was changed and recalculated. */
static void Shown(void) {
  dirty = 1; if (quiet) return;
  editing = 0; entryLen = 0; entry[0] = 0;
  Layout();
  DataSize();
  TableChecks();
  RedrawAll();
}

/* The cursor place kept with an undo step: sheet, column, row. */
static gx_u32 Place(void) { return (cur << 24) | ((gx_u32)selC << 16) | selR; }
static void Mark(void) {                       /* call before changing the document */
  gx_wbuf w;
  if (!grid) return;
  BusyIfLarge();
  gx_wb_init(&w);
  /* no record for this change: older cell records would then land on shifted cells, so drop them all */
  if (gx_grid_save(grid, &w) != 0 || w.err) { gx_wb_free(&w); gx_hist_clear(&hist); SysBeep(); return; }
  gx_hist_mark(&hist, &w, Place());
}

/* Undo step for an edit of the cells in a only: much quicker than saving the document. whole: and of the sheet's sizes, merges, rules. */
static void MarkCells(const gx_area *a, int whole) {
  gx_wbuf w;
  if ((a->r2 - a->r1 + 1) * (a->c2 - a->c1 + 1) > BUSY_CELLS) BusyIfLarge();
  gx_wb_init(&w);
  if (gx_cells_snap(grid, a, whole, &w) != 0 || w.err) { gx_wb_free(&w); gx_hist_clear(&hist); SysBeep(); return; }
  gx_hist_mark(&hist, &w, Place());
}
/* Could a cell in or next to the visible part of a paint outside itself? Then a alone cannot be drawn right. */
static int SpillsIn(const gx_area *a) {
  Rect vis; int r, c;
  if (gzoom != 100 || !docWindow) return 1;
  StartDrawing(docWindow); GetPortRect(&vis);
  for (r = a->r1 ? (int)a->r1 - 1 : 0; r < NROWS && r <= (int)a->r2 + 2 && rowY[r] < vis.v2; r++) {
    if (rowY[r + 1] <= vis.v1) continue;
    for (c = a->c1 ? (int)a->c1 - 1 : 0; c < NCOLS && c <= (int)a->c2 + 1 && colX[c] < vis.h2; c++) if (CellAt((gx_u32)r, (gx_u16)c) && Spills(r, c)) return 1;
  }
  return 0;
}
static int Unpinned(gx_u32 r, gx_u16 c); static int Relook(int draw);
/* Draws one cell and nothing else. 0: it cannot, the cell is half under a frozen pane, or its letters are larger than the
 * normal ones and reach over the line below, into cells that would then have to be drawn too. */
static int DrawAlone(gx_u32 r, gx_u16 c) {
  const gx_gcell *x = CellAt(r, c);
  if (!Unpinned(r, c) || (x && x->xf < grid->nxfs && grid->xfs[x->xf].size8 > 80)) return 0;
  DrawCell(r, c); return 1;
}
/* Draws the formulas that the recalculation changed, except in a, which is drawn already. 0: it cannot, see DrawAlone. */
static int Results(const gx_area *a, const Rect *vis) {
  gx_u32 k; gx_gcell *x; Rect b;
  curFont = -1; UseFont(0, 0);
  for (k = sheet->ncells, x = sheet->cells; k; k--, x++) if (x->row >= a->r1 && x->row <= a->r2 && x->col >= a->c1 && x->col <= a->c2) x->vis = 0;
  x = gx_sheet_cell(sheet, selR, selC);                                 /* Relook leaves out the active cell */
  CellRect(selR, selC, &b);
  if (x && x->type == GC_FORMULA && GX_CHANGED(x) && Shows((int)selR, (int)selC, &b, vis) && !DrawAlone(selR, selC)) return 0;
  return Relook(1);
}
/* Shown() when only cells of a changed, and if calculated, results of formulas anywhere: draws no more than those.
 * spilled: SpillsIn before the change. calculated 2: also in manual mode. */
static int wasX[NCOLS + 1], wasY[NROWS + 1];
static void ShownIn(const gx_area *a, int spilled, int calculated) {
  Rect vis, b, e;
  if (quiet || !docWindow || editing || spilled || a->sheet != cur || sheet->cond.n || sheet->nmerges || (int)a->r1 < FrozenR() || (int)a->c1 < FrozenC()) { Shown(); return; }
  memcpy(wasX, colX, sizeof wasX); memcpy(wasY, rowY, sizeof wasY);
  Layout();
  if (memcmp(wasX, colX, sizeof wasX) || memcmp(wasY, rowY, sizeof wasY) || SpillsIn(a)) { Shown(); return; }
  StartDrawing(docWindow);
  GetPortRect(&vis);
  if (vis.h1 != drawnX || vis.v1 != drawnY || vis.h2 - vis.h1 != drawnW || vis.v2 - vis.v1 != drawnH) { Shown(); return; }
  dirty = 1;
  orgX = vis.h1; orgY = vis.v1;
  SelHide();
  CellRect(a->r1, a->c1, &b); CellRect(a->r2, a->c2, &e);
  b.h2 = e.h2; b.v2 = e.v2;
  if (b.h1 < orgX + colX[FrozenC()]) b.h1 = orgX + colX[FrozenC()];
  if (b.v1 < orgY + rowY[FrozenR()]) b.v1 = orgY + rowY[FrozenR()];
  if (b.h2 > vis.h2) b.h2 = vis.h2;
  if (b.v2 > vis.v2) b.v2 = vis.v2;
  if (b.h1 < b.h2 && b.v1 < b.v2) DrawPart(&vis, b.h1, b.v1, b.h2, b.v2);
  if (calculated > (manualCalc != 0) && !Results(a, &vis)) { Shown(); return; }
  TableChecks();
  ShowSelection();
}
static gx_area selA; static gx_u32 lastRow; static int spillA;      /* the block that is being changed; what was there before */
/* Call before and after a change of looks: a format cannot change a value. all: merges or rules changed too, draw everything. */
static void LookAt(void) {
  selA.sheet = cur; selA.r1 = R1(); selA.r2 = R2(); selA.c1 = C1(); selA.c2 = C2();
  lastRow = gx_sheet_last(sheet); spillA = SpillsIn(&selA);
}
static void LookDone(int all) {
  int last = gx_sheet_last(sheet) != lastRow;
  if (!manualCalc) gx_grid_recalc_look(grid, &selA, lastRow); else if (last) grid->calc_ok = 0;
  if (all) Shown(); else ShownIn(&selA, spillA, last);
}
/* The undo step for a command that changes cells of one block, and nothing else but this sheet's sizes, merges and rules. */
static void MarkArea(gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  LookAt(); selA.r1 = r1; selA.c1 = c1; selA.r2 = r2 < NROWS ? r2 : NROWS - 1; selA.c2 = c2 < NCOLS ? c2 : NCOLS - 1;
  spillA = SpillsIn(&selA);
  MarkCells(&selA, 1);
}
static void MarkSel(void) { MarkArea(R1(), C1(), R2(), C2()); }
/* After it, if values may have changed in the block. all: as for LookDone. */
static void Touched(int all) { RecalcArea(&selA); if (all) Shown(); else ShownIn(&selA, spillA, 1); }
/* Rows were hidden or shown: SUBTOTAL skips hidden rows. */
static void RowsTouched(gx_u32 r1, gx_u32 r2) { selA.sheet = cur; selA.r1 = r1; selA.r2 = r2; selA.c1 = 0; selA.c2 = NCOLS - 1; Touched(1); }

static void CursorAt(gx_u32 at) {
  cur = at >> 24; if (cur >= grid->nsheets) cur = 0;
  sheet = grid->sheets[cur];
  selC = ancC = (gx_u16)((at >> 16) & 0xFF); selR = ancR = at & 0xFFFFUL;
}

/* A step is a record of one block (typing, formats, paste, sizes) or of an insert or delete, or a saved copy of the whole document.
 * shortcut: the latter (sheets, names, tables, Replace) are saved and reloaded whole, slow on big documents. */
static void Undo(int redo) {
  const gx_snap *top; gx_wbuf w; gx_u8 *p; gx_u32 n, at; gx_grid *g = NULL; gx_area a; gx_shift op; int spill = 0;
  if (!grid || message) return;
  if (editing) { editing = 0; entryLen = 0; entry[0] = 0; RedrawAll(); return; }
  for (;;) {
    top = gx_hist_top(&hist, redo);
    if (!top) { SysBeep(); return; }
    gx_wb_init(&w);
    if (GX_IS_CELLS(top->p)) {
      gx_cells_head(top->p, top->n, &a); spill = a.sheet != cur || SpillsIn(&a);
      if (top->n > 10L * BUSY_CELLS) Busy();
      if (gx_cells_swap(grid, top->p, top->n, &w, &a) != 0 || w.err) { grid->calc_ok = 0; gx_wb_free(&w); SysBeep(); return; }
    } else if (GX_IS_SHIFT(top->p)) {
      BusyIfLarge();
      a.sheet = cur; a.r1 = 0; a.r2 = NROWS - 1; a.c1 = 0; a.c2 = NCOLS - 1; spill = SpillsIn(&a);
      SelHide();
      if (gx_shift_swap(grid, top->p, top->n, &w, &op) != 0 || w.err) { gx_wb_free(&w); SysBeep(); ShowSelection(); return; }
      if (op.sheet != cur) spill = 1;                       /* another sheet is on the screen */
    } else if (BusyIfLarge(), gx_grid_save(grid, &w) != 0 || w.err) { gx_wb_free(&w); SysBeep(); return; }
    if (w.len != top->n || memcmp(w.p, top->p, (size_t)w.len)) break;
    gx_wb_free(&w); gx_hist_drop_top(&hist, redo);              /* a step that changes nothing */
  }
  if (GX_IS_CELLS(top->p)) {
    gx_area b; int only; gx_u32 head = gx_cells_head(top->p, top->n, &b);
    only = head <= w.len && !memcmp(w.p, top->p, (size_t)head);     /* no size, merge or rule came back */
    at = top->tag;
    gx_hist_swap(&hist, redo, &w, Place());
    SelHide();
    CursorAt(at);
    if (a.r1 <= a.r2) RecalcArea(&a);             /* else only looks came back */
    if (only) ShownIn(&b, spill, a.r1 <= a.r2); else Shown();
  } else if (GX_IS_SHIFT(top->p)) {
    at = top->tag;
    gx_hist_swap(&hist, redo, &w, Place());
    CursorAt(at);
    if (gx_shift_recalc(grid, &op)) Changed(); else ShownMoved(&op, spill);
  } else {
    if (!gx_hist_step(&hist, redo, &w, Place(), &p, &n, &at)) { SysBeep(); return; }
    if (gx_grid_load(p, n, &g) != 0 || !g) { gx_free(p); SysBeep(); return; }
    gx_free(p);
    SelHide();
    gx_grid_free(grid); grid = g;
    CursorAt(at);
    if (g->calc_ok) Shown(); else Changed();
  }
  EnsureSelVisible();
}

static void Used(const char *name) {
  int i;
  for (i = 0; i < NRECENT - 1 && strcmp(recent[i], name); i++) ;
  for (; i > 0; i--) strcpy(recent[i], recent[i - 1]);
  strncpy(recent[0], name, sizeof recent[0] - 1);
}
/* remember every known function a typed formula calls */
static void NoteUsed(const char *s) {
  char name[14]; int n = 0;
  if (*s != '=') return;
  for (s++; *s; s++) {
    if (isalnum((unsigned char)*s)) { if (n < 13) name[n++] = (char)toupper((unsigned char)*s); continue; }
    name[n] = 0;
    if (*s == '(' && n && gx_func_known(name)) Used(name);
    n = 0;
  }
}
static int Notice(const char *msg);
static int refused = 0;                            /* the last entry broke a validation rule */
/* A typed amount or date that does not fit would show as ####: widen its column to hold it. */
static void FitTyped(void) {
  const gx_gcell *x = gx_sheet_cell(sheet, selR, selC); char buf[ENTRY_MAX + 2]; int n, k, w = 8;
  if (!x || x->type != GC_NUM || x->xf >= grid->nxfs || !grid->xfs[x->xf].numfmt || !(n = CellText(selR, selC, buf, ENTRY_MAX))) return;
  StartDrawing(docWindow);
  CellFont(&grid->xfs[x->xf]);
  for (k = 0; k < n; k++) w += CharWidth((int)(unsigned char)buf[k]);
  w = (int)((long)w * 100 / gzoom);
  if (RawColW((int)selC) && w > RawColW((int)selC) && w <= 400)
    sheet->colw[selC] = (gx_u16)(w * 8);
  UseFont(0, 0);
}
/* Wholly in the scrolling or frozen area, so drawing it cannot paint over a header or a frozen pane. */
static int Unpinned(gx_u32 r, gx_u16 c) {
  Rect b;
  CellRect(r, c, &b);
  return ((int)r < FrozenR() || b.v1 >= orgY + rowY[FrozenR()]) && ((int)c < FrozenC() || b.h1 >= orgX + colX[FrozenC()]);
}

/* The cells on screen that an entry elsewhere can change: formulas, and with highlight rules any cell. Then the first pass
 * (draw = 0) notes how each one looks, the second redraws those that look different. 0: repaint everything instead. */
#define NLOOKS 256
static gx_u16 *looks;
static int Relook(int draw) {
  Rect vis, b; int r, c, n = 0, i;
  if (!sheet->cond.n) {                    /* the recalculation noted which formulas changed: nothing to compare */
    const gx_gcell *x; gx_u32 k;
    if (!draw) return 1;
    GetPortRect(&vis);
    for (k = 0, x = sheet->cells; k < sheet->ncells; k++, x++) {
      if (x->type != GC_FORMULA || !GX_CHANGED(x) || x->row >= NROWS || x->col >= NCOLS) continue;
      r = (int)x->row; c = (int)x->col;
      if (!RowH(r) || !ColW(c) || ((gx_u32)r == selR && (gx_u16)c == selC) || Covered((gx_u32)r, (gx_u16)c)) continue;
      CellRect((gx_u32)r, (gx_u16)c, &b);
      if (Shows(r, c, &b, &vis) && !DrawAlone((gx_u32)r, (gx_u16)c)) return 0;
    }
    return 1;
  }
  if (!looks && !(looks = (gx_u16 *)malloc(NLOOKS * sizeof *looks))) return 0;
  GetPortRect(&vis);
  for (r = 0; r < NROWS; r++) {
    if (!RowH(r) || rowY[r] + (r < FrozenR() ? orgY : 0) >= vis.v2) continue;
    for (c = 0; c < NCOLS; c++) {
      const gx_gcell *x; char buf[ENTRY_MAX + 2]; gx_u16 h; int fg = 0, bg = 0;
      if (!ColW(c) || ((gx_u32)r == selR && (gx_u16)c == selC) || Covered((gx_u32)r, (gx_u16)c)) continue;
      x = gx_sheet_cell(sheet, (gx_u32)r, (gx_u16)c);
      CellRect((gx_u32)r, (gx_u16)c, &b);
      if (!Shows(r, c, &b, &vis)) continue;
      if (n == NLOOKS) return 0;
      gx_grid_cond_look(grid, sheet, (gx_u32)r, (gx_u16)c, &fg, &bg);
      h = (gx_u16)(fg * 31 + bg * 7 + (x ? x->ctype : 0));
      for (i = CellText((gx_u32)r, (gx_u16)c, buf, ENTRY_MAX) - 1; i >= 0; i--) h = (gx_u16)(h * 33 + (unsigned char)buf[i]);
      if (!draw) looks[n] = h;
      else if (looks[n] != h && !DrawAlone((gx_u32)r, (gx_u16)c)) return 0;
      n++;
    }
  }
  return 1;
}

static void Commit(void) {
  const gx_dval *v; int good = 1, part, w = colX[NCOLS], h = rowY[NROWS]; gx_area a;
  refused = 0;
  StartDrawing(docWindow);
  part = Unpinned(selR, selC) && Relook(0);
  a.sheet = cur; a.r1 = a.r2 = selR; a.c1 = a.c2 = selC;
  MarkCells(&a, 0);
  entry[entryLen] = 0;
  if (gx_grid_set_input(grid, sheet, selR, selC, entry) == 0) { dirty = 1; NoteUsed(entry); RecalcArea(&a); FitTyped(); Layout(); }
  else SysBeep();
  v = sheet->ndvals ? gx_sheet_dval_at(sheet, selR, selC) : NULL;
  if (v) { if (manualCalc) gx_grid_recalc(grid); good = gx_grid_dval_ok(grid, sheet, selR, selC); }
  editing = 0; entryLen = 0; entry[0] = 0;
  if (good) {
    StartDrawing(docWindow); curFont = -1; UseFont(0, 0);
    if (part && w == colX[NCOLS] && h == rowY[NROWS]) {        /* no column or row changed size */
      if (DrawAlone(selR, selC) && Relook(1)) { ShowSelection(); return; }
    }
    RedrawAll(); return;
  }
  { static char why[80]; const char *p = strstr(v->rule, " ! ");       /* refused: put the old value back */
    strcpy(why, p ? p + 3 : "That value is not allowed here.");
    refused = 1; SysBeep(); Notice(why); Undo(0); gx_hist_drop_top(&hist, 1);         /* and nothing to redo */
    if (manualCalc) { gx_grid_recalc(grid); RedrawAll(); } }   /* the check calculated with the refused value */
}

static void BeginEdit(int fromCell) {
  if (editing) return;
  SelHide();                         /* while the anchor still says what is highlighted */
  ancR = selR; ancC = selC;
  editing = 1; entryLen = 0; entry[0] = 0;
  if (fromCell) entryLen = EditText(selR, selC, entry, ENTRY_MAX);
  entryAt = entryLen;
  RefreshBar();                      /* the bar and the edit cell */
}

static void ClearSelection(void) {
  gx_u32 r; gx_u16 c; gx_area a; int spill;
  if (!grid) return;
  a.sheet = cur; a.r1 = R1(); a.r2 = R2(); a.c1 = C1(); a.c2 = C2();
  spill = SpillsIn(&a);
  MarkCells(&a, 0);
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) {
    gx_gcell *cell = gx_sheet_cell(sheet, r, c);
    if (!cell) continue;
    if (cell->xf) gx_grid_set_string(grid, sheet, r, c, ""), gx_sheet_cell(sheet, r, c)->type = GC_BLANK;   /* keep the format */
    else gx_sheet_clear(sheet, r, c);
  }
  RecalcArea(&a);
  ShownIn(&a, spill, 1);
}

/* The selection as tab-separated lines. Returns 0 if it does not fit. */
static int DoCopy(void) {
  gx_u32 r; gx_u16 c; int n = 0;
  if (!grid) return 0;
  if (!clip) {
    clip = (char *)malloc(2u * CLIP_MAX); clipXf = (gx_u32 *)malloc(CLIP_XF * sizeof(gx_u32));
    if (!clip || !clipXf) { free(clip); free(clipXf); clip = NULL; clipXf = NULL; SysBeep(); return 0; }
    clipVal = clip + CLIP_MAX;
  }
  clipCols = C2() - C1() + 1; clipCells = 0;
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) {
    if (n + ENTRY_MAX + 2 > CLIP_MAX) { SysBeep(); return 0; }
    n += EditText(r, c, clip + n, ENTRY_MAX);
    if (clipCells < CLIP_XF) { const gx_gcell *x = gx_sheet_cell(sheet, r, c); clipXf[clipCells++] = x ? x->xf : 0; }
    if (c < C2()) clip[n++] = 9; else if (r < R2()) clip[n++] = 13;
  }
  clipLen = n; clipR = R1(); clipC = C1();
  { int m = 0; gx_u32 vr; gx_u16 vc;                             /* the values, typed the way they would be entered */
    for (vr = R1(); vr <= R2(); vr++) for (vc = C1(); vc <= C2(); vc++) {
      const gx_gcell *x = gx_sheet_cell(sheet, vr, vc);
      if (m + ENTRY_MAX + 3 > CLIP_MAX) break;
      if (x && (x->type == GC_NUM || (x->type == GC_FORMULA && x->ctype == GC_NUM))) m += sprintf(clipVal + m, "%.15g", x->type == GC_NUM ? x->num : x->cnum);
      else if (x && x->type == GC_FORMULA) { clipVal[m] = '\''; m += 1 + CellText(vr, vc, clipVal + m + 1, ENTRY_MAX); }
      else m += EditText(vr, vc, clipVal + m, ENTRY_MAX);
      if (vc < C2()) clipVal[m++] = 9; else if (vr < R2()) clipVal[m++] = 13;
    }
    clipValLen = m; }
  ZeroScrap();
  PutScrap((LongWord)n, 0, (Pointer)clip);
  return 1;
}

static void DoPaste(void) {
  LongWord size, i; Handle h; char *src; char one[ENTRY_MAX + 2]; int n = 0, own;
  gx_u32 r; gx_u16 c;
  if (!grid) return;
  size = GetScrapSize(0);
  if (size == 0 || size > 0x7FFFL) return;
  h = GetScrapHandle(0);
  if (!h) return;
  HLock(h);
  src = (char *)*h;
  own = clipLen >= 0 && size == (LongWord)clipLen && !memcmp(src, clip, (size_t)clipLen);
  { gx_u32 r2 = R1(); gx_u16 k = C1(), c2 = C1();                /* what it will cover */
    for (i = 0; i + 1 < size; i++) {
      if (src[i] == 9) { if (++k > c2) c2 = k; } else if (src[i] == 13 || src[i] == 10) { r2++; k = C1(); }
    }
    if (src[size - 1] == 9 && ++k > c2) c2 = k;
    MarkArea(R1(), C1(), r2, c2); }
  r = R1(); c = C1();
  for (i = 0; i <= size; i++) {
    unsigned char ch = i < size ? (unsigned char)src[i] : 13;
    if (ch == 9 || ch == 13 || ch == 10) {
      one[n] = 0;
      if (c < NCOLS && r < NROWS) {
        gx_grid_set_input(grid, sheet, r, c, one);
        if (own) {
          gx_gcell *x = gx_sheet_cell(sheet, r, c);
          long k = (long)(r - R1()) * clipCols + (c - C1());
          if (k < clipCells && clipXf[k] && clipXf[k] < grid->nxfs) {   /* undo can drop formats */ x = gx_sheet_touch(sheet, r, c); if (x) x->xf = clipXf[k]; }
          gx_grid_move_refs(grid, x, (long)R1() - (long)clipR, (long)C1() - (long)clipC);
        }
      }
      n = 0;
      if (ch == 9) c++;
      else { c = C1(); r++; if (i + 1 == size) break; }
    } else if (ch >= 32 && ch < 127 && n < ENTRY_MAX) one[n++] = (char)ch;
  }
  HUnlock(h);
  Touched(0);
}

static void DoCut(void) { if (DoCopy()) ClearSelection(); }

static void DoFill(int right) {
  gx_u32 r; gx_u16 c;
  if (!grid) return;
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) {
    if (right) { if (c > C1()) gx_grid_copy_cell(grid, sheet, r, C1(), r, c); }
    else if (r > R1()) gx_grid_copy_cell(grid, sheet, R1(), c, r, c);
  }
  Touched(0);
}

static void Restyle(int what, gx_u32 value) {
  if (!grid) return;
  LookAt();
  if (gx_grid_restyle(grid, sheet, R1(), C1(), R2(), C2(), what, value) != 0) SysBeep();
  LookDone(0);
}

static void SetFormat(const char *code) {
  int f;
  if (!grid) return;
  f = gx_grid_fmt_add(grid, code);
  if (f >= 0) Restyle(GX_XF_NUMFMT, (gx_u32)f);
}

static void Decimals(int delta) {
  const gx_gcell *cell; char code[48];
  if (!grid) return;
  cell = gx_sheet_cell(sheet, selR, selC);
  gx_numfmt_decimals(cell ? grid->fmts[grid->xfs[cell->xf].numfmt] : "General", delta, code, sizeof code);
  if (code[0]) SetFormat(code);
}

/* Shown() after rows, columns or a block of cells moved: moves the pixels of whole rows and columns, and draws what they
 * uncover, the row numbers or column letters, and the results that changed. The selection was hidden before the edit. spilled: some cell was drawn beyond its edges then. */
static void ShownMoved(const gx_shift *op, int spilled) {
  static RegionHndl gap = NULL; gx_area a; Rect vis, d; int i, by = 0, room, top, at = (int)op->at;
  a.sheet = op->sheet; a.r1 = 0; a.r2 = NROWS - 1; a.c1 = 0; a.c2 = NCOLS - 1;
  if (op->columns) { a.c1 = (gx_u16)at; if (op->band) { a.r1 = op->lo; a.r2 = op->hi; } } else { a.r1 = op->at; if (op->band) { a.c1 = (gx_u16)op->lo; a.c2 = (gx_u16)op->hi; } }
  if (op->at >= (gx_u32)(op->columns ? NCOLS : NROWS) || a.r2 >= NROWS || a.c2 >= NCOLS || sheet->ntables || sheet->filt.n || !showLines) { Shown(); return; }
  if (op->band) { ShownIn(&a, spilled, 2); return; }
  if (quiet || !docWindow || editing || spilled || a.sheet != cur || sheet->cond.n || sheet->nmerges || at < (op->columns ? FrozenC() : FrozenR())) { Shown(); return; }
  memcpy(wasX, colX, sizeof wasX); memcpy(wasY, rowY, sizeof wasY);
  Layout();
  if (op->columns ? memcmp(wasY, rowY, sizeof wasY) || wasX[NCOLS] != colX[NCOLS] : memcmp(wasX, colX, sizeof wasX) || wasY[NROWS] != rowY[NROWS]) { Shown(); return; }
  if (SpillsIn(&a)) { Shown(); return; }
  StartDrawing(docWindow);
  GetPortRect(&vis);
  if (!Whole(&vis) || vis.h1 != drawnX || vis.v1 != drawnY || vis.h2 - vis.h1 != drawnW || vis.v2 - vis.v1 != drawnH) { Shown(); return; }
  dirty = 1; orgX = vis.h1; orgY = vis.v1;
  if (!gap) gap = NewRgn();
  i = at + (int)(op->n < 0 ? -op->n : op->n);
  if (op->columns) {
    if (i <= NCOLS) by = op->n > 0 ? colX[i] - colX[at] : wasX[at] - wasX[i];
    top = colX[at]; if (top < orgX + colX[FrozenC()]) top = orgX + colX[FrozenC()];
    room = vis.h2 - top; i = by < 0 ? -by : by;
    SetRect(&d, top, vis.v1 + TOP_Y, vis.h2, vis.v2);
    if (room > 0) {
      /* sideways only by multiples of 8: the dithered colours. The place itself must be in sight, or what is uncovered is not empty. */
      if (by && !(by & 7) && i < room && top == colX[at]) {
        ScrollRect(&d, by, 0, gap);
        if (by > 0) DrawPart(&vis, top, d.v1, top + by + 1, d.v2); else DrawPart(&vis, vis.h2 + by - 1, d.v1, vis.h2, d.v2);
        DrawPart(&vis, top, d.v1, vis.h2, d.v1 + HDR_H + 1);
        a.c1 = NCOLS;                                       /* its cells moved without the new results */
      } else DrawPart(&vis, d.h1, d.v1, d.h2, d.v2);
    }
  } else {
    if (i <= NROWS) by = op->n > 0 ? rowY[i] - rowY[at] : wasY[at] - wasY[i];
    top = rowY[at]; if (top < orgY + rowY[FrozenR()]) top = orgY + rowY[FrozenR()];
    room = vis.v2 - top; i = by < 0 ? -by : by;
    SetRect(&d, vis.h1, top, vis.h2, vis.v2);
    if (room > 0) {
      if (by && i < room && top == rowY[at]) {
        ScrollRect(&d, 0, by, gap);
        if (by > 0) DrawPart(&vis, d.h1, top, d.h2, top + by + 1); else DrawPart(&vis, d.h1, vis.v2 + by - 1, d.h2, vis.v2);
        DrawPart(&vis, d.h1, top, d.h1 + HDR_W + 1, d.v2);
        a.r1 = NROWS;
      } else DrawPart(&vis, d.h1, d.v1, d.h2, d.v2);
    }
  }
  if (!Results(&a, &vis)) { Shown(); return; }
  TableChecks();
  ShowSelection();
}
/* What takes it back is recorded, not the whole document. */
static void ShiftBy(gx_shift *op) {
  gx_wbuf w; int rc, bad, spill = 0; gx_area a;
  a.sheet = cur; a.r1 = 0; a.r2 = NROWS - 1; a.c1 = 0; a.c2 = NCOLS - 1;
  op->sheet = cur;
  BusyIfLarge();
  spill = SpillsIn(&a);
  SelHide();
  gx_wb_init(&w); bad = gx_shift_snap(grid, op, &w) || w.err;
  if (!op->band) rc = gx_grid_shift(grid, sheet, op->columns, op->at, op->n);
  else if (op->columns) rc = gx_grid_shift_cells(grid, sheet, op->lo, (gx_u16)op->at, op->hi, (gx_u16)(op->at + (op->n < 0 ? -op->n : op->n) - 1), 0, op->n > 0);
  else rc = gx_grid_shift_cells(grid, sheet, op->at, (gx_u16)op->lo, op->at + (op->n < 0 ? -op->n : op->n) - 1, (gx_u16)op->hi, 1, op->n > 0);
  if (rc && rc != GX_E_NOMEM) { gx_wb_free(&w); SysBeep(); if (docWindow) ShowSelection(); return; }     /* refused: nothing changed */
  if (bad) { gx_wb_free(&w); gx_hist_clear(&hist); SysBeep(); } else gx_hist_add(&hist, &w, Place());
  if (rc) Edited(rc); else ShownMoved(op, spill);
}
static void Shift(int columns, long sign) {
  gx_shift op;
  if (!grid) return;
  memset(&op, 0, sizeof op); op.columns = columns; op.at = columns ? (gx_u32)C1() : R1();
  op.n = sign * (columns ? (long)(C2() - C1()) + 1 : (long)(R2() - R1()) + 1);
  ShiftBy(&op);
}

static void Resize(int columns, int delta, int exact) {
  int i, px, bared = 0;
  if (!grid) return;
  if (columns) {
    for (i = C1(); i <= C2(); i++) {
      px = exact ? exact : RawColW(i) + delta; if (px < 16) px = 16; if (px > 240) px = 240;
      sheet->colw[i] = (gx_u16)(px * 8);
    }
  } else {
    int last = (int)R2();
    if ((gx_u32)last >= sheet->nrowh) {
      gx_u16 *np = (gx_u16 *)gx_realloc(sheet->rowh, (gx_u32)(last + 1) * 2u);
      if (!np) { SysBeep(); return; }
      memset(np + sheet->nrowh, 0, (size_t)((gx_u32)(last + 1) - sheet->nrowh) * 2);
      sheet->rowh = np; sheet->nrowh = (gx_u32)(last + 1);
    }
    for (i = (int)R1(); i <= last; i++) {
      if (sheet->rowh[i] & GX_HIDDEN) bared = 1;                    /* SUBTOTAL skips hidden rows */
      px = RawRowH(i) + delta; if (!exact) { if (px < 12) px = 12; if (px > 40) px = 40; }
      sheet->rowh[i] = (gx_u16)(px * 8);
    }
  }
  if (bared) RowsTouched(R1(), R2()); else Shown();
}
static int AskText(const char *prompt, char *buf);
/* Column Width or Row Height as a number of pixels, for every selected column or row. */
static void SetSize(int columns) {
  static char text[8]; long v; char *end;
  if (!grid) return;
  if (editing) Commit();
  sprintf(text, "%d", columns ? RawColW(C1()) : RawRowH((int)R1()));
  if (!AskText(columns ? "Column width in pixels (16-240):" : "Row height in pixels (8-120):", text)) return;
  v = strtol(text, &end, 10);
  if (end == text || *end || v < (columns ? 16 : 8) || v > (columns ? 240 : 120)) { SysBeep(); return; }
  MarkSel();
  Resize(columns, (int)v - (columns ? RawColW(C1()) : RawRowH((int)R1())), (int)v);
}

/* =SUM over the numbers directly above the active cell, else to its left. */
static void AutoSum(void) {
  long r, c; char text[24]; int up;
  if (!grid) return;
  for (r = (long)selR - 1; r >= 0 && IsNumeric(gx_sheet_cell(sheet, (gx_u32)r, selC)); r--) ;
  up = r < (long)selR - 1;
  if (up) sprintf(text, "=SUM(%c%ld:%c%ld)", 'A' + selC, r + 2, 'A' + selC, (long)selR);
  else {
    for (c = (long)selC - 1; c >= 0 && IsNumeric(gx_sheet_cell(sheet, selR, (gx_u16)c)); c--) ;
    if (c == (long)selC - 1) { SysBeep(); return; }
    sprintf(text, "=SUM(%c%lu:%c%lu)", (int)('A' + c + 1), (unsigned long)selR + 1, 'A' + selC - 1, (unsigned long)selR + 1);
  }
  SelHide(); ancR = selR; ancC = selC;
  gx_grid_set_input(grid, sheet, selR, selC, text);
  Touched(0);
}

/* Sorts the selected rows; the active cell's column is the key. */
static void Sort(int descending) {
  if (!grid) return;
  if (R1() == R2() || gx_grid_sort(grid, sheet, R1(), C1(), R2(), C2(), selC, descending) != 0) { SysBeep(); return; }
  Touched(0);
}

static void DoFont(int which) {               /* -1: back to the default font and size */
  int idx = 0;
  if (!grid) return;
  if (which < 0) { quiet = 1; Restyle(GX_XF_SIZE, 80); quiet = 0; }
  else idx = gx_common_add_font(&grid->c, famName[which]);
  if (idx >= 0) Restyle(GX_XF_FONT, (gx_u32)idx);
}

static const int sizes[6] = { 9, 10, 12, 14, 18, 24 };
static void DoSize(int pt) {
  int i;
  if (!grid) return;
  quiet = 1;
  for (i = (int)R1(); i <= (int)R2(); i++) if (RawRowH(i) < pt + 3) Resize(0, pt + 3 - RawRowH(i), 0);   /* make room */
  quiet = 0;
  Restyle(GX_XF_SIZE, (gx_u32)(pt * 8));
}

static void DoGrow(int dir) {
  const gx_gcell *cell; int pt, i;
  if (!grid) return;
  cell = gx_sheet_cell(sheet, selR, selC);
  pt = cell ? grid->xfs[cell->xf].size8 / 8 : 10;
  if (dir > 0) { for (i = 0; i < 6 && sizes[i] <= pt; i++) ; if (i < 6) DoSize(sizes[i]); }
  else { for (i = 5; i >= 0 && sizes[i] >= pt; i--) ; if (i >= 0) DoSize(sizes[i]); }
}

/* Puts text at the caret of a formula, starting one if nothing is being typed. */
static void InsertInFormula(const char *n, int paren) {
  int k = (int)strlen(n);
  if (!grid || message) return;
  if (!editing) { BeginEdit(0); entry[entryLen++] = '='; entry[entryLen] = 0; entryAt = entryLen; }
  if (entryLen + k + 2 >= ENTRY_MAX) { SysBeep(); return; }
  memmove(entry + entryAt + k + paren, entry + entryAt, (size_t)(entryLen - entryAt + 1));
  memcpy(entry + entryAt, n, (size_t)k);
  if (paren) entry[entryAt + k] = '(';
  entryAt += k + paren; entryLen += k + paren;
  RefreshBar();
}

/* ---- find and go to -------------------------------------------------------------------------- */

static void TextContents(void) {
  MoveTo(14, 16); DrawText((Pointer)textPrompt, (int)strlen(textPrompt));
  { Rect r; SetRect(&r, 8, 24, 592, 40); EraseRect(&r); FrameRect(&r); }
  MoveTo(12, 36); DrawText((Pointer)textBuf, (int)strlen(textBuf)); DrawChar('_');
  MoveTo(14, 58); DrawText((Pointer)"Return: OK    Esc: Cancel", 25);
}

/* One line of typed text. The old value stays until you type: Delete edits it. Returns 1 for OK. */
static int AskLine(const char *prompt, char *buf, int max) {
  static ParamList wp; static char title[] = "\pGSX-Grids";
  int result = -1, fresh = 1; GrafPortPtr win;
  textPrompt = prompt; textBuf = buf;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0xC0E4;
  wp.wTitle      = (Pointer)title;
  wp.wDataH = 70; wp.wDataW = 600; wp.wMaxH = 70; wp.wMaxW = 600;
  wp.wPosition.v1 = 60; wp.wPosition.h1 = 20; wp.wPosition.v2 = 138; wp.wPosition.h2 = 620;
  wp.wPlane = (GrafPortPtr)topMost;
  Park();
  win = NewWindow(&wp);
  if (!win) return 0;
  SetContentDraw((VoidProcPtr)TextContents, win);
  StartDrawing(win); TextContents();
  while (result < 0) {
    int ev; Ready(); ev = TaskMaster(0x076E, &lastEvent);
    if (FrontWindow() != win) SelectWindow(win);
    if (ev == wInGoAway) result = 0;
    else if (ev == wInSpecial || ev == wInMenuBar) HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
    else if (ev == keyDownEvt || ev == autoKeyEvt) {
      int c = (int)(lastEvent.message & 0xFF), n = (int)strlen(buf);
      if (c == 0x0D) result = 1;
      else if (c == 0x1B) result = 0;
      else {
        if (c == 0x7F || c == 0x08) { if (n) buf[n - 1] = 0; }
        else if (c >= 32 && c < 127) { if (fresh) n = 0; if (n < max) { buf[n] = (char)c; buf[n + 1] = 0; } }
        fresh = 0;
        StartDrawing(win); TextContents();
      }
    }
  }
  CloseWindow(win);
  if (docWindow) StartDrawing(docWindow);
  return result;
}

static int AskText(const char *prompt, char *buf) { return AskLine(prompt, buf, FIND_MAX); }

/* case-blind "is needle inside hay" */
static int Holds(const char *hay, const char *needle) {
  int i, j;
  for (i = 0; hay[i]; i++) {
    for (j = 0; needle[j] && toupper((unsigned char)hay[i + j]) == toupper((unsigned char)needle[j]); j++) ;
    if (!needle[j]) return 1;
  }
  return 0;
}

/* Next cell, by rows, whose shown text holds the wanted text; wraps once. */
static void FindNext(void) {
  long i, at; char buf[ENTRY_MAX + 2];
  if (!grid || !findText[0]) return;
  if (editing) Commit();
  at = (long)selR * NCOLS + selC;
  for (i = 1; i <= (long)NCOLS * NROWS; i++) {
    long k = (at + i) % ((long)NCOLS * NROWS);
    gx_u32 r = (gx_u32)(k / NCOLS); gx_u16 c = (gx_u16)(k % NCOLS);
    if (CellText(r, c, buf, ENTRY_MAX) && Holds(buf, findText)) { SelectCell(r, c); return; }
  }
  SysBeep();
}

static void DoFind(void) { if (grid && AskText("Find:", findText)) FindNext(); }


static void DoGoTo(void) {
  gx_u32 r; gx_u16 c;
  if (!grid || !AskText("Go to cell (such as C12):", gotoText)) return;
  if (gx_grid_parse_ref(gotoText, &r, &c) != 0 || r >= NROWS || c >= NCOLS) { SysBeep(); return; }
  SelectCell(r, c);
}

/* one step that skips hidden rows or columns */
static void Step(int dr, int dc, int ext) {
  int r = (int)selR, c = (int)selC;
  const gx_merge *m = sheet && sheet->nmerges ? gx_sheet_merge_at(sheet, selR, selC) : NULL;
  if (m) { if (dr > 0) r = (int)m->r2; if (dc > 0) c = (int)m->c2; }     /* step off the far edge */
  do { r += dr; c += dc; } while (r >= 0 && r < NROWS && c >= 0 && c < NCOLS && (!RowH(r) || !ColW(c)));
  if (r >= 0 && r < NROWS && c >= 0 && c < NCOLS) Select((gx_u32)r, (gx_u16)c, ext);
}

/* Values of the cells last copied here, without their formulas; formats stay as they are at the target. */
static void PasteValues(void) {
  int i = 0, k; gx_u32 r = selR; gx_u16 c = selC; char one[ENTRY_MAX + 2];
  if (!grid || clipLen < 0) { SysBeep(); return; }
  for (k = 0; k < clipValLen; k++) if (clipVal[k] == 13) r++;
  MarkArea(selR, selC, r, (gx_u16)(selC + clipCols - 1)); r = selR;
  while (i <= clipValLen) {
    for (k = 0; i < clipValLen && clipVal[i] != 9 && clipVal[i] != 13 && k < ENTRY_MAX; ) one[k++] = clipVal[i++];
    one[k] = 0;
    if (r < NROWS && c < NCOLS) gx_grid_set_input(grid, sheet, r, c, one);
    if (i >= clipValLen) break;
    if (clipVal[i++] == 9) c++; else { c = selC; r++; }
  }
  Touched(0);
}

static void ShowSheet(gx_u32 n) {
  if (!grid || n >= grid->nsheets) { SysBeep(); return; }
  if (editing) Commit();
  SelHide();
  cur = n; sheet = grid->sheets[n]; selR = 0; selC = 0; ancR = 0; ancC = 0;
  Layout();
  if (docWindow) { DataSize(); ScrollTo(0, 0); }
  RedrawAll();
}

static int AskSave(void);

static void SheetCommand(int item) {
  static char nameText[FIND_MAX + 1];
  char name[16]; int i; gx_u32 n;
  if (!grid || message) return;
  if (editing) Commit();
  switch (item) {
    case 480: ShowSheet(cur + 1 < grid->nsheets ? cur + 1 : 0); return;
    case 481: ShowSheet(cur ? cur - 1 : grid->nsheets - 1); return;
    case 482:
      Mark();
      for (i = 1; i < 256; i++) { sprintf(name, "Sheet%d", i); if (gx_grid_add_sheet(grid, name)) break; }
      if (i < 256) { dirty = 1; ShowSheet(grid->nsheets - 1); } else SysBeep();
      return;
    case 483:
      if (grid->nsheets < 2) { SysBeep(); return; }
      askMsg = "Delete this sheet?"; askLabel[0] = "Delete"; askLabel[1] = "Keep";
      i = AskSave();
      askMsg = "Save changes to this sheet?"; askLabel[0] = "Save"; askLabel[1] = "Don't Save";
      if (i != 1) return;
      Mark(); n = cur; selShown = 0;
      if (gx_grid_delete_sheet(grid, n) != 0) SysBeep(); else dirty = 1;
      ShowSheet(n < grid->nsheets ? n : grid->nsheets - 1);
      return;
    case 484:
      strncpy(nameText, sheet->name, FIND_MAX); nameText[FIND_MAX] = 0;
      if (!AskText("Sheet name:", nameText)) return;
      Mark();
      if (gx_grid_rename_sheet(grid, cur, nameText) != 0) { SysBeep(); return; }
      break;
    case 487: {
      int rc;
      Mark(); selShown = 0;
      rc = gx_grid_copy_sheet(grid, cur);
      if (rc) { Notice("The sheet could not be copied."); return; }
      dirty = 1; ShowSheet(cur + 1);
      return; }
    case 485: Mark(); if (cur == 0 || gx_grid_move_sheet(grid, cur, cur - 1) != 0) { SysBeep(); return; } cur--; break;
    case 486: Mark(); if (cur + 1 >= grid->nsheets || gx_grid_move_sheet(grid, cur, cur + 1) != 0) { SysBeep(); return; } cur++; break;
    default: return;
  }
  dirty = 1; sheet = grid->sheets[cur]; RedrawAll();
}

static void Freeze(gx_u32 rows, gx_u32 cols) {
  if (!grid) return;
  if (rows >= 12 || cols >= 6) { SysBeep(); return; }           /* a bigger pane would fill the window */
  sheet->frozen_rows = rows; sheet->frozen_cols = cols; dirty = 1;
  ScrollTo(0, 0);
  RedrawAll();
}

static int RoomForRows(int last) {                              /* make sure rowh reaches this row */
  gx_u16 *np;
  if ((gx_u32)last < sheet->nrowh) return 1;
  np = (gx_u16 *)gx_realloc(sheet->rowh, (gx_u32)(last + 1) * 2u);
  if (!np) { SysBeep(); return 0; }
  memset(np + sheet->nrowh, 0, (size_t)((gx_u32)(last + 1) - sheet->nrowh) * 2);
  sheet->rowh = np; sheet->nrowh = (gx_u32)(last + 1);
  return 1;
}

static void Hide(int columns) {
  int i; gx_u32 r1 = R1(), r2 = R2();
  if (!grid) return;
  if (columns) {
    if (C2() - C1() + 1 >= NCOLS) { SysBeep(); return; }
    for (i = C1(); i <= (int)C2(); i++) sheet->colw[i] |= GX_HIDDEN;
    ancC = selC = (gx_u16)(C2() + 1 < NCOLS ? C2() + 1 : C1() - 1);
  } else {
    if (R2() - R1() + 1 >= NROWS || !RoomForRows((int)R2())) { SysBeep(); return; }
    for (i = (int)R1(); i <= (int)R2(); i++) sheet->rowh[i] |= GX_HIDDEN;
    ancR = selR = R2() + 1 < NROWS ? R2() + 1 : R1() - 1;
  }
  if (columns) Shown(); else RowsTouched(r1, r2);
}

static void Unhide(int columns) {
  gx_u32 i, r1 = 0, r2 = 0;
  if (!grid) return;
  if (columns) for (i = 0; i < NCOLS; i++) sheet->colw[i] &= (gx_u16)~GX_HIDDEN;
  else {
    for (i = sheet->nrowh; i--; ) if (sheet->rowh[i] & GX_HIDDEN) { r1 = i; if (!r2) r2 = i; sheet->rowh[i] &= (gx_u16)~(GX_HIDDEN | GX_FILTERED); }
    sheet->filt.n = 0;
  }
  if (columns) Shown(); else RowsTouched(r1, r2);
}

/* Columns as wide as their longest shown text; rows as tall as their largest font or their wrapped lines. */
static void AutoFit(int columns) {
  int r, c, k, n, bared = 0; char buf[ENTRY_MAX + 2];
  if (!grid) return;
  StartDrawing(docWindow);
  if (columns) for (c = C1(); c <= (int)C2(); c++) {
    int best = 0;
    for (r = 0; r < NROWS; r++) {
      const gx_gcell *x = gx_sheet_cell(sheet, (gx_u32)r, (gx_u16)c); int w = 0;
      if (!x || !(n = CellText((gx_u32)r, (gx_u16)c, buf, ENTRY_MAX))) continue;
      CellFont(x->xf < grid->nxfs ? &grid->xfs[x->xf] : NULL);
      for (k = 0; k < n; k++) w += CharWidth((int)(unsigned char)buf[k]);
      if (w + 8 > best) best = w + 8;
    }
    best = (int)((long)best * 100 / gzoom);
    if (best) sheet->colw[c] = (gx_u16)((best < 16 ? 16 : best > 400 ? 400 : best) * 8);
  } else {
    if (!RoomForRows((int)R2())) { Shown(); return; }
    for (r = (int)R1(); r <= (int)R2(); r++) {
      int tall = ROW_H;
      for (c = 0; c < NCOLS; c++) {
        const gx_gcell *x = gx_sheet_cell(sheet, (gx_u32)r, (gx_u16)c); int lines = 0, i, h;
        if (!x || !ColW(c) || !(n = CellText((gx_u32)r, (gx_u16)c, buf, ENTRY_MAX))) continue;
        CellFont(x->xf < grid->nxfs ? &grid->xfs[x->xf] : NULL);
        if (x->xf < grid->nxfs && (grid->xfs[x->xf].valign & GX_WRAP) && !IsNumeric(x))
          for (i = 0; i < n; lines++) i = WrapEnd(buf, n, i, ColW(c) - 5);
        else lines = 1;
        h = lines * LineH(x) + 2;
        if (h > tall) tall = h;
      }
      tall = (int)((long)tall * 100 / gzoom);
      if (sheet->rowh[r] & GX_HIDDEN) bared = 1;
      sheet->rowh[r] = (gx_u16)((tall > 120 ? 120 : tall) * 8);
    }
  }
  curFont = -1; UseFont(0, 0);
  if (bared) RowsTouched(R1(), R2()); else Shown();
}

/* ---- cells: indent, merge, styles, shifting, filling, clearing, sorting, zoom -------------- */

static void FillBack(int right) {               /* Fill Up (right = 0) or Fill Left */
  gx_u32 r; gx_u16 c;
  if (!grid) return;
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) {
    if (right) { if (c < C2()) gx_grid_copy_cell(grid, sheet, r, C2(), r, c); }
    else if (r < R2()) gx_grid_copy_cell(grid, sheet, R2(), c, r, c);
  }
  Touched(0);
}

static void Series(void) {
  if (!grid) return;
  if ((R1() == R2() && C1() == C2()) || gx_grid_fill_series(grid, sheet, R1(), C1(), R2(), C2(), R2() > R1()) != 0) { SysBeep(); return; }
  Shown();
}

static void Merge(int center) {
  gx_u32 r; gx_u16 c; int other = 0; static char confirm[2];
  if (!grid) return;
  if (R1() == R2() && C1() == C2()) { SysBeep(); return; }
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) {
    const gx_gcell *x = gx_sheet_cell(sheet, r, c);
    if ((r != R1() || c != C1()) && x && x->type != GC_BLANK) other = 1;
  }
  if (other) { confirm[0] = 0; if (!AskText("Keep only the first value?", confirm)) return; }
  gx_grid_unmerge(sheet, R1(), C1(), R2(), C2());
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) if (r != R1() || c != C1()) gx_sheet_clear(sheet, r, c);
  if (gx_grid_set_merge(sheet, R1(), C1(), R2(), C2()) != 0) SysBeep();
  if (center) gx_grid_restyle(grid, sheet, R1(), C1(), R1(), C1(), GX_XF_HALIGN, 2);
  selR = R1(); selC = C1(); ancR = selR; ancC = selC;
  Touched(1);
}

static void Unmerge(void) {
  if (!grid) return;
  if (!gx_grid_unmerge(sheet, R1(), C1(), R2(), C2())) { SysBeep(); return; }
  Shown();
}

static void ShiftCells(int down, int insert) {
  gx_shift op;
  if (!grid) return;
  op.band = 1; op.columns = !down; op.at = down ? R1() : (gx_u32)C1(); op.lo = down ? (gx_u32)C1() : R1(); op.hi = down ? (gx_u32)C2() : R2();
  op.n = down ? (long)(R2() - R1()) + 1 : (long)(C2() - C1()) + 1; if (!insert) op.n = -op.n;
  ShiftBy(&op);
}

static void ClearCells(int contents) {          /* Clear All (contents too) or Clear Formats */
  gx_u32 r; gx_u16 c;
  if (!grid) return;
  gx_grid_unmerge(sheet, R1(), C1(), R2(), C2());
  gx_rules_remove(&sheet->cond, R1(), C1(), R2(), C2());
  LookAt();
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) {
    gx_gcell *x = gx_sheet_cell(sheet, r, c);
    if (!x) continue;
    if (contents || x->type == GC_BLANK) gx_sheet_clear(sheet, r, c); else x->xf = 0;
  }
  if (contents) Touched(1); else LookDone(1);
}

/* Palette index for a $0RGB colour, or none. */
static gx_u32 Color(int rgb) {
  int i;
  if (rgb < 0) return GX_NOCOLOR;
  gx_common_add_color(&grid->c, 0x0000);      /* index 0 means "no colour" */
  i = gx_common_add_color(&grid->c, (gx_u16)rgb);
  return i < 0 ? GX_NOCOLOR : (gx_u32)i;
}

/* Give a block one complete look. Rows of at least the type's height keep large type readable. */
static void Look(gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int face, int pt, int fg, int bg, int borders) {
  gx_u32 r, fgi = Color(fg), bgi = Color(bg); gx_u16 c;
  for (r = r1; r <= r2; r++) for (c = c1; c <= c2; c++) {
    gx_gcell *x = gx_sheet_touch(sheet, r, c); gx_xf xf; int id;
    if (!x) return;
    xf = grid->xfs[x->xf];
    xf.face = (gx_u8)face; xf.size8 = (gx_u16)(pt * 8); xf.fg = (gx_u8)fgi; xf.bg = (gx_u8)bgi; xf.borders = (gx_u8)borders;
    if ((id = gx_grid_xf_add(grid, &xf)) >= 0) x->xf = (gx_u32)id;
  }
}

/* the built-in cell styles: Normal, Title, Heading, Good, Bad, Neutral, Input, Total */
static const int csFace[8] = { 0, GF_BOLD, GF_BOLD, 0, 0, 0, 0, GF_BOLD }, csPt[8] = { 10, 14, 10, 10, 10, 10, 10, 10 };
static const int csFg[8] = { -1, 0x007, -1, 0x070, 0x700, -1, 0x007, -1 }, csBg[8] = { -1, -1, -1, 0x7F7, 0xF77, 0xFF7, 0xFF7, -1 };
static const int csBorder[8] = { 0, 0, 2, 0, 0, 0, 1, 2 };

static void CellStyle(int which) {              /* Normal, Title, Heading, Good, Bad, Neutral, Input, Total */
  gx_u32 r; gx_u16 bared = 0;
  if (!grid) return;
  if (csPt[which] > 10 && RoomForRows((int)R2())) for (r = R1(); r <= R2(); r++) if (RawRowH((int)r) < csPt[which] + 3) { bared |= sheet->rowh[r]; sheet->rowh[r] = (gx_u16)((csPt[which] + 3) * 8); }
  LookAt();
  Look(R1(), C1(), R2(), C2(), csFace[which], csPt[which], csFg[which], csBg[which], csBorder[which]);
  if (bared & GX_HIDDEN) RowsTouched(R1(), R2()); else LookDone(0);
}

static void FormatAsTable(void) {               /* a heading row and banded rows */
  gx_u32 r;
  if (!grid) return;
  if (R1() == R2()) { SysBeep(); return; }
  LookAt();
  Look(R1(), C1(), R1(), C2(), GF_BOLD, 10, -1, 0x7F7, 2);
  for (r = R1() + 1; r <= R2(); r++) Look(r, C1(), r, C2(), 0, 10, -1, (r - R1()) & 1 ? -1 : 0xFF7, 0);
  LookDone(0);
}

/* Sort by several columns: "B, C d" sorts by B, then C downwards. A leading h keeps the first row in place. */
static void CustomSort(void) {
  static char keys[ENTRY_MAX + 1]; gx_u16 col[4]; int desc[4], n = 0, head = 0; const char *p; gx_u32 top;
  if (!grid) return;
  sprintf(keys, "%c", 'A' + C1());
  if (!AskText("Sort by (e.g. h B, C d):", keys)) return;
  p = keys;
  while (*p == ' ') p++;
  if ((*p == 'h' || *p == 'H') && p[1] == ' ') { head = 1; p += 2; }
  while (*p && n < 4) {
    int k;
    while (*p == ' ' || *p == ',') p++;
    if (!*p) break;
    k = toupper((unsigned char)*p++) - 'A';
    if (k < (int)C1() || k > (int)C2()) { SysBeep(); return; }
    while (*p == ' ') p++;
    desc[n] = (*p == 'd' || *p == 'D'); if (desc[n]) p++;
    col[n++] = (gx_u16)k;
  }
  top = R1() + head;
  if (!n || R2() <= top) { SysBeep(); return; }
  MarkSel();
  while (n--)                                   /* the sort keeps ties in order: last key first */
    if (gx_grid_sort(grid, sheet, top, C1(), R2(), C2(), col[n], desc[n]) != 0) { SysBeep(); break; }
  Touched(0);
}

static void SetZoom(int percent) {
  if (!grid) return;
  if (percent < 75) percent = 75;
  if (percent > 300) percent = 300;
  gzoom = percent;
  curFont = -1;
  Layout();
  if (docWindow) { DataSize(); ScrollTo(0, 0); }
  EnsureSelVisible();
  RedrawAll();
}

static void AskZoom(void) {
  static char t[ENTRY_MAX + 1];
  if (!grid) return;
  sprintf(t, "%d", gzoom);
  if (AskText("Zoom percent (75 to 300):", t)) SetZoom(atoi(t));
}

static void ZoomToSelection(void) {
  long w = 0, h = 0; int i, pw, ph; Rect vis;
  if (!grid || !docWindow) return;
  for (i = C1(); i <= (int)C2(); i++) w += RawColW(i);
  for (i = (int)R1(); i <= (int)R2(); i++) h += RawRowH(i);
  if (!w || !h) return;
  StartDrawing(docWindow); GetPortRect(&vis);
  pw = (int)((long)(vis.h2 - vis.h1 - HDR_W - 4) * 100 / w);
  ph = (int)((long)(vis.v2 - vis.v1 - TOP_Y - HDR_H - 4) * 100 / h);
  SetZoom(pw < ph ? pw : ph);
}

static void ToggleStrip(int *flag, int item) {  /* formula bar, ruler */
  if (editing) Commit();
  *flag = !*flag; CheckMItem(*flag, item);
  if (!grid) return;
  Layout();
  if (docWindow) { DataSize(); ScrollTo(0, 0); }
  RedrawAll();
}

/* ---- choosing from a list --------------------------------------------------------------------- */

#define PICK_MAX 64
#define PICK_ROWS 12
static char *pickItem[PICK_MAX];
static const char *pickTitle;
static int pickN = 0, pickAt = 0, pickCols = 1, pickRows = 1, pickW = 590, pickStart = 0;

static void PickCell(int i, Rect *r) {
  SetRect(r, 5 + (i / pickRows) * pickW, 16 + (i % pickRows) * 11, 5 + (i / pickRows + 1) * pickW, 27 + (i % pickRows) * 11);
}
static void PickContents(void) {
  int i; Rect r;
  curFont = -1; UseFont(0, 0);
  MoveTo(8, 11); DrawText((Pointer)pickTitle, (int)strlen(pickTitle));
  for (i = 0; i < pickN; i++) {
    int n = (int)strlen(pickItem[i]), room = pickW / 8;
    PickCell(i, &r); EraseRect(&r);
    MoveTo(r.h1 + 3, r.v2 - 2); DrawText((Pointer)pickItem[i], n < room ? n : room);
    if (i == pickAt) InvertRect(&r);
  }
}
/* A list to choose from by arrows, first letter, Return or a click. -1: Esc or the close box. pickItem[] holds it. */
static int Pick(const char *title, int n) {
  static ParamList wp; static char name[] = "\pGSX-Grids";
  int result = -2, i, h; GrafPortPtr win; Rect r;
  pickTitle = title; pickN = n; pickAt = pickStart < n ? pickStart : 0; pickStart = 0;
  pickCols = n ? (n + PICK_ROWS - 1) / PICK_ROWS : 1;
  pickRows = n ? (n + pickCols - 1) / pickCols : 1;
  pickW = 590 / pickCols;
  h = 22 + pickRows * 11;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0xC0E4;
  wp.wTitle      = (Pointer)name;
  wp.wDataH = h; wp.wDataW = 600; wp.wMaxH = h; wp.wMaxW = 600;
  wp.wPosition.v1 = 40; wp.wPosition.h1 = 20; wp.wPosition.v2 = 40 + h; wp.wPosition.h2 = 620;
  wp.wPlane = (GrafPortPtr)topMost;
  Park();
  win = NewWindow(&wp);
  if (!win) return -1;
  SetContentDraw((VoidProcPtr)PickContents, win);
  StartDrawing(win); PickContents();
  while (result == -2) {
    int ev, was = pickAt; Ready(); ev = TaskMaster(0x076E, &lastEvent);
    if (FrontWindow() != win) SelectWindow(win);
    if (ev == wInGoAway) result = -1;
    else if (ev == wInSpecial || ev == wInMenuBar) HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
    else if (ev == keyDownEvt || ev == autoKeyEvt) {
      int c = (int)(lastEvent.message & 0xFF);
      if (c == 0x0D) result = pickAt;
      else if (c == 0x1B) result = -1;
      else if (c == 0x0A && pickAt + 1 < n) pickAt++;
      else if (c == 0x0B && pickAt > 0) pickAt--;
      else if (c == 0x15 && pickAt + pickRows < n) pickAt += pickRows;
      else if (c == 0x08 && pickAt - pickRows >= 0) pickAt -= pickRows;
      else if (isalpha(c)) for (i = 1; i <= n; i++) if (toupper(pickItem[(was + i) % n][0]) == toupper(c)) { pickAt = (was + i) % n; break; }
    } else if (ev == wInContent) {
      Point p = lastEvent.where;
      StartDrawing(win); GlobalToLocal(&p);
      for (i = 0; i < n; i++) { PickCell(i, &r); if (p.h >= r.h1 && p.h < r.h2 && p.v >= r.v1 && p.v < r.v2) result = pickAt = i; }
    }
    if (pickAt != was && result == -2) { StartDrawing(win); PickCell(was, &r); InvertRect(&r); PickCell(pickAt, &r); InvertRect(&r); }
  }
  CloseWindow(win);
  if (docWindow) StartDrawing(docWindow);
  return result;
}

static int AskSave(void);
/* Stop at each match from the top of the sheet: Replace, Skip or Cancel. */
static void ReplaceEach(void) {
  gx_u32 r; gx_u16 c; int i, marked = 0, seen = 0; char buf[ENTRY_MAX + 2];
  for (r = 0; r < NROWS; r++) for (c = 0; c < NCOLS; c++) {
    if (!gx_sheet_cell(sheet, r, c) || !EditText(r, c, buf, ENTRY_MAX) || !Holds(buf, findText)) continue;
    seen = 1;
    SelectCell(r, c);
    askMsg = "Replace this one?"; askLabel[0] = "Replace"; askLabel[1] = "Skip";
    i = AskSave();
    askMsg = "Save changes to this sheet?"; askLabel[0] = "Save"; askLabel[1] = "Don't Save";
    if (i == 0) return;
    if (i != 1) continue;
    if (!marked) { Mark(); marked = 1; }
    if (gx_grid_replace_at(grid, sheet, r, c, findText, replText)) { dirty = 1; Changed(); }
  }
  if (!seen) SysBeep();
}

static void DoReplace(void) {
  int k;
  if (!grid) return;
  if (editing) Commit();
  if (!AskText("Replace:", findText) || !findText[0] || !AskText("With:", replText)) return;
  pickItem[0] = (char *)"One at a time"; pickItem[1] = (char *)"Every match";
  k = Pick("Replace", 2);
  if (k == 0) ReplaceEach();
  else if (k == 1) {
    Mark();
    if (gx_grid_replace(grid, sheet, findText, replText) > 0) { dirty = 1; Changed(); }
    else SysBeep();
  }
}
static int Notice(const char *msg) {
  static char fine[] = "OK";
  pickItem[0] = fine;
  return Pick(msg, 1);
}

/* ---- function library ------------------------------------------------------------------------- */

static void PickFunction(int cat) {             /* -1: recently used */
  static char buf[420]; int n = 0, i;
  static char *title[GX_NCATS] = { "Financial", "Logical", "Text", "Date & Time", "Lookup & Reference", "Math & Trig", "More Functions" };
  if (!grid || message) return;
  if (cat < 0) { for (i = 0; i < NRECENT && recent[i][0]; i++) pickItem[n++] = recent[i]; }
  else {
    char *p = buf; strncpy(buf, gx_func_category(cat), sizeof buf - 1);
    while (p && *p && n < PICK_MAX) { pickItem[n++] = p; p = strchr(p, ','); if (p) *p++ = 0; }
  }
  if (!n) { Notice("No functions used yet."); return; }
  i = Pick(cat < 0 ? "Recently Used" : title[cat], n);
  if (i < 0) return;
  { static char chosen[16]; strncpy(chosen, pickItem[i], 15); Used(chosen); InsertInFormula(chosen, 1); }
}

/* ---- blocks ------------------------------------------------------------------------------------ */

typedef struct { gx_u32 r1, r2; gx_u16 c1, c2; } Block;
static int Filled(int r, int c) {
  const gx_gcell *x;
  if (r < 0 || r >= NROWS || c < 0 || c >= NCOLS) return 0;
  x = gx_sheet_cell(sheet, (gx_u32)r, (gx_u16)c);
  return x && x->type != GC_BLANK;
}
/* The selection, or for a single cell the table it is in (without its total row), or the data around it. */
static Block DataBlock(void) {
  Block b; int grow = 1, r, c; const gx_tbl *t;
  b.r1 = R1(); b.r2 = R2(); b.c1 = C1(); b.c2 = C2();
  if (b.r1 != b.r2 || b.c1 != b.c2) return b;
  if ((t = gx_sheet_table_at(sheet, selR, selC)) != NULL) {
    b.r1 = t->r1; b.c1 = t->c1; b.c2 = t->c2; b.r2 = t->r2 - ((t->flags & GX_TB_TOTAL) ? 1 : 0);
    return b;
  }
  while (grow) {
    grow = 0;
    for (r = (int)b.r1; r <= (int)b.r2; r++) {
      if (b.c1 && Filled(r, b.c1 - 1)) { b.c1--; grow = 1; }
      if (b.c2 + 1 < NCOLS && Filled(r, b.c2 + 1)) { b.c2++; grow = 1; }
    }
    for (c = (int)b.c1; c <= (int)b.c2; c++) {
      if (b.r1 && Filled((int)b.r1 - 1, c)) { b.r1--; grow = 1; }
      if (b.r2 + 1 < NROWS && Filled((int)b.r2 + 1, c)) { b.r2++; grow = 1; }
    }
  }
  return b;
}
static void BlockText(char *out, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  gx_wbuf w;
  gx_wb_init(&w);
  gx_grid_cell_ref(&w, r1, c1); gx_wb_u8(&w, ':'); gx_grid_cell_ref(&w, r2, c2);
  FromWbuf(&w, out, 16);
  gx_wb_free(&w);
}
/* "A1" or "A1:C9" on the sheet shown */
static int BlockParse(const char *s, Block *b) {
  char one[12]; const char *colon = strchr(s, ':'); int n;
  n = colon ? (int)(colon - s) : (int)strlen(s);
  if (n <= 0 || n > 10) return 0;
  memcpy(one, s, (size_t)n); one[n] = 0;
  if (gx_grid_parse_ref(one, &b->r1, &b->c1)) return 0;
  if (gx_grid_parse_ref(colon ? colon + 1 : one, &b->r2, &b->c2)) return 0;
  return b->r1 <= b->r2 && b->c1 <= b->c2 && b->r2 < NROWS && b->c2 < NCOLS;
}

/* ---- defined names ----------------------------------------------------------------------------- */

static char nameBuf[GX_NAME_LEN];
static void DefineName(void) {
  static char prompt[64], where[16];
  if (!grid || message) return;
  if (editing) Commit();
  BlockText(where, R1(), C1(), R2(), C2());
  sprintf(prompt, "Name for %s:", where);
  nameBuf[0] = 0;
  if (!AskLine(prompt, nameBuf, GX_NAME_LEN - 1) || !nameBuf[0]) return;
  Mark();
  if (gx_grid_define_name(grid, nameBuf, cur, R1(), C1(), R2(), C2())) { Notice("A name starts with a letter and is not a cell address."); return; }
  dirty = 1; Changed();
}
static void NameManager(void) {
  static char line[24][72], where[16]; static char a0[] = "Go to", a1[] = "Set to selection", a2[] = "Rename...", a3[] = "Delete", done_[] = "Close";
  int i, k, n; gx_name *m;
  if (!grid || message) return;
  if (editing) Commit();
  for (;;) {
    n = grid->nnames > 23 ? 23 : (int)grid->nnames;      /* shortcut: the first 23 names are listed; scroll the list if more are used */
    for (i = 0; i < n; i++) {
      m = &grid->names[i];
      BlockText(where, m->r1, m->c1, m->r2, m->c2);
      sprintf(line[i], "%.20s = %.12s!%s", m->name, grid->sheets[m->sheet]->name, where);
      pickItem[i] = line[i];
    }
    pickItem[n] = done_;
    k = Pick("Name Manager", n + 1);
    if (k < 0 || k >= n) return;
    pickItem[0] = a0; pickItem[1] = a1; pickItem[2] = a2; pickItem[3] = a3; pickItem[4] = done_;
    i = Pick(line[k], 5);
    m = &grid->names[k];
    if (i == 0) {
      gx_u32 r = m->r1, r2 = m->r2; gx_u16 c = m->c1, c2 = m->c2;
      if (m->sheet != cur) ShowSheet(m->sheet);
      if (r < NROWS && c < NCOLS) { SelectCell(r, c); Select(r2, c2, 1); }
      return;
    }
    if (i == 1) { Mark(); gx_grid_define_name(grid, m->name, cur, R1(), C1(), R2(), C2()); dirty = 1; Changed(); }
    if (i == 2) {
      strcpy(nameBuf, m->name);
      if (AskLine("New name:", nameBuf, GX_NAME_LEN - 1)) {
        static char old[GX_NAME_LEN]; strcpy(old, m->name);
        Mark();
        if (gx_grid_rename_name(grid, old, nameBuf)) Notice("That name cannot be used."); else Shown();
      }
    }
    if (i == 3) { Mark(); gx_grid_delete_name(grid, (gx_u32)k); dirty = 1; Changed(); }
  }
}
static void UseName(void) {
  static char chosen[GX_NAME_LEN]; int n = 0, i; gx_u32 s;
  if (!grid || message) return;
  for (i = 0; i < (int)grid->nnames && n < PICK_MAX; i++) pickItem[n++] = grid->names[i].name;
  for (s = 0; s < grid->nsheets; s++) for (i = 0; i < (int)grid->sheets[s]->ntables && n < PICK_MAX; i++) pickItem[n++] = grid->sheets[s]->tables[i].name;
  if (!n) { Notice("No names defined yet."); return; }
  i = Pick("Use in Formula", n);
  if (i < 0) return;
  strncpy(chosen, pickItem[i], GX_NAME_LEN - 1);
  InsertInFormula(chosen, 0);
}
/* a heading as a name: spaces become "_", and what would still not do gets one in front */
static void NameFrom(gx_u32 r, gx_u16 c, char *out) {
  char t[ENTRY_MAX + 2]; int i, n = CellText(r, c, t, ENTRY_MAX), k = 0;
  for (i = 0; i < n && k < GX_NAME_LEN - 2; i++) out[k++] = isalnum((unsigned char)t[i]) || t[i] == '.' ? t[i] : '_';
  out[k] = 0;
  if (k && !gx_name_valid(out)) { memmove(out + 1, out, (size_t)k + 1); out[0] = '_'; }
}
static void NamesFromSelection(void) {
  static char from[8]; Block b; int top, left, bottom, right, made = 0; gx_u32 r, r1, r2; gx_u16 c, c1, c2; const char *p;
  static char msg[48];
  if (!grid || message) return;
  if (editing) Commit();
  b = DataBlock();
  if (b.r1 == b.r2 && b.c1 == b.c2) { Notice("Select the headings together with their values."); return; }
  strcpy(from, IsNumeric(gx_sheet_cell(sheet, b.r1, b.c2)) || b.r1 == b.r2 ? "l" : "t");
  if (!AskLine("Names from the (t)op, (l)eft, (b)ottom, (r)ight:", from, 4)) return;
  top = left = bottom = right = 0;
  for (p = from; *p; p++) { int c0 = tolower((unsigned char)*p); if (c0 == 't') top = 1; if (c0 == 'l') left = 1; if (c0 == 'b') bottom = 1; if (c0 == 'r') right = 1; }
  r1 = b.r1 + top; r2 = b.r2 - bottom; c1 = (gx_u16)(b.c1 + left); c2 = (gx_u16)(b.c2 - right);
  if (r1 > r2 || c1 > c2) { SysBeep(); return; }
  Mark();
  if (top || bottom) for (c = c1; c <= c2; c++) {
    NameFrom(top ? b.r1 : b.r2, c, nameBuf);
    if (nameBuf[0] && !gx_grid_define_name(grid, nameBuf, cur, r1, c, r2, c)) made++;
  }
  if (left || right) for (r = r1; r <= r2; r++) {
    NameFrom(r, left ? b.c1 : b.c2, nameBuf);
    if (nameBuf[0] && !gx_grid_define_name(grid, nameBuf, cur, r, c1, r, c2)) made++;
  }
  if (made) { dirty = 1; Changed(); }
  sprintf(msg, "%d names created.", made); Notice(msg);
}

/* ---- tables ------------------------------------------------------------------------------------ */

static gx_tbl *CurTable(void) {
  gx_tbl *t;
  if (!grid || message) return NULL;
  if (editing) Commit();
  t = gx_sheet_table_at(sheet, selR, selC);
  if (!t) Notice("Put the cursor in a table first (Table > Insert Table).");
  return t;
}
static void InsertTable(void) {
  static char yes[8]; Block b;
  if (!grid || message) return;
  if (editing) Commit();
  b = DataBlock();
  strcpy(yes, "y");
  { static char prompt[64], where[16]; BlockText(where, b.r1, b.c1, b.r2, b.c2);
    sprintf(prompt, "Table %s. First row holds headings? (y/n)", where);
    if (!AskLine(prompt, yes, 4)) return; }
  Mark();
  if (b.r2 + 2 >= NROWS || !gx_grid_add_table(grid, sheet, b.r1, b.c1, b.r2, b.c2, tolower((unsigned char)yes[0]) == 'y')) {
    Notice("A table needs headings and data, clear of merged cells and tables."); return;
  }
  Shown();
}
static void TableName(void) {
  gx_tbl *t = CurTable(); static char old[GX_NAME_LEN];
  if (!t) return;
  strcpy(old, t->name); strcpy(nameBuf, t->name);
  if (!AskLine("Table name:", nameBuf, GX_NAME_LEN - 1) || !strcmp(old, nameBuf)) return;
  Mark();
  if (gx_grid_rename_name(grid, old, nameBuf)) { Notice("That name cannot be used."); return; }
  Shown();
}
static void ResizeTable(void) {
  gx_tbl *t = CurTable(); static char text[16]; Block b;
  if (!t) return;
  BlockText(text, t->r1, t->c1, t->r2 - ((t->flags & GX_TB_TOTAL) ? 1 : 0), t->c2);
  if (!AskLine("Table range (headings and data):", text, 12)) return;
  if (!BlockParse(text, &b) || b.r1 != t->r1) { Notice("The range must start on the same heading row."); return; }
  Mark();
  if (b.r2 + 1 >= NROWS || gx_grid_table_resize(grid, sheet, t, b.r2, b.c1, b.c2)) { Notice("The table cannot take that range."); return; }
  Shown();
}
/* the table's look becomes ordinary cell formats */
static void ConvertTable(void) {
  gx_tbl *t = CurTable(); gx_u32 r; gx_u16 c;
  if (!t) return;
  Mark();
  for (r = t->r1; r <= t->r2; r++) for (c = t->c1; c <= t->c2; c++) {
    gx_gcell *x = gx_sheet_touch(sheet, r, c); gx_xf xf; int face, bg = 15, border, id; gx_u32 pal;
    if (!x) break;
    xf = grid->xfs[x->xf]; face = xf.face; border = xf.borders;
    TableLook(t, r, c, &face, &bg, &border);
    pal = bg != 15 && xf.bg == GX_NOCOLOR ? Color((int)qdRgb[bg]) : xf.bg;
    xf.face = (gx_u8)face; xf.borders = (gx_u8)border; xf.bg = (gx_u8)pal;
    if ((id = gx_grid_xf_add(grid, &xf)) >= 0) x->xf = (gx_u32)id;
  }
  gx_sheet_remove_table(sheet, t);                      /* formulas that used its name now show #NAME? */
  dirty = 1; Changed();
}
static void TableOption(int which) {                    /* Header, Total, Banded Rows, First, Last, Banded Columns */
  static const int bit[6] = { GX_TB_HEADER, GX_TB_TOTAL, GX_TB_BANDR, GX_TB_FIRST, GX_TB_LAST, GX_TB_BANDC };
  gx_tbl *t = CurTable();
  if (!t) return;
  if (which < 2) Mark(); else MarkSel();
  if (which == 1) {
    if (!(t->flags & GX_TB_TOTAL) && t->r2 + 1 >= NROWS) { SysBeep(); return; }
    if (gx_grid_table_total(grid, sheet, t, !(t->flags & GX_TB_TOTAL))) { Notice("No room for a total row."); return; }
  } else if (which == 0) { gx_grid_table_header(grid, sheet, t, !(t->flags & GX_TB_HEADER)); gx_grid_recalc(grid); }
  else t->flags ^= (gx_u8)bit[which];
  Shown();                                                 /* 0 and 1 are calculated above, the others are looks */
}
static void TableStyle(void) {
  gx_tbl *t = CurTable(); int i;
  if (!t) return;
  for (i = 0; i < NSTYLES; i++) pickItem[i] = styleName[i];
  i = Pick("Table Styles", NSTYLES);
  if (i < 0) return;
  MarkSel(); t->style = (gx_u8)i; Shown();
}

/* ---- data tools -------------------------------------------------------------------------------- */

static void RemoveDups(void) {
  static char cols[64], msg[48]; static gx_u8 key[NCOLS]; Block b; int head, any = 0; const char *p; long n; const gx_tbl *t;
  if (!grid || message) return;
  if (editing) Commit();
  b = DataBlock();
  t = gx_sheet_table_at(sheet, b.r1, b.c1);
  if (t && (t->flags & GX_TB_TOTAL) && b.r2 == t->r2) b.r2--;
  head = !(t && b.r1 == t->r1 && !(t->flags & GX_TB_HEADER));
  { int k = 0, c; if (head) cols[k++] = 'h'; for (c = b.c1; c <= (int)b.c2 && k < 56; c++) { if (k) cols[k++] = ' '; cols[k++] = (char)('A' + c); } cols[k] = 0; }
  if (!AskLine("Compare columns (h: first row is headings):", cols, 60)) return;
  memset(key, 0, sizeof key);
  p = cols; while (*p == ' ') p++;
  head = (*p == 'h' || *p == 'H') && (p[1] == ' ' || !p[1]); if (head) p++;
  for (; *p; p++) {
    int c = toupper((unsigned char)*p) - 'A';
    if (*p == ' ' || *p == ',') continue;
    if (c < (int)b.c1 || c > (int)b.c2) { Notice("Those columns are outside the data."); return; }
    key[c - b.c1] = 1; any = 1;
  }
  if (t && b.r1 == t->r1) head = (t->flags & GX_TB_HEADER) != 0;
  if (!any || b.r1 + head > b.r2) { SysBeep(); return; }
  Mark();
  n = gx_grid_remove_dups(grid, sheet, b.r1 + head, b.c1, b.r2, b.c2, key);
  if (n < 0) { Notice("Duplicates could not be removed."); return; }
  if (n) Shown();
  sprintf(msg, "%ld duplicate rows removed.", n); Notice(msg);
}
static void AdvancedFilter(void) {
  static char text[48], tok[3][16]; static gx_u8 keep[NROWS];
  Block b, cb, to; gx_merge crit; int n = 0, unique = 0, hasCrit = 0, copy = 0, i, k, nohead; const gx_tbl *t; gx_u32 r, out, first; gx_u16 c; const char *p;
  if (!grid || message) return;
  if (editing) Commit();
  b = DataBlock();
  if (b.r2 <= b.r1) { Notice("Select a list with a heading row."); return; }
  t = gx_sheet_table_at(sheet, b.r1, b.c1);
  nohead = t && b.r1 == t->r1 && !(t->flags & GX_TB_HEADER);
  first = b.r1 + !nohead;                          /* the first row the filter may hide */
  text[0] = 0;                                     /* never prefilled: Return alone shows everything again */
  if (!AskLine("Criteria range, u = unique, >cell = copy to (empty: show all):", text, 40)) return;
  for (p = text; *p && n < 3; ) {
    while (*p == ' ') p++;
    for (k = 0; *p && *p != ' '; p++) if (k < 15) tok[n][k++] = *p;
    tok[n][k] = 0; if (k) n++;
  }
  for (i = 0; i < n; i++) {
    if (!strcmp(tok[i], "u") || !strcmp(tok[i], "U")) unique = 1;
    else if (tok[i][0] == '>') { if (!BlockParse(tok[i] + 1, &to)) { SysBeep(); return; } copy = 1; }
    else if (BlockParse(tok[i], &cb) && cb.r2 > cb.r1) { crit.r1 = cb.r1; crit.c1 = cb.c1; crit.r2 = cb.r2; crit.c2 = cb.c2; hasCrit = 1; }
    else { Notice("Criteria: a heading row and at least one condition row, such as E1:F2."); return; }
  }
  if (gx_grid_filter(grid, sheet, b.r1, b.c1, b.r2, b.c2, hasCrit ? &crit : NULL, unique, nohead, keep)) { SysBeep(); return; }
  Mark();
  if (copy) {
    if (to.r1 + (b.r2 - b.r1) >= NROWS || to.c1 + (b.c2 - b.c1) >= NCOLS) { Notice("The copy would run off the sheet."); return; }
    for (r = b.r1, out = to.r1; r <= b.r2; r++) {
      if (r >= first && !keep[r - first]) continue;
      for (c = b.c1; c <= b.c2; c++) gx_grid_copy_cell(grid, sheet, r, c, out, (gx_u16)(to.c1 + c - b.c1));
      out++;
    }
  } else {
    if (!RoomForRows((int)b.r2)) return;
    for (r = first; r <= b.r2; r++) if (keep[r - first]) sheet->rowh[r] &= (gx_u16)~(GX_HIDDEN | GX_FILTERED); else sheet->rowh[r] |= GX_HIDDEN | GX_FILTERED;
    selR = ancR = b.r1; selC = ancC = b.c1;
  }
  dirty = 1; Changed();
}
static void TextToColumns(void) {
  static char how[24], delims[24], yes[8]; static int widths[8]; int nw = 0, wide, fixed; gx_u32 r, r2; const char *p; int nd = 0, c;
  if (!grid || message) return;
  if (editing) Commit();
  r2 = R2();
  if (C1() != C2()) { Notice("Select one column of text."); return; }
  if (R1() == r2) while (r2 + 1 < NROWS && Filled((int)r2 + 1, C1())) r2++;
  if (!how[0]) strcpy(how, ",");
  if (!AskLine("Split at , ; space tab - or at widths, such as w 3 7:", how, 20)) return;
  fixed = (how[0] == 'w' || how[0] == 'W') && how[1] == ' ';
  if (fixed) {
    for (p = how + 2; *p && nw < 8; ) { while (*p == ' ' || *p == ',') p++; if (!isdigit((unsigned char)*p)) break; widths[nw++] = atoi(p); while (isdigit((unsigned char)*p)) p++; }
    if (!nw) { SysBeep(); return; }
  } else {
    for (p = how; *p && nd < 20; ) {
      if (!strncmp(p, "space", 5)) { delims[nd++] = ' '; p += 5; }
      else if (!strncmp(p, "tab", 3)) { delims[nd++] = 9; p += 3; }
      else delims[nd++] = *p++;
    }
    delims[nd] = 0;
    if (!nd) { SysBeep(); return; }
  }
  wide = gx_grid_split(grid, sheet, R1(), r2, C1(), fixed ? NULL : delims, widths, nw, 1);
  if (wide < 2) { Notice("Nothing to split there."); return; }
  if (C1() + wide > NCOLS) { Notice("The columns would run off the sheet."); return; }
  for (r = R1(); r <= r2; r++) for (c = C1() + 1; c < (int)C1() + wide; c++) if (Filled((int)r, c)) {
    strcpy(yes, "n");
    if (!AskLine("Overwrite the cells to the right? (y/n)", yes, 4) || tolower((unsigned char)yes[0]) != 'y') return;
    r = r2; break;
  }
  MarkArea(R1(), C1(), r2, (gx_u16)(C1() + wide - 1));
  if (gx_grid_split(grid, sheet, R1(), r2, C1(), fixed ? NULL : delims, widths, nw, 0) < 0) { SysBeep(); Touched(1); } else Shown();
}
static void Validation(void) {
  static char *kind[8] = { "Any value", "Whole number", "Decimal", "List", "Date", "Time", "Text length", "Custom formula" };
  static const char *word[8] = { "any", "whole", "decimal", "list", "date", "time", "length", "custom" };
  static const char *ask[8] = { "", "Whole number (1..10, >=0, not 1..9):", "Decimal (0..1, >0):", "Items (red,green) or a range (=A1:A5):",
    "Date (>=2026-01-01, 1/1/26..12/31/26):", "Time (9:00..17:00, <12:00):", "Characters allowed (<=10):", "Formula for the first cell (=A1>0):" };
  static char cond[80], hint[64], why[64], rule[220]; const gx_dval *v; int i, k; size_t n;
  if (!grid || message) return;
  if (editing) Commit();
  for (i = 0; i < 8; i++) pickItem[i] = kind[i];
  v = gx_sheet_dval_at(sheet, R1(), C1());
  i = Pick(v ? v->rule : "Data Validation: allow", 8);
  if (i < 0) return;
  cond[0] = hint[0] = why[0] = 0;
  if (i) {
    n = strlen(word[i]);
    if (v && !strncmp(v->rule, word[i], n) && v->rule[n] == ' ') {          /* start from the present rule */
      const char *p = v->rule + n + 1, *q = strstr(p, " ? "), *w = strstr(p, " ! ");
      k = (int)((q ? q : w ? w : p + strlen(p)) - p); memcpy(cond, p, (size_t)k); cond[k] = 0;
      if (q) { q += 3; k = (int)((w && w > q ? w : q + strlen(q)) - q); if (k > 63) k = 63; memcpy(hint, q, (size_t)k); hint[k] = 0; }
      if (w) strncpy(why, w + 3, 63);
    }
    if (!AskLine(ask[i], cond, 60) || !cond[0]) return;
    if (!AskLine("Message while the cell is selected (may be empty):", hint, 40)) return;
    if (!AskLine("Message when a value is refused (may be empty):", why, 40)) return;
    sprintf(rule, "%s %s%s%s%s%s", word[i], cond, hint[0] ? " ? " : "", hint, why[0] ? " ! " : "", why);
  } else strcpy(rule, "any");
  if (strlen(rule) >= sizeof v->rule) { Notice("Rule and messages are too long together."); return; }
  MarkSel();
  if (gx_grid_set_dval(sheet, R1(), C1(), R2(), C2(), rule)) { Notice("That condition is not understood."); return; }
  Shown();
}
/* a double-click on a cell with a list rule offers the list */
static int DropList(void) {
  static char item[24][32], rule[80]; const gx_dval *v; char *p, *q; int n = 0, i; Block b;
  if (!grid || !(v = gx_sheet_dval_at(sheet, selR, selC)) || strncmp(v->rule, "list ", 5)) return 0;
  strcpy(rule, v->rule + 5);
  if ((p = strstr(rule, " ? ")) != NULL) *p = 0;
  if ((p = strstr(rule, " ! ")) != NULL) *p = 0;
  if (rule[0] == '=') {
    const gx_name *m = gx_grid_name(grid, rule + 1); const gx_sheet *from = sheet; gx_u32 r; gx_u16 c;
    if (m) { b.r1 = m->r1; b.r2 = m->r2; b.c1 = m->c1; b.c2 = m->c2; from = grid->sheets[m->sheet]; }
    else {
      for (p = q = rule + 1; *p; p++) if (*p != '$') *q++ = *p;
      *q = 0;
      if (!BlockParse(rule + 1, &b)) return 0;
    }
    for (r = b.r1; r <= b.r2 && n < 24; r++) for (c = b.c1; c <= b.c2 && n < 24; c++) {
      const gx_gcell *x = gx_sheet_cell(from, r, c); gx_wbuf w;
      if (!x || x->type == GC_BLANK) continue;
      gx_wb_init(&w);
      if (!gx_grid_display(grid, from, x, &w) && !w.err) { FromWbuf(&w, item[n], 32); n++; }
      gx_wb_free(&w);
    }
  } else for (p = rule; p && n < 24; p = q) {
    q = strchr(p, ','); if (q) *q++ = 0;
    while (*p == ' ') p++;
    strncpy(item[n], p, 31); item[n][31] = 0; n++;
  }
  if (!n) return 0;
  for (i = 0; i < n; i++) pickItem[i] = item[i];
  i = Pick("Choose a value", n);
  if (i >= 0) {
    BeginEdit(0); strcpy(entry, item[i]); entryLen = entryAt = (int)strlen(entry); Commit();
  }
  return 1;
}

/* ---- properties, header and footer, options ---------------------------------------------------- */

static void Properties(void) {
  static char title[64], author[64], line[6][80]; static char done_[] = "Close"; int i, k; gx_u32 s, cells;
  if (!grid || message) return;
  if (editing) Commit();
  for (;;) {
    gx_grid_get_meta(grid, title, author);
    for (s = 0, cells = 0; s < grid->nsheets; s++) cells += grid->sheets[s]->ncells;
    sprintf(line[0], "Title: %.60s", title);
    sprintf(line[1], "Author: %.60s", author);
    sprintf(line[2], "Sheets: %u", (unsigned)grid->nsheets);
    sprintf(line[3], "Cells used: %lu", (unsigned long)cells);
    sprintf(line[4], "Names: %u", (unsigned)grid->nnames);
    k = (int)strlen(curPath);
    sprintf(line[5], "File: %.62s", curPath[0] ? curPath + (k > 62 ? k - 62 : 0) : "(not saved)");
    for (i = 0; i < 6; i++) pickItem[i] = line[i];
    pickItem[6] = done_;
    i = Pick("Properties (choose Title or Author to change it)", 7);
    if (i != 0 && i != 1) return;
    if (!AskLine(i ? "Author:" : "Title:", i ? author : title, 60)) continue;
    Mark();
    if (gx_grid_set_meta(grid, title, author)) SysBeep(); else dirty = 1;
  }
}
static void HeaderFooter(void) {
  static char line[2][80], text[64]; static char done_[] = "Close"; int i;
  if (!grid || message) return;
  if (editing) Commit();
  for (;;) {
    sprintf(line[0], "Header: %.63s", sheet->header);
    sprintf(line[1], "Footer: %.63s", sheet->footer);
    pickItem[0] = line[0]; pickItem[1] = line[1]; pickItem[2] = done_;
    i = Pick("Header & Footer of this sheet (printed from 1.0)", 3);
    if (i != 0 && i != 1) return;
    strcpy(text, i ? sheet->footer : sheet->header);
    if (!AskLine("left|center|right - &P page, &N pages, &D date, &A sheet:", text, 63)) continue;
    MarkSel(); strcpy(i ? sheet->footer : sheet->header, text); dirty = 1;
  }
}

#define PREFS "9:GridPrefs"
static void SavePrefs(void) {
  FILE *f = fopen(PREFS, "w"); int i;
  if (!f) return;
  fprintf(f, "%d %d %d %d %d %d\n", manualCalc, showFormulas, showBar, showRul, showLines, enterDown);
  for (i = 0; i < NRECENT && recent[i][0]; i++) fprintf(f, "%s\n", recent[i]);
  fclose(f);
}
static void OptionChecks(void) {
  CheckMItem(manualCalc, 403); CheckMItem(showFormulas, 404); CheckMItem(showRul, 521); CheckMItem(showBar, 522);
}
static void LoadPrefs(void) {
  FILE *f = fopen(PREFS, "r"); char line[40]; int i = 0, n;
  if (!f) return;
  if (fgets(line, sizeof line, f) && sscanf(line, "%d %d %d %d %d %d", &manualCalc, &showFormulas, &showBar, &showRul, &showLines, &enterDown) == 6)
    while (i < NRECENT && fgets(line, sizeof line, f)) {
      n = (int)strcspn(line, "\r\n"); line[n] = 0;
      if (n && n < 14 && gx_func_known(line)) strcpy(recent[i++], line);
    }
  fclose(f);
  OptionChecks();
}
static void Options(void) {
  static char line[6][48]; static char done_[] = "Close"; int i, at = 0, manual = manualCalc;
  static const char *label[6] = { "Manual calculation", "Show formulas", "Formula bar", "Ruler", "Gridlines", "Return moves down" };
  int *value[6];
  if (editing) Commit();
  value[0] = &manualCalc; value[1] = &showFormulas; value[2] = &showBar; value[3] = &showRul; value[4] = &showLines; value[5] = &enterDown;
  for (;;) {
    for (i = 0; i < 6; i++) { sprintf(line[i], "%s: %s", label[i], *value[i] ? "on" : "off"); pickItem[i] = line[i]; }
    pickItem[6] = done_;
    i = Pick("Options", 7);
    if (i < 0 || i > 5) break;
    *value[i] = !*value[i];
  }
  OptionChecks(); SavePrefs();
  if (grid && !message) {
    if (manual && !manualCalc) Recalc();
    Layout();
    DataSize();
    RedrawAll();
  }
}

static void StopPainting(void) { painting = 0; CheckMItem(0, 615); }
/* Pick up the formats of the selection; the next click, or Return, puts them down. */
static void FormatPainter(void) {
  if (!grid || message) return;
  if (editing) Commit();
  if (painting) { StopPainting(); RedrawAll(); return; }
  if (gx_grid_brush_take(sheet, R1(), C1(), R2(), C2(), &brush)) { Notice("Not enough memory to pick up that much."); return; }
  painting = 1; CheckMItem(1, 615);
  RedrawAll();
}
/* Over the selection, and at least as large as what was picked up. */
static void Paint(void) {
  gx_u32 r2 = R2(); gx_u16 c2 = C2();
  if (r2 < R1() + brush.rows - 1) r2 = R1() + brush.rows - 1;
  if (c2 < C1() + brush.cols - 1) c2 = (gx_u16)(C1() + brush.cols - 1);
  if (r2 >= NROWS) r2 = NROWS - 1;
  if (c2 >= NCOLS) c2 = NCOLS - 1;
  StopPainting();
  MarkArea(R1(), C1(), r2, c2);
  if (gx_grid_brush_paint(grid, sheet, &brush, R1(), C1(), r2, c2)) Notice("Not all of it could be painted.");
  LookDone(1);
}

static void TypeKey(int c, unsigned mods) {
  int ext = (mods & 0x0200) != 0;                  /* Shift */
  if (!grid || message) return;
  if (editing) {
    if (c == 0x0D) { Commit(); if (enterDown && !refused) SelectCell(selR + 1, selC); return; }
    if (c == 0x1B) { editing = 0; entryLen = 0; entry[0] = 0; RedrawAll(); return; }
    if (c == 0x08) { if (mods & 0x0100) entryAt = 0; else if (entryAt > 0) entryAt--; RefreshBar(); return; }       /* left arrow */
    if (c == 0x15) { if (mods & 0x0100) entryAt = entryLen; else if (entryAt < entryLen) entryAt++; RefreshBar(); return; }
    if (c == 0x7F || c == 0x06) {                                  /* delete before the caret; control-F: after it */
      int at = c == 0x7F ? entryAt - 1 : entryAt;
      if (at < 0 || at >= entryLen) return;
      memmove(entry + at, entry + at + 1, (size_t)(entryLen - at));
      entryLen--; entryAt = at; RefreshBar(); return;
    }
    if (c == 0x0B) { Commit(); Step(-1, 0, 0); return; }
    if (c == 0x0A) { Commit(); Step(1, 0, 0); return; }
    if (c == 0x09) { Commit(); SelectCell(selR, selC + 1); return; }
    if (c >= 32 && c < 127 && entryLen < ENTRY_MAX) {
      memmove(entry + entryAt + 1, entry + entryAt, (size_t)(entryLen - entryAt + 1));
      entry[entryAt++] = (char)c; entryLen++; RefreshBar();
    }
    return;
  }
  if (painting && c == 0x0D) { Paint(); return; }
  if (painting && c == 0x1B) { StopPainting(); RedrawAll(); return; }
  switch (c) {
    case 0x08: Step(0, -1, ext); return;
    case 0x15: Step(0, 1, ext); return;
    case 0x0B: Step(-1, 0, ext); return;
    case 0x0A: Step(1, 0, ext); return;
    case 0x09: SelectCell(selR, selC + 1); return;
    case 0x0D: BeginEdit(1); return;               /* Return: edit the current contents */
    case 0x7F: case 0x06: ClearSelection(); return;
    default: break;
  }
  if (c >= 32 && c < 127) { BeginEdit(0); TypeKey(c, 0); }     /* typing starts a fresh entry */
}

/* a second click soon after, in the same place (TaskMaster is not asked to count clicks here) */
static int DoubleClick(void) {
  static long lastWhen = -1; static int lh, lv;
  long now = (long)lastEvent.when; int h = lastEvent.where.h, v = lastEvent.where.v;
  int twice = lastWhen >= 0 && now - lastWhen <= (long)GetDblTime() && abs(h - lh) <= 4 && abs(v - lv) <= 4;
  lastWhen = twice ? -1L : now; lh = h; lv = v;
  return twice;
}

/* A whole column, row or the sheet: the active cell is its first, and nothing scrolls. */
static void SelectBlock(gx_u32 r, gx_u16 c, gx_u32 r2, gx_u16 c2) {
  const gx_merge *m = sheet->nmerges ? gx_sheet_merge_at(sheet, r, c) : NULL;
  if (editing) Commit();
  SelHide();
  if (m) { r = m->r1; c = m->c1; }
  selR = r; selC = c; ancR = r2; ancC = c2;
  TableChecks();
  StartDrawing(docWindow);
  ShowSelection();
}

/* A Control-click: select the cell, row or column under the pointer unless it is selected, then the menu. */
static const pn_item cellMenu[10] = {
  { "Cut", 251, 0 }, { "Copy", 252, 0 }, { "Paste", 253, 0 }, { "Clear", 254, 0 },
  { "Insert Rows", 300, 1 }, { "Insert Columns", 301, 0 }, { "Delete Rows", 302, 0 }, { "Delete Columns", 303, 0 },
  { "Number Format...", 600, 1 }, { "Filter Column...", 414, 0 } };

static void CellMenu(void) {
  int id = pn_popup(docWindow, cellMenu, 10, lastEvent.where);
  if (id) PanelCommand(id);
  else StartDrawing(docWindow);
}

static void ClickInContent(void) {
  Point p; int r, c, twice, onCols, onRows, shift, menu;
  if (!grid || message) return;
  menu = (lastEvent.modifiers & controlKey) != 0;
  twice = menu ? 0 : DoubleClick();
  p = lastEvent.where;
  StartDrawing(docWindow);
  GlobalToLocal(&p);
  if (p.v >= orgY && p.v < orgY + BAR_SHOWN) { BeginEdit(1); return; }
  if (p.v < orgY + TOP_Y) return;
  onCols = p.v < orgY + TOP_Y + HDR_H; onRows = p.h < orgX + HDR_W;       /* the letters, the numbers, or the corner */
  if (p.h < orgX + colX[FrozenC()]) p.h -= orgX;
  if (p.v < orgY + rowY[FrozenR()]) p.v -= orgY;
  for (c = 0; c < NCOLS && p.h >= colX[c + 1]; c++) ;
  for (r = 0; r < NROWS && p.v >= rowY[r + 1]; r++) ;
  shift = (lastEvent.modifiers & 0x0200) != 0;
  if (onCols || onRows) {
    if (menu) {                                  /* the whole row or column must already be selected to be kept */
      if (c >= NCOLS && !onRows) return;
      if (r >= NROWS && !onCols) return;
      if (!(onCols && onRows) && (onCols ? (R1() == 0 && R2() == NROWS - 1 && c >= (int)C1() && c <= (int)C2())
                                         : (C1() == 0 && C2() == NCOLS - 1 && (gx_u32)r >= R1() && (gx_u32)r <= R2()))) { CellMenu(); return; }
    }
    if (onCols && onRows) SelectBlock(0, 0, NROWS - 1, NCOLS - 1);
    else if (onCols) { if (c >= NCOLS) return; SelectBlock(0, (gx_u16)c, NROWS - 1, shift ? ancC : (gx_u16)c); }
    else { if (r >= NROWS) return; SelectBlock((gx_u32)r, 0, shift ? ancR : (gx_u32)r, NCOLS - 1); }
    if (painting) Paint();
    if (menu) CellMenu();
    return;
  }
  if (c >= NCOLS || r >= NROWS) return;
  if (menu) {
    if (editing) Commit();
    if (!((gx_u32)r >= R1() && (gx_u32)r <= R2() && c >= (int)C1() && c <= (int)C2())) Select((gx_u32)r, (gx_u16)c, 0);
    CellMenu();
    return;
  }
  if (twice && (gx_u32)r == selR && (gx_u16)c == selC) { if (!DropList()) BeginEdit(1); return; }
  if (editing) Commit();
  Select((gx_u32)r, (gx_u16)c, shift);
  if (painting) Paint();
}

/* ---- files ---------------------------------------------------------------------------------- */

static int WriteTo(const char *path) {
  gx_wbuf w; int saved;
  BusyIfLarge();
  gx_wb_init(&w);
  if (gx_grid_save(grid, &w) != 0 || w.err) { gx_wb_free(&w); Ready(); return 0; }
  saved = sf_write(path, w.p, w.len);
  gx_wb_free(&w); Ready();                             /* an alert may follow */
  return saved;
}

static int SaveAs(void) {
  static SFReplyRec reply;
  static char prompt[] = "\pSave GSX-Grids file as:";
  static char defname[] = "\pUntitled";
  char path[130]; int n;
  if (!grid) return 0;
  Park();
  Ready(); SFPutFile(100, 50, (Pointer)prompt, (Pointer)defname, 15, &reply);
  if (!reply.good) return 0;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n);
  path[n] = 0;
  if (WriteTo(path)) { strncpy(curPath, path, sizeof curPath - 1); curPath[sizeof curPath - 1] = 0; curIsSample = 0; dirty = 0; return 1; }
  sf_failed();
  return 0;
}

static int DoSave(void) {
  if (!grid) return 1;
  if (curIsSample || curPath[0] == 0) return SaveAs();
  if (!WriteTo(curPath)) { sf_failed(); return 0; }
  dirty = 0;
  return 1;
}

static const int askX0[3] = { 14, 104, 224 }, askX1[3] = { 94, 214, 304 };

static void AskContents(void) {
  Rect r; int i, k, w; const char *t;
  MoveTo(14, 20);
  DrawText((Pointer)askMsg, (int)strlen(askMsg));
  for (i = 0; i < 3; i++) {
    SetRect(&r, askX0[i], 40, askX1[i], 60);
    EraseRect(&r); FrameRect(&r);
    if (i == 0) { InsetRect(&r, -2, -2); FrameRect(&r); }      /* default button: Return */
    t = askLabel[i]; w = 0;
    for (k = 0; t[k]; k++) w += CharWidth(t[k]);
    MoveTo(askX0[i] + (askX1[i] - askX0[i] - w) / 2, 54);
    DrawText((Pointer)t, (int)strlen(t));
  }
}

static int AskSave(void) {                 /* 1 = Save, 2 = Don't Save, 0 = Cancel */
  static ParamList wp; static char title[] = "\pGSX-Grids";
  int result = -1, i;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0xC0E4;
  wp.wTitle      = (Pointer)title;
  wp.wDataH = 70; wp.wDataW = 320; wp.wMaxH = 70; wp.wMaxW = 320;
  wp.wPosition.v1 = 60; wp.wPosition.h1 = 150; wp.wPosition.v2 = 138; wp.wPosition.h2 = 480;
  wp.wPlane = (GrafPortPtr)topMost;
  Park();
  askWin = NewWindow(&wp);
  if (!askWin) return 0;
  SetContentDraw((VoidProcPtr)AskContents, askWin);
  StartDrawing(askWin); AskContents();
  while (result < 0) {
    int ev; Ready(); ev = TaskMaster(0x076E, &lastEvent);
    if (FrontWindow() != askWin) SelectWindow(askWin);
    if (ev == wInGoAway) result = 0;
    else if (ev == wInSpecial || ev == wInMenuBar) HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
    else if (ev == keyDownEvt) {
      int c = (int)(lastEvent.message & 0xFF);
      if (c >= 'A' && c <= 'Z') c += 32;
      if (c == 0x0D || c == 's') result = 1;
      else if (c == 'd' || c == 'n') result = 2;
      else if (c == 0x1B || c == 'c' || c == '.') result = 0;
    } else if (ev == wInContent) {
      Point p = lastEvent.where;
      StartDrawing(askWin); GlobalToLocal(&p);
      if (p.v >= 40 && p.v < 60) for (i = 0; i < 3; i++) if (p.h >= askX0[i] && p.h < askX1[i]) result = (i == 0) ? 1 : (i == 1 ? 2 : 0);
    }
  }
  CloseWindow(askWin); askWin = NULL;
  if (docWindow) StartDrawing(docWindow);
  return result;
}

/* Is it safe to drop the current sheet? */
static int MayDiscard(void) {
  int a;
  if (editing) Commit();
  if (!grid || !dirty) return 1;
  a = AskSave();
  return a == 1 ? DoSave() : a == 2;
}

static int OpenWithDialog(void) {
  static SFReplyRec reply;
  static char prompt[] = "\pOpen a GSX-Grids file:";
  char path[130]; int n;
  Park();
  Ready(); SFGetFile(100, 50, (Pointer)prompt, NULL, NULL, &reply);
  if (!reply.good) return 0;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n);
  path[n] = 0;
  LoadGrid(path);
  return 1;
}

/* ---- window and menus ----------------------------------------------------------------------- */

static void OpenDocWindow(void) {
  static ParamList wp;
  if (docWindow) return;
  Layout();
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0xDDE4;             /* title, close, zoom, grow, both scroll bars, movable */
  wp.wTitle      = (Pointer)winTitle;
  wp.wDataH = (unsigned)DataH(); wp.wDataW = (unsigned)DataW();
  wp.wMaxH = 200;  wp.wMaxW = 640;
  wp.wScrollVer = ROW_H; wp.wPageVer = ROW_H * 8;
  wp.wScrollHor = COL_W / 2; wp.wPageHor = COL_W * 4;
  wp.wPosition.v1 = pn_top(DOC_TOP); wp.wPosition.h1 = 10; wp.wPosition.v2 = 188; wp.wPosition.h2 = 630;
  wp.wPlane = (GrafPortPtr)topMost;
  docWindow = NewWindow(&wp);
  if (docWindow) {
    { Rect z = *GetZoomRect(docWindow); z.v1 = pn_top(DOC_TOP); SetZoomRect(&z, docWindow); }
    SetContentDraw((VoidProcPtr)DrawContents, docWindow);
    DataSize();
  }
}

static void CloseDocWindow(void) {
  if (docWindow) { CloseWindow(docWindow); docWindow = NULL; }
}

static void ShowGrid(void) {
  CloseDocWindow();
  OpenDocWindow();
  if (docWindow) RedrawAll();
}

static void InitMenus(void) {
  InsertMenu(NewMenu(">> Sheet\\N9\r"
                     "--Next Sheet\\N480\r"
                     "--Previous Sheet\\N481V\r"
                     "--New Sheet\\N482\r"
                     "--Delete Sheet\\N483\r"
                     "--Rename Sheet...\\N484V\r"
                     "--Move Left\\N485\r"
                     "--Move Right\\N486\r"
                     "--Copy Sheet\\N487\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Table\\N13\r"
                     "--Insert Table...\\N550V\r"
                     "--Table Name...\\N551\r"
                     "--Resize Table...\\N552\r"
                     "--Remove Duplicates...\\N553\r"
                     "--Convert to Range\\N554V\r"
                     "--Header Row\\N555\r"
                     "--Total Row\\N556\r"
                     "--Banded Rows\\N557\r"
                     "--First Column\\N558\r"
                     "--Last Column\\N559\r"
                     "--Banded Columns\\N560V\r"
                     "--Table Styles...\\N561\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Data\\N6\r"
                     "--Sort A to Z\\N400\r"
                     "--Sort Z to A\\N401\r"
                     "--Custom Sort...\\N520\r"
                     "--Filter Column...\\N414\r"
                     "--Clear Filter\\N415\r"
                     "--Advanced Filter...\\N405V\r"
                     "--Remove Duplicates...\\N406\r"
                     "--Text to Columns...\\N407\r"
                     "--Data Validation...\\N408V\r"
                     "--Calculate Now\\N402*Kk\r"
                     "--Manual Calculation\\N403\r"
                     "--Show Formulas\\N404\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Formulas\\N8\r"
                     "--AutoSum\\N308V*==\r"
                     "--Recently Used...\\N420V\r"
                     "--Financial...\\N421\r"
                     "--Logical...\\N422\r"
                     "--Text...\\N423\r"
                     "--Date & Time...\\N424\r"
                     "--Lookup & Reference...\\N425\r"
                     "--Math & Trig...\\N426\r"
                     "--More Functions...\\N427V\r"
                     "--Define Name...\\N432\r"
                     "--Name Manager...\\N433\r"
                     "--Use in Formula...\\N434\r"
                     "--Create from Selection...\\N435\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Rows\\N5\r"
                     "--Wider Column\\N304*]}\r"
                     "--Narrower Column\\N305*[{\r"
                     "--Taller Row\\N306\r"
                     "--Shorter Row\\N307V\r"
                     "--Hide Rows\\N309\r"
                     "--Hide Columns\\N310\r"
                     "--Unhide Rows\\N311\r"
                     "--Unhide Columns\\N312V\r"
                     "--Column Width...\\N315\r"
                     "--Row Height...\\N316V\r"
                     "--AutoFit Row Height\\N313\r"
                     "--AutoFit Column Width\\N314\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Cells\\N11\r"
                     "--Insert Rows\\N300\r"
                     "--Insert Columns\\N301\r"
                     "--Insert, Shift Down\\N506\r"
                     "--Insert, Shift Right\\N507V\r"
                     "--Delete Rows\\N302\r"
                     "--Delete Columns\\N303\r"
                     "--Delete, Shift Up\\N508\r"
                     "--Delete, Shift Left\\N509V\r"
                     "--Merge & Center\\N502\r"
                     "--Merge Cells\\N503\r"
                     "--Unmerge Cells\\N504V\r"
                     "--Fill Up\\N510\r"
                     "--Fill Left\\N511\r"
                     "--Fill Series\\N512\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Styles\\N12\r"
                     "--Normal\\N530\r"
                     "--Title\\N531\r"
                     "--Heading\\N532\r"
                     "--Good\\N533\r"
                     "--Bad\\N534\r"
                     "--Neutral\\N535\r"
                     "--Input\\N536\r"
                     "--Total\\N537V\r"
                     "--Format as Table\\N505V\r"
                     "--Strikethrough\\N610\r"
                     "--Text Color...\\N611\r"
                     "--Fill Color...\\N612V\r"
                     "--Format Painter\\N615\r"
                     "--Conditional Formatting...\\N616\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Font\\N7\r"
                     "--Default\\N440\r"
                     "--Geneva\\N442\r"
                     "--Times\\N443\r"
                     "--Courier\\N444\r"
                     "--Venice\\N445V\r"
                     "--9 Point\\N450\r"
                     "--10 Point\\N451\r"
                     "--12 Point\\N452\r"
                     "--14 Point\\N453\r"
                     "--18 Point\\N454\r"
                     "--24 Point\\N455V\r"
                     "--Larger\\N456\r"
                     "--Smaller\\N457\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Format\\N4\r"
                     "--Bold\\N270*Bb\r"
                     "--Italic\\N271*Ii\r"
                     "--Underline\\N272*Uu\r"
                     "--Align General\\N273\r"
                     "--Align Left\\N274\r"
                     "--Align Center\\N275\r"
                     "--Align Right\\N276\r"
                     "--Vertical Align...\\N614\r"
                     "--Borders...\\N613\r"
                     "--Wrap Text\\N277V\r"
                     "--Number Format...\\N600\r"
                     "--More Decimals\\N285\r"
                     "--Fewer Decimals\\N286\r"
                     "--Indent More\\N500\r"
                     "--Indent Less\\N501\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> View\\N10\r"
                     "--Button Panel\\N710\r"
                     "--Formula Bar\\N522\r"
                     "--Ruler\\N521V\r"
                     "--Zoom...\\N523\r"
                     "--100%\\N524\r"
                     "--Zoom to Selection\\N525V\r"
                     "--Freeze at Cell\\N490\r"
                     "--Freeze Top Row\\N491\r"
                     "--Freeze First Column\\N492\r"
                     "--Unfreeze\\N493\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Edit\\N3\r"
                     "--Undo\\N250*Zz\r"
                     "--Redo\\N266V*Yy\r"
                     "--Cut\\N251*Xx\r"
                     "--Copy\\N252*Cc\r"
                     "--Paste\\N253*v\r"
                     "--Paste Values\\N265\r"
                     "--Clear\\N254\r"
                     "--Clear All\\N513\r"
                     "--Clear Formats\\N514V\r"
                     "--Fill Down\\N260*Dd\r"
                     "--Fill Right\\N264*Rr\r"
                     "--Find...\\N410*Ff\r"
                     "--Find Next\\N411*Gg\r"
                     "--Replace...\\N413*Hh\r"
                     "--Go To...\\N412\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>File\\N2\r"
                     "--New\\N263*Nn\r"
                     "--Open...\\N259*Oo\r"
                     "--Open Sample\\N258\r"
                     "--Save\\N261*Ss\r"
                     "--Save As...\\N262V\r"
                     "--Properties...\\N540\r"
                     "--Header & Footer...\\N541\r"
                     "--Options...\\N542V\r"
                     "--Close\\N255*Ww\r"
                     "--Quit\\N256*Qq\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>@\\XN1\r"
                     "--About GSX-Grids\\N257V\r"
                     ".\r"), 0);
  CheckMItem(1, 522);
  LoadPrefs();
  FixAppleMenu(1);
  FixMenuBar();
  DrawMenuBar();
}

static void NewSheet(void) {
  FreeGrid();
  message = NULL;
  grid = gx_grid_new();
  if (!grid) { message = "Out of memory."; return; }
  sheet = grid->sheets[0]; cur = 0;
}

static void CloseDoc(void) {
  if (!MayDiscard()) return;
  FreeGrid();
  CloseDocWindow();
}

/* Menu items that change the document. Sheet commands and Replace mark for themselves, after their prompts. */
static int Changes(int item) {
  return item == 253 || item == 260 || item == 264 || item == 265 || (item >= 270 && item <= 286) || (item >= 300 && item <= 314)
      || item == 400 || item == 401 || (item >= 440 && item <= 457) || (item >= 490 && item <= 493)
      || (item >= 500 && item <= 516) || (item >= 530 && item <= 537) || item == 610 || (item >= 720 && item <= 722);
}

/* One of the sixteen screen colours, or none, as a palette index; -1: cancelled or the palette is full. */
static int ChooseColor(int what) {
  static const char *const name[17] = { "Automatic", "Black", "Navy", "Olive", "Gray", "Maroon", "Purple", "Orange", "Pink", "Green", "Teal", "Lime", "Aqua", "Silver", "Sky", "Cream", "White" };
  int i, k, v;
  for (i = 0; i < 17; i++) pickItem[i] = (char *)name[i];
  k = Pick(what == GX_XF_FG ? "Text Color" : "Fill Color", 17);
  if (k < 0) return -1;
  if (!k || (what == GX_XF_FG && k == 1)) return GX_NOCOLOR;
  gx_common_add_color(&grid->c, 0x000);                       /* entry 0 means "none", so it must be black */
  v = gx_common_add_color(&grid->c, k == 1 ? 0x001 : qdRgb[k - 1]);
  if (v < 0) SysBeep();
  return v;
}

static void CellColor(int what) {
  int v;
  if (editing) Commit();
  v = ChooseColor(what);
  if (v < 0) return;
  MarkSel();
  Restyle(what, (gx_u32)v);
}

/* ---- conditional formatting -------------------------------------------------------------------- */

/* The one or two values of a condition. Greater, less and between take numbers or words; a range needs two of a kind. */
static int AskValues(gx_crule *rule, int op) {
  static char a[GX_RULE_TEXT], b[GX_RULE_TEXT];
  a[0] = b[0] = 0;
  if (!AskLine(op == GX_OP_CONTAINS ? "Text contains:" : op == GX_OP_BETWEEN ? "Between (first value):" : op == GX_OP_GT ? "Greater than:" : op == GX_OP_LT ? "Less than:" : "Equal to:", a, GX_RULE_TEXT - 1) || !a[0]) return 0;
  if (op == GX_OP_BETWEEN) {
    if (!AskText("and (second value):", b) || !b[0]) return 0;
    if (gx_grid_reads_as_number(a) != gx_grid_reads_as_number(b)) { Notice("Give two numbers or two words."); return 0; }
  }
  rule->op = (gx_u8)op; strcpy(rule->a, a); strcpy(rule->b, b);
  return 1;
}

static void Conditional(void) {
  static char *item[7] = { "Greater Than...", "Less Than...", "Between...", "Equal To...", "Text Contains...", "Remove the rules here", "Remove all rules on this sheet" };
  static char title[48]; static gx_crule rule; int i, k, fill = 0, ink = 0;
  if (!grid || message) return;
  if (editing) Commit();
  for (i = 0; i < 7; i++) pickItem[i] = item[i];
  sprintf(title, "Conditional Formatting (%u on sheet)", (unsigned)sheet->cond.n);
  k = Pick(title, 7);
  if (k < 0) return;
  if (k >= 5) {
    if (!sheet->cond.n) { SysBeep(); return; }
    MarkSel();
    if (k == 6) sheet->cond.n = 0;
    else {                                                     /* only the selected cells lose their rules */
      i = gx_rules_remove(&sheet->cond, R1(), C1(), R2(), C2());
      if (i < 0) { Notice("Too many rules to split."); return; }
      if (!i) { SysBeep(); return; }
    }
    Shown(); return;
  }
  memset(&rule, 0, sizeof rule);
  if (!AskValues(&rule, k)) return;
  pickItem[0] = (char *)"Fill colour..."; pickItem[1] = (char *)"Text colour..."; pickItem[2] = (char *)"Fill and text colour...";
  i = Pick("Show matching cells with", 3);
  if (i < 0) return;
  if (i != 1) { fill = ChooseColor(GX_XF_BG); if (fill < 0) return; }
  if (i != 0) { ink = ChooseColor(GX_XF_FG); if (ink < 0) return; }
  if (!fill && !ink) return;                                 /* a rule that does nothing */
  rule.r1 = R1(); rule.r2 = R2(); rule.c1 = C1(); rule.c2 = C2(); rule.bg = (gx_u8)fill; rule.fg = (gx_u8)ink;
  MarkSel();
  if (gx_rules_add(&sheet->cond, &rule)) { Notice("No room for another rule."); return; }
  Shown();
}

/* ---- column filter ----------------------------------------------------------------------------- */

#define FILT_PAGE 48                              /* values shown at once; the rest are on further pages */
static void CellValueText(gx_u32 r, gx_u16 c, char *out) { CellText(r, c, out, GX_RULE_TEXT); }

/* Replace column col's conditions with `add` (n of them) and show what passes every column. */
static void SetColumnFilter(Block b, int head, gx_u16 col, const gx_crule *add, int n) {
  gx_u32 i, keep = 0, r1, r2; int k, same;
  same = sheet->filt.n && sheet->filt.v[0].r1 == b.r1 && sheet->filt.v[0].r2 == b.r2;   /* one list at a time */
  if (same) { for (i = 0; i < sheet->filt.n; i++) if (sheet->filt.v[i].c1 != col) keep++; }
  if (keep + n > GX_MAX_RULES) { Notice("Too many filter conditions."); return; }
  MarkSel();
  r1 = b.r1; r2 = b.r2;
  if (!same) { if (sheet->filt.n) { if (sheet->filt.v[0].r1 < r1) r1 = sheet->filt.v[0].r1; if (sheet->filt.v[0].r2 > r2) r2 = sheet->filt.v[0].r2; } gx_grid_clear_filters(sheet); }
  for (i = 0, keep = 0; i < sheet->filt.n; i++) if (sheet->filt.v[i].c1 != col) sheet->filt.v[keep++] = sheet->filt.v[i];
  sheet->filt.n = keep;
  if (!RoomForRows((int)b.r2)) return;
  for (i = b.r1 + head; i <= b.r2; i++) if (sheet->rowh[i] & GX_FILTERED) sheet->rowh[i] &= (gx_u16)~(GX_HIDDEN | GX_FILTERED);
  for (k = 0; k < n; k++) if (gx_rules_add(&sheet->filt, &add[k])) { Notice("Too many filter conditions."); break; }
  if (gx_grid_apply_filters(grid, sheet)) SysBeep();
  selR = ancR = b.r1; selC = ancC = col;
  RowsTouched(r1, r2);
  EnsureSelVisible();
}

/* Allocated while the filter list is open. A column has at most NROWS different values. */
typedef struct { char val[NROWS][GX_RULE_TEXT], line[FILT_PAGE][GX_RULE_TEXT + 4], off[NROWS]; gx_crule rules[NROWS]; } FiltList;

static void FilterList(FiltList *f) {
  static char title[56];
  static gx_crule rule, two[2];
  static char *op[5] = { "Greater Than...", "Less Than...", "Between...", "Equal To...", "Text Contains..." };
  Block b; const gx_tbl *t; int head = 1, n = 0, i, k, at, page = 0, first, shown, m; gx_u32 r, j; gx_u16 col; char text[GX_RULE_TEXT];
  if (editing) Commit();
  col = selC;
  if (R2() - R1() == NROWS - 1) { ancR = selR; ancC = selC; }             /* a column picked by its letter */
  if (sheet->filt.n && selR >= sheet->filt.v[0].r1 && selR <= sheet->filt.v[0].r2) {      /* the list already being filtered */
    b.r1 = sheet->filt.v[0].r1; b.r2 = sheet->filt.v[0].r2; b.c1 = b.c2 = col; head = !sheet->filt.v[0].fg;
  } else {
    b = DataBlock();
    t = gx_sheet_table_at(sheet, b.r1, b.c1);
    if (t && (t->flags & GX_TB_TOTAL) && b.r2 == t->r2) b.r2--;
    if (t && b.r1 == t->r1) head = (t->flags & GX_TB_HEADER) != 0;
  }
  if (col < b.c1 || col > b.c2 || b.r2 < b.r1 + head) { Notice("Put the cursor in a column of a list."); return; }
  for (r = b.r1 + head; r <= b.r2; r++) {                        /* the different values in the column */
    CellValueText(r, col, text);
    for (i = 0; i < n && !(Holds(f->val[i], text) && strlen(f->val[i]) == strlen(text)); i++) ;
    if (i == n) strcpy(f->val[n++], text);
  }
  memset(f->off, 0, sizeof f->off);
  for (j = 0; j < sheet->filt.n; j++) if (sheet->filt.v[j].c1 == col && sheet->filt.v[j].op == GX_OP_NOT)
    for (i = 0; i < n; i++) if (Holds(f->val[i], sheet->filt.v[j].a) && strlen(f->val[i]) == strlen(sheet->filt.v[j].a)) f->off[i] = 1;
  at = 0;
  for (;;) {
    m = 4;
    pickItem[0] = (char *)"Apply ticks"; pickItem[1] = (char *)"Condition..."; pickItem[2] = (char *)"Show all"; pickItem[3] = (char *)"Tick none";
    if (n > FILT_PAGE) { pickItem[m++] = (char *)"< Back"; pickItem[m++] = (char *)"More >"; }
    first = page * FILT_PAGE; shown = n - first < FILT_PAGE ? n - first : FILT_PAGE;
    for (i = 0; i < shown; i++) { sprintf(f->line[i], "%c %s", f->off[first + i] ? '-' : '+', f->val[first + i][0] ? f->val[first + i] : "(Blanks)"); pickItem[m + i] = f->line[i]; }
    if (n > FILT_PAGE) sprintf(title, "Filter column %c (values %d-%d of %d)", 'A' + col, first + 1, first + shown, n);
    else sprintf(title, "Filter column %c", 'A' + col);
    pickStart = at;
    k = Pick(title, m + shown);
    if (k < 0) return;
    at = k;
    if (k >= m) { f->off[first + k - m] = !f->off[first + k - m]; continue; }
    if (k == 3) { memset(f->off, 1, sizeof f->off); continue; }
    if (k == 4) { if (page) page--; continue; }
    if (k == 5) { if ((page + 1) * FILT_PAGE < n) page++; continue; }
    break;
  }
  memset(&rule, 0, sizeof rule);
  rule.r1 = b.r1; rule.r2 = b.r2; rule.c1 = rule.c2 = col; rule.fg = (gx_u8)!head;
  if (k == 2) { SetColumnFilter(b, head, col, NULL, 0); return; }
  if (k == 0) {
    for (i = 0, m = 0; i < n; i++) if (f->off[i]) { f->rules[m] = rule; f->rules[m].op = GX_OP_NOT; strcpy(f->rules[m].a, f->val[i]); m++; }
    SetColumnFilter(b, head, col, f->rules, m);
    return;
  }
  for (m = 0; m < 2; m++) {                                        /* one condition, or two joined by and / or */
    for (i = 0; i < 5; i++) pickItem[i] = op[i];
    k = Pick(m ? "... and the second condition" : "Show rows where the value is", 5);
    if (k < 0) return;
    two[m] = rule;
    if (m) two[1].bg = two[0].bg;                                   /* the joiner chosen below */
    if (!AskValues(&two[m], k)) return;
    if (m) break;
    pickItem[0] = (char *)"Apply"; pickItem[1] = (char *)"And a second condition..."; pickItem[2] = (char *)"Or a second condition...";
    k = Pick("Filter", 3);
    if (k < 0) return;
    if (!k) { SetColumnFilter(b, head, col, two, 1); return; }
    two[0].bg = k == 2 ? GX_FILT_OR : 0;
  }
  k = two[0].bg; two[0].bg = 0; two[1].bg = (gx_u8)k;                  /* the mark sits on the second */
  SetColumnFilter(b, head, col, two, 2);
}

static void FilterColumn(void) {
  FiltList *f;
  if (!grid || message) return;
  if (!(f = (FiltList *)malloc(sizeof(FiltList)))) { Notice("Out of memory."); return; }
  FilterList(f);
  free(f);
}

static void ClearFilter(void) {
  gx_u32 r1, r2;
  if (!grid || message) return;
  if (editing) Commit();
  if (!sheet->filt.n) { SysBeep(); return; }
  MarkSel(); r1 = sheet->filt.v[0].r1; r2 = sheet->filt.v[0].r2;
  gx_grid_clear_filters(sheet); RowsTouched(r1, r2); EnsureSelVisible();
}

/* Borders and vertical alignment are picked the same way. */
static void CellBorders(void) {
  static const char *const name[8] = { "No border", "All borders", "Outside", "Bottom", "Top", "Left", "Right", "Thick bottom" };
  int i, k; gx_u32 r1 = R1(), r2 = R2(); gx_u16 c1 = C1(), c2 = C2();
  if (editing) Commit();
  for (i = 0; i < 8; i++) pickItem[i] = (char *)name[i];
  k = Pick("Borders", 8);
  if (k < 0) return;
  MarkSel();
  if (k < 2 || k == 7) { Restyle(GX_XF_BORDERS, k == 7 ? GX_BD_HEAVY_BOTTOM : k == 1 ? GX_BD_ALL : 0); return; }
  LookAt();
  if (k == 2 || k == 4) gx_grid_restyle(grid, sheet, r1, c1, r1, c2, GX_XF_EDGE, GX_BD_TOP);
  if (k == 2 || k == 3) gx_grid_restyle(grid, sheet, r2, c1, r2, c2, GX_XF_EDGE, GX_BD_BOTTOM);
  if (k == 2 || k == 5) gx_grid_restyle(grid, sheet, r1, c1, r2, c1, GX_XF_EDGE, GX_BD_LEFT);
  if (k == 2 || k == 6) gx_grid_restyle(grid, sheet, r1, c2, r2, c2, GX_XF_EDGE, GX_BD_RIGHT);
  LookDone(0);
}

static void CellVAlign(void) {
  static const char *const name[3] = { "Top", "Middle", "Bottom" };
  int i, k;
  if (editing) Commit();
  for (i = 0; i < 3; i++) pickItem[i] = (char *)name[i];
  k = Pick("Vertical Alignment", 3);
  if (k < 0) return;
  MarkSel();
  Restyle(GX_XF_VALIGN, (gx_u32)(k + GX_VA_TOP));
}

/* Each line shows what the format looks like. The last one asks for a format code. */
#define NFMT 18
static void NumberFormat(void) {
  static const char *const label[NFMT] = { "General", "Number  1234.50", "Comma  1,234.50", "Comma  (1,234.50)", "Comma  red (1,234.50)",
    "Currency  $1,234.50", "Currency  ($1,234.50)", "Accounting  $  1,234.50", "Percent  12%", "Percent  12.34%",
    "Date  1/31/2025", "Date  Jan 31, 2025", "Date  31-Jan-2025", "Date  2025-01-31", "Time  14:30", "Time  2:30 PM", "Date and time", "Custom..." };
  static const char *const code[NFMT - 1] = { "General", "0.00", "#,##0.00", "#,##0.00_);(#,##0.00)", "#,##0.00_);[Red](#,##0.00)",
    "$#,##0.00", "$#,##0.00_);($#,##0.00)", "_($* #,##0.00_);_($* (#,##0.00);_($* \"-\"??_);_(@_)", "0%", "0.00%",
    "m/d/yyyy", "mmm d, yyyy", "d-mmm-yyyy", "yyyy-mm-dd", "h:mm", "h:mm AM/PM", "m/d/yyyy h:mm" };
  static char custom[FIND_MAX];
  int i, k;
  if (editing) Commit();
  for (i = 0; i < NFMT; i++) pickItem[i] = (char *)label[i];
  k = Pick("Number Format", NFMT);
  if (k < 0) return;
  if (k == NFMT - 1) {
    const gx_gcell *cell = gx_sheet_cell(sheet, selR, selC);
    custom[0] = 0;
    if (cell) strncat(custom, grid->fmts[grid->xfs[cell->xf].numfmt], FIND_MAX - 1);
    if (!AskText("Format code (0 # , . $ % m d y h):", custom) || !custom[0]) return;
  }
  MarkSel();
  SetFormat(k == NFMT - 1 ? custom : code[k]);
}

static void HandleMenu(int item) {
  int menu = (int)(lastEvent.wmTaskData >> 16);      /* AskSave runs its own event loop: copy first */
  /* with no document open the other commands would use a document that is not there, which hangs the machine */
  if (!docWindow && item != file_New && item != file_Open && item != file_OpenDlg && item != file_Quit && item != apple_About) { SysBeep(); HiliteMenu(0, menu); return; }
  if (item == 600) {                                 /* Number Format */
    if (grid && !message) NumberFormat();
    HiliteMenu(0, menu); return;
  }
  if (item == 315 || item == 316) {
    if (grid && !message) SetSize(item == 315);
    HiliteMenu(0, menu); return;
  }
  if (item >= 611 && item <= 614) {
    if (grid && !message) { if (item == 613) CellBorders(); else if (item == 614) CellVAlign(); else CellColor(item == 611 ? GX_XF_FG : GX_XF_BG); }
    HiliteMenu(0, menu); return;
  }
  if (item == 414 || item == 415 || item == 615 || item == 616) {     /* these mark the document themselves */
    if (item == 414) FilterColumn(); else if (item == 415) ClearFilter(); else if (item == 615) FormatPainter(); else Conditional();
    HiliteMenu(0, menu); return;
  }
  if (Changes(item) && grid && !message) {
    if (editing) Commit();
    if (!(item >= 300 && item <= 303) && !(item >= 506 && item <= 509) && item != 253 && item != 265) MarkSel();     /* inserting, deleting and pasting mark what they change */
  }
  switch (item) {
    case 610: Restyle(GX_XF_FACE, GF_STRIKE); break;
    case 710: pn_toggle(docWindow, DOC_TOP); if (docWindow) RedrawAll(); break;
    case 250: Undo(0); break;
    case 500: Restyle(GX_XF_INDENT, 1); break;
    case 501: Restyle(GX_XF_INDENT, 0); break;
    case 502: Merge(1); break;
    case 503: Merge(0); break;
    case 504: Unmerge(); break;
    case 505: FormatAsTable(); break;
    case 506: ShiftCells(1, 1); break;
    case 507: ShiftCells(0, 1); break;
    case 508: ShiftCells(1, 0); break;
    case 509: ShiftCells(0, 0); break;
    case 510: FillBack(0); break;
    case 511: FillBack(1); break;
    case 512: Series(); break;
    case 513: ClearCells(1); break;
    case 514: ClearCells(0); break;
    case 530: case 531: case 532: case 533: case 534: case 535: case 536: case 537: CellStyle(item - 530); break;
    case 520: CustomSort(); break;
    case 521: ToggleStrip(&showRul, 521); break;
    case 522: ToggleStrip(&showBar, 522); break;
    case 523: AskZoom(); break;
    case 524: SetZoom(100); break;
    case 525: ZoomToSelection(); break;
    case 266: Undo(1); break;
    case file_New:     if (MayDiscard()) { NewSheet(); ShowGrid(); } break;
    case file_Open:    if (MayDiscard()) { LoadGrid(SAMPLE_PATH); ShowGrid(); } break;
    case file_OpenDlg: if (MayDiscard() && OpenWithDialog()) ShowGrid(); break;
    case 251: DoCut(); break;
    case 252: DoCopy(); break;
    case 253: DoPaste(); break;
    case 254: ClearSelection(); break;
    case 260: DoFill(0); break;
    case 264: DoFill(1); break;
    case 270: Restyle(GX_XF_FACE, GF_BOLD); break;
    case 271: Restyle(GX_XF_FACE, GF_ITALIC); break;
    case 272: Restyle(GX_XF_FACE, GF_UNDERLINE); break;
    case 273: case 274: case 275: case 276: Restyle(GX_XF_HALIGN, (gx_u32)(item - 273)); break;
    case 280: SetFormat("General"); break;
    case 720: SetFormat("_($* #,##0.00_);_($* (#,##0.00);_($* \"-\"??_);_(@_)"); break;
    case 721: SetFormat("m/d/yyyy"); break;
    case 722: SetFormat("h:mm AM/PM"); break;
    case 281: SetFormat("0.00"); break;
    case 282: SetFormat("#,##0.00"); break;
    case 283: SetFormat("$#,##0.00"); break;
    case 284: SetFormat("0%"); break;
    case 285: Decimals(1); break;
    case 286: Decimals(-1); break;
    case 300: Shift(0, 1L); break;
    case 301: Shift(1, 1L); break;
    case 302: Shift(0, -1L); break;
    case 303: Shift(1, -1L); break;
    case 304: Resize(1, 16, 0); break;
    case 305: Resize(1, -16, 0); break;
    case 306: Resize(0, 2, 0); break;
    case 307: Resize(0, -2, 0); break;
    case 308: AutoSum(); break;
    case 400: Sort(0); break;
    case 401: Sort(1); break;
    case 402: if (grid) { if (editing) Commit(); BusyIfLarge(); gx_grid_recalc(grid); RedrawAll(); } break;
    case 403: manualCalc = !manualCalc; CheckMItem(manualCalc, 403); if (grid && !manualCalc) Changed(); break;
    case 404: showFormulas = !showFormulas; CheckMItem(showFormulas, 404); RedrawAll(); break;
    case 410: DoFind(); break;
    case 411: FindNext(); break;
    case 412: DoGoTo(); break;
    case 413: DoReplace(); break;
    case 265: PasteValues(); break;
    case 277: quiet = 1; Restyle(GX_XF_WRAP, 0); quiet = 0; ancC = selC; AutoFit(0); break;
    case 309: Hide(0); break;
    case 310: Hide(1); break;
    case 311: Unhide(0); break;
    case 312: Unhide(1); break;
    case 313: AutoFit(0); break;
    case 314: AutoFit(1); break;
    case 480: case 481: case 482: case 483: case 484: case 485: case 486: case 487: SheetCommand(item); break;
    case 490: Freeze(selR, selC); break;
    case 491: Freeze(1, 0); break;
    case 492: Freeze(0, 1); break;
    case 493: Freeze(0, 0); break;
    case 420: PickFunction(-1); break;
    case 421: case 422: case 423: case 424: case 425: case 426: case 427: PickFunction(item - 421); break;
    case 432: DefineName(); break;
    case 433: NameManager(); break;
    case 434: UseName(); break;
    case 435: NamesFromSelection(); break;
    case 405: AdvancedFilter(); break;
    case 406: case 553: RemoveDups(); break;
    case 407: TextToColumns(); break;
    case 408: Validation(); break;
    case 540: Properties(); break;
    case 541: HeaderFooter(); break;
    case 542: Options(); break;
    case 550: InsertTable(); break;
    case 551: TableName(); break;
    case 552: ResizeTable(); break;
    case 554: ConvertTable(); break;
    case 555: case 556: case 557: case 558: case 559: case 560: TableOption(item - 555); break;
    case 561: TableStyle(); break;
    case 440: DoFont(-1); break;
    case 442: case 443: case 444: case 445: DoFont(item - 441); break;
    case 450: case 451: case 452: case 453: case 454: case 455: DoSize(sizes[item - 450]); break;
    case 456: DoGrow(1); break;
    case 457: DoGrow(-1); break;
    case file_Save:   DoSave(); break;
    case file_SaveAs: SaveAs(); break;
    case file_Close:  CloseDoc(); break;
    case file_Quit:   if (MayDiscard()) done = 1; break;
    case apple_About:
      if (!MayDiscard()) break;
      FreeGrid();
      message = "GSX-Grids 0.8.2 - part of the GSX Office Suite (MIT).";
      CloseDocWindow();
      OpenDocWindow();
      if (docWindow) RedrawAll();
      break;
    default: break;
  }
  HiliteMenu(0, menu);
}

static const pn_item gridButtons[] = {
  { "", 0, 0, 0, PN_DROP, 84 }, { "", 1, 1, 0, PN_DROP, 100 }, { "", 285, 0, PI_DECMORE }, { "", 286, 0, PI_DECLESS },
  { "B", 270, 1 }, { "I", 271, 0 },
  { "\xB7", 308, 1, 0, PN_RIGHT }, { "", 400, 0, PI_SORT }, { "", 502, 0, PI_MERGE }, { "", 482, 1, PI_SHEET }, { "", 550, 0, PI_TABLE } };
static const char *const cellStyleName[8] = { "Normal", "Title", "Heading", "Good", "Bad", "Neutral", "Input", "Total" };
static const struct { const char *name, *code; int id; } panelFmt[8] = {
  { "General", "General", 280 }, { "Number", "0.00", 281 }, { "Comma", "#,##0.00", 282 }, { "Currency", "$#,##0.00", 283 },
  { "Accounting", "_($* #,##0.00_);_($* (#,##0.00);_($* \"-\"??_);_(@_)", 720 }, { "Percent", "0%", 284 },
  { "Date", "m/d/yyyy", 721 }, { "Time", "h:mm AM/PM", 722 } };

static const gx_xf *PanelXf(void) {
  const gx_gcell *cell;
  if (!docWindow || !grid || message) return NULL;
  cell = gx_sheet_cell(sheet, selR, selC);
  return &grid->xfs[cell ? cell->xf : 0];
}

static int SameColor(int at, int rgb) {
  return rgb < 0 ? at == GX_NOCOLOR : at != GX_NOCOLOR && at < grid->c.npalette && grid->c.palette[at] == rgb;
}

static int PanelPressed(int id) {
  const gx_xf *x = PanelXf();
  if (!x || (id != 270 && id != 271)) return 0;
  return (x->face & (id == 270 ? GF_BOLD : GF_ITALIC)) != 0;
}

/* cells keep the look, not the style's name: name the style that gives this look */
static const char *PanelValue(int drop) {
  const gx_xf *x = PanelXf(); int i;
  if (drop == 1) {
    const char *code = x ? grid->fmts[x->numfmt] : "General";
    for (i = 0; i < 8; i++) if (!strcmp(code, panelFmt[i].code)) return panelFmt[i].name;
    return "Custom";
  }
  if (x) for (i = 1; i < 8; i++)
    if (x->face == csFace[i] && x->size8 == csPt[i] * 8 && x->borders == csBorder[i] && SameColor(x->fg, csFg[i]) && SameColor(x->bg, csBg[i])) return cellStyleName[i];
  return "Normal";
}

static int PanelList(int drop, pn_item *out) {
  int i;
  if (drop == 0) { for (i = 0; i < 8; i++) { out[i].label = cellStyleName[i]; out[i].id = 530 + i; } return 8; }
  for (i = 0; i < 8; i++) { out[i].label = panelFmt[i].name; out[i].id = panelFmt[i].id; }
  out[8].label = "More..."; out[8].id = 600; out[8].gap = 1;
  return 9;
}

/* a panel button or a Control-click menu line: run it as if chosen from the menu bar */
static void PanelCommand(int item) {
  Park();
  lastEvent.wmTaskData = 0x00020000L | (LongWord)item;     /* HandleMenu un-highlights menu 2: harmless */
  HandleMenu(item);
}

int main(void) {
  int event;
  startdesk(640);
  if (!FMStatus()) {                     /* font and size need the Font Manager */
    Handle dp;
    LoadOneTool(0x1B, 0);
    dp = NewHandle(0x100L, userid(), 0xC005, NULL);
    if (!toolerror()) FMStartUp(userid(), (Word)*dp);
  }
  SetSysBar(NewMenuBar(NULL)); SetMenuBar(NULL);   /* fresh bar: a QuitGS launch can leave the last app's menus */
  InitMenus();
  lastEvent.wmTaskMask = 0x1F7FL;   /* not 0x80: a click in the button panel must not take the front from the document */
  ShowCursor();
  pn_init(gridButtons, sizeof gridButtons / sizeof gridButtons[0], PanelPressed, PanelValue, PanelList);
  LoadGrid(SAMPLE_PATH);
  OpenDocWindow();
  if (docWindow) RedrawAll();
  done = 0;
  do {
    Park(); Ready();
    event = TaskMaster(0x076E, &lastEvent);
    pn_idle(event);
    switch (event) {
      case wInSpecial:
      case wInMenuBar:  HandleMenu((int)lastEvent.wmTaskData); break;
      case wInGoAway:   CloseDoc(); break;
      case wInContent:
        if ((GrafPortPtr)lastEvent.wmTaskData == pn_win) { int id = pn_click(lastEvent.where, docWindow); if (id) PanelCommand(id); }
        else ClickInContent();
        break;
      case keyDownEvt:
      case autoKeyEvt:  TypeKey((int)(lastEvent.message & 0xFF), lastEvent.modifiers); break;
      default: break;
    }
    if (docWindow && grid && !message) {          /* a scroll moves only the pixels: redraw what is pinned */
      Rect vis;
      StartDrawing(docWindow);
      GetPortRect(&vis);
      if (vis.h1 != drawnX || vis.v1 != drawnY) ScrollPaint();
    }
  } while (!done);
  SavePrefs();
  CloseDocWindow();
  FreeGrid();
  enddesk();
  return 0;
}
