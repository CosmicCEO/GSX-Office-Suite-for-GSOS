/* GSX-Slides: the presentation front end for the GSX Office Suite, on the portable GSX Deck core.
 *
 * One window: the slide list on the left, the current slide on the right.
 * Text boxes use the same story, layout and drawing code as GSX-Write: click in a box to edit, drag or Shift-arrows
 * to select, styles, fonts, sizes, colour, alignment, bullets and numbering, find and replace.
 * Objects: rectangle, ellipse and line, fill and line colours. Click a shape (or the edge of a text box) to select
 * it; drag it to move, drag its corner handle to size it, or use arrows and Shift-arrows; Arrange orders it.
 * Cut, Copy and Paste act on the selected text, else the selected object, else the slide.
 * Show (Apple-G from the start, Apple-R from this slide): Space / Return / Right / Down = next,
 * Left / Up / Delete = previous, Esc or Q ends. Design: footer, slide numbers, dark background, Notes Page.
 * Table boxes keep plain text: Tab starts the next cell, Return the next row. File > Import Outline reads a text file.
 * Undo and redo: text in the box being edited first, then saved copies of the whole deck (one per box visit).
 * Not yet: images, text formatting in tables, rotating, grouping.
 *
 * Same program shape as gsxview.c and gsxgrid.c. */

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
#include <font.h>
#include <locator.h>

#include "gsx_deck.h"

#define apple_About  257
#define edit_Undo    250
#define file_Close   255
#define file_Quit    256
#define file_Open    258      /* Open Sample */
#define file_OpenDlg 259
#define file_Save    261
#define file_SaveAs  262
#define file_New     263
#define show_Start   290
#define show_Here    291
#define slide_New    300
#define slide_Title  301
#define slide_Dup    302
#define slide_Delete 303
#define slide_Up     304
#define slide_Down   305
#define slide_Only   306
#define slide_Blank  307
#define slide_Table  308
#define slide_DelBox 309
#define dsn_Footer   340
#define dsn_Numbers  341
#define dsn_Dark     342
#define dsn_Notes    343
#define file_Outline 344
#define tab_Column   345
#define OUTLINE_MAX  8000
#define tran_Kind    310      /* 310 + GT_xxx */
#define edit_Redo    266
#define edit_All     267
#define edit_Find    268
#define edit_Next    269
#define edit_Replace 270
#define ins_Rect     350
#define ins_Oval     351
#define ins_Line     352
#define ins_Text     353
#define arr_Front    360      /* front, forward, backward, back */
#define arr_Fill     364
#define arr_Line     365
#define txt_Bold     370      /* bold, italic, underline, outline, shadow */
#define txt_Font     375      /* 375 + index into famName - 1 */
#define txt_Larger   380
#define txt_Smaller  381
#define txt_Color    382
#define txt_Strike   383
#define txt_Back     384
#define par_Left     390      /* left, centre, right */
#define par_Bullets  394
#define par_Numbers  395
#define CLIP_MAX     8000
#define tran_Dir     320      /* 320 + direction */

#define SAMPLE_PATH ":GSX.OFFICE:SAMPLES:INTRO"
#define MAX_FILE    60000L
#define LIST_ROW    12
#define LIST_W      168
#define TEXT_LINE   11
#define FIND_MAX    40
#define MAX_LINES   48

static int done;
static WmTaskRec lastEvent;
static GrafPortPtr docWindow = NULL;    /* the editor window */
static GrafPortPtr showWindow = NULL;   /* the show window, while a show runs */
static GrafPortPtr askWin = NULL;
static char winTitle[] = "\pGSX-Slides";
static char showTitle[] = "\p";

static gx_deck *deck = NULL;
static const char *message = NULL;
static gx_u32 cur = 0;                  /* selected slide / current slide in a show */
static gx_u32 top = 0;                  /* first slide shown in the list */
static int editBox = -1;                /* box being edited on slide cur, or -1 */
static gx_u32 caret = 0;                /* byte offset in that box's story */
static int dirty = 0;
static char curPath[130];
static Rect stage;                      /* where the current slide is drawn */
static Rect notesRect;                  /* and, on the notes page, its notes */
static int notesPage = 0;
static gx_box notesBox;                 /* stands in for a box, so the notes are edited like any other text */
#define BOX_NOTES 1000
static gx_u32 anchor = 0;               /* other end of the text selection */
static int selBox = -1;                 /* object selected (not being edited) on slide cur, or -1 */
static int pendFace = -1;               /* style chosen with nothing selected: for the next typed character */
static gx_deck *clip = NULL;            /* the copied slide or object */
static int clipIsSlide = 0;
static int viewPct = 40;                /* document points to screen points, percent, for the slide being drawn */

static const char *transName[] = { "none", "Cut", "Fade", "Wipe", "Push", "Cover", "Uncover", "Split", "Blinds" };
static const char *dirName[] = { "left", "right", "up", "down" };

/* ---- document ----------------------------------------------------------------------------- */

static gx_hist hist;                    /* undo and redo */
static int textMarked = 0;              /* this visit to a box already has its undo step */

static void Reset(void) { cur = 0; top = 0; editBox = -1; selBox = -1; caret = 0; anchor = 0; dirty = 0; message = NULL; }

static void FreeDeck(void) {
  if (deck) { gx_deck_free(deck); deck = NULL; }
  curPath[0] = 0;
  gx_hist_clear(&hist);
  Reset();
}

static void Mark(void) {                       /* call before changing the deck */
  gx_wbuf w;
  if (!deck) return;
  gx_wb_init(&w);
  if (gx_deck_save(deck, &w) != 0 || w.err) { gx_wb_free(&w); SysBeep(); return; }
  gx_hist_mark(&hist, &w, cur);
}
static void MarkText(void) { if (!textMarked) { Mark(); textMarked = 1; } }

static void LoadDeck(const char *path) {
  FILE *f; unsigned char *buf; size_t n; gx_deck *d = NULL; int rc;
  FreeDeck();
  f = fopen(path, "rb");
  if (!f) { message = "Could not open that file."; return; }
  { long size;                                  /* ask for only what the file needs: memory is short */
    if (fseek(f, 0L, SEEK_END) || (size = ftell(f)) < 0 || size > MAX_FILE) size = MAX_FILE;
    rewind(f);
    buf = (unsigned char *)malloc((size_t)size + 1); }
  if (!buf) { fclose(f); message = "Out of memory."; return; }
  n = fread(buf, 1, (size_t)MAX_FILE, f);
  fclose(f);
  rc = gx_deck_load(buf, (gx_u32)n, &d);
  free(buf);
  if (rc != 0 || !d) { if (d) gx_deck_free(d); message = "This is not a GSX-Slides file."; return; }
  deck = d;
  gx_deck_defaults(deck);
  if (strcmp(path, SAMPLE_PATH)) { strncpy(curPath, path, sizeof curPath - 1); curPath[sizeof curPath - 1] = 0; }
}

static void NewDeck(void) {
  FreeDeck();
  deck = gx_deck_new();
  if (deck && gx_deck_add_slide(deck, deck->layouts[0].oid, 0, NULL)) FreeDeck();
  if (!deck) message = "Out of memory.";
}

/* First line of the title box of a slide, copied as printable ASCII. */
static void SlideTitle(const gx_slide *s, char *out, int max) {
  gx_u32 k; int n = 0;
  out[0] = 0;
  for (k = 0; k < s->nboxes; k++) {
    const gx_box *b = &s->boxes[k];
    gx_story *st;
    if (b->kind != GB_TEXT || (b->role != GR_TITLE)) continue;
    st = gx_deck_box_story(deck, b);
    if (!st) continue;
    {
      gx_u32 i;
      for (i = 0; i < st->tlen && n < max - 1; i++) {
        unsigned char c = st->text[i];
        if (c == GM_CR) break;
        if (c >= 32 && c < 127) out[n++] = (char)c;
      }
    }
    break;
  }
  out[n] = 0;
  if (n == 0) { strncpy(out, "(untitled)", (size_t)max - 1); out[max - 1] = 0; }
}

static const gx_common *Common(void) { return deck ? &deck->c : NULL; }
#include "gsxtext.h"

static const int ptSteps[6] = { 9, 10, 12, 14, 18, 24 };
static int FacePt(gx_u16 size8, gx_u8 face) {
  unsigned pt = (unsigned)(size8 >> 3); int i;
  if (viewPct != 100) pt = pt * (unsigned)viewPct / 100u;          /* 16-bit: this runs for every character */
  for (i = 5; i > 0 && (unsigned)ptSteps[i] > pt; i--) ;
  pt = (unsigned)ptSteps[i];
  return (face & (GF_SUPER | GF_SUB)) ? (int)(pt * 2 + 2) / 3 : (int)pt;
}
static gx_u16 Measure(void *ctx, gx_u8 font, gx_u16 size8, gx_u8 face, gx_u8 ch) {
  (void)ctx;
  return (gx_u16)(PxWidth(font, size8, face, ch) * 8);
}

/* ---- drawing a slide ------------------------------------------------------------------------- */

static int TextW(const char *s, int n) {
  int w = 0, i;
  for (i = 0; i < n; i++) w += CharWidth((int)(unsigned char)s[i]);
  return w;
}

static int MapX(long x, const Rect *dst) { return dst->h1 + (int)((x * (long)(dst->h2 - dst->h1)) / (long)deck->sw); }
static int MapY(long y, const Rect *dst) { return dst->v1 + (int)((y * (long)(dst->v2 - dst->v1)) / (long)deck->sh); }

static void BoxRect(const gx_box *b, const Rect *dst, Rect *r) {
  if (b == &notesBox) { *r = notesRect; return; }
  r->h1 = MapX(b->x, dst); r->v1 = MapY(b->y, dst);
  r->h2 = MapX((long)b->x + b->w, dst); r->v2 = MapY((long)b->y + b->h, dst);
}

/* ---- tables: plain text, one "line" per cell, columns of equal width, a row per paragraph ------ */

#define TEXT_LINE   11
#define MAX_LINES   48
typedef struct { gx_u32 start, end; int x, y, rx; } TLine;   /* bytes [start, end) at (x, baseline y); rx: the cell's right edge */
static TLine lines[MAX_LINES];
static int nlines, ncols;

static int ByteW(gx_u8 c) { return c >= 32 && c < 127 ? CharWidth((int)c) : 0; }
static int SpanW(const gx_u8 *t, gx_u32 a, gx_u32 b) { int w = 0; while (a < b) w += ByteW(t[a++]); return w; }
static void DrawBytes(const gx_u8 *t, gx_u32 a, gx_u32 b, int x, int y) {
  static char buf[256]; int n = 0;
  for (; a < b && n < 255; a++) if (t[a] >= 32 && t[a] < 127) buf[n++] = (char)t[a];
  if (n) { MoveTo(x, y); DrawText((Pointer)buf, n); }
}
/* A table: one "line" per cell, columns of equal width, a row per paragraph. */
static void WrapTable(const gx_story *st, const Rect *r) {
  gx_u32 i, start = 0; int col = 0, row = 0, w;
  ncols = 1;
  for (i = 0; i < st->tlen; i++) {
    if (st->text[i] == 9) { if (++col + 1 > ncols) ncols = col + 1; }
    else if (st->text[i] == GM_CR) col = 0;
  }
  w = (r->h2 - r->h1) / ncols;
  nlines = 0; col = 0;
  for (i = 0; i < st->tlen; i++) {
    if (st->text[i] != 9 && st->text[i] != GM_CR) continue;
    if (nlines < MAX_LINES) {
      lines[nlines].start = start; lines[nlines].end = i;
      lines[nlines].x = r->h1 + col * w + 3; lines[nlines].y = r->v1 + row * (TEXT_LINE + 1) + 9;
      lines[nlines].rx = r->h1 + (col + 1) * w; nlines++;
    }
    start = i + 1;
    if (st->text[i] == GM_CR) { col = 0; row++; } else col++;
  }
}

