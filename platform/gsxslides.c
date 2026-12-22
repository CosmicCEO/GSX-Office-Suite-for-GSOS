/* GSX-Slides: the presentation front end for the GSX Office Suite, on the portable GSX Deck core.
 *
 * One window: the slide list on the left, the current slide on the right. Click a text box on the slide to edit it
 * (Esc ends). Slide menu: new, duplicate, delete, move. Transition menu: kind and direction of the current slide's
 * transition. Show (Apple-G from the start, Apple-R from this slide): Space / Return / Right / Down = next,
 * Left / Up / Delete = previous, Esc or Q ends.
 * Design menu: footer, slide numbers and dark background on the one master; Notes Page shows the speaker notes under
 * the slide. Table boxes: Tab starts the next cell, Return the next row. File > Import Outline reads a text file.
 * Undo and redo: text in the box being edited first, then saved copies of the whole deck (one per box visit).
 * Not yet: images, moving or resizing boxes, text selection and formatting in boxes.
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

static const char *transName[] = { "none", "Cut", "Fade", "Wipe", "Push", "Cover", "Uncover", "Split", "Blinds" };
static const char *dirName[] = { "left", "right", "up", "down" };

/* ---- document ----------------------------------------------------------------------------- */

static gx_hist hist;                    /* undo and redo */
static int textMarked = 0;              /* this visit to a box already has its undo step */

static void Reset(void) { cur = 0; top = 0; editBox = -1; caret = 0; dirty = 0; message = NULL; }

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

/* ---- drawing a slide ------------------------------------------------------------------------- */

static int TextW(const char *s, int n) {
  int w = 0, i;
  for (i = 0; i < n; i++) w += CharWidth((int)(unsigned char)s[i]);
  return w;
}

static int MapX(long x, const Rect *dst) { return dst->h1 + (int)((x * (long)(dst->h2 - dst->h1)) / (long)deck->sw); }
static int MapY(long y, const Rect *dst) { return dst->v1 + (int)((y * (long)(dst->v2 - dst->v1)) / (long)deck->sh); }

/* Draws text, optionally "fat" (drawn twice, one pixel apart) for titles. */
static void PutText(int x, int y, const char *s, int n, int fat) {
  MoveTo(x, y); DrawText((Pointer)s, n);
  if (fat) { MoveTo(x + 1, y); DrawText((Pointer)s, n); }
}

/* ---- text boxes: one wrap routine for drawing, the caret and the mouse --------------------------- */

typedef struct { gx_u32 start, end; int x, y, rx; } TLine;   /* rx: where its table cell ends */       /* bytes [start, end) of the story, drawn at (x, baseline y) */
static TLine lines[MAX_LINES];
static int nlines, ncols;

static int ByteW(gx_u8 c) { return c >= 32 && c < 127 ? CharWidth((int)c) : 0; }
static int SpanW(const gx_u8 *t, gx_u32 a, gx_u32 b) { int w = 0; while (a < b) w += ByteW(t[a++]); return w; }

static int IsCentred(const gx_box *b) { return b->role == GR_TITLE || b->role == GR_SUBTITLE; }

