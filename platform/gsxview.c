/* GSX-Write: the smallest GSX front end. Opens a GSX Word file with the portable core and draws its text in a
 * desktop window. Written against the ORCA/C 2.3 Toolbox headers; the API shape (startdesk, menu strings,
 * TaskMaster, ParamList, SetContentDraw) comes from those headers and the documented samples.
 *
 * Runs under the headless emulator (tools/gsx_headless_ui.py); not part of `make check` (the host has no Toolbox).
 * Editing, selection, table cells, fonts and sizes, styles, undo/redo, Save/Save As, unsaved-changes prompt.
 */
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
#include <locator.h>
#include <font.h>

#include "gsx_doc.h"

#define apple_About 257       /* menu item ids; 255, 256 and 250-254 are the pre-assigned Apple ids */
#define file_Close  255
#define file_Quit   256
#define file_Open   258       /* Open Sample */
#define file_OpenDlg 259      /* Open... (Standard File dialog) */

#define SAMPLE_PATH ":GSX.OFFICE:SAMPLES:WELCOME"
#define MAX_FILE    60000L    /* v0 reads the whole file into one buffer */
#define LINE_H      10

static int done;                       /* set when the program should stop */
static WmTaskRec lastEvent;            /* last event from TaskMaster */
static GrafPortPtr docWindow = NULL;
static char *docText = NULL;           /* NUL-terminated text of the open document, or a message */
static unsigned docTextIsMessage = 0;
static char winTitle[] = "\pGSX-Write";

/* ---- document ------------------------------------------------------------------------------ */

#define VIEW_W 600            /* layout width in pixels; the window can be smaller and scrolls */

static gx_wdoc *doc = NULL;            /* the open document, or NULL */
static gx_layout lay;                  /* layout of doc->body, valid when haveLay */
static int haveLay = 0;
static int docH = 0;                   /* laid-out height in pixels */
static gx_u32 caret = 0;               /* caret offset in the body story */
static gx_u32 anchor = 0;               /* other end of the selection; equal to caret when nothing is selected */
static gx_story *cellStory = NULL;
static gx_table *cellTab = NULL;
static gx_u32 cellIdx = 0;
static gx_u32 bodyCaret = 0;
static int pendFace = -1;               /* style chosen with nothing selected: applies to the next typed character; -1 = none */
static int pendFont = -1, pendSize = -1; /* same for font (table index) and size (points) */
static int caretShown = 0;             /* the caret is currently inverted on screen */

static void InvalFace(void);

static void SetDocText(const char *s, unsigned isMessage) {
  if (docText) free(docText);
  docText = (char *)malloc(strlen(s) + 1);
  if (docText) strcpy(docText, s);
  docTextIsMessage = isMessage;
}

static void FreeDocument(void) {
  cellStory = NULL; cellTab = NULL; caret = anchor = 0; caretShown = 0;
  if (haveLay) { gx_layout_free(&lay); haveLay = 0; }
  if (doc) { gx_wdoc_free(doc); doc = NULL; }
  docH = 0;
}

static char curPath[132] = "";           /* file the document came from, "" when it has none yet */
static int curIsSample = 0;
static int dirty = 0;                   /* the document has changes that are not saved */

static void LoadDocument(const char *path) {
  FILE *f; unsigned char *buf; size_t n; gx_wdoc *d = NULL; int rc;
  FreeDocument();
  f = fopen(path, "rb");
  if (!f) { SetDocText("Could not open that file.", 1); return; }
  buf = (unsigned char *)malloc((size_t)MAX_FILE);
  if (!buf) { fclose(f); SetDocText("Out of memory.", 1); return; }
  n = fread(buf, 1, (size_t)MAX_FILE, f);
  fclose(f);
  rc = gx_wdoc_load(buf, (gx_u32)n, &d);
  free(buf);
  if (rc != 0 || !d) { SetDocText("This is not a GSX Word file.", 1); return; }
  doc = d;
  strncpy(curPath, path, sizeof curPath - 1); curPath[sizeof curPath - 1] = 0;
  curIsSample = (strcmp(path, SAMPLE_PATH) == 0);
  caret = 0; dirty = 0; InvalFace();
  SetDocText("", 0);
}

/* Fonts are stored by name in the document; map the names this system ships to Font Manager family numbers.
 * 0 means the system font (Shaston), which is also used for names we do not know. */
static const char *famName[6] = { "Shaston", "Geneva", "Helvetica", "Times", "Courier", "Venice" };
static const Word famNum[6] = { 0, geneva, helvetica, times, courier, venice };

static Word FamOf(gx_u8 font) {
  int i;
  if (!doc || font >= doc->c.nfonts) return 0;
  for (i = 1; i < 6; i++) if (strcmp(doc->c.fonts[font].name, famName[i]) == 0) return famNum[i];
  return 0;
}

/* The QuickDraw font is per window, so forget what is selected whenever drawing starts in a window. */
static long curFont = -1;
static void UseFont(Word fam, int pt) {
  long key = fam ? ((long)fam << 8) | pt : 0;
  if (key == curFont) return;
  curFont = key;
  if (!fam) SetFont(GetSysFont());
  else { FontID id; id.fidRec.famNum = fam; id.fidRec.fontStyle = 0; id.fidRec.fontSize = (Byte)pt; InstallFont(id, 0); }
}

/* Character widths in pixels, cached per font, size and face: a Toolbox call per character is far too slow on a IIgs. */
#define WSLOTS 8
static unsigned char wcache[WSLOTS][256];  /* 255 = not measured yet */
static long wkey[WSLOTS];
static int wlast = 0, wnext = 0;

static int PxWidth(gx_u8 font, gx_u16 size8, gx_u8 face, unsigned char ch) {
  Word fam = FamOf(font); int pt = size8 / 8, i; long key; unsigned char *w;
  key = 1L + (fam ? (((long)fam << 16) | ((long)pt << 8)) : 0L) + (face & 31);
  if (wkey[wlast] != key) {
    for (i = 0; i < WSLOTS && wkey[i] != key; i++) ;
    if (i == WSLOTS) { i = wnext; wnext = (wnext + 1) % WSLOTS; wkey[i] = key; memset(wcache[i], 255, 256); }
    wlast = i;
  }
  w = &wcache[wlast][ch];
  if (*w == 255) { int v; UseFont(fam, pt); SetTextFace(face); v = CharWidth(ch); SetTextFace(0); *w = (unsigned char)(v > 254 ? 254 : v); }
  return *w;
}

/* Width of one character in eighth-points, for the core layout engine. */
static gx_u16 Measure(void *ctx, gx_u8 font, gx_u16 size8, gx_u8 face, gx_u8 ch) {
  (void)ctx;
  return (gx_u16)(PxWidth(font, size8, face, ch) * 8);
}

/* Effective attributes at an offset, cached for the stretch of text that shares one paragraph and one run. */
static gx_u32 fcStart = 0, fcEnd = 0; static gx_eff fcEff;
static void InvalFace(void) { fcStart = fcEnd = 0; }
static const gx_eff *EffAt(const gx_story *st, gx_u32 off) {
  static gx_eff other; gx_u32 ps = 0, rs = 0, pe, re;
  if (st != doc->body) { gx_eff_par(&doc->c, st, off, &other); gx_eff_char(&doc->c, st, off, &other); return &other; }
  if (off >= fcStart && off < fcEnd) return &fcEff;
  gx_eff_par(&doc->c, st, off, &fcEff); gx_eff_char(&doc->c, st, off, &fcEff);
  if (st->npars == 0 || st->nruns == 0) { fcStart = off; fcEnd = off + 1; return &fcEff; }
  { gx_u32 pi = gx_story_par_index(st, off, &ps), ri = gx_story_run_index(st, off, &rs);
    pe = ps + st->pars[pi].len; re = rs + st->runs[ri].len; }
  fcStart = ps > rs ? ps : rs; fcEnd = pe < re ? pe : re;
  if (fcEnd <= off) { fcStart = off; fcEnd = off + 1; }
  return &fcEff;
}

