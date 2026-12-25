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
 * Shapes have line width, dash, cap, join and see-through fills; Arrange also places them by number and duplicates
 * them with a repeated offset. Edit copies and pastes formats; Insert puts in dates and times.
 * Table boxes keep plain cell text: Tab starts the next cell, Return the next row. File > Import Outline reads a text file.
 * Views: Normal, Slide Sorter, Slide Master (master, layouts, notes and handout masters), Notes Page.
 * Undo and redo: text in the box being edited first, then saved copies of the slides changed (one per box visit).
 * Not yet: images, character formatting in tables, rotating, grouping.
 *
 * Same program shape as gsxview.c and gsxgrid.c. */

#include <orca.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
#include <qdaux.h>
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
#define file_Props   400
#define edit_Special 401
#define view_Normal  402
#define view_Sorter  403
#define view_Master  404
#define slide_Layout 405
#define slide_Hide   406
#define slide_Reset  407
#define slide_Layouts 408
#define ins_Draw     409
#define ins_Symbol   410
#define ins_Link     411
#define ins_Holder   412
#define txt_Effects  413
#define txt_Case     414
#define txt_Clear    415
#define txt_Font2    416
#define par_Justify  417
#define par_Deeper   418
#define par_Shallower 419
#define par_Options  420
#define par_Tabs     421
#define box_Options  422
#define arr_Align    423
#define tbl_Style    430      /* the table commands run on from here */
#define tbl_Options  431
#define tbl_RowAbove 432
#define tbl_RowBelow 433
#define tbl_ColLeft  434
#define tbl_ColRight 435
#define tbl_DelRow   436
#define tbl_DelCol   437
#define tbl_Merge    438
#define tbl_Split    439
#define tbl_DistRows 440
#define tbl_DistCols 441
#define tbl_Size     442
#define tbl_Cell     443
#define dsn_Theme    450
#define dsn_Variant  451
#define dsn_Colors   452
#define dsn_Fonts    453
#define dsn_Effects  454
#define dsn_BgStyle  455
#define dsn_Format   456
#define dsn_HideArt  457
#define dsn_Size     458
#define dsn_Handout  459
#define tran_Options 460
#define tran_Timing  461
#define tran_All     462
#define ins_Date     470
#define arr_Dup      471
#define arr_SizePos  472
#define arr_Style    473
#define arr_Alpha    474
#define txt_Replace  475
#define edit_CopyFmt 476
#define edit_PasteFmt 477

#define SAMPLE_PATH ":GSX.OFFICE:SAMPLES:INTRO"
#define LIST_ROW    12
#define LIST_W      168
#define TEXT_LINE   11
#define FIND_MAX    40

static int done;
static WmTaskRec lastEvent;
static GrafPortPtr docWindow = NULL;    /* the editor window */
#include "gsxpanel.h"
#include "gsxfile.h"
#define DOC_TOP 26             /* the editor window's content, without the panel */
static void PanelCommand(int item);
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
static Rect page;                       /* the slide rectangle being drawn: table rows and margins scale with it */
static gx_mview mview;                  /* open while the Slide Master view shows */
static gx_u32 savedCur = 0;             /* the slide to come back to from it */
static int sorter = 0, drawTable = 0;
static gx_u32 selMask[2];               /* objects picked along with selBox (Shift-click) */
static int textHigh = 0;                /* height of the text last laid out, pixels */
static gx_story *clipText = NULL;       /* the last copied text, with its formatting */
static int textNewer = 0;               /* it was copied after the last object or slide */
static gx_u32 dupOid = 0;               /* the last duplicate, and where its original was: the repeat offset */
static int dupX, dupY;
static int fmtText = 0, fmtShape = 0;   /* a copied format: of text, of a shape */
static int noDraw = 0;                  /* a command that formats several things draws once, itself */
static void SetNow(void);

static void LeaveMaster(void);
static void EffStale(void);
static void LayStale(void);
#define SORT_COLS 4
#define SORT_ROWS 3
static void SetView(int how);
static void Picked(gx_u32 *m);
static void ToggleSel(int k);
static void DrawSorter(void);
static void SorterSelect(gx_u32 i);
static void SorterClick(Point p, int clicks);
static void DrawTableDrag(Point from);
static void HideSlide(void);
static void SlideCommand(int item);
static void Level(int dir);
static void FitShape(gx_box *b);
static void Clipboard(int op);
static void Fit(const Rect *space, Rect *at);

static const char *transName[] = { "none", "Cut", "Fade", "Wipe", "Push", "Cover", "Uncover", "Split", "Blinds" };

/* ---- document ----------------------------------------------------------------------------- */

static gx_hist hist;                    /* undo and redo */
static int textMarked = 0;              /* this visit to a box already has its undo step */

static void Reset(void) { dupOid = 0; fmtText = fmtShape = 0; sorter = 0; drawTable = 0; selMask[0] = selMask[1] = 0; cur = 0; top = 0; editBox = -1; selBox = -1; caret = 0; anchor = 0; dirty = 0; message = NULL; }

/* The watch, for what takes over a second. The main loop puts the arrow back, and so does a question. */
static int busy = 0;
static void Busy(void) { if (!busy && !showWindow && QDAuxStatus()) { WaitCursor(); busy = 1; } }
static void Ready(void) { if (busy && !showWindow) InitCursor(); busy = 0; }

static gx_wbuf early; static int haveEarly = 0;            /* the current slide as saved for the next MarkText */
static void DropEarly(void) { if (haveEarly) gx_wb_free(&early); haveEarly = 0; }
static void FreeDeck(void) {
  DropEarly();
  if (deck) { if (mview.open) gx_deck_mv_close(deck, &mview); gx_deck_free(deck); deck = NULL; }
  curPath[0] = 0;
  gx_hist_clear(&hist);
  Reset();
}

/* One undo step, before a change: that of n slides at `at` into del slides, or with n < 0 of anything in the deck, which
 * saves all of it and takes seconds. */
static void MarkSlides(gx_u32 at, long n, gx_u32 del) {
  gx_wbuf w;
  DropEarly();
  if (!deck || mview.open) return;       /* the master view is one undo step, taken on the way in */
  gx_wb_init(&w);
  if (n < 0) Busy();
  /* no record for this change: older slide records would then land on other slides, so drop them all */
  if ((n < 0 ? gx_deck_save(deck, &w) : gx_slides_snap(deck, at, (gx_u32)n, del, &w)) != 0 || w.err) { gx_wb_free(&w); gx_hist_clear(&hist); SysBeep(); return; }
  gx_hist_mark(&hist, &w, cur);
}
static void Mark(void) { MarkSlides(cur, 1, 1); }          /* before a change to the current slide alone */
static void MarkDeck(void) { MarkSlides(0, -1, 0); }       /* before any other */
static void MarkText(void) {                               /* one step for a visit to a box */
  if (textMarked) return;
  textMarked = 1;
  if (haveEarly) { haveEarly = 0; gx_hist_mark(&hist, &early, cur); } else Mark();
}
/* Called when no key or click waits: the slide is saved for undo before the first key in a box, which then need not. */
static void MarkEarly(void) {
  if (editBox < 0 || textMarked || haveEarly || !deck || mview.open || showWindow) return;
  gx_wb_init(&early);
  if (gx_slides_snap(deck, cur, 1, 1, &early) != 0 || early.err) gx_wb_free(&early); else haveEarly = 1;
}