static void BoxRect(const gx_box *b, const Rect *dst, Rect *r) {
  if (b == &notesBox) { *r = notesRect; return; }
  r->h1 = MapX(b->x, dst); r->v1 = MapY(b->y, dst);
  r->h2 = MapX((long)b->x + b->w, dst); r->v2 = MapY((long)b->y + b->h, dst);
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

static void WrapBox(const gx_box *b, const gx_story *st, const Rect *r) {
  gx_u32 start = 0, i;
  int x = r->h1 + 4, y = r->v1 + 10, width = (r->h2 - r->h1) - 8;
  int indent = b->role == GR_BODY ? CharWidth('-') + CharWidth(' ') : 0, avail = width - indent;
  if (b->kind == GB_TABLE) { WrapTable(st, r); return; }
  nlines = 0;
  for (i = 0; i < st->tlen; i++) {
    gx_u32 pos = start;
    if (st->text[i] != GM_CR) continue;
    do {
      gx_u32 e = pos, space = 0, next; int w = 0;
      while (e < i) {
        int cw = ByteW(st->text[e]);
        if (w + cw > avail && e > pos) break;
        if (st->text[e] == ' ') space = e;
        w += cw; e++;
      }
      next = e;
      if (e < i && space > pos) { e = space; next = space + 1; }
      if (nlines < MAX_LINES) {
        lines[nlines].start = pos; lines[nlines].end = e;
        lines[nlines].x = IsCentred(b) ? x + (width - SpanW(st->text, pos, e)) / 2 : x + indent;
        lines[nlines].y = y; lines[nlines].rx = 9999; nlines++;
      }
      y += TEXT_LINE; pos = next;
    } while (pos < i);
    start = i + 1;
  }
}

static void DrawBytes(const gx_u8 *t, gx_u32 a, gx_u32 b, int x, int y) {
  static char buf[256]; int n = 0;
  for (; a < b && n < 255; a++) if (t[a] >= 32 && t[a] < 127) buf[n++] = (char)t[a];
  if (n) { MoveTo(x, y); DrawText((Pointer)buf, n); }
}

static void DrawBoxText(const gx_box *b, const gx_story *st, const Rect *r) {
  int k, fat = b->role == GR_TITLE;
  if (b->kind == GB_TABLE) {
    DrawTable(st, r);
    for (k = 0; k < nlines; k++) DrawBytes(st->text, lines[k].start, lines[k].end, lines[k].x, lines[k].y);
    return;
  }
  WrapBox(b, st, r);
  for (k = 0; k < nlines; k++) {
    const TLine *l = &lines[k];
    if (l->y > r->v2 + 20) break;
    if (b->role == GR_BODY && l->end > l->start && (l->start == 0 || st->text[l->start - 1] == GM_CR)) { MoveTo(r->h1 + 4, l->y); DrawText((Pointer)"- ", 2); }
    DrawBytes(st->text, l->start, l->end, l->x, l->y);
    if (fat) DrawBytes(st->text, l->start, l->end, l->x + 1, l->y);       /* fat: drawn twice, one pixel apart */
  }
}

static int Dark(void) {
  gx_u8 bg = deck && deck->nmasters ? deck->masters[0].bg : 1;
  return bg < deck->c.npalette && deck->c.palette[bg] == 0;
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

/* Draws slide idx into dst (the port's clip decides what shows), shifted by (dx, dy). */
static void DrawSlide(gx_u32 idx, const Rect *dstIn, int dx, int dy) {
  Rect dst; const gx_slide *s; gx_u32 k;
  dst = *dstIn; dst.h1 += dx; dst.h2 += dx; dst.v1 += dy; dst.v2 += dy;
  if (!deck || idx >= deck->nslides) return;
  s = &deck->slides[idx];
  EraseRect(&dst);
  for (k = 0; k < s->nboxes; k++) {
    const gx_box *b = &s->boxes[k];
    Rect r;
    BoxRect(b, &dst, &r);
    if (b->kind == GB_RECT || b->kind == GB_ROUND) { FrameRect(&r); continue; }
    if (b->kind == GB_ELLIPSE) { FrameOval(&r); continue; }
    if (b->kind == GB_LINE) { MoveTo(r.h1, r.v1); LineTo(r.h2, r.v2); continue; }
    if (GX_BOX_HAS_STORY(b->kind)) { gx_story *st = gx_deck_box_story(deck, b); if (st) DrawBoxText(b, st, &r); }
  }
  DrawMaster(idx, &dst);
  if (Dark()) InvertRect(&dst);                 /* drawn black on white, then turned over */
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
static void ShowDeck(void);
static void DrawMaster(gx_u32 idx, const Rect *dst);
static int Dark(void);

static void StartShow(gx_u32 first) {
  static ParamList wp;
  if (!deck || first >= deck->nslides || showWindow) return;
  editBox = -1; cur = first;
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

static void DrawCaret(const gx_story *st) {
  int k;
  for (k = nlines - 1; k >= 0; k--) if (caret >= lines[k].start) {
    int x = lines[k].x + SpanW(st->text, lines[k].start, caret);
    MoveTo(x, lines[k].y - 8); LineTo(x, lines[k].y + 1);
    return;
  }
}

static unsigned char grayMask[8] = { 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA };
static unsigned char solidMask[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

/* The slide with the edit frames: every text box is outlined so an empty one can be clicked. */
static void DrawStage(void) {
  Rect r, port; gx_u32 k; const gx_slide *s;
  if (!deck || cur >= deck->nslides) return;
  GetPortRect(&port);
  ClipRect(&stage);
  DrawSlide(cur, &stage, 0, 0);
  s = &deck->slides[cur];
  SetPenMask((Pointer)grayMask);
  for (k = 0; k < s->nboxes; k++) if (GX_BOX_HAS_STORY(s->boxes[k].kind) && (int)k != editBox) { BoxRect(&s->boxes[k], &stage, &r); FrameRect(&r); }
  SetPenMask((Pointer)solidMask);
  if (EditBox()) {
    const gx_box *b = EditBox(); gx_story *st = gx_deck_box_story(deck, b);
    if (b != &notesBox) {
      BoxRect(b, &stage, &r);
      if (Dark()) SetPenMode(modeXOR);
      FrameRect(&r); InsetRect(&r, -2, -1); FrameRect(&r);
      if (st) { BoxRect(b, &stage, &r); WrapBox(b, st, &r); DrawCaret(st); }
      SetPenMode(modeCopy);
    }
  }
  ClipRect(&port);
  FrameRect(&stage);
  if (notesPage) {
    gx_story *st = gx_deck_notes(deck, &deck->slides[cur], 0);
    ClipRect(&notesRect);
    EraseRect(&notesRect);
    FrameRect(&notesRect);
    if (st) {
      memset(&notesBox, 0, sizeof notesBox); notesBox.kind = GB_TEXT;
      DrawBoxText(&notesBox, st, &notesRect);
      if (editBox == BOX_NOTES) DrawCaret(st);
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
  cur = i; editBox = -1;
  RedrawWindow();
}

static void StartEdit(int box, Point p) {
  const gx_box *b = box == BOX_NOTES ? &notesBox : &deck->slides[cur].boxes[box];
  gx_story *st = gx_deck_box_story(deck, b);
  Rect r; int k, x; gx_u32 off;
  if (!st || !st->tlen) return;
  editBox = box; textMarked = 0;
  BoxRect(b, &stage, &r);
  WrapBox(b, st, &r);
  caret = st->tlen - 1;
  for (k = 0; k < nlines; k++) if (p.v <= lines[k].y + 2 && p.h < lines[k].rx) break;
  if (k < nlines) {
    x = lines[k].x;
    for (off = lines[k].start; off < lines[k].end; off++) { int w = ByteW(st->text[off]); if (p.h < x + (w + 1) / 2) break; x += w; }
    caret = off;
  }
  RedrawEdit();
}

static void ClickInWindow(void) {
  Point p; int k;
  if (!deck) return;
  StartDrawing(docWindow);
  p = lastEvent.where;
  GlobalToLocal(&p);
  if (p.h < LIST_W) {
    gx_u32 i = top + (gx_u32)((p.v - 2) / LIST_ROW);
    if (p.v >= 2 && i < deck->nslides) { if (i == cur && lastEvent.wmClickCount >= 2) StartShow(cur); else SelectSlide(i); }
    return;
  }
  if (cur >= deck->nslides) return;
  if (notesPage && PtInRect(&p, &notesRect)) {
    if (!gx_deck_notes(deck, &deck->slides[cur], 1)) { SysBeep(); return; }
    editBox = BOX_NOTES;
    EditBox();                                   /* fills in notesBox */
    StartEdit(BOX_NOTES, p);
    return;
  }
  for (k = (int)deck->slides[cur].nboxes - 1; k >= 0; k--) {
    const gx_box *b = &deck->slides[cur].boxes[k]; Rect r;
    BoxRect(b, &stage, &r);
    if (GX_BOX_HAS_STORY(b->kind) && PtInRect(&p, &r)) { StartEdit(k, p); return; }
  }
  if (editBox >= 0) { editBox = -1; RedrawEdit(); }
}

/* ---- typing --------------------------------------------------------------------------------------- */

static void MoveLine(int delta, const gx_story *st) {
  int k, x, want; gx_u32 off; gx_box *b = EditBox(); Rect r;
  BoxRect(b, &stage, &r);
  StartDrawing(docWindow);
  WrapBox(b, st, &r);
  for (k = nlines - 1; k > 0; k--) if (caret >= lines[k].start) break;
  if (b->kind == GB_TABLE) delta *= ncols;       /* up and down stay in the column */
  if (k + delta < 0 || k + delta >= nlines) return;
  want = lines[k].x + SpanW(st->text, lines[k].start, caret);
  k += delta; x = lines[k].x;
  for (off = lines[k].start; off < lines[k].end; off++) { int w = ByteW(st->text[off]); if (want < x + (w + 1) / 2) break; x += w; }
  caret = off;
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

static void EditKey(int c) {
  gx_box *b = EditBox(); gx_story *st = b ? gx_deck_box_story(deck, b) : NULL;
  if (!st) { editBox = -1; return; }
  if (caret > st->tlen - 1) caret = st->tlen - 1;
  if (c == 0x1B) editBox = -1;
  else if (c == 0x08) { if (caret > 0) caret--; }
  else if (c == 0x15) { if (caret + 1 < st->tlen) caret++; }
  else if (b->kind == GB_TABLE && (c == 0x09 || c == 0x0D)) TableMove(st, c == 0x0D);
  else if (c == 0x0B) MoveLine(-1, st);
  else if (c == 0x0A) MoveLine(1, st);
  else if (c == 0x7F) { if (caret > 0) MarkText(); if (caret > 0 && gx_story_delete(st, caret - 1, 1) == GX_OK) { caret--; dirty = 1; } }
  else if (c == 0x0D || (c >= 32 && c < 127)) {
    gx_u8 more[TYPE_AHEAD]; int n = 1; more[0] = (gx_u8)c;
    if (c != 0x0D) n = TypeAhead((gx_u8)c, more);
    MarkText();
    if (gx_story_insert(st, caret, more, (gx_u32)n) == GX_OK) { caret += n; dirty = 1; }
    else SysBeep();
  } else return;
  RedrawEdit();
}

static void ListKey(int c) {
  if (!deck) return;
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

static void Changed(gx_u32 select) { dirty = 1; editBox = -1; cur = select; RedrawWindow(); }

static void SlideCommand(int item) {
  if (!deck) return;
  if (item != slide_Delete) Mark();                   /* delete marks after its question */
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
      dirty = 1; editBox = (int)deck->slides[cur].nboxes - 1; caret = 0; textMarked = 0; RedrawWindow();
      break; }
    case slide_DelBox:
      if (editBox < 0 || editBox == BOX_NOTES || gx_deck_delete_box(deck, &deck->slides[cur], (gx_u32)editBox) != GX_OK) { SysBeep(); break; }
      Changed(cur);
      break;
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
    dirty = 1; RedrawEdit(); return;
  }
  gx_wb_init(&w);
  if (gx_deck_save(deck, &w) != 0 || w.err) { gx_wb_free(&w); SysBeep(); return; }
  if (!gx_hist_step(&hist, redo, &w, cur, &p, &n, &at)) { SysBeep(); return; }
  if (gx_deck_load(p, n, &d) != 0 || !d) { if (d) gx_deck_free(d); gx_free(p); SysBeep(); return; }
  gx_free(p);
  gx_deck_free(deck); deck = d;
  textMarked = 0;
  Changed(at < d->nslides ? at : d->nslides - 1);
}

static void InitMenus(void) {
  InsertMenu(NewMenu(">> Design \\N8\r"
                     "--Footer Text...\\N340\r"
                     "--Slide Numbers\\N341\r"
                     "--Dark Background\\N342V\r"
                     "--Notes Page\\N343*Tt\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Show \\N7\r"
                     "--From Start\\N290*Gg\r"
                     "--From This Slide\\N291*Rr\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Transition \\N6\r"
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
  InsertMenu(NewMenu(">> Slide \\N5\r"
                     "--New Slide\\N300*Mm\r"
                     "--New Title Slide\\N301\r"
                     "--New Title Only Slide\\N306\r"
                     "--New Blank Slide\\N307V\r"
                     "--Duplicate\\N302*Dd\r"
                     "--Delete Slide...\\N303\r"
                     "--Move Up\\N304\r"
                     "--Move Down\\N305V\r"
                     "--Insert Table\\N308\r"
                     "--Add Table Column\\N345\r"
                     "--Delete Box\\N309\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Edit \\N3\r"
                     "--Undo\\N250*Zz\r"
                     "--Redo\\N266V*Yy\r"
                     "--Cut\\N251*Xx\r"
                     "--Copy\\N252*Cc\r"
                     "--Paste\\N253*Vv\r"
                     "--Clear\\N254\r"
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
  if (item >= slide_New && item <= slide_DelBox) SlideCommand(item);
  else if (item >= dsn_Footer && item <= dsn_Notes) Design(item);
  else if (item >= tran_Kind && item <= tran_Dir + 3) SetTransition(item);
  else switch (item) {
    case file_New:     if (MayDiscard()) { NewDeck(); ShowDeck(); } break;
    case file_Open:    if (MayDiscard()) { LoadDeck(SAMPLE_PATH); ShowDeck(); } break;
    case file_OpenDlg: if (MayDiscard() && OpenWithDialog()) ShowDeck(); break;
    case file_Save:    DoSave(); RedrawWindow(); break;
    case file_SaveAs:  SaveAs(); RedrawWindow(); break;
    case tab_Column:   TableColumn(); break;
    case file_Outline: if (MayDiscard()) ImportOutline(); break;
    case show_Start:   StartShow(0); break;
    case show_Here:    StartShow(cur); break;
    case edit_Undo:    Undo(0); break;
    case 266:          Undo(1); break;
    case file_Close:   EndShow(); if (MayDiscard()) { CloseEditWindow(); FreeDeck(); } break;
    case file_Quit:    if (MayDiscard()) done = 1; break;
    case apple_About:  message = "GSX-Slides 0.5 - part of the GSX Office Suite (MIT)."; ShowDeck(); message = NULL; break;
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
                          if (showWindow) ShowKey(c); else if (editBox >= 0) EditKey(c); else if (docWindow) ListKey(c); } break;
      default: break;
    }
  } while (!done);
  EndShow();
  CloseEditWindow();
  FreeDeck();
  enddesk();
  return 0;
}