/* Record the laid-out height and tell the window about it. */
static void FinishLayout(void) {
  gx_u32 i, bottom = 0;
  SetTextFace(0);
  for (i = 0; i < lay.nlines; i++) {
    gx_u32 e = lay.lines[i].y + lay.lines[i].height;
    if (e > bottom) bottom = e;
  }
  { int h = (int)(bottom / 8) + 12;
    if (h != docH) { docH = h; if (docWindow) SetDataSize(VIEW_W, docH, docWindow); } }
}

/* Lay the whole document out. Must be called with the window as the port. */
static void LayoutDocument(void) {
  InvalFace();
  if (haveLay) { gx_layout_free(&lay); haveLay = 0; }
  if (!doc) return;
  if (gx_layout_story(&doc->c, doc, doc->body, (gx_u16)(VIEW_W * 8), 0, Measure, NULL, &lay) != 0) return;
  haveLay = 1;
  FinishLayout();
}

/* After inserting (delta > 0) or deleting (delta < 0) bytes at eoff: lay out only the paragraphs the edit touched. */
static void LayoutAfterEdit(gx_u32 eoff, int delta) {
  gx_layout nl;
  InvalFace();
  if (haveLay && doc && gx_layout_update(&doc->c, doc, doc->body, (gx_u16)(VIEW_W * 8), Measure, NULL, &lay, eoff, (long)delta, &nl) == 0) {
    gx_layout_free(&lay); lay = nl; haveLay = 1;
    FinishLayout();
  } else {
    LayoutDocument();
  }
}

/* ---- drawing ------------------------------------------------------------------------------- */

