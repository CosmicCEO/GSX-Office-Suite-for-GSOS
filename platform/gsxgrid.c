/* GSX-Grids: the spreadsheet front end for the GSX Office Suite. Opens a GSX-Grids file with the portable core,
 * shows a sheet with column letters and row numbers, lets you pick a cell, type a value or formula, and saves.
 *
 * v0.1: scrolling grid, cell selection by click and arrow keys, entry bar (type to replace, Return or F2-style
 * Return to edit the current contents), recalculation, Cut/Copy/Paste/Clear of a single cell through the Scrap
 * Manager, Open (sample or Standard File), Save and Save As. Fixed 64 px columns and 12 px rows.
 * Not yet: column widths, number-format commands, ranges, merges, sort, multiple sheets, undo.
 *
 * Written against the ORCA/C 2.3 Toolbox headers; same program shape as gsxview.c. Untested on a device until
 * run in an emulator (see docs/on-device-notes.md for the results so far). */

#include <orca.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

#include "gsx_grid.h"

#define apple_About  257
#define file_Close   255
#define file_Quit    256
#define file_Open    258      /* Open Sample */
#define file_OpenDlg 259
#define file_Save    261
#define file_SaveAs  262

#define SAMPLE_PATH ":GSX.OFFICE:SAMPLES:BUDGET"
#define MAX_FILE    60000L
#define COL_W       64        /* pixels per column */
#define ROW_H       12
#define HDR_W       28        /* row-number gutter */
#define HDR_H       12        /* column-letter strip */
#define BAR_H       14        /* entry bar at the top of the visible area */
#define TOP_Y       (BAR_H + 2)   /* document y where the column letters start */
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
static const char *message = NULL;    /* shown instead of a grid when set */

/* ---- document ----------------------------------------------------------------------------- */

static void FreeGrid(void) {
  if (grid) { gx_grid_free(grid); grid = NULL; sheet = NULL; }
  selR = 0; selC = 0; selShown = 0; editing = 0; entryLen = 0; entry[0] = 0;
}

static void LoadGrid(const char *path) {
  FILE *f; unsigned char *buf; size_t n; gx_grid *g = NULL; int rc;
  FreeGrid();
  message = NULL;
  f = fopen(path, "rb");
  if (!f) { message = "Could not open that file."; return; }
  buf = (unsigned char *)malloc((size_t)MAX_FILE);
  if (!buf) { fclose(f); message = "Out of memory."; return; }
  n = fread(buf, 1, (size_t)MAX_FILE, f);
  fclose(f);
  rc = gx_grid_load(buf, (gx_u32)n, &g);
  free(buf);
  if (rc != 0 || !g || g->nsheets == 0) { if (g) gx_grid_free(g); message = "This is not a GSX-Grids file."; return; }
  grid = g; sheet = g->sheets[0];
  gx_grid_recalc(grid);
  strncpy(curPath, path, sizeof curPath - 1); curPath[sizeof curPath - 1] = 0;
  curIsSample = (strcmp(path, SAMPLE_PATH) == 0);
}

/* ---- geometry and cell text ---------------------------------------------------------------- */

static void CellRect(gx_u32 r, gx_u16 c, Rect *b) {
  b->v1 = TOP_Y + HDR_H + (int)r * ROW_H; b->v2 = b->v1 + ROW_H + 1;
  b->h1 = HDR_W + (int)c * COL_W;         b->h2 = b->h1 + COL_W + 1;
}

static int DataW(void) { return HDR_W + NCOLS * COL_W + 2; }
static int DataH(void) { return TOP_Y + HDR_H + NROWS * ROW_H + 4; }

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
  return CellText(r, c, out, max);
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

static void DrawCell(gx_u32 r, gx_u16 c) {
  Rect b; char buf[ENTRY_MAX + 2]; int n;
  CellRect(r, c, &b);
  FrameRect(&b);
  n = CellText(r, c, buf, ENTRY_MAX);
  if (n > 0) DrawClipped(buf, n, b.h1, b.h2, b.v2 - 3, IsNumeric(gx_sheet_cell(sheet, r, c)));
}

static void DrawHeaders(void) {
  Rect b; gx_u32 r; gx_u16 c; char t[8];
  for (c = 0; c < NCOLS; c++) {
    b.v1 = TOP_Y; b.v2 = TOP_Y + HDR_H + 1; b.h1 = HDR_W + (int)c * COL_W; b.h2 = b.h1 + COL_W + 1;
    FrameRect(&b);
    t[0] = (char)('A' + c); t[1] = 0;
    MoveTo(b.h1 + COL_W / 2 - 3, b.v2 - 3); DrawText((Pointer)t, 1);
  }
  for (r = 0; r < NROWS; r++) {
    int n;
    b.v1 = TOP_Y + HDR_H + (int)r * ROW_H; b.v2 = b.v1 + ROW_H + 1; b.h1 = 0; b.h2 = HDR_W + 1;
    FrameRect(&b);
    n = sprintf(t, "%lu", (unsigned long)(r + 1));
    MoveTo(HDR_W - 4 - n * 6, b.v2 - 3); DrawText((Pointer)t, n);
  }
}