static void LoadDeck(const char *path) {
  FILE *f; unsigned char *buf; long size; size_t n; gx_deck *d = NULL; int rc;
  FreeDeck();
  f = fopen(path, "rb");
  if (!f) { message = "Could not open that file."; return; }
  Busy();
  {                                             /* ask for only what the file needs: memory is short */
    if (fseek(f, 0L, SEEK_END) || (size = ftell(f)) < 0) size = 0;
    rewind(f);
    buf = (unsigned char *)malloc((size_t)size + 1); }
  if (!buf) { fclose(f); message = "Out of memory."; return; }
  n = fread(buf, 1, (size_t)size, f);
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
        const char *t = c == GM_FIELD ? gx_date_field(st, i) : NULL;
        if (c == GM_CR) break;
        if (t) { while (*t && n < max - 1) out[n++] = *t++; }
        else if (c >= 32 && c < 127) out[n++] = (char)c;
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

static void SetNow(void) {                      /* what date fields show */
  time_t now = time(NULL); struct tm *t = localtime(&now);
  if (t) gx_set_now(t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min);
}

/* ---- drawing a slide ------------------------------------------------------------------------- */

static int TextW(const char *s, int n) { return n > 0 ? (int)TextWidth((Pointer)s, (Word)n) : 0; }

/* While a part of the slide is redrawn: that part, and a hole in it that keeps its pixels. NULL: all of it. Everything
 * is drawn in its usual order under a clip, so the result is that of a whole redraw; what lies outside is passed over. */
static const Rect *part = NULL, *hole = NULL;
static int Shows(int h1, int v1, int h2, int v2) {
  if (!part) return 1;
  if (h1 >= part->h2 || h2 <= part->h1 || v1 >= part->v2 || v2 <= part->v1) return 0;
  return !hole || h1 < hole->h1 || h2 > hole->h2 || v1 < hole->v1 || v2 > hole->v2;
}
static void ClipPart(const Rect *in) {          /* clips to the part of in that is redrawn */
  static RegionHndl a = NULL, b = NULL; Rect r = *in;
  if (part) {
    if (r.h1 < part->h1) r.h1 = part->h1;
    if (r.v1 < part->v1) r.v1 = part->v1;
    if (r.h2 > part->h2) r.h2 = part->h2;
    if (r.v2 > part->v2) r.v2 = part->v2;
    if (r.h2 < r.h1) r.h2 = r.h1;
    if (r.v2 < r.v1) r.v2 = r.v1;
  }
  ClipRect(&r);
  if (!hole) return;
  if (!a) { a = NewRgn(); b = NewRgn(); }
  RectRgn(a, &r); RectRgn(b, (Rect *)hole);
  DiffRgn(a, b, a); SetClip(a);
}

static int MapX(long x, const Rect *dst) { return dst->h1 + (int)((x * (long)(dst->h2 - dst->h1)) / (long)deck->sw); }
static int MapY(long y, const Rect *dst) { return dst->v1 + (int)((y * (long)(dst->v2 - dst->v1)) / (long)deck->sh); }

static void BoxRect(const gx_box *b, const Rect *dst, Rect *r) {
  if (b == &notesBox) { *r = notesRect; return; }
  r->h1 = MapX(b->x, dst); r->v1 = MapY(b->y, dst);
  r->h2 = MapX((long)b->x + b->w, dst); r->v2 = MapY((long)b->y + b->h, dst);
}

/* the text scale of a slide drawn into dst: the larger editor and show pictures take the larger type */
static int ZoomFor(const Rect *dst) {
  long pct = dst->v2 - dst->v1 >= 170 ? 50 : 40;
  pct = pct * 4320L / (long)deck->sh;
  return pct < 10 ? 10 : pct > 100 ? 100 : (int)pct;
}

static void PenColor(int n) { if (n == 0) SetSolidPenPat(0); else Dither(n); }

/* two colours mixed: a checker of pixels */
static void Mix(int a, int b) {
  static unsigned char pat[32]; int i;
  for (i = 0; i < 32; i++) pat[i] = (unsigned char)((i >> 3) & 1 ? (b << 4) | a : (a << 4) | b);
  SetPenPat((Pointer)pat);
}

static int plainCell = 0;                   /* text in a filled table cell goes straight on the fill */
static int onBg = 0, onDark = 0;            /* what is behind the slide being drawn: not white; dark */

static int DarkIndex(int c) {
  gx_u16 rgb;
  if (c < 0) return 0;
  rgb = qdRgb[c];
  return (int)((rgb >> 8) & 15) * 3 + (int)((rgb >> 4) & 15) * 6 + (int)(rgb & 15) < 70;
}

/* Is the background of slide i dark: the edit marks and the caret are then white. */
static int Dark(void) {
  gx_bg bg;
  if (!deck || cur >= deck->nslides) return 0;
  gx_deck_bg_get(deck, mview.open ? NULL : &deck->slides[cur], &bg);
  return DarkIndex(QDColor(bg.c1, 15));
}

static void PaintBackground(const gx_slide *s, const Rect *dst) {
  gx_bg bg; int a, b, i;
  gx_deck_bg_get(deck, s, &bg);
  a = QDColor(bg.c1, 15); b = QDColor(bg.c2, 15);
  onDark = DarkIndex(a);
  onBg = !(bg.kind == GFILL_SOLID && a == 15);
  if (!onBg) { EraseRect(dst); return; }
  if (bg.kind == GFILL_GRADIENT) {
    Rect r = *dst; int h = dst->v2 - dst->v1;
    for (i = 0; i < 8; i++) {
      r.v1 = dst->v1 + (int)((long)h * i / 8); r.v2 = dst->v1 + (int)((long)h * (i + 1) / 8);
      if (i < 3) PenColor(a); else if (i < 5) Mix(a, b); else PenColor(b);
      PaintRect(&r);
    }
  } else {
    if (bg.kind == GFILL_PATTERN) Mix(a, b); else PenColor(a);
    PaintRect(dst);
  }
  SetSolidPenPat(0);
}

/* one run of text over whatever the slide has behind it */
static void SRun(const char *buf, int n, gx_u8 face, int fg, int bg) {
  Point a, b; Rect r; static FontInfoRecord fi;
  if (!onBg) { DrawRun(buf, n, face, fg, bg); return; }
  if ((!onDark && !plainCell) || bg != 15) {        /* black text is unreadable on a dither: a light tinted slide gives each run a white patch */
    GetPen(&a); GetFontInfo(&fi);
    SetRect(&r, a.h, a.v - fi.ascent, a.h + TextW(buf, n), a.v + fi.descent);
    SetSolidPenPat(15); PaintRect(&r); SetSolidPenPat(0);
    DrawRun(buf, n, face, fg, bg);
    return;
  }
  SetTextMode(modeForeCopy);
  SetForeColor(onDark ? 3 : 0);
  SetSolidPenPat(onDark ? 15 : 0);                 /* underline and strike */
  DrawRun(buf, n, face, 0, 15);
  if (onDark && fg != 0 && fg != 15) {
    GetPen(&b); GetFontInfo(&fi);
    SetRect(&r, a.h, a.v - fi.ascent, b.h, a.v + fi.descent);
    SetPenMode(modeBIC); Dither(15 - fg); PaintRect(&r); SetPenMode(modeCopy);
  }
  SetSolidPenPat(0); SetForeColor(0); SetTextMode(modeCopy);
}
static void SText(const char *s, int n) { UseFont(0, 0); SRun(s, n, 0, 0, 15); }

static unsigned char grayMask[8] = { 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA };
static unsigned char solidMask[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
/* see-through fills: the pen mask leaves a quarter, half or three quarters of what is underneath, in pixel pairs so
 * that the two halves of a 640-mode colour stay together */
static unsigned char seeMask[3][8] = {
  { 0xFF, 0x33, 0xFF, 0xCC, 0xFF, 0x33, 0xFF, 0xCC },
  { 0x33, 0xCC, 0x33, 0xCC, 0x33, 0xCC, 0x33, 0xCC },
  { 0x33, 0x00, 0xCC, 0x00, 0x33, 0x00, 0xCC, 0x00 } };

/* ---- tables: the text is a story (row per paragraph, tabs between cells); one TLine per cell ---- */

#define TEXT_LINE   11
#define MAX_CELLS   (GX_DT_ROWS * GX_DT_COLS)
typedef struct { gx_u32 start, end; int x, y; Rect r; gx_u8 row, col, covered, bold; } TLine;   /* bytes [start, end) at (x, baseline y) in cell r */
static TLine lines[MAX_CELLS];
static int nlines, ncols;
static gx_dtab dt;                          /* of the table last wrapped */

/* the attributes at an offset; kept while the run and the paragraph stay the same */
static const gx_story *effSt; static gx_u32 effFrom, effTo; static gx_eff eff;
static const gx_story *lookSt;            /* the same for a table's characters */
static const gx_eff *EffAt(const gx_story *st, gx_u32 off);
/* A table character's look: the table style's bold plus what was set on the text itself. Without a font or size of
 * its own it stays in the system font, so fam and pt are 0. */
static void CellLook(const gx_story *st, gx_u32 i, int bold, gx_u8 *face, Word *fam, int *pt, int *fg, int *bg) {
  static gx_u32 from, to; static int pct, kpt, kfg, kbg; static gx_u8 kface; static Word kfam;      /* the last run's */
  if (st != lookSt || i < from || i >= to || pct != viewPct) {
    gx_u32 rs = 0, n, ri = gx_story_run_index(st, i, &rs); const gx_props *p = &st->runs[ri].props; const gx_eff *e;
    lookSt = st; from = rs; to = rs + st->runs[ri].len; pct = viewPct;
    kface = gx_props_u8(p, GP_FACE, 0); kfam = 0; kpt = 0; kfg = 0; kbg = 15;
    if (p->len) {
      e = EffAt(st, i); from = effFrom; to = effTo;
      if (gx_props_get(p, GP_FONT, &n) || gx_props_get(p, GP_SIZE, &n)) { kfam = FamOf(e->font); kpt = FacePt(e->size8, e->face); }
      if (gx_props_get(p, GP_COLOR, &n)) kfg = QDColor(e->color, 0);
      if (gx_props_get(p, GP_BG, &n)) kbg = QDColor(e->back, 15);
    }
  }
  *face = (gx_u8)(kface | (bold ? GF_BOLD : 0)); *fam = kfam; *pt = kpt; *fg = kfg; *bg = kbg;
}
static int CellCharW(const gx_story *st, gx_u32 i, int bold) {
  gx_u8 c = st->text[i], face; Word fam; int pt, fg, bg;
  if (c == GM_FIELD) {                                   /* a date, as wide as its letters */
    const char *t = gx_date_field(st, i); int w = 0;
    if (!t) return 0;
    CellLook(st, i, bold, &face, &fam, &pt, &fg, &bg);
    if (pt) { const gx_eff *e = EffAt(st, i); while (*t) w += PxWidth(e->font, e->size8, face, (unsigned char)*t++); return w; }
    UseFont(0, 0); SetTextFace(face);
    while (*t) w += CharWidth((int)(unsigned char)*t++);
    return w;
  }
  if (c < 32 || c == 127) return 0;
  CellLook(st, i, bold, &face, &fam, &pt, &fg, &bg);
  if (pt) { const gx_eff *e = EffAt(st, i); return PxWidth(e->font, e->size8, face, c); }
  UseFont(0, 0); SetTextFace(face);
  return CharWidth((int)c);
}
static int CellSpan(const gx_story *st, gx_u32 a, gx_u32 b, int bold) {
  int w = 0; while (a < b) w += CellCharW(st, a++, bold); SetTextFace(0); return w;
}
static void DrawBytes(const gx_u8 *t, gx_u32 a, gx_u32 b, int x, int y) {
  static char buf[256]; int n = 0;
  for (; a < b && n < 255; a++) if (t[a] >= 32 && t[a] != 127) buf[n++] = (char)t[a];
  if (n) { MoveTo(x, y); SText(buf, n); }
}
static int tall[GX_DT_ROWS];              /* pixels a row's largest text stands above the plain size */
static int xs[GX_DT_COLS + 1], ys[GX_DT_ROWS + 1];         /* where the columns and rows of that table start */
static const gx_story *wrapSt = NULL; static Rect wrapR; static int wrapPct;       /* its text (NULL: it may have changed), place, scale */
static void WrapTable(const gx_box *b, const gx_story *st, const Rect *r) {
  long sum = 0, acc = 0; int i, c, row;
  nlines = 0; ncols = 1; wrapSt = st; wrapR = *r; wrapPct = viewPct;
  if (gx_dtab_get(deck, b, &dt)) return;
  ncols = dt.cols;
  for (c = 0; c < dt.cols; c++) sum += dt.colw[c];
  for (c = 0; c <= dt.cols; c++) { xs[c] = r->h1 + (int)((long)(r->h2 - r->h1) * acc / sum); if (c < dt.cols) acc += dt.colw[c]; }
  ys[0] = r->v1;
  for (i = 0; i < dt.rows; i++) {
    int h = dt.rowh[i] ? (int)((long)dt.rowh[i] * (page.v2 - page.v1) / (long)deck->sh) : TEXT_LINE + 1;
    gx_u32 o, z, last; gx_u8 face; Word fam; int pt, fg, bg;
    tall[i] = 0; gx_dtab_text(st, i, 0, &o, &z); gx_dtab_text(st, i, dt.cols - 1, &z, &last);
    for (; o < last; o++) if (st->text[o] >= 32) { CellLook(st, o, 0, &face, &fam, &pt, &fg, &bg); if (pt - 9 > tall[i]) tall[i] = pt - 9; }
    ys[i + 1] = ys[i] + (h < TEXT_LINE + 1 + tall[i] ? TEXT_LINE + 1 + tall[i] : h);
  }
  for (row = 0; row < dt.rows; row++) for (c = 0; c < dt.cols; c++) {
    TLine *ln = &lines[nlines++]; const gx_dcell *x = &dt.c[row][c]; gx_u8 fill; int bold, w, m;
    gx_dtab_text(st, row, c, &ln->start, &ln->end);
    ln->row = (gx_u8)row; ln->col = (gx_u8)c; ln->covered = !x->cs;
    gx_dtab_look(&dt, row, c, &fill, &bold); ln->bold = (gx_u8)bold;
    SetRect(&ln->r, xs[c], ys[row], xs[x->cs && c + x->cs <= dt.cols ? c + x->cs : c + 1], ys[x->cs && row + x->rs <= dt.rows ? row + x->rs : row + 1]);
    m = x->margin;
    w = CellSpan(st, ln->start, ln->end, bold);
    ln->x = ln->r.h1 + 1 + m + (x->halign == 1 ? (ln->r.h2 - ln->r.h1 - 2 - 2 * m - w) / 2 : x->halign == 2 ? ln->r.h2 - ln->r.h1 - 2 - 2 * m - w : 0);
    if (ln->x < ln->r.h1 + 1) ln->x = ln->r.h1 + 1;
    ln->y = x->valign == 1 ? (ln->r.v1 + ln->r.v2 + tall[row]) / 2 + 4 : x->valign == 2 ? ln->r.v2 - 2 : ln->r.v1 + 9 + tall[row];
  }
}

static void TableLay(const gx_box *b, const gx_story *st, const Rect *r) {       /* the same, unless it is the last one still */
  if (wrapSt != st || wrapPct != viewPct || wrapR.h1 != r->h1 || wrapR.v1 != r->v1 || wrapR.h2 != r->h2 || wrapR.v2 != r->v2) WrapTable(b, st, r);
}

/* a fill behind text, see-through by BX_ALPHA; the flags then say what the text stands on */
static void TextFill(int f, int see, const Rect *r) {
  int wasDark = onDark;
  if (see > 3) see = 0;
  PenColor(f);
  if (see) SetPenMask((Pointer)seeMask[see - 1]);
  PaintRect(r);
  SetPenMask((Pointer)solidMask);
  SetSolidPenPat(0);
  onDark = see < 2 ? DarkIndex(f) : wasDark;      /* mostly see-through: what is underneath decides the ink */
  onBg = see || f != 15; plainCell = 1;
}
static void BoxFill(const gx_box *b, const Rect *r) {     /* a text box's own fill */
  int f;
  if (b == &notesBox || b->kind != GB_TEXT) return;
  if ((f = QDColor(b->fill, -1)) >= 0) TextFill(f, gx_props_u8(&b->p, BX_ALPHA, 0), r);
}

static void DrawTable(const gx_box *b, const gx_story *st, const Rect *r) {
  int k; int wasBg = onBg, wasDark = onDark, see = gx_props_u8(&b->p, BX_ALPHA, 0);
  TableLay(b, st, r);
  for (k = 0; k < nlines; k++) {
    TLine *ln = &lines[k]; const gx_dcell *x = &dt.c[ln->row][ln->col]; gx_u8 fill; int bold, f, n; gx_u32 i; static char buf[128]; int w;
    if (ln->covered || !Shows(ln->r.h1, ln->r.v1, ln->r.h2 + 1, ln->r.v2 + 2)) continue;
    gx_dtab_look(&dt, ln->row, ln->col, &fill, &bold);
    f = QDColor(fill, -1);
    onDark = wasDark; onBg = wasBg;
    if (f >= 0) TextFill(f, see, &ln->r);
    if (Shows(ln->r.h1 + 1, ln->r.v1, ln->r.h2 - 1, ln->r.v2 + 2)) {
      gx_u8 face = 0, look; Word fam = 0, f2; int pt = 0, p2, fg = 0, g2, bg = 15, b2;
      MoveTo(ln->x, ln->y);
      for (i = ln->start, n = 0, w = ln->x; i < ln->end && n < 127; i++) {        /* what fits in the cell */
        gx_u8 c = st->text[i]; char one[2]; const char *t = one;
        one[0] = (char)c; one[1] = 0;
        if (c == GM_FIELD) { if (!(t = gx_date_field(st, i))) continue; }
        else if (c < 32 || c == 127) continue;
        w += CellCharW(st, i, bold); if (w > ln->r.h2 - 1) break;
        CellLook(st, i, bold, &look, &f2, &p2, &g2, &b2);
        if (n && (look != face || f2 != fam || p2 != pt || g2 != fg || b2 != bg)) { UseFont(fam, pt); SRun(buf, n, face, fg, bg); n = 0; }
        face = look; fam = f2; pt = p2; fg = g2; bg = b2;
        while (*t && n < 127) buf[n++] = *t++;
      }
      if (n) { UseFont(fam, pt); SRun(buf, n, face, fg, bg); }
      UseFont(0, 0); SetTextFace(0);
    }
    plainCell = 0;
    SetSolidPenPat(wasDark ? 15 : 0);
    if (x->borders & GX_EDGE_TOP) { MoveTo(ln->r.h1, ln->r.v1); LineTo(ln->r.h2, ln->r.v1); }
    if (x->borders & GX_EDGE_BOTTOM) { MoveTo(ln->r.h1, ln->r.v2); LineTo(ln->r.h2, ln->r.v2); }
    if (x->borders & GX_EDGE_LEFT) { MoveTo(ln->r.h1, ln->r.v1); LineTo(ln->r.h1, ln->r.v2); }
    if (x->borders & GX_EDGE_RIGHT) { MoveTo(ln->r.h2, ln->r.v1); LineTo(ln->r.h2, ln->r.v2); }
    if ((dt.opts & GTO_TOTAL) && ln->row == dt.rows - 1) { MoveTo(ln->r.h1, ln->r.v1 + 1); LineTo(ln->r.h2, ln->r.v1 + 1); }
    SetSolidPenPat(0);
  }
  onBg = wasBg; onDark = wasDark;
}

/* ---- text boxes: the core lays out, gsxtext.h draws ------------------------------------------- */

static gx_layout lay;                   /* of the box last laid out */
static int haveLay = 0;
static int boxX, boxY;                  /* where its lines start */
static int boxW, colW, colN, wrapOff;   /* the text area: its width, one column, columns */
#define COL_GAP 8

static int Margin(const gx_box *b, gx_u8 id, int dflt, const Rect *r, int vertical) {
  gx_u32 n; const gx_u8 *v = gx_props_get(&b->p, id, &n);
  long u;
  if (!v || n < 2) return dflt;
  u = (long)(v[0] | (v[1] << 8));
  return vertical ? (int)(u * (page.v2 - page.v1) / (long)deck->sh) : (int)(u * (page.h2 - page.h1) / (long)deck->sw);
}
static int tallest;                         /* rows of the tallest line on the slide */
static int Ascent(const gx_line *ln) { int h = (int)(ln->height >> 3); return h + 1 - (h / 5 > 3 ? h / 5 : 3); }
static int LineCol(const gx_line *ln) { int c = (int)ln->page; return c < colN ? c : colN - 1; }
static int LineX(const gx_story *st, const gx_line *ln) {
  int x = ln->x / 8;
  if (wrapOff) { gx_u8 a = EffAt(st, ln->start)->align; x = a == GA_CENTER ? (boxW - (int)(ln->width / 8)) / 2 : a == GA_RIGHT ? boxW - (int)(ln->width / 8) : (int)(gx_line_tab_origin(&deck->c, st, ln) / 8); }
  return boxX + LineCol(ln) * (colW + COL_GAP) + x;
}
static int LineY(const gx_line *ln) { return boxY + (int)(ln->y >> 3); }
/* The rows a line's letters can touch, in a box whose text starts at row by. */
static void LineRows(const gx_line *ln, int by, int *v1, int *v2) {
  int y = by + (int)(ln->y >> 3), h = (int)(ln->height >> 3), base = y + Ascent(ln);
  *v1 = (y < base - 11 ? y : base - 11) - 1; *v2 = (y + h > base + 4 ? y + h : base + 4) + 2;
}
static int LineShows(const gx_story *st, const gx_line *ln) {
  int v1, v2, x;
  if (!part) return 1;
  LineRows(ln, boxY, &v1, &v2);
  if (!Shows(part->h1, v1, part->h2, v2)) return 0;
  x = LineX(st, ln);
  return Shows(x - (int)((long)GX_LIST_INDENT * viewPct / 800) - 4, v1, x + (int)(ln->width >> 3) + 8, v2);
}

/* The layout on hand is of the story laySt (NULL: of none that still holds) for these measures. That of the box being
 * edited is put by while others are laid out, so one draw, its marks and the next key need no second layout of it. */
static const gx_story *laySt = NULL; static Rect layR; static int layIn, layOut; static gx_u32 layLen;
static struct { gx_layout l; const gx_story *st; Rect r; gx_u32 len; int have, in, out, x, y, w, cw, n, nowrap, high; } kept;
static void SwapLay(void) {
  gx_layout l; const gx_story *st = laySt; Rect r; gx_u32 len = layLen; int t;
  l = lay; r = layR;
#define SWAP(a, b) t = a; a = b; b = t;
  lay = kept.l; kept.l = l; laySt = kept.st; kept.st = st; layR = kept.r; kept.r = r; layLen = kept.len; kept.len = len;
  SWAP(haveLay, kept.have) SWAP(layIn, kept.in) SWAP(layOut, kept.out) SWAP(boxX, kept.x) SWAP(boxY, kept.y) SWAP(boxW, kept.w)
  SWAP(colW, kept.cw) SWAP(colN, kept.n) SWAP(wrapOff, kept.nowrap) SWAP(textHigh, kept.high)
#undef SWAP
}
static void LayStale(void) { laySt = kept.st = NULL; wrapSt = NULL; }     /* something changed: lay out again */
static gx_story *EditStory(void);

static int LayBox(const gx_box *b, const gx_story *st, const Rect *r) {
  int ml, mr, mt, mb, avail, fit, valign, pct = viewPct, tries; long high; gx_u32 i;
  if (laySt != st && kept.st == st) SwapLay();
  if (laySt == st && layIn == viewPct && layR.h1 == r->h1 && layR.v1 == r->v1 && layR.h2 == r->h2 && layR.v2 == r->v2) { gx_layout_zoom = (gx_u16)(viewPct = layOut); return 1; }
  if (laySt && laySt == EditStory()) SwapLay();
  laySt = NULL;
  if (haveLay) { gx_layout_free(&lay); haveLay = 0; }
  ml = Margin(b, BX_ML, 4, r, 0); mr = Margin(b, BX_MR, 4, r, 0); mt = Margin(b, BX_MT, 1, r, 1); mb = Margin(b, BX_MB, 1, r, 1);
  wrapOff = gx_props_u8(&b->p, BX_NOWRAP, 0);
  colN = gx_props_u8(&b->p, BX_COLS, 1); if (colN < 1 || colN > 3 || wrapOff) colN = 1;
  fit = gx_props_u8(&b->p, BX_AUTOFIT, 0); valign = gx_props_u8(&b->p, BX_VALIGN, 0);
  boxW = (r->h2 - r->h1) - ml - mr; if (boxW < 16) boxW = 16;
  colW = (boxW - (colN - 1) * COL_GAP) / colN; if (colW < 16) colW = 16;
  boxX = r->h1 + ml; boxY = r->v1 + mt; avail = r->v2 - r->v1 - mt - mb;
  for (tries = 0; ; tries++) {
    int h = 0;
    gx_layout_zoom = (gx_u16)(b == &notesBox ? 100 : viewPct);
    if (gx_layout_story(&deck->c, NULL, st, (gx_u16)(wrapOff ? 16000 : colW * 8), (gx_u16)(colN > 1 && avail > 12 ? avail * 8 : 0), Measure, NULL, &lay) != 0) { viewPct = pct; return 0; }
    for (i = 0, high = 0; i < lay.nlines; i++) { long e = (long)(lay.lines[i].y + lay.lines[i].height) >> 3; if (e > high) high = e; if ((int)lay.lines[i].height > h) h = (int)lay.lines[i].height; }
    if ((h >>= 3) > tallest) tallest = h;
    if (fit != 1 || tries >= 5 || (high <= avail && (int)lay.npages <= colN) || viewPct <= 12) break;
    gx_layout_free(&lay); EffStale(); viewPct = viewPct * 85 / 100;       /* shrink text to fit */
  }
  textHigh = (int)high;
  haveLay = 1;
  if (valign && high < avail) boxY += valign == 1 ? (avail - (int)high) / 2 : avail - (int)high;
  if (fit != 1) viewPct = pct;                          /* a shrunk box keeps its scale for drawing */
  laySt = st; layR = *r; layLen = st->tlen; layIn = pct; layOut = viewPct;
  return 1;
}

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
static void EffStale(void) { effSt = lookSt = NULL; }

/* the hyperlink on the byte at off, or NULL */
static const gx_u8 *LinkAt(const gx_story *st, gx_u32 off, gx_u32 *n) {
  gx_u32 rs = 0, ri = gx_story_run_index(st, off, &rs);
  return gx_props_get(&st->runs[ri].props, GP_LINK, n);
}

/* the width of the tab at off, x pixels into its line's text; the stops count from the box margin */
static int TabW(const gx_story *st, const gx_line *ln, gx_u32 off, int x) {
  x += (int)(gx_line_tab_origin(&deck->c, st, ln) / 8);
  return (int)(gx_tab_advance(&deck->c, st, off, (gx_u32)(x < 0 ? 0 : x) * 8, Measure, NULL) / 8);
}

static int CharW(const gx_story *st, gx_u32 off) {
  gx_u8 c = st->text[off]; const gx_eff *e; gx_u16 size; int w;
  if (c == GM_FIELD) {
    const char *t = gx_date_field(st, off);
    if (!t) return 0;
    e = EffAt(st, off);
    for (w = 0; *t; t++) { c = (gx_u8)*t; size = e->size8; gx_glyph_caps(e->caps, &c, &size); w += PxWidth(e->font, size, e->face, c) + e->spacing / 8; }
    return w;
  }
  if (c < 32 || c == 127) return 0;
  e = EffAt(st, off); size = e->size8;
  gx_glyph_caps(e->caps, &c, &size);
  w = PxWidth(e->font, size, e->face, c) + e->spacing / 8;
  return w > 0 ? w : 0;
}
/* Goes from byte i of a line, *x pixels into it, towards end while the letters end at or before lim; returns the byte
 * it stops at, with *x its place. */
static gx_u32 Walk(const gx_story *st, const gx_line *ln, gx_u32 i, gx_u32 end, int *px, int lim) {
  int x = *px;
  while (i < end) {
    gx_u8 c = st->text[i]; const gx_eff *e; const gx_u8 *t; const unsigned char *w; int n, k, sp, stop = 0;
    e = c == 9 ? NULL : EffAt(st, i);
    if (!e || c == GM_FIELD || e->caps) {
      k = e ? CharW(st, i) : TabW(st, ln, i, x);
      if (x + k > lim) break;
      x += k; i++; continue;
    }
    PxWidth(e->font, e->size8, e->face, ' '); w = wcache[wlast];       /* the widths of the run */
    n = (int)((effTo < end ? effTo : end) - i); sp = e->spacing / 8; t = st->text + i; i += (gx_u32)n;
    for (; n; n--) {
      if ((c = *t++) < 32 || c == 127) { if (c == 9 || c == GM_FIELD) break; continue; }
      if ((k = w[c]) == 255) k = PxWidth(e->font, e->size8, e->face, c);
      if ((k += sp) <= 0) continue;
      if (x + k > lim) { stop = 1; break; }
      x += k;
    }
    i -= (gx_u32)n;
    if (stop) break;
  }
  *px = x;
  return i;
}

/* the letters waiting to be drawn, and their look */
static char runBuf[96]; static int runN, runPt, runFg, runBg, runSpace; static gx_u8 runFace; static Word runFam;
static void RunOut(void) {
  if (!runN) return;
  UseFont(runFam, runPt); SRun(runBuf, runN, runFace, runFg, runBg);
  runN = 0;
}
static void RunLook(Word fam, int pt, gx_u8 face, int fg, int bg, int space) {    /* of the letters added from now on */
  if (runN && (face != runFace || fam != runFam || pt != runPt || fg != runFg || bg != runBg || space != runSpace)) { RunOut(); Move(runSpace, 0); }
  runFam = fam; runPt = pt; runFace = face; runFg = fg; runBg = bg; runSpace = space;
}
static void RunAdd(gx_u8 c) {
  if (runN && (runSpace || runN >= 95)) { RunOut(); Move(runSpace, 0); }
  runBuf[runN++] = (char)c;
}

static void DrawLineText(const gx_story *st, const gx_line *ln) {
  gx_u32 i = ln->start, end = i + ln->len, n; int x0 = LineX(st, ln), x = 0;
  if (end > st->tlen) end = st->tlen;
  if (part && !hole) {                          /* only the letters that can reach the part, slanted ones included */
    i = Walk(st, ln, i, end, &x, part->h1 - x0 - 12);
    if (x0 + (int)(ln->width >> 3) > part->h2 + 12) { int to = x; n = Walk(st, ln, i, end, &to, part->h2 - x0 + 12); if (n < end) end = n + 1; }
  }
  MoveTo(x0 + x, LineY(ln) + Ascent(ln));
  while (i < end) {
    const gx_u8 *t = st->text + i; gx_u8 c = *t, face; const gx_eff *e; int fg, bg, k; Word fam;
    if (c == 9) {
      Point at;
      RunOut();
      GetPen(&at); Move(TabW(st, ln, i, at.h - x0), 0);
      i++; continue;
    }
    /* the look is worked out once for all the text up to where the run or the paragraph ends */
    e = EffAt(st, i); fam = FamOf(e->font); fg = QDColor(e->color, 0); bg = QDColor(e->back, 15); face = e->face;
    if (LinkAt(st, i, &n)) { face |= GF_UNDERLINE; if (!fg) fg = 7; }
    k = (int)((effTo < end ? effTo : end) - i);
    if (!e->caps) RunLook(fam, FacePt(e->size8, e->face), face, fg, bg, e->spacing / 8);
    for (; k; k--, i++) {
      char one[2]; const char *d = one;
      c = *t++;
      if (c >= 32 && c != 127 && !e->caps) {
        if (runSpace || runN >= 95) RunAdd(c); else runBuf[runN++] = (char)c;
        continue;
      }
      if (c == 9) break;
      one[0] = (char)c; one[1] = 0;
      if (c == GM_FIELD) { if (!(d = gx_date_field(st, i))) continue; }
      else if (c < 32 || c == 127) continue;
      for (; *d; d++) {
        gx_u16 size = e->size8;
        c = (gx_u8)*d; gx_glyph_caps(e->caps, &c, &size);
        if (e->caps) RunLook(fam, FacePt(size, e->face), face, fg, bg, e->spacing / 8);
        RunAdd(c);
      }
    }
  }
  RunOut();
  SetTextFace(0);
  UseFont(0, 0);
}

static void DrawBoxText(const gx_box *b, const gx_story *st, const Rect *r) {
  gx_u32 i; int pct = viewPct, wasBg = onBg, wasDark = onDark;
  if (b->kind == GB_TABLE) { DrawTable(b, st, r); return; }
  BoxFill(b, r);
  EffStale();
  if (!LayBox(b, st, r)) { onBg = wasBg; onDark = wasDark; plainCell = 0; return; }
  for (i = 0; i < lay.nlines; i++) {
    const gx_line *ln = &lay.lines[i];
    if (LineY(ln) > r->v2 + 12 && !gx_props_u8(&b->p, BX_AUTOFIT, 0)) continue;
    if (!LineShows(st, ln)) continue;
    DrawLineText(st, ln);
    if (ln->start == 0 || st->text[ln->start - 1] == GM_CR) {
      const gx_eff *e = EffAt(st, ln->start);
      if (e->list) {                       /* bullet or number in the room the list indent leaves */
        char m[12]; int n = 1;
        m[0] = (char)0xA5;
        if (e->list == GL_NUMBER) n = sprintf(m, "%lu.", (unsigned long)gx_story_list_number(&deck->c, st, ln->start));
        else if (e->level & 1) m[0] = '-';
        MoveTo(LineX(st, ln) - (int)((long)GX_LIST_INDENT * viewPct / 800) + 8, LineY(ln) + Ascent(ln));
        SText(m, n);
      }
    }
  }
  viewPct = pct; onBg = wasBg; onDark = wasDark; plainCell = 0;
}

/* the line style of the shape being drawn */
static int lineW, lineCap;
static Rect *arcRect;
static void Span(void *ctx, int y, int x0, int x1) { Rect r; (void)ctx; SetRect(&r, x0, y, x1, y + 1); PaintRect(&r); }
static void Piece(void *ctx, int x0, int y0, int x1, int y1) {
  (void)ctx;
  if (lineW <= 1) { MoveTo(x0, y0); LineTo(x1, y1); }
  else gx_thick_seg(x0, y0, x1, y1, lineW, lineCap, Span, NULL);
}
static int arcLen;                              /* the oval's way round, doubled */
static void ArcPiece(void *ctx, int x0, int y0, int x1, int y1) {
  int a = (int)((long)x0 * 360 / arcLen), z = (int)((long)x1 * 360 / arcLen);
  (void)ctx; (void)y0; (void)y1;
  FrameArc(arcRect, a, z > a ? z - a : 1);
}

static void ShapeEdge(const gx_box *b, Rect *r, int dash, int join) {
  if (b->kind == GB_ELLIPSE) {
    SetPenSize(lineW > 1 ? lineW * 2 : 1, lineW);
    if (!dash) FrameOval(r);
    else {
      arcLen = (int)(((long)(r->h2 - r->h1) / 4 + (r->v2 - r->v1) / 2) * 44 / 7);
      arcRect = r;
      if (arcLen > 0) gx_dash_seg(0, 0, arcLen, 0, lineW, dash, ArcPiece, NULL);
    }
    SetPenSize(1, 1);
  } else if (dash) {
    int i = lineW > 1 ? lineW : 0, x0 = r->h1 + i, y0 = r->v1 + i / 2, x1 = r->h2 - 1 - i, y1 = r->v2 - 1 - i / 2;
    gx_dash_seg(x0, y0, x1, y0, lineW, dash, Piece, NULL); gx_dash_seg(x1, y0, x1, y1, lineW, dash, Piece, NULL);
    gx_dash_seg(x1, y1, x0, y1, lineW, dash, Piece, NULL); gx_dash_seg(x0, y1, x0, y0, lineW, dash, Piece, NULL);
  } else if (lineW > 1) gx_thick_frame(r->h1, r->v1, r->h2, r->v2, lineW, join, Span, NULL);
  else FrameRect(r);
}

static void DrawShape(const gx_box *b, Rect *r) {
  int fill = QDColor(b->fill, -1), line = QDColor(b->line, -1), effect = gx_props_u8(&deck->p, DP_EFFECT, 0);
  int dash = gx_props_u8(&b->p, BX_DASH, 0), join = gx_props_u8(&b->p, BX_JOIN, 0), see = gx_props_u8(&b->p, BX_ALPHA, 0);
  lineW = gx_line_px(gx_box_linew(b, deck->sh), page.v2 - page.v1, deck->sh);       /* points to rows of this picture */
  lineCap = gx_props_u8(&b->p, BX_CAP, 0);
  if (effect == 1 && b->kind != GB_LINE && fill >= 0 && !see && b->role != GR_THEMEART) {          /* shadow */
    Rect s = *r; OffsetRect(&s, 4, 2); SetSolidPenPat(0); if (b->kind == GB_ELLIPSE) PaintOval(&s); else PaintRect(&s);
  }
  if (b->kind != GB_LINE && fill >= 0) {
    PenColor(fill);
    if (see >= 1 && see <= 3) SetPenMask((Pointer)seeMask[see - 1]);
    if (b->kind == GB_ELLIPSE) PaintOval(r);
    else if (line >= 0 && lineW > 1 && join && !dash) gx_thick_frame(r->h1, r->v1, r->h2, r->v2, lineW, join | GLJ_SOLID, Span, NULL);   /* no fill outside a cut or round corner */
    else PaintRect(r);
    SetPenMask((Pointer)solidMask);
  }
  if (line >= 0) {
    PenColor(line);
    if (effect == 2 && b->role != GR_THEMEART && lineW == 1 && !dash) SetPenSize(3, 2);
    if (b->kind == GB_LINE) {
      if (dash) gx_dash_seg(r->h1, r->v1, r->h2, r->v2, lineW, dash, Piece, NULL);
      else if (lineW > 1) Piece(NULL, r->h1, r->v1, r->h2, r->v2);
      else { MoveTo(r->h1, r->v1); LineTo(r->h2, r->v2); }
    } else if (effect == 2 && lineW == 1 && !dash) { if (b->kind == GB_ELLIPSE) FrameOval(r); else FrameRect(r); }
    else ShapeEdge(b, r, dash, join);
  }
  SetPenSize(1, 1);
  SetSolidPenPat(0);
}

static void DrawBoxAt(const gx_box *b, const Rect *dst, int mini) {
  Rect r; gx_story *st;
  BoxRect(b, dst, &r);
  if (part) {                                 /* text may run on below its box, by a line or without end */
    int more = GX_BOX_HAS_STORY(b->kind) ? 4 : 10 + 2 * gx_line_px(gx_box_linew(b, deck->sh), page.v2 - page.v1, deck->sh);
    int down = more == 4 ? (b->kind == GB_TABLE || gx_props_u8(&b->p, BX_AUTOFIT, 0) ? 1000 : 18 + tallest) : more, wide = gx_props_u8(&b->p, BX_NOWRAP, 0) ? 1000 : more;
    if (!Shows((r.h1 < r.h2 ? r.h1 : r.h2) - wide, (r.v1 < r.v2 ? r.v1 : r.v2) - more, (r.h1 < r.h2 ? r.h2 : r.h1) + wide, (r.v1 < r.v2 ? r.v2 : r.v1) + down)) return;
  }
  if (!GX_BOX_HAS_STORY(b->kind)) { if (b->kind != GB_IMAGE) DrawShape(b, &r); return; }
  if (!(st = gx_deck_box_story(deck, b))) return;
  if (!mini) { DrawBoxText(b, st, &r); return; }
  if (b->kind == GB_TABLE) { SetSolidPenPat(onDark ? 15 : 0); FrameRect(&r); MoveTo(r.h1, (r.v1 + r.v2) / 2); LineTo(r.h2 - 1, (r.v1 + r.v2) / 2); MoveTo((r.h1 + r.h2) / 2, r.v1); LineTo((r.h1 + r.h2) / 2, r.v2 - 1); SetSolidPenPat(0); return; }
  { int wasBg = onBg, wasDark = onDark;
  BoxFill(b, &r);
  if (b->role == GR_TITLE) {                  /* a thumbnail: the title in the system font, the rest as rules */
    static char t[40]; int n = 0, w = 0; gx_u32 i;
    UseFont(0, 0);
    for (i = 0; i < st->tlen && n < 39 && st->text[i] != GM_CR; i++) {
      const char *d = st->text[i] == GM_FIELD ? gx_date_field(st, i) : NULL; char one[2];
      one[0] = st->text[i] >= 32 ? (char)st->text[i] : 0; one[1] = 0;
      for (d = d ? d : one; *d && n < 39; d++) { w += CharWidth((int)(unsigned char)*d); if (w > r.h2 - r.h1 - 2) break; t[n++] = *d; }
    }
    if (n) { MoveTo(r.h1 + 1, r.v1 + 8); SText(t, n); }
  } else {
    int y = r.v1 + 3, n = 0; gx_u32 i;
    SetSolidPenPat(onDark ? 15 : 0);
    for (i = 0; i < st->tlen && y < r.v2; i++) {
      if (st->text[i] == GM_CR) { if (n) { MoveTo(r.h1 + 2, y); LineTo(r.h1 + 2 + (n > 30 ? 30 : n) * (r.h2 - r.h1 - 4) / 30, y); y += 3; } n = 0; }
      else n++;
    }
    SetSolidPenPat(0);
  }
  onBg = wasBg; onDark = wasDark; plainCell = 0; }
}

/* The master's and layout's own objects under the slide, then the footer and the number. */
static void DrawMaster(gx_u32 idx, const Rect *dst, int mini) {
  gx_u32 k; const gx_master *m = &deck->masters[0]; const gx_slide *s = &deck->slides[idx];
  const gx_layout_def *l = gx_deck_find_layout(deck, s->layout_oid);
  int hide = gx_props_u8(&s->p, SL_HIDEBG, 0);
  if (mview.open) {                                   /* a layout page shows the master's art underneath */
    if (idx >= 1 && idx + 2 < deck->nslides) for (k = 0; k < deck->slides[0].nboxes; k++) if (deck->slides[0].boxes[k].role == GR_THEMEART || !deck->slides[0].boxes[k].role) DrawBoxAt(&deck->slides[0].boxes[k], dst, mini);
    return;
  }
  for (k = 0; k < m->nboxes; k++) if (!hide && m->boxes[k].role != GR_FOOTER && m->boxes[k].role != GR_NUMBER && m->boxes[k].role != GR_DATE) DrawBoxAt(&m->boxes[k], dst, mini);
  if (l && !hide) for (k = 0; k < l->nboxes; k++) DrawBoxAt(&l->boxes[k], dst, mini);
  if (mini) return;
  for (k = 0; k < m->nboxes; k++) {
    const gx_box *b = &m->boxes[k]; gx_story *st = gx_deck_box_story(deck, b); Rect r; char num[8]; int n, y;
    if (!st || (b->role != GR_FOOTER && b->role != GR_NUMBER && b->role != GR_DATE)) continue;
    BoxRect(b, dst, &r);
    y = r.v1 + 8 < dst->v2 - 2 ? r.v1 + 8 : dst->v2 - 2;
    if (!Shows(r.h1 - 2, y - 11, 1000, y + 5)) continue;
    UseFont(0, 0);
    if (b->role == GR_NUMBER) { n = sprintf(num, "%lu", (unsigned long)(idx + 1)); MoveTo(r.h1, y); SText(num, n); }
    else if (b->role == GR_DATE && gx_date_field(st, 0)) { MoveTo(r.h1, y); SText(gx_date_field(st, 0), (int)strlen(gx_date_field(st, 0))); }
    else DrawBytes(st->text, 0, st->tlen, r.h1 + 4, y);
  }
}

/* The handout master page: where the slides go, at the chosen number to a page. */
static void DrawHandoutSlots(const Rect *dst) {
  int per = gx_props_u8(&deck->p, DP_PERPAGE, 6), cols = per >= 4 ? (per == 9 ? 3 : 2) : 1, rows = (per + cols - 1) / cols, i;
  int w = (dst->h2 - dst->h1 - 20) / cols, h = (dst->v2 - dst->v1 - 30) / rows;
  for (i = 0; i < per; i++) {
    Rect r; char t[8]; int n;
    SetRect(&r, dst->h1 + 10 + (i % cols) * w + 3, dst->v1 + 16 + (i / cols) * h + 1, dst->h1 + 10 + (i % cols) * w + w - 3, dst->v1 + 16 + (i / cols) * h + h - 1);
    FrameRect(&r);
    n = sprintf(t, "%d", i + 1); MoveTo(r.h1 + 4, r.v1 + 9); DrawText((Pointer)t, n);
  }
}

/* Draws slide idx into dst (the port's clip decides what shows), shifted by (dx, dy). */
static void DrawSlideAt(gx_u32 idx, const Rect *dstIn, int dx, int dy, int mini) {
  Rect dst, oldPage; const gx_slide *s; gx_u32 k;
  dst = *dstIn; dst.h1 += dx; dst.h2 += dx; dst.v1 += dy; dst.v2 += dy;
  if (!deck || idx >= deck->nslides) return;
  s = &deck->slides[idx];
  oldPage = page; page = dst;
  viewPct = ZoomFor(&dst);
  curFont = -1; UseFont(0, 0);
  PaintBackground(mview.open ? NULL : s, &dst);
  DrawMaster(idx, &dst, mini);
  if (mview.open && idx + 1 == deck->nslides) DrawHandoutSlots(&dst);
  for (k = 0; k < s->nboxes; k++) {
    const gx_box *b = &s->boxes[k];
    DrawBoxAt(b, &dst, mini);
    if (mview.open && b->role == GR_IMAGE) { Rect r; BoxRect(b, &dst, &r); MoveTo(r.h1 + 4, r.v1 + 9); UseFont(0, 0); SText(idx + 2 == deck->nslides ? "Slide image" : "Picture", idx + 2 == deck->nslides ? 11 : 7); }
    viewPct = ZoomFor(&dst);
  }
  UseFont(0, 0);
  onBg = 0; onDark = 0;
  page = oldPage;
}
static void DrawSlide(gx_u32 idx, const Rect *dst, int dx, int dy) { DrawSlideAt(idx, dst, dx, dy, 0); }

/* ---- transitions ------------------------------------------------------------------------------ */

static void ClipTo(int h1, int v1, int h2, int v2) { Rect c; c.h1 = h1; c.v1 = v1; c.h2 = h2; c.v2 = v2; ClipRect(&c); }

static void Wait(int ticks) { LongWord from = GetTick(); while (GetTick() - from < (LongWord)ticks) ; }

/* A slide is put into a spare screen-sized picture once (same coordinates as the port, so the same dithers), then
 * copied piece by piece: drawing it anew for every step took seconds a step. A NULL picture (no memory) is drawn. */
static LocInfo off;                             /* the show window's mapping, pointed at a picture */
static Handle Spare(void) {
  Handle h = NewHandle(0x8000L, userid(), 0xC014, NULL);   /* locked, fixed, page aligned, in one bank */
  return toolerror() ? NULL : h;
}
static Handle Render(gx_u32 i, const Rect *full) {
  Handle h = Spare(); LocInfo screen;
  if (!h) return NULL;
  GetPortLoc(&screen);
  off = screen; off.ptrToPixImage = (Pointer)*h;
  SetPortLoc(&off);
  ClipRect((Rect *)full);
  DrawSlide(i, full, 0, 0);
  SetPortLoc(&screen);
  return h;
}
static Handle Grab(void) {                      /* the picture on the screen now: the outgoing slide */
  Handle h = Spare();
  if (!h) return NULL;
  GetPortLoc(&off);
  HideCursor();                                 /* links keep the pointer up: leave it out of the copy */
  memcpy(*h, off.ptrToPixImage, 32000);
  ShowCursor();
  return h;
}
static void Put(Handle h, gx_u32 i, const Rect *full, int dx, int dy) {   /* slide i, within the clip */
  if (!h) { DrawSlide(i, full, dx, dy); return; }
  off.ptrToPixImage = (Pointer)*h;
  PPToPort(&off, (Rect *)full, full->h1 + dx, full->v1 + dy, modeCopy);
}

/* The next slide of the show, drawn while the one before it is up; NULL: none (there was no memory for aheadOf). */
static Handle ahead = NULL; static gx_u32 aheadOf;
static void DropAhead(void) { if (ahead) DisposeHandle(ahead); ahead = NULL; aheadOf = (gx_u32)-1; }

/* Movement (dir: left, right, up, down) of the incoming picture; the strip is the part of the screen it has reached. */
static void Transition(gx_u32 from, gx_u32 to, const Rect *at, int kind, int dir, int ms) {
  Rect full = *at, strip, rest; int i, W, H, steps, pause; Handle in, out = NULL;
  W = full.h2 - full.h1; H = full.v2 - full.v1;
  if (!ms) ms = 500;
  if (ahead && aheadOf == to) { in = ahead; ahead = NULL; }
  else { DropAhead(); in = Render(to, &full); }        /* before anything changes on screen */
  if (kind == GT_PUSH || kind == GT_UNCOVER) out = Grab();
  ClipRect(&full);
  if ((kind == GT_CUT || kind == GT_FADE) && dir == 1) { SetSolidPenPat(0); PaintRect(&full); Wait((int)((long)ms * 30 / 1000)); }
  if (kind == GT_NONE || kind == GT_CUT) steps = 0;                       /* straight to the last picture */
  else {
    steps = ms / 60; if (steps < 2) steps = 2; if (steps > 24) steps = 24; }
  pause = steps ? (int)((long)ms * 60 / 1000 / steps) : 0;
  for (i = 1; i <= steps; i++) {
    LongWord began = GetTick();
    int f = (int)((long)W * i / steps), g = (int)((long)H * i / steps);
    if (dir < 2 && i < steps) f &= ~3;     /* 640 mode: a pixel's colour depends on x mod 4, so every copy moves by a multiple of 4 */
    int mx = dir == 0 ? -f : dir == 1 ? f : 0, my = dir == 2 ? -g : dir == 3 ? g : 0;       /* distance moved */
    int ix = dir == 0 ? (W & ~3) - f : dir == 1 ? f - (W & ~3) : 0, iy = dir == 2 ? H - g : dir == 3 ? g - H : 0;   /* incoming offset */
    strip = full; rest = full;
    if (dir == 0) { strip.h1 = full.h2 - f; rest.h2 = strip.h1; }
    else if (dir == 1) { strip.h2 = full.h1 + f; rest.h1 = strip.h2; }
    else if (dir == 2) { strip.v1 = full.v2 - g; rest.v2 = strip.v1; }
    else { strip.v2 = full.v1 + g; rest.v1 = strip.v2; }
    switch (kind) {
      case GT_WIPE:
        ClipRect(&strip); Put(in, to, &full, 0, 0); break;
      case GT_PUSH:
        ClipRect(&rest); Put(out, from, &full, mx, my); ClipRect(&strip); Put(in, to, &full, ix, iy); break;
      case GT_COVER:
        ClipRect(&strip); Put(in, to, &full, ix, iy); break;
      case GT_UNCOVER:
        ClipRect(&rest); Put(out, from, &full, mx, my); ClipRect(&strip); Put(in, to, &full, 0, 0); break;
      case GT_SPLIT:                /* dir: vertical out, vertical in, horizontal out, horizontal in */
        if (!(dir & 1)) {
          if (dir >= 2) ClipTo(full.h1, full.v1 + (H - g) / 2, full.h2, full.v1 + (H + g) / 2);
          else ClipTo(full.h1 + (W - f) / 2, full.v1, full.h1 + (W + f) / 2, full.v2);
          Put(in, to, &full, 0, 0);
        } else if (dir >= 2) {
          ClipTo(full.h1, full.v1, full.h2, full.v1 + g / 2); Put(in, to, &full, 0, 0);
          ClipTo(full.h1, full.v2 - g / 2, full.h2, full.v2); Put(in, to, &full, 0, 0);
        } else {
          ClipTo(full.h1, full.v1, full.h1 + f / 2, full.v2); Put(in, to, &full, 0, 0);
          ClipTo(full.h2 - f / 2, full.v1, full.h2, full.v2); Put(in, to, &full, 0, 0);
        }
        break;
      case GT_BLINDS: case GT_FADE: default: {
        int band, bh = H / 8 + 1, bw = W / 8 + 1;
        for (band = 0; band < 8; band++) {      /* growing strips from each band's edge (fade is the same, finer) */
          if (kind == GT_BLINDS && dir == 1) { int hl = full.h1 + band * bw; ClipTo(hl, full.v1, hl + (int)((long)bw * i / steps) + 1, full.v2); }
          else { int vt = full.v1 + band * bh; ClipTo(full.h1, vt, full.h2, vt + (int)((long)bh * i / steps) + 1); }
          Put(in, to, &full, 0, 0);
        }
        break; }
    }
    while (GetTick() - began < (LongWord)pause) ;
  }
  ClipRect(&full);
  Put(in, to, &full, 0, 0);
  if (in) DisposeHandle(in);
  if (out) DisposeHandle(out);
}

/* ---- the show ---------------------------------------------------------------------------------- */

static LongWord shownAt;                /* when the slide on screen came up */

/* where a slide of this shape goes in a space of this shape: 4:3 fills it */
static void Fit(const Rect *space, Rect *at) {
  int w = space->h2 - space->h1, h = space->v2 - space->v1;
  long want = (long)w * ((long)deck->sw * 3 / 64) / ((long)deck->sh * 4 / 64);
  *at = *space;
  if (want < w) { at->h1 += (int)((w - want) / 2); at->h2 = at->h1 + (int)want; }
  else if (want > w) { int nh = (int)((long)h * w / want); at->v1 += (h - nh) / 2; at->v2 = at->v1 + nh; }
}
static void ShowRect(Rect *at) { Rect port; GetPortRect(&port); Fit(&port, at); }

static void ShowDraw(void) {
  Rect r, at;
  if (!showWindow) return;
  GetPortRect(&r);
  ClipRect(&r);
  ShowRect(&at);
  if (at.h1 != r.h1 || at.v1 != r.v1) { SetSolidPenPat(0); PaintRect(&r); }
  DrawSlide(cur, &at, 0, 0);
}

static void RedrawWindow(void);
static int AskText(const char *prompt, char *buf);
static void ShowDeck(void);

static int Hidden(gx_u32 i) { return gx_props_u8(&deck->slides[i].p, SL_HIDDEN, 0); }
/* the next slide to show from i, going by d; i when there is none */
static gx_u32 Step(gx_u32 i, int d) {
  long k;
  for (k = (long)i + d; k >= 0 && k < (long)deck->nslides; k += d) if (!Hidden((gx_u32)k)) return (gx_u32)k;
  return i;
}

static void StartShow(gx_u32 first) {
  static ParamList wp;
  if (!deck || first >= deck->nslides || showWindow) return;
  editBox = -1; selBox = -1; drawTable = 0; cur = first;
  SetNow();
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
  { int i, linked = 0; gx_u32 k; for (k = 0; k < deck->nslides; k++) { for (i = 0; i < (int)deck->slides[k].nboxes; i++) { gx_u32 n; gx_story *st = gx_deck_box_story(deck, &deck->slides[k].boxes[i]); gx_u32 r; if (gx_props_get(&deck->slides[k].boxes[i].p, BX_LINK, &n)) linked = 1; if (st) for (r = 0; r < st->nruns; r++) if (gx_props_get(&st->runs[r].props, GP_LINK, &n)) linked = 1; } }
    if (linked) ShowCursor(); }          /* links are clicked: keep the pointer */
  shownAt = GetTick();
}

static void EndShow(void) {
  DropAhead();
  if (showWindow) { CloseWindow(showWindow); showWindow = NULL; InitCursor(); RedrawWindow(); }
}

static void GoTo(gx_u32 to) {
  gx_u32 from = cur; Rect at; const gx_trans *t;
  if (!showWindow || !deck || to >= deck->nslides || to == from) return;
  StartDrawing(showWindow);
  ShowRect(&at);
  t = &deck->slides[to].tran;
  Transition(from, to, &at, t->kind, t->dir, t->duration_ms);
  cur = to;
  shownAt = GetTick();
}

/* a slide that advances by itself */
static void ShowTick(void) {
  const gx_trans *t;
  if (!showWindow || !deck) return;
  t = &deck->slides[cur].tran;
  if (!t->advance || GetTick() - shownAt < (LongWord)((long)t->delay_ms * 60 / 1000)) return;
  if (Step(cur, 1) == cur) { shownAt = GetTick(); return; }
  GoTo(Step(cur, 1));
}

/* Called when no key or click waits. Only with plenty of memory left: a picture is 32 KB, some transitions need another. */
static void ShowAhead(void) {
  gx_u32 to; Rect at;
  if (!showWindow || !deck || (to = Step(cur, 1)) == cur || aheadOf == to || FreeMem() < 0x30000L) return;
  DropAhead();
  StartDrawing(showWindow);
  ShowRect(&at);
  ahead = Render(to, &at); aheadOf = to;
}

static void ShowKey(int c) {
  switch (c) {
    case ' ': case 0x0D: case 0x15: case 0x0A: GoTo(Step(cur, 1)); break;
    case 0x08: case 0x0B: case 0x7F: GoTo(Step(cur, -1)); break;
    case 0x1B: case 'q': case 'Q': EndShow(); break;
    default: break;
  }
}

static int Ask(const char *msg, const char *yes, const char *other);

static void Follow(const gx_u8 *v, gx_u32 n) {
  static char url[64]; gx_u32 i;
  if (!n) return;
  switch (v[0]) {
    case GLK_SLIDE: if (n >= 5) { gx_u32 oid = (gx_u32)v[1] | ((gx_u32)v[2] << 8) | ((gx_u32)v[3] << 16) | ((gx_u32)v[4] << 24); for (i = 0; i < deck->nslides; i++) if (deck->slides[i].oid == oid) GoTo(i); } break;
    case GLK_NEXT: GoTo(Step(cur, 1)); break;
    case GLK_PREV: GoTo(Step(cur, -1)); break;
    case GLK_FIRST: for (i = 0; i + 1 < deck->nslides && Hidden(i); i++) ; GoTo(i); break;
    case GLK_LAST: for (i = deck->nslides - 1; i > 0 && Hidden(i); i--) ; GoTo(i); break;
    case GLK_END: EndShow(); break;
    case GLK_URL:                      /* there is no browser: the address is shown */
      i = n - 1 < sizeof url - 1 ? n - 1 : sizeof url - 1;
      memcpy(url, v + 1, (size_t)i); url[i] = 0;
      InitCursor(); Ask(url, "OK", NULL);
      StartDrawing(showWindow); ShowDraw();
      break;
    default: break;
  }
}

static gx_u32 OffsetAt(const gx_story *st, int h, int v);

/* a click in the show: a link under it, else the next slide (unless the slide ignores clicks) */
static void ShowClick(void) {
  Point p; Rect at; const gx_slide *s; int k;
  if (!showWindow || !deck) return;
  StartDrawing(showWindow);
  p = lastEvent.where; GlobalToLocal(&p);
  ShowRect(&at);
  s = &deck->slides[cur];
  for (k = (int)s->nboxes - 1; k >= 0; k--) {
    const gx_box *b = &s->boxes[k]; Rect r; gx_u32 n; const gx_u8 *v; gx_story *st;
    BoxRect(b, &at, &r);
    if (!PtInRect(&p, &r)) continue;
    if ((v = gx_props_get(&b->p, BX_LINK, &n)) != NULL) { Follow(v, n); return; }
    if (b->kind == GB_TEXT && (st = gx_deck_box_story(deck, b)) != NULL) {
      gx_u32 off; int pct = viewPct;
      page = at; viewPct = ZoomFor(&at); curFont = -1; UseFont(0, 0); EffStale();
      if (LayBox(b, st, &r)) {
        off = OffsetAt(st, p.h, p.v);
        viewPct = pct; page = stage;
        if (off < st->tlen && (v = LinkAt(st, off, &n)) != NULL) { Follow(v, n); return; }
      }
      viewPct = pct; page = stage;
    }
  }
  if (!gx_props_u8(&s->p, SL_NOCLICK, 0)) GoTo(Step(cur, 1));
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
  if (mview.open) {
    const char *name = i == 0 ? "Slide Master" : i + 2 == deck->nslides ? "Notes Master" : i + 1 == deck->nslides ? "Handout Master" : gx_deck_layout_name(deck, i - 1);
    n = sprintf(row, "%s%.22s", i >= 1 && i + 2 < deck->nslides ? "  " : "", name);
  } else {
    SlideTitle(&deck->slides[i], t, 19);
    n = sprintf(row, "%2lu %s", (unsigned long)(i + 1), t);
  }
  b.v1 = y; b.v2 = y + LIST_ROW; b.h1 = 0; b.h2 = LIST_W - 2;
  EraseRect(&b);
  MoveTo(6, y + 9); DrawText((Pointer)row, n);
  if (!mview.open && gx_props_u8(&deck->slides[i].p, SL_HIDDEN, 0)) { MoveTo(4, y + 6); LineTo(22, y + 6); }
  if (i == cur) InvertRect(&b);
}

static gx_u32 SelLo(void) { return anchor < caret ? anchor : caret; }
static gx_u32 SelHi(void) { return anchor < caret ? caret : anchor; }
static gx_u32 CaretMax(const gx_story *st) { return st->tlen ? st->tlen - 1 : 0; }

static int LineIn(const gx_layout *l, gx_u32 off) {
  gx_u32 i;
  for (i = 0; i < l->nlines; i++) if (off >= l->lines[i].start && off < l->lines[i].start + l->lines[i].len) return (int)i;
  return (int)l->nlines - 1;
}
static int LineOf(gx_u32 off) { return LineIn(&lay, off); }
static int XAt(const gx_story *st, const gx_line *ln, gx_u32 off) {
  int x = 0; gx_u32 end = ln->start + ln->len;
  Walk(st, ln, ln->start, off < end ? off : end, &x, 32000);
  return LineX(st, ln) + x;
}
static gx_u32 OffsetAt(const gx_story *st, int h, int v) {
  gx_u32 i; int k, x = 0, col, hit = -1; const gx_line *ln;
  if (!haveLay || !lay.nlines) return 0;
  col = (h - boxX) / (colW + COL_GAP); col = col < 0 ? 0 : col >= colN ? colN - 1 : col;
  for (k = 0; k < (int)lay.nlines; k++) {
    if (LineCol(&lay.lines[k]) > col && hit >= 0) break;
    hit = k;
    if (LineCol(&lay.lines[k]) >= col && v < LineY(&lay.lines[k]) + (int)(lay.lines[k].height / 8) + 1) break;
  }
  ln = &lay.lines[hit < 0 ? 0 : hit]; h -= LineX(st, ln);
  for (i = ln->start; i < ln->start + ln->len; i++) {
    int w;
    if (st->text[i] == GM_CR || st->text[i] == 0x0B) break;
    w = st->text[i] == 9 ? TabW(st, ln, i, x) : CharW(st, i);
    if (h < x + w / 2) return i;
    x += w;
  }
  if (i > ln->start && i == ln->start + ln->len && st->text[i - 1] == ' ') i--;     /* end of a wrapped line */
  return i;
}

/* the line of a table (cell) the offset is in */
static int CellOf(gx_u32 off) {
  int k;
  for (k = nlines - 1; k > 0; k--) if (off >= lines[k].start) break;
  return k;
}

static int noMarks = 0;                    /* draw the edited box without its caret or selection */
/* What the marks on the screen are: of which box, from where to where, and the caret's place if there is one. */
static int shownBox = -1, shownDirty = 0; static gx_u32 shownA, shownC; static Rect caretAt;
static gx_u32 sameHead, sameTail;           /* bytes at the front and back of the edited text that are as they were drawn */
static void Shown(void) { shownBox = editBox; shownA = anchor; shownC = caret; sameHead = sameTail = (gx_u32)-1; }

static int InBlock(int k, int a, int z) {   /* is cell k in the block between the cells a and z; one cell is none */
  int r0 = lines[a].row, r1 = lines[z].row, c0 = lines[a].col, c1 = lines[z].col, t;
  if (a == z) return 0;
  if (r0 > r1) { t = r0; r0 = r1; r1 = t; }
  if (c0 > c1) { t = c0; c0 = c1; c1 = t; }
  return lines[k].row >= r0 && lines[k].row <= r1 && lines[k].col >= c0 && lines[k].col <= c1;
}
/* Turns the highlight from (a0, z0) into that of (a, z), over the box last laid out; equal ends highlight nothing. */
static void Highlight(const gx_box *b, const gx_story *st, gx_u32 a0, gx_u32 z0, gx_u32 a, gx_u32 z) {
  gx_u32 i, t; Rect r; int k;
  if (b->kind == GB_TABLE) {
    int from = CellOf(a0), to = CellOf(z0), from2 = CellOf(a), to2 = CellOf(z);
    for (k = 0; k < nlines; k++) if (!lines[k].covered && InBlock(k, from, to) != InBlock(k, from2, to2)) { r = lines[k].r; InsetRect(&r, 1, 1); InvertRect(&r); }
    return;
  }
  if (a0 == z0) a0 = z0 = a; else if (a == z) a = z = a0;
  if (a0 > z0) { t = a0; a0 = z0; z0 = t; }
  if (a > z) { t = a; a = z; z = t; }
  if (!haveLay) return;
  for (k = 0; k < 2; k++) {                 /* the bytes between the two starts, then between the two ends */
    gx_u32 lo = k ? z0 : a0, hi = k ? z : a;
    if (lo > hi) { t = lo; lo = hi; hi = t; }
    if (lo == hi) continue;
    for (i = 0; i < lay.nlines; i++) {
      const gx_line *ln = &lay.lines[i]; gx_u32 s0 = lo > ln->start ? lo : ln->start, e0 = ln->start + ln->len;
      if (e0 > hi) e0 = hi;
      if (s0 >= e0) continue;
      r.v1 = LineY(ln); r.v2 = r.v1 + (int)(ln->height >> 3) + 1;
      if (!Shows(-1000, r.v1, 1000, r.v2)) continue;
      r.h1 = XAt(st, ln, s0); r.h2 = XAt(st, ln, e0);
      if (r.h2 > r.h1) InvertRect(&r);
    }
  }
}
static int HasCaret(const gx_box *b, gx_u32 a, gx_u32 z) { return b->kind == GB_TABLE ? CellOf(a) == CellOf(z) : a == z; }

/* the caret, or the selection, over the box just drawn (the layout is its) */
static void DrawCaret(const gx_box *b, const gx_story *st) {
  int k, x, y;
  if (b->kind == GB_TABLE ? !nlines : !haveLay || !lay.nlines) return;
  if (!HasCaret(b, anchor, caret)) { Highlight(b, st, 0, 0, anchor, caret); return; }
  if (b->kind == GB_TABLE) {
    k = CellOf(caret); x = lines[k].x + CellSpan(st, lines[k].start, caret, lines[k].bold); y = lines[k].y;
    SetRect(&caretAt, x, y - 8 - tall[lines[k].row], x + 1, y + 2);
  } else {
    const gx_line *ln = &lay.lines[LineOf(caret)];
    x = XAt(st, ln, caret); y = LineY(ln);
    SetRect(&caretAt, x, y, x + 1, y + (int)(ln->height >> 3) + 1);
  }
  MoveTo(x, caretAt.v1); LineTo(x, caretAt.v2 - 1);
}

#define HANDLE_W 8
#define HANDLE_H 5

static gx_box *SelBox(void) {
  if (selBox < 0 || !deck || cur >= deck->nslides || (gx_u32)selBox >= deck->slides[cur].nboxes) return NULL;
  return &deck->slides[cur].boxes[selBox];
}

/* Makes the layout of the edited box the one on hand, and its measures; NULL if there is none. */
static gx_story *EditLay(gx_box *b, Rect *r) {
  gx_story *st = b ? gx_deck_box_story(deck, b) : NULL;
  if (!b) return NULL;
  page = stage;
  BoxRect(b, &stage, r);
  viewPct = b == &notesBox ? 100 : ZoomFor(&stage); curFont = -1; UseFont(0, 0);
  if (!st) return NULL;
  if (b->kind == GB_TABLE) { TableLay(b, st, r); return st; }
  return LayBox(b, st, r) ? st : NULL;
}
static void CaretPen(const gx_box *b) {
  if (b == &notesBox) return;
  if (Dark()) SetSolidPenPat(15);                            /* black marks would not show */
  if (b->kind == GB_TEXT && b->fill != GX_NOCOLOR && gx_props_u8(&b->p, BX_ALPHA, 0) < 2) SetSolidPenPat(DarkIndex(QDColor(b->fill, 15)) ? 15 : 0);
}
/* the frame of the box being edited, then its caret */
static void DrawEditMarks(void) {
  gx_box *b = EditBox(); gx_story *st; Rect r;
  if (!b) return;
  st = EditLay(b, &r);
  if (Dark() && b != &notesBox) SetSolidPenPat(15);
  if (b != &notesBox) { FrameRect(&r); InsetRect(&r, -2, -1); FrameRect(&r); }
  if (st && !noMarks) { CaretPen(b); DrawCaret(b, st); }
  SetSolidPenPat(0);
}

/* The slide with the edit frames: every text box is outlined so an empty one can be clicked. Only the part p of it is
 * redrawn, but not what is inside keep; NULL: all. */
static void DrawPart(const Rect *p, const Rect *keep) {
  Rect r, port; gx_u32 k; const gx_slide *s;
  if (!deck || cur >= deck->nslides) return;
  GetPortRect(&port);
  page = stage;
  part = p; hole = keep;
  if (!Shows(stage.h1, stage.v1, stage.h2, stage.v2)) goto notes;
  ClipPart(&stage);
  DrawSlide(cur, &stage, 0, 0);
  s = &deck->slides[cur];
  SetPenMask((Pointer)grayMask);
  if (Dark()) SetSolidPenPat(15);
  for (k = 0; k < s->nboxes; k++) {
    const gx_box *b = &s->boxes[k];
    if ((int)k == editBox) continue;
    if (GX_BOX_HAS_STORY(b->kind) || (b->fill == GX_NOCOLOR && b->line == GX_NOCOLOR)) { BoxRect(b, &stage, &r); if (Shows(r.h1, r.v1, r.h2, r.v2)) FrameRect(&r); }
  }
  SetPenMask((Pointer)solidMask);
  SetSolidPenPat(0);
  if (SelBox()) {
    Rect h; gx_u32 m[2];
    Picked(m);
    for (k = 0; k < s->nboxes; k++) if ((int)k != selBox && (m[k >> 5] & ((gx_u32)1 << (k & 31)))) {
      BoxRect(&s->boxes[k], &stage, &r);
      if (Dark()) SetSolidPenPat(15);
      SetPenSize(3, 2); FrameRect(&r); SetPenSize(1, 1); SetSolidPenPat(0);
    }
    BoxRect(SelBox(), &stage, &r);
    if (Dark()) SetSolidPenPat(15);
    FrameRect(&r);
    h.h2 = r.h2 + 2; h.h1 = h.h2 - HANDLE_W; h.v2 = r.v2 + 1; h.v1 = h.v2 - HANDLE_H; PaintRect(&h);
    SetSolidPenPat(0);
  }
  if (editBox != BOX_NOTES) DrawEditMarks();
  FrameRect(&stage);
notes:
  if (notesPage && Shows(notesRect.h1, notesRect.v1, notesRect.h2, notesRect.v2)) {
    gx_story *st = gx_deck_notes(deck, &deck->slides[cur], 0);
    ClipPart(&notesRect);
    EraseRect(&notesRect);
    FrameRect(&notesRect);
    if (st) {
      memset(&notesBox, 0, sizeof notesBox); notesBox.kind = GB_TEXT; notesBox.ref = st->oid;
      viewPct = 100; curFont = -1;
      DrawBoxText(&notesBox, st, &notesRect);
      if (editBox == BOX_NOTES && !noMarks) DrawCaret(&notesBox, st);
    }
  }
  part = hole = NULL;
  ClipRect(&port);
  if (!noMarks) Shown();
}
static void DrawStage(void) { LayStale(); tallest = 0; DrawPart(NULL, NULL); }

static void DrawStatus(void) {
  Rect r, port; char t[80]; int n; const gx_trans *tr;
  if (!deck || cur >= deck->nslides) return;
  GetPortRect(&port);
  tr = &deck->slides[cur].tran;
  if (mview.open) n = sprintf(t, "Slide Master view  (View > Normal closes it)");
  else if (drawTable) n = sprintf(t, "Draw Table: drag a box, then draw lines. Esc ends.");
  else n = sprintf(t, "Slide %lu of %lu   Transition: %s%s%s%s", (unsigned long)(cur + 1), (unsigned long)deck->nslides,
              transName[tr->kind <= GT_MAXKIND ? tr->kind : 0], gx_props_u8(&deck->slides[cur].p, SL_HIDDEN, 0) ? "   hidden" : "", tr->advance ? "   timed" : "", dirty ? "   (changed)" : "");
  r = port; r.h1 = LIST_W; r.v1 = port.v2 - 12; EraseRect(&r);
  MoveTo(LIST_W + 8, port.v2 - 3); DrawText((Pointer)t, n);
  shownDirty = dirty;
}

static void DrawList(void) {
  gx_u32 i; int rows = ListRows();
  if (cur < top) top = cur;
  if (cur >= top + (gx_u32)rows) top = cur - (gx_u32)rows + 1;
  for (i = 0; i < (gx_u32)rows && top + i < deck->nslides; i++) DrawRow(top + i, 2 + (int)i * LIST_ROW);
}

static void DrawWindow(void) {
  Rect r; int w, h;
  SetNow();
  GetPortRect(&r);
  EraseRect(&r);
  if (!deck) {
    const char *m = message ? message : "No deck open.";
    MoveTo(10, 24); DrawText((Pointer)m, (int)strlen(m));
    return;
  }
  if (sorter) { DrawSorter(); if (message) { MoveTo(12, r.v2 - 18); DrawText((Pointer)message, (int)strlen(message)); } return; }
  w = r.h2 - r.h1 - LIST_W - 16; h = r.v2 - r.v1 - 18;
  { Rect space; SetRect(&space, LIST_W + 8, 4, LIST_W + 8 + w, 4 + h); Fit(&space, &stage); }
  if (notesPage) {                              /* the slide and its notes where the notes master puts them */
    Rect space; const gx_box *img = NULL, *body = NULL; gx_u32 k;
    SetRect(&space, LIST_W + 8, 4, LIST_W + 8 + w, 4 + h);
    for (k = 0; k < deck->nm.nboxes; k++) { if (deck->nm.boxes[k].role == GR_IMAGE) img = &deck->nm.boxes[k]; if (deck->nm.boxes[k].role == GR_BODY) body = &deck->nm.boxes[k]; }
    if (img) BoxRect(img, &space, &stage); else SetRect(&stage, LIST_W + 8 + w / 5, 4, LIST_W + 8 + w - w / 5, 4 + (h * 3) / 5);
    if (body) BoxRect(body, &space, &notesRect); else SetRect(&notesRect, LIST_W + 8, stage.v2 + 4, LIST_W + 8 + w, 4 + h);
  }
  page = stage;
  DrawList();
  MoveTo(LIST_W - 1, 0); LineTo(LIST_W - 1, r.v2);
  DrawStage();
  DrawStatus();
  if (message) { MoveTo(LIST_W + 12, r.v2 - 18); DrawText((Pointer)message, (int)strlen(message)); }
}

static void RedrawWindow(void) {
  Rect r;
  if (!docWindow) return;
  StartDrawing(docWindow); DrawWindow();
  GetPortRect(&r); ValidRect(&r);              /* what a dialog uncovered is drawn too: not once more in an update */
}
/* after a change of text: the slide, the status line and the list row of this slide */
static void RedrawEdit(void) {
  if (!docWindow || !deck) return;
  StartDrawing(docWindow);
  if (sorter) { DrawWindow(); return; }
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
  wp.wPosition.v1 = pn_top(DOC_TOP); wp.wPosition.h1 = 10; wp.wPosition.v2 = 196; wp.wPosition.h2 = 630;
  wp.wPlane = (GrafPortPtr)topMost;
  docWindow = NewWindow(&wp);
  if (docWindow) { SetContentDraw((VoidProcPtr)DrawWindow, docWindow); StartDrawing(docWindow); }
}

static void CloseEditWindow(void) { if (docWindow) { CloseWindow(docWindow); docWindow = NULL; } }

static void ShowDeck(void) { OpenEditWindow(); RedrawWindow(); }

static void MarkRow(gx_u32 i) {
  Rect r;
  if (i < top || i >= top + (gx_u32)ListRows()) return;
  r.v1 = 2 + (int)(i - top) * LIST_ROW; r.v2 = r.v1 + LIST_ROW; r.h1 = 0; r.h2 = LIST_W - 2;
  InvertRect(&r);
}
/* The list moves to a slide out of its sight, now the current one: by one row, the rows on the screen are kept. */
static void ScrollList(gx_u32 i) {
  static RegionHndl gap = NULL; Rect r; int rows = ListRows(), up = i + 1 == top;
  if (!up && i != top + (gx_u32)rows) { cur = i; DrawList(); return; }
  MarkRow(cur);
  cur = i; if (up) top--; else top++;
  if (!gap) gap = NewRgn();
  r.h1 = 0; r.h2 = LIST_W - 2; r.v1 = 2; r.v2 = 2 + rows * LIST_ROW;
  ScrollRect(&r, 0, up ? LIST_ROW : -LIST_ROW, gap);
  if (up) r.v1 += LIST_ROW; else r.v2 -= LIST_ROW;
  if (RectInRgn(&r, gap)) DrawList();                            /* something covers part of the list */
  else DrawRow(i, up ? 2 : r.v2);
}
static void SelectSlide(gx_u32 i) {
  if (!deck || i >= deck->nslides) return;
  StopEdit(); selBox = -1;
  if (!docWindow || sorter || message) { cur = i; RedrawWindow(); return; }
  StartDrawing(docWindow);
  SetNow();
  if (i < top || i >= top + (gx_u32)ListRows()) ScrollList(i);
  else if (i != cur) { MarkRow(cur); cur = i; MarkRow(cur); }                /* only the highlight moves */
  DrawStage(); DrawStatus();
}

/* ---- editing text ------------------------------------------------------------------------------- */

static gx_story *EditStory(void) { gx_box *b = EditBox(); return b ? gx_deck_box_story(deck, b) : NULL; }

static void StopEdit(void) { DropEarly(); editBox = -1; pendFace = -1; selMask[0] = selMask[1] = 0; }

static int SameLine(const gx_line *o, const gx_line *n, gx_u32 by) {
  return n->start == o->start + by && n->len == o->len && n->x == o->x && n->width == o->width && n->height == o->height && n->page == o->page
      && kept.y + (int)(o->y >> 3) == boxY + (int)(n->y >> 3);
}
static void Reach(const gx_line *ln, int by, Rect *p) {        /* adds a line's rows to p */
  int v1, v2;
  LineRows(ln, by, &v1, &v2);
  if (v1 < p->v1) p->v1 = v1;
  if (v2 > p->v2) p->v2 = v2;
}
static void Join(const Rect *r, int more, Rect *p) {
  if (r->h1 - more < p->h1) p->h1 = r->h1 - more;
  if (r->v1 - more < p->v1) p->v1 = r->v1 - more;
  if (r->h2 + more > p->h2) p->h2 = r->h2 + more;
  if (r->v2 + more > p->v2) p->v2 = r->v2 + more;
}

/* The text being edited changed (sameHead and sameTail say where): redraw the lines, or the table cells, that differ
 * from what is on the screen, and those with the old and the new caret or selection. */
static void RedrawText(void) {
  gx_box *b = EditBox(); gx_story *st = EditStory(); Rect r, p; int i, j, k, a, z, whole, one;
  if (!docWindow || !deck || !b || !st || sorter || shownBox != editBox) { RedrawEdit(); return; }
  StartDrawing(docWindow);
  SetRect(&p, 32000, 32000, -32000, -32000);
  if (sameTail > st->tlen) sameTail = st->tlen;
  if (b->kind == GB_TABLE) {
    static int xs0[GX_DT_COLS + 1], ys0[GX_DT_ROWS + 1]; int n = nlines, was = ys[dt.rows];
    if (wrapSt != st) { RedrawEdit(); return; }
    memcpy(xs0, xs, sizeof xs); memcpy(ys0, ys, sizeof ys);
    a = CellOf(shownA); z = CellOf(shownC);
    if (a == z) Join(&caretAt, 0, &p);
    else for (k = 0; k < n; k++) if (InBlock(k, a, z)) Join(&lines[k].r, 1, &p);
    wrapSt = NULL;
    if (EditLay(b, &r) == NULL) { RedrawEdit(); return; }
    if (n != nlines || memcmp(xs0, xs, (size_t)(dt.cols + 1) * sizeof(int)) || memcmp(ys0, ys, (size_t)(dt.rows + 1) * sizeof(int))) {
      p.h1 = r.h1; p.h2 = r.h2; p.v1 = r.v1; p.v2 = was > ys[dt.rows] ? was : ys[dt.rows];
      Join(&r, 2, &p); p.v2 += 2;
    } else {
      j = CellOf(st->tlen - sameTail);
      for (k = CellOf(sameHead < st->tlen ? sameHead : st->tlen); k <= j; k++) Join(&lines[k].r, 1, &p);
      a = CellOf(anchor); z = CellOf(caret);
      for (k = 0; k < nlines; k++) if (k == z || InBlock(k, a, z)) Join(&lines[k].r, 1, &p);
    }
  } else {
    if (laySt != st && kept.st == st) SwapLay();
    if (laySt != st) { RedrawEdit(); return; }
    SwapLay(); kept.st = NULL;                                 /* what is on the screen, to compare with */
    if (b != &notesBox && gx_props_u8(&b->p, BX_AUTOFIT, 0) == 2) { gx_u16 h = b->h; FitShape(b); if (b->h != h) { RedrawEdit(); return; } }
    if (!EditLay(b, &r) || !lay.nlines || !kept.l.nlines) { RedrawEdit(); return; }
    k = 0; i = (int)kept.l.nlines; j = (int)lay.nlines;
    whole = layOut != kept.out || boxX != kept.x || boxW != kept.w || colN != kept.n || wrapOff != kept.nowrap;
    if (!whole) while (k < i && k < j && lay.lines[k].start + lay.lines[k].len <= sameHead && SameLine(&kept.l.lines[k], &lay.lines[k], 0)) k++;
    if (!whole && kept.l.npar == lay.npar)                     /* another paragraph renumbers those after it */
      while (i > k && j > k && lay.lines[j - 1].start >= st->tlen - sameTail && SameLine(&kept.l.lines[i - 1], &lay.lines[j - 1], st->tlen - kept.len)) { i--; j--; }
    /* the change is in the line of the old and the new caret, which stays where it is */
    one = !whole && !wrapOff && i == k + 1 && j == k + 1 && LineIn(&kept.l, shownC) == k && LineOf(caret) == k && sameHead >= (shownC < caret ? shownC : caret)
        && kept.l.lines[k].x == lay.lines[k].x && kept.l.lines[k].height == lay.lines[k].height && kept.l.lines[k].y == lay.lines[k].y && kept.y == boxY;
    for (a = k; a < i; a++) Reach(&kept.l.lines[a], kept.y, &p);
    for (a = k; a < j; a++) Reach(&lay.lines[a], boxY, &p);
    a = LineIn(&kept.l, shownA); z = LineIn(&kept.l, shownC);
    for (k = a < z ? a : z; k <= (a < z ? z : a); k++) Reach(&kept.l.lines[k], kept.y, &p);
    a = LineOf(anchor); z = LineOf(caret);
    for (k = a < z ? a : z; k <= (a < z ? z : a); k++) Reach(&lay.lines[k], boxY, &p);
    p.h1 = r.h1 - 3; p.h2 = r.h2 + 3;
    if (wrapOff) p.h1 = 0;
    if (wrapOff || whole || shownA != shownC || anchor != caret) p.h2 = 1000;       /* spaces at a line's end run out of the box */
    else {
      if (caretAt.h2 > p.h2) p.h2 = caretAt.h2;
      if ((k = XAt(st, &lay.lines[z], caret) + 1) > p.h2) p.h2 = k;
      if (one && k > caretAt.h1) k = caretAt.h1;
      if (one && k - 4 > p.h1) p.h1 = k - 4;                 /* what is left of the change stays */
    }
  }
  DrawPart(&p, NULL);
  if (dirty != shownDirty) DrawStatus();
  if (b->role == GR_TITLE && b != &notesBox && cur >= top && cur < top + (gx_u32)ListRows()) DrawRow(cur, 2 + (int)(cur - top) * LIST_ROW);
}

static void ClipMarks(void) {                    /* marks stay inside the slide's frame */
  Rect r;
  if (editBox == BOX_NOTES) r = notesRect; else { r = stage; InsetRect(&r, 1, 1); }
  ClipRect(&r);
}

/* The caret or the selection moved in the box being edited: change only the marks. */
static void ShowMarks(void) {
  gx_box *b = EditBox(); gx_story *st; Rect r, port;
  if (!docWindow || !deck || !b || sorter || shownBox != editBox) { RedrawEdit(); return; }
  if (anchor == shownA && caret == shownC) return;
  StartDrawing(docWindow);
  if (!(st = EditLay(b, &r))) { RedrawEdit(); return; }
  if (HasCaret(b, shownA, shownC)) { noMarks = 1; DrawPart(&caretAt, NULL); noMarks = 0; }       /* what the caret stood on */
  if (!(st = EditLay(b, &r))) return;
  GetPortRect(&port);
  ClipMarks();
  Highlight(b, st, shownA, shownC, anchor, caret);
  if (HasCaret(b, anchor, caret)) { CaretPen(b); DrawCaret(b, st); SetSolidPenPat(0); }
  ClipRect(&port);
  Shown();
}

/* Leaves the box being edited: its marks go, the rest of the slide stays. */
static void LeaveBox(void) {
  gx_box *b = EditBox(); gx_story *st; Rect r, in, port; int bar;
  if (!docWindow || !deck || !b || sorter || shownBox != editBox || selBox >= 0) { StopEdit(); selBox = -1; RedrawEdit(); return; }
  StartDrawing(docWindow);
  if (!(st = EditLay(b, &r))) { StopEdit(); RedrawEdit(); return; }
  bar = HasCaret(b, shownA, shownC);
  if (!bar) {
    GetPortRect(&port); ClipMarks();
    Highlight(b, st, shownA, shownC, 0, 0);
    ClipRect(&port);
  }
  StopEdit();
  if (bar) DrawPart(&caretAt, NULL);
  in = r; InsetRect(&in, 1, 1); InsetRect(&r, -2, -1);
  if (b != &notesBox) DrawPart(&r, &in);                       /* its double frame */
  shownBox = -1;
}

static void Changed(gx_u32 select) { dirty = 1; editBox = -1; selBox = -1; selMask[0] = selMask[1] = 0; cur = select; RedrawWindow(); }

static void TextChanged(void) { dirty = 1; sameHead = sameTail = 0; EffStale(); }
static void TextEdited(const gx_story *st, gx_u32 at, gx_u32 n) {       /* only the n bytes at `at` are new or look new */
  dirty = 1; EffStale();
  if (at < sameHead) sameHead = at;
  if (st->tlen - at - n < sameTail) sameTail = st->tlen - at - n;
}

static int DeleteSelection(gx_story *st) {
  gx_u32 lo = SelLo(), hi = SelHi();
  if (lo == hi) return 0;
  MarkText();
  if (gx_story_delete(st, lo, hi - lo) != GX_OK) return 0;
  caret = anchor = lo; TextEdited(st, lo, 0);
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
  TextEdited(st, caret, n);
  caret += n; anchor = caret;
}

static int IsWordByte(gx_u8 c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c >= 128; }

/* Shows the box the pointer went into: its marks go over the slide. full: more than that changed. */
static void EnterBox(int same, int full) {
  Rect port;
  if (same) { ShowMarks(); return; }
  if (full || sorter) { RedrawEdit(); return; }
  StartDrawing(docWindow);
  GetPortRect(&port);
  ClipMarks();
  DrawEditMarks();
  ClipRect(&port);
  Shown();
}

static void StartEdit(int box, Point p, int extend, int clicks) {
  const gx_box *b = box == BOX_NOTES ? &notesBox : &deck->slides[cur].boxes[box];
  gx_story *st = gx_deck_box_story(deck, b);
  Rect r; int k, x, full; gx_u32 off; int same = editBox == box;
  if (!st || !st->tlen) return;
  if (!same && editBox >= 0 && selBox < 0) LeaveBox();
  full = selBox >= 0 || shownBox >= 0;                 /* an object was selected */
  editBox = box; selBox = -1; selMask[0] = selMask[1] = 0; page = stage;
  if (!same) { DropEarly(); textMarked = 0; pendFace = -1; }
  BoxRect(b, &stage, &r);
  if (b->kind == GB_TABLE) {
    StartDrawing(docWindow);
    viewPct = ZoomFor(&stage);
    WrapTable(b, st, &r);
    off = caret > st->tlen - 1 ? st->tlen - 1 : caret;
    for (k = 0; k < nlines; k++) if (!lines[k].covered && PtInRect(&p, &lines[k].r)) break;
    if (k < nlines) {
      x = lines[k].x;
      for (off = lines[k].start; off < lines[k].end; off++) { int w = CellCharW(st, off, lines[k].bold); if (p.h < x + (w + 1) / 2) break; x += w; }
      SetTextFace(0);
    } else off = st->tlen - 1;
    caret = off;
    if (!extend || !same) anchor = off;
    EnterBox(same, full); return;
  }
  StartDrawing(docWindow);
  viewPct = b == &notesBox ? 100 : ZoomFor(&stage); curFont = -1; UseFont(0, 0);
  EffStale();
  if (!LayBox(b, st, &r)) return;
  off = OffsetAt(st, p.h, p.v);
  if (off > CaretMax(st)) off = CaretMax(st);
  caret = off;
  if (!extend || !same) anchor = off;
  if (clicks == 2) {
    while (anchor > 0 && IsWordByte(st->text[anchor - 1])) anchor--;
    while (caret < CaretMax(st) && IsWordByte(st->text[caret])) caret++;
    EnterBox(same, full); return;
  }
  EnterBox(same, full);
  StartDrawing(docWindow);
  while (StillDown(0)) {                              /* drag to select */
    Point q; GetMouse(&q);
    if (!EditLay(EditBox(), &r)) break;
    off = OffsetAt(st, q.h, q.v);
    if (off > CaretMax(st)) off = CaretMax(st);
    if (off != caret) { caret = off; ShowMarks(); }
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

/* A Control-click on the slide: the object under the pointer is selected, then its menu; on no object, the slide's. */
static const pn_item objectMenu[7] = {
  { "Cut", 251, 0 }, { "Copy", 252, 0 }, { "Paste", 253, 0 }, { "Duplicate", arr_Dup, 0 },
  { "Fill Color", arr_Fill, 1 }, { "Line Style...", arr_Style, 0 }, { "Size and Position...", arr_SizePos, 0 } };
static const pn_item slideMenu[2] = { { "Paste", 253, 0 }, { "New Slide", slide_New, 1 } };

static void ContextClick(Point p) {
  int k, id; gx_u32 m[2];
  for (k = (int)deck->slides[cur].nboxes - 1; k >= 0; k--) {
    Rect r; BoxRect(&deck->slides[cur].boxes[k], &stage, &r); InsetRect(&r, -2, -1);
    if (PtInRect(&p, &r)) break;
  }
  if (k >= 0) {
    Picked(m);
    if (editBox >= 0 || !(m[k >> 5] & ((gx_u32)1 << (k & 31)))) { StopEdit(); selBox = k; RedrawEdit(); }
  } else if (PtInRect(&p, &stage)) {
    if (editBox >= 0 || selBox >= 0) { StopEdit(); selBox = -1; RedrawEdit(); }
  } else return;                                  /* beside the slide */
  id = k >= 0 ? pn_popup(docWindow, objectMenu, 7, lastEvent.where) : pn_popup(docWindow, slideMenu, 2, lastEvent.where);
  if (id) PanelCommand(id);
  else StartDrawing(docWindow);
}

static void ClickInWindow(void) {
  Point p; int k, clicks = ClickCount(); int extend = (lastEvent.modifiers & 0x0200) != 0;
  if (!deck) return;
  StartDrawing(docWindow);
  p = lastEvent.where;
  GlobalToLocal(&p);
  if (sorter) { SorterClick(p, clicks); return; }
  if (drawTable && PtInRect(&p, &stage)) { StopEdit(); selBox = -1; DrawTableDrag(p); return; }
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
  if (lastEvent.modifiers & controlKey) { ContextClick(p); return; }
  if (SelBox()) {                                               /* the handle of the selected object */
    Rect r; BoxRect(SelBox(), &stage, &r);
    if (p.h >= r.h2 - HANDLE_W && p.h <= r.h2 + 3 && p.v >= r.v2 - HANDLE_H && p.v <= r.v2 + 2) { DragBox(p, 1); return; }
  }
  for (k = (int)deck->slides[cur].nboxes - 1; k >= 0; k--) {
    const gx_box *b = &deck->slides[cur].boxes[k]; Rect r, in;
    BoxRect(b, &stage, &r); in = r; InsetRect(&in, 5, 3);
    InsetRect(&r, -2, -1);
    if (!PtInRect(&p, &r)) continue;
    if (extend && editBox < 0 && selBox >= 0) { ToggleSel(k); RedrawEdit(); return; }     /* Shift-click: pick more objects */
    if (GX_BOX_HAS_STORY(b->kind) && (PtInRect(&p, &in) || editBox == k)) { StartEdit(k, p, extend, clicks); return; }
    StopEdit(); selBox = k; RedrawEdit(); DragBox(p, 0); return;
  }
  if (editBox >= 0) LeaveBox(); else if (selBox >= 0) { StopEdit(); selBox = -1; RedrawEdit(); }
  EffStale();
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
  clip = c; clipIsSlide = box < 0; textNewer = 0;
  return 1;
}

static void CopyText(const gx_story *st) {
  gx_u32 lo = SelLo(), hi = SelHi(), i, n = 0; gx_u8 *buf;
  if (lo == hi) return;
  if (clipText) gx_story_free(clipText);                 /* the formatted copy, for Paste Special */
  clipText = gx_story_new(0, 0);
  if (clipText && gx_story_paste_from(clipText, 0, st, lo, hi - lo) != GX_OK) { gx_story_free(clipText); clipText = NULL; }
  textNewer = 1;
  buf = (gx_u8 *)malloc(hi - lo + st->nmarks * 32u);
  if (!buf) return;
  for (i = lo; i < hi; i++) {
    gx_u8 c = st->text[i];
    const char *t = c == GM_FIELD ? gx_date_field(st, i) : NULL;
    if (t) { while (*t) buf[n++] = (gx_u8)*t++; }
    else if ((c >= 32 && c != 127) || c == 9) buf[n++] = c; else if (c == GM_CR || c == 0x0B) buf[n++] = 0x0D;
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
  RedrawText();
}

/* op: 251 cut, 252 copy, 253 paste, 254 clear. The selected text, else the object, else the slide. */
static void Clipboard(int op) {
  gx_story *st;
  if (!deck || cur >= deck->nslides) return;
  st = EditStory();
  if (st) {
    if (op == 253) { PasteText(st, EditBox()->kind == GB_TABLE); return; }
    if (op != 254) CopyText(st);
    if (op != 252 && DeleteSelection(st)) RedrawText();
    return;
  }
  if (op == 253) {
    gx_u32 idx = 0;
    if (!clip) { SysBeep(); return; }
    if (clipIsSlide) MarkSlides(cur + 1, 0, 1); else Mark();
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
    MarkSlides(cur, 1, 0);
    if (gx_deck_delete_slide(deck, cur) == GX_OK) { if (top) top--; Changed(cur < deck->nslides ? cur : deck->nslides - 1); }
  }
}

static void SelectAll(void) {
  gx_story *st = EditStory();
  if (!st) { SysBeep(); return; }
  anchor = 0; caret = CaretMax(st); ShowMarks();
}

/* ---- formatting ----------------------------------------------------------------------------------- */

/* What a format command applies to: the selected text, or the whole of the selected or edited text box. */
static gx_story *Target(gx_u32 *lo, gx_u32 *hi, int paragraphs) {
  gx_story *st = EditStory(); gx_box *b;
  if (st) {
    int table = EditBox()->kind == GB_TABLE;
    if (table && paragraphs) return NULL;          /* cells align with Table > Cell */
    if (table) Mark(); else MarkText();            /* a table undoes as a whole */
    *lo = SelLo(); *hi = SelHi();
    if (*lo == *hi && !paragraphs) {
      *lo = 0; *hi = CaretMax(st);
      if (table) { int r, c; gx_dtab_cell_at(st, caret, &r, &c); gx_dtab_text(st, r, c, lo, hi); }
    }
    return st;
  }
  b = SelBox();
  if (!b || b->kind != GB_TEXT || !(st = gx_deck_box_story(deck, b))) return NULL;
  Mark();
  *lo = 0; *hi = st->tlen;
  return st;
}

static void CharFormat(gx_story *st, gx_u32 lo, gx_u32 hi, gx_u8 id, const void *v, gx_u32 n) {
  int r0, c0, r1, c1, r, c, t, done1 = 0; gx_u32 a, e;
  if (hi <= lo) return;
  if (EditStory() == st && EditBox()->kind == GB_TABLE) {
    gx_dtab_cell_at(st, lo, &r0, &c0); gx_dtab_cell_at(st, hi, &r1, &c1);
    if (r0 != r1 || c0 != c1) {                    /* a block of cells: the same rectangle that is highlighted */
      if (c0 > c1) { t = c0; c0 = c1; c1 = t; }
      for (r = r0; r <= r1; r++) for (c = c0; c <= c1; c++) {
        gx_dtab_text(st, r, c, &a, &e);
        if (e > a && gx_story_format(st, a, e - a, id, v, n) == GX_OK) done1 = 1;
      }
      if (done1) { TextChanged(); if (!noDraw) RedrawText(); }
      return;
    }
  }
  if (gx_story_format(st, lo, hi - lo, id, v, n) == GX_OK) { TextEdited(st, lo, hi - lo); if (!noDraw) RedrawText(); }
}

static void DoFace(int bit) {
  gx_story *st = EditStory(); gx_u32 lo, hi; gx_u8 nf, f;
  if (st && anchor == caret && EditBox()->kind != GB_TABLE) {          /* for what is typed next; in a table, the cell */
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
  TextChanged(); RedrawText();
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
  if (!b || (line ? GX_BOX_HAS_STORY(b->kind) : b->kind == GB_TABLE)) { SysBeep(); return; }   /* a shape, or a text box's fill; tables fill by cell */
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
  MarkDeck();
  for (i = 0; i < deck->nslides; i++) for (k = 0; k < deck->slides[i].nboxes; k++) {
    gx_story *st = gx_deck_box_story(deck, &deck->slides[i].boxes[k]); long r;
    if (st && (r = gx_story_replace_all(st, findText, len, replText, with, 0)) > 0) total += r;
  }
  if (total) { TextChanged(); RedrawWindow(); } else SysBeep();
}

/* ---- typing --------------------------------------------------------------------------------------- */

static void MoveLine(int delta, const gx_story *st) {
  int k, x, want; gx_u32 off; gx_box *b = EditBox(); Rect r;
  page = stage;
  BoxRect(b, &stage, &r);
  StartDrawing(docWindow);
  if (b->kind == GB_TABLE) {
    viewPct = ZoomFor(&stage);
    WrapTable(b, st, &r);
    k = CellOf(caret);
    want = lines[k].x + CellSpan(st, lines[k].start, caret, lines[k].bold);
    do k += delta * ncols; while (k >= 0 && k < nlines && lines[k].covered);     /* up and down stay in the column */
    if (k < 0 || k >= nlines) return;
    x = lines[k].x;
    for (off = lines[k].start; off < lines[k].end; off++) { int w = CellCharW(st, off, lines[k].bold); if (want < x + (w + 1) / 2) break; x += w; }
    caret = off;
    return;
  }
  viewPct = b == &notesBox ? 100 : ZoomFor(&stage); curFont = -1; UseFont(0, 0);
  EffStale();
  if (!LayBox(b, st, &r)) return;
  k = LineOf(caret);
  if (k + delta < 0 || k + delta >= (int)lay.nlines) return;
  want = XAt(st, &lay.lines[k], caret);
  if (LineCol(&lay.lines[k + delta]) != LineCol(&lay.lines[k])) want = LineX(st, &lay.lines[k + delta]);
  caret = OffsetAt(st, want, LineY(&lay.lines[k + delta]) + 1);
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
static int AddRow(void) {
  gx_box *b = EditBox(); static gx_dtab t;
  if (!b || gx_dtab_get(deck, b, &t)) return 0;
  MarkText();
  if (gx_dtab_insert_row(deck, b, t.rows) != GX_OK) return 0;
  dirty = 1;
  return 1;
}

static void TableMove(gx_story *st, int down) {
  static gx_dtab t; int r, c; gx_u32 a, e; gx_box *b = EditBox();
  if (gx_dtab_get(deck, b, &t)) return;
  gx_dtab_cell_at(st, caret, &r, &c);
  for (;;) {
    if (down) r++; else if (++c >= t.cols) { c = 0; r++; }
    if (r >= t.rows) {
      if (!AddRow()) { SysBeep(); return; }
      gx_dtab_get(deck, b, &t);
    }
    if (t.c[r][c].cs) break;                     /* merged-over cells are passed */
  }
  gx_dtab_text(st, r, c, &a, &e);
  caret = a;
}

static void EditKey(int c, unsigned mods) {
  gx_story *st = EditStory(); int table, ext = (mods & 0x0200) != 0; gx_u32 was = caret, oldAnchor = anchor;
  if (!st) { StopEdit(); return; }
  table = EditBox()->kind == GB_TABLE;
  if (caret > CaretMax(st)) caret = CaretMax(st);
  if (anchor > CaretMax(st)) anchor = CaretMax(st);
  if (c == 0x1B) { selBox = editBox == BOX_NOTES ? -1 : editBox; StopEdit(); drawTable = 0; RedrawEdit(); return; }
  if (c == 0x08 || c == 0x15 || c == 0x0B || c == 0x0A) {                       /* arrows; Shift selects */
    if (c == 0x08) { if (!ext && anchor != caret) caret = SelLo(); else if (caret > 0) caret--; }
    else if (c == 0x15) { if (!ext && anchor != caret) caret = SelHi(); else if (caret < CaretMax(st)) caret++; }
    else MoveLine(c == 0x0B ? -1 : 1, st);
    if (!ext) anchor = caret;
    pendFace = -1;
    if (caret != was || anchor != oldAnchor) ShowMarks();
    return;
  }
  if (!table && c == 0x09 && editBox != BOX_NOTES && anchor == caret) {       /* at the start of a list line, Tab moves it in */
    gx_u32 ps = 0; gx_eff e;
    gx_story_par_index(st, caret, &ps);
    gx_eff_par(&deck->c, st, caret, &e);
    if (e.list && ps == caret) { Level(ext ? -1 : 1); return; }
  }
  if (table && (c == 0x09 || c == 0x0D)) { gx_u32 len = st->tlen; MarkText(); TableMove(st, c == 0x0D); anchor = caret; EffStale(); if (st->tlen == len) ShowMarks(); else RedrawEdit(); return; }
  if (c == 0x7F || c == 0x06) {                                 /* delete before the caret; control-F: after it */
    if (!DeleteSelection(st)) {
      if (c == 0x7F ? caret == 0 : caret >= CaretMax(st)) return;
      MarkText();
      if (gx_story_delete(st, c == 0x7F ? caret - 1 : caret, 1) != GX_OK) return;
      if (c == 0x7F) caret--;
      anchor = caret; TextEdited(st, caret, 0);
    }
    RedrawText(); return;
  }
  if (c == 0x0D) { gx_u8 b = ext ? 0x0B : GM_CR; InsertBytes(st, &b, 1); RedrawText(); return; }
  if (c == 0x09 || (c >= 32 && c < 127)) {
    gx_u8 more[TYPE_AHEAD]; int n = 1; more[0] = (gx_u8)c;
    if (c != 0x09) n = TypeAhead((gx_u8)c, more);
    InsertBytes(st, more, (gx_u32)n);
    RedrawText();
  }
}

static void ListKey(int c, unsigned mods) {
  if (!deck) return;
  if (c == 0x1B && drawTable) { drawTable = 0; RedrawWindow(); return; }
  if (sorter) {
    if (c == 0x08 && cur > 0) SorterSelect(cur - 1);
    else if (c == 0x15 && cur + 1 < deck->nslides) SorterSelect(cur + 1);
    else if (c == 0x0B && cur >= SORT_COLS) SorterSelect(cur - SORT_COLS);
    else if (c == 0x0A && cur + SORT_COLS < deck->nslides) SorterSelect(cur + SORT_COLS);
    else if (c == 0x0D) SetView(0);
    else if (c == 0x7F) SlideCommand(slide_Delete);
    else if (c == 'h' || c == 'H') HideSlide();
    return;
  }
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
  gx_wbuf w; int saved;
  gx_wb_init(&w);
  Busy();
  if (gx_deck_save(deck, &w) != 0 || w.err) { gx_wb_free(&w); Ready(); return 0; }
  saved = sf_write(path, w.p, w.len);
  gx_wb_free(&w); Ready();
  return saved;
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
  sf_failed();
  return 0;
}

static int DoSave(void) {
  if (!deck) return 1;
  if (curPath[0] == 0) return SaveAs();                /* new decks and the sample */
  if (!WriteTo(curPath)) { sf_failed(); return 0; }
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
  Ready();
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
  LeaveMaster();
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

/* ---- forms and lists: the small windows most 0.7 commands use ------------------------------------ */

typedef struct { const char *label; const char *const *opts; int nopt, v; char s[40]; } Field;   /* opts: a choice; else typed */
static Field fld[11];
static int nfld, fsel, ffresh;
static const char *formTitle;
#define ROW_H 11

static void FormField(const char *label, const char *const *opts, int nopt, int v, const char *s) {
  Field *f = &fld[nfld++];
  f->label = label; f->opts = opts; f->nopt = nopt; f->v = v < 0 || v >= nopt ? 0 : v;
  f->s[0] = 0; if (s) { strncpy(f->s, s, sizeof f->s - 1); f->s[sizeof f->s - 1] = 0; }
}
static void FormRow(int i) {
  Rect r; const char *t = fld[i].opts ? fld[i].opts[fld[i].v] : fld[i].s;
  SetRect(&r, 4, 4 + i * ROW_H, 396, 4 + (i + 1) * ROW_H); EraseRect(&r);
  MoveTo(10, 13 + i * ROW_H); DrawText((Pointer)fld[i].label, (int)strlen(fld[i].label));
  MoveTo(170, 13 + i * ROW_H); DrawText((Pointer)t, (int)strlen(t));
  if (i == fsel) { if (!fld[i].opts) DrawChar('_'); else DrawText((Pointer)"  < >", 5); SetRect(&r, 166, 4 + i * ROW_H, 168, 4 + (i + 1) * ROW_H); PaintRect(&r); }
}
static void FormContents(void) {
  int i; Rect r;
  for (i = 0; i < nfld; i++) FormRow(i);
  SetRect(&r, 200, 8 + nfld * ROW_H, 270, 22 + nfld * ROW_H); FrameRect(&r); MoveTo(226, 18 + nfld * ROW_H); DrawText((Pointer)"OK", 2);
  SetRect(&r, 290, 8 + nfld * ROW_H, 380, 22 + nfld * ROW_H); FrameRect(&r); MoveTo(312, 18 + nfld * ROW_H); DrawText((Pointer)"Cancel", 6);
}

static GrafPortPtr PopWindow(int w, int h, VoidProcPtr draw) {
  static ParamList wp; static char title[] = "\pGSX-Slides"; GrafPortPtr win;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78; wp.wFrameBits = 0xC0E4; wp.wTitle = (Pointer)title;
  wp.wDataH = h; wp.wDataW = w; wp.wMaxH = h; wp.wMaxW = w;
  wp.wPosition.v1 = h > 150 ? 27 : 45; wp.wPosition.h1 = 320 - w / 2; wp.wPosition.v2 = wp.wPosition.v1 + h; wp.wPosition.h2 = wp.wPosition.h1 + w;
  wp.wPlane = (GrafPortPtr)topMost;
  win = NewWindow(&wp);
  if (!win) return NULL;
  SetContentDraw(draw, win);
  StartDrawing(win);
  return win;
}
/* an event loop over one window: the next key (returns it) or click (returns -1, *p set), 0x1B when closed */
static int PopEvent(GrafPortPtr win, Point *p) {
  for (;;) {
    int ev = TaskMaster(0x076E, &lastEvent);
    if (FrontWindow() != win) SelectWindow(win);
    if (ev == wInGoAway) return 0x1B;
    else if (ev == wInSpecial || ev == wInMenuBar) HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
    else if (ev == keyDownEvt || ev == autoKeyEvt) return (int)(lastEvent.message & 0xFF);
    else if (ev == wInContent) { *p = lastEvent.where; StartDrawing(win); GlobalToLocal(p); return -1; }
  }
}
static void PopClose(GrafPortPtr win) { CloseWindow(win); if (docWindow) StartDrawing(docWindow); }

/* Fill in the fields set up with FormField. 1: OK. */
static int RunForm(void) {
  GrafPortPtr win; int result = -1, was, c, n; Point p;
  fsel = 0; ffresh = 1;
  Ready();
  win = PopWindow(400, 26 + nfld * ROW_H, (VoidProcPtr)FormContents);
  if (!win) return 0;
  FormContents();
  while (result < 0) {
    c = PopEvent(win, &p); StartDrawing(win); was = fsel;
    if (c == -1) {
      if (p.v >= 8 + nfld * ROW_H) { if (p.h >= 200 && p.h < 270) result = 1; else if (p.h >= 290 && p.h < 380) result = 0; }
      else if (p.v >= 4 && (p.v - 4) / ROW_H < nfld) {
        fsel = (p.v - 4) / ROW_H; ffresh = 1;
        if (fld[fsel].opts) fld[fsel].v = (fld[fsel].v + 1) % fld[fsel].nopt;
        FormRow(was); FormRow(fsel);
      }
      continue;
    }
    if (c == 0x0D) result = 1;
    else if (c == 0x1B) result = 0;
    else if (c == 0x0B || c == 0x0A || c == 0x09) { fsel = (fsel + (c == 0x0B ? nfld - 1 : 1)) % nfld; ffresh = 1; FormRow(was); FormRow(fsel); }
    else if (fld[fsel].opts) {
      if (c == 0x15 || c == ' ') fld[fsel].v = (fld[fsel].v + 1) % fld[fsel].nopt;
      else if (c == 0x08) fld[fsel].v = (fld[fsel].v + fld[fsel].nopt - 1) % fld[fsel].nopt;
      FormRow(fsel);
    } else {
      n = (int)strlen(fld[fsel].s);
      if (c == 0x7F || c == 0x08) { if (n) fld[fsel].s[n - 1] = 0; ffresh = 0; }
      else if (c >= 32 && c != 127) { if (ffresh) n = 0; if (n < (int)sizeof fld[0].s - 1) { fld[fsel].s[n] = (char)c; fld[fsel].s[n + 1] = 0; } ffresh = 0; }
      FormRow(fsel);
    }
  }
  PopClose(win);
  return result;
}

/* a number with up to two decimals, as hundredths */
static long Hundredths(const char *s) {
  long v = 0; int neg = 0, places = 0, dot = 0;
  while (*s == ' ') s++;
  if (*s == '-') { neg = 1; s++; }
  for (; *s; s++) {
    if (*s == '.') { if (dot) break; dot = 1; }
    else if (*s >= '0' && *s <= '9') { if (dot) { if (places == 2) continue; places++; } if (v < 100000L) v = v * 10 + (*s - '0'); }
    else break;
  }
  while (places < 2) { v *= 10; places++; }
  return neg ? -v : v;
}
static void ShowHundredths(long h, char *out) { if (h < 0) { *out++ = '-'; h = -h; } sprintf(out, "%ld.%02ld", h / 100, h % 100); }
/* inches <-> deck units (576 to the inch) */
static void ShowInches(long u, char *out) { ShowHundredths((u * 100L + (u < 0 ? -288L : 288L)) / 576L, out); }
static long Inches(const char *s) { long u = Hundredths(s) * 576L / 100L; return u < 0 ? 0 : u > 30000L ? 30000L : u; }

static const char *const *pickItems;
static int pickN, pickSel;
static const char *pickTitle;
#define PICK_ROWS 12
static void PickRow(int i) {
  Rect r; int x = 6 + (i / PICK_ROWS) * 196, y = 16 + (i % PICK_ROWS) * ROW_H;
  SetRect(&r, x, y, x + 192, y + ROW_H); EraseRect(&r);
  MoveTo(x + 6, y + 9); DrawText((Pointer)pickItems[i], (int)strlen(pickItems[i]));
  if (i == pickSel) InvertRect(&r);
}
static void PickContents(void) {
  int i;
  MoveTo(12, 12); DrawText((Pointer)pickTitle, (int)strlen(pickTitle));
  for (i = 0; i < pickN; i++) PickRow(i);
}
/* Choose one of n lines; -1 for none. */
static int Pick(const char *title, const char *const *items, int n, int sel) {
  GrafPortPtr win; int result = -2, c, was; Point p; int cols = (n + PICK_ROWS - 1) / PICK_ROWS;
  Ready();
  pickTitle = title; pickItems = items; pickN = n; pickSel = sel < 0 || sel >= n ? 0 : sel;
  win = PopWindow(cols > 1 ? 402 : 240, 20 + (cols > 1 ? PICK_ROWS : n) * ROW_H, (VoidProcPtr)PickContents);
  if (!win) return -1;
  PickContents();
  while (result == -2) {
    c = PopEvent(win, &p); StartDrawing(win); was = pickSel;
    if (c == -1) {
      int i = (p.v - 16) / ROW_H + (p.h - 6) / 196 * PICK_ROWS;
      if (p.v >= 16 && (p.v - 16) / ROW_H < PICK_ROWS && i >= 0 && i < n) result = i;
    } else if (c == 0x1B) result = -1;
    else if (c == 0x0D) result = pickSel;
    else if (c == 0x0B || c == 0x0A) { pickSel = (pickSel + (c == 0x0B ? n - 1 : 1)) % n; PickRow(was); PickRow(pickSel); }
  }
  PopClose(win);
  return result;
}

static const char *const noYes[] = { "No", "Yes" };
static const char *const hueNames[16] = { "Black", "Navy", "Olive", "Gray", "Maroon", "Purple", "Orange", "Pink", "Green", "Teal", "Lime", "Aqua", "Silver", "Sky", "Cream", "White" };
/* the palette place of one of the sixteen screen colours */
static int HueIndex(int hue) { return gx_common_add_color(&deck->c, qdRgb[hue]); }
static int HueOf(gx_u8 idx) { int h = QDColor(idx, 15); return h < 0 ? 15 : h; }

/* ---- what commands act on ------------------------------------------------------------------------ */

/* the selected object, else the one whose text is being edited */
static gx_box *CurBox(void) {
  gx_box *b = SelBox();
  if (!b && editBox >= 0 && editBox != BOX_NOTES) b = EditBox();
  return b;
}
static void Redo_All(void) { dirty = 1; EffStale(); RedrawWindow(); }

static void Picked(gx_u32 *m) {             /* the objects picked: the selection and any Shift-clicked with it */
  m[0] = m[1] = 0;
  if (selBox < 0) return;
  if (selMask[selBox >> 5] & ((gx_u32)1 << (selBox & 31))) { m[0] = selMask[0]; m[1] = selMask[1]; }
  else m[selBox >> 5] = (gx_u32)1 << (selBox & 31);
}
static void ToggleSel(int k) {
  gx_u32 m[2]; int i;
  Picked(m);
  m[k >> 5] ^= (gx_u32)1 << (k & 31);
  selMask[0] = m[0]; selMask[1] = m[1];
  if (m[k >> 5] & ((gx_u32)1 << (k & 31))) selBox = k;
  else for (selBox = -1, i = 0; i < GX_MAX_BOXES; i++) if (m[i >> 5] & ((gx_u32)1 << (i & 31))) selBox = i;
}

/* ---- master view and the sorter ------------------------------------------------------------------- */

static void LeaveMaster(void) {
  gx_u32 back = savedCur;
  if (!mview.open) return;
  editBox = -1; selBox = -1;
  if (gx_deck_mv_close(deck, &mview) != GX_OK) SysBeep();
  cur = back < deck->nslides ? back : 0; top = 0; dirty = 1; EffStale();
}
static void SetView(int how) {                 /* 0 normal, 1 sorter, 2 master, 3 notes page */
  if (!deck || showWindow) return;
  StopEdit(); selBox = -1; drawTable = 0;
  if (how != 2) LeaveMaster();
  sorter = how == 1; notesPage = how == 3;
  if (how == 2 && !mview.open) {
    MarkDeck(); savedCur = cur;                    /* one undo step for the whole visit */
    if (gx_deck_mv_open(deck, &mview) != GX_OK) SysBeep(); else { cur = 0; top = 0; }
  }
  EffStale(); RedrawWindow();
}

static void SorterCell(gx_u32 i, Rect *r) {
  Rect port; int w, h, k = (int)(i - top);
  GetPortRect(&port);
  w = (port.h2 - port.h1) / SORT_COLS; h = (port.v2 - port.v1 - 12) / SORT_ROWS;
  SetRect(r, (k % SORT_COLS) * w + 6, (k / SORT_COLS) * h + 3, (k % SORT_COLS) * w + w - 6, (k / SORT_COLS) * h + h - 9);
}
static void SorterLabel(gx_u32 i, const Rect *r) {
  char t[24]; int n = sprintf(t, "%lu%s", (unsigned long)(i + 1), gx_props_u8(&deck->slides[i].p, SL_HIDDEN, 0) ? " (hidden)" : "");
  UseFont(0, 0);
  MoveTo(r->h1 + 2, r->v2 + 8); DrawText((Pointer)t, n);
}
static void SorterFrame(Rect r) { InsetRect(&r, -3, -2); SetPenSize(2, 1); FrameRect(&r); SetPenSize(1, 1); }
static void SorterSelect(gx_u32 i) {
  Rect r;
  if (i == cur) return;
  if (message || i < top || i >= top + SORT_COLS * SORT_ROWS) { cur = i; RedrawWindow(); return; }
  StartDrawing(docWindow); curFont = -1;
  SorterCell(cur, &r); SetSolidPenPat(15); SorterFrame(r); SetSolidPenPat(0); SorterLabel(cur, &r);
  cur = i; SorterCell(cur, &r); SorterFrame(r);
}
static void DrawSorter(void) {
  gx_u32 i; Rect r, port; char t[24]; int n;
  GetPortRect(&port);
  while (cur < top) top -= SORT_COLS > top ? top : SORT_COLS;
  while (cur >= top + SORT_COLS * SORT_ROWS) top += SORT_COLS;
  EraseRect(&port);
  for (i = top; i < deck->nslides && i < top + SORT_COLS * SORT_ROWS; i++) {
    int hidden = gx_props_u8(&deck->slides[i].p, SL_HIDDEN, 0);
    SorterCell(i, &r);
    ClipRect(&r); DrawSlideAt(i, &r, 0, 0, 1); ClipRect(&port);
    FrameRect(&r);
    if (hidden) { MoveTo(r.h1, r.v1); LineTo(r.h2, r.v2); }
    SorterLabel(i, &r);
    if (i == cur) SorterFrame(r);
  }
  n = sprintf(t, "%lu slides", (unsigned long)deck->nslides);
  MoveTo(port.h2 - 100, port.v2 - 3); DrawText((Pointer)t, n);
}
static void SorterClick(Point p, int clicks) {
  gx_u32 i, from; Rect r; Point q;
  for (i = top; i < deck->nslides && i < top + SORT_COLS * SORT_ROWS; i++) {
    SorterCell(i, &r);
    if (!PtInRect(&p, &r)) continue;
    if (i == cur && clicks == 2) { SetView(0); return; }
    from = i; SorterSelect(i);
    q = p;
    StartDrawing(docWindow);
    while (StillDown(0)) GetMouse(&q);                  /* dragged onto another: it moves there */
    for (i = top; i < deck->nslides && i < top + SORT_COLS * SORT_ROWS; i++) {
      SorterCell(i, &r);
      if (i != from && PtInRect(&q, &r)) { gx_u32 n = (i > from ? i - from : from - i) + 1; MarkSlides(i < from ? i : from, (long)n, n); if (gx_deck_move_slide(deck, from, i) == GX_OK) { cur = i; dirty = 1; RedrawWindow(); } break; }
    }
    return;
  }
}

static void HideSlide(void) {
  gx_u8 one = 1; gx_slide *s;
  if (!deck || mview.open || cur >= deck->nslides) { SysBeep(); return; }
  Mark(); s = &deck->slides[cur];
  if (gx_props_u8(&s->p, SL_HIDDEN, 0)) gx_props_del(&s->p, SL_HIDDEN); else gx_props_set(&s->p, SL_HIDDEN, &one, 1);
  Redo_All();
}

/* ---- layouts and placeholders ---------------------------------------------------------------------- */

static const char *layNames[32];
static int PickLayout(const char *title) {
  int i, n = deck->nlayouts > 24 ? 24 : (int)deck->nlayouts;
  for (i = 0; i < n; i++) layNames[i] = gx_deck_layout_name(deck, (gx_u32)i);
  return Pick(title, layNames, n, 0);
}
static void NewFromLayout(void) {
  int i; gx_u32 at;
  if (!deck || mview.open) { SysBeep(); return; }
  if ((i = PickLayout("New slide with layout:")) < 0) return;
  at = deck->nslides ? cur + 1 : 0;
  MarkSlides(at, 0, 1);
  if (gx_deck_add_slide(deck, deck->layouts[i].oid, at, NULL) == GX_OK) Changed(at); else SysBeep();
}
static void Layouts(void) {
  static const char *const what[] = { "Insert Layout...", "Rename Layout...", "Delete Layout" };
  static char name[FIND_MAX + 1]; int op, i, rc = GX_OK, on;
  if (!deck) return;
  if (!mview.open) SetView(2);
  if ((op = Pick("Layouts", what, 3, 0)) < 0) return;
  on = cur >= 1 && cur + 2 < deck->nslides ? (int)cur - 1 : -1;       /* the layout page we are on */
  if (op && on < 0) { Ask("Choose a layout page first.", "OK", NULL); return; }
  name[0] = 0;
  if (op == 1) { strncpy(name, gx_deck_layout_name(deck, (gx_u32)on), FIND_MAX); name[FIND_MAX] = 0; }
  if (op < 2 && !AskText("Layout name:", name)) return;
  StopEdit(); selBox = -1;
  gx_deck_mv_close(deck, &mview);
  if (op == 0) { i = gx_deck_insert_layout(deck, name); if (i < 0) rc = i; else on = i; }
  else if (op == 1) rc = gx_deck_rename_layout(deck, (gx_u32)on, name);
  else rc = gx_deck_delete_layout(deck, (gx_u32)on);
  gx_deck_mv_open(deck, &mview);
  cur = (gx_u32)(on + 1); if (cur >= deck->nslides) cur = 0;
  if (op == 2 && rc == GX_OK) cur = 0;
  Redo_All();
  if (rc == GX_E_LIMIT && op == 2) Ask("Slides still use that layout.", "OK", NULL); else if (rc != GX_OK) SysBeep();
}
static void Placeholder(void) {
  static const char *const what[] = { "Title", "Subtitle", "Content", "Text", "Picture", "Table" };
  static const gx_u8 role[] = { GR_TITLE, GR_SUBTITLE, GR_BODY, GR_TEXT, GR_IMAGE, GR_TABLEPH };
  int i; gx_box *b = NULL; gx_u8 kind;
  if (!deck || !mview.open || cur < 1 || cur + 2 >= deck->nslides) { Ask("Placeholders go on a layout page.", "OK", NULL); return; }
  if ((i = Pick("Insert placeholder:", what, 6, 2)) < 0) return;
  kind = role[i] == GR_TABLEPH ? GB_TABLE : role[i] == GR_IMAGE ? GB_RECT : GB_TEXT;
  if (gx_deck_add_box(deck, &deck->slides[cur], kind, 960, 1200, (gx_u16)(deck->sw - 1920), 1200, &b) != GX_OK) { SysBeep(); return; }
  b->role = role[i];
  if (kind == GB_RECT) { b->line = 0; b->linew = 1; }
  else gx_story_set_utf8(gx_deck_box_story(deck, b), kind == GB_TABLE ? "Table\t\n\t" : what[i], (gx_u32)strlen(kind == GB_TABLE ? "Table\t\n\t" : what[i]));
  StopEdit(); selBox = (int)deck->slides[cur].nboxes - 1; Redo_All();
}

/* ---- design ---------------------------------------------------------------------------------------- */

static void Theme(int item) {
  int i = -1, rc = GX_OK;
  if (!deck) return;
  LeaveMaster();
  switch (item) {
    case dsn_Theme:   i = Pick("Theme:", gx_theme_names, GX_NTHEMES, gx_props_u8(&deck->p, DP_THEME, 0)); break;
    case dsn_Variant: i = Pick("Variant:", gx_variant_names, GX_NVARIANTS, gx_props_u8(&deck->p, DP_VARIANT, 0)); break;
    case dsn_Colors:  i = Pick("Colour scheme:", gx_colors_names, GX_NCOLORSETS, gx_props_u8(&deck->p, DP_COLORS, 0)); break;
    case dsn_Fonts:   i = Pick("Font scheme (headings / text):", gx_fonts_names, GX_NFONTSETS, gx_props_u8(&deck->p, DP_FONTS, 0)); break;
    case dsn_Effects: i = Pick("Effects for shapes:", gx_effect_names, GX_NEFFECTS, gx_props_u8(&deck->p, DP_EFFECT, 0)); break;
    case dsn_BgStyle: i = Pick("Background style:", gx_bgstyle_names, GX_NBGSTYLES, gx_props_u8(&deck->p, DP_BGSTYLE, 0)); break;
    default: break;
  }
  if (i < 0) { RedrawWindow(); return; }
  MarkDeck();
  if (item == dsn_Theme) rc = gx_deck_theme(deck, i);
  else if (item == dsn_Variant) rc = gx_deck_variant(deck, i);
  else if (item == dsn_Colors) rc = gx_deck_colors(deck, i);
  else if (item == dsn_Fonts) rc = gx_deck_fonts(deck, i);
  else if (item == dsn_Effects) gx_deck_effect(deck, i);
  else gx_deck_bg_style(deck, i);
  if (rc != GX_OK) SysBeep();
  Redo_All();
}

static void FormatBackground(void) {
  static const char *const fills[] = { "Theme background", "Solid", "Gradient", "Pattern" };
  static const char *const where[] = { "This slide", "All slides" };
  gx_bg bg; int own, all;
  if (!deck || cur >= deck->nslides) return;
  LeaveMaster();
  own = gx_deck_bg_get(deck, &deck->slides[cur], &bg);
  nfld = 0;
  FormField("Fill", fills, 4, own ? bg.kind : 0, NULL);
  FormField("Colour", hueNames, 16, HueOf(bg.c1), NULL);
  FormField("Second colour", hueNames, 16, HueOf(bg.c2), NULL);
  FormField("Apply to", where, 2, 0, NULL);
  if (!RunForm()) return;
  all = fld[3].v;
  if (all) MarkDeck(); else Mark();
  if (fld[0].v) { bg.kind = (gx_u8)fld[0].v; bg.c1 = (gx_u8)HueIndex(fld[1].v); bg.c2 = (gx_u8)HueIndex(fld[2].v); }
  gx_deck_bg_set(deck, all ? NULL : &deck->slides[cur], fld[0].v ? &bg : NULL);
  Redo_All();
}

static void HideGraphics(void) {
  gx_u8 one = 1; gx_slide *s;
  if (!deck || mview.open || cur >= deck->nslides) { SysBeep(); return; }
  Mark(); s = &deck->slides[cur];
  if (gx_props_u8(&s->p, SL_HIDEBG, 0)) gx_props_del(&s->p, SL_HIDEBG); else gx_props_set(&s->p, SL_HIDEBG, &one, 1);
  Redo_All();
}

static void SlideSize(void) {
  static const char *const kinds[] = { "On-screen 4:3", "Widescreen 16:9", "Widescreen 16:10", "Letter paper", "A4 paper", "Custom" };
  static const gx_u16 ws[5] = { 5760, 7680, 5760, 6336, 6736 }, hs[5] = { 4320, 4320, 3600, 4896, 4764 };
  int i; long w, h;
  if (!deck) return;
  LeaveMaster();
  for (i = 0; i < 5 && (ws[i] != deck->sw || hs[i] != deck->sh); i++) ;
  nfld = 0;
  FormField("Size", kinds, 6, i, NULL);
  FormField("Width (inches)", NULL, 0, 0, NULL); ShowInches(deck->sw, fld[1].s);
  FormField("Height (inches)", NULL, 0, 0, NULL); ShowInches(deck->sh, fld[2].s);
  if (!RunForm()) return;
  w = fld[0].v < 5 ? (long)ws[fld[0].v] : Inches(fld[1].s);
  h = fld[0].v < 5 ? (long)hs[fld[0].v] : Inches(fld[2].s);
  MarkDeck();
  if (w > 65535L || h > 65535L || gx_deck_set_size(deck, (gx_u16)w, (gx_u16)h) != GX_OK) Ask("A side is 1 to 28 inches.", "OK", NULL);
  Redo_All();
}

static void Handouts(void) {
  static const char *const per[] = { "1 slide per page", "2 slides per page", "3 slides per page", "4 slides per page", "6 slides per page", "9 slides per page" };
  static const gx_u8 n[] = { 1, 2, 3, 4, 6, 9 };
  int i;
  if (!deck || (i = Pick("Handout master:", per, 6, 4)) < 0) return;
  if (!mview.open) SetView(2);
  gx_props_set(&deck->p, DP_PERPAGE, &n[i], 1);
  cur = deck->nslides - 1; Redo_All();
}

static void Properties(void) {
  static const char *const names[] = { "Title", "Subject", "Author", "Keywords", "Comments" };
  static const gx_u8 ids[] = { DP_TITLE, DP_SUBJECT, DP_AUTHOR, DP_KEYWORDS, DP_COMMENTS };
  static char count[40]; static const char *countOpt[1];
  int i, hidden = 0; gx_u32 k;
  if (!deck) return;
  LeaveMaster();
  nfld = 0;
  for (i = 0; i < 5; i++) {
    gx_u32 n; const gx_u8 *v = gx_props_get(&deck->p, ids[i], &n);
    FormField(names[i], NULL, 0, 0, NULL);
    if (v) { if (n > sizeof fld[i].s - 1) n = sizeof fld[i].s - 1; memcpy(fld[i].s, v, (size_t)n); fld[i].s[n] = 0; }
  }
  for (k = 0; k < deck->nslides; k++) hidden += gx_props_u8(&deck->slides[k].p, SL_HIDDEN, 0) ? 1 : 0;
  sprintf(count, "%lu (%d hidden)", (unsigned long)deck->nslides, hidden);
  countOpt[0] = count;
  FormField("Slides", countOpt, 1, 0, NULL);
  if (!RunForm()) return;
  MarkDeck();
  for (i = 0; i < 5; i++) if (fld[i].s[0]) gx_props_set(&deck->p, ids[i], fld[i].s, (gx_u32)strlen(fld[i].s)); else gx_props_del(&deck->p, ids[i]);
  Redo_All();
}

/* ---- arranging ------------------------------------------------------------------------------------- */

static void AlignObjects(void) {
  static const char *const how[] = { "Align Left", "Align Center", "Align Right", "Align Top", "Align Middle", "Align Bottom", "Distribute Horizontally", "Distribute Vertically" };
  gx_u32 m[2]; int i;
  if (!SelBox()) { Ask("Select objects first (Shift-click for more).", "OK", NULL); return; }
  Picked(m);
  if ((i = Pick("One object aligns to the slide.", how, 8, 0)) < 0) return;
  Mark();
  if (gx_deck_align(deck, &deck->slides[cur], m, i) != GX_OK) SysBeep();
  dirty = 1; RedrawWindow();
}

/* ---- text ------------------------------------------------------------------------------------------ */

/* the bytes a command formats: the selection, or all of the text */
static gx_story *Chosen(gx_u32 *lo, gx_u32 *hi) {
  gx_story *st = Target(lo, hi, 0);
  if (!st || *lo >= *hi) return NULL;
  if (EditStory() == st && EditBox()->kind == GB_TABLE) {
    int r0, c0, r1, c1; gx_dtab_cell_at(st, *lo, &r0, &c0); gx_dtab_cell_at(st, *hi, &r1, &c1);
    if (r0 != r1 || c0 != c1) return NULL;
  }
  return st;
}
static void Effects(void) {
  static const char *const what[] = { "Superscript", "Subscript", "All Caps", "Small Caps", "No Caps", "Spacing: Very Tight", "Spacing: Tight", "Spacing: Normal", "Spacing: Loose", "Spacing: Very Loose" };
  static const int sp[] = { -16, -8, 0, 16, 32 };
  gx_u32 lo, hi; gx_story *st; int i; gx_u8 v;
  if (!EditStory() && !SelBox()) { SysBeep(); return; }
  if ((i = Pick("Text effects:", what, 10, 0)) < 0) return;
  if (!(st = Chosen(&lo, &hi))) { SysBeep(); return; }
  if (i < 2) { gx_u8 f = EffAt(st, lo)->face, bit = i ? GF_SUB : GF_SUPER; v = (gx_u8)((f & ~(GF_SUPER | GF_SUB)) | ((f & bit) ? 0 : bit)); CharFormat(st, lo, hi, GP_FACE, &v, 1); }
  else if (i < 5) { v = (gx_u8)(i == 2 ? 1 : i == 3 ? 2 : 0); CharFormat(st, lo, hi, GP_CAPS, &v, 1); }
  else { v = (gx_u8)sp[i - 5]; CharFormat(st, lo, hi, GP_SPACING, &v, 1); }
  Redo_All();
}
static void ChangeCase(void) {
  static const char *const what[] = { "Sentence case.", "lowercase", "UPPERCASE", "Capitalize Each Word", "tOGGLE cASE" };
  static const int mode[] = { GX_CASE_SENTENCE, GX_CASE_LOWER, GX_CASE_UPPER, GX_CASE_TITLE, GX_CASE_TOGGLE };
  gx_u32 lo, hi; gx_story *st; int i;
  if (!EditStory() && !SelBox()) { SysBeep(); return; }
  if ((i = Pick("Change case:", what, 5, 0)) < 0) return;
  if (!(st = Chosen(&lo, &hi))) { SysBeep(); return; }
  if (gx_story_change_case(st, lo, hi - lo, mode[i]) != GX_OK) SysBeep();
  Redo_All();
}
static void ClearFormatting(void) {
  static const gx_u8 ids[] = { GP_FONT, GP_SIZE, GP_FACE, GP_COLOR, GP_BG, GP_CAPS, GP_SPACING };
  gx_u32 lo, hi; gx_story *st = Chosen(&lo, &hi); int i, any = 0;
  if (!st) { SysBeep(); return; }
  for (i = 0; i < 7; i++) if (gx_story_format(st, lo, hi - lo, ids[i], NULL, 0) == GX_OK) { if (any) gx_story_undo_join(st); any = 1; }
  Redo_All();
}

/* one level deeper (+1) or out (-1), for every paragraph touched */
static void Level(int dir) {
  gx_u32 lo, hi, off, ps = 0, pi; gx_story *st = Target(&lo, &hi, 1); int any = 0;
  if (!st || !st->tlen) { SysBeep(); return; }
  off = lo;
  do {
    gx_eff e; gx_u8 v[2];
    pi = gx_story_par_index(st, off, &ps);
    gx_eff_par(&deck->c, st, off, &e);
    if (e.list) {
      int l = (int)e.level + dir;
      v[0] = e.list; v[1] = (gx_u8)(l < 0 ? 0 : l > 8 ? 8 : l);
      if (gx_story_par_prop(st, off, GP_LIST, v, 2) != GX_OK) break;
    } else {
      int ind = e.indent_l + dir * GX_LIST_INDENT;
      if (ind < 0) ind = 0;
      v[0] = (gx_u8)ind; v[1] = (gx_u8)(ind >> 8);
      if (gx_story_par_prop(st, off, GP_INDENT_L, v, 2) != GX_OK) break;
    }
    if (any) gx_story_undo_join(st);
    any = 1;
    off = ps + st->pars[pi].len;
  } while (off < hi && off < st->tlen);
  TextChanged(); RedrawWindow();
}

static void ParWordAll(gx_u8 id, long v) { gx_u8 b[2]; b[0] = (gx_u8)v; b[1] = (gx_u8)(v >> 8); ParFormat(id, b, 2); }
static void Paragraph(void) {
  static const char *const align[] = { "Left", "Center", "Right", "Justify" };
  static const char *const space[] = { "0.8 lines", "Single", "1.15 lines", "1.5 lines", "Double" };
  static const int pct[] = { 80, 100, 115, 150, 200 };
  gx_story *st = EditStory(); gx_eff e; int i, li;
  if (!st) { gx_box *b = SelBox(); st = b ? gx_deck_box_story(deck, b) : NULL; }
  if (!st || !st->tlen || (CurBox() && CurBox()->kind == GB_TABLE)) { SysBeep(); return; }
  gx_eff_par(&deck->c, st, EditStory() ? SelLo() : 0, &e);
  li = e.indent_l - (e.list ? GX_LIST_INDENT * (e.level + 1) : 0);
  for (i = 4; i > 0 && pct[i] > (int)e.line_pct; i--) ;
  nfld = 0;
  FormField("Alignment", align, 4, e.align, NULL);
  FormField("Left indent (inches)", NULL, 0, 0, NULL); ShowInches(li, fld[1].s);
  FormField("Right indent (inches)", NULL, 0, 0, NULL); ShowInches(e.indent_r, fld[2].s);
  FormField("First line (inches)", NULL, 0, 0, NULL); ShowInches(e.indent_first, fld[3].s);
  FormField("Space before (inches)", NULL, 0, 0, NULL); ShowInches(e.space_before, fld[4].s);
  FormField("Space after (inches)", NULL, 0, 0, NULL); ShowInches(e.space_after, fld[5].s);
  FormField("Line spacing", space, 5, i, NULL);
  if (!RunForm()) return;
  { gx_u8 v = (gx_u8)fld[0].v; ParFormat(GP_ALIGN, &v, 1); }
  for (i = 1; i <= 5; i++) {
    long v = Hundredths(fld[i].s) * 576L / 100L;
    if (v < (i == 3 ? -1600 : 0)) v = i == 3 ? -1600 : 0;
    if (v > 1600) v = 1600;
    ParWordAll((gx_u8)(i == 1 ? GP_INDENT_L : i == 2 ? GP_INDENT_R : i == 3 ? GP_INDENT_FIRST : i == 4 ? GP_SPACE_BEFORE : GP_SPACE_AFTER), v);
  }
  ParWordAll(GP_LINE_SPACING, pct[fld[6].v]);
  RedrawWindow();
}

static void Tabs(void) {
  static const char *const kinds[] = { "Left", "Center", "Right", "Decimal" };
  static const char *const names[] = { "Stop 1 (inches)", "  aligned", "Stop 2 (inches)", "  aligned", "Stop 3 (inches)", "  aligned", "Stop 4 (inches)", "  aligned" };
  gx_story *st = EditStory(); gx_eff e; int i, n = 0; static gx_u8 v[12];
  if (!st) { gx_box *b = SelBox(); st = b ? gx_deck_box_story(deck, b) : NULL; }
  if (!st || !st->tlen) { SysBeep(); return; }
  gx_eff_par(&deck->c, st, EditStory() ? SelLo() : 0, &e);
  nfld = 0;
  for (i = 0; i < 4; i++) {
    int has = i < (int)e.tabn;
    FormField(names[i * 2], NULL, 0, 0, NULL);
    if (has) ShowInches((long)(unsigned)(e.tabs[i * 3] | (e.tabs[i * 3 + 1] << 8)), fld[i * 2].s);
    FormField(names[i * 2 + 1], kinds, 4, has ? e.tabs[i * 3 + 2] : 0, NULL);
  }
  if (!RunForm()) return;
  { int last = 0, k;                          /* in rising order, empty ones dropped */
    for (k = 0; k < 4; k++) {
      int best = -1; long at = 100000L;
      for (i = 0; i < 4; i++) { long p = Hundredths(fld[i * 2].s) * 576L / 100L; if (p > last && p < at) { at = p; best = i; } }
      if (best < 0 || at > 16000) break;
      v[n * 3] = (gx_u8)at; v[n * 3 + 1] = (gx_u8)(at >> 8); v[n * 3 + 2] = (gx_u8)fld[best * 2 + 1].v; n++;
      last = (int)at;
    } }
  ParFormat(GP_TABS, n ? v : NULL, (gx_u32)n * 3);
  RedrawWindow();
}

/* resize-to-fit boxes take the height of their text */
static void FitShape(gx_box *b) {
  gx_story *st; Rect r; long h; int pct = viewPct;
  LayStale();
  if (!b || b == &notesBox || b->kind != GB_TEXT || gx_props_u8(&b->p, BX_AUTOFIT, 0) != 2) return;
  if (!(st = gx_deck_box_story(deck, b)) || !docWindow) return;
  StartDrawing(docWindow);
  BoxRect(b, &stage, &r);
  viewPct = ZoomFor(&stage); curFont = -1; UseFont(0, 0); EffStale();
  if (LayBox(b, st, &r)) {
    h = (long)(textHigh + Margin(b, BX_MT, 1, &r, 1) + Margin(b, BX_MB, 1, &r, 1) + 2) * (long)deck->sh / (long)(stage.v2 - stage.v1);
    b->h = (gx_u16)(h < 150 ? 150 : h > 30000L ? 30000L : h);
  }
  viewPct = pct;
}

static void PutInches(gx_box *b, gx_u8 id, const char *s) {
  gx_u8 v[2]; long u = Inches(s);
  v[0] = (gx_u8)u; v[1] = (gx_u8)(u >> 8);
  if (s[0]) gx_props_set(&b->p, id, v, 2); else gx_props_del(&b->p, id);
}
static void TextBoxOptions(void) {
  static const char *const anchor3[] = { "Top", "Middle", "Bottom" };
  static const char *const fit[] = { "Do not autofit", "Shrink text on overflow", "Resize shape to fit text" };
  static const char *const cols[] = { "One", "Two", "Three" };
  static const char *const names[] = { "Left margin (inches)", "Top margin (inches)", "Right margin (inches)", "Bottom margin (inches)" };
  static const gx_u8 ids[] = { BX_ML, BX_MT, BX_MR, BX_MB };
  gx_box *b = CurBox(); int i; gx_u8 v;
  if (!b || b->kind != GB_TEXT) { Ask("Select a text box first.", "OK", NULL); return; }
  nfld = 0;
  FormField("Vertical alignment", anchor3, 3, gx_props_u8(&b->p, BX_VALIGN, 0), NULL);
  for (i = 0; i < 4; i++) {
    gx_u32 n; const gx_u8 *p = gx_props_get(&b->p, ids[i], &n);
    FormField(names[i], NULL, 0, 0, NULL);
    if (p && n >= 2) ShowInches((long)(p[0] | (p[1] << 8)), fld[nfld - 1].s);
  }
  FormField("Wrap text in shape", noYes, 2, !gx_props_u8(&b->p, BX_NOWRAP, 0), NULL);
  FormField("Autofit", fit, 3, gx_props_u8(&b->p, BX_AUTOFIT, 0), NULL);
  FormField("Columns", cols, 3, gx_props_u8(&b->p, BX_COLS, 1) - 1, NULL);
  if (!RunForm()) return;
  Mark(); b = CurBox(); if (!b) return;
  v = (gx_u8)fld[0].v; gx_props_set(&b->p, BX_VALIGN, &v, 1);
  for (i = 0; i < 4; i++) PutInches(b, ids[i], fld[1 + i].s);
  v = (gx_u8)!fld[5].v; gx_props_set(&b->p, BX_NOWRAP, &v, 1);
  v = (gx_u8)fld[6].v; gx_props_set(&b->p, BX_AUTOFIT, &v, 1);
  v = (gx_u8)(fld[7].v + 1); gx_props_set(&b->p, BX_COLS, &v, 1);
  FitShape(b);
  Redo_All();
}

/* a new text box holding what the caller puts in, with the caret in it */
static void InsertHere(const gx_u8 *t, gx_u32 n) {
  gx_story *st;
  if (!EditStory()) AddTextBox();
  if ((st = EditStory()) != NULL) { InsertBytes(st, t, n); RedrawText(); }
}

/* Mac Roman's marks and letters beyond ASCII, then the emoji this machine can show: typed faces. */
static const char *const faces[] = { ":-)", ":-(", ";-)", ":-D", ":-P", ":-O", "<3", "(y)" };
#define SYM_COLS 16
static void SymbolContents(void) {
  int i; char c;
  for (i = 0; i <= 0xD8 - 128; i++) { c = (char)(128 + i);          /* Geneva has no glyphs past here */ MoveTo(12 + (i % SYM_COLS) * 22, 14 + (i / SYM_COLS) * 12); DrawChar(c); }
  for (i = 0; i < 8; i++) { MoveTo(12 + i * 44, 114); DrawText((Pointer)faces[i], (int)strlen(faces[i])); }
}
static void Symbol(void) {
  GrafPortPtr win; Point p; int c, got = -1, face = -1; gx_u8 one;
  if (!deck || cur >= deck->nslides) return;
  win = PopWindow(376, 122, (VoidProcPtr)SymbolContents);
  if (!win) return;
  SymbolContents();
  for (;;) {
    c = PopEvent(win, &p);
    if (c == 0x1B) break;
    if (c != -1) continue;
    if (p.v >= 4 && p.v < 100 && p.h >= 8 && (p.h - 8) / 22 < SYM_COLS) got = 128 + (p.v - 4) / 12 * SYM_COLS + (p.h - 8) / 22;
    else if (p.v >= 104 && p.h >= 8 && (p.h - 8) / 44 < 8) face = (p.h - 8) / 44;
    else continue;
    break;
  }
  PopClose(win);
  RedrawWindow();
  if (got >= 0 && got <= 0xD8) { one = (gx_u8)got; InsertHere(&one, 1); }
  else if (face >= 0) InsertHere((const gx_u8 *)faces[face], (gx_u32)strlen(faces[face]));
}

/* ---- hyperlinks ------------------------------------------------------------------------------------ */

static void Hyperlink(void) {
  static const char *const what[] = { "Web or file address...", "A slide in this deck...", "Next slide", "Previous slide", "First slide", "Last slide", "End show", "Remove link" };
  static char url[FIND_MAX + 1]; static gx_u8 v[FIND_MAX + 2]; static char num[8];
  int i, k; gx_u32 n = 1, lo, hi; gx_story *st = EditStory(); gx_box *b = SelBox();
  if (!deck || mview.open) { SysBeep(); return; }
  if (!(st && anchor != caret && EditBox()->kind != GB_TABLE) && !b) { Ask("Select some text or an object first.", "OK", NULL); return; }
  if ((i = Pick("Link to:", what, 8, 0)) < 0) return;
  if (i == 0) {
    if (!AskText("Address:", url) || !url[0]) return;
    v[0] = GLK_URL; n = 1 + (gx_u32)strlen(url); memcpy(v + 1, url, strlen(url));
  } else if (i == 1) {
    sprintf(num, "%lu", (unsigned long)(cur + 1));
    if (!AskText("Slide number:", num)) return;
    k = (int)(Hundredths(num) / 100) - 1;
    if (k < 0 || (gx_u32)k >= deck->nslides) { SysBeep(); return; }
    v[0] = GLK_SLIDE; n = 5; { gx_u32 o = deck->slides[k].oid; v[1] = (gx_u8)o; v[2] = (gx_u8)(o >> 8); v[3] = (gx_u8)(o >> 16); v[4] = (gx_u8)(o >> 24); }
  } else v[0] = (gx_u8)(GLK_NEXT + (i - 2));
  if (st && anchor != caret) {
    lo = SelLo(); hi = SelHi(); MarkText();
    if (gx_story_format(st, lo, hi - lo, GP_LINK, i == 7 ? NULL : v, i == 7 ? 0 : n) != GX_OK) SysBeep();
  } else {
    Mark(); b = SelBox();
    if (i == 7) gx_props_del(&b->p, BX_LINK); else gx_props_set(&b->p, BX_LINK, v, n);
  }
  Redo_All();
}

/* ---- tables ---------------------------------------------------------------------------------------- */

/* the table worked on, and the cell the caret is in (0, 0 for a selected table) */
static gx_box *TableBox(int *r0, int *c0, int *r1, int *c1) {
  gx_box *b = CurBox(); gx_story *st; int r, c, ar, ac;
  if (!b || b->kind != GB_TABLE || !(st = gx_deck_box_story(deck, b))) { Ask("Click in a table first.", "OK", NULL); return NULL; }
  r = c = ar = ac = 0;
  if (editBox >= 0) { gx_dtab_cell_at(st, caret, &r, &c); gx_dtab_cell_at(st, anchor, &ar, &ac); }
  if (r0) { *r0 = ar < r ? ar : r; *r1 = ar < r ? r : ar; *c0 = ac < c ? ac : c; *c1 = ac < c ? c : ac; }
  return b;
}
static void TableDone(int rc) {
  gx_story *st;
  if (rc != GX_OK) SysBeep();
  st = EditStory();
  if (st) { if (caret > CaretMax(st)) caret = CaretMax(st); anchor = caret; }
  textMarked = 0;
  Redo_All();
}
static void TableCommand(int item) {
  static const char *const split[] = { "Into two columns", "Into two rows" };
  static const char *const fills[] = { "From the style", "Black", "Navy", "Olive", "Gray", "Maroon", "Purple", "Orange", "Pink", "Green", "Teal", "Lime", "Aqua", "Silver", "Sky", "Cream", "White" };
  static const char *const edges[] = { "All", "None", "Top and bottom", "Top", "Bottom", "Left", "Right", "Left and right" };
  static const gx_u8 edge[] = { 15, 0, GX_EDGE_TOP | GX_EDGE_BOTTOM, GX_EDGE_TOP, GX_EDGE_BOTTOM, GX_EDGE_LEFT, GX_EDGE_RIGHT, GX_EDGE_LEFT | GX_EDGE_RIGHT };
  static const char *const ha[] = { "Left", "Center", "Right" };
  static const char *const va[] = { "Top", "Middle", "Bottom" };
  static const char *const opts[] = { "Header row", "Total row", "Banded rows", "First column", "Last column", "Banded columns" };
  int r0, c0, r1, c1, i, r, c, rc = GX_OK; gx_box *b;
  if (!deck || cur >= deck->nslides) return;
  if (!(b = TableBox(&r0, &c0, &r1, &c1))) return;
  if (gx_dtab_get(deck, b, &dt)) { SysBeep(); return; }
  switch (item) {
    case tbl_Style:
      if ((i = Pick("Table style:", gx_dt_style_names, GX_DT_NSTYLES, dt.style)) < 0) return;
      Mark(); b = TableBox(0, 0, 0, 0); gx_dtab_get(deck, b, &dt); dt.style = (gx_u8)i; rc = gx_dtab_put(b, &dt); break;
    case tbl_Options:
      nfld = 0;
      for (i = 0; i < 6; i++) FormField(opts[i], noYes, 2, (dt.opts >> i) & 1, NULL);
      if (!RunForm()) return;
      Mark(); b = TableBox(0, 0, 0, 0); gx_dtab_get(deck, b, &dt);
      for (dt.opts = 0, i = 0; i < 6; i++) if (fld[i].v) dt.opts |= (gx_u8)(1 << i);
      rc = gx_dtab_put(b, &dt); break;
    case tbl_RowAbove: case tbl_RowBelow:
      Mark(); b = TableBox(0, 0, 0, 0); rc = gx_dtab_insert_row(deck, b, item == tbl_RowAbove ? r0 : r1 + 1); break;
    case tbl_ColLeft: case tbl_ColRight:
      Mark(); b = TableBox(0, 0, 0, 0); rc = gx_dtab_insert_col(deck, b, item == tbl_ColLeft ? c0 : c1 + 1); break;
    case tbl_DelRow: case tbl_DelCol:
      Mark(); b = TableBox(0, 0, 0, 0); caret = anchor = 0;
      for (i = item == tbl_DelRow ? r1 - r0 : c1 - c0; i >= 0 && rc == GX_OK; i--) rc = item == tbl_DelRow ? gx_dtab_delete_row(deck, b, r0) : gx_dtab_delete_col(deck, b, c0);
      break;
    case tbl_Merge:
      Mark(); b = TableBox(0, 0, 0, 0);
      if (r0 == r1 && c0 == c1) { c1 = c0 + (dt.c[r0][c0].cs ? dt.c[r0][c0].cs : 1); r1 = r0; }          /* nothing selected: with the next cell */
      caret = anchor = 0;
      rc = gx_dtab_merge(deck, b, r0, c0, r1, c1); break;
    case tbl_Split:
      if ((i = Pick("Split this cell:", split, 2, 0)) < 0) return;
      Mark(); b = TableBox(0, 0, 0, 0); caret = anchor = 0; rc = gx_dtab_split(deck, b, r0, c0, i); break;
    case tbl_DistRows: case tbl_DistCols:
      Mark(); b = TableBox(0, 0, 0, 0); gx_dtab_get(deck, b, &dt); gx_dtab_distribute(&dt, item == tbl_DistRows, b->h); rc = gx_dtab_put(b, &dt); break;
    case tbl_Size: {
      long sum = 0, w;
      for (c = 0; c < dt.cols; c++) sum += dt.colw[c];
      w = (long)b->w * dt.colw[c0] / sum;
      nfld = 0;
      FormField("Column width (inches)", NULL, 0, 0, NULL); ShowInches(w, fld[0].s);
      FormField("Row height (inches)", NULL, 0, 0, NULL); ShowInches(dt.rowh[r0], fld[1].s);
      if (!RunForm()) return;
      Mark(); b = TableBox(0, 0, 0, 0); gx_dtab_get(deck, b, &dt);
      { long nw = Inches(fld[0].s), total;
        if (nw >= 100 && nw != w) {                          /* the other columns keep their width; the table grows */
          total = (long)b->w - w + nw; if (total > 30000L) total = 30000L;
          for (c = 0; c < dt.cols; c++) dt.colw[c] = (gx_u16)(c == c0 ? nw : (long)b->w * dt.colw[c] / sum);
          b->w = (gx_u16)total;
        }
        dt.rowh[r0] = (gx_u16)Inches(fld[1].s);
      }
      rc = gx_dtab_put(b, &dt); break; }
    case tbl_Cell: {
      const gx_dcell *x = &dt.c[r0][c0];
      for (i = 0; i < 8 && edge[i] != x->borders; i++) ;
      nfld = 0;
      FormField("Fill", fills, 17, x->fill == 255 ? 0 : HueOf(x->fill) + 1, NULL);
      FormField("Borders", edges, 8, i, NULL);
      FormField("Align text", ha, 3, x->halign, NULL);
      FormField("Vertical", va, 3, x->valign, NULL);
      FormField("Margin (pixels)", NULL, 0, 0, NULL); sprintf(fld[4].s, "%u", x->margin);
      if (!RunForm()) return;
      Mark(); b = TableBox(0, 0, 0, 0); gx_dtab_get(deck, b, &dt);
      for (r = r0; r <= r1; r++) for (c = c0; c <= c1; c++) {
        long m = Hundredths(fld[4].s) / 100;
        dt.c[r][c].fill = fld[0].v ? (gx_u8)HueIndex(fld[0].v - 1) : 255;
        dt.c[r][c].borders = edge[fld[1].v];
        dt.c[r][c].halign = (gx_u8)fld[2].v; dt.c[r][c].valign = (gx_u8)fld[3].v;
        dt.c[r][c].margin = (gx_u8)(m < 0 ? 0 : m > 20 ? 20 : m);
      }
      rc = gx_dtab_put(b, &dt); break; }
    default: return;
  }
  TableDone(rc);
}

/* Draw Table: a drag on empty slide makes a table of one cell; a line drawn across a cell splits it. */
static void DrawTableDrag(Point from) {
  Rect o; Point q = from; int k, dh, dv; gx_box *b = NULL; gx_story *st;
  StartDrawing(docWindow);
  SetPenMode(modeXOR); if (Dark()) SetSolidPenPat(15);
  SetRect(&o, from.h, from.v, from.h, from.v); FrameRect(&o);
  while (StillDown(0)) {
    Point p; GetMouse(&p);
    if (p.h == q.h && p.v == q.v) continue;
    FrameRect(&o); q = p;
    SetRect(&o, from.h < q.h ? from.h : q.h, from.v < q.v ? from.v : q.v, from.h < q.h ? q.h : from.h, from.v < q.v ? q.v : from.v);
    FrameRect(&o);
  }
  FrameRect(&o);
  SetPenMode(modeCopy); SetSolidPenPat(0);
  dh = o.h2 - o.h1; dv = o.v2 - o.v1;
  if (dh < 8 && dv < 4) return;
  for (k = (int)deck->slides[cur].nboxes - 1; k >= 0; k--) {
    gx_box *t = &deck->slides[cur].boxes[k]; Rect r; int i;
    if (t->kind != GB_TABLE || !(st = gx_deck_box_story(deck, t))) continue;
    BoxRect(t, &stage, &r);
    WrapTable(t, st, &r);
    for (i = 0; i < nlines; i++) {
      Point mid; int rows, row = lines[i].row, col = lines[i].col; gx_u16 had;
      mid.h = (o.h1 + o.h2) / 2; mid.v = (o.v1 + o.v2) / 2;
      if (lines[i].covered || !PtInRect(&mid, &lines[i].r)) continue;
      rows = dh > dv * 2;                        /* a flat stroke makes a new row, an upright one a column */
      had = dt.rowh[row] ? dt.rowh[row] : (gx_u16)((long)(TEXT_LINE + 1) * deck->sh / (stage.v2 - stage.v1));
      Mark(); t = &deck->slides[cur].boxes[k];
      if (gx_dtab_split(deck, t, row, col, rows) != GX_OK) SysBeep();
      else if (rows) { gx_dtab_get(deck, t, &dt); dt.rowh[row] = dt.rowh[row + 1] = (gx_u16)(had / 2); gx_dtab_put(t, &dt); }
      StopEdit(); Redo_All();
      return;
    }
  }
  Mark();
  if (gx_deck_add_box(deck, &deck->slides[cur], GB_TABLE, (gx_s16)((long)(o.h1 - stage.h1) * deck->sw / (stage.h2 - stage.h1)),
                      (gx_s16)((long)(o.v1 - stage.v1) * deck->sh / (stage.v2 - stage.v1)),
                      (gx_u16)((long)dh * deck->sw / (stage.h2 - stage.h1)), (gx_u16)((long)dv * deck->sh / (stage.v2 - stage.v1)), &b) != GX_OK) { SysBeep(); return; }
  gx_story_set_utf8(gx_deck_box_story(deck, b), "", 0);
  if (gx_dtab_get(deck, b, &dt) == GX_OK) { dt.rowh[0] = b->h; gx_dtab_put(b, &dt); }
  StopEdit(); Redo_All();
}

/* ---- transitions ----------------------------------------------------------------------------------- */

static void EffectOptions(void) {
  static const char *const from[] = { "From right", "From left", "From bottom", "From top" };
  static const char *const split[] = { "Vertical out", "Vertical in", "Horizontal out", "Horizontal in" };
  static const char *const blinds[] = { "Horizontal", "Vertical" };
  static const char *const thruOpt[] = { "Smoothly", "Through black" };
  const char *const *items; int n, i; gx_trans t;
  if (!deck || mview.open || cur >= deck->nslides) return;
  t = deck->slides[cur].tran;
  switch (t.kind) {
    case GT_WIPE: case GT_PUSH: case GT_COVER: case GT_UNCOVER: items = from; n = 4; break;
    case GT_SPLIT: items = split; n = 4; break;
    case GT_BLINDS: items = blinds; n = 2; break;
    case GT_CUT: case GT_FADE: items = thruOpt; n = 2; break;
    default: Ask("Choose a transition first.", "OK", NULL); return;
  }
  if ((i = Pick("Effect options:", items, n, t.dir)) < 0) return;
  t.dir = (gx_u8)i;
  Mark();
  if (gx_deck_set_transition(deck, &deck->slides[cur], &t) != GX_OK) SysBeep();
  dirty = 1; RedrawWindow();
}
static void Timing(void) {
  gx_trans t; gx_u8 one = 1; gx_slide *s; long d, a;
  if (!deck || mview.open || cur >= deck->nslides) return;
  s = &deck->slides[cur]; t = s->tran;
  nfld = 0;
  FormField("Duration (seconds)", NULL, 0, 0, NULL); ShowHundredths((t.duration_ms ? t.duration_ms : 500) / 10, fld[0].s);
  FormField("Advance on click", noYes, 2, !gx_props_u8(&s->p, SL_NOCLICK, 0), NULL);
  FormField("Advance after a time", noYes, 2, t.advance, NULL);
  FormField("  seconds", NULL, 0, 0, NULL); ShowHundredths(t.delay_ms / 10, fld[3].s);
  if (!RunForm()) return;
  Mark(); s = &deck->slides[cur];
  d = Hundredths(fld[0].s) * 10; a = Hundredths(fld[3].s) * 10;
  t.duration_ms = (gx_u16)(d < 0 ? 0 : d > 10000L ? 10000L : d);
  t.advance = (gx_u8)fld[2].v; t.delay_ms = (gx_u16)(a < 0 ? 0 : a > 60000L ? 60000L : a);
  if (fld[1].v) gx_props_del(&s->p, SL_NOCLICK); else gx_props_set(&s->p, SL_NOCLICK, &one, 1);
  /* a slide with no effect can still advance by itself: keep the timing without the effect's check */
  s->tran = t;
  dirty = 1; RedrawWindow();
}
static void ApplyToAll(void) {
  gx_u32 i; gx_trans t; int noclick; gx_u8 one = 1;
  if (!deck || mview.open || cur >= deck->nslides) return;
  MarkDeck();
  t = deck->slides[cur].tran; noclick = gx_props_u8(&deck->slides[cur].p, SL_NOCLICK, 0);
  for (i = 0; i < deck->nslides; i++) {
    deck->slides[i].tran = t;
    if (noclick) gx_props_set(&deck->slides[i].p, SL_NOCLICK, &one, 1); else gx_props_del(&deck->slides[i].p, SL_NOCLICK);
  }
  dirty = 1; RedrawWindow();
}

/* ---- paste special --------------------------------------------------------------------------------- */

static void PasteSpecial(void) {
  static const char *const text[] = { "Formatted text", "Unformatted text", "As a new text box" };
  static const char *const obj[] = { "Keep source formatting", "Use this slide's formatting", "Text only" };
  gx_story *st = EditStory(); int i;
  if (!deck || cur >= deck->nslides) return;
  if (clipText && (st || !clip || textNewer)) {
    if ((i = Pick("Paste the copied text as:", text, 3, 0)) < 0) return;
    if (i == 2 || !st) { StopEdit(); selBox = -1; AddTextBox(); st = EditStory(); if (!st) return; }
    if (i == 1 || EditBox()->kind == GB_TABLE) { PasteText(st, EditBox()->kind == GB_TABLE); return; }
    MarkText();
    DeleteSelection(st);
    if (gx_story_paste_from(st, caret, clipText, 0, clipText->tlen - 1) != GX_OK) { SysBeep(); return; }
    caret += clipText->tlen - 1; anchor = caret; TextChanged(); RedrawWindow();
    return;
  }
  if (!clip) { Ask("Copy something first.", "OK", NULL); return; }
  if (!clip->nslides) return;
  if ((i = Pick(clipIsSlide ? "Paste the copied slide:" : "Paste the copied object:", obj, 3, 0)) < 0) return;
  if (i == 2) {                                  /* its text alone, in a new box */
    gx_u32 k;
    for (k = 0; k < clip->slides[0].nboxes; k++) {
      gx_story *src = gx_deck_box_story(clip, &clip->slides[0].boxes[k]);
      if (!src || src->tlen < 2) continue;
      StopEdit(); selBox = -1; AddTextBox();
      if ((st = EditStory()) != NULL && gx_story_paste_from(st, 0, src, 0, src->tlen - 1) == GX_OK) { caret = src->tlen - 1; anchor = caret; TextChanged(); }
    }
    RedrawWindow();
    return;
  }
  Clipboard(253);
  if (i == 1) {                                  /* the look of where it lands: drop its own */
    if (clipIsSlide) { gx_deck_reset_slide(deck, cur); gx_props_del(&deck->slides[cur].p, SL_BG); }
    else if (SelBox()) {
      st = gx_deck_box_story(deck, SelBox());
      if (st && st->tlen) { static const gx_u8 ids[] = { GP_FONT, GP_SIZE, GP_FACE, GP_COLOR, GP_BG, GP_CAPS, GP_SPACING }; int k; for (k = 0; k < 7; k++) gx_story_format(st, 0, st->tlen, ids[k], NULL, 0); }
      SelBox()->fill = SelBox()->line = GX_NOCOLOR;
      if (!GX_BOX_HAS_STORY(SelBox()->kind)) { SelBox()->fill = 2; SelBox()->line = 0; }
    }
    Redo_All();
  }
}

/* ---- date and time --------------------------------------------------------------------------------- */

static void DateTime(void) {
  static const char *fmts[GX_NDATEFMT]; int i, inText, had; gx_u8 rec[3]; gx_story *st; gx_box *b;
  if (!deck || cur >= deck->nslides) return;
  SetNow();
  for (i = 0; i < GX_NDATEFMT; i++) fmts[i] = gx_date_text(i);
  inText = EditStory() != NULL;
  if (!inText) LeaveMaster();
  b = inText ? NULL : gx_deck_master_find(deck, GR_DATE);
  nfld = 0;
  FormField("Format", fmts, GX_NDATEFMT, 0, NULL);
  FormField("Update automatically", noYes, 2, 1, NULL);
  if (!inText) FormField("Date on every slide", noYes, 2, 1, NULL);
  if (b && (st = gx_deck_box_story(deck, b)) != NULL && st->tlen) {          /* start from what is there */
    if (gx_date_field(st, 0)) fld[0].v = st->marks[0].data[1] < GX_NDATEFMT ? st->marks[0].data[1] : 0; else fld[1].v = 0;
  }
  if (!RunForm()) { RedrawWindow(); return; }
  if (!inText) {
    MarkDeck();
    if (gx_deck_master_date(deck, fld[2].v ? fld[0].v : -1, fld[1].v ? NULL : fmts[fld[0].v]) != GX_OK) SysBeep();
    Redo_All();
    return;
  }
  st = EditStory(); if (!st) return;
  if (!fld[1].v) { InsertBytes(st, (const gx_u8 *)fmts[fld[0].v], (gx_u32)strlen(fmts[fld[0].v])); RedrawWindow(); return; }
  MarkText();
  had = DeleteSelection(st);
  rec[0] = GFD_DATE; rec[1] = (gx_u8)fld[0].v; rec[2] = 0;
  if (gx_story_insert_marker(st, caret, GM_FIELD, rec, 3) != GX_OK) { SysBeep(); return; }
  if (had) gx_story_undo_join(st);
  caret++; anchor = caret; TextChanged(); RedrawWindow();
}

/* ---- line style, transparency, size and position, duplicate ----------------------------------------- */

/* the picked objects get one property or the line width (points * 100, < 0: leave it). Widths and line styles are for
 * shapes; transparency also goes to the fills of text boxes and tables. */
static void ShapeProps(long linew, const gx_u8 *ids, const gx_u8 *vals, int n) {
  gx_u32 m[2], k; int i; gx_slide *s;
  Mark(); Picked(m); s = &deck->slides[cur];
  if (!m[0] && !m[1] && editBox >= 0) m[editBox >> 5] = (gx_u32)1 << (editBox & 31);      /* the table being typed in */
  for (k = 0; k < s->nboxes; k++) {
    gx_box *b = &s->boxes[k];
    if (!(m[k >> 5] & ((gx_u32)1 << (k & 31))) || (GX_BOX_HAS_STORY(b->kind) && !(n == 1 && ids[0] == BX_ALPHA))) continue;
    if (linew >= 0) gx_box_set_linew(b, (gx_u16)linew, deck->sh);
    for (i = 0; i < n; i++) if (vals[i]) gx_props_set(&b->p, ids[i], &vals[i], 1); else gx_props_del(&b->p, ids[i]);
  }
  Redo_All();
}
static int ShapePicked(void) {
  gx_box *b = SelBox();
  if (b && !GX_BOX_HAS_STORY(b->kind)) return 1;
  Ask("Select a shape first.", "OK", NULL);
  return 0;
}
static void LineStyle(void) {
  static const char *const dashes[] = { "Solid", "Dashes", "Dots", "Dash dot", "Long dashes" };
  static const char *const caps[] = { "Flat", "Square", "Round" };
  static const char *const joins[] = { "Miter", "Bevel", "Round" };
  static const gx_u8 ids[] = { BX_DASH, BX_CAP, BX_JOIN };
  static char was[12]; gx_u8 v[3]; int i; gx_box *b; long w = -1;
  if (!deck || !ShapePicked()) return;
  b = SelBox();
  nfld = 0;
  FormField("Width (points)", NULL, 0, 0, NULL); ShowHundredths((long)gx_box_linew(b, deck->sh), fld[0].s); strcpy(was, fld[0].s);
  FormField("Dash", dashes, GLD_N, gx_props_u8(&b->p, BX_DASH, 0), NULL);
  FormField("Cap", caps, 3, gx_props_u8(&b->p, BX_CAP, 0), NULL);
  FormField("Join (corners)", joins, 3, gx_props_u8(&b->p, BX_JOIN, 0), NULL);
  if (!RunForm()) return;
  for (i = 0; i < 3; i++) v[i] = (gx_u8)fld[i + 1].v;
  if (strcmp(was, fld[0].s)) {                  /* untouched, each picked shape keeps its own width */
    w = Hundredths(fld[0].s);
    if (w < 25 || w > 14400L) { Ask("A width is 0.25 to 144 points.", "OK", NULL); return; }
  }
  ShapeProps(w, ids, v, 3);
}
static void Transparency(void) {
  static const char *const what[] = { "None (solid)", "25%", "50%", "75%" };
  static const gx_u8 id[] = { BX_ALPHA };
  gx_u8 v; int i; gx_box *b = CurBox();
  if (!deck) return;
  if (!b || b->kind == GB_IMAGE) { Ask("Select a shape, text box or table first.", "OK", NULL); return; }
  if ((i = Pick("Fill transparency:", what, 4, gx_props_u8(&b->p, BX_ALPHA, 0))) < 0) return;
  v = (gx_u8)i;
  ShapeProps(-1, id, &v, 1);
}
static void SizePosition(void) {
  static const char *const names[] = { "From left (inches)", "From top (inches)", "Width (inches)", "Height (inches)" };
  static char was[4][12]; gx_box *b = CurBox(); long u[4]; int i;
  if (!deck || !b) { Ask("Select an object first.", "OK", NULL); return; }
  u[0] = b->x; u[1] = b->y; u[2] = b->w; u[3] = b->h;
  nfld = 0;
  for (i = 0; i < 4; i++) { FormField(names[i], NULL, 0, 0, NULL); ShowInches(u[i], fld[i].s); strcpy(was[i], fld[i].s); }
  if (!RunForm()) return;
  Mark(); b = CurBox(); if (!b) return;
  for (i = 0; i < 4; i++) if (strcmp(was[i], fld[i].s)) u[i] = Inches(fld[i].s);      /* untouched numbers stay exact */
  b->x = (gx_s16)u[0]; b->y = (gx_s16)u[1]; b->w = (gx_u16)u[2]; b->h = (gx_u16)u[3];
  Keep(b); FitShape(b); Redo_All();
}
/* Duplicate the picked objects. Move the copy and duplicate again: the next one is as far again. */
static void DupObjects(void) {
  gx_u32 m[2], k, n, idx; int dx = 200, dy = 150, sel = -1; gx_slide *s; gx_box *b = SelBox();
  if (!b) { Ask("Select an object first.", "OK", NULL); return; }
  if (b->oid == dupOid) { dx = b->x - dupX; dy = b->y - dupY; }
  Mark(); Picked(m); s = &deck->slides[cur];
  selMask[0] = selMask[1] = 0;
  n = s->nboxes;
  for (k = 0; k < n; k++) {
    if (!(m[k >> 5] & ((gx_u32)1 << (k & 31)))) continue;
    if (gx_deck_dup_box(deck, s, k, dx, dy, &idx) != GX_OK) { SysBeep(); break; }
    Keep(&s->boxes[idx]);
    selMask[idx >> 5] |= (gx_u32)1 << (idx & 31);
    if ((int)k == selBox || sel < 0) { sel = (int)idx; dupX = s->boxes[k].x; dupY = s->boxes[k].y; }
  }
  if (sel >= 0) { selBox = sel; dupOid = s->boxes[sel].oid; }
  Redo_All();
}

/* ---- replace fonts ----------------------------------------------------------------------------------- */

static void ReplaceFonts(void) {
  static const char *used[24]; static char names[24][20]; int n = 0, i; gx_u32 k;
  if (!deck) return;
  for (k = 0; k < deck->c.nfonts && n < 24; k++) {
    for (i = 0; i < n && strncmp(names[i], deck->c.fonts[k].name, 19); i++) ;
    if (i < n) continue;
    strncpy(names[n], deck->c.fonts[k].name, 19); names[n][19] = 0; used[n] = names[n]; n++;
  }
  for (i = 0; i < n && strcmp(names[i], "Shaston"); i++) ;          /* table text with no font of its own shows in it */
  if (i == n && n < 24 && gx_deck_plain_table_text(deck)) { strcpy(names[n], "Shaston"); used[n] = names[n]; n++; }
  if (!n) return;
  nfld = 0;
  FormField("Replace", used, n, 0, NULL);
  FormField("With", famName, 6, 1, NULL);
  if (!RunForm()) return;
  MarkDeck();
  if (!gx_deck_replace_font(deck, used[fld[0].v], famName[fld[1].v])) SysBeep();
  Redo_All();
}

/* ---- format painter ---------------------------------------------------------------------------------- */

static struct { gx_u8 font, face, color, back, caps, spacing, align; gx_u16 size8, line, before, after; } fmtPt;
static struct { gx_u8 fill, line, dash, cap, join, see; gx_u16 linew; } fmtSh;

static void CopyFormat(void) {
  gx_story *st = EditStory(); gx_box *b = SelBox(); const gx_eff *e; gx_u32 at = 0;
  if (!deck) return;
  if (st) at = SelLo();
  else if (b && !GX_BOX_HAS_STORY(b->kind)) {
    fmtSh.fill = b->fill; fmtSh.line = b->line; fmtSh.linew = gx_box_linew(b, deck->sh);
    fmtSh.dash = gx_props_u8(&b->p, BX_DASH, 0); fmtSh.cap = gx_props_u8(&b->p, BX_CAP, 0); fmtSh.join = gx_props_u8(&b->p, BX_JOIN, 0); fmtSh.see = gx_props_u8(&b->p, BX_ALPHA, 0);
    fmtShape = 1; fmtText = 0;
    return;
  } else if (!b || !(st = gx_deck_box_story(deck, b))) { SysBeep(); return; }
  EffStale(); e = EffAt(st, at);
  fmtPt.font = e->font; fmtPt.face = e->face; fmtPt.color = e->color; fmtPt.back = e->back; fmtPt.caps = e->caps; fmtPt.spacing = (gx_u8)e->spacing;
  fmtPt.size8 = e->size8; fmtPt.align = e->align; fmtPt.line = e->line_pct; fmtPt.before = e->space_before; fmtPt.after = e->space_after;
  fmtText = 1; fmtShape = 0;
}

static void PasteFormat(void) {
  static const gx_u8 ids[] = { BX_DASH, BX_CAP, BX_JOIN, BX_ALPHA };
  static const gx_u8 chars[] = { GP_FONT, GP_SIZE, GP_FACE, GP_COLOR, GP_BG, GP_CAPS, GP_SPACING };
  gx_u8 v[4], w[2]; gx_u32 lo, hi, off, start = 0, pi; gx_story *st; gx_box *b = SelBox(); int i, table;
  if (!deck) return;
  if (fmtShape) {
    if (!b || GX_BOX_HAS_STORY(b->kind)) { SysBeep(); return; }
    v[0] = fmtSh.dash; v[1] = fmtSh.cap; v[2] = fmtSh.join; v[3] = fmtSh.see;
    ShapeProps(fmtSh.linew, ids, v, 4);                              /* marks the undo step */
    { gx_u32 m[2], k; Picked(m);
      for (k = 0; k < deck->slides[cur].nboxes; k++) { gx_box *t = &deck->slides[cur].boxes[k]; if ((m[k >> 5] & ((gx_u32)1 << (k & 31))) && !GX_BOX_HAS_STORY(t->kind)) { t->fill = fmtSh.fill; t->line = fmtSh.line; } } }
    RedrawWindow();
    return;
  }
  if (!fmtText || !(st = Target(&lo, &hi, 0)) || lo >= hi) { SysBeep(); return; }
  table = EditStory() == st && EditBox()->kind == GB_TABLE;
  noDraw = 1;
  for (i = 0; i < 7; i++) {
    const void *val = v; gx_u32 n = 1;
    switch (i) {
      case 0: v[0] = fmtPt.font; break;
      case 1: v[0] = (gx_u8)fmtPt.size8; v[1] = (gx_u8)(fmtPt.size8 >> 8); n = 2; break;
      case 2: v[0] = fmtPt.face; break;
      case 3: v[0] = fmtPt.color; if (fmtPt.color == GX_NOCOLOR) { val = NULL; n = 0; } break;
      case 4: v[0] = fmtPt.back; if (fmtPt.back == GX_NOCOLOR) { val = NULL; n = 0; } break;
      case 5: v[0] = fmtPt.caps; break;
      default: v[0] = fmtPt.spacing; break;
    }
    CharFormat(st, lo, hi, chars[i], val, n);
    if (i && !table) gx_story_undo_join(st);
  }
  noDraw = 0;
  if (!table) {
    off = lo;
    do {
      static const gx_u8 pars[] = { GP_LINE_SPACING, GP_SPACE_BEFORE, GP_SPACE_AFTER };
      pi = gx_story_par_index(st, off, &start);
      if (gx_story_par_prop(st, off, GP_ALIGN, &fmtPt.align, 1) == GX_OK) gx_story_undo_join(st);
      for (i = 0; i < 3; i++) {
        gx_u16 x = i == 0 ? fmtPt.line : i == 1 ? fmtPt.before : fmtPt.after;
        w[0] = (gx_u8)x; w[1] = (gx_u8)(x >> 8);
        if (gx_story_par_prop(st, off, pars[i], w, 2) == GX_OK) gx_story_undo_join(st);
      }
      off = start + st->pars[pi].len;
    } while (off < hi && off < st->tlen);
  }
  TextChanged(); RedrawWindow();
}

/* File > New, Open and Save work on the slides, not on the master pages. */

/* ---- slides, transitions, menus, main loop ---------------------------------------------------------- */

static void SlideCommand(int item) {
  if (!deck || (mview.open && item != slide_DelBox)) { SysBeep(); return; }
  switch (item) {
    case slide_Only: case slide_Blank: {
      gx_u32 at = deck->nslides ? cur + 1 : 0;
      MarkSlides(at, 0, 1);
      if (gx_deck_std_layouts(deck) == GX_OK && gx_deck_add_slide(deck, deck->layouts[item == slide_Only ? 2 : 3].oid, at, NULL) == GX_OK) Changed(at);
      else SysBeep();
      break; }
    case slide_Table: {
      gx_box *b = NULL; gx_story *st;
      Mark();
      if (cur >= deck->nslides || gx_deck_add_box(deck, &deck->slides[cur], GB_TABLE, 480, 1500, 4800, 1800, &b) != GX_OK) { SysBeep(); break; }
      st = gx_deck_box_story(deck, b);
      if (st) gx_story_set_utf8(st, "\t\t\n\t\t\n\t\t", 8);
      dirty = 1; selBox = -1; editBox = (int)deck->slides[cur].nboxes - 1; caret = anchor = 0; textMarked = 0; RedrawWindow();
      break; }
    case slide_DelBox: DeleteBox(); break;
    case slide_New: case slide_Title: {
      gx_u32 at = deck->nslides ? cur + 1 : 0;
      MarkSlides(at, 0, 1);
      gx_u32 layout = deck->layouts[item == slide_New && deck->nlayouts > 1 ? 1 : 0].oid;
      if (gx_deck_add_slide(deck, layout, at, NULL) == GX_OK) Changed(at); else SysBeep();
      break; }
    case slide_Dup: MarkSlides(cur + 1, 0, 1); if (deck->nslides && gx_deck_duplicate_slide(deck, cur, NULL) == GX_OK) Changed(cur + 1); else SysBeep(); break;
    case slide_Delete:                                     /* a deck keeps at least one slide */
      if (deck->nslides < 2) { SysBeep(); break; }
      if (Ask("Delete this slide?", "Delete", NULL) != 1) break;
      MarkSlides(cur, 1, 0);
      if (gx_deck_delete_slide(deck, cur) == GX_OK) {
        if (top) top--;
        Changed(cur < deck->nslides ? cur : deck->nslides - 1);
      }
      break;
    case slide_Up:   if (!cur) break; MarkSlides(cur - 1, 2, 2); if (gx_deck_move_slide(deck, cur, cur - 1) == GX_OK) Changed(cur - 1); break;
    case slide_Down: if (cur + 1 >= deck->nslides) break; MarkSlides(cur, 2, 2); if (gx_deck_move_slide(deck, cur, cur + 1) == GX_OK) Changed(cur + 1); break;
    default: break;
  }
}

static void Design(int item) {
  static char text[FIND_MAX + 1]; gx_box *b; gx_story *st; int i, n;
  if (!deck || !deck->nmasters) return;
  if (item != dsn_Notes) LeaveMaster();
  switch (item) {
    case dsn_Footer:
      text[0] = 0;
      b = gx_deck_master_find(deck, GR_FOOTER); st = b ? gx_deck_box_story(deck, b) : NULL;
      if (st) { for (i = 0, n = 0; i < (int)st->tlen && n < FIND_MAX; i++) if (st->text[i] >= 32 && st->text[i] < 127) text[n++] = (char)st->text[i]; text[n] = 0; }
      if (!AskText("Footer on every slide:", text)) return;
      MarkDeck();
      if (gx_deck_master_box(deck, GR_FOOTER, text[0] ? text : NULL) != GX_OK) { SysBeep(); return; }
      break;
    case dsn_Numbers:
      MarkDeck();
      if (gx_deck_master_box(deck, GR_NUMBER, gx_deck_master_find(deck, GR_NUMBER) ? NULL : "#") != GX_OK) { SysBeep(); return; }
      break;
    case dsn_Dark: {
      MarkDeck();
      int ink = gx_common_add_color(&deck->c, 0x0000), paper = gx_common_add_color(&deck->c, 0x0FFF);
      if (ink < 0 || paper < 0) { SysBeep(); return; }
      { gx_bg bg; gx_deck_bg_get(deck, NULL, &bg); deck->masters[0].bg = (gx_u8)(DarkIndex(QDColor(bg.c1, 15)) ? paper : ink); gx_deck_bg_set(deck, NULL, NULL); }
      break; }
    case dsn_Notes:
      SetView(notesPage ? 0 : 3);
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
  { t.dir = 0; t.kind = (gx_u8)(item - tran_Kind); if (!t.duration_ms) t.duration_ms = 500; }
  Mark();
  if (gx_deck_set_transition(deck, &deck->slides[cur], &t) != GX_OK) { SysBeep(); return; }
  dirty = 1;
  if (docWindow) { StartDrawing(docWindow); DrawStatus(); }
}

/* A step is either a record of the slides a change touched or, for what concerns the whole deck (a theme, the masters,
 * a replace), a saved copy of it all.
 * shortcut: the latter are saved and loaded whole, seconds in a long deck; record themes and masters too if that matters. */
static void Undo(int redo) {
  gx_box *b; gx_story *st; gx_wbuf w; gx_u8 *p; gx_u32 n, at; gx_deck *d = NULL; const gx_snap *top; int rc, slides;
  if (!deck || showWindow) return;
  DropEarly();
  b = EditBox(); st = b && b->kind != GB_TABLE ? gx_deck_box_story(deck, b) : NULL;   /* a table's text and cells undo together */
  if (st && (redo ? gx_story_redo(st) : gx_story_undo(st)) == GX_OK) {
    if (caret > st->tlen - 1) caret = st->tlen - 1;
    anchor = caret; at = st->chg_head; n = st->tlen - st->chg_tail;
    /* a range that ends with a paragraph can have changed its list: the numbers below follow */
    if (gx_story_par_index(st, at, NULL) != gx_story_par_index(st, n, NULL)) n = st->tlen;
    TextEdited(st, at, n - at); RedrawText(); return;
  }
  LeaveMaster();
  for (;;) {
    top = gx_hist_top(&hist, redo);
    if (!top) { SysBeep(); return; }
    gx_wb_init(&w);
    slides = GX_IS_SLIDES(top->p);
    if (!slides) Busy();
    rc = slides ? gx_slides_swap(deck, top->p, top->n, &w) : gx_deck_save(deck, &w);
    EffStale();                                                          /* swap replaces stories */
    if (!rc) rc = w.err;
    if (!rc && (w.len != top->n || memcmp(w.p, top->p, (size_t)w.len))) break;
    gx_wb_free(&w);
    if (rc && !(slides && rc == GX_E_FORMAT)) { SysBeep(); return; }
    gx_hist_drop_top(&hist, redo);                                       /* a step that changes nothing */
  }
  if (slides) { at = top->tag; gx_hist_swap(&hist, redo, &w, cur); }
  else {
    if (!gx_hist_step(&hist, redo, &w, cur, &p, &n, &at)) { SysBeep(); return; }
    if (gx_deck_load(p, n, &d) != 0 || !d) { if (d) gx_deck_free(d); gx_free(p); SysBeep(); return; }
    gx_free(p);
    gx_common_oid_floor(&d->c, deck->c.next_oid);                        /* numbers in later slide records stay unused */
    gx_deck_free(deck); deck = d; EffStale();
  }
  textMarked = 0;
  Changed(at < deck->nslides ? at : deck->nslides - 1);
}

static void InitMenus(void) {
  InsertMenu(NewMenu(">> Transitions\\N10\r"
                     "--None\\N310\r"
                     "--Cut\\N311\r"
                     "--Fade\\N312\r"
                     "--Wipe\\N313\r"
                     "--Push\\N314\r"
                     "--Cover\\N315\r"
                     "--Uncover\\N316\r"
                     "--Split\\N317\r"
                     "--Blinds\\N318V\r"
                     "--Effect Options...\\N460\r"
                     "--Timing...\\N461\r"
                     "--Apply to All\\N462\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Design\\N9\r"
                     "--Themes...\\N450\r"
                     "--Variants...\\N451\r"
                     "--Colors...\\N452\r"
                     "--Fonts...\\N453\r"
                     "--Effects...\\N454\r"
                     "--Background Styles...\\N455\r"
                     "--Format Background...\\N456\r"
                     "--Hide Background Art\\N457\r"
                     "--Slide Size...\\N458V\r"
                     "--Footer Text...\\N340\r"
                     "--Slide Numbers\\N341\r"
                     "--Dark Background\\N342\r"
                     "--Handout Layout...\\N459\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Table\\N12\r"
                     "--Style...\\N430\r"
                     "--Style Options...\\N431V\r"
                     "--Insert Row Above\\N432\r"
                     "--Insert Row Below\\N433\r"
                     "--Insert Column Left\\N434\r"
                     "--Insert Column Right\\N435\r"
                     "--Delete Row\\N436\r"
                     "--Delete Column\\N437V\r"
                     "--Merge Cells\\N438\r"
                     "--Split Cell...\\N439\r"
                     "--Distribute Rows\\N440\r"
                     "--Distribute Columns\\N441\r"
                     "--Size...\\N442\r"
                     "--Cell...\\N443\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Arrange\\N5\r"
                     "--Bring to Front\\N360\r"
                     "--Bring Forward\\N361\r"
                     "--Send Backward\\N362\r"
                     "--Send to Back\\N363V\r"
                     "--Align...\\N423\r"
                     "--Duplicate Object\\N471\r"
                     "--Size and Position...\\N472V\r"
                     "--Fill Color...\\N364\r"
                     "--Line Color...\\N365\r"
                     "--Line Style...\\N473\r"
                     "--Transparency...\\N474V\r"
                     "--Delete Object\\N309\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Format\\N7\r"
                     "--Align Left\\N390\r"
                     "--Align Center\\N391\r"
                     "--Align Right\\N392\r"
                     "--Justify\\N417V\r"
                     "--Bullets\\N394\r"
                     "--Numbering\\N395\r"
                     "--Increase Level\\N418\r"
                     "--Decrease Level\\N419V\r"
                     "--Paragraph...\\N420\r"
                     "--Tabs...\\N421\r"
                     "--Text Box...\\N422\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Text\\N6\r"
                     "--Bold\\N370*Bb\r"
                     "--Italic\\N371*Ii\r"
                     "--Underline\\N372*Uu\r"
                     "--Strikethrough\\N383\r"
                     "--Outline\\N373\r"
                     "--Shadow\\N374V\r"
                     "--Font...\\N416\r"
                     "--Larger\\N380\r"
                     "--Smaller\\N381\r"
                     "--Color...\\N382\r"
                     "--Highlight...\\N384V\r"
                     "--Effects...\\N413\r"
                     "--Change Case...\\N414\r"
                     "--Clear Formatting\\N415\r"
                     "--Replace Fonts...\\N475\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Insert\\N4\r"
                     "--Text Box\\N353\r"
                     "--Rectangle\\N350\r"
                     "--Ellipse\\N351\r"
                     "--Line\\N352V\r"
                     "--Table\\N308\r"
                     "--Draw Table\\N409V\r"
                     "--Date and Time...\\N470\r"
                     "--Symbol...\\N410\r"
                     "--Link...\\N411\r"
                     "--Placeholder...\\N412\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Slide\\N11\r"
                     "--New Slide\\N300*Mm\r"
                     "--New Title Slide\\N301\r"
                     "--New Title Only Slide\\N306\r"
                     "--New Blank Slide\\N307\r"
                     "--New with Layout...\\N405V\r"
                     "--Duplicate\\N302*Dd\r"
                     "--Delete Slide...\\N303\r"
                     "--Hide Slide\\N406\r"
                     "--Reset Slide\\N407V\r"
                     "--Move Up\\N304\r"
                     "--Move Down\\N305\r"
                     "--Layouts...\\N408\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> View\\N8\r"
                     "--Button Panel\\N710\r"
                     "--Normal\\N402\r"
                     "--Slide Sorter\\N403\r"
                     "--Slide Master\\N404\r"
                     "--Notes Page\\N343*Tt\r"
                     ".\r"
                     ), 0);
  InsertMenu(NewMenu(">> Edit\\N3\r"
                     "--Undo\\N250*Zz\r"
                     "--Redo\\N266V*Yy\r"
                     "--Cut\\N251*Xx\r"
                     "--Copy\\N252*Cc\r"
                     "--Paste\\N253*Vv\r"
                     "--Paste Special...\\N401\r"
                     "--Copy Format\\N476\r"
                     "--Paste Format\\N477\r"
                     "--Clear\\N254\r"
                     "--Select All\\N267V*Aa\r"
                     "--Find...\\N268*Ff\r"
                     "--Find Next\\N269*Kk\r"
                     "--Replace All...\\N270*Hh\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> File\\N2\r"
                     "--New\\N263*Nn\r"
                     "--Open...\\N259*Oo\r"
                     "--Open Sample\\N258\r"
                     "--Import Outline...\\N344\r"
                     "--Save\\N261*Ss\r"
                     "--Save As...\\N262\r"
                     "--Properties...\\N400\r"
                     "--Close\\N255V*Ww\r"
                     "--Show From Start\\N290*Gg\r"
                     "--Show From This Slide\\N291*Rr\r"
                     "--Quit\\N256*Qq\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>@\\XN1\r"
                     "--About GSX-Slides\\N257V\r"
                     ".\r"), 0);
  FixAppleMenu(1);
  FixMenuBar();
  DrawMenuBar();
}

/* None, Bullets, Numbering from the panel: set, not toggle */
static void SetList(int kind) {
  gx_u8 v[2];
  if (!EditStory() && !SelBox()) { SysBeep(); return; }
  v[0] = (gx_u8)kind; v[1] = 0;
  ParFormat(GP_LIST, v, 2);
}

/* the Layout drop-down: the current slide takes another layout, keeping its text */
static void SetSlideLayout(int i) {
  if (!deck || mview.open || cur >= deck->nslides || i >= (int)deck->nlayouts) { SysBeep(); return; }
  Mark();
  if (gx_deck_set_layout(deck, cur, deck->layouts[i].oid) == GX_OK) Changed(cur); else SysBeep();
}

static void HandleMenu(int item) {
  int menu = (int)(lastEvent.wmTaskData >> 16);      /* Ask runs its own event loop: copy first */
  if (showWindow) { HiliteMenu(0, menu); return; }
  /* with no document open the other commands would use a document that is not there, which hangs the machine */
  if (!docWindow && item != file_New && item != file_Open && item != file_OpenDlg && item != file_Quit && item != apple_About) { SysBeep(); HiliteMenu(0, menu); return; }
  /* what works on the slides themselves leaves the master view first */
  if (mview.open && (item == file_Save || item == file_SaveAs || item == show_Start || item == show_Here || item == slide_Table || item == edit_Special)) { LeaveMaster(); RedrawWindow(); }
  if (sorter && ((item >= ins_Rect && item <= ins_Text) || item == slide_Table || item == ins_Draw || item == ins_Symbol)) { sorter = 0; RedrawWindow(); }
  if (sorter && (item == edit_Find || item == edit_Next || item == edit_Replace)) { sorter = 0; RedrawWindow(); }
  /* Apple-D duplicates the selected object; chosen from the Slide menu, Duplicate is the slide's */
  if (item >= 720 && item <= 722) SetList(item == 720 ? GL_NONE : item == 721 ? GL_BULLET : GL_NUMBER);
  else if (item >= 740 && item < 752) SetSlideLayout(item - 740);
  else if (item == slide_Dup && !sorter && SelBox() && (lastEvent.modifiers & 0x0100)) DupObjects();
  else if (item >= slide_New && item <= slide_DelBox) { if (deck) SlideCommand(item); }
  else if (item >= dsn_Footer && item <= dsn_Notes) Design(item);
  else if (item >= tran_Kind && item <= tran_Kind + GT_MAXKIND) { if (!mview.open) SetTransition(item); else SysBeep(); }
  else if (item >= 251 && item <= 254) Clipboard(item);
  else if (item >= arr_Front && item <= arr_Front + 3) { if (deck) Order(GO_FRONT + (item - arr_Front)); }
  else if (item >= txt_Bold && item <= txt_Bold + 4) { static const int bits[5] = { GF_BOLD, GF_ITALIC, GF_UNDERLINE, GF_OUTLINE, GF_SHADOW }; if (deck) DoFace(bits[item - txt_Bold]); }
  else if (item >= par_Left && item <= par_Left + 2) { gx_u8 v = (gx_u8)(item - par_Left); if (deck) ParFormat(GP_ALIGN, &v, 1); }
  else if (item >= tbl_Style && item <= tbl_Cell) TableCommand(item);
  else if (item >= dsn_Theme && item <= dsn_BgStyle) Theme(item);
  else switch (item) {
    case file_New:     if (MayDiscard()) { NewDeck(); ShowDeck(); } break;
    case file_Open:    if (MayDiscard()) { LoadDeck(SAMPLE_PATH); ShowDeck(); } break;
    case file_OpenDlg: if (MayDiscard() && OpenWithDialog()) ShowDeck(); break;
    case file_Save:    DoSave(); RedrawWindow(); break;
    case file_SaveAs:  SaveAs(); RedrawWindow(); break;
    case file_Props:   Properties(); break;
    case file_Outline: if (MayDiscard()) ImportOutline(); break;
    case show_Start:   { gx_u32 i; StopEdit(); selBox = -1; if (deck) { for (i = 0; i + 1 < deck->nslides && Hidden(i); i++) ; StartShow(i); } } break;
    case show_Here:    StopEdit(); selBox = -1; StartShow(cur); break;
    case edit_Undo:    Undo(0); break;
    case edit_Redo:    Undo(1); break;
    case edit_Special: PasteSpecial(); break;
    case edit_All:     if (deck) SelectAll(); break;
    case edit_Find:    DoFind(); break;
    case edit_Next:    FindNext(); break;
    case edit_Replace: DoReplace(); break;
    case 710:          pn_toggle(docWindow, DOC_TOP); RedrawWindow(); break;
    case view_Normal:  SetView(0); break;
    case view_Sorter:  SetView(1); break;
    case view_Master:  SetView(2); break;
    case slide_Layout: NewFromLayout(); break;
    case slide_Hide:   HideSlide(); break;
    case slide_Reset:
      if (deck && !mview.open && cur < deck->nslides) { StopEdit(); selBox = -1; Mark(); if (gx_deck_reset_slide(deck, cur) != GX_OK) SysBeep(); Redo_All(); }
      else SysBeep();
      break;
    case slide_Layouts: Layouts(); break;
    case ins_Rect:     if (deck) AddShape(GB_RECT); break;
    case ins_Oval:     if (deck) AddShape(GB_ELLIPSE); break;
    case ins_Line:     if (deck) AddShape(GB_LINE); break;
    case ins_Text:     if (deck) AddTextBox(); break;
    case ins_Draw:     if (deck) { drawTable = !drawTable; StopEdit(); selBox = -1; RedrawWindow(); } break;
    case ins_Symbol:   Symbol(); break;
    case ins_Link:     Hyperlink(); break;
    case ins_Holder:   Placeholder(); break;
    case arr_Fill:     if (deck) ShapeColor(0); break;
    case arr_Line:     if (deck) ShapeColor(1); break;
    case arr_Align:    if (deck) AlignObjects(); break;
    case txt_Larger:   if (deck) DoGrow(1); break;
    case txt_Smaller:  if (deck) DoGrow(-1); break;
    case txt_Color:    if (deck) TextColor(GP_COLOR); break;
    case txt_Back:     if (deck) TextColor(GP_BG); break;
    case txt_Strike:   if (deck) DoFace(GF_STRIKE); break;
    case txt_Font2:    if (deck && (EditStory() || SelBox())) { int f = Pick("Font:", famName, 6, 0); if (f >= 0) DoFont(f); } break;
    case txt_Effects:  if (deck) Effects(); break;
    case txt_Case:     if (deck) ChangeCase(); break;
    case txt_Clear:    if (deck) ClearFormatting(); break;
    case par_Justify:  { gx_u8 v = GA_JUSTIFY; if (deck) ParFormat(GP_ALIGN, &v, 1); } break;
    case par_Bullets:  if (deck) DoList(GL_BULLET); break;
    case par_Numbers:  if (deck) DoList(GL_NUMBER); break;
    case par_Deeper:   if (deck) Level(1); break;
    case par_Shallower: if (deck) Level(-1); break;
    case par_Options:  if (deck) Paragraph(); break;
    case par_Tabs:     if (deck) Tabs(); break;
    case box_Options:  if (deck) TextBoxOptions(); break;
    case dsn_Format:   FormatBackground(); break;
    case dsn_HideArt:  HideGraphics(); break;
    case dsn_Size:     SlideSize(); break;
    case dsn_Handout:  Handouts(); break;
    case tran_Options: EffectOptions(); break;
    case tran_Timing:  Timing(); break;
    case tran_All:     ApplyToAll(); break;
    case ins_Date:     DateTime(); break;
    case arr_Dup:      if (deck) DupObjects(); break;
    case arr_SizePos:  SizePosition(); break;
    case arr_Style:    LineStyle(); break;
    case arr_Alpha:    Transparency(); break;
    case txt_Replace:  ReplaceFonts(); break;
    case edit_CopyFmt: CopyFormat(); break;
    case edit_PasteFmt: PasteFormat(); break;
    case file_Close:   EndShow(); if (MayDiscard()) { CloseEditWindow(); FreeDeck(); } break;
    case file_Quit:    if (MayDiscard()) done = 1; break;
    case apple_About:  message = "GSX-Slides 0.8.1 - part of the GSX Office Suite (MIT)."; ShowDeck(); message = NULL; break;
    default: break;
  }
  HiliteMenu(0, menu);
}

static const pn_item slideButtons[] = {
  { "", 0, 0, 0, PN_DROP, 148 },
  { "B", 370, 1 }, { "I", 371, 0 }, { "U", 372, 0 },
  { "", 390, 1, PI_LEFT }, { "", 391, 0, PI_CENTER }, { "", 392, 0, PI_RIGHT }, { "", 417, 0, PI_JUST },
  { "", 1, 1, 0, PN_DROP, 40 },
  { "", slide_New, 0, PI_SLIDE, PN_RIGHT }, { "T", ins_Text, 0 }, { "", ins_Rect, 0, PI_RECT }, { "", 351, 0, PI_ELLIPSE },
  { "", 352, 0, PI_LINE }, { "", slide_Table, 0, PI_TABLE }, { "", 364, 1, PI_FILL }, { "", 473, 0, PI_LINESTYLE } };

/* the text the format buttons speak of: the box being typed in, else the selected text box */
static const gx_story *PanelText(gx_u32 *at) {
  const gx_story *st; gx_box *b;
  *at = 0;
  if (!docWindow || !deck) return NULL;
  st = EditStory();
  if (st) { *at = SelLo(); return st; }
  b = SelBox();
  return b && b->kind == GB_TEXT ? gx_deck_box_story(deck, b) : NULL;
}

static int PanelPressed(int id) {
  gx_u32 at; const gx_story *st = PanelText(&at);
  if (!st || !st->tlen) return 0;
  if (id >= 370 && id <= 372) {
    int typing = editBox >= 0 && anchor == caret;
    if (typing && at) at--;
    return ((typing && pendFace >= 0 ? pendFace : EffAt(st, at)->face) & (id == 370 ? GF_BOLD : id == 371 ? GF_ITALIC : GF_UNDERLINE)) != 0;
  }
  if (id != 390 && id != 391 && id != 392 && id != 417) return 0;
  return EffAt(st, at)->align == (id == 390 ? GA_LEFT : id == 391 ? GA_CENTER : id == 392 ? GA_RIGHT : GA_JUSTIFY);
}

static const char *PanelValue(int drop) {
  gx_u32 at, i; const gx_story *st; static gx_eff e;
  if (drop == 1) {
    st = PanelText(&at);
    if (!st) return "\xA5";
    gx_eff_par(&deck->c, st, at, &e);
    return e.list == GL_NUMBER || e.list == GL_OUTLINE ? "1." : "\xA5";
  }
  if (docWindow && deck && !mview.open && cur < deck->nslides)
    for (i = 0; i < deck->nlayouts; i++) if (deck->layouts[i].oid == deck->slides[cur].layout_oid) return gx_deck_layout_name(deck, i);
  return "Layout";
}

static int PanelList(int drop, pn_item *out) {
  gx_u32 i, n;
  if (drop == 0) {
    if (!deck || mview.open || cur >= deck->nslides || gx_deck_std_layouts(deck) != GX_OK) { SysBeep(); return 0; }
    n = deck->nlayouts > 12 ? 12 : deck->nlayouts;
    for (i = 0; i < n; i++) { out[i].label = gx_deck_layout_name(deck, i); out[i].id = 740 + (int)i; }
    return (int)n;
  }
  out[0].label = "None"; out[0].id = 720; out[1].label = "Bullets"; out[1].id = 721; out[2].label = "Numbering"; out[2].id = 722;
  out[3].label = "Increase Level"; out[3].id = 418; out[3].gap = 1; out[4].label = "Decrease Level"; out[4].id = 419;
  return 5;
}

/* a panel button or a Control-click menu line: run it as if chosen from the menu bar */
static void PanelCommand(int item) {
  if (docWindow) StartDrawing(docWindow);
  lastEvent.wmTaskData = 0x00020000L | (LongWord)item;     /* HandleMenu un-highlights menu 2: harmless */
  HandleMenu(item);
}

int main(void) {
  int event;
  startdesk(640);
  SetSysBar(NewMenuBar(NULL)); SetMenuBar(NULL);   /* fresh bar: a QuitGS launch can leave the last app's menus */
  InitMenus();
  RefreshDesktop(NULL);                            /* clear what the launcher left around the window */
  lastEvent.wmTaskMask = 0x1F7FL;   /* not 0x80: a click in the button panel must not take the front from the document */
  ShowCursor();
  pn_init(slideButtons, sizeof slideButtons / sizeof slideButtons[0], PanelPressed, PanelValue, PanelList);
  LoadDeck(SAMPLE_PATH);
  ShowDeck();
  done = 0;
  do {
    event = TaskMaster(0x076E, &lastEvent);
    if (!showWindow) pn_idle(event);
    switch (event) {
      case wInSpecial:
      case wInMenuBar:  HandleMenu((int)lastEvent.wmTaskData); break;
      case wInGoAway:   if (MayDiscard()) { CloseEditWindow(); FreeDeck(); } break;
      case wInContent:
        if (showWindow) ShowClick();
        else if ((GrafPortPtr)lastEvent.wmTaskData == pn_win) { int id = pn_click(lastEvent.where, docWindow); if (id) PanelCommand(id); }
        else ClickInWindow();
        break;
      case keyDownEvt:
      case autoKeyEvt:  { int c = (int)(lastEvent.message & 0xFF);
                          if (showWindow) ShowKey(c); else if (editBox >= 0) EditKey(c, lastEvent.modifiers); else if (docWindow) ListKey(c, lastEvent.modifiers); } break;
      default: ShowTick(); if (!event) { ShowAhead(); if (!pn_dirty) MarkEarly(); } break;
    }
    if (busy) Ready();
  } while (!done);
  EndShow();
  CloseEditWindow();
  FreeDeck();
  if (clip) gx_deck_free(clip);
  if (clipText) gx_story_free(clipText);
  enddesk();
  return 0;
}