static void DrawMessage(const Rect *r) {
  const char *p; char line[96]; int y = LINE_H + 2, n;
  if (!docText) return;
  for (p = docText; *p && y < r->v2 - r->v1; ) {
    n = 0;
    while (*p && *p != '\n' && *p != '\r') {
      unsigned char c = (unsigned char)*p++;
      if (n < 95) line[n++] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    line[n] = 0;
    if (*p == '\r' && p[1] == '\n') p++;
    if (*p) p++;
    MoveTo(4, y);
    DrawCString(line);
    y += LINE_H;
  }
}

/* Draw bytes of a story from start for len, switching text face where the character attributes change.
 * The pen must already be at the baseline start. Control bytes (markers, line ends) are skipped. */
/* Draw one run; the underline is drawn by hand because the face bit did not show on the device. */
static void DrawRun(const char *buf, int n, gx_u8 face) {
  Point a, b;
  SetTextFace(face & ~GF_UNDERLINE);
  GetPen(&a);
  DrawText((Pointer)buf, n);
  if (face & GF_UNDERLINE) { GetPen(&b); MoveTo(a.h, a.v + 1); LineTo(b.h, a.v + 1); MoveTo(b.h, b.v); }
}

/* Extra pixels after the character at off in a justified line: the slack is shared among the spaces. */
static int GapExtra(const gx_line *ln, gx_u32 off) {
  const gx_u8 *t = doc->body->text; gx_u32 i, end; int gaps = 0, before = 0, slack;
  if (!ln || !ln->justify || !ln->slack || t[off] != ' ') return 0;
  end = ln->start + ln->len;
  while (end > ln->start && (t[end - 1] == ' ' || t[end - 1] == GM_CR)) end--;
  if (off >= end) return 0;
  for (i = ln->start; i < end; i++) if (t[i] == ' ') { gaps++; if (i < off) before++; }
  slack = ln->slack / 8;
  return slack / gaps + (before < slack % gaps);
}

static void DrawStoryBytes(const gx_story *s, gx_u32 start, gx_u32 len, const gx_line *just) {
  char buf[96]; int n = 0; gx_u32 i; gx_u8 face = 0; Word fam = 0; int pt = 0;
  for (i = start; i < start + len && i < s->tlen; i++) {
    unsigned char c = s->text[i]; const gx_eff *e; Word f;
    if (c < 32 || c == 127) continue;
    e = EffAt(s, i); f = FamOf(e->font);
    if (n > 0 && (e->face != face || f != fam || e->size8 / 8 != pt || n >= 95)) { UseFont(fam, pt); DrawRun(buf, n, face); n = 0; }
    face = e->face; fam = f; pt = e->size8 / 8;
    buf[n++] = (char)c;
    if (just) { int g = GapExtra(just, i); if (g > 0) { UseFont(fam, pt); DrawRun(buf, n, face); n = 0; Move(g, 0); } }
  }
  if (n > 0) { UseFont(fam, pt); DrawRun(buf, n, face); }
  SetTextFace(0);
  UseFont(0, 0);
}

static void DrawTableBlock(const gx_line *ln) {
  gx_table *t = gx_wdoc_find_table(doc, ln->table_oid);
  gx_u16 *rowh; gx_u32 r, c; int x0, y, x;
  if (!t || t->rows == 0 || t->cols == 0) return;
  rowh = (gx_u16 *)malloc(t->rows * sizeof(gx_u16));
  if (!rowh) return;
  if (gx_table_row_heights(&doc->c, doc, t, Measure, NULL, rowh) != 0) { free(rowh); return; }
  SetTextFace(0);
  x0 = ln->x / 8 + 2; y = (int)(ln->y / 8);
  for (r = 0; r < t->rows; r++) {
    int h = rowh[r] / 8; if (h < LINE_H + 2) h = LINE_H + 2;
    x = x0;
    for (c = 0; c < t->cols; c++) {
      gx_cell *cell = &t->cells[r * t->cols + c];
      int w = t->colw[c] / 8; Rect box; gx_story *cs;
      box.v1 = y; box.h1 = x; box.v2 = y + h + 1; box.h2 = x + w + 1;   /* +1: neighbours share an edge */
      FrameRect(&box);
      cs = gx_common_find_story(&doc->c, cell->story_oid);
      if (cs) { MoveTo(x + 4, y + h / 2 + 4); DrawStoryBytes(cs, 0, cs->tlen, NULL); }
      x += w;
    }
    y += h;
  }
  free(rowh);
}

static void DrawContents(void);
static void RefreshAll(void);
static void DrawLine(const gx_line *ln);

/* ---- caret and editing (stage 1: caret, click, type, delete, arrows, undo) ------------------- */

/* Table cells: when cellStory is set, caret/anchor are offsets into that cell's story, not the body. */
static gx_story *ES(void) { return cellStory ? cellStory : doc->body; }

static gx_u16 *RowHeights(const gx_table *t) {
  gx_u16 *rowh;
  if (!t || t->rows == 0 || t->cols == 0) return NULL;
  rowh = (gx_u16 *)malloc(t->rows * sizeof(gx_u16));
  if (rowh && gx_table_row_heights(&doc->c, doc, t, Measure, NULL, rowh) != 0) { free(rowh); rowh = NULL; }
  return rowh;
}

static const gx_line *TableLine(const gx_table *t) {
  gx_u32 i;
  for (i = 0; i < lay.nlines; i++) if (lay.lines[i].table_oid == t->oid) return &lay.lines[i];
  return NULL;
}

/* Box of cell idx, in the same geometry DrawTableBlock uses. */
static int CellBox(const gx_table *t, gx_u32 idx, Rect *box) {
  const gx_line *ln = TableLine(t); gx_u16 *rowh; gx_u32 r, c, k; int x, y, h;
  if (!ln || t->cols == 0) return 0;
  rowh = RowHeights(t);
  if (!rowh) return 0;
  r = idx / t->cols; c = idx % t->cols;
  y = (int)(ln->y / 8);
  for (k = 0; k < r; k++) { h = rowh[k] / 8; if (h < LINE_H + 2) h = LINE_H + 2; y += h; }
  h = rowh[r] / 8; if (h < LINE_H + 2) h = LINE_H + 2;
  x = ln->x / 8 + 2;
  for (k = 0; k < c; k++) x += t->colw[k] / 8;
  box->v1 = y; box->h1 = x; box->v2 = y + h + 1; box->h2 = x + t->colw[c] / 8 + 1;
  free(rowh);
  return 1;
}

/* Which cell (if any) is at document point x,y? */
static int CellHit(int x, int y, gx_table **tout, gx_u32 *idxout) {
  gx_u32 i, k;
  for (i = 0; i < lay.nlines; i++) {
    gx_table *t; const gx_line *ln = &lay.lines[i];
    if (!ln->table_oid) continue;
    t = gx_wdoc_find_table(doc, ln->table_oid);
    if (!t || t->rows == 0 || t->cols == 0) continue;
    for (k = 0; k < t->rows * t->cols; k++) {
      Rect b;
      if (CellBox(t, k, &b) && x >= b.h1 && x < b.h2 && y >= b.v1 && y < b.v2) { *tout = t; *idxout = k; return 1; }
    }
  }
  return 0;
}

static int Editable(void) { return doc && haveLay && !docTextIsMessage; }

static gx_u32 CaretMax(void) {        /* the final paragraph end cannot be passed */
  const gx_story *b = ES();
  return (b->tlen > 0 && b->text[b->tlen - 1] == GM_CR) ? b->tlen - 1 : b->tlen;
}

/* Width in pixels of the character at off, 0 for control bytes. Needs the window as the port. */
static int CharW(gx_u32 off) {
  unsigned char c = ES()->text[off];
  if (c < 32 || c == 127) return 0;
  { const gx_eff *e = EffAt(ES(), off); return PxWidth(e->font, e->size8, e->face, c); }
}

static int FindLine(gx_u32 off) {     /* index of the text line holding off, or -1 */
  gx_u32 i; int last = -1;
  for (i = 0; i < lay.nlines; i++) {
    const gx_line *ln = &lay.lines[i];
    if (ln->table_oid) continue;
    last = (int)i;
    if (off >= ln->start && off < ln->start + ln->len) return (int)i;
  }
  return last;
}

static int XAt(const gx_line *ln, gx_u32 off) {
  int x = ln->x / 8 + 4; gx_u32 i;
  for (i = ln->start; i < off && i < ln->start + ln->len; i++) x += CharW(i) + GapExtra(ln, i);
  return x;
}

static int CellXAt(const Rect *box, gx_u32 off) {
  int x = box->h1 + 4; gx_u32 i;
  for (i = 0; i < off && i < ES()->tlen; i++) x += CharW(i);
  return x;
}

static int CaretRect(Rect *r, gx_u32 off) {
  int li; const gx_line *ln; int x;
  if (cellStory) {
    Rect b; int x2;
    if (!CellBox(cellTab, cellIdx, &b)) return 0;
    x2 = CellXAt(&b, off);
    r->v1 = b.v1 + 2; r->v2 = b.v2 - 2; r->h1 = x2; r->h2 = x2 + 1;
    return 1;
  }
  li = FindLine(off);
  if (li < 0) return 0;
  ln = &lay.lines[li];
  x = XAt(ln, off);
  r->v1 = (int)(ln->y / 8); r->v2 = r->v1 + (int)(ln->height / 8) + 1;
  r->h1 = x; r->h2 = x + 1;
  return 1;
}

static void InvertCaret(void) {       /* inverts the caret, or the selection; the port must already be the window */
  Rect r;
  if (!Editable()) return;
  if (anchor == caret) {
    if (CaretRect(&r, caret)) { InvertRect(&r); caretShown = !caretShown; }
  } else if (cellStory) {
    Rect b;
    if (CellBox(cellTab, cellIdx, &b)) {
      r.v1 = b.v1 + 2; r.v2 = b.v2 - 2;
      r.h1 = CellXAt(&b, anchor < caret ? anchor : caret); r.h2 = CellXAt(&b, anchor < caret ? caret : anchor);
      if (r.h2 > r.h1) InvertRect(&r);
    }
    caretShown = !caretShown;
  } else {
    gx_u32 lo = anchor < caret ? anchor : caret, hi = anchor < caret ? caret : anchor, i;
    for (i = 0; i < lay.nlines; i++) {
      const gx_line *ln = &lay.lines[i];
      gx_u32 s0, e0;
      if (ln->table_oid) continue;
      s0 = lo > ln->start ? lo : ln->start;
      e0 = hi < ln->start + ln->len ? hi : ln->start + ln->len;
      if (s0 >= e0) continue;
      r.v1 = (int)(ln->y / 8); r.v2 = r.v1 + (int)(ln->height / 8) + 1;
      r.h1 = XAt(ln, s0); r.h2 = XAt(ln, e0);
      if (r.h2 > r.h1) InvertRect(&r);
    }
    caretShown = !caretShown;
  }
}
static void CaretOff(void) { if (docWindow && caretShown) { StartDrawing(docWindow); InvertCaret(); } }
static void CaretOn(void)  { if (docWindow && !caretShown) { StartDrawing(docWindow); InvertCaret(); } }

static gx_u32 OffsetAtPoint(int x, int y) {   /* document coordinates -> story offset */
  gx_u32 i; int li = -1, acc;
  const gx_line *ln;
  for (i = 0; i < lay.nlines; i++) {
    if (lay.lines[i].table_oid) continue;
    li = (int)i;
    if (y < (int)(lay.lines[i].y / 8) + (int)(lay.lines[i].height / 8) + 1) break;
  }
  if (li < 0) return caret;
  ln = &lay.lines[li];
  acc = ln->x / 8 + 4;
  for (i = ln->start; i < ln->start + ln->len; i++) {
    int w;
    if (ES()->text[i] == GM_CR) break;
    w = CharW(i) + GapExtra(ln, i);
    if (x < acc + w / 2) return i;
    acc += w;
  }
  return i;
}

static gx_u32 CellOffsetAtPoint(int x) {
  Rect b; gx_u32 i; int acc;
  if (!CellBox(cellTab, cellIdx, &b)) return caret;
  acc = b.h1 + 4;
  for (i = 0; i < cellStory->tlen; i++) {
    int w;
    if (cellStory->text[i] == GM_CR) break;
    w = CharW(i);
    if (x < acc + w / 2) return i;
    acc += w;
  }
  return i;
}
static gx_u32 PointOffset(int x, int y) { return cellStory ? CellOffsetAtPoint(x) : OffsetAtPoint(x, y); }

static int EnsureCaretVisible(void) {          /* returns 1 if the window scrolled */
  Rect vis, c; int newY;
  if (!Editable() || !CaretRect(&c, caret)) return 0;
  GetPortRect(&vis);
  if (c.v1 < vis.v1) newY = c.v1;
  else if (c.v2 > vis.v2) newY = c.v2 - (vis.v2 - vis.v1);
  else return 0;
  if (newY < 0) newY = 0;
  SetContentOrigin(vis.h1, newY, docWindow);
  return 1;
}

/* Before an edit: remember the line layout so that afterwards only the lines that changed are repainted. */
static gx_line *oldLines = NULL; static gx_u32 oldN = 0;
static int typing = 0;       /* the edit is typed text: repaint only the lines that changed */

static void SnapLayout(void) {
  if (oldLines) { free(oldLines); oldLines = NULL; }
  oldN = 0;
  if (!haveLay || lay.nlines == 0) return;
  oldLines = (gx_line *)malloc(lay.nlines * sizeof(gx_line));
  if (oldLines) { memcpy(oldLines, lay.lines, lay.nlines * sizeof(gx_line)); oldN = lay.nlines; }
}

/* Relayout, keep the caret in view, and repaint. eoff is where the edit happened, delta the change in length.
 * If the line structure is unchanged only the lines near the edit are repainted; otherwise the whole window. */
static void RedrawAfterEdit(gx_u32 eoff, int delta) {
  dirty = 1;
  Rect vis; gx_u32 i; int full = 1, scrolled, big = !typing && (delta > 1 || delta < -1);
  StartDrawing(docWindow);
  if (cellStory) {                       /* cell text changed: relayout, repaint just the cell if nothing else moved */
    int same = 1; Rect b;
    LayoutDocument();
    if (caret > CaretMax()) caret = CaretMax();
    if (anchor > CaretMax()) anchor = CaretMax();
    if (!oldLines || oldN != lay.nlines) same = 0;
    else for (i = 0; i < lay.nlines; i++) {
      const gx_line *n = &lay.lines[i], *o = &oldLines[i];
      if (n->y != o->y || n->height != o->height || n->x != o->x || n->table_oid != o->table_oid) { same = 0; break; }
    }
    scrolled = EnsureCaretVisible();
    StartDrawing(docWindow);
    if (same && !scrolled && CellBox(cellTab, cellIdx, &b)) {
      Rect e; e.v1 = b.v1 + 1; e.h1 = b.h1 + 1; e.v2 = b.v2 - 1; e.h2 = b.h2 - 1;
      EraseRect(&e);
      MoveTo(b.h1 + 4, b.v1 + (b.v2 - b.v1 - 1) / 2 + 4);
      DrawStoryBytes(cellStory, 0, cellStory->tlen, NULL);
      caretShown = 0; InvertCaret();
    } else DrawContents();
    if (oldLines) { free(oldLines); oldLines = NULL; oldN = 0; }
    return;
  }
  if (delta != 0) LayoutAfterEdit(eoff, delta); else LayoutDocument();
  if (caret > CaretMax()) caret = CaretMax();
  if (anchor > CaretMax()) anchor = CaretMax();
  scrolled = EnsureCaretVisible();
  StartDrawing(docWindow);
  if (!scrolled && !big && oldLines && oldN == lay.nlines) {
    full = 0;
    for (i = 0; i < lay.nlines; i++) {
      const gx_line *n = &lay.lines[i], *o = &oldLines[i];
      if (n->table_oid != o->table_oid || n->y != o->y || n->height != o->height) { full = 1; break; }
      if (n->table_oid && (n->x != o->x || n->len != o->len)) { full = 1; break; }
    }
    if (!full) {
      GetPortRect(&vis);
      for (i = 0; i < lay.nlines; i++) {
        const gx_line *n = &lay.lines[i], *o = &oldLines[i];
        gx_u32 expect = (o->start > eoff) ? (gx_u32)((long)o->start + delta) : o->start;
        int touches = (n->start <= eoff + 1 && eoff <= n->start + n->len + 1);
        int dirty = touches || n->start != expect || n->len != o->len || n->x != o->x || n->width != o->width;
        if (dirty && !n->table_oid) {
          Rect band; band.v1 = (int)(n->y / 8); band.v2 = band.v1 + (int)(n->height / 8) + 1;
          if (band.v2 < vis.v1 || band.v1 > vis.v2) continue;
          band.h1 = vis.h1; band.h2 = vis.h2;
          EraseRect(&band);
          DrawLine(n);
        }
      }
      caretShown = 0;
      InvertCaret();
    }
  }
  if (full) DrawContents();
  if (oldLines) { free(oldLines); oldLines = NULL; oldN = 0; }
}

static void EnterCell(gx_table *t, gx_u32 idx, int atEnd) {
  gx_story *cs;
  if (idx >= t->rows * t->cols) return;
  cs = gx_common_find_story(&doc->c, t->cells[idx].story_oid);
  if (!cs) return;
  CaretOff();
  if (!cellStory) bodyCaret = caret;
  cellStory = cs; cellTab = t; cellIdx = idx;
  anchor = caret = 0;
  if (atEnd) { anchor = caret = CaretMax(); }
  StartDrawing(docWindow);
  CaretOn();
}

static void ExitCell(void) {
  if (!cellStory) return;
  CaretOff();
  cellStory = NULL; cellTab = NULL;
  caret = anchor = bodyCaret;
  StartDrawing(docWindow);
  CaretOn();
}

static void SetCaret(gx_u32 off, int extend) {
  pendFace = pendFont = pendSize = -1;
  CaretOff();
  caret = off;
  if (!extend) anchor = off;
  StartDrawing(docWindow);
  EnsureCaretVisible();
  CaretOn();
}

static gx_u32 SelLo(void) { return anchor < caret ? anchor : caret; }
static gx_u32 SelHi(void) { return anchor < caret ? caret : anchor; }

static int DeleteSelection(void) {            /* removes the selected text; returns 1 if there was any */
  gx_u32 lo = SelLo(), hi = SelHi();
  if (lo == hi) return 0;
  CaretOff(); SnapLayout();
  if (gx_story_delete(ES(), lo, hi - lo) != GX_OK) return 0;
  caret = anchor = lo;
  RedrawAfterEdit(lo, -(int)(hi - lo));
  return 1;
}

#define CLIP_MAX 8000
static void InsertBytes(const gx_u8 *b, gx_u32 n) {
  gx_u32 at;
  if (n == 0) return;
  DeleteSelection();
  CaretOff(); SnapLayout();
  at = caret;
  if (gx_story_insert(ES(), at, b, n) == GX_OK) { caret = anchor = at + n; RedrawAfterEdit(at, (int)n); }
}

static void DoCopy(void) {
  gx_u32 lo = SelLo(), hi = SelHi(), i, n = 0; gx_u8 *buf;
  if (!Editable() || lo == hi) return;
  buf = (gx_u8 *)malloc(hi - lo);
  if (!buf) return;
  for (i = lo; i < hi; i++) {
    gx_u8 c = ES()->text[i];
    if (c >= 32 && c != 127) buf[n++] = c;
    else if (c == GM_CR) buf[n++] = 0x0D;
    else if (c == 9) buf[n++] = 9;
  }
  ZeroScrap();
  PutScrap((LongWord)n, 0, (Pointer)buf);
  free(buf);
}

static void DoPaste(void) {
  LongWord size; Handle h; gx_u8 *buf, *src; gx_u32 i, n = 0;
  if (!Editable()) return;
  size = GetScrapSize(0);
  if (size == 0 || size > 0x7FFFL) return;
  h = GetScrapHandle(0);
  if (!h) return;
  buf = (gx_u8 *)malloc((size_t)size);
  if (!buf) return;
  HLock(h);
  src = (gx_u8 *)*h;
  for (i = 0; i < (gx_u32)size && n < CLIP_MAX; i++) {
    gx_u8 c = src[i];
    if (c == 0x0A) { if (i > 0 && src[i - 1] == 0x0D) continue; c = 0x0D; }
    if (c == 0x0D) buf[n++] = cellStory ? ' ' : GM_CR;
    else if (c == 9 || (c >= 32 && c != 127)) buf[n++] = c;
  }
  HUnlock(h);
  InsertBytes(buf, n);
  free(buf);
}

static void DoCut(void)   { DoCopy(); if (Editable()) DeleteSelection(); }
static void DoSelectAll(void) {
  if (!Editable()) return;
  CaretOff(); anchor = 0; caret = CaretMax(); CaretOn();
}

static int IsWordByte(gx_u8 c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c >= 128;
}

static gx_u32 WordLeft(gx_u32 o) {
  const gx_u8 *t = ES()->text;
  while (o > 0 && !IsWordByte(t[o - 1])) o--;
  while (o > 0 && IsWordByte(t[o - 1])) o--;
  return o;
}
static gx_u32 WordRight(gx_u32 o) {
  const gx_u8 *t = ES()->text; gx_u32 n = CaretMax();
  while (o < n && IsWordByte(t[o])) o++;
  while (o < n && !IsWordByte(t[o])) o++;
  return o;
}
static gx_u32 LineStart(gx_u32 o) { int li = FindLine(o); return li >= 0 ? lay.lines[li].start : o; }
static gx_u32 LineEnd(gx_u32 o) {
  int li = FindLine(o); gx_u32 e;
  if (li < 0) return o;
  e = lay.lines[li].start + lay.lines[li].len;
  if (e > lay.lines[li].start && ES()->text[e - 1] == GM_CR) e--;
  return e;
}

/* Give the character just typed at `at` the pending style; it stays on while you type and undoes with the character. */
static void ApplyPending(gx_u32 at) {
  int any = 0; gx_u8 v[2];
  if (pendFace >= 0) { v[0] = (gx_u8)pendFace; if (gx_story_format(ES(), at, 1, GP_FACE, v, 1) == GX_OK) { gx_story_undo_join(ES()); any = 1; } }
  if (pendFont >= 0) { v[0] = (gx_u8)pendFont; if (gx_story_format(ES(), at, 1, GP_FONT, v, 1) == GX_OK) { gx_story_undo_join(ES()); any = 1; } }
  if (pendSize >= 0) { v[0] = (gx_u8)(pendSize * 8); v[1] = (gx_u8)((pendSize * 8) >> 8); if (gx_story_format(ES(), at, 1, GP_SIZE, v, 2) == GX_OK) { gx_story_undo_join(ES()); any = 1; } }
  if (any) RefreshAll();
}

/* A repaint takes longer than a keystroke at 2.8 MHz and the event queue holds only about 20 events, so every
 * printable key already waiting is taken now and inserted with the first one, with a single repaint. */
#define TYPE_AHEAD 32
static int TypeAhead(gx_u8 first, gx_u8 *out) {
  static EventRecord ev; int n = 1, c;
  out[0] = first;
  while (n < TYPE_AHEAD && EventAvail(0x0028, &ev)) {            /* key down and auto-key */
    c = (int)(ev.message & 0xFF);
    if ((ev.modifiers & 0x0100) || c < 32 || c == 127) break;    /* a command or an editing key: leave it queued */
    GetNextEvent(0x0028, &ev);
    out[n++] = (gx_u8)c;
  }
  return n;
}

static void TypeKey(int c, unsigned mods) {
  gx_u8 b; Rect r; int li, ext = (mods & 0x0200) != 0;
  if (!Editable()) return;
  if (cellStory) {
    gx_u32 ncell = cellTab->rows * cellTab->cols;
    if (c == 0x09) {                               /* Tab: next cell (shift-Tab: previous) */
      if (ext || (mods & 0x0900)) { if (cellIdx > 0) EnterCell(cellTab, cellIdx - 1, 0); }   /* Shift, Option or Apple + Tab: previous */
      else if (cellIdx + 1 < ncell) EnterCell(cellTab, cellIdx + 1, 0);
      return;
    }
    if (c == 0x0D) return;                         /* cells are single-line for now */
    if (c == 0x0B || c == 0x0A) {                  /* up / down: same column, adjacent row */
      gx_u32 cols = cellTab->cols;
      if (c == 0x0B && cellIdx >= cols) EnterCell(cellTab, cellIdx - cols, 0);
      else if (c == 0x0A && cellIdx + cols < ncell) EnterCell(cellTab, cellIdx + cols, 0);
      return;
    }
    if (c == 0x1B) { ExitCell(); return; }         /* Escape: back to the body */
  }
  switch (c) {
    case 0x08:   /* left arrow: Option = word, Apple = start of line */
      if (mods & 0x0800) { SetCaret(WordLeft(caret), ext); return; }
      if ((mods & 0x0100) && !cellStory) { SetCaret(LineStart(caret), ext); return; }
      if (!ext && anchor != caret) SetCaret(SelLo(), 0);
      else if (caret > 0) SetCaret(caret - 1, ext);
      return;
    case 0x15:   /* right arrow: Option = word, Apple = end of line */
      if (mods & 0x0800) { SetCaret(WordRight(caret), ext); return; }
      if ((mods & 0x0100) && !cellStory) { SetCaret(LineEnd(caret), ext); return; }
      if (!ext && anchor != caret) SetCaret(SelHi(), 0);
      else if (caret < CaretMax()) SetCaret(caret + 1, ext);
      return;
    case 0x0B:   /* up arrow: Option = paragraph, Apple = start of document */
    case 0x0A:   /* down arrow */
      if (!cellStory && (mods & 0x0100)) { SetCaret(c == 0x0B ? 0 : CaretMax(), ext); return; }
      if (!cellStory && (mods & 0x0800)) {
        const gx_u8 *t = doc->body->text; gx_u32 o = caret;
        if (c == 0x0B) { if (o > 0) o--; while (o > 0 && t[o - 1] != GM_CR) o--; }
        else { while (o < CaretMax() && t[o] != GM_CR) o++; if (o < CaretMax()) o++; }
        SetCaret(o, ext); return;
      }
      li = FindLine(caret);
      if (li >= 0 && CaretRect(&r, caret)) {
        int ny = (c == 0x0B) ? r.v1 - 2 : r.v2 + 2;
        if (ny >= 0) SetCaret(OffsetAtPoint(r.h1, ny), ext);
      }
      return;
    case 0x7F:   /* delete key: remove the selection, or the character before the caret */
      if (DeleteSelection()) return;
      if (caret == 0) return;
      if (mods & 0x0800) { anchor = WordLeft(caret); DeleteSelection(); return; }   /* Option-Delete: previous word */
      CaretOff(); SnapLayout();
      if (gx_story_delete(ES(), caret - 1, 1) == GX_OK) { caret--; anchor = caret; RedrawAfterEdit(caret, -1); }
      return;
    case 0x06:   /* control-F: forward delete */
      if (DeleteSelection()) return;
      if (caret >= CaretMax()) return;
      CaretOff(); SnapLayout();
      if (gx_story_delete(ES(), caret, 1) == GX_OK) { anchor = caret; RedrawAfterEdit(caret, -1); }
      return;
    default: break;
  }
  if (c == 0x0D) b = GM_CR;
  else if ((c >= 32 && c < 127) || c >= 128) b = (gx_u8)c;
  else return;
  if (anchor != caret) { InsertBytes(&b, 1); return; }
  CaretOff(); SnapLayout();
  if (pendFace >= 0 || pendFont >= 0 || pendSize >= 0) {
    if (gx_story_insert(ES(), caret, &b, 1) == GX_OK) {
      gx_u32 at = caret; caret++; anchor = caret; RedrawAfterEdit(at, 1);
      ApplyPending(at);
    }
    return;
  }
  { gx_u8 more[TYPE_AHEAD]; int n = TypeAhead(b, more); gx_u32 at = caret;
    if (gx_story_insert(ES(), at, more, (gx_u32)n) == GX_OK) { caret = anchor = at + n; typing = 1; RedrawAfterEdit(at, n); typing = 0; } }
}

static void DoUndo(void) {
  if (!Editable()) return;
  CaretOff();
  if (gx_story_undo(ES()) == GX_OK) {
    oldN = 0; if (oldLines) { free(oldLines); oldLines = NULL; }
    anchor = caret;
    RefreshAll();                       /* whole text changed: relayout and repaint */
    StartDrawing(docWindow); CaretOn();
  }
}

static void DoRedo(void) {
  if (!Editable()) return;
  CaretOff();
  if (gx_story_redo(ES()) == GX_OK) {
    oldN = 0; if (oldLines) { free(oldLines); oldLines = NULL; }
    anchor = caret;
    RefreshAll();                       /* whole text changed: relayout and repaint */
    StartDrawing(docWindow); CaretOn();
  }
}

static int ClickCount(void) {            /* own multi-click detection: 1, 2, 3, then back to 1 */
  static long lastWhen = -1; static int lh = 0, lv = 0, cnt = 0;
  long now = (long)lastEvent.when; int h = lastEvent.where.h, v = lastEvent.where.v;
  if (lastWhen >= 0 && now - lastWhen <= (long)GetDblTime() && abs(h - lh) <= 4 && abs(v - lv) <= 4) cnt++;
  else cnt = 1;
  if (cnt > 3) cnt = 1;
  lastWhen = now; lh = h; lv = v;
  return cnt;
}

static void ClickInContent(void) {
  Point p; gx_u32 off, lo, hi; int clicks;
  const gx_u8 *t;
  if (!Editable()) return;
  p = lastEvent.where;
  StartDrawing(docWindow);
  GlobalToLocal(&p);
  clicks = ClickCount();
  {
    gx_table *ht; gx_u32 hidx;
    if (CellHit(p.h, p.v, &ht, &hidx)) {
      if (!(cellStory && cellTab == ht && cellIdx == hidx)) { EnterCell(ht, hidx, 0); }
    } else if (cellStory) ExitCell();
  }
  off = PointOffset(p.h, p.v);
  t = ES()->text;
  if (lastEvent.modifiers & 0x0200) { SetCaret(off, 1); return; }
  if (clicks >= 3) {                     /* paragraph */
    lo = off; hi = off;
    while (lo > 0 && t[lo - 1] != GM_CR) lo--;
    while (hi < CaretMax() && t[hi] != GM_CR) hi++;
    CaretOff(); anchor = lo; caret = hi; CaretOn();
    return;
  }
  if (clicks == 2) {                     /* word */
    lo = off; hi = off;
    if (off < CaretMax() && IsWordByte(t[off])) {
      while (lo > 0 && IsWordByte(t[lo - 1])) lo--;
      while (hi < CaretMax() && IsWordByte(t[hi])) hi++;
    } else if (off < CaretMax() && t[off] != GM_CR) hi = off + 1;
    CaretOff(); anchor = lo; caret = hi; CaretOn();
    return;
  }
  SetCaret(off, 0);                      /* single click: place the caret, then drag to select */
  while (StillDown(0)) {
    Point q;
    StartDrawing(docWindow);
    GetMouse(&q);
    off = PointOffset(q.h, q.v);
    if (off != caret) SetCaret(off, 1);
  }
}

static void DrawLine(const gx_line *ln) {
  int top = (int)(ln->y / 8), bot = top + (int)(ln->height / 8) + 1;
  if (ln->table_oid) { DrawTableBlock(ln); return; }
  { int h = (int)(ln->height / 8); MoveTo(ln->x / 8 + 4, bot - (h / 5 > 3 ? h / 5 : 3)); }
  DrawStoryBytes(doc->body, ln->start, ln->len, ln);
}

static void DrawContents(void) {
  Rect r; gx_u32 i;
  GetPortRect(&r);
  EraseRect(&r);
  caretShown = 0; curFont = -1;
  if (!doc || !haveLay || docTextIsMessage) { DrawMessage(&r); return; }
  for (i = 0; i < lay.nlines; i++) {
    const gx_line *ln = &lay.lines[i];
    int top = (int)(ln->y / 8), bot = top + (int)(ln->height / 8) + 1;
    if (bot < r.v1) continue;
    if (top > r.v2) break;
    DrawLine(ln);
  }
  InvertCaret();                       /* the caret is part of every full repaint */
}

static void OpenDocWindow(void) {
  static ParamList wp;
  if (docWindow) return;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;                 /* size of the window parameter list */
  wp.wFrameBits  = 0xD5E4;             /* title, close, zoom, grow, vertical scroll bar, movable */
  wp.wTitle      = (Pointer)winTitle;
  wp.wDataH = 160; wp.wDataW = VIEW_W;
  wp.wMaxH = 200;  wp.wMaxW = 640;
  wp.wScrollVer = 10; wp.wPageVer = 100;
  wp.wPosition.v1 = 25; wp.wPosition.h1 = 10; wp.wPosition.v2 = 188; wp.wPosition.h2 = 630;
  wp.wPlane = (GrafPortPtr)topMost;
  docWindow = NewWindow(&wp);
  if (docWindow) {
    SetContentDraw((VoidProcPtr)DrawContents, docWindow);
    StartDrawing(docWindow);
    LayoutDocument();
  }
}

static void CloseDocWindow(void) {
  if (docWindow) { CloseWindow(docWindow); docWindow = NULL; }
}

/* ---- menus --------------------------------------------------------------------------------- */

static void InitMenus(void) {
  InsertMenu(NewMenu(">>  Styles \\N7\r"
                     "--Normal\\N320\r"
                     "--Heading 1\\N321\r"
                     "--Heading 2\\N322\r"
                     "--Title\\N323V\r"
                     "--Strong\\N324\r"
                     "--Emphasis\\N325\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>  Paragraph \\N6\r"
                     "--Increase Indent\\N300*]}\r"
                     "--Decrease Indent\\N301*[{\r"
                     "--Single Spacing\\N302\r"
                     "--One and a Half\\N303\r"
                     "--Double Spacing\\N304V\r"
                     "--Space After\\N305\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>  Font \\N5\r"
                     "--Shaston\\N280*11\r"
                     "--Geneva\\N281*22\r"
                     "--Helvetica\\N282*33\r"
                     "--Times\\N283*44\r"
                     "--Courier\\N284*55\r"
                     "--Venice\\N285V*66\r"
                     "--9 Point\\N290\r"
                     "--10 Point\\N291\r"
                     "--12 Point\\N292\r"
                     "--14 Point\\N293\r"
                     "--18 Point\\N294\r"
                     "--24 Point\\N295V\r"
                     "--Bigger\\N296*+=\r"
                     "--Smaller\\N297*-_\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>  Style \\N4\r"
                     "--Bold\\N270*Bb\r"
                     "--Italic\\N271*Ii\r"
                     "--Underline\\N272*Uu\r"
                     "--Plain\\N273*Pp\r"
                     "--Align Left\\N274*Ll\r"
                     "--Align Center\\N275*Ee\r"
                     "--Align Right\\N276*Rr\r"
                     "--Justify\\N277*Jj\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Edit \\N3\r"
                     "--Undo\\N265*Zz\r"
                     "--Redo\\N264V*Yy\r"
                     "--Cut\\N251*Xx\r"
                     "--Copy\\N252*Cc\r"
                     "--Paste\\N253*Vv\r"
                     "--Clear\\N254\r"
                     "--Select All\\N260*Aa\r"
                     "--Find...\\N310*Ff\r"
                     "--Find Again\\N311*Gg\r"
                     "--Replace All...\\N312*Hh\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>  File \\N2\r"
                     "--New\\N263*Nn\r"
                     "--Open...\\N259*Oo\r"
                     "--Open Sample\\N258\r"
                     "--Save\\N261*Ss\r"
                     "--Save As...\\N262\r"
                     "--Close\\N255V\r"
                     "--Quit\\N256*Qq\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>@\\XN1\r"
                     "--About GSX-Write\\N257V\r"
                     ".\r"), 0);
  FixAppleMenu(1);
  FixMenuBar();
  DrawMenuBar();
}

/* ---- styles ----------------------------------------------------------------------------- */

static void RefreshAll(void) {            /* after a change that alters how text looks but not its length */
  dirty = 1;
  CaretOff();
  InvalFace();
  StartDrawing(docWindow);
  LayoutDocument();
  if (caret > CaretMax()) caret = CaretMax();
  if (anchor > CaretMax()) anchor = CaretMax();
  StartDrawing(docWindow);
  DrawContents();
}

static void DoFace(int bit) {             /* toggle a face bit on the selection, or for the next typed character */
  gx_u32 lo = SelLo(), hi = SelHi(); gx_u8 f, nf;
  if (!Editable()) return;
  if (lo == hi) {
    gx_u8 cur = (pendFace >= 0) ? (gx_u8)pendFace : EffAt(ES(), (lo > 0) ? lo - 1 : lo)->face;
    pendFace = (cur & bit) ? (cur & ~bit) : (cur | bit);
    return;
  }
  f = EffAt(ES(), lo)->face;
  nf = (f & bit) ? (gx_u8)(f & ~bit) : (gx_u8)(f | bit);
  if (gx_story_format(ES(), lo, hi - lo, GP_FACE, &nf, 1) == GX_OK) RefreshAll();
}

/* Font by family: names go into the document's font table. Entry 0 is what unmarked text uses, so keep it Shaston. */
static void DoFont(int which) {
  gx_u32 lo = SelLo(), hi = SelHi(); gx_u8 v; int idx;
  if (!Editable()) return;
  if (doc->c.nfonts == 0 && gx_common_add_font(&doc->c, famName[0]) < 0) return;
  idx = gx_common_add_font(&doc->c, famName[which]);
  if (idx < 0) return;
  if (lo == hi) { pendFont = idx; return; }
  v = (gx_u8)idx;
  if (gx_story_format(ES(), lo, hi - lo, GP_FONT, &v, 1) == GX_OK) RefreshAll();
}

static void DoSize(int pt) {
  gx_u32 lo = SelLo(), hi = SelHi(); gx_u8 v[2];
  if (!Editable()) return;
  if (lo == hi) { pendSize = pt; return; }
  v[0] = (gx_u8)(pt * 8); v[1] = (gx_u8)((pt * 8) >> 8);
  if (gx_story_format(ES(), lo, hi - lo, GP_SIZE, v, 2) == GX_OK) RefreshAll();
}

static const int sizes[6] = { 9, 10, 12, 14, 18, 24 };
static void DoGrow(int dir) {             /* next size up or down from the one at the selection */
  gx_u32 lo = SelLo(); int pt, i;
  if (!Editable()) return;
  pt = (lo == SelHi() && pendSize >= 0) ? pendSize : EffAt(ES(), (lo == SelHi() && lo > 0) ? lo - 1 : lo)->size8 / 8;
  if (dir > 0) { for (i = 0; i < 6 && sizes[i] <= pt; i++) ; if (i < 6) DoSize(sizes[i]); }
  else { for (i = 5; i >= 0 && sizes[i] >= pt; i--) ; if (i >= 0) DoSize(sizes[i]); }
}

static void DoClearFormat(void) {         /* Plain: drop face, font and size */
  gx_u32 lo = SelLo(), hi = SelHi(); int i;
  static const gx_u8 ids[3] = { GP_FACE, GP_FONT, GP_SIZE };
  if (!Editable()) return;
  if (lo == hi) { pendFace = 0; pendFont = 0; pendSize = 12; return; }
  for (i = 0; i < 3; i++) if (gx_story_format(ES(), lo, hi - lo, ids[i], NULL, 0) == GX_OK && i) gx_story_undo_join(ES());
  RefreshAll();
}

/* Apply a property (or, with style >= 0, a paragraph style) to every paragraph the selection touches. */
static void ForPars(gx_u8 id, const void *val, gx_u32 n, int style) {
  gx_u32 lo = SelLo(), hi = SelHi(), off, st, pi; gx_story *story = ES(); int done1 = 0;
  if (!Editable() || cellStory) return;
  off = lo;
  do {
    pi = gx_story_par_index(story, off, &st);
    if (style >= 0 ? gx_story_par_style(story, off, (gx_u8)style) != GX_OK : gx_story_par_prop(story, off, id, val, n) != GX_OK) break;
    if (done1) gx_story_undo_join(story);
    done1 = 1;
    off = st + story->pars[pi].len;
  } while (off < hi && off < story->tlen);
  RefreshAll();
}
static void DoAlign(int al) { gx_u8 v = (gx_u8)al; ForPars(GP_ALIGN, &v, 1, -1); }
static void ParWord(gx_u8 id, int value) {
  gx_u8 v[2]; v[0] = (gx_u8)value; v[1] = (gx_u8)(value >> 8);
  ForPars(id, v, 2, -1);
}
static void DoIndent(int dir) {           /* half an inch, in eighth-points */
  gx_eff e; int v;
  if (!Editable() || cellStory) return;
  gx_eff_par(&doc->c, ES(), SelLo(), &e);
  v = e.indent_l + dir * 288;
  if (v < 0) v = 0;
  if (v > 2304) v = 2304;
  ParWord(GP_INDENT_L, v);
}
static void DoSpaceAfter(void) {          /* 12 points after each paragraph, or none */
  gx_eff e;
  if (!Editable() || cellStory) return;
  gx_eff_par(&doc->c, ES(), SelLo(), &e);
  ParWord(GP_SPACE_AFTER, e.space_after ? 0 : 96);
}
static void DoStyle(const char *name) {
  gx_u32 i, lo = SelLo(), hi = SelHi();
  if (!Editable() || cellStory) return;
  for (i = 0; i < doc->c.nstyles; i++) if (!strcmp(doc->c.styles[i].name, name)) break;
  if (i == doc->c.nstyles) { SysBeep(); return; }          /* this document has no such style */
  if (doc->c.styles[i].kind == GS_PARA) ForPars(0, NULL, 0, (int)doc->c.styles[i].id);
  else if (lo < hi && gx_story_set_run_style(ES(), lo, hi - lo, doc->c.styles[i].id) == GX_OK) RefreshAll();
  else SysBeep();
}

/* ---- save ------------------------------------------------------------------------------- */

static int WriteTo(const char *path) {
  gx_wbuf w; FILE *f; size_t n, want;
  gx_wb_init(&w);
  if (gx_wdoc_save(doc, &w) != 0 || w.err) { gx_wb_free(&w); return 0; }
  f = fopen(path, "wb");
  if (!f) { gx_wb_free(&w); return 0; }
  want = w.len;                       /* gx_wb_free clears the length, so keep it for the comparison */
  n = fwrite(w.p, 1, want, f);
  fclose(f);
  gx_wb_free(&w);
  return n == want;
}

static int SaveAs(void) {
  static SFReplyRec reply;
  static char prompt[] = "\pSave GSX Word file as:";
  static char defname[] = "\pUntitled";
  char path[130]; int n;
  if (!Editable()) return 0;
  SFPutFile(100, 50, (Pointer)prompt, (Pointer)defname, 15, &reply);
  if (!reply.good) return 0;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n);
  path[n] = 0;
  if (WriteTo(path)) { strncpy(curPath, path, sizeof curPath - 1); curPath[sizeof curPath - 1] = 0; curIsSample = 0; dirty = 0; return 1; }
  SysBeep();
  return 0;
}

