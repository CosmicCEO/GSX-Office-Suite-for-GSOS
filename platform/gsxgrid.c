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
 * Not yet: merges.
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
#define MAX_FILE    60000L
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
static char clip[CLIP_MAX];           /* what we last put on the Scrap, and where it came from */
static char clipVal[CLIP_MAX];        /* the same cells as their values, for Paste Values */
static int clipValLen = 0;
static gx_u32 cur = 0;                /* which sheet is shown */
static int clipLen = -1;
static gx_u32 clipR = 0;
static gx_u16 clipC = 0;
#define CLIP_XF 512
static gx_u32 clipXf[CLIP_XF];
static int clipCols = 0, clipCells = 0;
static const char *askMsg = "Save changes to this sheet?";
static const char *askLabel[3] = { "Save", "Don't Save", "Cancel" };
static GrafPortPtr askWin = NULL;
static int manualCalc = 0, showFormulas = 0;
#define FIND_MAX 40
static char findText[FIND_MAX + 1], gotoText[FIND_MAX + 1], replText[FIND_MAX + 1];
static const char *textPrompt; static char *textBuf;

static gx_hist hist;                   /* undo and redo */

/* ---- document ----------------------------------------------------------------------------- */

static void FreeGrid(void) {
  if (grid) { gx_grid_free(grid); grid = NULL; sheet = NULL; }
  selR = 0; selC = 0; ancR = 0; ancC = 0; selShown = 0; editing = 0; entryLen = 0; entry[0] = 0;
  dirty = 0; curPath[0] = 0; curIsSample = 0; clipLen = -1;
  gx_hist_clear(&hist);
}