static void DrawTable(const gx_story *st, const Rect *r) {
  int k, rows, w, c;
  WrapTable(st, r);
  if (!nlines) return;
  rows = (lines[nlines - 1].y - r->v1 - 9) / (TEXT_LINE + 1) + 1;
  w = (r->h2 - r->h1) / ncols;
  for (k = 0; k <= rows; k++) { MoveTo(r->h1, r->v1 + k * (TEXT_LINE + 1)); LineTo(r->h1 + ncols * w, r->v1 + k * (TEXT_LINE + 1)); }
  for (c = 0; c <= ncols; c++) { MoveTo(r->h1 + c * w, r->v1); LineTo(r->h1 + c * w, r->v1 + rows * (TEXT_LINE + 1)); }
}

/* ---- text boxes: the core lays out, gsxtext.h draws ------------------------------------------- */

static gx_layout lay;                   /* of the box last laid out */
static int haveLay = 0;
static int boxX, boxY;                  /* where its lines start */

static int LayBox(const gx_box *b, const gx_story *st, const Rect *r) {
  int w = (r->h2 - r->h1) - 8;
  if (haveLay) { gx_layout_free(&lay); haveLay = 0; }
  gx_layout_zoom = (gx_u16)(b == &notesBox ? 100 : viewPct);
  if (w < 16) w = 16;
  boxX = r->h1 + 4; boxY = r->v1 + 1;
  if (gx_layout_story(&deck->c, NULL, st, (gx_u16)(w * 8), 0, Measure, NULL, &lay) != 0) return 0;
  haveLay = 1;
  return 1;
}

/* the attributes at an offset; kept while the run and the paragraph stay the same */
static const gx_story *effSt; static gx_u32 effFrom, effTo; static gx_eff eff;
static const gx_eff *EffAt(const gx_story *st, gx_u32 off) {
  gx_u32 ps = 0, rs = 0, pe, re, pi, ri;
  if (st == effSt && off >= effFrom && off < effTo) return &eff;
  gx_eff_par(&deck->c, st, off, &eff); gx_eff_char(&deck->c, st, off, &eff);
  pi = gx_story_par_index(st, off, &ps); ri = gx_story_run_index(st, off, &rs);
  pe = ps + st->pars[pi].len; re = rs + st->runs[ri].len;
  effSt = st; effFrom = ps > rs ? ps : rs; effTo = pe < re ? pe : re;
  if (effTo <= off) effTo = off + 1;
  return &eff;
}
static void EffStale(void) { effSt = NULL; }

#define TAB_PX 36
static int TabW(int fromLineStart) { return TAB_PX - fromLineStart % TAB_PX; }

static int CharW(const gx_story *st, gx_u32 off) {
  unsigned char c = st->text[off]; const gx_eff *e;
  if (c < 32 || c == 127) return 0;
  e = EffAt(st, off);
  return PxWidth(e->font, e->size8, e->face, c);
}
static int Ascent(const gx_line *ln) { int h = (int)(ln->height / 8); return h + 1 - (h / 5 > 3 ? h / 5 : 3); }

static void DrawLineText(const gx_story *st, const gx_line *ln) {
  char buf[96]; int n = 0, pt = 0, fg = 0, bg = 15; gx_u32 i; gx_u8 face = 0; Word fam = 0; Point p0, p1;
  MoveTo(boxX + ln->x / 8, boxY + (int)(ln->y / 8) + Ascent(ln));
  GetPen(&p0);
  for (i = ln->start; i < ln->start + ln->len && i < st->tlen; i++) {
    unsigned char c = st->text[i]; const gx_eff *e; Word f; int ef, eb, ept;
    if (c == 9) {
      if (n) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); n = 0; }
      GetPen(&p1); Move(TabW(p1.h - p0.h), 0);
      continue;
    }
    if (c < 32 || c == 127) continue;
    e = EffAt(st, i); f = FamOf(e->font); ef = QDColor(e->color, 0); eb = QDColor(e->back, 15); ept = FacePt(e->size8, e->face);
    if (n && (e->face != face || f != fam || ept != pt || ef != fg || eb != bg || n >= 95)) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); n = 0; }
    face = e->face; fam = f; pt = ept; fg = ef; bg = eb;
    buf[n++] = (char)c;
  }
  if (n) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); }
  SetTextFace(0);
  UseFont(0, 0);
}

static void DrawBoxText(const gx_box *b, const gx_story *st, const Rect *r) {
  gx_u32 i; int k;
  if (b->kind == GB_TABLE) {
    DrawTable(st, r);
    for (k = 0; k < nlines; k++) DrawBytes(st->text, lines[k].start, lines[k].end, lines[k].x, lines[k].y);
    return;
  }
  EffStale();
  if (!LayBox(b, st, r)) return;
  for (i = 0; i < lay.nlines; i++) {
    const gx_line *ln = &lay.lines[i];
    if (boxY + (int)(ln->y / 8) > r->v2 + 12) break;
    DrawLineText(st, ln);
    if (ln->start == 0 || st->text[ln->start - 1] == GM_CR) {
      const gx_eff *e = EffAt(st, ln->start);
      if (e->list) {                       /* bullet or number in the room the list indent leaves */
        char m[12]; int n = 1;
        m[0] = (char)0xA5;
        if (e->list == GL_NUMBER) n = sprintf(m, "%lu.", (unsigned long)gx_story_list_number(&deck->c, st, ln->start));
        MoveTo(boxX + ln->x / 8 - GX_LIST_INDENT / 8 + 8, boxY + (int)(ln->y / 8) + Ascent(ln));
        UseFont(0, 0); DrawText((Pointer)m, n);
      }
    }
  }
}

static int Dark(void) {
  gx_u8 bg = deck && deck->nmasters ? deck->masters[0].bg : 1;
  return bg < deck->c.npalette && deck->c.palette[bg] == 0;
}

static void PenColor(int n) { if (n == 0) SetSolidPenPat(0); else Dither(n); }

static void DrawShape(const gx_box *b, Rect *r) {
  int fill = QDColor(b->fill, -1), line = QDColor(b->line, -1);
  if (b->kind == GB_LINE) { if (line >= 0) { PenColor(line); MoveTo(r->h1, r->v1); LineTo(r->h2, r->v2); } }
  else {
    if (fill >= 0) { PenColor(fill); if (b->kind == GB_ELLIPSE) PaintOval(r); else PaintRect(r); }
    if (line >= 0) { PenColor(line); if (b->kind == GB_ELLIPSE) FrameOval(r); else FrameRect(r); }
  }
  SetSolidPenPat(0);
}

/* What every slide gets from the master: the footer line and the slide number. */
static void DrawMaster(gx_u32 idx, const Rect *dst) {
  gx_u32 k; const gx_master *m = &deck->masters[0];
  for (k = 0; k < m->nboxes; k++) {
    const gx_box *b = &m->boxes[k]; gx_story *st = gx_deck_box_story(deck, b); Rect r; char num[8]; int n;
    if (!st) continue;
    BoxRect(b, dst, &r);
    if (b->role == GR_NUMBER) { n = sprintf(num, "%lu", (unsigned long)(idx + 1)); MoveTo(r.h1, r.v1 + 8 < dst->v2 - 2 ? r.v1 + 8 : dst->v2 - 2); DrawText((Pointer)num, n); }
    else DrawBytes(st->text, 0, st->tlen, r.h1 + 4, r.v1 + 8 < dst->v2 - 2 ? r.v1 + 8 : dst->v2 - 2);
  }
}

/* Draws slide idx into dst (the port's clip decides what shows), shifted by (dx, dy).
 * shortcut: a dark slide is drawn light and turned over, so colours come out reversed on it. */
static void DrawSlide(gx_u32 idx, const Rect *dstIn, int dx, int dy) {
  Rect dst; const gx_slide *s; gx_u32 k;
  dst = *dstIn; dst.h1 += dx; dst.h2 += dx; dst.v1 += dy; dst.v2 += dy;
  if (!deck || idx >= deck->nslides) return;
  s = &deck->slides[idx];
  viewPct = dst.v2 - dst.v1 >= 170 ? 50 : 40;
  curFont = -1; UseFont(0, 0);
  EraseRect(&dst);
  for (k = 0; k < s->nboxes; k++) {
    const gx_box *b = &s->boxes[k];
    Rect r;
    BoxRect(b, &dst, &r);
    if (b->kind == GB_RECT || b->kind == GB_ROUND || b->kind == GB_ELLIPSE || b->kind == GB_LINE) { DrawShape(b, &r); continue; }
    if (GX_BOX_HAS_STORY(b->kind)) { gx_story *st = gx_deck_box_story(deck, b); if (st) DrawBoxText(b, st, &r); }
  }
  UseFont(0, 0);
  DrawMaster(idx, &dst);
  if (Dark()) InvertRect(&dst);
}

/* ---- transitions ------------------------------------------------------------------------------ */

#define STEPS 8

static void ClipTo(int h1, int v1, int h2, int v2) { Rect c; c.h1 = h1; c.v1 = v1; c.h2 = h2; c.v2 = v2; ClipRect(&c); }

/* Movement (dir: left, right, up, down) of the incoming picture; the strip is the part of the screen it has reached. */
static void Transition(gx_u32 from, gx_u32 to, int kind, int dir) {
  Rect full, strip, rest; int i, W, H;
  GetPortRect(&full);
  W = full.h2 - full.h1; H = full.v2 - full.v1;
  if (kind == GT_NONE || kind == GT_CUT) { DrawSlide(to, &full, 0, 0); return; }
  for (i = 1; i <= STEPS; i++) {
    int f = (W * i) / STEPS, g = (H * i) / STEPS;
    int mx = dir == 0 ? -f : dir == 1 ? f : 0, my = dir == 2 ? -g : dir == 3 ? g : 0;       /* distance moved */
    int ix = dir == 0 ? W - f : dir == 1 ? f - W : 0, iy = dir == 2 ? H - g : dir == 3 ? g - H : 0;   /* incoming offset */
    strip = full; rest = full;
    if (dir == 0) { strip.h1 = full.h2 - f; rest.h2 = strip.h1; }
    else if (dir == 1) { strip.h2 = full.h1 + f; rest.h1 = strip.h2; }
    else if (dir == 2) { strip.v1 = full.v2 - g; rest.v2 = strip.v1; }
    else { strip.v2 = full.v1 + g; rest.v1 = strip.v2; }
    switch (kind) {
      case GT_WIPE:
        ClipRect(&strip); DrawSlide(to, &full, 0, 0); break;
      case GT_PUSH:
        ClipRect(&rest); DrawSlide(from, &full, mx, my); ClipRect(&strip); DrawSlide(to, &full, ix, iy); break;
      case GT_COVER:
        ClipRect(&strip); DrawSlide(to, &full, ix, iy); break;
      case GT_UNCOVER:
        ClipRect(&rest); DrawSlide(from, &full, mx, my); ClipRect(&strip); DrawSlide(to, &full, 0, 0); break;
      case GT_SPLIT:
        if (dir >= 2) ClipTo(full.h1, full.v1 + (H - g) / 2, full.h2, full.v1 + (H + g) / 2);
        else ClipTo(full.h1 + (W - f) / 2, full.v1, full.h1 + (W + f) / 2, full.v2);
        DrawSlide(to, &full, 0, 0); break;
      case GT_BLINDS: case GT_FADE: default: {
        int band, bh = H / STEPS + 1;
        for (band = 0; band < STEPS; band++) {      /* growing strips from each band's top (fade is the same, finer) */
          int vt = full.v1 + band * bh;
          ClipTo(full.h1, vt, full.h2, vt + (bh * i) / STEPS + 1); DrawSlide(to, &full, 0, 0);
        }
        break; }
    }
  }
  ClipRect(&full);
  DrawSlide(to, &full, 0, 0);
}