static int DoSave(void) {                  /* returns 1 if the document is now saved */
  if (!Editable()) return 0;
  if (curIsSample || curPath[0] == 0) return SaveAs();   /* never overwrite the sample by accident */
  if (!WriteTo(curPath)) { SysBeep(); return 0; }
  dirty = 0;
  return 1;
}

/* ---- "Save changes?" dialog: a small modal window drawn by hand (same pattern as the start screen) ---- */

static GrafPortPtr askWin = NULL;
static const char askMsg[] = "Save changes to this document?";
static const char *askLabel[3] = { "Save", "Don't Save", "Cancel" };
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
  static ParamList wp; static char title[] = "\pGSX-Write";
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
  curFont = -1;
  if (docWindow) StartDrawing(docWindow);
  return result;
}

static int ConfirmClose(void) {            /* 1 = go ahead (saved or discarded), 0 = the user cancelled */
  int r;
  if (!dirty || !doc || docTextIsMessage) return 1;
  r = AskSave();
  if (r == 0) return 0;
  if (r == 1) return DoSave();
  dirty = 0;
  return 1;
}

/* ---- find and replace ------------------------------------------------------------------ */

#define FIND_MAX 40
static char findText[FIND_MAX + 1], replText[FIND_MAX + 1];
static const char *textPrompt;
static char *textBuf;