static void LoadGrid(const char *path) {
  FILE *f; unsigned char *buf; size_t n; gx_grid *g = NULL; int rc;
  FreeGrid();
  message = NULL;
  f = fopen(path, "rb");
  if (!f) { message = "Could not open that file."; return; }
  { long size;                                  /* ask for only what the file needs: memory is short */
    if (fseek(f, 0L, SEEK_END) || (size = ftell(f)) < 0 || size > MAX_FILE) size = MAX_FILE;
    rewind(f);
    buf = (unsigned char *)malloc((size_t)size + 1); }
  if (!buf) { fclose(f); message = "Out of memory."; return; }
  n = fread(buf, 1, (size_t)MAX_FILE, f);
  fclose(f);
  rc = gx_grid_load(buf, (gx_u32)n, &g);
  free(buf);
  if (rc != 0 || !g || g->nsheets == 0) { if (g) gx_grid_free(g); message = "This is not a GSX-Grids file."; return; }
  grid = g; sheet = g->sheets[0]; cur = 0;
  gx_grid_recalc(grid);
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

/* Shown text of a cell. Returns the length. */
static int CellText(gx_u32 r, gx_u16 c, char *out, int max) {
  const gx_gcell *cell = gx_sheet_cell(sheet, r, c);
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
  if (cell->type == GC_NUM) return sprintf(out, "%.15g", cell->num);    /* never the formatted text: "1,200" is not a number */
  n = CellText(r, c, out + 1, max - 1);
  if (cell->type == GC_STR) {                       /* a string that would be read back as something else */
    char *end; (void)strtod(out + 1, &end);
    if (out[1] == '=' || out[1] == '\'' || (n > 0 && (*end == 0 || *end == '%'))) { out[0] = '\''; return n + 1; }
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

static void WrapCell(const Rect *b, const char *s, int n, int lh) {
  int i = 0, y = b->v1 + lh - 1, end;
  while (i < n && y < b->v2) {
    end = WrapEnd(s, n, i, b->h2 - b->h1 - 6);
    MoveTo(b->h1 + 3, y); DrawText((Pointer)(s + i), end - i);
    i = end; y += lh;
  }
}

static void Borders(const Rect *b, int kind) {          /* 1: all round, 2: heavy bottom */
  Rect in = *b;
  if (kind == 1) { InsetRect(&in, 1, 1); FrameRect(&in); }
  else { MoveTo(b->h1, b->v2 - 2); LineTo(b->h2 - 1, b->v2 - 2); }
}

/* The cell's background: the white inside it takes the colour. */
static void Fill(const Rect *b, const gx_gcell *cell) {
  Rect in = *b; int bg;
  if (!cell || !cell->xf || cell->xf >= grid->nxfs || grid->xfs[cell->xf].bg == GX_NOCOLOR) return;
  bg = QDColorIn(&grid->c, grid->xfs[cell->xf].bg, 15);
  if (bg == 15) return;
  InsetRect(&in, 1, 1);
  SetPenMode(modeBIC); Dither(15 - bg); PaintRect(&in); SetPenMode(modeCopy); SetSolidPenPat(0);
}

static void DrawCell(gx_u32 r, gx_u16 c) {
  Rect b; char buf[ENTRY_MAX + 2]; int n, w, i, x, face = 0, align = 0; const gx_gcell *cell;
  if (!ColW((int)c) || !RowH((int)r) || Covered(r, c)) return;
  CellRect(r, c, &b);
  EraseRect(&b);
  FrameRect(&b);
  cell = gx_sheet_cell(sheet, r, c);
  if (cell && cell->xf && cell->xf < grid->nxfs && grid->xfs[cell->xf].borders) Borders(&b, grid->xfs[cell->xf].borders);
  if (showFormulas && cell && cell->type == GC_FORMULA) { n = EditText(r, c, buf, ENTRY_MAX); align = 1; }
  else n = CellText(r, c, buf, ENTRY_MAX);
  if (n <= 0) { Fill(&b, cell); return; }
  if (cell && cell->xf < grid->nxfs) { face = grid->xfs[cell->xf].face; if (!align) align = grid->xfs[cell->xf].halign; }
  if (!align) align = IsNumeric(cell) ? 3 : 1;
  CellFont(cell && cell->xf < grid->nxfs ? &grid->xfs[cell->xf] : NULL);
  SetTextFace(face & ~GF_UNDERLINE);
  if (cell && cell->xf < grid->nxfs && (grid->xfs[cell->xf].valign & GX_WRAP) && !IsNumeric(cell)) {
    WrapCell(&b, buf, n, LineH(cell));
    SetTextFace(0); UseFont(0, 0);
    Fill(&b, cell);
    return;
  }
  w = 0;
  for (i = 0; i < n; i++) {                                   /* clip to the cell */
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
    int in = 8 * (int)((grid->xfs[cell->xf].valign & GX_INDENT_MASK) >> GX_INDENT_SHIFT);
    if (in && w + in < b.h2 - b.h1 - 4) x += align == 3 ? -in : in;
  }
  MoveTo(x, b.v2 - 3);
  DrawText((Pointer)buf, i);
  SetTextFace(0);
  if (face & GF_UNDERLINE) { MoveTo(x, b.v2 - 2); LineTo(x + w, b.v2 - 2); }
  UseFont(0, 0);
  if (cell && cell->xf < grid->nxfs && grid->xfs[cell->xf].fg != GX_NOCOLOR) {   /* black pixels take the text colour */
    int fg = QDColorIn(&grid->c, grid->xfs[cell->xf].fg, 0);
    if (fg) { Rect t; SetRect(&t, x, b.v1 + 1, x + w, b.v2 - 1); SetPenMode(modeOR); Dither(fg); PaintRect(&t); SetPenMode(modeCopy); SetSolidPenPat(0); }
  }
  Fill(&b, cell);
}

static void DrawHeaders(void) {
  Rect b; int r, c, pass; char t[8];
  SetRect(&b, orgX, orgY + BAR_SHOWN, orgX + 640, orgY + TOP_Y); EraseRect(&b);   /* the gap under the entry bar */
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
  for (pass = 0; pass < 2; pass++)                             /* scrolling ones first, frozen ones over them */
    for (c = 0; c < NCOLS; c++) {
      if ((c < FrozenC()) != pass || !ColW(c)) continue;
      b.v1 = TOP_Y + orgY; b.v2 = b.v1 + HDR_H + 1; b.h1 = colX[c] + (pass ? orgX : 0); b.h2 = b.h1 + ColW(c) + 1;
      EraseRect(&b); FrameRect(&b);
      t[0] = (char)('A' + c); t[1] = 0;
      MoveTo((b.h1 + b.h2) / 2 - 3, b.v2 - 3); DrawText((Pointer)t, 1);
    }
  for (pass = 0; pass < 2; pass++)
    for (r = 0; r < NROWS; r++) {
      int n;
      if ((r < FrozenR()) != pass || !RowH(r)) continue;
      b.v1 = rowY[r] + (pass ? orgY : 0); b.v2 = b.v1 + RowH(r) + 1; b.h1 = orgX; b.h2 = orgX + HDR_W + 1;
      EraseRect(&b); FrameRect(&b);
      n = sprintf(t, "%d", r + 1);
      MoveTo(orgX + HDR_W - 4 - n * 6, b.v2 - 3); DrawText((Pointer)t, n);
    }
  SetRect(&b, orgX, TOP_Y + orgY, orgX + HDR_W + 1, TOP_Y + orgY + HDR_H + 1); EraseRect(&b); FrameRect(&b);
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
  if (editing) {
    DrawEntry(bar.h1 + 40, bar.h2 - 4, bar.v2 - 4);
  } else {
    char buf[ENTRY_MAX + 2]; int k = EditText(selR, selC, buf, ENTRY_MAX);
    DrawText((Pointer)buf, k);
  }
}

static void DrawContents(void) {
  Rect r; int i, j;
  curFont = -1; UseFont(0, 0);
  GetPortRect(&r);
  EraseRect(&r);
  selShown = 0;
  if (!grid || message) {
    MoveTo(r.h1 + 10, r.v1 + 24);
    { const char *m = message ? message : "No grid open."; DrawText((Pointer)m, (int)strlen(m)); }
    return;
  }
  Layout();
  orgX = r.h1; orgY = r.v1;
  { int pass;                                                   /* scrolling cells, frozen rows, frozen columns, corner */
    for (pass = 0; pass < 4; pass++) for (i = 0; i < NROWS; i++) {
      if ((i < FrozenR()) != (pass == 1 || pass == 3)) continue;
      for (j = 0; j < NCOLS; j++) {
        Rect b;
        if ((j < FrozenC()) != (pass >= 2)) continue;
        CellRect((gx_u32)i, (gx_u16)j, &b);
        if (b.v2 >= r.v1 && b.v1 <= r.v2 && b.h2 >= r.h1 && b.h1 <= r.h2) DrawCell((gx_u32)i, (gx_u16)j);
      }
    } }
  DrawHeaders();
  DrawBar(&r);
  if (editing) DrawEditCell(); else InvertSelection();
}

static void RedrawAll(void) {
  if (!docWindow) return;
  StartDrawing(docWindow);
  DrawContents();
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
  if (nx < 0) nx = 0;
  if (ny < 0) ny = 0;
  if (nx != vis.h1 || ny != vis.v1) SetContentOrigin(nx, ny, docWindow);
}

static void Select(gx_u32 r, gx_u16 c, int extend) {
  if (!grid) return;
  if (r >= NROWS) r = NROWS - 1;
  if (c >= NCOLS) c = NCOLS - 1;
  if (editing) { editing = 0; entryLen = 0; entry[0] = 0; }
  if (sheet->nmerges) { const gx_merge *m = gx_sheet_merge_at(sheet, r, c); if (m) { r = m->r1; c = m->c1; } }
  SelHide();
  selR = r; selC = c;
  if (!extend) { ancR = r; ancC = c; }
  StartDrawing(docWindow);
  EnsureSelVisible();
  RedrawAll();
}

static void SelectCell(gx_u32 r, gx_u16 c) { Select(r, c, 0); }

/* ---- editing -------------------------------------------------------------------------------- */

/* shortcut: in manual mode a newly typed formula shows nothing until Calculate Now. */
static void Recalc(void) { if (!manualCalc) gx_grid_recalc(grid); }

static void Changed(void) {
  Recalc();
  dirty = 1; editing = 0; entryLen = 0; entry[0] = 0;
  Layout();
  if (docWindow) SetDataSize(DataW(), DataH(), docWindow);
  RedrawAll();
}

/* The cursor place kept with an undo step: sheet, column, row. */
static gx_u32 Place(void) { return (cur << 24) | ((gx_u32)selC << 16) | selR; }
static void Mark(void) {                       /* call before changing the document */
  gx_wbuf w;
  if (!grid) return;
  gx_wb_init(&w);
  if (gx_grid_save(grid, &w) != 0 || w.err) { gx_wb_free(&w); SysBeep(); return; }
  gx_hist_mark(&hist, &w, Place());
}

/* shortcut: saves and reloads the whole document, so big sheets are slow to edit; store changed cells if so. */
static void Undo(int redo) {
  gx_wbuf w; gx_u8 *p; gx_u32 n, at; gx_grid *g = NULL;
  if (!grid || message) return;
  if (editing) { editing = 0; entryLen = 0; entry[0] = 0; RedrawAll(); return; }
  gx_wb_init(&w);
  if (gx_grid_save(grid, &w) != 0 || w.err) { gx_wb_free(&w); SysBeep(); return; }
  if (!gx_hist_step(&hist, redo, &w, Place(), &p, &n, &at)) { SysBeep(); return; }
  if (gx_grid_load(p, n, &g) != 0 || !g) { gx_free(p); SysBeep(); return; }
  gx_free(p);
  SelHide();
  gx_grid_free(grid); grid = g;
  cur = at >> 24; if (cur >= g->nsheets) cur = 0;
  sheet = g->sheets[cur];
  selC = ancC = (gx_u16)((at >> 16) & 0xFF); selR = ancR = at & 0xFFFFUL;
  Changed();
  EnsureSelVisible();
}

static void Commit(void) {
  Mark();
  entry[entryLen] = 0;
  if (gx_grid_set_input(grid, sheet, selR, selC, entry) == 0) dirty = 1;
  else SysBeep();
  Recalc();
  editing = 0; entryLen = 0; entry[0] = 0;
  RedrawAll();
}

static void BeginEdit(int fromCell) {
  if (editing) return;
  ancR = selR; ancC = selC;
  editing = 1; entryLen = 0; entry[0] = 0;
  if (fromCell) entryLen = EditText(selR, selC, entry, ENTRY_MAX);
  entryAt = entryLen;
  SelHide();
  RedrawAll();
}

static void ClearSelection(void) {
  gx_u32 r; gx_u16 c;
  if (!grid) return;
  Mark();
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) {
    gx_gcell *cell = gx_sheet_cell(sheet, r, c);
    if (!cell) continue;
    if (cell->xf) gx_grid_set_string(grid, sheet, r, c, ""), gx_sheet_cell(sheet, r, c)->type = GC_BLANK;   /* keep the format */
    else gx_sheet_clear(sheet, r, c);
  }
  Changed();
}

/* The selection as tab-separated lines. Returns 0 if it does not fit. */
static int DoCopy(void) {
  gx_u32 r; gx_u16 c; int n = 0;
  if (!grid) return 0;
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
  Changed();
}

static void DoCut(void) { if (DoCopy()) ClearSelection(); }

static void DoFill(int right) {
  gx_u32 r; gx_u16 c;
  if (!grid) return;
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) {
    if (right) { if (c > C1()) gx_grid_copy_cell(grid, sheet, r, C1(), r, c); }
    else if (r > R1()) gx_grid_copy_cell(grid, sheet, R1(), c, r, c);
  }
  Changed();
}

static void Restyle(int what, gx_u32 value) {
  if (!grid) return;
  if (gx_grid_restyle(grid, sheet, R1(), C1(), R2(), C2(), what, value) != 0) SysBeep();
  Changed();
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

static void Shift(int columns, long sign) {
  gx_u32 at = columns ? (gx_u32)C1() : R1(), count = columns ? (gx_u32)(C2() - C1()) + 1 : R2() - R1() + 1;
  if (!grid) return;
  if (gx_grid_shift(grid, sheet, columns, at, sign * (long)count) != 0) SysBeep();
  Changed();
}

static void Resize(int columns, int delta) {
  int i, px;
  if (!grid) return;
  if (columns) {
    for (i = C1(); i <= C2(); i++) {
      px = RawColW(i) + delta; if (px < 16) px = 16; if (px > 240) px = 240;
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
      px = RawRowH(i) + delta; if (px < 12) px = 12; if (px > 40) px = 40;
      sheet->rowh[i] = (gx_u16)(px * 8);
    }
  }
  Changed();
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
  ancR = selR; ancC = selC;
  gx_grid_set_input(grid, sheet, selR, selC, text);
  Changed();
}

/* Sorts the selected rows; the active cell's column is the key. */
static void Sort(int descending) {
  if (!grid) return;
  if (R1() == R2() || gx_grid_sort(grid, sheet, R1(), C1(), R2(), C2(), selC, descending) != 0) { SysBeep(); return; }
  dirty = 1; Changed();
}

static void DoFont(int which) {               /* -1: back to the default font and size */
  int idx = 0;
  if (!grid) return;
  if (which < 0) Restyle(GX_XF_SIZE, 80);
  else idx = gx_common_add_font(&grid->c, famName[which]);
  if (idx >= 0) Restyle(GX_XF_FONT, (gx_u32)idx);
}

static const int sizes[6] = { 9, 10, 12, 14, 18, 24 };
static void DoSize(int pt) {
  int i;
  if (!grid) return;
  Layout();
  for (i = (int)R1(); i <= (int)R2(); i++) if (RawRowH(i) < pt + 3) Resize(0, pt + 3 - RawRowH(i));   /* make room */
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

/* Starts (or extends) a formula with "NAME(". */
static const char *funcName[12] = { "SUM", "AVERAGE", "MIN", "MAX", "COUNT", "IF", "ROUND", "ABS", "VLOOKUP", "LEFT", "LEN", "TODAY" };
static void InsertFunction(int which) {
  const char *n = funcName[which];
  if (!grid || message) return;
  if (!editing) { BeginEdit(0); entry[entryLen++] = '='; entry[entryLen] = 0; entryAt = entryLen; }
  if (entryLen + (int)strlen(n) + 2 >= ENTRY_MAX) { SysBeep(); return; }
  { int k = (int)strlen(n);                        /* at the caret */
    memmove(entry + entryAt + k + 1, entry + entryAt, (size_t)(entryLen - entryAt + 1));
    memcpy(entry + entryAt, n, (size_t)k); entry[entryAt + k] = '(';
    entryAt += k + 1; entryLen += k + 1; }
  RefreshBar();
}

/* ---- find and go to -------------------------------------------------------------------------- */

static void TextContents(void) {
  MoveTo(14, 16); DrawText((Pointer)textPrompt, (int)strlen(textPrompt));
  { Rect r; SetRect(&r, 12, 24, 308, 40); EraseRect(&r); FrameRect(&r); }
  MoveTo(16, 36); DrawText((Pointer)textBuf, (int)strlen(textBuf)); DrawChar('_');
  MoveTo(14, 58); DrawText((Pointer)"Return: OK    Esc: Cancel", 25);
}

/* One line of typed text. The old value stays until you type: Delete edits it. Returns 1 for OK. */
static int AskText(const char *prompt, char *buf) {
  static ParamList wp; static char title[] = "\pGSX-Grids";
  int result = -1, fresh = 1; GrafPortPtr win;
  textPrompt = prompt; textBuf = buf;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0xC0E4;
  wp.wTitle      = (Pointer)title;
  wp.wDataH = 70; wp.wDataW = 320; wp.wMaxH = 70; wp.wMaxW = 320;
  wp.wPosition.v1 = 60; wp.wPosition.h1 = 150; wp.wPosition.v2 = 138; wp.wPosition.h2 = 480;
  wp.wPlane = (GrafPortPtr)topMost;
  win = NewWindow(&wp);
  if (!win) return 0;
  SetContentDraw((VoidProcPtr)TextContents, win);
  StartDrawing(win); TextContents();
  while (result < 0) {
    int ev = TaskMaster(0x076E, &lastEvent);
    if (FrontWindow() != win) SelectWindow(win);
    if (ev == wInGoAway) result = 0;
    else if (ev == wInSpecial || ev == wInMenuBar) HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
    else if (ev == keyDownEvt || ev == autoKeyEvt) {
      int c = (int)(lastEvent.message & 0xFF), n = (int)strlen(buf);
      if (c == 0x0D) result = 1;
      else if (c == 0x1B) result = 0;
      else {
        if (c == 0x7F || c == 0x08) { if (n) buf[n - 1] = 0; }
        else if (c >= 32 && c < 127) { if (fresh) n = 0; if (n < FIND_MAX) { buf[n] = (char)c; buf[n + 1] = 0; } }
        fresh = 0;
        StartDrawing(win); TextContents();
      }
    }
  }
  CloseWindow(win);
  if (docWindow) StartDrawing(docWindow);
  return result;
}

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

static void DoReplace(void) {
  if (!grid) return;
  if (editing) Commit();
  if (!AskText("Replace every:", findText) || !findText[0] || !AskText("With:", replText)) return;
  Mark();
  if (gx_grid_replace(grid, sheet, findText, replText) > 0) { dirty = 1; Changed(); }
  else SysBeep();
}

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
  while (i <= clipValLen) {
    for (k = 0; i < clipValLen && clipVal[i] != 9 && clipVal[i] != 13 && k < ENTRY_MAX; ) one[k++] = clipVal[i++];
    one[k] = 0;
    if (r < NROWS && c < NCOLS) gx_grid_set_input(grid, sheet, r, c, one);
    if (i >= clipValLen) break;
    if (clipVal[i++] == 9) c++; else { c = selC; r++; }
  }
  Changed();
}

static void ShowSheet(gx_u32 n) {
  if (!grid || n >= grid->nsheets) { SysBeep(); return; }
  if (editing) Commit();
  SelHide();
  cur = n; sheet = grid->sheets[n]; selR = 0; selC = 0; ancR = 0; ancC = 0;
  Layout();
  if (docWindow) { SetDataSize(DataW(), DataH(), docWindow); SetContentOrigin(0, 0, docWindow); }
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
  SetContentOrigin(0, 0, docWindow);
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
  int i;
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
  dirty = 1; Changed();
}

static void Unhide(int columns) {
  gx_u32 i;
  if (!grid) return;
  if (columns) for (i = 0; i < NCOLS; i++) sheet->colw[i] &= (gx_u16)~GX_HIDDEN;
  else for (i = 0; i < sheet->nrowh; i++) sheet->rowh[i] &= (gx_u16)~GX_HIDDEN;
  dirty = 1; Changed();
}

/* Columns as wide as their longest shown text; rows as tall as their largest font or their wrapped lines. */
static void AutoFit(int columns) {
  int r, c, k, n; char buf[ENTRY_MAX + 2];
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
    if (!RoomForRows((int)R2())) return;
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
      sheet->rowh[r] = (gx_u16)((tall > 120 ? 120 : tall) * 8);
    }
  }
  curFont = -1; UseFont(0, 0);
  dirty = 1; Changed();
}