static void InvertSelection(void) {
  Rect b;
  CellRect(selR, selC, &b);
  b.v1++; b.h1++; b.v2--; b.h2--;
  InvertRect(&b);
  selShown = !selShown;
}

static void DrawBar(const Rect *vis) {
  Rect bar; char ref[16]; gx_wbuf w; int n;
  bar.v1 = vis->v1; bar.v2 = vis->v1 + BAR_H; bar.h1 = vis->h1; bar.h2 = vis->h2;
  EraseRect(&bar);
  FrameRect(&bar);
  gx_wb_init(&w);
  gx_grid_cell_ref(&w, selR, selC);
  n = FromWbuf(&w, ref, 12);
  gx_wb_free(&w);
  MoveTo(bar.h1 + 4, bar.v2 - 4); DrawText((Pointer)ref, n);
  MoveTo(bar.h1 + 40, bar.v2 - 4);
  if (editing) {
    DrawText((Pointer)entry, entryLen);
    DrawChar('_');
  } else {
    char buf[ENTRY_MAX + 2]; int k = EditText(selR, selC, buf, ENTRY_MAX);
    DrawText((Pointer)buf, k);
  }
}

static void DrawContents(void) {
  Rect r; gx_u32 i; gx_u16 j;
  GetPortRect(&r);
  EraseRect(&r);
  selShown = 0;
  if (!grid || message) {
    MoveTo(r.h1 + 10, r.v1 + 24);
    { const char *m = message ? message : "No grid open."; DrawText((Pointer)m, (int)strlen(m)); }
    return;
  }
  DrawHeaders();
  for (i = 0; i < NROWS; i++) {
    gx_gcell *first = NULL; (void)first;
    if (TOP_Y + HDR_H + (int)(i + 1) * ROW_H < r.v1 || TOP_Y + HDR_H + (int)i * ROW_H > r.v2) continue;
    for (j = 0; j < NCOLS; j++) DrawCell(i, j);
  }
  DrawBar(&r);
  if (!editing) InvertSelection();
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
  GetPortRect(&vis);
  DrawBar(&vis);
}

static void EnsureSelVisible(void) {
  Rect vis, b; int nx, ny;
  GetPortRect(&vis);
  CellRect(selR, selC, &b);
  nx = vis.h1; ny = vis.v1;
  if (b.h1 - HDR_W < vis.h1) nx = b.h1 - HDR_W; else if (b.h2 > vis.h2) nx = b.h2 - (vis.h2 - vis.h1);
  if (b.v1 - (TOP_Y + HDR_H) < vis.v1) ny = b.v1 - (TOP_Y + HDR_H); else if (b.v2 > vis.v2) ny = b.v2 - (vis.v2 - vis.v1);
  if (nx < 0) nx = 0;
  if (ny < 0) ny = 0;
  if (nx != vis.h1 || ny != vis.v1) SetContentOrigin(nx, ny, docWindow);
}

static void SelectCell(gx_u32 r, gx_u16 c) {
  if (!grid) return;
  if (r >= NROWS) r = NROWS - 1;
  if (c >= NCOLS) c = NCOLS - 1;
  if (editing) { editing = 0; entryLen = 0; entry[0] = 0; }
  SelHide();
  selR = r; selC = c;
  StartDrawing(docWindow);
  EnsureSelVisible();
  RedrawAll();
}

/* ---- editing -------------------------------------------------------------------------------- */

static void Commit(void) {
  entry[entryLen] = 0;
  if (gx_grid_set_input(grid, sheet, selR, selC, entry) == 0) gx_grid_recalc(grid);
  else SysBeep();
  editing = 0; entryLen = 0; entry[0] = 0;
  RedrawAll();
}

static void BeginEdit(int fromCell) {
  if (editing) return;
  editing = 1; entryLen = 0; entry[0] = 0;
  if (fromCell) entryLen = EditText(selR, selC, entry, ENTRY_MAX);
  SelHide();
  RefreshBar();
}

static void ClearCell(void) {
  if (!grid) return;
  gx_sheet_clear(sheet, selR, selC);
  gx_grid_recalc(grid);
  editing = 0; entryLen = 0;
  RedrawAll();
}

static void DoCopy(void) {
  char buf[ENTRY_MAX + 2]; int n;
  if (!grid) return;
  n = EditText(selR, selC, buf, ENTRY_MAX);
  ZeroScrap();
  PutScrap((LongWord)n, 0, (Pointer)buf);
}

static void DoPaste(void) {
  LongWord size; Handle h; char *src; int n = 0; LongWord i;
  if (!grid) return;
  size = GetScrapSize(0);
  if (size == 0 || size > 0x7FFFL) return;
  h = GetScrapHandle(0);
  if (!h) return;
  HLock(h);
  src = (char *)*h;
  entry[0] = 0;
  for (i = 0; i < size && n < ENTRY_MAX; i++) {
    unsigned char ch = (unsigned char)src[i];
    if (ch == 0x0D || ch == 0x0A) break;           /* a cell holds one line */
    if (ch >= 32 && ch < 127) entry[n++] = (char)ch;
  }
  HUnlock(h);
  entryLen = n; entry[n] = 0;
  Commit();
}