static void TextContents(void) {
  MoveTo(14, 16); DrawText((Pointer)textPrompt, (int)strlen(textPrompt));
  { Rect r; SetRect(&r, 12, 24, 308, 40); EraseRect(&r); FrameRect(&r); }
  MoveTo(16, 36); DrawText((Pointer)textBuf, (int)strlen(textBuf)); DrawChar('_');
  MoveTo(14, 58); DrawText((Pointer)"Return: OK    Esc: Cancel", 25);
}

/* One line of typed text. The old value stays until you type: Delete edits it. Returns 1 for OK. */
static int AskText(const char *prompt, char *buf) {
  static ParamList wp; static char title[] = "\pGSX-Write";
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
  StartDrawing(win); UseFont(0, 0); TextContents();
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
  curFont = -1;
  if (docWindow) StartDrawing(docWindow);
  return result;
}

static void FindNext(void) {
  long at; gx_u32 n = (gx_u32)strlen(findText);
  if (!Editable() || cellStory || !n) return;
  at = gx_story_find(doc->body, SelHi(), findText, n, 0);
  if (at < 0) at = gx_story_find(doc->body, 0, findText, n, 0);     /* wrap around */
  if (at < 0) { SysBeep(); return; }
  SetCaret((gx_u32)at, 0); SetCaret((gx_u32)at + n, 1);
  StartDrawing(docWindow); DrawContents();
}

