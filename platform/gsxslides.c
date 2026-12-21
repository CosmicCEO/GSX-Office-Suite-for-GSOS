/* GSX-Slides: the presentation front end for the GSX Office Suite. Opens a GSX Deck file with the portable core,
 * lists its slides, and plays a full-width slide show with the deck's transitions (cut, fade, wipe, push, cover,
 * uncover, split, blinds). No animations, by design.
 *
 * v0.1: open (sample or Standard File), slide list, Show > Start Show (Apple-G), Space / Return / Right / Down =
 * next, Left / Up / Delete = previous, Esc or Q ends the show. Text boxes are drawn from the story text with
 * word wrap; roles decide the look (title: fat and centred, subtitle: centred, body: bulleted lines).
 * Not yet: editing slides, notes view, images, shapes other than rectangles, Save.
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
#define file_Close   255
#define file_Quit    256
#define file_Open    258      /* Open Sample */
#define file_OpenDlg 259
#define show_Start   290

#define SAMPLE_PATH ":GSX.OFFICE:SAMPLES:INTRO"
#define MAX_FILE    60000L
#define LIST_ROW    14

static int done;
static WmTaskRec lastEvent;
static GrafPortPtr docWindow = NULL;    /* the slide list window */
static GrafPortPtr showWindow = NULL;   /* the show window, while a show runs */
static char winTitle[] = "\pGSX-Slides";
static char showTitle[] = "\p";

static gx_deck *deck = NULL;
static const char *message = NULL;
static gx_u32 cur = 0;                  /* selected slide (list) / current slide (show) */

static const char *transName[] = { "none", "Cut", "Fade", "Wipe", "Push", "Cover", "Uncover", "Split", "Blinds" };

/* ---- document ----------------------------------------------------------------------------- */

static void FreeDeck(void) {
  if (deck) { gx_deck_free(deck); deck = NULL; }
  cur = 0;
}