static void DoCut(void) { DoCopy(); ClearCell(); }

static void TypeKey(int c, unsigned mods) {
  (void)mods;
  if (!grid || message) return;
  if (editing) {
    if (c == 0x0D) { Commit(); SelectCell(selR + 1, selC); return; }
    if (c == 0x1B) { editing = 0; entryLen = 0; entry[0] = 0; RedrawAll(); return; }
    if (c == 0x7F || c == 0x08) { if (entryLen > 0) { entryLen--; entry[entryLen] = 0; RefreshBar(); } return; }
    if (c == 0x09) { Commit(); SelectCell(selR, selC + 1); return; }
    if (c >= 32 && c < 127 && entryLen < ENTRY_MAX) { entry[entryLen++] = (char)c; entry[entryLen] = 0; RefreshBar(); }
    return;
  }
  switch (c) {
    case 0x08: if (selC > 0) SelectCell(selR, selC - 1); return;
    case 0x15: SelectCell(selR, selC + 1); return;
    case 0x0B: if (selR > 0) SelectCell(selR - 1, selC); return;
    case 0x0A: SelectCell(selR + 1, selC); return;
    case 0x09: SelectCell(selR, selC + 1); return;
    case 0x0D: BeginEdit(1); return;               /* Return: edit the current contents */
    case 0x7F: case 0x06: ClearCell(); return;
    default: break;
  }
  if (c >= 32 && c < 127) { BeginEdit(0); TypeKey(c, 0); }     /* typing starts a fresh entry */
}

static void ClickInContent(void) {
  Point p; gx_u32 r; gx_u16 c;
  if (!grid || message) return;
  p = lastEvent.where;
  StartDrawing(docWindow);
  GlobalToLocal(&p);
  if (p.h < HDR_W || p.v < TOP_Y + HDR_H) return;
  c = (gx_u16)((p.h - HDR_W) / COL_W);
  r = (gx_u32)((p.v - (TOP_Y + HDR_H)) / ROW_H);
  if (c >= NCOLS || r >= NROWS) return;
  if (editing) Commit();
  SelectCell(r, c);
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

static void SaveAs(void) {
  static SFReplyRec reply;
  static char prompt[] = "\pSave GSX-Grids file as:";
  static char defname[] = "\pUntitled";
  char path[130]; int n;
  if (!grid) return;
  SFPutFile(100, 50, (Pointer)prompt, (Pointer)defname, 15, &reply);
  if (!reply.good) return;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n);
  path[n] = 0;
  if (WriteTo(path)) { strncpy(curPath, path, sizeof curPath - 1); curPath[sizeof curPath - 1] = 0; curIsSample = 0; }
  else SysBeep();
}

static void DoSave(void) {
  if (!grid) return;
  if (curIsSample || curPath[0] == 0) { SaveAs(); return; }
  if (!WriteTo(curPath)) SysBeep();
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
  InsertMenu(NewMenu(">> Edit \\N3\r"
                     "--Cut\\N251*Xx\r"
                     "--Copy\\N252*Cc\r"
                     "--Paste\\N253*Vv\r"
                     "--Clear\\N254\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>  File \\N2\r"
                     "--Open...\\N259*Oo\r"
                     "--Open Sample\\N258\r"
                     "--Save\\N261*Ss\r"
                     "--Save As...\\N262\r"
                     "--Close\\N255V\r"
                     "--Quit\\N256*Qq\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>@\\XN1\r"
                     "--About GSX-Grids\\N257V\r"
                     ".\r"), 0);
  FixAppleMenu(1);
  FixMenuBar();
  DrawMenuBar();
}

static void HandleMenu(int item) {
  switch (item) {
    case file_Open:    LoadGrid(SAMPLE_PATH); ShowGrid(); break;
    case file_OpenDlg: if (OpenWithDialog()) ShowGrid(); break;
    case 251: DoCut(); break;
    case 252: DoCopy(); break;
    case 253: DoPaste(); break;
    case 254: ClearCell(); break;
    case file_Save:   DoSave(); break;
    case file_SaveAs: SaveAs(); break;
    case file_Close:  CloseDocWindow(); break;
    case file_Quit:   done = 1; break;
    case apple_About:
      FreeGrid();
      message = "GSX-Grids 0.2 - part of the GSX Office Suite (MIT).";
      OpenDocWindow();
      if (docWindow) RedrawAll();
      break;
    default: break;
  }
  HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
}

int main(void) {
  int event;
  startdesk(640);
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
      case wInGoAway:   CloseDocWindow(); break;
      case wInContent:  ClickInContent(); break;
      case keyDownEvt:
      case autoKeyEvt:  TypeKey((int)(lastEvent.message & 0xFF), lastEvent.modifiers); break;
      default: break;
    }
  } while (!done);
  CloseDocWindow();
  FreeGrid();
  enddesk();
  return 0;
}