static void DoFind(void) {
  if (!Editable()) return;
  if (AskText("Find:", findText)) FindNext();
}

static void DoReplaceAll(void) {
  if (!Editable() || cellStory) return;
  if (!AskText("Replace every:", findText) || !findText[0] || !AskText("With:", replText)) return;
  SetCaret(0, 0);
  if (gx_story_replace_all(doc->body, findText, (gx_u32)strlen(findText), replText, (gx_u32)strlen(replText), 0)) RefreshAll();
  else SysBeep();
}

static int DoNew(void) {
  gx_wdoc *d;
  if (!ConfirmClose()) return 0;
  d = gx_wdoc_new();
  if (!d) return 0;
  FreeDocument();
  doc = d; curPath[0] = 0; curIsSample = 0; pendFace = pendFont = pendSize = -1; dirty = 0;
  InvalFace();
  SetDocText("", 0);
  return 1;
}

/* Show the Standard File dialog and open the chosen file. Returns 1 if a file was chosen and loaded. */
static int OpenWithDialog(void) {
  static SFReplyRec reply;
  static char prompt[] = "\pOpen a GSX Word file:";
  char path[130]; int n;
  if (!ConfirmClose()) return 0;
  SFGetFile(100, 50, (Pointer)prompt, NULL, NULL, &reply);
  if (!reply.good) return 0;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n);
  path[n] = 0;
  LoadDocument(path);
  return 1;
}