/* ---- the show ---------------------------------------------------------------------------------- */

static void ShowDraw(void) {
  Rect r;
  if (!showWindow) return;
  GetPortRect(&r);
  ClipRect(&r);
  DrawSlide(cur, &r, 0, 0);
}

static void RedrawWindow(void);
static int AskText(const char *prompt, char *buf);
static void Mark(void);
static void ShowDeck(void);
static void DrawMaster(gx_u32 idx, const Rect *dst);
static int Dark(void);

static void StartShow(gx_u32 first) {
  static ParamList wp;
  if (!deck || first >= deck->nslides || showWindow) return;
  editBox = -1; selBox = -1; cur = first;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0x2020;             /* no frame parts: visible, no title, no bars */
  wp.wTitle      = (Pointer)showTitle;
  wp.wDataH = 0; wp.wDataW = 0;
  wp.wMaxH = 200; wp.wMaxW = 640;
  wp.wPosition.v1 = 13; wp.wPosition.h1 = 0; wp.wPosition.v2 = 200; wp.wPosition.h2 = 640;
  wp.wPlane = (GrafPortPtr)topMost;
  showWindow = NewWindow(&wp);
  if (!showWindow) return;
  SetContentDraw((VoidProcPtr)ShowDraw, showWindow);
  HideCursor();
  StartDrawing(showWindow);
  ShowDraw();
}

static void EndShow(void) {
  if (showWindow) { CloseWindow(showWindow); showWindow = NULL; ShowCursor(); RedrawWindow(); }
}

static void GoTo(gx_u32 to) {
  gx_u32 from = cur;
  if (!showWindow || !deck || to >= deck->nslides || to == from) return;
  StartDrawing(showWindow);
  Transition(from, to, deck->slides[to].tran.kind, deck->slides[to].tran.dir);
  cur = to;
}

static void ShowKey(int c) {
  switch (c) {
    case ' ': case 0x0D: case 0x15: case 0x0A: GoTo(cur + 1); break;
    case 0x08: case 0x0B: case 0x7F: if (cur > 0) GoTo(cur - 1); break;
    case 0x1B: case 'q': case 'Q': EndShow(); break;
    default: break;
  }
}

/* ---- the editor window: list | current slide | status line ---------------------------------------- */

static gx_box *EditBox(void) {
  if (editBox == BOX_NOTES && deck && cur < deck->nslides && deck->slides[cur].notes_oid) {
    memset(&notesBox, 0, sizeof notesBox); notesBox.kind = GB_TEXT; notesBox.ref = deck->slides[cur].notes_oid;
    return &notesBox;
  }
  if (editBox < 0 || !deck || cur >= deck->nslides || (gx_u32)editBox >= deck->slides[cur].nboxes) return NULL;
  return &deck->slides[cur].boxes[editBox];
}

static int ListRows(void) { Rect r; GetPortRect(&r); return (r.v2 - r.v1 - 4) / LIST_ROW; }

static void DrawRow(gx_u32 i, int y) {
  char t[24], row[40]; int n; Rect b;
  SlideTitle(&deck->slides[i], t, 19);
  n = sprintf(row, "%2lu %s", (unsigned long)(i + 1), t);
  b.v1 = y; b.v2 = y + LIST_ROW; b.h1 = 0; b.h2 = LIST_W - 2;
  EraseRect(&b);
  MoveTo(6, y + 9); DrawText((Pointer)row, n);
  if (i == cur) InvertRect(&b);
}

static gx_u32 SelLo(void) { return anchor < caret ? anchor : caret; }
static gx_u32 SelHi(void) { return anchor < caret ? caret : anchor; }
static gx_u32 CaretMax(const gx_story *st) { return st->tlen ? st->tlen - 1 : 0; }

static int LineOf(gx_u32 off) {
  gx_u32 i;
  for (i = 0; i < lay.nlines; i++) if (off >= lay.lines[i].start && off < lay.lines[i].start + lay.lines[i].len) return (int)i;
  return (int)lay.nlines - 1;
}
static int XAt(const gx_story *st, const gx_line *ln, gx_u32 off) {
  int x = 0; gx_u32 i;
  for (i = ln->start; i < off && i < ln->start + ln->len; i++) x += st->text[i] == 9 ? TabW(x) : CharW(st, i);
  return boxX + ln->x / 8 + x;
}
static gx_u32 OffsetAt(const gx_story *st, int h, int v) {
  gx_u32 i; int k = 0, x = 0; const gx_line *ln;
  if (!haveLay || !lay.nlines) return 0;
  for (k = 0; k + 1 < (int)lay.nlines; k++) if (v < boxY + (int)(lay.lines[k].y / 8) + (int)(lay.lines[k].height / 8) + 1) break;
  ln = &lay.lines[k]; h -= boxX + ln->x / 8;
  for (i = ln->start; i < ln->start + ln->len; i++) {
    int w;
    if (st->text[i] == GM_CR || st->text[i] == 0x0B) break;
    w = st->text[i] == 9 ? TabW(x) : CharW(st, i);
    if (h < x + w / 2) return i;
    x += w;
  }
  if (i > ln->start && i == ln->start + ln->len && st->text[i - 1] == ' ') i--;     /* end of a wrapped line */
  return i;
}

/* the caret, or the selection, over the box just drawn (the layout is its) */
static void DrawCaret(const gx_box *b, const gx_story *st) {
  gx_u32 i; Rect r;
  if (b->kind == GB_TABLE) {
    int k;
    for (k = nlines - 1; k >= 0; k--) if (caret >= lines[k].start) {
      int x = lines[k].x + SpanW(st->text, lines[k].start, caret);
      MoveTo(x, lines[k].y - 8); LineTo(x, lines[k].y + 1);
      return;
    }
    return;
  }
  if (!haveLay || !lay.nlines) return;
  if (anchor == caret) {
    const gx_line *ln = &lay.lines[LineOf(caret)]; int x = XAt(st, ln, caret);
    MoveTo(x, boxY + (int)(ln->y / 8)); LineTo(x, boxY + (int)(ln->y / 8) + (int)(ln->height / 8));
    return;
  }
  for (i = 0; i < lay.nlines; i++) {
    const gx_line *ln = &lay.lines[i];
    gx_u32 s0 = SelLo() > ln->start ? SelLo() : ln->start, e0 = SelHi() < ln->start + ln->len ? SelHi() : ln->start + ln->len;
    if (s0 >= e0) continue;
    r.v1 = boxY + (int)(ln->y / 8); r.v2 = r.v1 + (int)(ln->height / 8) + 1;
    r.h1 = XAt(st, ln, s0); r.h2 = XAt(st, ln, e0);
    if (r.h2 > r.h1) InvertRect(&r);
  }
}