static void LoadDeck(const char *path) {
  FILE *f; unsigned char *buf; size_t n; gx_deck *d = NULL; int rc;
  FreeDeck();
  message = NULL;
  f = fopen(path, "rb");
  if (!f) { message = "Could not open that file."; return; }
  buf = (unsigned char *)malloc((size_t)MAX_FILE);
  if (!buf) { fclose(f); message = "Out of memory."; return; }
  n = fread(buf, 1, (size_t)MAX_FILE, f);
  fclose(f);
  rc = gx_deck_load(buf, (gx_u32)n, &d);
  free(buf);
  if (rc != 0 || !d) { if (d) gx_deck_free(d); message = "This is not a GSX-Slides file."; return; }
  deck = d;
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

/* Draws one paragraph (printable bytes only) wrapped to width w. Returns the new baseline y. */
static int DrawPara(const gx_u8 *t, int n, int x, int y, int w, int center, int fat, const char *prefix, int bottom) {
  char p[240]; int len = 0, pos = 0, i, first = 1;
  int pl = prefix ? (int)strlen(prefix) : 0, indent = pl ? TextW(prefix, pl) : 0, avail = w - indent;
  for (i = 0; i < n && len < 239; i++) if (t[i] >= 32 && t[i] < 127) p[len++] = (char)t[i];
  if (len == 0) return y + 11;
  while (pos < len) {
    int e = pos, lastsp = -1, lw = 0, cut, x0, ww;
    while (e < len) {
      int cw = CharWidth((int)(unsigned char)p[e]);
      if (lw + cw > avail && e > pos) break;
      if (p[e] == ' ') lastsp = e;
      lw += cw; e++;
    }
    cut = e;
    if (e < len && lastsp > pos) cut = lastsp;       /* break at the last space that fit */
    ww = TextW(p + pos, cut - pos);
    x0 = center ? x + (w - ww) / 2 : x + indent;
    if (y <= bottom) {
      if (first && pl) { MoveTo(x, y); DrawText((Pointer)prefix, pl); }
      PutText(x0, y, p + pos, cut - pos, fat);
    }
    y += 11; first = 0;
    pos = cut;
    while (pos < len && p[pos] == ' ') pos++;
  }
  return y;
}

/* Draws slide idx into dst (the port's clip decides what shows). xoff shifts everything sideways. */
static void DrawSlide(gx_u32 idx, const Rect *dstIn, int xoff) {
  Rect dst; const gx_slide *s; gx_u32 k;
  dst = *dstIn; dst.h1 += xoff; dst.h2 += xoff;
  if (!deck || idx >= deck->nslides) return;
  s = &deck->slides[idx];
  { Rect full = dst; EraseRect(&full); }
  for (k = 0; k < s->nboxes; k++) {
    const gx_box *b = &s->boxes[k];
    Rect r;
    r.h1 = MapX(b->x, &dst); r.v1 = MapY(b->y, &dst);
    r.h2 = MapX((long)b->x + b->w, &dst); r.v2 = MapY((long)b->y + b->h, &dst);
    if (b->kind == GB_RECT || b->kind == GB_ROUND) { FrameRect(&r); continue; }
    if (b->kind == GB_ELLIPSE) { FrameOval(&r); continue; }
    if (b->kind == GB_LINE) { MoveTo(r.h1, r.v1); LineTo(r.h2, r.v2); continue; }
    if (b->kind == GB_TEXT) {
      gx_story *st = gx_deck_box_story(deck, b);
      gx_u32 i, start = 0; int y = r.v1 + 10, isTitle = (b->role == GR_TITLE), center = (b->role == GR_TITLE || b->role == GR_SUBTITLE);
      if (!st) continue;
      for (i = 0; i <= st->tlen; i++) {
        if (i == st->tlen || st->text[i] == GM_CR) {
          if (i > start || i < st->tlen)
            y = DrawPara(st->text + start, (int)(i - start), r.h1 + 4, y, (r.h2 - r.h1) - 8, center, isTitle,
                         (b->role == GR_BODY) ? "- " : NULL, r.v2 + 20);
          start = i + 1;
        }
      }
    }
  }
}

/* ---- transitions ------------------------------------------------------------------------------ */

#define STEPS 8

static void ClipTo(int h1, int v1, int h2, int v2) { Rect c; c.h1 = h1; c.v1 = v1; c.h2 = h2; c.v2 = v2; ClipRect(&c); }

static void Transition(gx_u32 from, gx_u32 to, int kind) {
  Rect full; int i, W, H;
  GetPortRect(&full);
  W = full.h2 - full.h1; H = full.v2 - full.v1;
  if (kind == GT_NONE || kind == GT_CUT) { DrawSlide(to, &full, 0); return; }
  for (i = 1; i <= STEPS; i++) {
    int f = (W * i) / STEPS, g = (H * i) / STEPS;
    switch (kind) {
      case GT_WIPE:
        ClipTo(full.h1, full.v1, full.h1 + f, full.v2); DrawSlide(to, &full, 0); break;
      case GT_PUSH:
        ClipTo(full.h1, full.v1, full.h2, full.v2);
        DrawSlide(from, &full, -f); ClipTo(full.h2 - f, full.v1, full.h2, full.v2); DrawSlide(to, &full, W - f); break;
      case GT_COVER:
        ClipTo(full.h2 - f, full.v1, full.h2, full.v2); DrawSlide(to, &full, W - f); break;
      case GT_UNCOVER:
        ClipTo(full.h1, full.v1, full.h2 - f, full.v2); DrawSlide(to, &full, -f);
        ClipTo(full.h2 - f, full.v1, full.h2, full.v2); DrawSlide(to, &full, 0); break;
      case GT_SPLIT:
        ClipTo(full.h1 + (W - f) / 2, full.v1, full.h1 + (W + f) / 2, full.v2); DrawSlide(to, &full, 0); break;
      case GT_BLINDS: case GT_FADE: default: {
        int band = 0, bh = H / STEPS + 1;
        for (band = 0; band < STEPS; band++) {      /* growing strips from each band's top (fade is the same, finer) */
          int top = full.v1 + band * bh;
          ClipTo(full.h1, top, full.h2, top + (bh * i) / STEPS + 1); DrawSlide(to, &full, 0);
        }
        break; }
    }
  }
  ClipRect(&full);
  DrawSlide(to, &full, 0);
}

/* ---- the show ---------------------------------------------------------------------------------- */

static void ShowDraw(void) {
  Rect r;
  if (!showWindow) return;
  GetPortRect(&r);
  ClipRect(&r);
  DrawSlide(cur, &r, 0);
}

static void StartShow(void) {
  static ParamList wp;
  if (!deck || deck->nslides == 0 || showWindow) return;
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
  StartDrawing(showWindow);
  ShowDraw();
}

static void EndShow(void) {
  if (showWindow) { CloseWindow(showWindow); showWindow = NULL; }
}

static void GoTo(gx_u32 to) {
  gx_u32 from = cur;
  if (!showWindow || !deck || to >= deck->nslides || to == from) return;
  StartDrawing(showWindow);
  Transition(from, to, deck->slides[to].tran.kind);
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

/* ---- the slide list window ---------------------------------------------------------------------- */

static void DrawList(void) {
  Rect r; gx_u32 i; char t[80], row[120];
  GetPortRect(&r);
  EraseRect(&r);
  if (!deck || message) {
    const char *m = message ? message : "No deck open.";
    MoveTo(r.h1 + 10, r.v1 + 24); DrawText((Pointer)m, (int)strlen(m));
    return;
  }
  for (i = 0; i < deck->nslides; i++) {
    int y = 6 + (int)i * LIST_ROW, n;
    Rect b;
    SlideTitle(&deck->slides[i], t, 60);
    n = sprintf(row, "%2lu  %s", (unsigned long)(i + 1), t);
    MoveTo(8, y + 10); DrawText((Pointer)row, n);
    n = sprintf(row, "[%s]", transName[deck->slides[i].tran.kind <= GT_MAXKIND ? deck->slides[i].tran.kind : 0]);
    MoveTo(r.h2 - 20 - TextW(row, n), y + 10); DrawText((Pointer)row, n);
    if (i == cur) { b.v1 = y; b.v2 = y + LIST_ROW - 1; b.h1 = 2; b.h2 = r.h2 - 2; InvertRect(&b); }
  }
}

static void RedrawList(void) { if (docWindow) { StartDrawing(docWindow); DrawList(); } }

static void OpenListWindow(void) {
  static ParamList wp;
  if (docWindow) return;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0xD5E4;
  wp.wTitle      = (Pointer)winTitle;
  wp.wDataH = 200; wp.wDataW = 600;
  wp.wMaxH = 200;  wp.wMaxW = 640;
  wp.wScrollVer = LIST_ROW; wp.wPageVer = LIST_ROW * 6;
  wp.wPosition.v1 = 25; wp.wPosition.h1 = 10; wp.wPosition.v2 = 188; wp.wPosition.h2 = 630;
  wp.wPlane = (GrafPortPtr)topMost;
  docWindow = NewWindow(&wp);
  if (docWindow) {
    if (deck) SetDataSize(600, 12 + (int)deck->nslides * LIST_ROW, docWindow);
    SetContentDraw((VoidProcPtr)DrawList, docWindow);
    StartDrawing(docWindow);
  }
}

static void CloseListWindow(void) { if (docWindow) { CloseWindow(docWindow); docWindow = NULL; } }

static void ShowList(void) { CloseListWindow(); OpenListWindow(); RedrawList(); }

static void ClickInList(void) {
  Point p; gx_u32 i;
  if (!deck || message) return;
  p = lastEvent.where;
  StartDrawing(docWindow);
  GlobalToLocal(&p);
  if (p.v < 6) return;
  i = (gx_u32)((p.v - 6) / LIST_ROW);
  if (i >= deck->nslides) return;
  cur = i;
  RedrawList();
  if (lastEvent.wmClickCount >= 2) StartShow();
}

static void ListKey(int c) {
  if (!deck || message) return;
  if (c == 0x0B && cur > 0) cur--;
  else if (c == 0x0A && cur + 1 < deck->nslides) cur++;
  else if (c == 0x0D) { StartShow(); return; }
  else return;
  RedrawList();
}

/* ---- files, menus, main loop --------------------------------------------------------------------- */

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

static void InitMenus(void) {
  InsertMenu(NewMenu(">> Show \\N5\r"
                     "--Start Show\\N290*Gg\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Edit \\N3\r"
                     "--Undo\\N250V*Zz\r"
                     "--Cut\\N251V*Xx\r"
                     "--Copy\\N252V*Cc\r"
                     "--Paste\\N253V*Vv\r"
                     "--Clear\\N254V\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>  File \\N2\r"
                     "--Open...\\N259*Oo\r"
                     "--Open Sample\\N258\r"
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
  switch (item) {
    case file_Open:    LoadDeck(SAMPLE_PATH); ShowList(); break;
    case file_OpenDlg: if (OpenWithDialog()) ShowList(); break;
    case show_Start:   StartShow(); break;
    case file_Close:   EndShow(); CloseListWindow(); break;
    case file_Quit:    done = 1; break;
    case apple_About:
      FreeDeck();
      message = "GSX-Slides 0.2 - part of the GSX Office Suite (MIT).";
      ShowList();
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
  LoadDeck(SAMPLE_PATH);
  OpenListWindow();
  RedrawList();
  done = 0;
  do {
    event = TaskMaster(0x076E, &lastEvent);
    switch (event) {
      case wInSpecial:
      case wInMenuBar:  HandleMenu((int)lastEvent.wmTaskData); break;
      case wInGoAway:   CloseListWindow(); break;
      case wInContent:  if (!showWindow) ClickInList(); break;
      case keyDownEvt:
      case autoKeyEvt:  { int c = (int)(lastEvent.message & 0xFF);
                          if (showWindow) ShowKey(c); else ListKey(c); } break;
      default: break;
    }
  } while (!done);
  EndShow();
  CloseListWindow();
  FreeDeck();
  enddesk();
  return 0;
}