static void ShowDocument(void) {            /* a fresh window each time, so scroll position starts at the top */
  CloseDocWindow();
  OpenDocWindow();
  if (docWindow) { StartDrawing(docWindow); DrawContents(); }
}

static void HandleMenu(int item) {
  int menu = (int)(lastEvent.wmTaskData >> 16);   /* read now: the save dialog reuses lastEvent */
  switch (item) {
    case file_Open:    if (ConfirmClose()) { LoadDocument(SAMPLE_PATH); ShowDocument(); } break;
    case file_OpenDlg: if (OpenWithDialog()) ShowDocument(); break;
    case 265:        DoUndo(); break;          /* Edit > Undo (not a reserved system-edit id) */
    case 251:        DoCut(); break;
    case 252:        DoCopy(); break;
    case 253:        DoPaste(); break;
    case 254:        DeleteSelection(); break;
    case 260:        DoSelectAll(); break;
    case 261:        DoSave(); break;
    case 263:        if (DoNew()) ShowDocument(); break;
    case 262:        SaveAs(); break;
    case 270:        DoFace(GF_BOLD); break;
    case 271:        DoFace(GF_ITALIC); break;
    case 272:        DoFace(GF_UNDERLINE); break;
    case 273:        DoClearFormat(); break;
    case 280: case 281: case 282: case 283: case 284: case 285: DoFont(item - 280); break;
    case 290: case 291: case 292: case 293: case 294: case 295: DoSize(sizes[item - 290]); break;
    case 296:        DoGrow(1); break;
    case 297:        DoGrow(-1); break;
    case 274:        DoAlign(GA_LEFT); break;
    case 275:        DoAlign(GA_CENTER); break;
    case 276:        DoAlign(GA_RIGHT); break;
    case 277:        DoAlign(GA_JUSTIFY); break;
    case 300:        DoIndent(1); break;
    case 301:        DoIndent(-1); break;
    case 302:        ParWord(GP_LINE_SPACING, 100); break;
    case 303:        ParWord(GP_LINE_SPACING, 150); break;
    case 304:        ParWord(GP_LINE_SPACING, 200); break;
    case 305:        DoSpaceAfter(); break;
    case 310:        DoFind(); break;
    case 311:        FindNext(); break;
    case 312:        DoReplaceAll(); break;
    case 320:        DoStyle("Normal"); break;
    case 321:        DoStyle("Heading 1"); break;
    case 322:        DoStyle("Heading 2"); break;
    case 323:        DoStyle("Title"); break;
    case 324:        DoStyle("Strong"); break;
    case 325:        DoStyle("Emphasis"); break;
    case file_Close: if (ConfirmClose()) CloseDocWindow(); break;
    case file_Quit:  if (ConfirmClose()) done = 1; break;
    case 264:        DoRedo(); break;
    case apple_About:
      SetDocText("GSX-Write 0.3 - part of the GSX Office Suite (MIT).", 1);
      OpenDocWindow();
      if (docWindow) { StartDrawing(docWindow); DrawContents(); }
      break;
    default: break;
  }
  HiliteMenu(0, menu);
}

/* ---- main ---------------------------------------------------------------------------------- */

int main(void) {
  int event; LongWord lastBlink = 0;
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
  LoadDocument(SAMPLE_PATH);
  OpenDocWindow();
  done = 0;
  do {
    event = TaskMaster(0x076E, &lastEvent);
    switch (event) {
      case wInSpecial:
      case wInMenuBar:  HandleMenu((int)lastEvent.wmTaskData); break;
      case wInGoAway:   if (ConfirmClose()) CloseDocWindow(); break;
      case wInContent:  ClickInContent(); break;
      case keyDownEvt:
      case autoKeyEvt:  TypeKey((int)(lastEvent.message & 0xFF), lastEvent.modifiers); break;
      default:
        if (docWindow && Editable() && anchor == caret) {           /* blink the caret about twice a second */
          LongWord now = TickCount();
          if (now - lastBlink >= 30) { lastBlink = now; if (caretShown) CaretOff(); else CaretOn(); }
        }
        break;
    }
  } while (!done);
  CloseDocWindow();
  FreeDocument();
  if (docText) free(docText);
  enddesk();
  return 0;
}