static unsigned char grayMask[8] = { 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA };
static unsigned char solidMask[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
#define HANDLE_W 8
#define HANDLE_H 5

static gx_box *SelBox(void) {
  if (selBox < 0 || !deck || cur >= deck->nslides || (gx_u32)selBox >= deck->slides[cur].nboxes) return NULL;
  return &deck->slides[cur].boxes[selBox];
}

/* the frame of the box being edited, then its caret */
static void DrawEditMarks(void) {
  gx_box *b = EditBox(); gx_story *st; Rect r;
  if (!b) return;
  st = gx_deck_box_story(deck, b);
  BoxRect(b, &stage, &r);
  if (Dark() && b != &notesBox) SetSolidPenPat(15);          /* black marks would not show */
  if (b != &notesBox) { FrameRect(&r); InsetRect(&r, -2, -1); FrameRect(&r); InsetRect(&r, 2, 1); }
  if (st) {
    if (b->kind == GB_TABLE) WrapTable(st, &r); else { EffStale(); LayBox(b, st, &r); }
    DrawCaret(b, st);
  }
  SetSolidPenPat(0);
}

/* The slide with the edit frames: every text box is outlined so an empty one can be clicked. */
static void DrawStage(void) {
  Rect r, port; gx_u32 k; const gx_slide *s;
  if (!deck || cur >= deck->nslides) return;
  GetPortRect(&port);
  ClipRect(&stage);
  DrawSlide(cur, &stage, 0, 0);
  s = &deck->slides[cur];
  SetPenMask((Pointer)grayMask);
  if (Dark()) SetSolidPenPat(15);
  for (k = 0; k < s->nboxes; k++) {
    const gx_box *b = &s->boxes[k];
    if ((int)k == editBox) continue;
    if (GX_BOX_HAS_STORY(b->kind) || (b->fill == GX_NOCOLOR && b->line == GX_NOCOLOR)) { BoxRect(b, &stage, &r); FrameRect(&r); }
  }
  SetPenMask((Pointer)solidMask);
  SetSolidPenPat(0);
  if (SelBox()) {
    Rect h;
    BoxRect(SelBox(), &stage, &r);
    if (Dark()) SetSolidPenPat(15);
    FrameRect(&r);
    h.h2 = r.h2 + 2; h.h1 = h.h2 - HANDLE_W; h.v2 = r.v2 + 1; h.v1 = h.v2 - HANDLE_H; PaintRect(&h);
    SetSolidPenPat(0);
  }
  if (editBox != BOX_NOTES) DrawEditMarks();
  ClipRect(&port);
  FrameRect(&stage);
  if (notesPage) {
    gx_story *st = gx_deck_notes(deck, &deck->slides[cur], 0);
    ClipRect(&notesRect);
    EraseRect(&notesRect);
    FrameRect(&notesRect);
    if (st) {
      memset(&notesBox, 0, sizeof notesBox); notesBox.kind = GB_TEXT;
      viewPct = 100; curFont = -1;
      DrawBoxText(&notesBox, st, &notesRect);
      if (editBox == BOX_NOTES) DrawCaret(&notesBox, st);
    }
    ClipRect(&port);
  }
}

static void DrawStatus(void) {
  Rect r, port; char t[80]; int n; const gx_trans *tr;
  if (!deck || cur >= deck->nslides) return;
  GetPortRect(&port);
  tr = &deck->slides[cur].tran;
  n = sprintf(t, "Slide %lu of %lu   Transition: %s %s%s", (unsigned long)(cur + 1), (unsigned long)deck->nslides,
              transName[tr->kind <= GT_MAXKIND ? tr->kind : 0], tr->kind > GT_FADE && tr->kind != GT_BLINDS ? dirName[tr->dir & 3] : "", dirty ? "   (changed)" : "");
  r = port; r.h1 = LIST_W; r.v1 = port.v2 - 12; EraseRect(&r);
  MoveTo(LIST_W + 8, port.v2 - 3); DrawText((Pointer)t, n);
}

static void DrawList(void) {
  gx_u32 i; int rows = ListRows();
  if (cur < top) top = cur;
  if (cur >= top + (gx_u32)rows) top = cur - (gx_u32)rows + 1;
  for (i = 0; i < (gx_u32)rows && top + i < deck->nslides; i++) DrawRow(top + i, 2 + (int)i * LIST_ROW);
}

static void DrawWindow(void) {
  Rect r; int w, h;
  GetPortRect(&r);
  EraseRect(&r);
  if (!deck) {
    const char *m = message ? message : "No deck open.";
    MoveTo(10, 24); DrawText((Pointer)m, (int)strlen(m));
    return;
  }
  w = r.h2 - r.h1 - LIST_W - 16; h = r.v2 - r.v1 - 18;
  SetRect(&stage, LIST_W + 8, 4, LIST_W + 8 + w, 4 + h);
  if (notesPage) {                              /* the slide smaller, its notes underneath */
    SetRect(&stage, LIST_W + 8 + w / 5, 4, LIST_W + 8 + w - w / 5, 4 + (h * 3) / 5);
    SetRect(&notesRect, LIST_W + 8, stage.v2 + 4, LIST_W + 8 + w, 4 + h);
  }
  DrawList();
  MoveTo(LIST_W - 1, 0); LineTo(LIST_W - 1, r.v2);
  DrawStage();
  DrawStatus();
  if (message) { MoveTo(LIST_W + 12, r.v2 - 18); DrawText((Pointer)message, (int)strlen(message)); }
}

static void RedrawWindow(void) { if (docWindow) { StartDrawing(docWindow); DrawWindow(); } }
/* after a change of text: the slide, the status line and the list row of this slide */
static void RedrawEdit(void) {
  if (!docWindow || !deck) return;
  StartDrawing(docWindow);
  DrawStage(); DrawStatus();
  if (cur >= top && cur < top + (gx_u32)ListRows()) DrawRow(cur, 2 + (int)(cur - top) * LIST_ROW);
}

static void OpenEditWindow(void) {
  static ParamList wp;
  if (docWindow) return;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0xC0E4;
  wp.wTitle      = (Pointer)winTitle;
  wp.wDataH = 170; wp.wDataW = 620;
  wp.wMaxH = 170;  wp.wMaxW = 620;
  wp.wPosition.v1 = 26; wp.wPosition.h1 = 10; wp.wPosition.v2 = 196; wp.wPosition.h2 = 630;
  wp.wPlane = (GrafPortPtr)topMost;
  docWindow = NewWindow(&wp);
  if (docWindow) { SetContentDraw((VoidProcPtr)DrawWindow, docWindow); StartDrawing(docWindow); }
}

static void CloseEditWindow(void) { if (docWindow) { CloseWindow(docWindow); docWindow = NULL; } }

static void ShowDeck(void) { OpenEditWindow(); RedrawWindow(); }

static void SelectSlide(gx_u32 i) {
  if (!deck || i >= deck->nslides) return;
  cur = i; editBox = -1; selBox = -1;
  RedrawWindow();
}

/* ---- editing text ------------------------------------------------------------------------------- */

static gx_story *EditStory(void) { gx_box *b = EditBox(); return b ? gx_deck_box_story(deck, b) : NULL; }

static void StopEdit(void) { editBox = -1; pendFace = -1; }

/* Repaint only the box being typed in; the whole slide when something else is under it. */
static void RedrawBox(void) {
  gx_box *b = EditBox(); gx_story *st = EditStory(); Rect r, o; gx_u32 k; const gx_slide *s;
  if (!docWindow || !deck || !b || !st) { RedrawEdit(); return; }
  if (b == &notesBox || Dark()) { RedrawEdit(); return; }
  StartDrawing(docWindow);
  BoxRect(b, &stage, &r);
  s = &deck->slides[cur];
  for (k = 0; k < s->nboxes; k++) {
    if ((int)k == editBox) continue;
    BoxRect(&s->boxes[k], &stage, &o);
    if (o.h1 < r.h2 + 4 && o.h2 > r.h1 - 4 && o.v1 < r.v2 + 17 && o.v2 > r.v1 - 3) { RedrawEdit(); return; }   /* what the erase below covers */
  }
  viewPct = stage.v2 - stage.v1 >= 170 ? 50 : 40; curFont = -1; UseFont(0, 0);
  o = r; InsetRect(&o, -3, -2); o.v2 += 14;
  { Rect in = stage; InsetRect(&in, 1, 1); ClipRect(&in); }      /* leave the slide's frame */
  EraseRect(&o);
  DrawBoxText(b, st, &r);
  DrawEditMarks();
  { Rect port; GetPortRect(&port); ClipRect(&port); }
  DrawStatus();
  if (b->role == GR_TITLE && cur >= top && cur < top + (gx_u32)ListRows()) DrawRow(cur, 2 + (int)(cur - top) * LIST_ROW);
}

static void Changed(gx_u32 select) { dirty = 1; editBox = -1; selBox = -1; cur = select; RedrawWindow(); }

static void TextChanged(void) { dirty = 1; EffStale(); }

static int DeleteSelection(gx_story *st) {
  gx_u32 lo = SelLo(), hi = SelHi();
  if (lo == hi) return 0;
  MarkText();
  if (gx_story_delete(st, lo, hi - lo) != GX_OK) return 0;
  caret = anchor = lo; TextChanged();
  return 1;
}

static void InsertBytes(gx_story *st, const gx_u8 *t, gx_u32 n) {
  int had;
  if (!n) return;
  MarkText();
  had = DeleteSelection(st);
  if (gx_story_insert(st, caret, t, n) != GX_OK) { SysBeep(); return; }
  if (had) gx_story_undo_join(st);
  if (pendFace >= 0) { gx_u8 v = (gx_u8)pendFace; if (gx_story_format(st, caret, n, GP_FACE, &v, 1) == GX_OK) gx_story_undo_join(st); }
  caret += n; anchor = caret; TextChanged();
}

static int IsWordByte(gx_u8 c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c >= 128; }

static void StartEdit(int box, Point p, int extend, int clicks) {
  const gx_box *b = box == BOX_NOTES ? &notesBox : &deck->slides[cur].boxes[box];
  gx_story *st = gx_deck_box_story(deck, b);
  Rect r; int k, x; gx_u32 off; int same = editBox == box;
  if (!st || !st->tlen) return;
  editBox = box; selBox = -1;
  if (!same) { textMarked = 0; pendFace = -1; }
  BoxRect(b, &stage, &r);
  if (b->kind == GB_TABLE) {
    WrapTable(st, &r);
    caret = st->tlen - 1;
    for (k = 0; k < nlines; k++) if (p.v <= lines[k].y + 2 && p.h < lines[k].rx) break;
    if (k < nlines) {
      x = lines[k].x;
      for (off = lines[k].start; off < lines[k].end; off++) { int w = ByteW(st->text[off]); if (p.h < x + (w + 1) / 2) break; x += w; }
      caret = off;
    }
    anchor = caret; RedrawEdit(); return;
  }
  StartDrawing(docWindow);
  viewPct = b == &notesBox ? 100 : stage.v2 - stage.v1 >= 170 ? 50 : 40; curFont = -1; UseFont(0, 0);
  EffStale();
  if (!LayBox(b, st, &r)) return;
  off = OffsetAt(st, p.h, p.v);
  if (off > CaretMax(st)) off = CaretMax(st);
  caret = off;
  if (!extend || !same) anchor = off;
  if (clicks == 2) {
    while (anchor > 0 && IsWordByte(st->text[anchor - 1])) anchor--;
    while (caret < CaretMax(st) && IsWordByte(st->text[caret])) caret++;
    RedrawEdit(); return;
  }
  RedrawEdit();
  StartDrawing(docWindow);
  while (StillDown(0)) {                              /* drag to select */
    Point q; GetMouse(&q);
    viewPct = b == &notesBox ? 100 : stage.v2 - stage.v1 >= 170 ? 50 : 40;
    EffStale(); LayBox(b, st, &r);
    off = OffsetAt(st, q.h, q.v);
    if (off > CaretMax(st)) off = CaretMax(st);
    if (off != caret) { caret = off; RedrawBox(); StartDrawing(docWindow); }
  }
}

/* ---- objects ------------------------------------------------------------------------------------ */

static void Keep(gx_box *b) {                                  /* inside the slide, and not too small to grab */
  if (b->w < 200) b->w = 200;
  if (b->h < 150) b->h = 150;
  if (b->w > deck->sw) b->w = deck->sw;
  if (b->h > deck->sh) b->h = deck->sh;
  if (b->x < 0) b->x = 0;
  if (b->y < 0) b->y = 0;
  if ((long)b->x + b->w > (long)deck->sw) b->x = (gx_s16)(deck->sw - b->w);
  if ((long)b->y + b->h > (long)deck->sh) b->y = (gx_s16)(deck->sh - b->h);
}

/* Drag the selected object, or size it by its corner; an outline follows the mouse. */
static void DragBox(Point from, int size) {
  gx_box *b = SelBox(); Rect r, o; int dh = 0, dv = 0; Point q;
  if (!b) return;
  StartDrawing(docWindow);
  BoxRect(b, &stage, &r);
  SetPenMode(modeXOR);
  o = r; FrameRect(&o);
  while (StillDown(0)) {
    GetMouse(&q);
    if (q.h - from.h == dh && q.v - from.v == dv) continue;
    FrameRect(&o);
    dh = q.h - from.h; dv = q.v - from.v;
    o = r;
    if (size) { o.h2 += dh; o.v2 += dv; } else { o.h1 += dh; o.h2 += dh; o.v1 += dv; o.v2 += dv; }
    FrameRect(&o);
  }
  FrameRect(&o);
  SetPenMode(modeCopy);
  if (dh > -2 && dh < 2 && dv > -2 && dv < 2) return;          /* a click, not a drag */
  { long ux = (long)dh * (long)deck->sw / (long)(stage.h2 - stage.h1), uy = (long)dv * (long)deck->sh / (long)(stage.v2 - stage.v1);
    Mark();
    if (size) { long w = (long)b->w + ux, h = (long)b->h + uy; b->w = (gx_u16)(w < 200 ? 200 : w > 20000L ? 20000L : w); b->h = (gx_u16)(h < 150 ? 150 : h > 20000L ? 20000L : h); }
    else { long x = (long)b->x + ux, y = (long)b->y + uy; b->x = (gx_s16)(x < 0 ? 0 : x > 20000L ? 20000L : x); b->y = (gx_s16)(y < 0 ? 0 : y > 20000L ? 20000L : y); }
    Keep(b); }
  dirty = 1; RedrawEdit();
}

static void Nudge(int c, int size) {
  gx_box *b = SelBox(); int d = 100;
  if (!b) return;
  Mark();
  if (size) {
    if (c == 0x08) b->w = (gx_u16)(b->w > 200 + d ? b->w - d : 200); else if (c == 0x15) b->w = (gx_u16)(b->w + d);
    else if (c == 0x0B) b->h = (gx_u16)(b->h > 150 + d ? b->h - d : 150); else b->h = (gx_u16)(b->h + d);
  } else {
    if (c == 0x08) b->x = (gx_s16)(b->x - d); else if (c == 0x15) b->x = (gx_s16)(b->x + d);
    else if (c == 0x0B) b->y = (gx_s16)(b->y - d); else b->y = (gx_s16)(b->y + d);
  }
  Keep(b); dirty = 1; RedrawEdit();
}

static int ClickCount(void) {
  static long lastWhen = -1; static int lh = 0, lv = 0, cnt = 0;
  long now = (long)lastEvent.when; int h = lastEvent.where.h, v = lastEvent.where.v;
  if (lastWhen >= 0 && now - lastWhen <= (long)GetDblTime() && abs(h - lh) <= 4 && abs(v - lv) <= 4) cnt++;
  else cnt = 1;
  if (cnt > 2) cnt = 1;
  lastWhen = now; lh = h; lv = v;
  return cnt;
}

static void ClickInWindow(void) {
  Point p; int k, clicks = ClickCount(); int extend = (lastEvent.modifiers & 0x0200) != 0;
  if (!deck) return;
  StartDrawing(docWindow);
  p = lastEvent.where;
  GlobalToLocal(&p);
  if (p.h < LIST_W) {
    gx_u32 i = top + (gx_u32)((p.v - 2) / LIST_ROW);
    if (p.v >= 2 && i < deck->nslides) { if (i == cur && clicks == 2) StartShow(cur); else SelectSlide(i); }
    return;
  }
  if (cur >= deck->nslides) return;
  if (notesPage && PtInRect(&p, &notesRect)) {
    if (!gx_deck_notes(deck, &deck->slides[cur], 1)) { SysBeep(); return; }
    { int was = editBox; editBox = BOX_NOTES; EditBox(); editBox = was; }       /* fills in notesBox */
    StartEdit(BOX_NOTES, p, extend, clicks);
    return;
  }
  if (SelBox()) {                                               /* the handle of the selected object */
    Rect r; BoxRect(SelBox(), &stage, &r);
    if (p.h >= r.h2 - HANDLE_W && p.h <= r.h2 + 3 && p.v >= r.v2 - HANDLE_H && p.v <= r.v2 + 2) { DragBox(p, 1); return; }
  }
  for (k = (int)deck->slides[cur].nboxes - 1; k >= 0; k--) {
    const gx_box *b = &deck->slides[cur].boxes[k]; Rect r, in;
    BoxRect(b, &stage, &r); in = r; InsetRect(&in, 5, 3);
    InsetRect(&r, -2, -1);
    if (!PtInRect(&p, &r)) continue;
    if (GX_BOX_HAS_STORY(b->kind) && (PtInRect(&p, &in) || editBox == k)) { StartEdit(k, p, extend, clicks); return; }
    StopEdit(); selBox = k; RedrawEdit(); DragBox(p, 0); return;
  }
  if (editBox >= 0 || selBox >= 0) { StopEdit(); selBox = -1; RedrawEdit(); }
}

static void AddShape(gx_u8 kind) {
  gx_box *b = NULL; int red = gx_common_add_color(&deck->c, 0x077F);
  if (cur >= deck->nslides) return;
  Mark();
  if (gx_deck_add_box(deck, &deck->slides[cur], kind, 1900, 1600, 2000, 1200, &b) != GX_OK) { SysBeep(); return; }
  if (kind != GB_LINE && red >= 0) b->fill = (gx_u8)red;
  { int ink = gx_common_add_color(&deck->c, 0x0000); if (ink >= 0) b->line = (gx_u8)ink; }
  StopEdit(); selBox = (int)deck->slides[cur].nboxes - 1; dirty = 1; RedrawWindow();
}

/* a new empty text box, with the caret in it */
static void AddTextBox(void) {
  gx_box *b = NULL;
  if (cur >= deck->nslides) return;
  Mark();
  if (gx_deck_add_box(deck, &deck->slides[cur], GB_TEXT, 1900, 1900, 2000, 600, &b) != GX_OK) { SysBeep(); return; }
  selBox = -1; editBox = (int)deck->slides[cur].nboxes - 1; caret = anchor = 0; pendFace = -1; textMarked = 0; dirty = 1; RedrawWindow();
}

static void Order(int how) {
  int to;
  if (!SelBox()) { SysBeep(); return; }
  Mark();
  to = gx_deck_order_box(&deck->slides[cur], (gx_u32)selBox, how);
  if (to >= 0) selBox = to;
  dirty = 1; RedrawEdit();
}

static void DeleteBox(void) {
  int k = selBox >= 0 ? selBox : editBox;
  if (cur >= deck->nslides || k < 0 || k == BOX_NOTES) { SysBeep(); return; }
  Mark();
  if (gx_deck_delete_box(deck, &deck->slides[cur], (gx_u32)k) != GX_OK) { SysBeep(); return; }
  Changed(cur);
}

/* ---- the clipboard ------------------------------------------------------------------------------ */

static int TakeClip(int box) {
  gx_deck *c = gx_deck_clip(deck, cur, box);
  if (!c) { SysBeep(); return 0; }
  if (clip) gx_deck_free(clip);
  clip = c; clipIsSlide = box < 0;
  return 1;
}

static void CopyText(const gx_story *st) {
  gx_u32 lo = SelLo(), hi = SelHi(), i, n = 0; gx_u8 *buf;
  if (lo == hi) return;
  buf = (gx_u8 *)malloc(hi - lo);
  if (!buf) return;
  for (i = lo; i < hi; i++) {
    gx_u8 c = st->text[i];
    if ((c >= 32 && c != 127) || c == 9) buf[n++] = c; else if (c == GM_CR || c == 0x0B) buf[n++] = 0x0D;
  }
  ZeroScrap();
  PutScrap((LongWord)n, 0, (Pointer)buf);
  free(buf);
}

static void PasteText(gx_story *st, int table) {
  LongWord size; Handle h; gx_u8 *buf, *src; gx_u32 i, n = 0;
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
    if (table && (c == 0x0D || c == 9)) c = ' ';                 /* a paste stays in its cell */
    if (c == 0x0D) buf[n++] = GM_CR; else if (c == 9 || (c >= 32 && c != 127)) buf[n++] = c;
  }
  HUnlock(h);
  InsertBytes(st, buf, n);
  free(buf);
  RedrawEdit();
}