/* ---- cells: indent, merge, styles, shifting, filling, clearing, sorting, zoom -------------- */

static void FillBack(int right) {               /* Fill Up (right = 0) or Fill Left */
  gx_u32 r; gx_u16 c;
  if (!grid) return;
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) {
    if (right) { if (c < C2()) gx_grid_copy_cell(grid, sheet, r, C2(), r, c); }
    else if (r < R2()) gx_grid_copy_cell(grid, sheet, R2(), c, r, c);
  }
  Changed();
}

static void Series(void) {
  if (!grid) return;
  if ((R1() == R2() && C1() == C2()) || gx_grid_fill_series(grid, sheet, R1(), C1(), R2(), C2(), R2() > R1()) != 0) { SysBeep(); return; }
  Changed();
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
  Changed();
}

static void Unmerge(void) {
  if (!grid) return;
  if (!gx_grid_unmerge(sheet, R1(), C1(), R2(), C2())) { SysBeep(); return; }
  Changed();
}

static void ShiftCells(int down, int insert) {
  if (!grid) return;
  if (gx_grid_shift_cells(grid, sheet, R1(), C1(), R2(), C2(), down, insert) != 0) { SysBeep(); return; }
  Changed();
}

static void ClearCells(int contents) {          /* Clear All (contents too) or Clear Formats */
  gx_u32 r; gx_u16 c;
  if (!grid) return;
  gx_grid_unmerge(sheet, R1(), C1(), R2(), C2());
  for (r = R1(); r <= R2(); r++) for (c = C1(); c <= C2(); c++) {
    gx_gcell *x = gx_sheet_cell(sheet, r, c);
    if (!x) continue;
    if (contents || x->type == GC_BLANK) gx_sheet_clear(sheet, r, c); else x->xf = 0;
  }
  Changed();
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

static void CellStyle(int which) {              /* Normal, Title, Heading, Good, Bad, Neutral, Input, Total */
  static const int face[8] = { 0, GF_BOLD, GF_BOLD, 0, 0, 0, 0, GF_BOLD }, pt[8] = { 10, 14, 10, 10, 10, 10, 10, 10 };
  static const int fg[8] = { -1, 0x007, -1, 0x070, 0x700, -1, 0x007, -1 }, bg[8] = { -1, -1, -1, 0x7F7, 0xF77, 0xFF7, 0xFF7, -1 };
  static const int border[8] = { 0, 0, 2, 0, 0, 0, 1, 2 };
  gx_u32 r;
  if (!grid) return;
  if (pt[which] > 10 && RoomForRows((int)R2())) for (r = R1(); r <= R2(); r++) if (RawRowH((int)r) < pt[which] + 3) sheet->rowh[r] = (gx_u16)((pt[which] + 3) * 8);
  Look(R1(), C1(), R2(), C2(), face[which], pt[which], fg[which], bg[which], border[which]);
  Changed();
}

static void FormatAsTable(void) {               /* a heading row and banded rows */
  gx_u32 r;
  if (!grid) return;
  if (R1() == R2()) { SysBeep(); return; }
  Look(R1(), C1(), R1(), C2(), GF_BOLD, 10, -1, 0x7F7, 2);
  for (r = R1() + 1; r <= R2(); r++) Look(r, C1(), r, C2(), 0, 10, -1, (r - R1()) & 1 ? -1 : 0xFF7, 0);
  Changed();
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
  Mark();
  while (n--)                                   /* the sort keeps ties in order: last key first */
    if (gx_grid_sort(grid, sheet, top, C1(), R2(), C2(), col[n], desc[n]) != 0) { SysBeep(); break; }
  dirty = 1; Changed();
}

static void SetZoom(int percent) {
  if (!grid) return;
  if (percent < 75) percent = 75;
  if (percent > 300) percent = 300;
  gzoom = percent;
  curFont = -1;
  Layout();
  if (docWindow) { SetDataSize(DataW(), DataH(), docWindow); SetContentOrigin(0, 0, docWindow); }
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
  if (docWindow) { SetDataSize(DataW(), DataH(), docWindow); SetContentOrigin(0, 0, docWindow); }
  RedrawAll();
}

static void TypeKey(int c, unsigned mods) {
  int ext = (mods & 0x0200) != 0;                  /* Shift */
  if (!grid || message) return;
  if (editing) {
    if (c == 0x0D) { Commit(); SelectCell(selR + 1, selC); return; }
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

static void ClickInContent(void) {
  Point p; int r, c, twice;
  if (!grid || message) return;
  twice = DoubleClick();
  p = lastEvent.where;
  StartDrawing(docWindow);
  GlobalToLocal(&p);
  if (p.v >= orgY && p.v < orgY + BAR_SHOWN) { BeginEdit(1); return; }
  if (p.h < orgX + HDR_W || p.v < orgY + TOP_Y + HDR_H) return;
  if (p.h < orgX + colX[FrozenC()]) p.h -= orgX;
  if (p.v < orgY + rowY[FrozenR()]) p.v -= orgY;
  for (c = 0; c < NCOLS && p.h >= colX[c + 1]; c++) ;
  for (r = 0; r < NROWS && p.v >= rowY[r + 1]; r++) ;
  if (c >= NCOLS || r >= NROWS) return;
  if (twice && (gx_u32)r == selR && (gx_u16)c == selC) { BeginEdit(1); return; }
  if (editing) Commit();
  Select((gx_u32)r, (gx_u16)c, (lastEvent.modifiers & 0x0200) != 0);
}

/* ---- files ---------------------------------------------------------------------------------- */

static int WriteTo(const char *path) {
  gx_wbuf w; FILE *f; size_t n, want;
  gx_wb_init(&w);
  if (gx_grid_save(grid, &w) != 0 || w.err) { gx_wb_free(&w); return 0; }
  f = fopen(path, "wb");
  if (!f) { gx_wb_free(&w); return 0; }
  want = w.len;                       /* gx_wb_free clears the length */
  n = fwrite(w.p, 1, want, f);
  fclose(f);
  gx_wb_free(&w);
  return n == want;
}

static int SaveAs(void) {
  static SFReplyRec reply;
  static char prompt[] = "\pSave GSX-Grids file as:";
  static char defname[] = "\pUntitled";
  char path[130]; int n;
  if (!grid) return 0;
  SFPutFile(100, 50, (Pointer)prompt, (Pointer)defname, 15, &reply);
  if (!reply.good) return 0;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n);
  path[n] = 0;
  if (WriteTo(path)) { strncpy(curPath, path, sizeof curPath - 1); curPath[sizeof curPath - 1] = 0; curIsSample = 0; dirty = 0; return 1; }
  SysBeep();
  return 0;
}

static int DoSave(void) {
  if (!grid) return 1;
  if (curIsSample || curPath[0] == 0) return SaveAs();
  if (!WriteTo(curPath)) { SysBeep(); return 0; }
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
  askWin = NewWindow(&wp);
  if (!askWin) return 0;
  SetContentDraw((VoidProcPtr)AskContents, askWin);
  StartDrawing(askWin); AskContents();
  while (result < 0) {
    int ev = TaskMaster(0x076E, &lastEvent);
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
  SFGetFile(100, 50, (Pointer)prompt, NULL, NULL, &reply);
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
  wp.wPosition.v1 = 25; wp.wPosition.h1 = 10; wp.wPosition.v2 = 188; wp.wPosition.h2 = 630;
  wp.wPlane = (GrafPortPtr)topMost;
  docWindow = NewWindow(&wp);
  if (docWindow) {
    SetContentDraw((VoidProcPtr)DrawContents, docWindow);
    StartDrawing(docWindow);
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
  InsertMenu(NewMenu(">> Styles \\N12\r"
                     "--Normal\\N530\r" "--Title\\N531\r" "--Heading\\N532\r" "--Good\\N533\r" "--Bad\\N534\r"
                     "--Neutral\\N535\r" "--Input\\N536\r" "--Total\\N537V\r" "--Format as Table\\N505\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Cells \\N11\r"
                     "--Indent More\\N500\r" "--Indent Less\\N501V\r"
                     "--Merge & Center\\N502\r" "--Merge Cells\\N503\r" "--Unmerge Cells\\N504V\r"
                     "--Insert, Shift Down\\N506\r" "--Insert, Shift Right\\N507\r" "--Delete, Shift Up\\N508\r" "--Delete, Shift Left\\N509V\r"
                     "--Fill Up\\N510\r" "--Fill Left\\N511\r" "--Fill Series\\N512V\r"
                     "--Clear All\\N513\r" "--Clear Formats\\N514\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> View \\N10\r"
                     "--Formula Bar\\N522\r" "--Ruler\\N521V\r" "--Zoom...\\N523\r" "--100%\\N524\r" "--Zoom to Selection\\N525V\r"
                     "--Freeze at Cell\\N490\r" "--Freeze Top Row\\N491\r" "--Freeze First Column\\N492\r" "--Unfreeze\\N493\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Tabs \\N9\r"
                     "--Next Sheet\\N480\r" "--Previous Sheet\\N481V\r" "--New Sheet\\N482\r" "--Delete Sheet\\N483\r"
                     "--Rename Sheet...\\N484V\r" "--Move Left\\N485\r" "--Move Right\\N486\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Function \\N8\r"
                     "--SUM\\N420\r" "--AVERAGE\\N421\r" "--MIN\\N422\r" "--MAX\\N423\r" "--COUNT\\N424\r" "--IF\\N425\r"
                     "--ROUND\\N426\r" "--ABS\\N427\r" "--VLOOKUP\\N428\r" "--LEFT\\N429\r" "--LEN\\N430\r" "--TODAY\\N431\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Font \\N7\r"
                     "--Default\\N440\r" "--Geneva\\N442\r" "--Times\\N443\r" "--Courier\\N444\r" "--Venice\\N445V\r"
                     "--9 Point\\N450\r" "--10 Point\\N451\r" "--12 Point\\N452\r" "--14 Point\\N453\r" "--18 Point\\N454\r" "--24 Point\\N455V\r"
                     "--Larger\\N456\r" "--Smaller\\N457\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Data \\N6\r"
                     "--Sort A to Z\\N400\r"
                     "--Sort Z to A\\N401\r"
                     "--Custom Sort...\\N520V\r"
                     "--Calculate Now\\N402*Kk\r"
                     "--Manual Calculation\\N403\r"
                     "--Show Formulas\\N404\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Sheet \\N5\r"
                     "--Insert Rows\\N300\r"
                     "--Insert Columns\\N301\r"
                     "--Delete Rows\\N302\r"
                     "--Delete Columns\\N303V\r"
                     "--Wider Column\\N304*]}\r"
                     "--Narrower Column\\N305*[{\r"
                     "--Taller Row\\N306\r"
                     "--Shorter Row\\N307V\r"
                     "--AutoSum\\N308V*==\r"
                     "--Hide Rows\\N309\r"
                     "--Hide Columns\\N310\r"
                     "--Unhide Rows\\N311\r"
                     "--Unhide Columns\\N312V\r"
                     "--AutoFit Row Height\\N313\r"
                     "--AutoFit Column Width\\N314\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Format \\N4\r"
                     "--Bold\\N270*Bb\r"
                     "--Italic\\N271*Ii\r"
                     "--Underline\\N272*Uu\r"
                     "--Align General\\N273\r"
                     "--Align Left\\N274\r"
                     "--Align Center\\N275\r"
                     "--Align Right\\N276\r"
                     "--Wrap Text\\N277V\r"
                     "--General\\N280\r"
                     "--Number\\N281\r"
                     "--Comma\\N282\r"
                     "--Currency\\N283\r"
                     "--Percent\\N284\r"
                     "--More Decimals\\N285\r"
                     "--Fewer Decimals\\N286\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Edit \\N3\r"
                     "--Undo\\N250*Zz\r"
                     "--Redo\\N266V*Yy\r"
                     "--Cut\\N251*Xx\r"
                     "--Copy\\N252*Cc\r"
                     "--Paste\\N253*Vv\r"
                     "--Paste Values\\N265\r"
                     "--Clear\\N254V\r"
                     "--Fill Down\\N260*Dd\r"
                     "--Fill Right\\N264*Rr\r"
                     "--Find...\\N410*Ff\r"
                     "--Find Next\\N411*Gg\r"
                     "--Replace All...\\N413*Hh\r"
                     "--Go To...\\N412\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>  File \\N2\r"
                     "--New\\N263*Nn\r"
                     "--Open...\\N259*Oo\r"
                     "--Open Sample\\N258\r"
                     "--Save\\N261*Ss\r"
                     "--Save As...\\N262\r"
                     "--Close\\N255V*Ww\r"
                     "--Quit\\N256*Qq\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>@\\XN1\r"
                     "--About GSX-Grids\\N257V\r"
                     ".\r"), 0);
  CheckMItem(1, 522);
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
      || (item >= 500 && item <= 516) || (item >= 530 && item <= 537);
}

static void HandleMenu(int item) {
  int menu = (int)(lastEvent.wmTaskData >> 16);      /* AskSave runs its own event loop: copy first */
  if (Changes(item) && grid && !message) { if (editing) Commit(); Mark(); }
  switch (item) {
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
    case 304: Resize(1, 16); break;
    case 305: Resize(1, -16); break;
    case 306: Resize(0, 2); break;
    case 307: Resize(0, -2); break;
    case 308: AutoSum(); break;
    case 400: Sort(0); break;
    case 401: Sort(1); break;
    case 402: if (grid) { if (editing) Commit(); gx_grid_recalc(grid); RedrawAll(); } break;
    case 403: manualCalc = !manualCalc; CheckMItem(manualCalc, 403); if (grid && !manualCalc) Changed(); break;
    case 404: showFormulas = !showFormulas; CheckMItem(showFormulas, 404); RedrawAll(); break;
    case 410: DoFind(); break;
    case 411: FindNext(); break;
    case 412: DoGoTo(); break;
    case 413: DoReplace(); break;
    case 265: PasteValues(); break;
    case 277: Restyle(GX_XF_WRAP, 0); ancC = selC; AutoFit(0); break;
    case 309: Hide(0); break;
    case 310: Hide(1); break;
    case 311: Unhide(0); break;
    case 312: Unhide(1); break;
    case 313: AutoFit(0); break;
    case 314: AutoFit(1); break;
    case 480: case 481: case 482: case 483: case 484: case 485: case 486: SheetCommand(item); break;
    case 490: Freeze(selR, selC); break;
    case 491: Freeze(1, 0); break;
    case 492: Freeze(0, 1); break;
    case 493: Freeze(0, 0); break;
    case 420: case 421: case 422: case 423: case 424: case 425: case 426: case 427: case 428: case 429: case 430: case 431:
      InsertFunction(item - 420); break;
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
      message = "GSX-Grids 0.6 - part of the GSX Office Suite (MIT).";
      CloseDocWindow();
      OpenDocWindow();
      if (docWindow) RedrawAll();
      break;
    default: break;
  }
  HiliteMenu(0, menu);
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
  lastEvent.wmTaskMask = 0x1FFFL;
  ShowCursor();
  LoadGrid(SAMPLE_PATH);
  OpenDocWindow();
  if (docWindow) RedrawAll();
  done = 0;
  do {
    event = TaskMaster(0x076E, &lastEvent);
    switch (event) {
      case wInSpecial:
      case wInMenuBar:  HandleMenu((int)lastEvent.wmTaskData); break;
      case wInGoAway:   CloseDoc(); break;
      case wInContent:  ClickInContent(); break;
      case keyDownEvt:
      case autoKeyEvt:  TypeKey((int)(lastEvent.message & 0xFF), lastEvent.modifiers); break;
      default: break;
    }
    if (docWindow && grid && !message) {          /* a scroll moves only the pixels: redraw what is pinned */
      Rect vis;
      StartDrawing(docWindow);
      GetPortRect(&vis);
      if (vis.h1 != orgX || vis.v1 != orgY) RedrawAll();
    }
  } while (!done);
  CloseDocWindow();
  FreeGrid();
  enddesk();
  return 0;
}