/* op: 251 cut, 252 copy, 253 paste, 254 clear. The selected text, else the object, else the slide. */
static void Clipboard(int op) {
  gx_story *st;
  if (!deck || cur >= deck->nslides) return;
  st = EditStory();
  if (st) {
    if (op == 253) { PasteText(st, EditBox()->kind == GB_TABLE); return; }
    if (op != 254) CopyText(st);
    if (op != 252 && DeleteSelection(st)) RedrawEdit();
    return;
  }
  if (op == 253) {
    gx_u32 idx = 0;
    if (!clip) { SysBeep(); return; }
    Mark();
    if (clipIsSlide) { if (gx_deck_paste_slide(deck, clip, cur + 1) == GX_OK) Changed(cur + 1); else SysBeep(); return; }
    if (gx_deck_paste_box(deck, &deck->slides[cur], clip, &idx) != GX_OK) { SysBeep(); return; }
    { gx_box *b = &deck->slides[cur].boxes[idx]; b->x = (gx_s16)(b->x + 200); b->y = (gx_s16)(b->y + 150); Keep(b); }
    selBox = (int)idx; dirty = 1; RedrawWindow();
    return;
  }
  if (selBox >= 0) {
    if (op != 254 && !TakeClip(selBox)) return;
    if (op != 252) DeleteBox();
    return;
  }
  if (op == 254 || (op == 251 && deck->nslides < 2)) { SysBeep(); return; }
  if (!TakeClip(-1)) return;
  if (op == 251) {
    Mark();
    if (gx_deck_delete_slide(deck, cur) == GX_OK) { if (top) top--; Changed(cur < deck->nslides ? cur : deck->nslides - 1); }
  }
}

static void SelectAll(void) {
  gx_story *st = EditStory();
  if (!st) { SysBeep(); return; }
  anchor = 0; caret = CaretMax(st); RedrawEdit();
}

/* ---- formatting ----------------------------------------------------------------------------------- */

/* What a format command applies to: the selected text, or the whole of the selected or edited text box. */
static gx_story *Target(gx_u32 *lo, gx_u32 *hi, int paragraphs) {
  gx_story *st = EditStory(); gx_box *b;
  if (st) {
    if (EditBox()->kind == GB_TABLE) return NULL;
    MarkText();
    *lo = SelLo(); *hi = SelHi();
    if (*lo == *hi && !paragraphs) { *lo = 0; *hi = CaretMax(st); }
    return st;
  }
  b = SelBox();
  if (!b || b->kind != GB_TEXT || !(st = gx_deck_box_story(deck, b))) return NULL;
  Mark();
  *lo = 0; *hi = st->tlen;
  return st;
}

static void CharFormat(gx_story *st, gx_u32 lo, gx_u32 hi, gx_u8 id, const void *v, gx_u32 n) {
  if (hi > lo && gx_story_format(st, lo, hi - lo, id, v, n) == GX_OK) { TextChanged(); RedrawEdit(); }
}

static void DoFace(int bit) {
  gx_story *st = EditStory(); gx_u32 lo, hi; gx_u8 nf, f;
  if (st && anchor == caret && EditBox()->kind != GB_TABLE) {          /* for what is typed next */
    f = pendFace >= 0 ? (gx_u8)pendFace : EffAt(st, caret > 0 ? caret - 1 : 0)->face;
    pendFace = f ^ bit;
    return;
  }
  st = Target(&lo, &hi, 0);
  if (!st || lo >= hi) { SysBeep(); return; }
  f = EffAt(st, lo)->face; nf = (gx_u8)(f ^ bit);
  CharFormat(st, lo, hi, GP_FACE, &nf, 1);
}

static void DoFont(int which) {                    /* which: index into famName */
  gx_u32 lo, hi; gx_story *st = Target(&lo, &hi, 0); int idx; gx_u8 v;
  if (!st) { SysBeep(); return; }
  idx = gx_common_add_font(&deck->c, famName[which]);
  if (idx < 0) { SysBeep(); return; }
  v = (gx_u8)idx;
  CharFormat(st, lo, hi, GP_FONT, &v, 1);
}

static const int sizeSteps[7] = { 24, 28, 32, 40, 48, 60, 72 };        /* document points */
static void DoGrow(int dir) {
  gx_u32 lo, hi; gx_story *st = Target(&lo, &hi, 0); int pt, i; gx_u8 v[2];
  if (!st || lo >= hi) { SysBeep(); return; }
  pt = EffAt(st, lo)->size8 / 8;
  if (dir > 0) { for (i = 0; i < 7 && sizeSteps[i] <= pt; i++) ; if (i == 7) return; }
  else { for (i = 6; i >= 0 && sizeSteps[i] >= pt; i--) ; if (i < 0) return; }
  v[0] = (gx_u8)(sizeSteps[i] * 8); v[1] = (gx_u8)((sizeSteps[i] * 8) >> 8);
  CharFormat(st, lo, hi, GP_SIZE, v, 2);
}

/* set a property on every paragraph touched by the target */
static void ParFormat(gx_u8 id, const void *v, gx_u32 n) {
  gx_u32 lo, hi, off, ps = 0, pi; gx_story *st = Target(&lo, &hi, 1); int done1 = 0;
  if (!st) { SysBeep(); return; }
  off = lo;
  do {
    pi = gx_story_par_index(st, off, &ps);
    if (gx_story_par_prop(st, off, id, v, n) != GX_OK) break;
    if (done1) gx_story_undo_join(st);
    done1 = 1;
    off = ps + st->pars[pi].len;
  } while (off < hi && off < st->tlen);
  TextChanged(); RedrawEdit();
}

static void DoList(int kind) {
  gx_eff e; gx_u8 v[2]; gx_story *st = EditStory();
  if (!st) { gx_box *b = SelBox(); st = b ? gx_deck_box_story(deck, b) : NULL; }
  if (!st) { SysBeep(); return; }
  gx_eff_par(&deck->c, st, EditStory() ? SelLo() : 0, &e);
  v[0] = (gx_u8)(e.list == kind ? GL_NONE : kind); v[1] = 0;          /* off is said, not left out */
  ParFormat(GP_LIST, v, 2);
}

/* ---- the colour window ---------------------------------------------------------------------------- */

static void SwatchContents(void) {
  Rect r; int i;
  MoveTo(14, 14); DrawText((Pointer)"Pick a colour, or N for none.", 29);
  for (i = 0; i < 16; i++) {
    SetRect(&r, 14 + (i % 8) * 36, 22 + (i / 8) * 18, 14 + (i % 8) * 36 + 30, 22 + (i / 8) * 18 + 14);
    PenColor(i); PaintRect(&r); SetSolidPenPat(0); FrameRect(&r);
  }
  MoveTo(14, 70); DrawText((Pointer)"N: none    Esc: cancel", 22);
}

/* a $0RGB colour, -1 for none, -2 for cancel */
static int PickColor(void) {
  static ParamList wp; static char title[] = "\pColour";
  int result = -3; GrafPortPtr win;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78; wp.wFrameBits = 0xC0E4; wp.wTitle = (Pointer)title;
  wp.wDataH = 76; wp.wDataW = 320; wp.wMaxH = 76; wp.wMaxW = 320;
  wp.wPosition.v1 = 60; wp.wPosition.h1 = 150; wp.wPosition.v2 = 140; wp.wPosition.h2 = 470;
  wp.wPlane = (GrafPortPtr)topMost;
  win = NewWindow(&wp);
  if (!win) return -2;
  SetContentDraw((VoidProcPtr)SwatchContents, win);
  StartDrawing(win); SwatchContents();
  while (result == -3) {
    int ev = TaskMaster(0x076E, &lastEvent);
    if (FrontWindow() != win) SelectWindow(win);
    if (ev == wInGoAway) result = -2;
    else if (ev == wInSpecial || ev == wInMenuBar) HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
    else if (ev == keyDownEvt) { int c = (int)(lastEvent.message & 0xFF); if (c == 'n' || c == 'N') result = -1; else if (c == 0x1B) result = -2; }
    else if (ev == wInContent) {
      Point p = lastEvent.where; int col, row;
      StartDrawing(win); GlobalToLocal(&p);
      col = (p.h - 14) / 36; row = (p.v - 22) / 18;
      if (p.h >= 14 && p.v >= 22 && col < 8 && row < 2) result = (int)qdRgb[row * 8 + col];
    }
  }
  CloseWindow(win);
  if (docWindow) StartDrawing(docWindow);
  return result;
}

static void ShapeColor(int line) {
  gx_box *b = SelBox(); int rgb, idx;
  if (!b || GX_BOX_HAS_STORY(b->kind)) { SysBeep(); return; }           /* select a shape first */
  rgb = PickColor();
  if (rgb == -2) return;
  idx = rgb < 0 ? GX_NOCOLOR : gx_common_add_color(&deck->c, (gx_u16)rgb);
  if (idx < 0) { SysBeep(); return; }
  Mark();
  if (line) SelBox()->line = (gx_u8)idx; else SelBox()->fill = (gx_u8)idx;
  dirty = 1; RedrawWindow();
}

static void TextColor(gx_u8 id) {              /* GP_COLOR or GP_BG */
  gx_u32 lo, hi; gx_story *st; int rgb, idx; gx_u8 v;
  if (!EditStory() && !SelBox()) { SysBeep(); return; }
  rgb = PickColor();
  if (rgb == -2) return;
  st = Target(&lo, &hi, 0);
  if (!st) { SysBeep(); return; }
  idx = rgb < 0 ? -1 : gx_common_add_color(&deck->c, (gx_u16)rgb);
  v = (gx_u8)idx;
  CharFormat(st, lo, hi, id, idx < 0 ? NULL : &v, idx < 0 ? 0u : 1u);
  RedrawWindow();
}

/* ---- find and replace ----------------------------------------------------------------------------- */

static char findText[FIND_MAX + 1], replText[FIND_MAX + 1];

/* the next match after the caret, looking through every box of every slide, round to where we started */
static void FindNext(void) {
  gx_u32 n, s0, pass, len = (gx_u32)strlen(findText); int b0;
  if (!deck || !len) { SysBeep(); return; }
  s0 = cur; b0 = editBox >= 0 && editBox != BOX_NOTES ? editBox : -1;
  for (pass = 0; pass <= deck->nslides; pass++) {
    n = (s0 + pass) % deck->nslides;
    { int k = pass ? 0 : (b0 < 0 ? 0 : b0);
      for (; k < (int)deck->slides[n].nboxes; k++) {
        gx_story *st = gx_deck_box_story(deck, &deck->slides[n].boxes[k]); long at;
        if (!st) continue;
        at = gx_story_find(st, !pass && k == b0 ? SelHi() : 0, findText, len, 0);
        if (at < 0) continue;
        cur = n; editBox = k; selBox = -1; textMarked = 0; anchor = (gx_u32)at; caret = (gx_u32)at + len;
        RedrawWindow();
        return;
      }
    }
  }
  SysBeep();
}

static void DoFind(void) { if (deck && AskText("Find:", findText)) FindNext(); }

static void DoReplace(void) {
  gx_u32 i, k, len, with; long total = 0;
  if (!deck || !AskText("Replace every:", findText) || !findText[0] || !AskText("With:", replText)) return;
  len = (gx_u32)strlen(findText); with = (gx_u32)strlen(replText);
  StopEdit(); selBox = -1;
  Mark();
  for (i = 0; i < deck->nslides; i++) for (k = 0; k < deck->slides[i].nboxes; k++) {
    gx_story *st = gx_deck_box_story(deck, &deck->slides[i].boxes[k]); long r;
    if (st && (r = gx_story_replace_all(st, findText, len, replText, with, 0)) > 0) total += r;
  }
  if (total) { TextChanged(); RedrawWindow(); } else SysBeep();
}

/* ---- typing --------------------------------------------------------------------------------------- */

static void MoveLine(int delta, const gx_story *st) {
  int k, x, want; gx_u32 off; gx_box *b = EditBox(); Rect r;
  BoxRect(b, &stage, &r);
  StartDrawing(docWindow);
  if (b->kind == GB_TABLE) {
    WrapTable(st, &r);
    for (k = nlines - 1; k > 0; k--) if (caret >= lines[k].start) break;
    delta *= ncols;                                  /* up and down stay in the column */
    if (k + delta < 0 || k + delta >= nlines) return;
    want = lines[k].x + SpanW(st->text, lines[k].start, caret);
    k += delta; x = lines[k].x;
    for (off = lines[k].start; off < lines[k].end; off++) { int w = ByteW(st->text[off]); if (want < x + (w + 1) / 2) break; x += w; }
    caret = off;
    return;
  }
  viewPct = b == &notesBox ? 100 : stage.v2 - stage.v1 >= 170 ? 50 : 40; curFont = -1; UseFont(0, 0);
  EffStale();
  if (!LayBox(b, st, &r)) return;
  k = LineOf(caret);
  if (k + delta < 0 || k + delta >= (int)lay.nlines) return;
  want = XAt(st, &lay.lines[k], caret);
  caret = OffsetAt(st, want, boxY + (int)(lay.lines[k + delta].y / 8) + 1);
}

/* every printable key already waiting is inserted with the first one, with one repaint (see lessons L-048) */
#define TYPE_AHEAD 32
static int TypeAhead(gx_u8 first, gx_u8 *out) {
  static EventRecord ev; int n = 1, c;
  out[0] = first;
  while (n < TYPE_AHEAD && EventAvail(0x0028, &ev)) {
    c = (int)(ev.message & 0xFF);
    if ((ev.modifiers & 0x0100) || c < 32 || c == 127) break;
    GetNextEvent(0x0028, &ev);
    out[n++] = (gx_u8)c;
  }
  return n;
}

/* Tab goes to the next cell and Return to the one below; past the last row each adds a row like the last one. */
static int AddRow(gx_story *st) {
  gx_u8 row[34]; int n = 0, i;
  row[n++] = GM_CR;
  for (i = (int)st->tlen - 2; i >= 0 && st->text[i] != GM_CR; i--) if (st->text[i] == 9 && n < 33) row[n++] = 9;
  MarkText();
  if (gx_story_insert(st, st->tlen - 1, row, (gx_u32)n) != GX_OK) return 0;
  dirty = 1;
  return 1;
}

static void TableMove(gx_story *st, int down) {
  gx_u32 i; int col = 0, k;
  if (!down) {
    for (i = caret; i < st->tlen && st->text[i] != 9 && st->text[i] != GM_CR; i++) ;
    if (i + 1 >= st->tlen && !AddRow(st)) { SysBeep(); return; }
    caret = i + 1;
    return;
  }
  for (i = caret; i > 0 && st->text[i - 1] != GM_CR; i--) if (st->text[i - 1] == 9) col++;
  for (i = caret; i < st->tlen && st->text[i] != GM_CR; i++) ;
  if (i + 1 >= st->tlen && !AddRow(st)) { SysBeep(); return; }
  for (k = 0, i++; k < col && i < st->tlen && st->text[i] != GM_CR; i++) if (st->text[i] == 9) k++;
  caret = i;
}

/* one more column: an empty cell at the end of every row */
static void TableColumn(void) {
  gx_box *b = EditBox(); gx_story *st = b && b->kind == GB_TABLE ? gx_deck_box_story(deck, b) : NULL; gx_u32 i; gx_u8 tab = 9;
  if (!st) { SysBeep(); return; }                       /* click in a table first */
  Mark(); textMarked = 0;
  for (i = st->tlen; i > 0; i--) if (st->text[i - 1] == GM_CR) { if (gx_story_insert(st, i - 1, &tab, 1) != GX_OK) break; if (caret >= i) caret++; }
  dirty = 1; RedrawEdit();
}

static void EditKey(int c, unsigned mods) {
  gx_story *st = EditStory(); int table, ext = (mods & 0x0200) != 0; gx_u32 was = caret, oldAnchor = anchor;
  if (!st) { StopEdit(); return; }
  table = EditBox()->kind == GB_TABLE;
  if (caret > CaretMax(st)) caret = CaretMax(st);
  if (anchor > CaretMax(st)) anchor = CaretMax(st);
  if (c == 0x1B) { selBox = editBox == BOX_NOTES ? -1 : editBox; StopEdit(); RedrawEdit(); return; }
  if (c == 0x08 || c == 0x15 || c == 0x0B || c == 0x0A) {                       /* arrows; Shift selects */
    if (c == 0x08) { if (!ext && anchor != caret) caret = SelLo(); else if (caret > 0) caret--; }
    else if (c == 0x15) { if (!ext && anchor != caret) caret = SelHi(); else if (caret < CaretMax(st)) caret++; }
    else MoveLine(c == 0x0B ? -1 : 1, st);
    if (!ext || table) anchor = caret;
    pendFace = -1;
    if (caret != was || anchor != oldAnchor) RedrawBox();
    return;
  }
  if (table && (c == 0x09 || c == 0x0D)) { MarkText(); TableMove(st, c == 0x0D); anchor = caret; EffStale(); RedrawEdit(); return; }
  if (c == 0x7F || c == 0x06) {                                 /* delete before the caret; control-F: after it */
    if (!DeleteSelection(st)) {
      if (c == 0x7F ? caret == 0 : caret >= CaretMax(st)) return;
      MarkText();
      if (gx_story_delete(st, c == 0x7F ? caret - 1 : caret, 1) != GX_OK) return;
      if (c == 0x7F) caret--;
      anchor = caret; TextChanged();
    }
    RedrawBox(); return;
  }
  if (c == 0x0D) { gx_u8 b = ext ? 0x0B : GM_CR; InsertBytes(st, &b, 1); RedrawEdit(); return; }
  if (c == 0x09 || (c >= 32 && c < 127)) {
    gx_u8 more[TYPE_AHEAD]; int n = 1; more[0] = (gx_u8)c;
    if (c != 0x09) n = TypeAhead((gx_u8)c, more);
    InsertBytes(st, more, (gx_u32)n);
    RedrawBox();
  }
}

static void ListKey(int c, unsigned mods) {
  if (!deck) return;
  if (SelBox()) {
    if (c == 0x08 || c == 0x15 || c == 0x0B || c == 0x0A) Nudge(c, (mods & 0x0200) != 0);
    else if (c == 0x7F) DeleteBox();
    else if (c == 0x1B) { selBox = -1; RedrawEdit(); }
    else if (c == 0x0D && GX_BOX_HAS_STORY(SelBox()->kind)) {     /* Return: edit its text */
      gx_story *st = gx_deck_box_story(deck, SelBox());
      if (st) { editBox = selBox; selBox = -1; textMarked = 0; anchor = caret = CaretMax(st); RedrawEdit(); }
    }
    return;
  }
  if (c == 0x0B && cur > 0) SelectSlide(cur - 1);
  else if (c == 0x0A) SelectSlide(cur + 1);
  else if (c == 0x0D) StartShow(cur);
}

/* ---- files ---------------------------------------------------------------------------------------- */

static int WriteTo(const char *path) {
  gx_wbuf w; FILE *f; size_t n, want;
  gx_wb_init(&w);
  if (gx_deck_save(deck, &w) != 0 || w.err) { gx_wb_free(&w); return 0; }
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
  static char prompt[] = "\pSave GSX-Slides file as:";
  static char defname[] = "\pUntitled";
  char path[130]; int n;
  if (!deck) return 0;
  SFPutFile(100, 50, (Pointer)prompt, (Pointer)defname, 15, &reply);
  if (!reply.good) return 0;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n);
  path[n] = 0;
  if (WriteTo(path)) { strncpy(curPath, path, sizeof curPath - 1); curPath[sizeof curPath - 1] = 0; dirty = 0; return 1; }
  SysBeep();
  return 0;
}

static int DoSave(void) {
  if (!deck) return 1;
  if (curPath[0] == 0) return SaveAs();                /* new decks and the sample */
  if (!WriteTo(curPath)) { SysBeep(); return 0; }
  dirty = 0;
  return 1;
}

/* a small question window: button 1 is the default, the last one is Cancel (returns 0) */
static const char *askMsg, *askLabel[3];
static int askN;
static const int askX0[3] = { 14, 104, 224 }, askX1[3] = { 94, 214, 304 };

static void AskContents(void) {
  Rect r; int i, k, w; const char *t;
  MoveTo(14, 20);
  DrawText((Pointer)askMsg, (int)strlen(askMsg));
  for (i = 0; i < askN; i++) {
    SetRect(&r, askX0[i], 40, askX1[i], 60);
    EraseRect(&r); FrameRect(&r);
    if (i == 0) { InsetRect(&r, -2, -2); FrameRect(&r); }
    t = askLabel[i]; w = 0;
    for (k = 0; t[k]; k++) w += CharWidth(t[k]);
    MoveTo(askX0[i] + (askX1[i] - askX0[i] - w) / 2, 54);
    DrawText((Pointer)t, (int)strlen(t));
  }
}

static int Ask(const char *msg, const char *yes, const char *other) {   /* 1 = yes, 2 = other, 0 = cancel */
  static ParamList wp; static char title[] = "\pGSX-Slides";
  int result = -1, i;
  askMsg = msg; askLabel[0] = yes; askLabel[1] = other ? other : "Cancel"; askLabel[2] = "Cancel"; askN = other ? 3 : 2;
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
      if (c == 0x0D || c == yes[0] + 32) result = 1;
      else if (other && c == other[0] + 32) result = 2;
      else if (c == 0x1B || c == 'c' || c == '.') result = 0;
    } else if (ev == wInContent) {
      Point p = lastEvent.where;
      StartDrawing(askWin); GlobalToLocal(&p);
      if (p.v >= 40 && p.v < 60) for (i = 0; i < askN; i++) if (p.h >= askX0[i] && p.h < askX1[i]) result = (i == askN - 1) ? 0 : i + 1;
    }
  }
  CloseWindow(askWin); askWin = NULL;
  if (docWindow) StartDrawing(docWindow);
  return result;
}

static const char *textPrompt; static char *textBuf;
static void TextContents(void) {
  Rect r;
  MoveTo(14, 16); DrawText((Pointer)textPrompt, (int)strlen(textPrompt));
  SetRect(&r, 12, 24, 308, 40); EraseRect(&r); FrameRect(&r);
  MoveTo(16, 36); DrawText((Pointer)textBuf, (int)strlen(textBuf)); DrawChar('_');
  MoveTo(14, 58); DrawText((Pointer)"Return: OK    Esc: Cancel", 25);
}

/* One line of typed text. The old value stays until you type: Delete edits it. Returns 1 for OK. */
static int AskText(const char *prompt, char *buf) {
  static ParamList wp; static char title[] = "\pGSX-Slides";
  int result = -1, fresh = 1; GrafPortPtr win;
  textPrompt = prompt; textBuf = buf;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78; wp.wFrameBits = 0xC0E4; wp.wTitle = (Pointer)title;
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

/* Is it safe to drop the current deck? */
static int MayDiscard(void) {
  int a;
  if (!deck || !dirty) return 1;
  a = Ask("Save changes to this presentation?", "Save", "Don't Save");
  return a == 1 ? DoSave() : a == 2;
}

static int OpenWithDialog(void) {
  static SFReplyRec reply;
  static char prompt[] = "\pOpen a GSX-Slides file:";
  char path[130]; int n;
  SFGetFile(100, 50, (Pointer)prompt, NULL, NULL, &reply);
  if (!reply.good) return 0;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n);
  path[n] = 0;
  LoadDeck(path);
  return 1;
}

/* ---- slides, transitions, menus, main loop ---------------------------------------------------------- */

static void SlideCommand(int item) {
  if (!deck) return;
  if (item != slide_Delete && item != slide_DelBox) Mark();                   /* delete marks after its question */
  switch (item) {
    case slide_Only: case slide_Blank: {
      gx_u32 at = deck->nslides ? cur + 1 : 0;
      if (gx_deck_std_layouts(deck) == GX_OK && gx_deck_add_slide(deck, deck->layouts[item == slide_Only ? 2 : 3].oid, at, NULL) == GX_OK) Changed(at);
      else SysBeep();
      break; }
    case slide_Table: {
      gx_box *b = NULL; gx_story *st;
      if (cur >= deck->nslides || gx_deck_add_box(deck, &deck->slides[cur], GB_TABLE, 480, 1500, 4800, 1800, &b) != GX_OK) { SysBeep(); break; }
      st = gx_deck_box_story(deck, b);
      if (st) gx_story_set_utf8(st, "\t\t\n\t\t\n\t\t", 8);
      dirty = 1; selBox = -1; editBox = (int)deck->slides[cur].nboxes - 1; caret = anchor = 0; textMarked = 0; RedrawWindow();
      break; }
    case slide_DelBox: DeleteBox(); break;
    case slide_New: case slide_Title: {
      gx_u32 at = deck->nslides ? cur + 1 : 0;
      gx_u32 layout = deck->layouts[item == slide_New && deck->nlayouts > 1 ? 1 : 0].oid;
      if (gx_deck_add_slide(deck, layout, at, NULL) == GX_OK) Changed(at); else SysBeep();
      break; }
    case slide_Dup: if (deck->nslides && gx_deck_duplicate_slide(deck, cur, NULL) == GX_OK) Changed(cur + 1); else SysBeep(); break;
    case slide_Delete:                                     /* a deck keeps at least one slide */
      if (deck->nslides < 2) { SysBeep(); break; }
      if (Ask("Delete this slide?", "Delete", NULL) != 1) break;
      Mark();
      if (gx_deck_delete_slide(deck, cur) == GX_OK) {
        if (top) top--;
        Changed(cur < deck->nslides ? cur : deck->nslides - 1);
      }
      break;
    case slide_Up:   if (cur > 0 && gx_deck_move_slide(deck, cur, cur - 1) == GX_OK) Changed(cur - 1); break;
    case slide_Down: if (cur + 1 < deck->nslides && gx_deck_move_slide(deck, cur, cur + 1) == GX_OK) Changed(cur + 1); break;
    default: break;
  }
}

static void Design(int item) {
  static char text[FIND_MAX + 1]; gx_box *b; gx_story *st; int i, n;
  if (!deck || !deck->nmasters) return;
  switch (item) {
    case dsn_Footer:
      text[0] = 0;
      b = gx_deck_master_find(deck, GR_FOOTER); st = b ? gx_deck_box_story(deck, b) : NULL;
      if (st) { for (i = 0, n = 0; i < (int)st->tlen && n < FIND_MAX; i++) if (st->text[i] >= 32 && st->text[i] < 127) text[n++] = (char)st->text[i]; text[n] = 0; }
      if (!AskText("Footer on every slide:", text)) return;
      Mark();
      if (gx_deck_master_box(deck, GR_FOOTER, text[0] ? text : NULL) != GX_OK) { SysBeep(); return; }
      break;
    case dsn_Numbers:
      Mark();
      if (gx_deck_master_box(deck, GR_NUMBER, gx_deck_master_find(deck, GR_NUMBER) ? NULL : "#") != GX_OK) { SysBeep(); return; }
      break;
    case dsn_Dark: {
      Mark();
      int ink = gx_common_add_color(&deck->c, 0x0000), paper = gx_common_add_color(&deck->c, 0x0FFF);
      if (ink < 0 || paper < 0) { SysBeep(); return; }
      deck->masters[0].bg = (gx_u8)(Dark() ? paper : ink);
      break; }
    case dsn_Notes:
      notesPage = !notesPage; editBox = -1; RedrawWindow();
      return;
    default: return;
  }
  dirty = 1; editBox = -1; RedrawWindow();
}

/* A new deck from a text file: each line a slide title, tab-indented lines its body. */
static void ImportOutline(void) {
  static SFReplyRec reply;
  static char prompt[] = "\pImport an outline from a text file:";
  char path[130]; int n; FILE *f; char *buf; size_t len, i; gx_deck *d;
  SFGetFile(100, 50, (Pointer)prompt, NULL, NULL, &reply);
  if (!reply.good) return;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n); path[n] = 0;
  f = fopen(path, "rb");
  if (!f) { SysBeep(); return; }
  buf = (char *)malloc(OUTLINE_MAX);
  if (!buf) { fclose(f); SysBeep(); return; }
  len = fread(buf, 1, OUTLINE_MAX, f);
  fclose(f);
  if (!len || memchr(buf, 0, len)) { free(buf); Ask("That is not a text file.", "OK", NULL); return; }
  for (i = 0; i < len; i++) {                     /* ProDOS lines end in a return; Mac Roman has no UTF-8 meaning here */
    if (buf[i] == 13) buf[i] = 10; else if ((unsigned char)buf[i] > 126) buf[i] = '?';
  }
  d = gx_deck_new();
  if (!d || gx_deck_from_outline(d, buf, (gx_u32)len) != GX_OK || !d->nslides) { if (d) gx_deck_free(d); free(buf); SysBeep(); return; }
  free(buf);
  FreeDeck(); deck = d; dirty = 1;
  ShowDeck();
}

static void SetTransition(int item) {
  gx_trans t;
  if (!deck || cur >= deck->nslides) return;
  t = deck->slides[cur].tran;
  if (item >= tran_Dir) t.dir = (gx_u8)(item - tran_Dir);
  else { t.kind = (gx_u8)(item - tran_Kind); if (!t.duration_ms) t.duration_ms = 500; }
  Mark();
  if (gx_deck_set_transition(deck, &deck->slides[cur], &t) != GX_OK) { SysBeep(); return; }
  dirty = 1;
  if (docWindow) { StartDrawing(docWindow); DrawStatus(); }
}

/* shortcut: saves and reloads the whole deck, so a big one is slow to edit; store changed slides if so. */
static void Undo(int redo) {
  gx_box *b; gx_story *st; gx_wbuf w; gx_u8 *p; gx_u32 n, at; gx_deck *d = NULL;
  if (!deck || showWindow) return;
  b = EditBox(); st = b ? gx_deck_box_story(deck, b) : NULL;
  if (st && (redo ? gx_story_redo(st) : gx_story_undo(st)) == GX_OK) {
    if (caret > st->tlen - 1) caret = st->tlen - 1;
    anchor = caret; TextChanged(); RedrawEdit(); return;
  }
  gx_wb_init(&w);
  if (gx_deck_save(deck, &w) != 0 || w.err) { gx_wb_free(&w); SysBeep(); return; }
  if (!gx_hist_step(&hist, redo, &w, cur, &p, &n, &at)) { SysBeep(); return; }
  if (gx_deck_load(p, n, &d) != 0 || !d) { if (d) gx_deck_free(d); gx_free(p); SysBeep(); return; }
  gx_free(p);
  gx_deck_free(deck); deck = d;
  textMarked = 0; EffStale();
  Changed(at < d->nslides ? at : d->nslides - 1);
}

static void InitMenus(void) {
  InsertMenu(NewMenu(">> Design \\N9\r"
                     "--Footer Text...\\N340\r"
                     "--Slide Numbers\\N341\r"
                     "--Dark Background\\N342V\r"
                     "--Notes Page\\N343*Tt\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Show \\N8\r"
                     "--From Start\\N290*Gg\r"
                     "--From This Slide\\N291*Rr\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Transition \\N10\r"
                     "--None\\N310\r"
                     "--Cut\\N311\r"
                     "--Fade\\N312\r"
                     "--Wipe\\N313\r"
                     "--Push\\N314\r"
                     "--Cover\\N315\r"
                     "--Uncover\\N316\r"
                     "--Split\\N317\r"
                     "--Blinds\\N318\r"
                     "---\\N330D\r"
                     "--Moving Left\\N320\r"
                     "--Moving Right\\N321\r"
                     "--Moving Up\\N322\r"
                     "--Moving Down\\N323\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Para \\N7\r"
                     "--Align Left\\N390\r"
                     "--Align Center\\N391\r"
                     "--Align Right\\N392V\r"
                     "--Bullets\\N394\r"
                     "--Numbering\\N395\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Text \\N6\r"
                     "--Bold\\N370*Bb\r"
                     "--Italic\\N371*Ii\r"
                     "--Underline\\N372*Uu\r"
                     "--Strikethrough\\N383\r"
                     "--Outline\\N373\r"
                     "--Shadow\\N374V\r"
                     "--Geneva\\N375\r"
                     "--Helvetica\\N376\r"
                     "--Times\\N377\r"
                     "--Courier\\N378\r"
                     "--Venice\\N379V\r"
                     "--Larger\\N380\r"
                     "--Smaller\\N381\r"
                     "--Color...\\N382\r"
                     "--Highlight...\\N384\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Arrange \\N5\r"
                     "--Bring to Front\\N360\r"
                     "--Bring Forward\\N361\r"
                     "--Send Backward\\N362\r"
                     "--Send to Back\\N363V\r"
                     "--Fill Color...\\N364\r"
                     "--Line Color...\\N365V\r"
                     "--Delete Object\\N309\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Insert \\N4\r"
                     "--Text Box\\N353\r"
                     "--Rectangle\\N350\r"
                     "--Ellipse\\N351\r"
                     "--Line\\N352V\r"
                     "--Table\\N308\r"
                     "--Table Column\\N345\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Slide \\N11\r"
                     "--New Slide\\N300*Mm\r"
                     "--New Title Slide\\N301\r"
                     "--New Title Only Slide\\N306\r"
                     "--New Blank Slide\\N307V\r"
                     "--Duplicate\\N302*Dd\r"
                     "--Delete Slide...\\N303\r"
                     "--Move Up\\N304\r"
                     "--Move Down\\N305\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Edit \\N3\r"
                     "--Undo\\N250*Zz\r"
                     "--Redo\\N266V*Yy\r"
                     "--Cut\\N251*Xx\r"
                     "--Copy\\N252*Cc\r"
                     "--Paste\\N253*Vv\r"
                     "--Clear\\N254\r"
                     "--Select All\\N267V*Aa\r"
                     "--Find...\\N268*Ff\r"
                     "--Find Next\\N269*Kk\r"
                     "--Replace All...\\N270*Hh\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>  File \\N2\r"
                     "--New\\N263*Nn\r"
                     "--Open...\\N259*Oo\r"
                     "--Open Sample\\N258\r"
                     "--Import Outline...\\N344\r"
                     "--Save\\N261*Ss\r"
                     "--Save As...\\N262\r"
                     "--Close\\N255V\r"
                     "--Quit\\N256*Qq\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>@\\XN1\r"
                     "--About GSX-Slides\\N257V\r"
                     ".\r"), 0);
  FixAppleMenu(1);
  FixMenuBar();
  DrawMenuBar();
}

static void HandleMenu(int item) {
  int menu = (int)(lastEvent.wmTaskData >> 16);      /* Ask runs its own event loop: copy first */
  if (showWindow) { HiliteMenu(0, menu); return; }
  if (item >= slide_New && item <= slide_DelBox) { if (deck) SlideCommand(item); }
  else if (item >= dsn_Footer && item <= dsn_Notes) Design(item);
  else if (item >= tran_Kind && item <= tran_Dir + 3) SetTransition(item);
  else if (item >= 251 && item <= 254) Clipboard(item);
  else if (item >= arr_Front && item <= arr_Front + 3) { if (deck) Order(GO_FRONT + (item - arr_Front)); }
  else if (item >= txt_Bold && item <= txt_Bold + 4) { static const int bits[5] = { GF_BOLD, GF_ITALIC, GF_UNDERLINE, GF_OUTLINE, GF_SHADOW }; if (deck) DoFace(bits[item - txt_Bold]); }
  else if (item >= txt_Font && item <= txt_Font + 4) { if (deck) DoFont(item - txt_Font + 1); }
  else if (item >= par_Left && item <= par_Left + 2) { gx_u8 v = (gx_u8)(item - par_Left); if (deck) ParFormat(GP_ALIGN, &v, 1); }
  else switch (item) {
    case file_New:     if (MayDiscard()) { NewDeck(); ShowDeck(); } break;
    case file_Open:    if (MayDiscard()) { LoadDeck(SAMPLE_PATH); ShowDeck(); } break;
    case file_OpenDlg: if (MayDiscard() && OpenWithDialog()) ShowDeck(); break;
    case file_Save:    DoSave(); RedrawWindow(); break;
    case file_SaveAs:  SaveAs(); RedrawWindow(); break;
    case tab_Column:   if (deck) TableColumn(); break;
    case file_Outline: if (MayDiscard()) ImportOutline(); break;
    case show_Start:   StopEdit(); selBox = -1; StartShow(0); break;
    case show_Here:    StopEdit(); selBox = -1; StartShow(cur); break;
    case edit_Undo:    Undo(0); break;
    case edit_Redo:    Undo(1); break;
    case edit_All:     if (deck) SelectAll(); break;
    case edit_Find:    DoFind(); break;
    case edit_Next:    FindNext(); break;
    case edit_Replace: DoReplace(); break;
    case ins_Rect:     if (deck) AddShape(GB_RECT); break;
    case ins_Oval:     if (deck) AddShape(GB_ELLIPSE); break;
    case ins_Line:     if (deck) AddShape(GB_LINE); break;
    case arr_Fill:     if (deck) ShapeColor(0); break;
    case arr_Line:     if (deck) ShapeColor(1); break;
    case txt_Larger:   if (deck) DoGrow(1); break;
    case txt_Smaller:  if (deck) DoGrow(-1); break;
    case txt_Color:    if (deck) TextColor(GP_COLOR); break;
    case txt_Back:     if (deck) TextColor(GP_BG); break;
    case txt_Strike:   if (deck) DoFace(GF_STRIKE); break;
    case ins_Text:     if (deck) AddTextBox(); break;
    case par_Bullets:  if (deck) DoList(GL_BULLET); break;
    case par_Numbers:  if (deck) DoList(GL_NUMBER); break;
    case file_Close:   EndShow(); if (MayDiscard()) { CloseEditWindow(); FreeDeck(); } break;
    case file_Quit:    if (MayDiscard()) done = 1; break;
    case apple_About:  message = "GSX-Slides 0.6 - part of the GSX Office Suite (MIT)."; ShowDeck(); message = NULL; break;
    default: break;
  }
  HiliteMenu(0, menu);
}

int main(void) {
  int event;
  startdesk(640);
  SetSysBar(NewMenuBar(NULL)); SetMenuBar(NULL);   /* fresh bar: a QuitGS launch can leave the last app's menus */
  InitMenus();
  RefreshDesktop(NULL);                            /* clear what the launcher left around the window */
  lastEvent.wmTaskMask = 0x1FFFL;
  ShowCursor();
  LoadDeck(SAMPLE_PATH);
  ShowDeck();
  done = 0;
  do {
    event = TaskMaster(0x076E, &lastEvent);
    switch (event) {
      case wInSpecial:
      case wInMenuBar:  HandleMenu((int)lastEvent.wmTaskData); break;
      case wInGoAway:   if (MayDiscard()) { CloseEditWindow(); FreeDeck(); } break;
      case wInContent:  if (!showWindow) ClickInWindow(); break;
      case keyDownEvt:
      case autoKeyEvt:  { int c = (int)(lastEvent.message & 0xFF);
                          if (showWindow) ShowKey(c); else if (editBox >= 0) EditKey(c, lastEvent.modifiers); else if (docWindow) ListKey(c, lastEvent.modifiers); } break;
      default: break;
    }
  } while (!done);
  EndShow();
  CloseEditWindow();
  FreeDeck();
  if (clip) gx_deck_free(clip);
  enddesk();
  return 0;
}
