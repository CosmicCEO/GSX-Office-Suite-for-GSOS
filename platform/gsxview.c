/* GSX-Write: the smallest GSX front end. Opens a GSX Word file with the portable core and draws its text in a
 * desktop window. Written against the ORCA/C 2.3 Toolbox headers; the API shape (startdesk, menu strings,
 * TaskMaster, ParamList, SetContentDraw) comes from those headers and the documented samples.
 *
 * Runs under the headless emulator (tools/gsx_headless_ui.py); not part of `make check` (the host has no Toolbox).
 * Editing, selection, table cells, fonts and sizes, styles, undo/redo, Save/Save As, unsaved-changes prompt.
 */
#pragma stacksize 8192       /* layout calls section and footnote code; 4 KB overflowed on a repaint */
#include <orca.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
#include <locator.h>
#include <font.h>
#include <gsos.h>

#include "gsx_doc.h"

#define apple_About 257       /* menu item ids; 255, 256 and 250-254 are the pre-assigned Apple ids */
#define file_Close  255
#define file_Quit   256
#define file_Open   258       /* Open Sample */
#define file_OpenDlg 259      /* Open... (Standard File dialog) */

#define SAMPLE_PATH ":GSX.OFFICE:SAMPLES:WELCOME"
#define TPL_DIR "9:"                      /* templates live beside the application */
#define DEFAULT_TPL "9:NORMAL.TPL"        /* what New starts from, once set */
#define LINE_H      10

static int done;                       /* set when the program should stop */
static WmTaskRec lastEvent;            /* last event from TaskMaster */
static GrafPortPtr docWindow = NULL;
static char *docText = NULL;           /* NUL-terminated text of the open document, or a message */
static unsigned docTextIsMessage = 0;
static char winTitle[] = "\pGSX-Write";

/* ---- document ------------------------------------------------------------------------------ */

#define VIEW_W 600            /* layout width in pixels at 100%; the window can be smaller and scrolls */
#define RULER_H 14
static int zoom = 100;        /* percent */
static int ruler = 0;         /* RULER_H when the ruler is shown; the text starts below it */
static int base = 0;          /* the document's row that is row 0 while drawing, see StartDoc */
static int topPad = 0;        /* ruler - base: row of a place in the text = its y / 8 + topPad */
static int orgX = 0, orgY = 0; /* scroll position at the last draw: the ruler moves with it */
static int docW = 620;        /* widest page, in pixels */
#define DOCW docW
#define PAGE_GAP 6            /* pixels between pages */
#define COLPX(w) ((int)((long)(w) * zoom / 800))   /* table column width, eighth-points to pixels */

static gx_wdoc *doc = NULL;            /* the open document, or NULL */
static gx_layout lay;                  /* doc->body flowed into pages, valid when haveLay */
static gx_layout glay; static int haveGal = 0;   /* the same lines before pagination, for incremental relayout */
static gx_pages pages;
static int hfPage = 0, hfFoot = 0;     /* header or footer being edited: cellStory set, cellTab NULL */
static gx_u32 fieldPage = 1; static int fieldFmt = 0;     /* what a page number field shows now */
static int haveLay = 0;
static gx_u32 dirtyLo = 1, dirtyHi = 0;   /* lo <= hi: the last edit moved no line; these are the lines to repaint */
static int notesH = -1; static int notesW = 0; static gx_u32 notesMarks = 0;   /* footnote height, -1 = work it out */
/* The lines as they were before an edit, so that afterwards only what changed is repainted. */
static gx_line *oldLines = NULL; static gx_u32 oldN = 0, oldPages = 0; static int snapWanted = 0;
static int docH = 0;                   /* laid-out height in pixels */
/* Layout in parts: opening and long changes lay out what the window shows, the idle loop the rest. While behind is set,
 * glay can lack paragraphs at the end (glay.rest) and lay can lack lines that glay has. */
static int behind = 0;
static gx_u32 countDrawn = 0;          /* the page count last drawn, 0 if none was */
static gx_u32 allPages = 0;            /* the page count when the whole layout was last done */
static LongWord inputAt = 0;           /* when the last event other than idle came */
static int redraw = 0;                 /* drawn without what needs the whole layout: the page count or the footnotes */
static int guessed = 0;                /* docH was guessed */
static int inDraw = 0, sizeDue = 0;    /* a window update must not set the scroll bars: do it when the layout is done */
static gx_layout wasGal; static int haveWas = 0;   /* the layout before: row heights for the tables still to come */

/* The watch, for what takes about a second or more. The event loops and dialogs bring the arrow back. */
static int busy = 0;
static void Busy(void) { if (!busy && QDAuxStatus()) { WaitCursor(); busy = 1; } }
static void Ready(void) { if (busy) { InitCursor(); busy = 0; } }
#define BUSY_CHARS 1000                /* layout and drawing of new text, or loading and saving, take that long */
static int Large(void) { return doc && (doc->body->tlen > BUSY_CHARS || doc->c.nstories > 30); }
static gx_u32 caret = 0;               /* caret offset in the body story */
static gx_u32 anchor = 0;               /* other end of the selection; equal to caret when nothing is selected */
static gx_pageundo pageUndo;                /* page setup steps, ordered against the body's edits */
static gx_story *cellStory = NULL;
static gx_table *cellTab = NULL;
static int blk = 0, painter = 0;             /* a block of cells selected in cellTab; Border Painter on */
static gx_u32 blkR0, blkC0, blkR1, blkC1;
static gx_u32 cellIdx = 0;
static gx_u32 bodyCaret = 0;
static int pendFace = -1;               /* style chosen with nothing selected: applies to the next typed character; -1 = none */
static int pendFont = -1, pendSize = -1; /* same for font (table index) and size (points) */
static int caretShown = 0;             /* the caret is currently inverted on screen */
static int showMarks = 0;              /* View > Formatting Marks: screen only, nothing is stored */
static int extMode = 0, colMode = 0;   /* F8 extend selection; rectangular (column) selection */
static int colX0 = 0, colX1 = 0;       /* its two edges, document x */
static int colDrag = 0;                /* the mouse sets colX1 itself */
static gx_u32 backAt[3]; static int nback = 0, backPos = 0;     /* where the last edits were, for Go Back */
static gx_u32 docGen = 1;              /* counts documents, so a formatted clip is not used in another one */

#include "gsxtext.h"
#include "gsxpanel.h"
#include "gsxfile.h"

#define DOC_TOP 25             /* the document window's content, without the panel */
static void PanelCommand(int item);

static void InvalFace(void);

static void DropLayout(void);
static void Repaint(void);
static void SetDocText(const char *s, unsigned isMessage) {
  if (docText) free(docText);
  docText = (char *)malloc(strlen(s) + 1);
  if (docText) strcpy(docText, s);
  docTextIsMessage = isMessage;
}

static void FreeDocument(void) {
  cellStory = NULL; cellTab = NULL; caret = anchor = 0; caretShown = 0;
  if (colMode) CheckMItem(0, 632);
  extMode = colMode = nback = backPos = 0; docGen++;
  DropLayout(); hfPage = hfFoot = 0;
  if (doc) { gx_wdoc_free(doc); doc = NULL; }
  memset(&pageUndo, 0, sizeof pageUndo);
  docH = 0;
}

static const gx_common *Common(void) { return doc ? &doc->c : NULL; }

static char curPath[132] = "";           /* file the document came from, "" when it has none yet */
static int curIsSample = 0;
static int dirty = 0;                   /* the document has changes that are not saved */

static void LoadDocument(const char *path) {
  FILE *f; unsigned char *buf; long size; size_t n; gx_wdoc *d = NULL; int rc;
  FreeDocument();
  f = fopen(path, "rb");
  if (!f) { SetDocText("Could not open that file.", 1); return; }
  {                                             /* ask for only what the file needs: memory is short */
    if (fseek(f, 0L, SEEK_END) || (size = ftell(f)) < 0) size = 0;
    rewind(f);
    buf = (unsigned char *)malloc((size_t)size + 1); }
  if (!buf) { fclose(f); SetDocText("Out of memory.", 1); return; }
  if (size > 2 * BUSY_CHARS) Busy();
  n = fread(buf, 1, (size_t)size, f);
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

/* superscript and subscript use a smaller size */
static int FacePt(gx_u16 size8, gx_u8 face) { int pt = zoom == 100 ? (int)(size8 >> 3) : (int)((long)size8 * zoom / 800);   /* runs per character: no long math at 100% */
  return (face & (GF_SUPER | GF_SUB)) ? (pt * 2 + 2) / 3 : pt; }

/* Width of one character in eighth-points, for the core layout engine. */
static int mzOk = 0;
/* Layout asks for one width per character, nearly always in the same look as the last one: keep that look's table
 * rather than find the font family by name again for every character. */
static int mzSlot, mzGen; static gx_u8 mzFont, mzFace; static gx_u16 mzSize;
static gx_u16 Measure(void *ctx, gx_u8 font, gx_u16 size8, gx_u8 face, gx_u8 ch) {
  int w;
  (void)ctx;
  if (mzOk && font == mzFont && size8 == mzSize && face == mzFace && mzGen == wgen) {
    w = wcache[mzSlot][ch];
    if (w != 255) return (gx_u16)(w << 3);
  }
  w = PxWidth(font, size8, face, ch);
  mzOk = 1; mzFont = font; mzSize = size8; mzFace = face; mzSlot = wlast; mzGen = wgen;
  return (gx_u16)(w << 3);
}

/* Effective attributes at an offset, cached for the stretch of text that shares one paragraph and one run. */
static gx_u32 fcStart = 0, fcEnd = 0; static gx_eff fcEff; static const gx_story *fcSt = 0;
static const unsigned char *fcW = NULL; static int fcGen;      /* the width table of that stretch, once CharW has asked for it */
static void InvalFace(void) { fcStart = fcEnd = 0; mzOk = 0; fcW = NULL; }
static const gx_eff *EffAt(const gx_story *st, gx_u32 off) {
  gx_u32 ps = 0, rs = 0, pe, re;
  if (st == fcSt && off >= fcStart && off < fcEnd) return &fcEff;
  fcSt = st; fcW = NULL;
  gx_eff_char(&doc->c, st, off, &fcEff);
  if (st->npars == 0 || st->nruns == 0) { fcStart = off; fcEnd = off + 1; return &fcEff; }
  { gx_u32 pi = gx_story_par_index(st, off, &ps), ri = gx_story_run_index(st, off, &rs);
    pe = ps + st->pars[pi].len; re = rs + st->runs[ri].len; }
  fcStart = ps > rs ? ps : rs; fcEnd = pe < re ? pe : re;
  if (fcEnd <= off) { fcStart = off; fcEnd = off + 1; }
  return &fcEff;
}

static int Notes(int draw, int y);
static void DrawPageBorder(gx_u32 k);
static void DrawRuler(void);
static int CellBox(const gx_table *t, gx_u32 idx, Rect *box);
#define RulerX(eighths) ((int)((long)(eighths) * zoom / 800))   /* signed Px */

/* StartDrawing leaves the document's port origin at the scroll position. The Window Manager must find it at
 * (0,0): otherwise it computes visRgn and scrolls in the wrong place and the document stops drawing. */
/* The Window Manager gives the port the document's rows. QuickDraw II works only up to row 16383 (text is not drawn below it,
 * and it could crash), so far down the port gets rows near 0 instead; the first 8192 rows are as they were. */
static void Near(void) {
  Rect r; int b;
  GetPortRect(&r); b = r.v1 - r.v1 % 8192;
  orgY += base - b; base = b; topPad = ruler - b;
  if (b) SetOrigin(r.h1, r.v1 - b);
}
static void StartDoc(void) { StartDrawing(docWindow); Near(); }
static void Park(void) { if (docWindow) { StartDrawing(docWindow); SetOrigin(0, 0); } }
/* y: the document's row, not the port's */
static void ScrollTo(int x, int y) { Park(); SetContentOrigin(x, y, docWindow); StartDoc(); }
static void DataSize(void) { if (docWindow) { Park(); SetDataSize(DOCW, docH, docWindow); StartDoc(); } }

/* The layout about to be dropped is the "before" one an edit asked for: keep its lines instead of copying them. */
static void TakeOldLines(void) {
  if (!snapWanted || !haveLay || !lay.nlines) return;
  oldLines = lay.lines; oldN = lay.nlines; lay.lines = NULL; snapWanted = 0;
}

/* shortcut: columns and sections are laid out whole; the lines of a page need not come from top to bottom there. */
static int InParts(void) { return doc && !cellStory && doc->sect.columns <= 1 && gx_sect_count(doc) == 1; }

/* shortcut: a row of the window is a 16-bit number, so what lies lower than this (page 41 at 100%) is kept and saved but
 * cannot be scrolled to; to show it, scroll with our own bars and a window origin per page. */
#define MAX_ROW 32000
static void KeepInRange(void) {
  gx_u32 i, far = (gx_u32)(MAX_ROW - ruler) * 8UL; gx_page *p = pages.p; gx_line *ln = lay.lines;
  if (!pages.n || p[pages.n - 1].y + p[pages.n - 1].h <= far) return;
  for (i = 0; i < pages.n; i++, p++) { if (p->y > far) p->y = far; if (p->y + p->h > far) p->h = far - p->y; }
  for (i = 0; i < lay.nlines; i++, ln++) if (ln->y >= far) ln->y = far + 3200;      /* out of the window: they would all be drawn, one over the other */
}

/* Flow the lines into pages and tell the window the size. part: after an edit, only as far as LayWindow goes; all of a
 * long document takes 0.4 s, which can wait until no key does. */
static void FinishLayout(int part) {
  gx_layout nl, g = glay; gx_pages np; gx_u32 i; int w = 0, h;
  if (part && docWindow && !cellStory && doc->sect.columns <= 1 && glay.nsect == 1) {
    Rect vis; const gx_line *ln = glay.lines; gx_u32 end;
    GetPortRect(&vis); end = (gx_u32)(base + vis.v2 + (vis.v2 - vis.v1)) * 8UL;
    for (i = 0; i < glay.nlines && ln->y <= end; i++) ln++;
    if (i + 40 < glay.nlines) { g.nlines = i + 1; behind = 1; }
  }
  SetTextFace(0);
  TakeOldLines();
  if (haveLay) { gx_layout_free(&lay); haveLay = 0; }
  gx_pages_free(&pages);
  if (gx_paginate(doc, &g, PAGE_GAP * 8, &nl, &np) != 0) return;
  lay = nl; pages = np; haveLay = 1; KeepInRange();
  for (i = 0; i < pages.n; i++) if ((int)(pages.p[i].w / 8) > w) w = (int)(pages.p[i].w / 8);
  w += 8;
  h = (int)((pages.p[pages.n - 1].y + pages.p[pages.n - 1].h) / 8) + 4 + ruler;
  if (behind) {                            /* guess the height once, from the share of the text that is laid out */
    if (!docH && lay.nlines) {
      const gx_line *ln = &lay.lines[lay.nlines - 1]; long all = (long)h * (long)(doc->body->tlen / 16 + 1) / (long)((ln->start + ln->len) / 16 + 1);
      if (all > h) h = all > 32000L ? 32000 : (int)all;
      guessed = 1;
    }
    if (docH > h) h = docH;
    if (docW > w) w = docW;
    if (notesMarks != doc->body->nmarks) notesH = -1;
  } else {
    if (notesH < 0 || notesW != DOCW || notesMarks != doc->body->nmarks) { notesH = Notes(0, 0); notesW = DOCW; }
    h += notesH; if (h > MAX_ROW) h = MAX_ROW;
    allPages = pages.n;
  }
  notesMarks = doc->body->nmarks;
  if (h != docH || w != docW) { docH = h; docW = w; if (inDraw) sizeDue = 1; else DataSize(); }
}

static void DropWas(void) { if (haveWas) { gx_layout_free(&wasGal); haveWas = 0; } }
static void DropLayout(void) {
  TakeOldLines();
  if (haveGal) { gx_layout_free(&glay); haveGal = 0; }
  if (haveLay) { gx_layout_free(&lay); haveLay = 0; }
  gx_pages_free(&pages);
  DropWas(); behind = redraw = 0; countDrawn = allPages = 0;
}

/* Lay the whole document out. Must be called with the window as the port. */
static void LayoutDocument(void) {
  if (Large()) Busy();
  InvalFace();
  notesH = -1; dirtyLo = 1; dirtyHi = 0;
  DropLayout();
  if (!doc) return;
  if (gx_layout_story(&doc->c, doc, doc->body, 0, 0, Measure, NULL, &glay) != 0) return;
  haveGal = 1;
  FinishLayout(0);
}

/* The last paragraph is laid out: the exact pages and height. */
static void LayDone(void) {
  Rect vis;
  behind = 0; DropWas();
  if (sizeDue) { sizeDue = 0; docH = -1; }
  FinishLayout(0);
  if (countDrawn && countDrawn != pages.n) redraw = 1;
  GetPortRect(&vis);
  if (guessed && vis.v1 + base > 0 && vis.v2 + base > docH) {          /* scrolled past the end: back, and only then does the bar take the size */
    ScrollTo(vis.h1, docH > vis.v2 - vis.v1 ? docH - (vis.v2 - vis.v1) : 0); DataSize(); redraw = 1;
  }
  guessed = 0;
}
/* Where the text that has lines in l ends. */
static gx_u32 LaidEnd(const gx_layout *l) { const gx_line *ln = l->lines + l->nlines; return l->nlines ? ln[-1].start + ln[-1].len : 0; }
/* Is off in text that has no lines yet? */
static int Unlaid(gx_u32 off) {
  if (!behind || cellStory) return 0;
  return !haveLay || (off >= LaidEnd(&lay) && (glay.rest || lay.nlines < glay.nlines));
}
static int LayMore(gx_u32 until, int (*stop)(void)) {
  return gx_layout_more(&doc->c, doc, doc->body, 0, Measure, NULL, &glay, haveWas ? &wasGal : NULL, until, stop);
}
/* Go on with the layout until it reaches row v of the document and offset off. */
static void LayTo(int v, gx_u32 off) {
  int bot; const gx_line *ln;
  while (behind) {
    if (haveLay && lay.nlines) {
      ln = lay.lines + lay.nlines; bot = (int)((ln[-1].y + ln[-1].height) / 8) + topPad;
      if (bot >= v && !Unlaid(off)) return;
    } else bot = 0;
    if (haveLay && lay.nlines == glay.nlines) {
      if (!glay.rest) { if (!inDraw) LayDone(); return; }
      if (off >= LaidEnd(&glay) || v - bot > 1000) Busy();
      if (LayMore(glay.yend + (v > bot ? (gx_u32)(v - bot + 40) * 8UL : 1UL), NULL)) { LayoutDocument(); return; }
      while (glay.rest && off >= LaidEnd(&glay)) if (LayMore(glay.yend + 800UL, NULL)) { LayoutDocument(); return; }
    }
    if (!glay.rest && !inDraw) LayDone(); else FinishLayout(0);
    if (!haveLay) return;                    /* no memory */
  }
}
/* All of it, for a command that uses more than the window shows. */
static void LayRest(void) {
  if (!behind || !docWindow) return;
  Busy(); StartDoc();
  if (LayMore((gx_u32)-1, NULL)) LayoutDocument(); else LayDone();
}
static LongWord sliceAt;
static int SliceOver(void) { static EventRecord ev; return TickCount() - sliceAt >= 8 || EventAvail(0x002A, &ev); }   /* click, key, auto-key */
/* No event waits: lay out some more. A table is done in one go.
 * shortcut: a table of 50 rows holds up a key for about 3 s, once; stop between rows if that is noticed. */
static void LayIdle(void) {
  static EventRecord ev;
  if (EventAvail(0x002A, &ev)) return;
  StartDoc(); sliceAt = TickCount();
  if (behind && glay.rest) { if (LayMore((gx_u32)-1, SliceOver)) LayoutDocument(); }
  else if (TickCount() - inputAt < 60) return;           /* between keys only the pages further on are missing */
  else if (behind) LayDone();
  else { if (sizeDue) DataSize(); sizeDue = redraw = 0; Repaint(); }
}
/* What the window shows and one window more, so that arrows and dragging find lines there. */
static void LayWindow(void) {
  Rect vis; int high; gx_u32 until;
  GetPortRect(&vis); high = vis.v2 - vis.v1;
  behind = 1; until = (gx_u32)(base + vis.v2 + high) * 8UL;
  if (LayMore(until > glay.yend ? until : glay.yend + 1, NULL)) { LayoutDocument(); return; }
  if (glay.rest) { FinishLayout(0); LayTo(vis.v2 + high, 0); } else LayDone();
}
/* Lay out a new document, or all of it in another size, the window first. */
static void LayoutStart(void) {
  if (!InParts()) { LayoutDocument(); return; }
  if (Large()) Busy();
  InvalFace(); notesH = -1; dirtyLo = 1; dirtyHi = 0; docH = 0;
  DropLayout();
  if (gx_layout_start(&doc->c, doc, doc->body, &glay) != 0) return;
  haveGal = 1; LayWindow();
}
/* The text of the body changed from off on, too far or in too many places to patch the layout: the window first.
 * No cell of a table changed. */
static void LayoutFrom(gx_u32 off) {
  gx_layout cut; const gx_story *b = doc->body;
  if (!InParts() || !haveGal || glay.nsect != 1 || !b->tlen ||
      gx_layout_cut(&doc->c, doc, b, &glay, gx_story_par_index(b, off < b->tlen ? off : b->tlen - 1, NULL), &cut) != 0) { LayoutDocument(); return; }
  InvalFace(); dirtyLo = 1; dirtyHi = 0;
  DropWas(); wasGal = glay; haveWas = 1; glay = cut;
  LayWindow();
}

/* After inserting (delta > 0) or deleting (delta < 0) bytes at eoff: lay out only the paragraphs the edit touched. */
static void LayoutAfterEdit(gx_u32 eoff, int delta) {
  InvalFace();
  dirtyLo = 1; dirtyHi = 0;
  if (haveGal && doc && gx_layout_update(&doc->c, doc, doc->body, 0, Measure, NULL, &glay, eoff, (long)delta,
                                         haveLay && doc->body->nmarks == notesMarks ? &lay : NULL, &dirtyLo, &dirtyHi) == 0) {
    if (dirtyLo > dirtyHi) FinishLayout(1);     /* lines moved: the pages are made again */
  } else if (behind) LayoutFrom(eoff);
  else LayoutDocument();
}

/* The text or look of the active cell changed: only its row can get another height. 1 if lines moved. */
static int LayoutAfterCell(void) {
  int r;
  InvalFace();
  r = haveGal ? gx_layout_row(&doc->c, doc, Measure, NULL, &glay, cellTab->oid, cellIdx / cellTab->cols) : -1;
  if (r > 0) FinishLayout(0); else if (r < 0) LayoutDocument();
  return r != 0;
}

/* ---- pages --------------------------------------------------------------------------------- */

static int Px(gx_u32 eighths) { return (int)(eighths * (gx_u32)zoom / 800UL); }

/* The section of a page, and its settings. */
static void PageSect(gx_u32 page, gx_sect *s) { gx_sect_get(doc, page < pages.n ? pages.p[page].sect : 0, s); }

/* Page holding the caret (or the header being edited). */
static gx_u32 CurPage(void) {
  gx_u32 i, at = cellStory ? bodyCaret : caret;
  if (cellStory && !cellTab) return (gx_u32)hfPage;
  if (cellTab) { for (i = 0; i < lay.nlines; i++) if (lay.lines[i].table_oid == cellTab->oid) return lay.lines[i + cellIdx / cellTab->cols].page; }
  for (i = 0; i < lay.nlines; i++) if (at >= lay.lines[i].start && at < lay.lines[i].start + lay.lines[i].len) return lay.lines[i].page;
  return 0;
}

/* Left and right edge (window pixels) of the column a body line sits in. */
static void ColSpan(const gx_line *ln, int *l, int *r) {
  gx_sect s; int colw, pitch, left, col = 0, x = ln->x / 8;
  PageSect(ln->page, &s);
  colw = Px(gx_sect_colwidth(&s)); pitch = colw + Px(s.gap); left = Px(s.ml);
  if (s.columns > 1 && pitch > 0 && x > left) col = (x - left) / pitch;
  *l = 4 + left + col * pitch; *r = *l + colw;
}

static gx_u32 HFStory(gx_u32 page, int footer) {
  gx_sect s; PageSect(page, &s);
  return gx_sect_story(doc, pages.p[page].sect, footer, gx_page_variant(&s, &pages.p[page]));
}

static void SetField(gx_u32 page) {
  gx_sect s; if (!doc || page >= pages.n) return;
  PageSect(page, &s); fieldPage = pages.p[page].number; fieldFmt = s.num_format;
}

static int LayCell(const gx_story *cs, const Rect *box, gx_layout *out);
/* Where the header or footer of a page is written, as a box like a table cell's. */
static int HFBox(gx_u32 page, int footer, Rect *box) {
  gx_sect s; gx_story *st; gx_layout l; int x, y, w, h = 12; gx_u32 i, bottom = 0;
  if (!haveLay || page >= pages.n) return 0;
  PageSect(page, &s);
  x = 4 + Px(s.ml); w = Px((gx_u32)(s.pagew > s.ml + s.mr ? s.pagew - s.ml - s.mr : 16));
  y = (int)(pages.p[page].y / 8) + topPad;
  box->h1 = x - 4; box->h2 = x + w + 3;
  st = gx_common_find_story(&doc->c, HFStory(page, footer));
  SetField(page);
  if (st && LayCell(st, box, &l) == 0) {
    for (i = 0; i < l.nlines; i++) if (l.lines[i].y + l.lines[i].height > bottom) bottom = l.lines[i].y + l.lines[i].height;
    gx_layout_free(&l);
    if ((int)(bottom / 8) + 2 > h) h = (int)(bottom / 8) + 2;
  }
  if (footer) box->v1 = y + (int)(pages.p[page].h / 8) - Px(s.foot_bottom ? s.foot_bottom : 288) - h;
  else box->v1 = y + Px(s.head_top ? s.head_top : 288);
  box->v2 = box->v1 + h;
  return 1;
}

static int CellBox(const gx_table *t, gx_u32 idx, Rect *box);
static int EditBox(Rect *b) {          /* the table cell, header or footer being edited */
  return cellTab ? CellBox(cellTab, cellIdx, b) : HFBox((gx_u32)hfPage, hfFoot, b);
}

/* The text a field marker stands for. */
static void FieldText(const gx_story *s, gx_u32 off, char *buf) {
  const gx_mark *m = &s->marks[gx_story_marker_index(s, off)];
  if (m->len && m->data[0] == GFD_PAGES) {
    countDrawn = behind && allPages > pages.n ? allPages : pages.n;     /* LayDone puts it right if it is not */
    gx_page_label(countDrawn, fieldFmt, buf);
  }
  else gx_page_label(fieldPage, fieldFmt, buf);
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

/* width in pixels of the tab at off; fromMargin is the pen's distance from the margin in pixels */
static int TabW(const gx_story *s, gx_u32 off, int fromMargin) {
  if (fromMargin < 0) fromMargin = 0;
  return (int)(gx_tab_advance(&doc->c, s, off, (gx_u32)fromMargin * 8, Measure, NULL) / 8);
}
#define TabOrg(s, ln) ((int)(gx_line_tab_origin(&doc->c, (s), (ln)) / 8))

/* A formatting mark drawn over the text; the pen does not move. */
static void FmtMark(unsigned char c, int width) {
  Point p; int m;
  GetPen(&p);
  if (c == ' ') { m = p.h - width / 2 - 1; MoveTo(m, p.v - 3); LineTo(m, p.v - 3); }
  else if (c == 9 && width > 3) {
    MoveTo(p.h + 1, p.v - 3); LineTo(p.h + width - 2, p.v - 3);
    MoveTo(p.h + width - 5, p.v - 5); LineTo(p.h + width - 2, p.v - 3); LineTo(p.h + width - 5, p.v - 1);
  } else if (c == GM_CR) { UseFont(0, 0); SetTextFace(0); DrawChar(0xA6); }          /* Mac Roman pilcrow */
  else if (c == 0x0B) { MoveTo(p.h + 7, p.v - 7); LineTo(p.h + 7, p.v - 3); LineTo(p.h + 2, p.v - 3); LineTo(p.h + 4, p.v - 5); MoveTo(p.h + 2, p.v - 3); LineTo(p.h + 4, p.v - 1); }
  else if (c == GM_COLBREAK) { MoveTo(p.h + 2, p.v - 6); LineTo(p.h + 12, p.v - 6); MoveTo(p.h + 2, p.v - 3); LineTo(p.h + 12, p.v - 3); }
  else if (c == GM_SOFTHYPHEN) { MoveTo(p.h - 1, p.v - 6); LineTo(p.h + 2, p.v - 6); LineTo(p.h + 2, p.v - 4); }
  MoveTo(p.h, p.v);
}

static void FieldText(const gx_story *s, gx_u32 off, char *buf);
static void DrawStoryBytes(const gx_story *s, const gx_line *ln, const gx_line *just) {
  char buf[96]; int n = 0; gx_u32 i; gx_u8 face = 0; Word fam = 0; int pt = 0, fg = 0, bg = 15;
  gx_u32 start = ln->start, len = ln->len, until = 0; Point p0, p1;
  const gx_eff *e = 0; Word f = 0; int ef = 0, eb = 15, ept = 0;
  GetPen(&p0);
  for (i = start; i < start + len && i < s->tlen; i++) {
    unsigned char c = s->text[i];
    if (c == 9) {
      if (n > 0) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); n = 0; }
      GetPen(&p1);
      { int w = TabW(s, i, TabOrg(s, ln) + p1.h - p0.h); if (showMarks) FmtMark(9, w); Move(w, 0); }
      continue;
    }
    if (c == GM_FOOTREF) {                               /* the note's number, raised */
      char num[8]; int k, no = 1; gx_u32 j;
      if (n > 0) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); n = 0; }
      for (j = 0; j < i; j++) if (s->text[j] == GM_FOOTREF) no++;
      e = EffAt(s, i); until = 0;
      k = sprintf(num, "%d", no);
      UseFont(FamOf(e->font), FacePt(e->size8, e->face | GF_SUPER));
      DrawRun(num, k, (gx_u8)(e->face | GF_SUPER), 0, 15);
      continue;
    }
    if (c == GM_FIELD) {
      char num[20];
      if (n > 0) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); n = 0; }
      FieldText(s, i, num);
      e = EffAt(s, i); until = 0;
      UseFont(FamOf(e->font), FacePt(e->size8, e->face));
      DrawRun(num, (int)strlen(num), e->face, QDColor(e->color, 0), QDColor(e->back, 15));
      continue;
    }
    if (showMarks && (c == GM_CR || c == 0x0B || c == GM_COLBREAK || c == GM_SOFTHYPHEN)) {
      if (n > 0) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); n = 0; }
      FmtMark(c, 0);
      continue;
    }
    if (c < 32 || c == 127) continue;
    if (i >= until) {                                    /* a new look: the colour search alone is too slow per character */
      e = EffAt(s, i); until = fcEnd; f = FamOf(e->font); ef = QDColor(e->color, 0); eb = QDColor(e->back, 15); ept = FacePt(e->size8, e->face);
      if (n > 0 && (e->face != face || f != fam || ept != pt || ef != fg || eb != bg)) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); n = 0; }
    }
    if (n >= 95) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); n = 0; }
    face = e->face; fam = f; pt = ept; fg = ef; bg = eb;
    buf[n++] = (char)c;
    if (showMarks && c == ' ') { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); n = 0; FmtMark(' ', PxWidth(e->font, e->size8, e->face, ' ')); }
    if (c == ' ' && just && just->justify) { int g = GapExtra(just, i); if (g > 0) { if (n > 0) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); n = 0; } Move(g, 0); } }
  }
  if (n > 0) { UseFont(fam, pt); DrawRun(buf, n, face, fg, bg); }
  SetTextFace(0);
  UseFont(0, 0);
}

/* ---- tables: a cell is a small document of its own, laid out into its box ------------------------ */

static gx_u32 Span(const gx_cell *c) { return c->colspan ? c->colspan : 1u; }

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


/* Box of cell idx. ln is the table's first line; each row has its own. Returns 0 for a cell covered by a merge. */
static int BoxAt(const gx_table *t, const gx_line *ln, gx_u32 idx, Rect *box) {
  gx_u32 r = idx / t->cols, c = idx % t->cols, k, e; int x, w = 0; const gx_line *top, *end;
  const gx_cell *cell = &t->cells[idx];
  if (cell->flags & 1) return 0;
  x = ln->x / 8 + 2;
  top = ln + r;
  x = top->x / 8 + 2;                                          /* rows on another page or column sit elsewhere */
  for (k = 0; k < c; k++) x += COLPX(t->colw[k]);
  for (k = c; k < c + Span(cell) && k < t->cols; k++) w += COLPX(t->colw[k]);
  e = r + (cell->rowspan ? cell->rowspan : 1u) - 1;
  if (e >= t->rows) e = t->rows - 1;
  end = ln + e;
  if (end->page != top->page) end = top;
  box->v1 = (int)(top->y / 8) + topPad; box->h1 = x;
  box->v2 = (int)((end->y + end->height) / 8) + topPad + 1; box->h2 = x + w + 1;     /* +1: neighbours share an edge */
  return 1;
}

static int CellBox(const gx_table *t, gx_u32 idx, Rect *box) {
  const gx_line *ln = TableLine(t);
  if (!ln || t->cols == 0) return 0;
  return BoxAt(t, ln, idx, box);
}

/* lines of one cell, the same width the core uses for the row height */
/* Colour the white of a box that already has its text: the same trick as highlighting. */
static void Shade(const Rect *box, gx_u8 idx) {
  int bg = QDColor(idx, 15); Rect r = *box;
  if (bg == 15) return;
  SetPenMode(modeBIC);
  if (doc->c.palette[idx] == 0x777) {                        /* gray: one dot in eight, so the text stays readable */
    static unsigned char dots[32]; int i;
    for (i = 0; i < 32; i++) dots[i] = (unsigned char)((i / 4) & 1 ? 0x00 : (i / 8) & 1 ? 0x0C : 0xC0);
    SetPenPat((Pointer)dots);
  } else Dither(15 - bg);
  PaintRect(&r);
  SetPenMode(modeCopy); SetSolidPenPat(0);
}

static int LayCell(const gx_story *cs, const Rect *box, gx_layout *out) {
  int w = (box->h2 - box->h1 - 1) * 8 - 48;
  return gx_layout_story(&doc->c, doc, cs, (gx_u16)(w < 16 ? 16 : w), 0, Measure, NULL, out);
}

static void DrawLineAt(const gx_story *st, const gx_line *ln, int ox, int oy, const gx_line *just) {
  int h = (int)(ln->height / 8), bot = oy + (int)(ln->y / 8) + h + 1;
  MoveTo(ox + ln->x / 8, bot - (h / 5 > 3 ? h / 5 : 3));
  DrawStoryBytes(st, ln, just);
}

static void DrawCell(const gx_story *cs, const Rect *box) {
  gx_layout cl; gx_u32 i;
  if (LayCell(cs, box, &cl) != 0) return;
  for (i = 0; i < cl.nlines; i++) DrawLineAt(cs, &cl.lines[i], box->h1 + 4, box->v1 + 1, NULL);
  gx_layout_free(&cl);
}

/* The story a footnote marker at off points to. */
static gx_story *NoteAt(const gx_story *b, gx_u32 off) {
  const gx_mark *m; const gx_u8 *p;
  if (off >= b->tlen || b->text[off] != GM_FOOTREF) return NULL;
  m = &b->marks[gx_story_marker_index(b, off)];
  if (m->len < 4) return NULL;
  p = m->data;
  return gx_common_find_story(&doc->c, (gx_u32)p[0] | ((gx_u32)p[1] << 8) | ((gx_u32)p[2] << 16) | ((gx_u32)p[3] << 24));
}

/* Footnotes are listed under the text. Returns their height; draws them from y when asked. */
static int Notes(int draw, int y) {
  const gx_story *b; gx_u32 i, k; int no = 0, h = 0;
  if (!doc) return 0;
  b = doc->body;
  for (i = 0; i < b->tlen; i++) {
    gx_story *ns; gx_layout nl; const gx_u8 *hit = (const gx_u8 *)memchr(b->text + i, GM_FOOTREF, (size_t)(b->tlen - i));
    if (!hit) break;                                         /* a loop over the text took 0.7 s of every repaint */
    i = (gx_u32)(hit - b->text);
    if (!(ns = NoteAt(b, i))) continue;
    if (gx_layout_story(&doc->c, doc, ns, (gx_u16)((DOCW - 32) * 8), 0, Measure, NULL, &nl) != 0) continue;
    if (!no && draw) { MoveTo(4, y + 3); LineTo(124, y + 3); }
    if (!no) h = 6;
    no++;
    if (draw && nl.nlines) {
      char num[8]; int n = sprintf(num, "%d.", no), lh = (int)(nl.lines[0].height / 8);
      UseFont(0, 0); MoveTo(4, y + h + lh - 2); DrawText((Pointer)num, n);
      for (k = 0; k < nl.nlines; k++) DrawLineAt(ns, &nl.lines[k], 24, y + h, NULL);
    }
    for (k = 0; k < nl.nlines; k++) h += (int)(nl.lines[k].height / 8);
    gx_layout_free(&nl);
  }
  return h;
}

static int CellEdges(const gx_table *t, gx_u32 idx) {
  int all = (t->flags & GX_TABLE_NOBORDER) || (gx_table_style_flags(doc, t) & GTS_NO_BORDERS) ? 0 : 15;
  return gx_props_u8(&t->cells[idx].props, GP_BORDER, all);
}

static void DrawBoxedCell(const gx_table *t, gx_u32 k, const Rect *box) {
  gx_story *cs = gx_common_find_story(&doc->c, t->cells[k].story_oid); int e = CellEdges(t, k);
  if (cs) DrawCell(cs, box);
  Shade(box, (gx_u8)gx_table_cell_shade(doc, t, k));
  if (e == 15) FrameRect((Rect *)box);
  else {
    if (e & GX_EDGE_TOP) { MoveTo(box->h1, box->v1); LineTo(box->h2 - 1, box->v1); }
    if (e & GX_EDGE_BOTTOM) { MoveTo(box->h1, box->v2 - 1); LineTo(box->h2 - 1, box->v2 - 1); }
    if (e & GX_EDGE_LEFT) { MoveTo(box->h1, box->v1); LineTo(box->h1, box->v2 - 1); }
    if (e & GX_EDGE_RIGHT) { MoveTo(box->h2 - 1, box->v1); LineTo(box->h2 - 1, box->v2 - 1); }
  }
  if (k / t->cols == 0 && (gx_table_style_flags(doc, t) & GTS_HEAVY_HEAD)) { MoveTo(box->h1, box->v2 - 2); LineTo(box->h2 - 1, box->v2 - 2); }
}

static void DrawTableBlock(const gx_line *ln) {
  gx_table *t = gx_wdoc_find_table(doc, ln->table_oid);
  gx_u32 k, row = ln->row; const gx_line *first;
  if (!t || t->rows == 0 || t->cols == 0 || row >= t->rows) return;
  first = ln - row;
  SetTextFace(0);
  if (ln->rep) {                                  /* header rows again, above the row that starts the page */
    gx_u32 r; int y = (int)((ln->y - ln->rep) / 8) + topPad;
    for (r = 0; r < t->rows && (t->rowflags[r] & GX_ROW_HEADER); r++) {
      int h = (int)(first[r].height / 8);
      for (k = r * t->cols; k < (r + 1) * t->cols; k++) {
        Rect box, at;
        if (!BoxAt(t, first, k, &box)) continue;
        at = box; at.v1 = y; at.v2 = y + h + 1; at.h1 += ln->x / 8 - first[r].x / 8; at.h2 += ln->x / 8 - first[r].x / 8;
        DrawBoxedCell(t, k, &at);
      }
      y += h;
    }
  }
  for (k = row * t->cols; k < (row + 1) * t->cols; k++) {
    Rect box;
    if (!BoxAt(t, first, k, &box)) continue;
    DrawBoxedCell(t, k, &box);
    if (blk && t == cellTab && row >= blkR0 && row <= blkR1 && k % t->cols >= blkC0 && k % t->cols <= blkC1) { Rect in = box; InsetRect(&in, 1, 1); InvertRect(&in); }
  }
}

enum { tab_Insert = 360, tab_RowAbove, tab_RowBelow, tab_ColLeft, tab_ColRight, tab_DelRow, tab_DelCol, tab_Delete,
       tab_Merge, tab_Split, tab_Wider, tab_Narrower, tab_Taller, tab_Shorter, tab_AutoFit };
#define FIND_MAX 40

static int Ask(const char *msg, const char *yes, const char *other);
static void RulerClick(int x, unsigned mods);
static void SnapLayout(void);
static int AskText(const char *prompt, char *buf);
static int ReadInches(const char *p, gx_u16 *out, int max);
static void WriteInches(char *out, gx_u16 v);
static void DrawContents(void);
static void DrawFrom(int from);
static void CaretOff(void);
static int EnsureCaretVisible(void);
static int Follow(void);
static void RefreshAll(void);
static void RefreshLook(gx_u32 lo, gx_u32 hi, int below);
static void Relook(gx_u32 lo, gx_u32 hi, long delta, int below);
static void DrawLine(const gx_line *ln);
static void ParLook(const gx_line *ln, int part);

/* ---- caret and editing (stage 1: caret, click, type, delete, arrows, undo) ------------------- */

/* Table cells: when cellStory is set, caret/anchor are offsets into that cell's story, not the body. */
static gx_story *ES(void) { return cellStory ? cellStory : doc->body; }

/* Lines surely above lo8 or below hi8 are told without the two divisions that a line's exact place takes. */
#define Lo8(v1, oy) (((gx_s32)(v1) - (oy) - 4) * 8)
#define Hi8(v2, oy) (((gx_s32)(v2) - (oy) + 2) * 8)
#define Outside(ln, lo8, hi8) ((gx_s32)(ln)->y > (hi8) || (gx_s32)((ln)->y + (ln)->height) < (lo8))

/* Which cell (if any) is at document point x,y? */
static int CellHit(int x, int y, gx_table **tout, gx_u32 *idxout) {
  gx_u32 i, k; gx_s32 lo8 = Lo8(y, topPad), hi8 = Hi8(y, topPad);
  for (i = 0; i < lay.nlines; i++) {
    gx_table *t; const gx_line *ln = &lay.lines[i]; int v;
    if (!ln->table_oid) continue;                       /* one line a table row: look at the cells only of a row under y */
    if (Outside(ln, lo8, hi8)) continue;
    v = (int)(ln->y / 8) + topPad;
    if (y < v || y > (int)((ln->y + ln->height) / 8) + topPad) continue;
    t = gx_wdoc_find_table(doc, ln->table_oid);
    if (!t || t->rows == 0 || t->cols == 0) continue;
    for (k = 0; k < t->rows * t->cols; k++) {
      Rect b;
      if (BoxAt(t, ln - ln->row, k, &b) && x >= b.h1 && x < b.h2 && y >= b.v1 && y < b.v2) { *tout = t; *idxout = k; return 1; }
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
  const gx_story *s = ES(); unsigned char c = s->text[off];
  if (fcW && c >= 32 && c != 127 && fcGen == wgen && s == fcSt && off < fcEnd && off >= fcStart && fcW[c] != 255) return fcW[c];
  if (c == GM_FOOTREF) { const gx_eff *e = EffAt(ES(), off); return PxWidth(e->font, e->size8, e->face | GF_SUPER, '8'); }
  if (c == GM_FIELD) {
    char num[20]; int i, w = 0; const gx_eff *e = EffAt(ES(), off);
    FieldText(ES(), off, num);
    for (i = 0; num[i]; i++) w += PxWidth(e->font, e->size8, e->face, (unsigned char)num[i]);
    return w;
  }
  if (c < 32 || c == 127) return 0;
  { const gx_eff *e = EffAt(s, off); int w = PxWidth(e->font, e->size8, e->face, c); fcW = wcache[wlast]; fcGen = wgen; return w; }
}

/* The lines being edited and where they are drawn: the body, or the active cell. */
static gx_layout cellLay; static int haveCellLay = 0;
static const gx_layout *Active(int *ox, int *oy) {
  Rect b;
  *ox = 4; *oy = topPad;
  if (!cellStory) return &lay;
  if (haveCellLay) { gx_layout_free(&cellLay); haveCellLay = 0; }
  if (!cellTab) SetField((gx_u32)hfPage);
  if (!EditBox(&b) || LayCell(cellStory, &b, &cellLay) != 0) return NULL;
  haveCellLay = 1; *ox = b.h1 + 4; *oy = b.v1 + 1;
  return &cellLay;
}

/* Line numbers are long: ORCA/C multiplies an int index by the size of a line in 16 bits, which wraps after line 861. */
static long LineIn(const gx_layout *l, gx_u32 off) {    /* index of the text line holding off, or -1 */
  static gx_u32 was = 0;                                 /* mostly the line of the last time */
  gx_u32 i; long last = -1; const gx_line *ln = l->lines;
  if (was < l->nlines && !ln[was].table_oid && off >= ln[was].start && off < ln[was].start + ln[was].len) return (long)was;
  for (i = 0; i < l->nlines; i++, ln++) {
    if (ln->table_oid) continue;
    last = (long)i;
    if (off >= ln->start && off < ln->start + ln->len) { was = i; return (long)i; }
  }
  return last;
}
static long FindLine(gx_u32 off) { int ox, oy; const gx_layout *l; if (Unlaid(off)) LayTo(0, off); l = Active(&ox, &oy); return l ? LineIn(l, off) : -1; }

static int XAt(const gx_line *ln, gx_u32 off, int ox) {
  int x = ln->x / 8 + ox, gaps = !cellStory && ln->justify; gx_u32 i, end = ln->start + ln->len; const gx_u8 *t = ES()->text;
  if (off < end) end = off;
  for (i = ln->start; i < end; i++) {
    if (fcW && fcGen == wgen && fcSt == ES() && i >= fcStart && i < fcEnd) {      /* plain text of one look: add from the table */
      unsigned n = (unsigned)((fcEnd < end ? fcEnd : end) - i), left = n; const gx_u8 *p = t + i;
      for (; left && *p >= 32 && *p != 127 && fcW[*p] != 255 && !(gaps && *p == ' '); left--) x += fcW[*p++];
      i += n - left;
      if (i >= end) break;
    }
    x += t[i] == 9 ? TabW(ES(), i, TabOrg(ES(), ln) + x - ox - ln->x / 8) : CharW(i) + (gaps ? GapExtra(ln, i) : 0);
  }
  return x;
}

static void LineRect(const gx_line *ln, int oy, Rect *r) { r->v1 = oy + (int)(ln->y / 8); r->v2 = r->v1 + (int)(ln->height / 8) + 1; }

static int CaretRect(Rect *r, gx_u32 off) {
  int ox, oy; long li; const gx_layout *l;
  if (Unlaid(off)) LayTo(0, off);
  l = Active(&ox, &oy);
  if (!l || (li = LineIn(l, off)) < 0) return 0;
  LineRect(&l->lines[li], oy, r);
  r->h1 = XAt(&l->lines[li], off, ox); r->h2 = r->h1 + 1;
  return 1;
}

/* The part of the window that shows what is drawn now: in an update only a strip of it. */
static void Showing(Rect *r) {
  const Rect *b = &(**GetVisHandle()).rgnBBox;
  GetPortRect(r);
  if (b->v1 > r->v1) r->v1 = b->v1;
  if (b->v2 < r->v2) r->v2 = b->v2;
}
/* The selection as ranges: one, or one per line for a column selection. */
#define MAX_SEGS 40
static gx_u32 segLo[MAX_SEGS], segHi[MAX_SEGS];
static gx_u32 ColAt(const gx_line *ln, int x, int ox) {     /* offset in line ln nearest x */
  gx_u32 i; int acc = ln->x / 8 + ox, w;
  for (i = ln->start; i < ln->start + ln->len; i++) {
    if (ES()->text[i] == GM_CR || ES()->text[i] == 0x0B || ES()->text[i] == 0x0C) break;
    w = ES()->text[i] == 9 ? TabW(ES(), i, TabOrg(ES(), ln) + acc - ox - ln->x / 8) : CharW(i) + (cellStory ? 0 : GapExtra(ln, i));
    if (x < acc + w / 2) break;
    acc += w;
  }
  return i;
}
static int Segs(void) {
  gx_u32 lo = anchor < caret ? anchor : caret, hi = anchor < caret ? caret : anchor;
  int ox, oy, n = 0; long i, a, b; const gx_layout *l;
  if (lo == hi) return 0;
  segLo[0] = lo; segHi[0] = hi;
  if (!colMode || cellStory || !(l = Active(&ox, &oy))) return 1;
  a = LineIn(l, lo); b = LineIn(l, hi);
  for (i = a; a >= 0 && i <= b && n < MAX_SEGS; i++) {
    const gx_line *ln = &l->lines[i]; gx_u32 s0, e0;
    if (ln->table_oid) continue;
    s0 = ColAt(ln, colX0 < colX1 ? colX0 : colX1, ox); e0 = ColAt(ln, colX0 < colX1 ? colX1 : colX0, ox);
    if (e0 > s0) { segLo[n] = s0; segHi[n] = e0; n++; }
  }
  return n;
}
/* gx_story_format over every range of the selection, as one undo step; val NULL removes */
static int SelFormat(gx_u8 id, const void *val, gx_u32 vlen) {
  int n = Segs(), k, done1 = 0;
  for (k = 0; k < n; k++) if (gx_story_format(ES(), segLo[k], segHi[k] - segLo[k], id, val, vlen) == GX_OK) { if (done1) gx_story_undo_join(ES()); done1 = 1; }
  return done1 ? GX_OK : GX_E_FORMAT;
}

static void InvertCaret(void) {       /* inverts the caret, or the selection; the port must already be the window */
  Rect r;
  if (!Editable()) return;
  if (anchor == caret) {
    if (Unlaid(caret)) return;             /* it is below the window */
    if (CaretRect(&r, caret) && !(ruler && r.v1 < orgY + ruler)) {
      Rect vis; GetPortRect(&vis);
      if (r.v1 < vis.v2 && r.v2 > vis.v1) InvertRect(&r);      /* far off, its row is outside QuickDraw's range */
      caretShown = !caretShown;
    }
  } else {
    gx_u32 lo = anchor < caret ? anchor : caret, hi = anchor < caret ? caret : anchor, i;
    int ox, oy; const gx_layout *l = Active(&ox, &oy); Rect vis; gx_s32 lo8, hi8;
    if (!l) return;
    Showing(&vis); lo8 = Lo8(vis.v1, oy); hi8 = Hi8(vis.v2, oy);
    if (colMode && !cellStory) {
      int k, ns = Segs();
      for (k = 0; k < ns; k++) {
        long li = LineIn(l, segLo[k]);
        if (li < 0) continue;
        LineRect(&l->lines[li], oy, &r);
        r.h1 = XAt(&l->lines[li], segLo[k], ox); r.h2 = XAt(&l->lines[li], segHi[k], ox);
        if (r.h2 > r.h1) InvertRect(&r);
      }
    } else for (i = 0; i < l->nlines; i++) {
      const gx_line *ln = &l->lines[i];
      gx_u32 s0, e0;
      if (ln->table_oid || Outside(ln, lo8, hi8)) continue;       /* only lines in the window are measured: Select All took 18 s without this */
      if (oy + (int)(ln->y / 8) > vis.v2 || oy + (int)((ln->y + ln->height) / 8) + 1 < vis.v1) continue;
      s0 = lo > ln->start ? lo : ln->start;
      e0 = hi < ln->start + ln->len ? hi : ln->start + ln->len;
      if (s0 >= e0) continue;
      LineRect(ln, oy, &r);
      r.h1 = XAt(ln, s0, ox); r.h2 = XAt(ln, e0, ox);
      if (r.h2 > r.h1) InvertRect(&r);
    }
    caretShown = !caretShown;
  }
}
static void CaretOff(void) { if (docWindow && caretShown) { StartDoc(); InvertCaret(); } }
static void CaretOn(void)  { if (docWindow && !caretShown) { StartDoc(); InvertCaret(); } }

static gx_u32 PointOffset(int x, int y) {   /* document coordinates -> offset in the body or the active cell */
  gx_u32 i; long li = -1; int acc, ox, oy; gx_s32 lo8;
  const gx_layout *l; const gx_line *ln;
  if (behind && !cellStory) LayTo(y, 0);
  l = Active(&ox, &oy);
  if (!l) return caret;
  lo8 = Lo8(y, oy);
  for (i = 0; i < l->nlines; i++) {
    if (l->lines[i].table_oid) continue;
    li = (long)i;
    if ((gx_s32)(l->lines[i].y + l->lines[i].height) < lo8) continue;
    if (y < oy + (int)(l->lines[i].y / 8) + (int)(l->lines[i].height / 8) + 1) break;
  }
  if (li < 0) return caret;
  ln = &l->lines[li];
  acc = ln->x / 8 + ox;
  for (i = ln->start; i < ln->start + ln->len; i++) {
    int w;
    if (ES()->text[i] == GM_CR || ES()->text[i] == 0x0B) break;
    w = ES()->text[i] == 9 ? TabW(ES(), i, TabOrg(ES(), ln) + acc - ox - ln->x / 8) : CharW(i) + (cellStory ? 0 : GapExtra(ln, i));
    if (x < acc + w / 2) return i;
    acc += w;
  }
  if (i > ln->start && i == ln->start + ln->len && ES()->text[i - 1] == ' ') i--;   /* end of a wrapped line */
  return i;
}
static gx_u32 OffsetAtPoint(int x, int y) { return PointOffset(x, y); }

static int EnsureCaretVisible(void) {          /* returns 1 if the window scrolled */
  Rect vis, c; int newY, newX;
  if (!Editable() || !CaretRect(&c, caret)) return 0;
  GetPortRect(&vis);
  newY = vis.v1; newX = vis.h1;
  if (c.v1 - ruler < vis.v1) newY = c.v1 - ruler;
  else if (c.v2 > vis.v2) newY = c.v2 - (vis.v2 - vis.v1);
  if (c.h1 < vis.h1 || c.h2 > vis.h2) newX = c.h1 - (vis.h2 - vis.h1) / 2;
  if (docH == MAX_ROW && newY > MAX_ROW - base - (vis.v2 - vis.v1)) newY = MAX_ROW - base - (vis.v2 - vis.v1);      /* see KeepInRange */
  if (newY + base < 0) newY = -base;
  if (newX < 0) newX = 0;
  if (newY == vis.v1 && newX == vis.h1) return 0;
  ScrollTo(newX, newY + base);
  return 1;
}

static int typing = 0;       /* the edit is typed text: repaint only the lines that changed */

static void SnapLayout(void) {
  if (oldLines) { free(oldLines); oldLines = NULL; }
  oldN = 0; oldPages = pages.n; snapWanted = 1;
}

/* Relayout, keep the caret in view, and repaint. eoff is where the edit happened, delta the change in length.
 * If the line structure is unchanged only the lines near the edit are repainted; otherwise the whole window. */
static void RedrawAfterEdit(gx_u32 eoff, int delta);
/* Edit places for Go Back: older ones move with the text; typing in one spot counts once. */
static void NoteEdit(gx_u32 eoff, int delta) {
  int k;
  for (k = 0; k < nback; k++) if (backAt[k] > eoff) backAt[k] = delta < 0 && backAt[k] < eoff - delta ? eoff : backAt[k] + delta;
  backPos = 0;
  if (delta > 0) eoff += delta;
  if (nback && eoff + 40 > backAt[0] && backAt[0] + 40 > eoff) { backAt[0] = eoff; return; }
  backAt[2] = backAt[1]; backAt[1] = backAt[0]; backAt[0] = eoff;
  if (nback < 3) nback++;
}
/* After a typed edit that moved lines: the first row that can differ from the screen, or 0 to draw everything.
 * Everything above the edited paragraph that kept its place is already right. */
static int ChangedFrom(gx_u32 eoff) {
  const gx_story *b = doc->body; gx_u32 i, ps = 0; int y, oy;
  if (!oldLines || (oldPages != pages.n && !behind) || doc->sect.columns > 1 || gx_sect_count(doc) != 1 || !b->tlen || !b->npars) return 0;
  gx_story_par_index(b, eoff < b->tlen ? eoff : b->tlen - 1, &ps);
  for (i = 0; i < lay.nlines && i < oldN; i++) {
    const gx_line *n = &lay.lines[i], *o = &oldLines[i];
    if (n->start + n->len > ps || n->start != o->start || n->len != o->len || n->x != o->x || n->y != o->y ||
        n->height != o->height || n->width != o->width || n->table_oid != o->table_oid) break;
  }
  if (i >= lay.nlines || i >= oldN) return 0;
  y = (int)(lay.lines[i].y / 8); oy = (int)(oldLines[i].y / 8);
  return (oy < y ? oy : y) + topPad;
}

static void RepaintLine(const gx_line *n, const Rect *vis) {
  Rect band; band.v1 = (int)(n->y / 8) + topPad; band.v2 = band.v1 + (int)(n->height / 8) + 1;
  if (band.v2 < vis->v1 || band.v1 > vis->v2) return;
  if (n > lay.lines && n[-1].table_oid && n[-1].page == n->page) band.v1++;        /* its first row is the table's bottom line */
  band.h1 = 5; band.h2 = 3 + (int)(pages.p[n->page].w / 8);        /* leave the page's edges */
  EraseRect(&band);
  SetField(n->page);
  DrawLine(n);
  /* the band also took the last row of the paragraph above and the first of the one below */
  if (n > lay.lines && n->start && doc->body->text[n->start - 1] == GM_CR) ParLook(n - 1, -1);
  if (n + 1 < lay.lines + lay.nlines && n->start + n->len && doc->body->text[n->start + n->len - 1] == GM_CR) ParLook(n + 1, 1);
  DrawPageBorder(n->page);                  /* the erased band crossed it */
}

static void RedrawAfterEdit(gx_u32 eoff, int delta) {
  dirty = 1;
  Rect vis, was; gx_u32 i; int full = 1, scrolled, big = !typing && (delta > 1 || delta < -1);
  if (!cellStory) NoteEdit(eoff, delta);              /* delta is 0 only for a new look in a cell, header or footer */
  StartDoc();
  if (cellStory) {                       /* cell text changed: relayout, repaint just the cell if nothing else moved */
    int same = 0; Rect b; gx_u32 at = 0;
    if (!cellTab) InvalFace();           /* header or footer: the body's lines and pages do not depend on it */
    else { const gx_line *t = TableLine(cellTab); if (t) at = t->start; same = !LayoutAfterCell(); }
    if (caret > CaretMax()) caret = CaretMax();
    if (anchor > CaretMax()) anchor = CaretMax();
    snapWanted = 0;
    scrolled = delta ? Follow() : 0;     /* a new look (delta 0) leaves the window where it is */
    StartDoc();
    if (same && !scrolled && cellTab && CellBox(cellTab, cellIdx, &b)) {
      Rect e; e.v1 = b.v1 + 1; e.h1 = b.h1 + 1; e.v2 = b.v2 - 1; e.h2 = b.h2 - 1;
      EraseRect(&e);
      DrawBoxedCell(cellTab, cellIdx, &b);
      caretShown = 0; InvertCaret();
    } else if (cellTab && !scrolled) DrawFrom(ChangedFrom(at));         /* from the table's first row down */
    else DrawContents();
    if (oldLines) { free(oldLines); oldLines = NULL; oldN = 0; }
    return;
  }
  LayoutAfterEdit(eoff, delta);
  if (caret > CaretMax()) caret = CaretMax();
  if (anchor > CaretMax()) anchor = CaretMax();
  GetPortRect(&was); was.v1 += base; was.v2 += base;
  scrolled = Follow();
  StartDoc(); was.v1 -= base; was.v2 -= base;
  snapWanted = 0;
  if (!scrolled && !big && doc->sect.columns <= 1 && gx_sect_count(doc) == 1 && delta != 0 && dirtyLo <= dirtyHi) {
    full = 0;                                   /* the layout was patched: repaint the lines it names */
    GetPortRect(&vis);
    for (i = dirtyLo; i < dirtyHi; i++) RepaintLine(&lay.lines[i], &vis);
    caretShown = 0; DrawRuler(); InvertCaret();
  } else if (!scrolled && !big && oldLines && oldN == lay.nlines && doc->sect.columns <= 1 && gx_sect_count(doc) == 1) {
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
        if (dirty && !n->table_oid) RepaintLine(n, &vis);
      }
      caretShown = 0;
      DrawRuler();
      InvertCaret();
    }
  }
  if (full) {
    int from = delta != 0 ? ChangedFrom(eoff) : 0;
    if (delta != 0 && dirtyLo <= dirtyHi && dirtyLo < lay.nlines && doc->sect.columns <= 1 && gx_sect_count(doc) == 1)
      from = (int)(lay.lines[dirtyLo].y / 8) + topPad;      /* patched in place: nothing above moved */
    if (scrolled) {                          /* the rows the scroll exposed have not been drawn either */
      GetPortRect(&vis);
      if (vis.h1 != was.h1 || vis.v1 < was.v1) from = 0;
      else if (from > was.v2) from = was.v2;
    }
    if (from || scrolled) DrawFrom(from); else DrawContents();
  }
  if (oldLines) { free(oldLines); oldLines = NULL; oldN = 0; }
}

static void EnterCell(gx_table *t, gx_u32 idx, int atEnd) {
  gx_story *cs;
  if (idx >= t->rows * t->cols) return;
  cs = gx_common_find_story(&doc->c, t->cells[idx].story_oid);
  if (!cs) return;
  CaretOff();
  RecalcTable(cellTab);
  if (!cellStory) bodyCaret = caret;
  cellStory = cs; cellTab = t; cellIdx = idx; blk = 0;
  anchor = caret = 0;
  if (atEnd) { anchor = caret = CaretMax(); }
  StartDoc();
  CaretOn();
}

/* Stored table formulas follow their cells: run on leaving a cell and after the table changes. */
static void RecalcTable(gx_table *t) { if (t && gx_table_recalc(doc, t)) { dirty = 1; RefreshAll(); CaretOff(); } }

static void ExitCell(void) {
  gx_table *was = cellTab;
  if (!cellStory) return;
  CaretOff();
  cellStory = NULL; cellTab = NULL; blk = 0;
  caret = anchor = bodyCaret;
  RecalcTable(was);
  StartDoc();
  CaretOn();
}

static void DrawContents(void);
static void SetCaret(gx_u32 off, int extend) {
  pendFace = pendFont = pendSize = -1;
  CaretOff();
  if (!cellStory && off < doc->body->tlen) {          /* the table paragraph itself is not text: step over it */
    gx_u32 st = 0; gx_story_par_index(doc->body, off, &st);
    if (gx_wdoc_table_at(doc, off)) off = (off >= caret || st == 0) ? st + 2 : st - 1;
  }
  caret = off;
  if (!extend) anchor = off;
  StartDoc();
  if (colMode && !colDrag) { Rect r; if (CaretRect(&r, off)) { colX1 = r.h1; if (!extend) colX0 = r.h1; } }
  EnsureCaretVisible();
  CaretOn();
}

static gx_u32 SelLo(void) { return anchor < caret ? anchor : caret; }
static gx_u32 SelHi(void) { return anchor < caret ? caret : anchor; }

static void RefreshAll(void);
static int DeleteSelection(void) {            /* removes the selected text; returns 1 if there was any */
  gx_u32 lo = SelLo(), hi = SelHi();
  if (lo == hi) return 0;
  if (colMode && !cellStory) {                 /* a rectangle: each line's piece, from the bottom up */
    int n = Segs(), k;
    CaretOff();
    for (k = n - 1; k >= 0; k--) if (gx_story_delete(ES(), segLo[k], segHi[k] - segLo[k]) == GX_OK && k < n - 1) gx_story_undo_join(ES());
    caret = anchor = n ? segLo[0] : lo; colMode = 0; RefreshAll();
    return 1;
  }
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

#define MAX_FRAGS 24
static struct { gx_u32 at, len; gx_u8 style; gx_props props; } frag[MAX_FRAGS];
static int nfrag = 0; static gx_u32 fragChars = 0, fragDoc = 0;
static const gx_u8 runProp[5] = { GP_FONT, GP_SIZE, GP_FACE, GP_COLOR, GP_BG };

static void NoteRun(gx_u32 i, gx_u32 at) {      /* the character at i lands at `at` in the clip */
  gx_u32 st; const gx_run *r = &ES()->runs[gx_story_run_index(ES(), i, &st)];
  if (nfrag && frag[nfrag - 1].style == r->style && gx_props_equal(&frag[nfrag - 1].props, &r->props)) { frag[nfrag - 1].len = at + 1 - frag[nfrag - 1].at; return; }
  if (nfrag == MAX_FRAGS) return;
  frag[nfrag].at = at; frag[nfrag].len = 1; frag[nfrag].style = r->style;
  if (gx_props_copy(&frag[nfrag].props, &r->props) == GX_OK) nfrag++;
}

static void DoCopy(void) {
  gx_u32 i, n = 0, max = 0; gx_u8 *buf; int ns, k;
  if (!Editable() || SelLo() == SelHi()) return;
  ns = Segs();
  for (k = 0; k < ns; k++) max += segHi[k] - segLo[k] + 1;
  buf = (gx_u8 *)malloc(max + 1);
  if (!buf) return;
  while (nfrag) gx_props_free(&frag[--nfrag].props);
  for (k = 0; k < ns; k++) {
    if (k) buf[n++] = 0x0D;                      /* a column selection pastes as lines */
    for (i = segLo[k]; i < segHi[k]; i++) {
      gx_u8 c = ES()->text[i];
      if (c >= 32 && c != 127) { NoteRun(i, n); buf[n++] = c; }
      else if (c == GM_CR || c == 0x0B) buf[n++] = 0x0D;
      else if (c == 9) buf[n++] = 9;
    }
  }
  fragChars = n; fragDoc = docGen;
  ZeroScrap();
  PutScrap((LongWord)n, 0, (Pointer)buf);
  free(buf);
}

static gx_u32 pastedAt = 0, pastedLen = 0;
static int Ask(const char *msg, const char *yes, const char *other);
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
    if (c == 0x0D) buf[n++] = cellStory && cellTab ? ' ' : GM_CR;
    else if (c == 9 || (c >= 32 && c != 127)) buf[n++] = c;
  }
  HUnlock(h);
  pastedAt = SelLo(); pastedLen = n;
  InsertBytes(buf, n);
  free(buf);
}

/* Paste with the fonts and styles it was copied with (kept here: the scrap itself is text only). */
static void PasteFormatted(void) {
  int k, i;
  if (fragDoc != docGen || GetScrapSize(0) != fragChars || !nfrag) { Ask("No formatting was copied from this document.", "OK", NULL); return; }
  DoPaste();
  CaretOff();
  for (k = 0; k < nfrag; k++) {
    gx_u32 at = pastedAt + frag[k].at, len = frag[k].len, vl; const gx_u8 *v;
    if (frag[k].at + len > pastedLen) break;
    if (gx_story_set_run_style(ES(), at, len, frag[k].style) == GX_OK) gx_story_undo_join(ES());
    for (i = 0; i < 5; i++) {
      v = gx_props_get(&frag[k].props, runProp[i], &vl);
      if (gx_story_format(ES(), at, len, runProp[i], v, v ? vl : 0) == GX_OK) gx_story_undo_join(ES());
    }
  }
  RefreshLook(pastedAt, pastedAt + pastedLen, 0); CaretOn();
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
static gx_u32 LineStart(gx_u32 o) { long li = FindLine(o); return li >= 0 ? lay.lines[li].start : o; }
static gx_u32 LineEnd(gx_u32 o) {
  long li = FindLine(o); gx_u32 e;
  if (li < 0 || cellStory) return o;
  e = lay.lines[li].start + lay.lines[li].len;
  if (e > lay.lines[li].start && (ES()->text[e - 1] == GM_CR || ES()->text[e - 1] == 0x0B)) e--;
  return e;
}

/* Give the character just typed at `at` the pending style; it stays on while you type and undoes with the character. */
static void ApplyPending(gx_u32 at) {
  int any = 0; gx_u8 v[2];
  if (pendFace >= 0) { v[0] = (gx_u8)pendFace; if (gx_story_format(ES(), at, 1, GP_FACE, v, 1) == GX_OK) { gx_story_undo_join(ES()); any = 1; } }
  if (pendFont >= 0) { v[0] = (gx_u8)pendFont; if (gx_story_format(ES(), at, 1, GP_FONT, v, 1) == GX_OK) { gx_story_undo_join(ES()); any = 1; } }
  if (pendSize >= 0) { v[0] = (gx_u8)(pendSize * 8); v[1] = (gx_u8)((pendSize * 8) >> 8); if (gx_story_format(ES(), at, 1, GP_SIZE, v, 2) == GX_OK) { gx_story_undo_join(ES()); any = 1; } }
  if (any) RefreshLook(at, at + 1, 0);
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

static void ClearBlock(void);
static void PageMove(int dir, int extend);
static void ClearAllFormatting(void);
static void MovePar(int dir);
static void Promote(int dir);
static void ListLevel(int dir);
static void TypeKey(int c, unsigned mods) {
  gx_u8 b; Rect r; long li; int ext = (mods & 0x0200) != 0 || extMode, arrow = c == 0x08 || c == 0x15 || c == 0x0A || c == 0x0B;
  if (!docWindow || !Editable()) return;   /* the document stays loaded after Close */
  if (extMode && c == 0x1B) { extMode = 0; SetCaret(caret, 0); return; }
  if (!arrow) extMode = 0;
  if (colMode && !arrow && c != 0x7F && c != 0x06) { colMode = 0; CheckMItem(0, 632); if (anchor != caret) SetCaret(caret, 0); ext = (mods & 0x0200) != 0; }
  if ((mods & 0x1000) && !cellStory && arrow) {          /* Control-arrows: move the paragraph, change its level */
    if (c == 0x0B) MovePar(-1); else if (c == 0x0A) MovePar(1); else Promote(c == 0x08 ? -1 : 1);
    return;
  }
  if ((mods & 0x0100) && (mods & 0x0800) && (c == 0x0B || c == 0x0A)) { PageMove(c == 0x0B ? -1 : 1, ext); return; }
  if (blk) {                                     /* a selected block of cells: Delete empties it, other keys drop it */
    if (c == 0x7F) { ClearBlock(); return; }
    blk = 0; StartDoc(); DrawContents();
    if (c == 0x1B) return;
  }
  if (cellStory && !cellTab && c == 0x1B) { ExitCell(); StartDoc(); DrawContents(); return; }
  if (cellStory && cellTab) {
    gx_u32 ncell = cellTab->rows * cellTab->cols;
    if (c == 0x09) {                               /* Tab: next cell (shift-Tab: previous) */
      int back = ext || (mods & 0x0900);                      /* Shift, Option or Apple + Tab: previous */
      gx_u32 k = cellIdx;
      while (back ? k > 0 : k + 1 < ncell) { k = back ? k - 1 : k + 1; if (!(cellTab->cells[k].flags & 1)) { EnterCell(cellTab, k, 0); break; } }
      return;
    }
    if (c == 0x0D && !ext) return;                 /* one paragraph per cell; Shift-Return breaks a line */
    if (c == 0x0B || c == 0x0A) {                  /* up / down: the next line, else the same column of the next row */
      gx_u32 cols = cellTab->cols; int ox, oy; const gx_layout *l = Active(&ox, &oy);
      long cl = l ? LineIn(l, caret) : -1;
      if (cl >= 0 && CaretRect(&r, caret) && (c == 0x0B ? cl > 0 : cl + 1 < (long)l->nlines)) SetCaret(PointOffset(r.h1, c == 0x0B ? r.v1 - 2 : r.v2 + 2), ext);
      else if (c == 0x0B && cellIdx >= cols) EnterCell(cellTab, gx_table_anchor(cellTab, cellIdx - cols), 0);
      else if (c == 0x0A && cellIdx + cols < ncell) EnterCell(cellTab, gx_table_anchor(cellTab, cellIdx + cols), 0);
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
        if (ny + base >= 0) SetCaret(OffsetAtPoint(r.h1, ny), ext);
      }
      return;
    case 0x7F:   /* delete key: remove the selection, or the character before the caret */
      if (DeleteSelection()) return;
      if (caret == 0) return;
      if (!cellStory && gx_wdoc_table_at(doc, caret - 1)) { SysBeep(); return; }   /* a table goes by Table > Delete Table */
      if (mods & 0x0800) { anchor = WordLeft(caret); DeleteSelection(); return; }   /* Option-Delete: previous word */
      CaretOff(); SnapLayout();
      if (gx_story_delete(ES(), caret - 1, 1) == GX_OK) { caret--; anchor = caret; RedrawAfterEdit(caret, -1); }
      return;
    case 0x06:   /* control-F: forward delete; with Option, the next word */
      if (DeleteSelection()) return;
      if ((mods & 0x0800) && caret < CaretMax()) { anchor = WordRight(caret); DeleteSelection(); return; }
      if (caret >= CaretMax()) return;
      if (!cellStory && caret + 1 < doc->body->tlen && gx_wdoc_table_at(doc, caret + 1)) { SysBeep(); return; }
      CaretOff(); SnapLayout();
      if (gx_story_delete(ES(), caret, 1) == GX_OK) { anchor = caret; RedrawAfterEdit(caret, -1); }
      return;
    default: break;
  }
  if (c == 0x0D) b = ext ? 0x0B : GM_CR;              /* Shift-Return: a new line in the same paragraph */
  else if (c == 9) b = 9;
  else if ((c >= 32 && c < 127) || c >= 128) b = (gx_u8)c;
  else return;
  if (b == 9 && !cellStory && anchor == caret) {        /* at the start of a list item: change its level */
    gx_u32 st = 0; gx_story_par_index(doc->body, caret, &st);
    if (caret == st && EffAt(doc->body, st)->list) { ListLevel((mods & 0x0200) ? -1 : 1); return; }
  }
  if (anchor != caret) { InsertBytes(&b, 1); return; }
  if (b == GM_CR && !cellStory) {
    gx_u32 st = 0, pi = gx_story_par_index(doc->body, caret, &st);
    if (doc->body->pars[pi].len == 1 && EffAt(doc->body, st)->list) {
      if (EffAt(doc->body, st)->level) { ListLevel(-1); return; }
      CaretOff();
      if (gx_story_par_prop(doc->body, st, GP_LIST, NULL, 0) == GX_OK) RefreshLook(st, st, 1);
      return;
    }
  }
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

/* After a story undo or redo: lay out and draw only what it changed (a whole layout takes most of a minute on a
 * long document). was is the story's length before. */
static void RefreshUndone(gx_u32 was) {
  const gx_story *s = doc->body; gx_u32 end;
  if (caret > CaretMax()) caret = CaretMax();
  anchor = caret;
  if (cellStory) { SnapLayout(); RedrawAfterEdit(0, 0); return; }
  if (glay.nsect != 1 || gx_sect_count(doc) != 1) { RefreshAll(); return; }     /* sections set the width of everything below them */
  end = s->tlen - s->chg_tail;
  if (memchr(s->text + s->chg_head, GM_FOOTREF, (size_t)(end - s->chg_head))) notesH = -1;
  /* a range that ends with a paragraph can have changed its list: the numbers below follow */
  Relook(s->chg_head, end, (long)s->tlen - (long)was, end == s->tlen || gx_story_par_index(s, s->chg_head, NULL) != gx_story_par_index(s, end, NULL));
}

static void DoUndoRedo(int redo) {
  gx_u32 was;
  if (!Editable()) return;
  oldN = 0; if (oldLines) { free(oldLines); oldLines = NULL; }
  if (!cellStory && gx_page_undo(doc, &pageUndo, redo)) { anchor = caret; RefreshAll(); }
  else {
    was = ES()->tlen; CaretOff();              /* only changed lines are drawn: the selection can be on others */
    if ((redo ? gx_story_redo(ES()) : gx_story_undo(ES())) != GX_OK) { CaretOn(); return; }
    RefreshUndone(was);
  }
  StartDoc(); CaretOn();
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

/* A Control-click: select what is under the pointer unless it is in the selection, then the menu for it. */
static const pn_item textMenu[7] = {
  { "Cut", 251, 0 }, { "Copy", 252, 0 }, { "Paste", 253, 0 },
  { "Bold", 270, 1 }, { "Italic", 271, 0 }, { "Underline", 272, 0 },
  { "Indent and Spacing...", 701, 1 } };
static const pn_item cellMenu[7] = {
  { "Cut", 251, 0 }, { "Copy", 252, 0 }, { "Paste", 253, 0 },
  { "Insert Row", tab_RowAbove, 1 }, { "Insert Column", tab_ColLeft, 0 }, { "Delete Rows", tab_DelRow, 0 }, { "Delete Columns", tab_DelCol, 0 } };

static void SelectWordAt(gx_u32 off) {
  const gx_u8 *t = ES()->text; gx_u32 lo = off, hi = off;
  if (off < CaretMax() && IsWordByte(t[off])) {
    while (lo > 0 && IsWordByte(t[lo - 1])) lo--;
    while (hi < CaretMax() && IsWordByte(t[hi])) hi++;
  } else if (off < CaretMax() && t[off] != GM_CR) hi = off + 1;
  CaretOff(); anchor = lo; caret = hi; CaretOn();
}

static void ContextClick(Point p) {
  gx_table *ht; gx_u32 hidx, off, r, c; Rect hb; int inCell = 0, held = 0, id;
  if (cellStory && !cellTab && EditBox(&hb) && PtInRect(&p, &hb)) ;                  /* in the header or footer */
  else if (CellHit(p.h, p.v, &ht, &hidx)) {
    inCell = 1;
    r = hidx / ht->cols; c = hidx % ht->cols;
    held = blk && cellTab == ht && r >= blkR0 && r <= blkR1 && c >= blkC0 && c <= blkC1;
    if (!held) {
      BlockOff();
      if (cellStory && !cellTab) ExitCell();
      if (!(cellStory && cellTab == ht && cellIdx == hidx)) EnterCell(ht, hidx, 0);
    }
  } else if (cellStory) { int was = !cellTab; ExitCell(); if (was) { StartDoc(); DrawContents(); } }
  if (!held) {
    StartDoc();
    off = PointOffset(p.h, p.v);
    if (!(anchor != caret && off >= SelLo() && off < SelHi())) {
      SetCaret(off, 0);                       /* drops the pending style and scrolls as a click would */
      SelectWordAt(caret);
    }
  }
  id = pn_popup(docWindow, inCell ? cellMenu : textMenu, 7, lastEvent.where);
  if (id) PanelCommand(id);
  else StartDoc();
}

static void EditHF(gx_u32 page, int footer);
static void ClickInContent(void) {
  Point p; gx_u32 off, lo, hi; int clicks;
  const gx_u8 *t;
  if (!Editable()) return;
  p = lastEvent.where;
  StartDoc();
  GlobalToLocal(&p);
  if (ruler && p.v < orgY + RULER_H) { RulerClick(p.h, lastEvent.modifiers); return; }
  if (lastEvent.modifiers & controlKey) { ContextClick(p); return; }
  clicks = ClickCount();
  {
    gx_table *ht; gx_u32 hidx; Rect hb;
    if (cellStory && !cellTab && EditBox(&hb) && p.h >= hb.h1 && p.h < hb.h2 && p.v >= hb.v1 && p.v < hb.v2) ;
    else if (CellHit(p.h, p.v, &ht, &hidx)) {
      if (painter) { PaintEdge(ht, hidx, p.h, p.v); return; }
      BlockOff();
      if (cellStory && !cellTab) ExitCell();
      if (!(cellStory && cellTab == ht && cellIdx == hidx)) { EnterCell(ht, hidx, 0); }
    } else {
      if (cellStory) { int was = !cellTab; ExitCell(); if (was) { StartDoc(); DrawContents(); } }
      if (clicks == 2) {                  /* a double click in a top or bottom margin opens the header or footer */
        gx_u32 k;
        for (k = 0; k < pages.n; k++) {
          gx_sect s; int top = (int)(pages.p[k].y / 8) + topPad, bot = top + (int)(pages.p[k].h / 8);
          if (p.v < top || p.v >= bot) continue;
          PageSect(k, &s);
          if (p.v < top + Px(s.mt)) { EditHF(k, 0); return; }
          if (p.v >= bot - Px(s.mb)) { EditHF(k, 1); return; }
        }
      }
    }
  }
  off = PointOffset(p.h, p.v);
  t = ES()->text;
  if ((lastEvent.modifiers & 0x0200) || extMode) { SetCaret(off, 1); colX1 = p.h; return; }
  if (colMode && anchor != caret) { CaretOff(); anchor = caret; }
  colX0 = colX1 = p.h;
  if (clicks >= 3) {                     /* paragraph */
    lo = off; hi = off;
    while (lo > 0 && t[lo - 1] != GM_CR) lo--;
    while (hi < CaretMax() && t[hi] != GM_CR) hi++;
    CaretOff(); anchor = lo; caret = hi; CaretOn();
    return;
  }
  if (clicks == 2) { SelectWordAt(off); return; }      /* word */
  SetCaret(off, 0);                      /* single click: place the caret, then drag to select */
  while (StillDown(0)) {
    Point q;
    StartDoc();
    GetMouse(&q);
    off = PointOffset(q.h, q.v);
    if (colMode ? off != caret || q.h != colX1 : off != caret) { CaretOff(); colX1 = q.h; colDrag = 1; SetCaret(off, 1); colDrag = 0; }
  }
}

/* Shading and border of a line's paragraph. A line and its neighbour share a pixel row: part 1 is a line's first row
 * alone, -1 its last. */
static void ParLook(const gx_line *ln, int part) {
  const gx_story *b = doc->body; gx_u32 ps, pi; gx_u8 sh; int framed, cl, cr; Rect r;
  if (!b->npars || ln->table_oid) return;
  pi = gx_story_par_index(b, ln->start, &ps);
  sh = gx_props_u8(&b->pars[pi].props, GP_SHADING, 255);
  framed = gx_props_u8(&b->pars[pi].props, GP_BORDER, 0) != 0;
  if (sh == 255 && !framed) return;
  ColSpan(ln, &cl, &cr);
  r.v1 = (int)(ln->y / 8) + topPad; r.v2 = r.v1 + (int)(ln->height / 8) + 1; r.h1 = cl - 2; r.h2 = cr + 2;
  if (part > 0) r.v2 = r.v1 + 1; else if (part < 0) r.v1 = r.v2 - 1;
  Shade(&r, sh);
  if (!framed) return;
  MoveTo(r.h1, r.v1); LineTo(r.h1, r.v2 - 1); MoveTo(r.h2, r.v1); LineTo(r.h2, r.v2 - 1);
  if (part >= 0 && ln->start == ps) { MoveTo(r.h1, r.v1); LineTo(r.h2, r.v1); }
  if (part <= 0 && ln->start + ln->len >= ps + b->pars[pi].len) { MoveTo(r.h1, r.v2 - 1); LineTo(r.h2, r.v2 - 1); }
}

static void DrawLine(const gx_line *ln) {
  const gx_story *b = doc->body; const gx_eff *e;
  if (ln->table_oid) { DrawTableBlock(ln); return; }
  DrawLineAt(b, ln, 4, topPad, ln);
  if (ln->start == 0 || b->text[ln->start - 1] == GM_CR) {
    e = EffAt(b, ln->start);
    if (e->list) {                      /* bullet or number in the room the list indent leaves */
      static char m[40]; int n, w = 0, k, x = ln->x / 8 + 4 - RulerX(GX_LIST_INDENT) + 8, h = (int)(ln->height / 8);
      int outline = e->list == GL_OUTLINE;
      gx_list_marker(&doc->c, b, ln->start, m); n = (int)strlen(m);
      UseFont(0, 0);
      if (outline) { for (k = 0; k < n; k++) w += CharWidth(m[k]); x = ln->x / 8 + 4 - w - 4; }   /* 1.1.1. grows leftwards */
      MoveTo(x, (int)(ln->y / 8) + topPad + h + 1 - (h / 5 > 3 ? h / 5 : 3));
      DrawText((Pointer)m, n);
    }
  }
  if (ln->len && b->text[ln->start + ln->len - 1] == 0x0C) {       /* page break: a dashed rule */
    int x, cl, cr, v = (int)(ln->y / 8) + topPad + (int)(ln->height / 16);    /* mid-line: the next line erases its own top */
    ColSpan(ln, &cl, &cr);
    for (x = cl; x + 6 <= cr; x += 12) { MoveTo(x, v); LineTo(x + 6, v); }
  }
  ParLook(ln, 0);
}

/* Marks every eighth of an inch (nine points), numbers each inch; the triangles are the caret paragraph's indents:
 * first line at the top, left and right below. Click sets the left indent, Shift-click the right, Option-click the first line. */
static void Tri(int x, int v) { MoveTo(x - 3, v); LineTo(x + 3, v); MoveTo(x - 2, v + 1); LineTo(x + 2, v + 1); MoveTo(x, v + 2); LineTo(x, v + 2); }

/* Window x of the left and right edge of the caret's text column. */
static void CaretColumn(int *l, int *r) {
  long i = cellStory ? -1 : FindLine(caret);
  if (i >= 0) ColSpan(&lay.lines[i], l, r);
  else { gx_sect s; PageSect(CurPage(), &s); *l = 4 + Px(s.ml); *r = *l + Px(gx_sect_colwidth(&s)); }
}

static void DrawRuler(void) {
  Rect r; int k, tl, tr; char t[8]; const gx_eff *e;
  if (!ruler || !Editable()) return;
  CaretColumn(&tl, &tr);
  SetRect(&r, orgX, orgY, orgX + 640, orgY + RULER_H); EraseRect(&r);
  MoveTo(orgX, orgY + RULER_H - 1); LineTo(orgX + 640, orgY + RULER_H - 1);
  UseFont(0, 0); SetTextFace(0);
  for (k = 0; ; k++) {
    int x = tl + (int)((long)k * 9 * zoom / 100);
    if (x > tr) break;
    MoveTo(x, orgY + RULER_H - 2); LineTo(x, orgY + RULER_H - (k % 8 == 0 ? 7 : k % 4 == 0 ? 5 : 3));
    if (k && k % 8 == 0) { int n = sprintf(t, "%d", k / 8); MoveTo(x - 3, orgY + 8); DrawText((Pointer)t, n); }
  }
  e = EffAt(ES(), caret);
  if (!cellStory) {
    for (k = 0; k < (int)e->tabn; k++) {
      int x = tl + RulerX((int)(e->tabs[k * 3] | (e->tabs[k * 3 + 1] << 8)));
      int v = orgY + RULER_H - 7, kind = e->tabs[k * 3 + 2];       /* the foot points the way the text runs; a dot marks decimal */
      if (x > tr) continue;
      MoveTo(x, v); LineTo(x, v + 5);
      MoveTo(kind == GTAB_LEFT ? x : x - 4, v + 5); LineTo(kind == GTAB_RIGHT ? x : x + 4, v + 5);
      if (kind == GTAB_DECIMAL) { MoveTo(x + 3, v + 2); LineTo(x + 4, v + 2); }
    }
    Tri(tl + RulerX(e->indent_l + e->indent_first), orgY + 1);
    Tri(tl + RulerX(e->indent_l), orgY + RULER_H - 5);
    Tri(tr - RulerX(e->indent_r), orgY + RULER_H - 5);
  }
}

/* 24 points in from the paper edge, as the section asks. */
static void DrawPageBorder(gx_u32 k) {
  gx_sect s; Rect r; int in;
  if (k >= pages.n) return;
  PageSect(k, &s);
  if (!s.border) return;
  in = Px(192);
  r.v1 = (int)(pages.p[k].y / 8) + topPad + in; r.v2 = (int)(pages.p[k].y / 8) + topPad + (int)(pages.p[k].h / 8) - in;
  r.h1 = 4 + in; r.h2 = 4 + (int)(pages.p[k].w / 8) - in;
  if (s.border == GPB_THICK) SetPenSize(4, 2);
  FrameRect(&r);
  SetPenSize(1, 1);
  if (s.border == GPB_DOUBLE) { InsetRect(&r, 4, 2); FrameRect(&r); }
  if (s.border == GPB_SHADOW) { SetPenSize(4, 2); MoveTo(r.h1 + 4, r.v2); LineTo(r.h2, r.v2); LineTo(r.h2, r.v1 + 2); SetPenSize(1, 1); }
}

static void DrawPage(gx_u32 k, const Rect *vis) {
  Rect pr, box; int f;
  pr.v1 = (int)(pages.p[k].y / 8) + topPad; pr.v2 = pr.v1 + (int)(pages.p[k].h / 8);
  pr.h1 = 3; pr.h2 = 5 + (int)(pages.p[k].w / 8);
  if (pr.v2 < vis->v1 || pr.v1 > vis->v2) return;
  FrameRect(&pr);
  DrawPageBorder(k);
  for (f = 0; f < 2; f++) {
    gx_story *st = gx_common_find_story(&doc->c, HFStory(k, f));
    int editing = cellStory && !cellTab && (gx_u32)hfPage == k && hfFoot == f;
    if (!st && !editing) continue;
    if (!HFBox(k, f, &box)) continue;
    SetField(k);
    if (st) DrawCell(st, &box);
    if (editing) { int x; for (x = box.h1; x < box.h2; x += 8) { MoveTo(x, f ? box.v1 - 1 : box.v2); Line(4, 0); } }
  }
}

static int noCaret = 0;
static void DrawContents(void) {
  Rect r; gx_u32 i; gx_s32 lo8, hi8;
  GetPortRect(&r);
  EraseRect(&r);
  caretShown = 0; curFont = -1;
  orgX = r.h1; orgY = r.v1;
  if (!doc || !haveLay || docTextIsMessage) { DrawMessage(&r); return; }
  if (behind) { inDraw = 1; LayTo(r.v2 + (r.v2 - r.v1), 0); inDraw = 0; if (!haveLay) return; }
  if (docWindow) Showing(&r);              /* in an update only part is visible: skip the lines above and below it */
  lo8 = Lo8(r.v1, topPad); hi8 = Hi8(r.v2, topPad);
  for (i = 0; i < pages.n; i++)
    if ((gx_s32)pages.p[i].y <= hi8 && (gx_s32)(pages.p[i].y + pages.p[i].h) >= lo8) DrawPage(i, &r);
  for (i = 0; i < lay.nlines; i++) {
    const gx_line *ln = &lay.lines[i]; int top, bot;
    if (Outside(ln, lo8, hi8)) continue;
    top = (int)(ln->y / 8) + topPad; bot = top + (int)(ln->height / 8) + 1;
    if (bot < r.v1 || top > r.v2) continue;          /* columns: a later line can be higher up */
    SetField(ln->page);
    DrawLine(ln);
  }
  if (behind) { if (!lay.nlines || (gx_s32)lay.lines[lay.nlines - 1].y < hi8) redraw = 1; }          /* the end of the text shows: footnotes may follow */
  else if (lay.nlines && notesH) {               /* notesH is 0 when there are no footnotes */
    const gx_line *last = &lay.lines[lay.nlines - 1]; int y = (int)((last->y + last->height) / 8) + topPad + 4;
    if (y <= r.v2) Notes(1, y);
  }
  DrawRuler();
  if (!noCaret) InvertCaret();         /* the caret is part of every full repaint */
}

/* The window's update proc. An update may cover only a strip (after a scroll), so it must leave the caret as
 * it found it: drawing it when it was off would set the flag while the caret shows only inside the strip. */
static int hold = 0;
static void UpdateContents(void) {
  int was = caretShown, x = orgX, y = orgY, no = noCaret, b = base; Rect o;
  if (hold) return;
  if (!was) noCaret = 1;
  GetPortRect(&o); Near();
  DrawContents();
  if (base) SetOrigin(o.h1, o.v1);
  noCaret = no; base = b; topPad = ruler - b;
  orgX = x; orgY = y;      /* a scroll's update draws one strip only: the main loop still has the ruler to redraw */
}

/* Draw the window once from document row `from` down, together with whatever a scroll has just exposed: both go
 * into one update. The caret must be off, or at or below `from`. */
static void DrawFrom(int from) {
  Rect vis, r; int moved, high;
  if (!docWindow) return;
  StartDoc(); GetPortRect(&vis);
  high = vis.v2 - vis.v1; moved = orgY - vis.v1;
  r.h1 = 0; r.h2 = vis.h2 - vis.h1; r.v1 = from - vis.v1; r.v2 = high;
  if (r.v1 < 0) r.v1 = 0;
  if (high - r.v1 > 60) Busy();               /* most of a window of text: up to 2 s */
  Park();
  if (r.v1 < high) InvalRect(&r);
  if (ruler) {                                /* a scroll took the ruler's pixels with it */
    r.v1 = 0; r.v2 = ruler; InvalRect(&r);
    if (moved > 0) { r.v1 = moved; r.v2 = moved + ruler; InvalRect(&r); }
  }
  BeginUpdate(docWindow);
  StartDoc();
  noCaret = 1; DrawContents(); noCaret = 0;
  Park();
  EndUpdate(docWindow);
  StartDoc();
  InvertCaret();
}

/* Scroll to the caret for a caller that redraws what the scroll exposes: SetContentOrigin would draw it too. */
static int Follow(void) { int s; hold = 1; s = EnsureCaretVisible(); hold = 0; return s; }

static void OpenDocWindow(void) {
  static ParamList wp;
  if (docWindow) return;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;                 /* size of the window parameter list */
  wp.wFrameBits  = 0xDDE4;             /* title, close, zoom, grow, both scroll bars, movable */
  wp.wTitle      = (Pointer)winTitle;
  wp.wDataH = 160; wp.wDataW = DOCW;
  wp.wMaxH = 200;  wp.wMaxW = 640;
  wp.wScrollVer = 10; wp.wPageVer = 100;
  wp.wPosition.v1 = pn_top(DOC_TOP); wp.wPosition.h1 = 10; wp.wPosition.v2 = 188; wp.wPosition.h2 = 630;
  wp.wPlane = (GrafPortPtr)topMost;
  docWindow = NewWindow(&wp);
  if (docWindow) {
    { Rect z = *GetZoomRect(docWindow); z.v1 = pn_top(DOC_TOP); SetZoomRect(&z, docWindow); }
    SetContentDraw((VoidProcPtr)UpdateContents, docWindow);
    orgX = orgY = 0;
    StartDoc();
    LayoutStart();
  }
}

static void CloseDocWindow(void) {
  if (docWindow) { CloseWindow(docWindow); docWindow = NULL; }
}

/* ---- menus --------------------------------------------------------------------------------- */

static void InitMenus(void) {
  InsertMenu(NewMenu(">> Page\\N12\r"
                     "--Margins...\\N420V\r"
                     "--Portrait\\N421\r"
                     "--Landscape\\N422V\r"
                     "--Paper Size...\\N680\r"
                     "--Columns...\\N681\r"
                     "--Page Border...\\N692V\r"
                     "--Edit Header\\N400\r"
                     "--Edit Footer\\N401\r"
                     "--Close Header/Footer\\N402V\r"
                     "--Number Format...\\N412\r"
                     "--Header/Footer Distance...\\N411\r"
                     "--Header Options...\\N682V\r"
                     "--Previous Section\\N409\r"
                     "--Next Section\\N410\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Table\\N9\r"
                     "--Insert Table...\\N360V\r"
                     "--Insert Row/Column...\\N683\r"
                     "--Delete...\\N684\r"
                     "--Select...\\N685V\r"
                     "--Merge with Right\\N368\r"
                     "--Split Cell\\N369V\r"
                     "--Column Width...\\N670\r"
                     "--Row Height...\\N671\r"
                     "--AutoFit Columns\\N374V\r"
                     "--Repeat Header Row\\N605\r"
                     "--Formula...\\N606\r"
                     "--Sort...\\N686V\r"
                     "--Table Style...\\N687\r"
                     "--Border Painter\\N615\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Styles\\N7\r"
                     "--Normal\\N320\r"
                     "--Heading 1\\N321\r"
                     "--Heading 2\\N322\r"
                     "--Heading 3\\N326\r"
                     "--Title\\N323\r"
                     "--Strong\\N324\r"
                     "--Emphasis\\N325V\r"
                     "--Style Gallery...\\N640\r"
                     "--Styles Pane...\\N641\r"
                     "--Apply Styles...\\N649\r"
                     "--Character Style...\\N650\r"
                     "--Style Inspector...\\N647V\r"
                     "--Manage Styles...\\N646\r"
                     "--Update to Match\\N644\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Paragraph\\N6\r"
                     "--Align Left\\N274*Ll\r"
                     "--Align Center\\N275*Ee\r"
                     "--Align Right\\N276*Rr\r"
                     "--Justify\\N277V*Jj\r"
                     "--Increase Indent\\N300*]}\r"
                     "--Decrease Indent\\N301*[{\r"
                     "--Single Spacing\\N302\r"
                     "--One and a Half\\N303\r"
                     "--Double Spacing\\N304\r"
                     "--Space After\\N305\r"
                     "--Indent and Spacing...\\N701V\r"
                     "--Bullets\\N306\r"
                     "--Numbering\\N307V\r"
                     "--Change Case...\\N688\r"
                     "--Sort Paragraphs\\N616\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Font\\N5\r"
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
  InsertMenu(NewMenu(">> Format\\N4\r"
                     "--Bold\\N270*Bb\r"
                     "--Italic\\N271*Ii\r"
                     "--Underline\\N272*Uu\r"
                     "--Strikethrough\\N340\r"
                     "--Superscript\\N341\r"
                     "--Subscript\\N342V\r"
                     "--Plain\\N273*Pp\r"
                     "--Clear All Formatting\\N626V\r"
                     "--Text Color...\\N689\r"
                     "--Highlight...\\N690\r"
                     "--Border\\N393\r"
                     "--Shading...\\N691V\r"
                     "--Copy Format\\N318\r"
                     "--Paste Format\\N319V\r"
                     "--Tabs...\\N702\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Insert\\N10\r"
                     "--Page Break\\N313\r"
                     "--Section Break\\N429\r"
                     "--Column Break\\N430V\r"
                     "--Page Number\\N403V\r"
                     "--Footnote...\\N390\r"
                     "--Edit Footnote...\\N391\r"
                     "--Next Footnote\\N627V\r"
                     "--Symbol...\\N392\r"
                     "--Date...\\N704V\r"
                     "--Multilevel List...\\N703\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> View\\N11\r"
                     "--Ruler\\N380\r" "--Full Screen\\N381V\r"
                     "--100%\\N382\r" "--150%\\N383\r" "--200%\\N384\r" "--Page Width\\N385V\r"
                     "--Button Panel\\N710\r" "--Page Up\\N628\r" "--Page Down\\N629V\r" "--Extend Selection\\N631*Kk\r" "--Column Selection\\N632V\r" "--Formatting Marks\\N700\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">> Edit\\N3\r"
                     "--Undo\\N265*Zz\r"
                     "--Redo\\N264V*Yy\r"
                     "--Cut\\N251*Xx\r"
                     "--Copy\\N252*Cc\r"
                     "--Paste\\N253*Vv\r"
                     "--Paste Special...\\N620\r"
                     "--Clear\\N254\r"
                     "--Select All\\N260*Aa\r"
                     "--Find...\\N310*Ff\r"
                     "--Find Again\\N311*Gg\r"
                     "--Find Previous\\N621\r"
                     "--Replace...\\N622\r"
                     "--Replace All...\\N312*Hh\r"
                     "--Word Count\\N314\r"
                     "--Go Back\\N623*Dd\r"
                                          ".\r"), 0);
  InsertMenu(NewMenu(">>File\\N2\r"
                     "--New\\N263*Nn\r"
                     "--New from Template...\\N660\r"
                     "--Open...\\N259*Oo\r"
                     "--Open Sample\\N258\r"
                     "--Save\\N261*Ss\r"
                     "--Save As...\\N262\r"
                     "--Save as Template...\\N661\r"
                     "--Personal Templates...\\N662\r"
                     "--Properties...\\N663\r"
                     "--Close\\N255V*Ww\r"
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
  StartDoc();
  LayoutDocument();
  if (caret > CaretMax()) caret = CaretMax();
  if (anchor > CaretMax()) anchor = CaretMax();
  StartDoc();
  DrawContents();
}

/* Where the text below the window starts. */
static gx_u32 Below(void) {
  Rect vis; gx_u32 i; const gx_line *ln = lay.lines; gx_s32 hi8;
  GetPortRect(&vis); hi8 = Hi8(vis.v2, topPad);
  for (i = 0; i < lay.nlines; i++, ln++) if ((gx_s32)ln->y > hi8) return ln->start;
  return doc->body->tlen;
}
/* [lo, hi) of the body reads or looks different, and its length changed by delta: lay out and draw only what that touches.
 * below: what follows can read differently as well (list numbers). */
static void Relook(gx_u32 lo, gx_u32 hi, long delta, int below) {
  gx_u32 i; Rect vis; int from, single;
  dirty = 1;
  InvalFace(); StartDoc(); SnapLayout();
  dirtyLo = 1; dirtyHi = 0;
  if (hi - lo > BUSY_CHARS) Busy();
  if (haveGal && hi - lo > 2 * BUSY_CHARS && hi > Below() && InParts()) {      /* more than the window needs now */
    LayoutFrom(lo); snapWanted = 0; StartDoc(); DrawFrom(0); goto done;
  }
  if (!haveGal || gx_layout_splice(&doc->c, doc, doc->body, 0, Measure, NULL, &glay, lo, hi - lo, delta,
                                   haveLay && (notesH >= 0 || behind) && doc->body->nmarks == notesMarks ? &lay : NULL, &dirtyLo, &dirtyHi) != 0) {
    if (!behind) { snapWanted = 0; RefreshAll(); return; }
    LayoutFrom(lo); snapWanted = 0; StartDoc(); DrawFrom(0); goto done;
  }
  if (dirtyLo > dirtyHi) FinishLayout(1);
  snapWanted = 0;
  StartDoc();
  single = doc->sect.columns <= 1 && gx_sect_count(doc) == 1;
  if (single && !below && dirtyLo <= dirtyHi) {        /* no line moved: draw these; the caret or selection is on them, or off */
    GetPortRect(&vis);
    for (i = dirtyLo; i < dirtyHi; i++) RepaintLine(&lay.lines[i], &vis);
    caretShown = 0; DrawRuler(); InvertCaret();
  } else {
    if (dirtyLo > dirtyHi) from = ChangedFrom(lo);
    else from = single && dirtyLo < lay.nlines ? (int)(lay.lines[dirtyLo].y / 8) + topPad : 0;
    DrawFrom(from);
  }
done:
  if (oldLines) { free(oldLines); oldLines = NULL; oldN = 0; }
}
/* After a new look for [lo, hi) of the story being edited, its length the same. */
static void RefreshLook(gx_u32 lo, gx_u32 hi, int below) {
  if (cellStory) { SnapLayout(); RedrawAfterEdit(lo, 0); } else Relook(lo, hi, 0, below);
}

/* After new values for the paragraphs the selection touches: they can show on every line of those. */
static void RefreshPars(int below) {
  gx_u32 lo, st, pi; const gx_story *s = ES();
  gx_story_par_index(s, SelLo(), &lo);
  pi = gx_story_par_index(s, SelHi() > SelLo() ? SelHi() - 1 : SelLo(), &st);
  RefreshLook(lo, st + s->pars[pi].len, below);
}

static int Other(int bit) { return bit == GF_SUPER ? GF_SUB : bit == GF_SUB ? GF_SUPER : 0; }
static void DoFace(int bit) {             /* toggle a face bit on the selection, or for the next typed character */
  gx_u32 lo = SelLo(), hi = SelHi(); gx_u8 f, nf;
  if (!Editable()) return;
  if (lo == hi) {
    gx_u8 cur = (pendFace >= 0) ? (gx_u8)pendFace : EffAt(ES(), (lo > 0) ? lo - 1 : lo)->face;
    pendFace = (cur & bit) ? (cur & ~bit) : (gx_u8)((cur & ~Other(bit)) | bit);
    return;
  }
  f = EffAt(ES(), lo)->face;
  nf = (f & bit) ? (gx_u8)(f & ~bit) : (gx_u8)((f & ~Other(bit)) | bit);
  if (SelFormat(GP_FACE, &nf, 1) == GX_OK) RefreshLook(lo, hi, 0);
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
  if (SelFormat(GP_FONT, &v, 1) == GX_OK) RefreshLook(lo, hi, 0);
}

static void DoSize(int pt) {
  gx_u32 lo = SelLo(), hi = SelHi(); gx_u8 v[2];
  if (!Editable()) return;
  if (lo == hi) { pendSize = pt; return; }
  v[0] = (gx_u8)(pt * 8); v[1] = (gx_u8)((pt * 8) >> 8);
  if (SelFormat(GP_SIZE, v, 2) == GX_OK) RefreshLook(lo, hi, 0);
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
  for (i = 0; i < 3; i++) if (SelFormat(ids[i], NULL, 0) == GX_OK && i) gx_story_undo_join(ES());
  RefreshLook(lo, hi, 0);
}

/* Apply a property (or, with style >= 0, a paragraph style) to every paragraph the selection touches. */
static void ForPars(gx_u8 id, const void *val, gx_u32 n, int style) {
  gx_u32 lo = SelLo(), hi = SelHi(), off, st, pi; gx_story *story = ES(); int done1 = 0;
  if (!Editable() || (cellStory && cellTab)) return;
  off = lo;
  do {
    pi = gx_story_par_index(story, off, &st);
    if (style >= 0 ? gx_story_par_style(story, off, (gx_u8)style) != GX_OK : gx_story_par_prop(story, off, id, val, n) != GX_OK) break;
    if (done1) gx_story_undo_join(story);
    done1 = 1;
    off = st + story->pars[pi].len;
  } while (off < hi && off < story->tlen);
  RefreshPars(style >= 0 || id == GP_LIST);
}
static void DoAlign(int al) { gx_u8 v = (gx_u8)al; ForPars(GP_ALIGN, &v, 1, -1); }
static void ParWord(gx_u8 id, int value) {
  gx_u8 v[2]; v[0] = (gx_u8)value; v[1] = (gx_u8)(value >> 8);
  ForPars(id, v, 2, -1);
}
static void ListLevel(int dir) {
  if (gx_story_list_level(&doc->c, ES(), SelLo(), SelHi(), dir)) RefreshPars(1); else SysBeep();
  CaretOn();
}
static void DoIndent(int dir) {           /* half an inch, in eighth-points */
  gx_eff e; int v;
  if (!Editable() || cellStory) return;
  gx_eff_par(&doc->c, ES(), SelLo(), &e);
  if (e.list) { ListLevel(dir); return; }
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
  else if (lo < hi && gx_story_set_run_style(ES(), lo, hi - lo, doc->c.styles[i].id) == GX_OK) RefreshLook(lo, hi, 0);
  else SysBeep();
}

/* text colour (GP_COLOR) or highlight (GP_BG) of the selection; rgb = -1 removes it */
static void DoColor(gx_u8 id, int rgb) {
  gx_u32 lo = SelLo(), hi = SelHi(); gx_u8 v; int idx;
  if (!Editable() || lo == hi) { SysBeep(); return; }           /* select the text first */
  if (rgb < 0) { if (SelFormat(id, NULL, 0) == GX_OK) RefreshLook(lo, hi, 0); return; }
  idx = gx_common_add_color(&doc->c, (gx_u16)rgb);
  if (idx < 0) { SysBeep(); return; }
  v = (gx_u8)idx;
  if (SelFormat(id, &v, 1) == GX_OK) RefreshLook(lo, hi, 0);
}

static void DoList(int kind) {            /* toggle bullets or numbering on the selected paragraphs */
  gx_eff e;
  if (!Editable() || cellStory) return;
  gx_eff_par(&doc->c, ES(), SelLo(), &e);
  if (gx_story_set_list(&doc->c, ES(), SelLo(), SelHi(), e.list == kind ? GL_NONE : kind)) RefreshPars(1);
}

static int askMax = FIND_MAX;

static void CaretColumn(int *l, int *r);
static void RulerClick(int x, unsigned mods) {
  const gx_eff *e; long eighths;
  if (cellStory) { SysBeep(); return; }
  e = EffAt(ES(), caret);
  { int tl, tr; CaretColumn(&tl, &tr); eighths = (long)(x - tl) * 100 / zoom / 9 * 72; }                        /* to the nearest mark: nine points */
  if (eighths < 0) eighths = 0;
  if (mods & 0x0200) {                                       /* shift: right indent, measured from the right */
    int tl, tr; long right;
    CaretColumn(&tl, &tr); right = (long)(tr - x) * 100 / zoom / 9 * 72;
    ParWord(GP_INDENT_R, right > 0 ? (int)right : 0);
  } else if (mods & 0x0800) ParWord(GP_INDENT_FIRST, (int)(eighths - e->indent_l));
  else ParWord(GP_INDENT_L, (int)eighths);
}

static void Rezoom(int percent) {
  zoom = percent; gx_layout_zoom = (gx_u16)percent;
  if (!docWindow) return;
  memset(wkey, 0, sizeof wkey); wgen++; curFont = -1;                /* the widths cache is by point size: measure again */
  ScrollTo(0, 0);
  DataSize();
  CaretOff(); InvalFace(); StartDoc();
  LayoutStart();
  StartDoc(); DrawContents();
}

static void ToggleRuler(void) {
  ruler = ruler ? 0 : RULER_H; topPad = ruler - base;
  if (!docWindow) return;
  ScrollTo(0, 0);
  Rezoom(zoom);
}

static void DoFootnote(void) {
  static char text[201]; gx_story *ns; gx_u8 p[4]; gx_u32 v, at;
  if (!Editable() || cellStory) { SysBeep(); return; }
  text[0] = 0; askMax = 200;
  if (AskText("Footnote text:", text) && text[0]) {
    ns = gx_common_new_story(&doc->c, 2);
    if (ns && gx_story_insert(ns, 0, text, (gx_u32)strlen(text)) == GX_OK) {
      v = ns->oid; at = SelHi();
      p[0] = (gx_u8)v; p[1] = (gx_u8)(v >> 8); p[2] = (gx_u8)(v >> 16); p[3] = (gx_u8)(v >> 24);
      SnapLayout();
      if (gx_story_insert_marker(doc->body, at, GM_FOOTREF, p, 4) == GX_OK) { caret = anchor = at + 1; RefreshAll(); }
    } else SysBeep();
  }
  askMax = FIND_MAX;
}

static void EditFootnote(void) {                             /* the note whose number is next to the caret */
  static char text[201]; gx_story *ns = NULL; gx_u32 n;
  if (!Editable() || cellStory) { SysBeep(); return; }
  if (caret > 0) ns = NoteAt(doc->body, caret - 1);
  if (!ns) ns = NoteAt(doc->body, caret);
  if (!ns) { SysBeep(); return; }
  n = ns->tlen ? ns->tlen - 1 : 0; if (n > 200) n = 200;
  memcpy(text, ns->text, (size_t)n); text[n] = 0; askMax = 200;
  if (AskText("Footnote text:", text)) {
    if (ns->tlen > 1) gx_story_delete(ns, 0, ns->tlen - 1);
    gx_story_insert(ns, 0, text, (gx_u32)strlen(text));
    RefreshAll();
  }
  askMax = FIND_MAX;
}

/* Symbol palette: the Mac Roman characters past ASCII, sixteen to a row. */
#define SYM_FIRST 0x80
#define SYM_COUNT 89          /* through 0xD8; the system font has no more */
#define SYM_W 20
#define SYM_H 14
static void SymContents(void) {
  int i; char c;
  UseFont(0, 0);
  for (i = 0; i < SYM_COUNT; i++) {
    Rect r; SetRect(&r, 4 + (i % 16) * SYM_W, 4 + (i / 16) * SYM_H, 4 + (i % 16 + 1) * SYM_W + 1, 4 + (i / 16 + 1) * SYM_H + 1);
    FrameRect(&r);
    c = (char)(SYM_FIRST + i);
    MoveTo(r.h1 + 6, r.v2 - 4); DrawText((Pointer)&c, 1);
  }
}

static void InsertSymbol(void) {
  static ParamList wp; static char title[] = "\pSymbol"; GrafPortPtr win; int result = -1;
  if (!Editable()) { SysBeep(); return; }
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78; wp.wFrameBits = 0xC0A4; wp.wTitle = (Pointer)title;
  wp.wDataH = 92; wp.wDataW = 328; wp.wMaxH = 92; wp.wMaxW = 328;
  wp.wPosition.v1 = 50; wp.wPosition.h1 = 150; wp.wPosition.v2 = 142; wp.wPosition.h2 = 478;
  wp.wPlane = (GrafPortPtr)topMost;
  Park();
  win = NewWindow(&wp);
  if (!win) return;
  SetContentDraw((VoidProcPtr)SymContents, win);
  StartDrawing(win); SymContents();
  while (result == -1) {
    int ev; Ready(); ev = TaskMaster(0x076E, &lastEvent);
    if (FrontWindow() != win) SelectWindow(win);
    if (ev == wInGoAway) result = 0;
    else if (ev == wInSpecial || ev == wInMenuBar) HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
    else if (ev == keyDownEvt) { if ((lastEvent.message & 0xFF) == 0x1B) result = 0; }
    else if (ev == wInContent) {
      Point p = lastEvent.where; int col, row;
      StartDrawing(win); GlobalToLocal(&p);
      col = (p.h - 4) / SYM_W; row = (p.v - 4) / SYM_H;
      if (p.h >= 4 && p.v >= 4 && col < 16 && row * 16 + col < SYM_COUNT) result = SYM_FIRST + row * 16 + col;
    }
  }
  CloseWindow(win);
  curFont = -1;
  if (docWindow) StartDoc();
  if (result > 0) { gx_u8 b = (gx_u8)result; SnapLayout(); InsertBytes(&b, 1); }
}

static void BlockOff(void) { if (blk) { blk = 0; StartDoc(); DrawContents(); } }

static void DoShade(int rgb) {                               /* the cell being edited, or the paragraphs */
  gx_u8 v; int idx = -1;
  if (!Editable() || (cellStory && !cellTab)) { SysBeep(); return; }   /* a header or footer shows neither shading nor a border */
  if (rgb >= 0 && (idx = gx_common_add_color(&doc->c, (gx_u16)rgb)) < 0) { SysBeep(); return; }
  v = (gx_u8)idx;
  if (cellStory) {
    gx_u32 k;
    for (k = 0; k < cellTab->rows * cellTab->cols; k++) {
      gx_u32 r = k / cellTab->cols, c = k % cellTab->cols;
      if (!(blk ? r >= blkR0 && r <= blkR1 && c >= blkC0 && c <= blkC1 : k == cellIdx)) continue;
      if (idx < 0) gx_props_del(&cellTab->cells[k].props, GP_SHADING); else gx_props_set(&cellTab->cells[k].props, GP_SHADING, &v, 1);
    }
    dirty = 1; CaretOff(); StartDoc(); DrawContents();      /* moves nothing: no layout */
  } else ForPars(GP_SHADING, idx < 0 ? NULL : &v, idx < 0 ? 0u : 1u, -1);
}

static void DoBorder(void) {
  gx_u8 b[3]; gx_u32 ps, pi;
  if (!Editable() || (cellStory && !cellTab)) { SysBeep(); return; }
  if (cellStory) { cellTab->flags ^= GX_TABLE_NOBORDER; dirty = 1; CaretOff(); StartDoc(); DrawContents(); return; }   /* in a table: its rules */
  pi = gx_story_par_index(doc->body, SelLo(), &ps);
  b[0] = 15; b[1] = 1; b[2] = 0;                             /* all four sides, one pixel, black */
  if (gx_props_u8(&doc->body->pars[pi].props, GP_BORDER, 0)) ForPars(GP_BORDER, NULL, 0, -1);
  else ForPars(GP_BORDER, b, 3, -1);
}

/* Format painter: pick up the look at the selection, then put it on another. */
static gx_eff paint; static int havePaint = 0;

static void CopyFormat(void) {
  if (!Editable()) { SysBeep(); return; }
  paint = *EffAt(ES(), SelLo()); havePaint = 1;
}

static void PasteFormat(void) {
  gx_u32 lo = SelLo(), n = SelHi() - SelLo(); gx_u8 v[2], al;
  if (!Editable() || !havePaint || !n) { SysBeep(); return; }  /* select the text to paint first */
  v[0] = paint.font; gx_story_format(ES(), lo, n, GP_FONT, v, 1);
  v[0] = (gx_u8)paint.size8; v[1] = (gx_u8)(paint.size8 >> 8); gx_story_format(ES(), lo, n, GP_SIZE, v, 2); gx_story_undo_join(ES());
  gx_story_format(ES(), lo, n, GP_FACE, &paint.face, 1); gx_story_undo_join(ES());
  gx_story_format(ES(), lo, n, GP_COLOR, &paint.color, paint.color == 255 ? 0u : 1u); gx_story_undo_join(ES());
  gx_story_format(ES(), lo, n, GP_BG, &paint.back, paint.back == 255 ? 0u : 1u); gx_story_undo_join(ES());
  al = paint.align;
  if (cellStory) RefreshLook(lo, lo + n, 0); else ForPars(GP_ALIGN, &al, 1, -1);
}

static void DoPageBreak(void) { gx_u8 b = 0x0C; if (Editable() && !cellStory) InsertBytes(&b, 1); else SysBeep(); }

static void DoWordCount(void) {
  static char msg[64]; gx_u32 w, c, p;
  if (!Editable()) return;
  gx_wdoc_counts(doc, &w, &c, &p);
  sprintf(msg, "Words %lu   Characters %lu   Paragraphs %lu", (unsigned long)w, (unsigned long)c, (unsigned long)p);
  Ask(msg, "OK", NULL);
}

/* change the case of the selected text; its formatting stays */
static void DoCase(int mode) {
  gx_u32 lo = SelLo(), hi = SelHi();
  if (!Editable() || lo == hi) { SysBeep(); return; }
  if (gx_story_change_case(ES(), lo, hi - lo, mode) == GX_OK) RefreshLook(lo, hi, 0);
}

/* ---- tables ------------------------------------------------------------------------------ */

#define MAX_TCOLS 8
#define MAX_TROWS 40
/* Scroll a new table into view: all of it, or from its first row when it is taller than the window. */
static void ShowTable(const gx_table *t) {
  Rect vis, a, z; int y, top;
  if (!CellBox(t, 0, &a) || !CellBox(t, (t->rows - 1) * t->cols, &z)) return;
  StartDoc(); GetPortRect(&vis);
  if (z.v2 <= vis.v2) return;
  y = z.v2 - (vis.v2 - vis.v1); top = a.v1 - ruler - 4;
  if (y > top) y = top;
  if (y > vis.v1) ScrollTo(vis.h1, y + base);
}

static void InsertTable(void) {
  static char size[FIND_MAX + 1] = "3x2"; const char *p = size; int cols = 0, rows = 0; gx_table *t; gx_u32 at;
  if (!Editable() || cellStory) { SysBeep(); return; }
  if (!AskText("Table size, columns x rows:", size)) return;
  while (*p >= '0' && *p <= '9' && cols < 100) cols = cols * 10 + (*p++ - '0');
  while (*p == ' ' || *p == 'x' || *p == 'X') p++;
  while (*p >= '0' && *p <= '9' && rows < 100) rows = rows * 10 + (*p++ - '0');
  if (cols < 1 || cols > MAX_TCOLS || rows < 1 || rows > MAX_TROWS || *p) { Ask("Use 1-8 columns and 1-40 rows.", "OK", NULL); return; }
  CaretOff();
  at = SelHi(); anchor = caret = at;
  t = gx_wdoc_insert_table(doc, at, (gx_u32)rows, (gx_u32)cols);
  if (!t) { SysBeep(); return; }
  RefreshAll();
  EnterCell(t, 0, 0);
  ShowTable(t);
}

/* keep a table inside the page after a column was added */
static void FitColumns(gx_table *t) {
  gx_u32 k, sum = 0, avail = (gx_u32)gx_sect_colwidth(&doc->sect);
  for (k = 0; k < t->cols; k++) sum += t->colw[k];
  if (sum > avail) for (k = 0; k < t->cols; k++) t->colw[k] = (gx_u16)((gx_u32)t->colw[k] * avail / sum);
}

/* each column as wide as its longest line, then shrunk together if they pass the margins */
static void AutoFit(gx_table *t) {
  gx_u32 r, c, k;
  for (c = 0; c < t->cols; c++) {
    gx_u32 best = 288, w = 0;
    for (r = 0; r < t->rows; r++) {
      const gx_cell *ce = &t->cells[r * t->cols + c]; const gx_story *s;
      if ((ce->flags & 1) || ce->colspan > 1) continue;
      s = gx_common_find_story(&doc->c, ce->story_oid);
      if (!s) continue;
      for (k = 0, w = 0; k < s->tlen; k++) {
        gx_eff e;
        if (s->text[k] == GM_CR || s->text[k] == 0x0B) { w = 0; continue; }
        gx_eff_char(&doc->c, s, k, &e);
        w += (gx_u32)PxWidth(e.font, e.size8, e.face, s->text[k]) * 800 / (gx_u32)zoom;   /* column widths are unzoomed */
        if (w + 96 > best) best = w + 96;
      }
    }
    t->colw[c] = (gx_u16)(best > 6000 ? 6000 : best);
  }
  FitColumns(t);
}

/* ---- table selection, sorting, formulas and styles ------------------------------------- */

static void SelectBlock(int what) {            /* 0 cell, 1 row, 2 column, 3 table */
  gx_u32 r = cellIdx / cellTab->cols, c = cellIdx % cellTab->cols;
  CaretOff();
  anchor = 0; caret = what ? 0 : CaretMax();
  if (!what) { CaretOn(); return; }
  blk = 1;
  blkR0 = what == 1 ? r : 0; blkR1 = what == 1 ? r : cellTab->rows - 1;
  blkC0 = what == 2 ? c : 0; blkC1 = what == 2 ? c : cellTab->cols - 1;
  StartDoc(); DrawContents();
}

static void ClearBlock(void) {                 /* Delete on a selected block empties its cells */
  gx_u32 r, c;
  CaretOff();
  for (r = blkR0; r <= blkR1; r++) for (c = blkC0; c <= blkC1; c++) {
    gx_story *s = gx_common_find_story(&doc->c, cellTab->cells[r * cellTab->cols + c].story_oid);
    if (s && s->tlen > 1) gx_story_delete(s, 0, s->tlen - 1);
  }
  anchor = caret = 0; blk = 0; dirty = 1;
  RefreshAll(); CaretOn();
}

static void SortCommand(int descending) {      /* the table's rows, or the selected paragraphs */
  if (!Editable()) { SysBeep(); return; }
  if (cellStory && cellTab) {
    gx_table *t = cellTab; gx_u32 idx = cellIdx;
    ExitCell(); CaretOff();
    if (gx_table_sort_rows(doc, t, idx % t->cols, descending) != GX_OK) Ask("Nothing to sort, or merged rows are in the way.", "OK", NULL);
    else dirty = 1;
    RecalcTable(t); RefreshAll(); EnterCell(t, idx, 0);
    return;
  }
  if (cellStory) { SysBeep(); return; }
  CaretOff();
  if (SelLo() == SelHi() || gx_story_sort_pars(doc->body, SelLo(), SelHi() - SelLo(), descending) != GX_OK) { CaretOn(); Ask("Select two or more plain paragraphs first.", "OK", NULL); return; }
  dirty = 1; RefreshAll(); CaretOn();
}

static void FormulaCommand(void) {
  static char f[FIND_MAX + 1] = "=SUM(ABOVE)";
  if (!AskText("Formula:", f)) return;
  if (gx_table_set_formula(doc, cellTab, cellIdx, f) != GX_OK) { Ask("That formula cannot be worked out.", "OK", NULL); return; }
  CaretOff();
  anchor = caret = cellStory->tlen - 1; dirty = 1;
  RefreshAll(); CaretOn();
}

static int ColorWord(const char *w) {          /* a style colour by name; -1 none, -2 unknown */
  static const char *names[] = {"gray", "yellow", "blue", "green", "pink"};
  static const int rgb[] = {0x777, 0xFF0, 0x07F, 0x0F0, 0xF7F}; int i;
  if (!strcmp(w, "none")) return -1;
  for (i = 0; i < 5; i++) if (!strcmp(w, names[i])) return gx_common_add_color(&doc->c, (gx_u16)rgb[i]);
  return -2;
}

static void StyleCommand(int what) {           /* 0 apply, 1 new, 2 modify, 3 delete */
  static char name[FIND_MAX + 1] = "Banded", look[FIND_MAX + 1] = "gray yellow h";
  static const char *prompt[] = {"Plain, Header, Banded, Open...", "Name of the new style:", "Style to change:", "Style to delete:"};
  char head[12], band[12], flag[4]; int hc, bc, fl, id;
  if (!Editable()) return;
  if (what == 0 && !(cellStory && cellTab)) { Ask("Click in a table cell first.", "OK", NULL); return; }
  gx_table_builtin_styles(doc);
  if (!AskText(prompt[what], name)) return;
  if (what == 1 || what == 2) {
    if ((what == 1) != (gx_table_style_id(doc, name) < 0)) { Ask(what == 1 ? "That name is taken." : "No style of that name.", "OK", NULL); return; }
    if (!AskText("Header, band colour, h/o:", look)) return;
    head[0] = band[0] = flag[0] = 0;
    sscanf(look, "%11s %11s %3s", head, band, flag);
    hc = ColorWord(head); bc = ColorWord(band);
    if (hc == -2 || bc == -2) { Ask("Colours: none gray yellow blue green pink.", "OK", NULL); return; }
    fl = (strchr(flag, 'h') ? GTS_HEAVY_HEAD : 0) | (strchr(flag, 'o') ? GTS_NO_BORDERS : 0);
    if (what == 1) gx_table_new_style(doc, name, hc, bc, fl); else gx_table_set_style(doc, name, hc, bc, fl);
  } else if ((id = gx_table_style_id(doc, name)) < 0) { Ask("No style of that name.", "OK", NULL); return; }
  else if (what == 3) gx_table_delete_style(doc, name);
  else {
    gx_u32 k;
    cellTab->style = (gx_u8)id;
    if (gx_table_style_flags(doc, cellTab) & GTS_HEAVY_HEAD) for (k = 0; k < cellTab->cols; k++) {   /* header text goes bold */
      gx_story *s = gx_common_find_story(&doc->c, cellTab->cells[k].story_oid); gx_u8 b = GF_BOLD;
      if (s && s->tlen > 1) gx_story_format(s, 0, s->tlen - 1, GP_FACE, &b, 1);
    }
  }
  dirty = 1; CaretOff(); RefreshAll(); CaretOn();
}

static void CellsCommand(int item) {
  gx_table *t = cellTab; gx_u32 r;
  if (item == 608 || item == 609) { SortCommand(item == 609); return; }
  if (item >= 612 && item <= 614) { StyleCommand(item - 611); return; }
  if (item == 611) { StyleCommand(0); return; }
  if (item == 615) { painter = !painter; CheckMItem(painter, 615); return; }
  if (!Editable() || !cellStory || !t) { Ask("Click in a table cell first.", "OK", NULL); return; }
  switch (item) {
    case 600: case 601: case 602: case 603: BlockOff(); SelectBlock(item - 600); break;
    case 604: {                                /* Delete Cells: the ones after it close up */
      static char how[FIND_MAX + 1] = "l"; gx_u32 idx = cellIdx;
      if (!AskText("Shift cells left (l) or up (u):", how)) return;
      ExitCell(); CaretOff();
      if (gx_table_delete_cell(doc, t, idx, how[0] == 'u' || how[0] == 'U') != GX_OK) Ask("Split the merged cells first.", "OK", NULL); else dirty = 1;
      RefreshAll(); EnterCell(t, gx_table_anchor(t, idx), 1);
      break; }
    case 605:                                  /* header rows are the top ones, up to the caret's row */
      r = cellIdx / t->cols;
      { gx_u32 k, on = !(t->rowflags[r] & GX_ROW_HEADER);
        for (k = 0; k < t->rows; k++) t->rowflags[k] = (gx_u8)((t->rowflags[k] & ~GX_ROW_HEADER) | ((k < r || (on && k == r)) ? GX_ROW_HEADER : 0)); }
      dirty = 1; CaretOff(); RefreshAll(); CaretOn();
      break;
    case 606: FormulaCommand(); break;
    default: break;
  }
}

/* Border Painter: a click near an edge of a cell draws or removes that edge. */
static void PaintEdge(gx_table *t, gx_u32 idx, int x, int y) {
  Rect b; int e, best, d, edge = GX_EDGE_TOP; gx_u8 v;
  if (!CellBox(t, idx, &b)) return;
  best = y - b.v1;
  d = b.v2 - y; if (d < best) { best = d; edge = GX_EDGE_BOTTOM; }
  d = x - b.h1; if (d / 2 < best) { best = d / 2; edge = GX_EDGE_LEFT; }     /* 640 mode: pixels are half as wide */
  d = b.h2 - x; if (d / 2 < best) { edge = GX_EDGE_RIGHT; }
  e = CellEdges(t, idx) ^ edge; v = (gx_u8)e;
  gx_props_set(&t->cells[idx].props, GP_BORDER, &v, 1);
  dirty = 1; CaretOff(); StartDoc(); DrawContents(); CaretOn();
}

static void TableSize(int rows) {           /* the caret's column width or row height, in inches */
  static char t[FIND_MAX + 1]; gx_table *tb = cellTab; gx_u32 idx = cellIdx, r, c; gx_u16 v;
  if (!Editable() || !cellStory || !tb) { Ask("Click in a table cell first.", "OK", NULL); return; }
  r = idx / tb->cols; c = idx % tb->cols;
  WriteInches(t, rows ? tb->rowh[r] : tb->colw[c]);
  if (!AskText(rows ? "Row height (in), 0 = fit the text:" : "Column width (in):", t)) return;
  if (ReadInches(t, &v, 1) != 1 || (!rows && (v < 288 || v > 6000)) || v > 4000 + (rows ? 0 : 2000)) { SysBeep(); return; }
  ExitCell(); CaretOff();
  if (rows) tb->rowh[r] = v; else tb->colw[c] = v;
  dirty = 1; RefreshAll();
  EnterCell(tb, idx, 1);
}

static void TableCommand(int item) {
  gx_table *t = cellTab; gx_u32 idx = cellIdx, r, c, cols; int rc = GX_OK;
  if (item == tab_Insert) { InsertTable(); return; }
  if (!Editable() || !cellStory || !t) { Ask("Click in a table cell first.", "OK", NULL); return; }
  cols = t->cols; r = idx / cols; c = idx % cols;
  if ((item == tab_DelRow && t->rows > 1 && gx_table_has_text(doc, t, r, 0, 1) && Ask("Delete this row and its text?", "Delete", "Cancel") != 1) ||
      (item == tab_DelCol && t->cols > 1 && gx_table_has_text(doc, t, 0, c, 0) && Ask("Delete this column and its text?", "Delete", "Cancel") != 1)) return;
  ExitCell(); CaretOff();
  switch (item) {
    case tab_RowAbove: rc = gx_table_insert_row(doc, t, r); r++; break;
    case tab_RowBelow: rc = gx_table_insert_row(doc, t, r + 1); break;
    case tab_ColLeft:  rc = gx_table_insert_col(doc, t, c); c++; if (!rc) FitColumns(t); break;
    case tab_ColRight: rc = gx_table_insert_col(doc, t, c + 1); if (!rc) FitColumns(t); break;
    case tab_DelRow:   rc = gx_table_delete_row(t, r); break;
    case tab_DelCol:   rc = gx_table_delete_col(t, c); break;
    case tab_Delete: {                     /* only the block goes, so Undo brings it back */
      const gx_line *ln = TableLine(t);
      if (ln) { gx_u32 st = ln->start; if (gx_story_delete(doc->body, st, 2) == GX_OK) { caret = anchor = st; RefreshAll(); CaretOn(); } }
      return; }
    case tab_Merge:    rc = gx_table_merge_right(t, idx); break;
    case tab_Split:    rc = gx_table_split(t, idx); break;
    case tab_AutoFit:  AutoFit(t); break;
    default: break;
  }
  if (rc) SysBeep();
  RecalcTable(t);
  RefreshAll();
  if (r >= t->rows) r = t->rows - 1;
  if (c >= t->cols) c = t->cols - 1;
  EnterCell(t, gx_table_anchor(t, r * t->cols + c), 1);
}

/* ---- save ------------------------------------------------------------------------------- */

static int WriteTo(const char *path) {
  gx_wbuf w; int saved; gx_meta m;
  if (Large()) Busy();
  RecalcTable(cellTab);
  gx_meta_get(&doc->c, &m);                     /* dates are kept once the document has properties */
  if (m.created) { m.modified = (gx_u32)time(NULL); gx_meta_put(&doc->c, &m); }
  gx_wb_init(&w);
  if (gx_wdoc_save(doc, &w) != 0 || w.err) { gx_wb_free(&w); Ready(); return 0; }
  saved = sf_write(path, w.p, w.len);
  gx_wb_free(&w); Ready();                          /* an alert may follow */
  return saved;
}

static int SaveAs(void) {
  static SFReplyRec reply;
  static char prompt[] = "\pSave GSX Word file as:";
  static char defname[] = "\pUntitled";
  char path[130]; int n;
  if (!Editable()) return 0;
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

static int DoSave(void) {                  /* returns 1 if the document is now saved */
  if (!Editable()) return 0;
  if (curIsSample || curPath[0] == 0) return SaveAs();   /* never overwrite the sample by accident */
  if (!WriteTo(curPath)) { sf_failed(); return 0; }
  dirty = 0;
  return 1;
}

/* ---- "Save changes?" dialog: a small modal window drawn by hand (same pattern as the start screen) ---- */

static GrafPortPtr askWin = NULL;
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
    if (i == 0) { InsetRect(&r, -2, -2); FrameRect(&r); }      /* default button: Return */
    t = askLabel[i]; w = 0;
    for (k = 0; t[k]; k++) w += CharWidth(t[k]);
    MoveTo(askX0[i] + (askX1[i] - askX0[i] - w) / 2, 54);
    DrawText((Pointer)t, (int)strlen(t));
  }
}

/* Buttons: yes (default) and, if given, other; a third one reading Cancel when `other` is not itself Cancel.
 * Returns 1 for yes, 2 for other, 0 for Cancel or Esc. Keys: Return, and each button's first letter. */
static int Ask(const char *msg, const char *yes, const char *other) {
  static ParamList wp; static char title[] = "\pGSX-Write";
  int result = -1, i;
  askMsg = msg; askLabel[0] = yes; askN = 1;
  if (other) askLabel[askN++] = other;
  if (other && strcmp(other, "Cancel")) askLabel[askN++] = "Cancel";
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
  StartDrawing(askWin); UseFont(0, 0); AskContents();
  while (result < 0) {
    int ev; Ready(); ev = TaskMaster(0x076E, &lastEvent);
    if (FrontWindow() != askWin) SelectWindow(askWin);
    if (ev == wInGoAway) result = 0;
    else if (ev == wInSpecial || ev == wInMenuBar) HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
    else if (ev == keyDownEvt) {
      int c = (int)(lastEvent.message & 0xFF);
      if (c >= 'A' && c <= 'Z') c += 32;
      if (c == 0x0D) result = 1;
      else if (c == 0x1B || c == '.') result = 0;
      else for (i = 0; i < askN; i++) if (c == (askLabel[i][0] | 32)) { result = strcmp(askLabel[i], "Cancel") ? i + 1 : 0; break; }
    } else if (ev == wInContent) {
      Point p = lastEvent.where;
      StartDrawing(askWin); GlobalToLocal(&p);
      if (p.v >= 40 && p.v < 60) for (i = 0; i < askN; i++) if (p.h >= askX0[i] && p.h < askX1[i]) result = strcmp(askLabel[i], "Cancel") ? i + 1 : 0;
    }
  }
  CloseWindow(askWin); askWin = NULL;
  curFont = -1;
  if (docWindow) StartDoc();
  return result;
}
static int AskSave(void) { return Ask("Save changes to this document?", "Save", "Don't Save"); }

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

static char findText[FIND_MAX + 1], replText[FIND_MAX + 1];
static const char *textPrompt;
static char *textBuf;

static void TextContents(void) {
  MoveTo(14, 16); DrawText((Pointer)textPrompt, (int)strlen(textPrompt));
  { Rect r; SetRect(&r, 12, 24, 308, 40); EraseRect(&r); FrameRect(&r); }
  { int n = (int)strlen(textBuf), k = n > 34 ? n - 34 : 0;       /* long text: show its end */
    MoveTo(16, 36); DrawText((Pointer)(textBuf + k), n - k); DrawChar('_'); }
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
  Park();
  win = NewWindow(&wp);
  if (!win) return 0;
  SetContentDraw((VoidProcPtr)TextContents, win);
  StartDrawing(win); UseFont(0, 0); TextContents();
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
        else if (c >= 32 && c < 127) { if (fresh) n = 0; if (n < askMax) { buf[n] = (char)c; buf[n + 1] = 0; } }
        fresh = 0;
        StartDrawing(win); TextContents();
      }
    }
  }
  CloseWindow(win);
  curFont = -1;
  if (docWindow) StartDoc();
  return result;
}

static void FindNext(void) {
  long at; gx_u32 n = (gx_u32)strlen(findText);
  if (!Editable() || cellStory || !n) return;
  at = gx_story_find(doc->body, SelHi(), findText, n, 0);
  if (at < 0) at = gx_story_find(doc->body, 0, findText, n, 0);     /* wrap around */
  if (at < 0) { SysBeep(); return; }
  SetCaret((gx_u32)at, 0); SetCaret((gx_u32)at + n, 1);
  StartDoc(); DrawContents();
}

static void DoFind(void) {
  if (!Editable()) return;
  if (AskText("Find:", findText)) FindNext();
}

static void DoReplaceAll(void) {
  if (!Editable() || cellStory) return;
  if (!AskText("Replace every:", findText) || !findText[0] || !AskText("With:", replText)) return;
  SetCaret(0, 0);
  if (Large()) Busy();
  if (gx_story_replace_all(doc->body, findText, (gx_u32)strlen(findText), replText, (gx_u32)strlen(replText), 0)) RefreshAll();
  else SysBeep();
}

static gx_wdoc *NewDefault(void) {             /* the user's default template, else the built-in blank */
  FILE *f; unsigned char *buf; long size; gx_wdoc *d = NULL;
  f = fopen(DEFAULT_TPL, "rb");
  if (f) {
    if (!fseek(f, 0L, SEEK_END) && (size = ftell(f)) > 0 && (buf = (unsigned char *)malloc((size_t)size)) != NULL) {
      rewind(f);
      if (fread(buf, 1, (size_t)size, f) == (size_t)size && gx_wdoc_load(buf, (gx_u32)size, &d) != 0) d = NULL;
      free(buf);
    }
    fclose(f);
  }
  return d ? d : gx_wdoc_new();
}
static int DoNew(void) {
  gx_wdoc *d;
  if (!ConfirmClose()) return 0;
  d = NewDefault();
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
  Park();
  Ready(); SFGetFile(100, 50, (Pointer)prompt, NULL, NULL, &reply);
  if (!reply.good) return 0;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n);
  path[n] = 0;
  LoadDocument(path);
  return 1;
}

static void ShowDocument(void) {            /* a fresh window each time, so scroll position starts at the top */
  CloseDocWindow();
  OpenDocWindow();            /* a new window gets an update event, which draws it */
}

/* ---- page setup, sections, headers and footers ------------------------------------------- */

static void Repaint(void) { DrawFrom(0); }

/* Open the header (or footer) of a page for typing, making it if there is none yet. */
static void EditHF(gx_u32 page, int footer) {
  gx_sect s; gx_u32 oid; gx_story *st; int v; Rect b;
  LayRest();
  if (!Editable() || page >= pages.n) return;
  if (cellStory) ExitCell();
  CaretOff();
  PageSect(page, &s); v = gx_page_variant(&s, &pages.p[page]);
  oid = gx_sect_story(doc, pages.p[page].sect, footer, v);
  st = oid ? gx_common_find_story(&doc->c, oid) : gx_sect_make_story(doc, pages.p[page].sect, footer, v);
  if (!st) { SysBeep(); return; }
  bodyCaret = caret;
  cellStory = st; cellTab = NULL; hfPage = (int)page; hfFoot = footer;
  anchor = caret = CaretMax();
  InvalFace();
  StartDoc();
  if (EditBox(&b)) {                               /* bring it into view */
    Rect vis; GetPortRect(&vis);
    if (b.v1 < vis.v1 + ruler || b.v2 > vis.v2) {
      int y = base + b.v1 - ruler - (footer ? vis.v2 - vis.v1 - 30 : 4);
      ScrollTo(vis.h1, y < 0 ? 0 : y);
    }
  }
  Repaint();
}

static void CloseHF(void) {
  if (!cellStory || cellTab) { SysBeep(); return; }
  ExitCell(); Follow(); Repaint();
}

/* The section the caret (or the header being edited) belongs to. */
static gx_u32 CurSect(void) { return pages.n ? pages.p[CurPage()].sect : 0; }

static void PageNumber(void) {
  static const gx_u8 field[3] = { GFD_PAGE, 0, 0 };
  int was = cellStory && !cellTab;
  if (!Editable()) return;
  if (!was) EditHF(CurPage(), 1);                  /* from the body it goes into the footer */
  if (!cellStory) return;
  CaretOff();
  if (gx_story_insert_marker(cellStory, caret, GM_FIELD, field, 3) == GX_OK) { caret++; anchor = caret; }
  RefreshAll();
  if (!was) CloseHF();
}

static void RemoveHF(int footer) {
  int v; gx_u32 k; gx_sect s;
  if (!Editable()) return;
  if (cellStory && !cellTab) ExitCell();
  for (v = GH_MAIN; v <= GH_EVEN; v++) {
    for (k = CurSect(); ; k--) {                   /* a linked header is removed where it is defined */
      gx_u32 own;
      gx_sect_get(doc, k, &s);
      own = v == GH_FIRST ? (footer ? s.first_footer : s.first_header) : v == GH_EVEN ? (footer ? s.even_footer : s.even_header) : (footer ? s.footer_oid : s.header_oid);
      if (own) { gx_sect_drop_story(doc, k, footer, v); break; }
      if (!k) break;
    }
  }
  RefreshAll();
}

/* Different first page, different odd and even pages: for the whole document. */
static void ToggleSectFlag(int flag) {
  gx_u32 k, n; gx_sect s; int on;
  if (!Editable()) return;
  if (cellStory && !cellTab) ExitCell();
  gx_sect_get(doc, 0, &s); on = !(s.flags & flag);
  n = gx_sect_count(doc);
  for (k = 0; k < n; k++) {
    gx_sect_get(doc, k, &s);
    s.flags = (gx_u8)(on ? s.flags | flag : s.flags & ~flag);
    gx_sect_put(doc, k, &s);
  }
  RefreshAll();
}

/* Link to previous: a section either shows the header before it or has its own copy. */
static void LinkPrevious(void) {
  gx_u32 sect; gx_sect s; int footer, v; gx_u32 own, page;
  if (!cellStory || cellTab) { Ask("Edit a header or footer first.", "OK", NULL); return; }
  page = (gx_u32)hfPage; footer = hfFoot; sect = pages.p[page].sect;
  if (!sect) { Ask("The first section has nothing to link to.", "OK", NULL); return; }
  PageSect(page, &s); v = gx_page_variant(&s, &pages.p[page]);
  own = v == GH_FIRST ? (footer ? s.first_footer : s.first_header) : v == GH_EVEN ? (footer ? s.even_footer : s.even_header) : (footer ? s.footer_oid : s.header_oid);
  if (own) {
    if (Ask("Link to the previous section? This section's text is dropped.", "Link", "Cancel") != 1) return;
    ExitCell(); gx_sect_drop_story(doc, sect, footer, v);
  } else {
    ExitCell(); gx_sect_unlink(doc, sect, footer, v);
  }
  RefreshAll(); EditHF(page, footer);
}

static void GoSection(int dir) {
  gx_u32 k, sect = CurSect(); int foot = hfFoot, hf = cellStory && !cellTab;
  if (!Editable() || (dir < 0 ? sect == 0 : sect + 1 >= gx_sect_count(doc))) { SysBeep(); return; }
  sect += dir;
  for (k = 0; k < pages.n; k++) if (pages.p[k].sect == sect) break;
  if (k >= pages.n) return;
  if (hf) { EditHF(k, foot); return; }
  if (cellStory) ExitCell();
  { gx_u32 i; for (i = 0; i < lay.nlines; i++) if (lay.lines[i].page == k) { SetCaret(lay.lines[i].start, 0); break; } }
  Follow(); Repaint();
}

/* Numbers typed as inches ("1", "0.75", ".5"), returned in eighth-points. Returns how many were read. */
static int ReadInches(const char *p, gx_u16 *out, int max) {
  int n = 0;
  while (n < max) {
    long whole = 0, frac = 0, scale = 1; int any = 0;
    while (*p == ' ' || *p == ',') p++;
    while (*p >= '0' && *p <= '9' && whole < 1000) { whole = whole * 10 + (*p++ - '0'); any = 1; }
    if (*p == '.') for (p++; *p >= '0' && *p <= '9'; p++) { if (scale < 1000) { frac = frac * 10 + (*p - '0'); scale *= 10; } any = 1; }
    if (!any || whole > 22) break;
    out[n++] = (gx_u16)(whole * 576 + frac * 576 / scale);
  }
  return n;
}
static void WriteInches(char *out, gx_u16 v) {
  sprintf(out, "%u.%02u", (unsigned)(v / 576), (unsigned)(((long)(v % 576) * 100 + 288) / 576));
}

static int PutPageSetup(gx_u32 sect, gx_sect *s) {   /* keep some room for text */
  if ((gx_u32)s->ml + s->mr + 576 > s->pagew || (gx_u32)s->mt + s->mb + 576 > s->pageh) { Ask("Those margins leave no room for text.", "OK", NULL); return 0; }
  if (gx_page_change(doc, &pageUndo, sect, s)) { SysBeep(); return 0; }
  dirty = 1;
  if (cellStory) ExitCell();
  RefreshAll();
  return 1;
}

static void DoMargins(void) {
  static char t[FIND_MAX + 1]; gx_sect s; gx_u16 v[4]; char a[12], b[12], c[12], d[12]; gx_u32 sect = CurSect();
  if (!Editable()) return;
  gx_sect_get(doc, sect, &s);
  WriteInches(a, s.mt); WriteInches(b, s.mb); WriteInches(c, s.ml); WriteInches(d, s.mr);
  sprintf(t, "%s %s %s %s", a, b, c, d);
  if (!AskText("Margins (in): top bottom left right", t)) return;
  if (ReadInches(t, v, 4) != 4) { SysBeep(); return; }
  s.mt = v[0]; s.mb = v[1]; s.ml = v[2]; s.mr = v[3];
  PutPageSetup(sect, &s);
}

static void DoOrientation(int landscape) {
  gx_sect s; gx_u32 sect = CurSect(); gx_u16 t;
  if (!Editable()) return;
  gx_sect_get(doc, sect, &s);
  if ((s.pagew > s.pageh) == landscape) return;
  t = s.pagew; s.pagew = s.pageh; s.pageh = t;
  PutPageSetup(sect, &s);
}

static void DoPaper(int which) {                     /* Letter, Legal, A4 in eighth-points */
  static const gx_u16 pw[3] = { 4896, 4896, 4762 }, ph[3] = { 6336, 8064, 6735 };
  gx_sect s; gx_u32 sect = CurSect(); int wide;
  if (!Editable()) return;
  gx_sect_get(doc, sect, &s);
  wide = s.pagew > s.pageh;
  s.pagew = wide ? ph[which] : pw[which]; s.pageh = wide ? pw[which] : ph[which];
  PutPageSetup(sect, &s);
}

static void DoColumns(int n) {
  gx_sect s; gx_u32 sect = CurSect();
  if (!Editable()) return;
  gx_sect_get(doc, sect, &s);
  s.columns = (gx_u8)n; if (!s.gap) s.gap = 288;
  PutPageSetup(sect, &s);
}

static void DoSectionBreak(void) {
  gx_u32 at;
  if (!Editable() || cellStory) { SysBeep(); return; }
  DeleteSelection();
  CaretOff(); at = caret;
  if (gx_sect_break(doc, at) == GX_OK) { caret = anchor = at + 1; RefreshAll(); Follow(); Repaint(); }
  else SysBeep();
}

static void DoColumnBreak(void) { gx_u8 b = GM_COLBREAK; if (Editable() && !cellStory) InsertBytes(&b, 1); else SysBeep(); }

static void DoHFPosition(void) {
  static char t[FIND_MAX + 1]; gx_sect s; gx_u16 v[2]; char a[12], b[12]; gx_u32 sect = CurSect();
  if (!Editable()) return;
  gx_sect_get(doc, sect, &s);
  WriteInches(a, s.head_top ? s.head_top : 288); WriteInches(b, s.foot_bottom ? s.foot_bottom : 288);
  sprintf(t, "%s %s", a, b);
  if (!AskText("From edge (in): header footer", t)) return;
  if (ReadInches(t, v, 2) != 2) { SysBeep(); return; }
  s.head_top = v[0]; s.foot_bottom = v[1];
  if (gx_page_change(doc, &pageUndo, sect, &s)) SysBeep(); else dirty = 1;
  RefreshAll();
}

static void DoNumberFormat(void) {
  static const char codes[] = "1aAiI";
  static char t[FIND_MAX + 1]; gx_sect s; gx_u32 sect = CurSect(); const char *p, *f; unsigned start = 0;
  if (!Editable()) return;
  gx_sect_get(doc, sect, &s);
  sprintf(t, "%c %u", codes[s.num_format <= 4 ? s.num_format : 0], (unsigned)s.num_start);
  if (!AskText("Format 1 a A i I, start (0: go on)", t)) return;
  f = t[0] ? strchr(codes, t[0]) : NULL;
  if (!f) { SysBeep(); return; }
  for (p = t + 1; *p == ' '; p++) ;
  while (*p >= '0' && *p <= '9' && start < 3000) start = start * 10 + (*p++ - '0');
  s.num_format = (gx_u8)(f - codes); s.num_start = (gx_u16)start;
  if (gx_page_change(doc, &pageUndo, sect, &s)) SysBeep(); else dirty = 1;
  RefreshAll();
}

static void PageWidth(void) {
  gx_sect s; int pw;
  if (!Editable()) return;
  PageSect(CurPage(), &s);
  pw = s.pagew / 8 + 8;
  Rezoom((int)(590L * 100 / pw));
}

/* ---- list windows ----------------------------------------------------------------------- */

#define PICK_MAX 24
#define PICK_ROWS 12
static char pickName[PICK_MAX][64];
static int pickStyle[PICK_MAX];               /* style id to draw the name in, or -1 for plain */
static int pickN, pickSel;
static const char *pickTitle;

static void PickRect(int i, Rect *r) {
  r->v1 = 16 + (i % PICK_ROWS) * 12; r->v2 = r->v1 + 12;
  r->h1 = i < PICK_ROWS && pickN <= PICK_ROWS ? 8 : 8 + (i / PICK_ROWS) * 232;
  r->h2 = pickN <= PICK_ROWS ? 472 : r->h1 + 228;
}
static void PickContents(void) {
  int i; Rect r;
  curFont = -1;
  UseFont(0, 0); SetTextFace(0);
  MoveTo(8, 11); DrawText((Pointer)pickTitle, (int)strlen(pickTitle));
  for (i = 0; i < pickN; i++) {
    const gx_style *st = pickStyle[i] >= 0 ? gx_common_style(&doc->c, (gx_u8)pickStyle[i]) : NULL;
    PickRect(i, &r); EraseRect(&r);
    if (st) {
      gx_u8 face = gx_props_u8(&st->props, GP_FACE, 0); int pt = gx_props_u16(&st->props, GP_SIZE, 96) / 8;
      UseFont(FamOf(gx_props_u8(&st->props, GP_FONT, 0)), pt > 12 ? 12 : pt); SetTextFace(face & 27);
    }
    MoveTo(r.h1 + 4, r.v2 - 3); DrawText((Pointer)pickName[i], (int)strlen(pickName[i]));
    if (st) { UseFont(0, 0); SetTextFace(0); }
    if (i == pickSel) InvertRect(&r);
  }
  curFont = -1;
}
static void PickClear(const char *title) { pickTitle = title; pickN = 0; pickSel = 0; }
static void PickAdd(const char *name, int style) {
  if (pickN == PICK_MAX) return;
  strncpy(pickName[pickN], name, 63); pickName[pickN][63] = 0; pickStyle[pickN] = style; pickN++;
}
/* A modal list: click a line, or arrows and Return. Returns its index, -1 for Esc. */
static int Pick(void) {
  static ParamList wp; static char title[] = "\pGSX-Write";
  int result = -2, i, rows = pickN > PICK_ROWS ? PICK_ROWS : pickN, high = 20 + rows * 12; GrafPortPtr win;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0xC0E4;
  wp.wTitle      = (Pointer)title;
  wp.wDataH = high; wp.wDataW = 480; wp.wMaxH = high; wp.wMaxW = 480;
  wp.wPosition.v1 = 30; wp.wPosition.h1 = 80; wp.wPosition.v2 = 30 + high; wp.wPosition.h2 = 560;
  wp.wPlane = (GrafPortPtr)topMost;
  CaretOff();
  Park();
  win = NewWindow(&wp);
  if (!win) return -1;
  SetContentDraw((VoidProcPtr)PickContents, win);
  StartDrawing(win); PickContents();
  while (result < -1) {
    int ev, old = pickSel; Ready(); ev = TaskMaster(0x076E, &lastEvent);
    if (FrontWindow() != win) SelectWindow(win);
    if (ev == wInGoAway) result = -1;
    else if (ev == wInSpecial || ev == wInMenuBar) HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
    else if (ev == keyDownEvt || ev == autoKeyEvt) {
      int c = (int)(lastEvent.message & 0xFF);
      if (c == 0x0D) result = pickSel;
      else if (c == 0x1B) result = -1;
      else if (c == 0x0B && pickSel > 0) pickSel--;
      else if (c == 0x0A && pickSel + 1 < pickN) pickSel++;
    } else if (ev == wInContent) {
      Point p = lastEvent.where; Rect r;
      StartDrawing(win); GlobalToLocal(&p);
      for (i = 0; i < pickN; i++) { PickRect(i, &r); if (p.v >= r.v1 && p.v < r.v2 && p.h >= r.h1 && p.h < r.h2) result = i; }
    }
    if (result < -1 && pickSel != old) { StartDrawing(win); PickContents(); }
  }
  CloseWindow(win);
  curFont = -1;
  if (docWindow) StartDoc();
  return result;
}

/* ---- named styles ------------------------------------------------------------------------ */

static int ParStyleAt(gx_u32 off) { gx_u32 st; return ES()->pars[gx_story_par_index(ES(), off, &st)].style; }
static int CharStyleAt(gx_u32 off) { gx_u32 st; return ES()->runs[gx_story_run_index(ES(), off, &st)].style; }

static void ApplyStyle(int id) {
  const gx_style *st = gx_common_style(&doc->c, (gx_u8)id);
  if (st) DoStyle(st->name);
}
/* kinds: a bit per GS_PARA, GS_CHAR. custom: leave out the built-in ones. current gets the highlight. */
static void StyleList(const char *title, int kinds, int custom, int current) {
  gx_u32 i;
  gx_style_heading3(doc);
  PickClear(title);
  for (i = 0; i < doc->c.nstyles; i++) {
    const gx_style *st = &doc->c.styles[i];
    if (st->kind > GS_CHAR || !(kinds & (1 << st->kind)) || (custom && gx_style_builtin(doc, st->id))) continue;
    if (st->id == current) pickSel = pickN;
    PickAdd(st->name, st->id);
  }
}
static int PickStyle(const char *title, int kinds, int custom, int current) {
  int k;
  StyleList(title, kinds, custom, current);
  if (!pickN) { Ask("There is no style you made yet.", "OK", NULL); return -1; }
  k = Pick();
  return k < 0 ? -1 : pickStyle[k];
}
static int StyleReady(void) {                  /* named styles belong to body text */
  if (!Editable()) return 0;
  if (cellStory) { Ask("Styles apply to the body text.", "OK", NULL); return 0; }
  return 1;
}
static void StyleGallery(void) {
  int id;
  if (!StyleReady()) return;
  id = PickStyle("Styles Gallery", 3, 0, ParStyleAt(SelLo()));
  if (id >= 0) ApplyStyle(id);
  CaretOn();
}
static void StylesPane(void) {                 /* stays open, so several styles can be tried or applied */
  int k, sel = -1;
  if (!StyleReady()) return;
  for (;;) {
    StyleList("Styles: click to apply, Esc closes", 3, 0, ParStyleAt(SelLo()));
    PickAdd("Clear All", -1);
    if (sel >= 0) pickSel = sel;
    k = Pick();
    if (k < 0) break;
    sel = k;
    if (pickStyle[k] < 0) ClearAllFormatting(); else ApplyStyle(pickStyle[k]);
  }
  CaretOn();
}
static void CharStyleCommand(void) {
  int k, id;
  if (!StyleReady()) return;
  if (SelLo() == SelHi()) { Ask("Select the text first.", "OK", NULL); return; }
  StyleList("Character Style", 1 << GS_CHAR, 0, CharStyleAt(SelLo()));
  PickAdd("(none)", -1);
  k = Pick();
  if (k >= 0) {
    id = pickStyle[k] < 0 ? 0 : pickStyle[k];
    if (gx_story_set_run_style(ES(), SelLo(), SelHi() - SelLo(), (gx_u8)id) == GX_OK) RefreshLook(SelLo(), SelHi(), 0);
  }
  CaretOn();
}
static void CreateStyle(void) {
  static char name[FIND_MAX + 1] = ""; int kind, id; gx_u32 off = SelLo();
  if (!StyleReady()) return;
  if (!AskText("Name of the new style:", name) || !name[0]) return;
  kind = Ask("It styles paragraphs or characters?", "Paragraph", "Characters");
  if (!kind) return;
  kind = kind == 1 ? GS_PARA : GS_CHAR;
  id = gx_style_capture(doc, ES(), off, (gx_u8)kind, name);
  if (id < 0) { Ask("That name is taken.", "OK", NULL); return; }
  if (kind == GS_PARA) ApplyStyle(id);
  else if (SelLo() < SelHi() && gx_story_set_run_style(ES(), off, SelHi() - off, (gx_u8)id) == GX_OK) RefreshLook(off, SelHi(), 0);
  dirty = 1; CaretOn();
}
static void ModifyStyleId(int id) {
  static char look[80]; int keep = askMax, ok1;
  gx_style_describe(doc, id, look);
  askMax = 70;
  ok1 = AskText("Font size bold italic center red:", look);
  askMax = keep;
  if (!ok1) return;
  if (gx_style_modify(doc, id, look) != GX_OK) { Ask("A word there is not understood.", "OK", NULL); return; }
  RefreshAll(); CaretOn();
}
static void ModifyStyle(void) {
  int id;
  if (!StyleReady()) return;
  id = PickStyle("Modify which style?", 3, 0, ParStyleAt(SelLo()));
  if (id >= 0) ModifyStyleId(id);
  CaretOn();
}
static void UpdateStyle(void) {                /* the style at the caret takes the look of the text there */
  int id; gx_u32 off = SelLo();
  if (!StyleReady()) return;
  id = SelLo() < SelHi() && CharStyleAt(off) ? CharStyleAt(off) : ParStyleAt(off);
  CaretOff();
  if (gx_style_update(doc, ES(), off, id) == GX_OK) RefreshAll(); else SysBeep();
  CaretOn();
}
static void DeleteStyleId(int id) {
  if (gx_style_delete(doc, id) != GX_OK) { Ask("A built-in style cannot be deleted.", "OK", NULL); return; }
  RefreshAll(); CaretOn();
}
static void DeleteStyle(void) {
  int id;
  if (!StyleReady()) return;
  id = PickStyle("Delete which style?", 3, 1, -1);
  if (id >= 0) DeleteStyleId(id);
  CaretOn();
}
static void SetDefaultStyles(void);
static void ManageStyles(void) {
  int k, r;
  if (!StyleReady()) return;
  for (;;) {
    char msg[96]; const gx_style *st;
    StyleList("Manage Styles", 3, 0, -1);
    PickAdd("New style...", -1);
    PickAdd("Use these styles for new documents", -1);
    k = Pick();
    if (k < 0) break;
    if (k == pickN - 1) { SetDefaultStyles(); continue; }
    if (pickStyle[k] < 0) { CreateStyle(); continue; }
    st = gx_common_style(&doc->c, (gx_u8)pickStyle[k]);
    sprintf(msg, "Style %.20s:", st->name);
    r = Ask(msg, "Modify", "Delete");
    if (r == 1) ModifyStyleId(st->id); else if (r == 2) DeleteStyleId(st->id);
  }
  CaretOn();
}
static void ApplyStylesCommand(void) {         /* by typed name */
  static char name[FIND_MAX + 1] = ""; int id; const gx_style *st;
  if (!StyleReady()) return;
  st = gx_common_style(&doc->c, (gx_u8)ParStyleAt(SelLo()));
  if (st) { strncpy(name, st->name, FIND_MAX); name[FIND_MAX] = 0; }
  if (!AskText("Apply style:", name)) return;
  gx_style_heading3(doc);
  id = gx_style_find(doc, name);
  if (id < 0) Ask("No style of that name.", "OK", NULL); else ApplyStyle(id);
  CaretOn();
}
static void StyleInspector(void) {
  for (;;) {
    char line[96], what[80]; gx_u32 off, st, pi, ri; const gx_style *ps, *cs; const gx_eff *e; int k;
    if (!StyleReady()) return;
    off = SelLo(); pi = gx_story_par_index(ES(), off, &st); ri = gx_story_run_index(ES(), off, &st);
    ps = gx_common_style(&doc->c, ES()->pars[pi].style);
    cs = ES()->runs[ri].style ? gx_common_style(&doc->c, ES()->runs[ri].style) : NULL;
    e = EffAt(ES(), off);
    PickClear("Style Inspector");
    sprintf(line, "Paragraph style: %.30s", ps ? ps->name : "?"); PickAdd(line, -1);
    sprintf(line, "Added paragraph formatting: %s", ES()->pars[pi].props.len ? "yes" : "none"); PickAdd(line, -1);
    sprintf(line, "Character style: %.30s", cs ? cs->name : "(none)"); PickAdd(line, -1);
    sprintf(line, "Added character formatting: %s", ES()->runs[ri].props.len ? "yes" : "none"); PickAdd(line, -1);
    what[0] = 0;
    if (e->face & GF_BOLD) strcat(what, " bold");
    if (e->face & GF_ITALIC) strcat(what, " italic");
    if (e->face & GF_UNDERLINE) strcat(what, " underline");
    sprintf(line, "Looks: %.20s %u pt%s", e->font < doc->c.nfonts ? doc->c.fonts[e->font].name : "Shaston", (unsigned)(e->size8 / 8), what); PickAdd(line, -1);
    PickAdd("Clear paragraph formatting", -1);
    PickAdd("Clear character formatting", -1);
    k = Pick();
    if (k == 5 || k == 6) {
      CaretOff();
      if (k == 5) { static const gx_u8 ids[8] = { GP_ALIGN, GP_INDENT_L, GP_INDENT_R, GP_INDENT_FIRST, GP_SPACE_BEFORE, GP_SPACE_AFTER, GP_LINE_SPACING, GP_TABS };
        int i, done1 = 0; for (i = 0; i < 8; i++) if (gx_story_par_prop(ES(), off, ids[i], NULL, 0) == GX_OK) { if (done1) gx_story_undo_join(ES()); done1 = 1; } RefreshPars(0); }
      else {
        gx_u32 lo = SelLo(), hi = SelHi(); int i;
        if (lo == hi) { gx_u32 s0; gx_u32 p = gx_story_par_index(ES(), lo, &s0); lo = s0; hi = s0 + ES()->pars[p].len; }
        for (i = 0; i < 5; i++) if (gx_story_format(ES(), lo, hi - lo, runProp[i], NULL, 0) == GX_OK && i) gx_story_undo_join(ES());
        RefreshLook(lo, hi, 0);
      }
      continue;
    }
    if (k < 0) break;
  }
  CaretOn();
}
static void SetDefaultStyles(void) {           /* new documents take this one's styles and page setup */
  gx_wdoc *keep = doc, *t = gx_wdoc_blank_like(doc); int ok1;
  if (!t) { SysBeep(); return; }
  doc = t; ok1 = WriteTo(DEFAULT_TPL); doc = keep;
  gx_wdoc_free(t);
  Ask(ok1 ? "New documents will use these styles." : "Could not write beside the program.", "OK", NULL);
}
static void ClearAllFormatting(void) {
  gx_u32 lo = SelLo(), hi = SelHi(), st, p;
  if (!Editable()) return;
  if (lo == hi) { p = gx_story_par_index(ES(), lo, &st); lo = st; hi = st + ES()->pars[p].len; }
  pendFace = pendFont = pendSize = -1;
  CaretOff();
  if (gx_story_clear_format(ES(), lo, hi - lo) == GX_OK) RefreshPars(1); else SysBeep();
  CaretOn();
}

/* ---- moving about ------------------------------------------------------------------------ */

static void PageMove(int dir, int extend) {   /* one window height; lands in a table cell if one is there */
  Rect vis, c; int high, y; gx_table *t; gx_u32 idx;
  if (!Editable() || !CaretRect(&c, caret)) return;
  if (cellStory) { ExitCell(); extend = 0; }
  StartDoc(); GetPortRect(&vis);
  high = vis.v2 - vis.v1 - ruler - LINE_H;
  y = c.v1 + dir * high + 2;
  if (behind) LayTo(y, 0);
  if (!extend && y + base >= 0 && CellHit(c.h1, y, &t, &idx)) { EnterCell(t, idx, 0); Follow(); Repaint(); return; }
  SetCaret(y + base < 0 ? 0 : OffsetAtPoint(c.h1, y), extend);
}
static void MovePar(int dir) {
  gx_u32 at;
  if (!Editable() || cellStory) { SysBeep(); return; }
  at = caret;
  CaretOff();
  if (gx_story_move_par(ES(), at, dir, &at) != GX_OK) { SysBeep(); CaretOn(); return; }
  caret = anchor = at;
  RefreshAll(); EnsureCaretVisible(); CaretOn();
}
static void Promote(int dir) {
  if (!Editable() || cellStory) { SysBeep(); return; }
  CaretOff();
  if (gx_story_promote(doc, ES(), SelLo(), dir) != GX_OK) { SysBeep(); CaretOn(); return; }
  RefreshPars(1); CaretOn();
}
static void NextFootnote(void) {
  gx_u32 i, n, from;
  if (!Editable() || cellStory) { SysBeep(); return; }
  n = doc->body->tlen; from = SelHi();
  for (i = 0; i < n; i++) {
    gx_u32 at = (from + i) % n;
    if (doc->body->text[at] == GM_FOOTREF && at + 1 != caret) { SetCaret(at + 1, 0); return; }
  }
  SysBeep();
}
static void GoBack(void) {                     /* cycles through the last three places that were edited */
  if (!Editable() || !nback) { SysBeep(); return; }
  if (cellStory) ExitCell();
  if (backPos >= nback) backPos = 0;
  SetCaret(backAt[backPos] > CaretMax() ? CaretMax() : backAt[backPos], 0);
  backPos++;
}
static void SelectRange(gx_u32 lo, gx_u32 hi) { CaretOff(); anchor = lo; caret = hi; CaretOn(); }
/* F8: the first press starts extending; each later one takes the word, sentence, paragraph, everything. */
static void ExtendCommand(void) {
  static int step = 0; const gx_u8 *t; gx_u32 lo, hi, n;
  if (!Editable()) return;
  if (!extMode) { extMode = 1; step = 0; return; }
  t = ES()->text; n = CaretMax(); lo = SelLo(); hi = SelHi(); step++;
  if (step == 1) {
    while (lo > 0 && IsWordByte(t[lo - 1])) lo--;
    while (hi < n && IsWordByte(t[hi])) hi++;
  } else if (step == 2) {
    while (lo > 0 && t[lo - 1] != GM_CR && !(lo > 1 && t[lo - 1] == ' ' && (t[lo - 2] == '.' || t[lo - 2] == '!' || t[lo - 2] == '?'))) lo--;
    while (hi < n && t[hi] != GM_CR && t[hi] != '.' && t[hi] != '!' && t[hi] != '?') hi++;
    if (hi < n && t[hi] != GM_CR) hi++;
  } else if (step == 3) {
    while (lo > 0 && t[lo - 1] != GM_CR) lo--;
    while (hi < n && t[hi] != GM_CR) hi++;
  } else { lo = 0; hi = n; }
  SelectRange(lo, hi);
}
static void ColumnCommand(void) {              /* drag (or Shift-arrows) now marks a rectangle */
  if (!Editable() || cellStory) { SysBeep(); return; }
  colMode = !colMode;
  CheckMItem(colMode, 632);
  CaretOff(); anchor = caret; CaretOn();
}
static void FindPrevious(void) {
  long at; gx_u32 n;
  if (!Editable() || cellStory) return;
  if (!findText[0] && !AskText("Find:", findText)) return;
  n = (gx_u32)strlen(findText);
  if (!n) return;
  at = gx_story_find_back(doc->body, SelLo(), findText, n, 0);
  if (at < 0) at = gx_story_find_back(doc->body, doc->body->tlen, findText, n, 0);    /* wrap */
  if (at < 0) { SysBeep(); return; }
  SetCaret((gx_u32)at, 0); SetCaret((gx_u32)at + n, 1);
  StartDoc(); DrawContents();
}
static void DoReplace(void) {                  /* one at a time, once around the document from the caret */
  gx_u32 n, m, from, origin; long at; int r, wrapped = 0, seen = 0;
  if (!Editable() || cellStory) return;
  if (!AskText("Find:", findText) || !findText[0] || !AskText("Replace with:", replText)) return;
  n = (gx_u32)strlen(findText); m = (gx_u32)strlen(replText);
  from = origin = SelLo();
  for (;;) {
    at = gx_story_find(doc->body, from, findText, n, 0);
    if (at < 0 && !wrapped) { wrapped = 1; from = 0; continue; }
    if (at < 0 || (wrapped && (gx_u32)at >= origin)) break;
    seen = 1;
    SetCaret((gx_u32)at, 0); SetCaret((gx_u32)at + n, 1);
    StartDoc(); DrawContents();
    r = Ask("Replace this one?", "Replace", "Skip");
    if (!r) break;
    from = (gx_u32)at + n;
    if (r == 1) {
      CaretOff();
      if (gx_story_delete(doc->body, (gx_u32)at, n) != GX_OK) break;
      if (m && gx_story_insert(doc->body, (gx_u32)at, replText, m) == GX_OK) gx_story_undo_join(doc->body);
      caret = anchor = (gx_u32)at + m; NoteEdit((gx_u32)at, (int)m - (int)n); RefreshAll();
      from = (gx_u32)at + m;
      if ((gx_u32)at < origin) origin = origin + m - n;
    }
  }
  if (!seen) Ask("No match.", "OK", NULL);
  CaretOn();
}
static void PasteSpecial(void) {
  int r;
  if (!Editable()) return;
  r = Ask("Paste as:", "Formatted", "Text only");
  if (r == 1) PasteFormatted(); else if (r == 2) DoPaste();
}

/* ---- properties and templates ------------------------------------------------------------ */

static void DateLine(char *out, const char *label, gx_u32 t) {
  time_t tt = (time_t)t; const char *s = t ? ctime(&tt) : NULL;
  sprintf(out, "%s: %.24s", label, s ? s : "-");
}
static void Properties(void) {
  static const char *label[5] = { "Title", "Author", "Subject", "Keywords", "Comments" };
  static char buf[128];
  if (!Editable()) return;
  for (;;) {
    gx_meta m; char line[96]; char *field[5]; int size[5], k, keep; gx_u32 words, chars, pars;
    gx_meta_get(&doc->c, &m);
    field[0] = m.title; field[1] = m.author; field[2] = m.subject; field[3] = m.keywords; field[4] = m.comments;
    size[0] = size[1] = size[2] = size[3] = 63; size[4] = 127;
    PickClear("Properties: click a field to change it");
    for (k = 0; k < 5; k++) { sprintf(line, "%s: %.50s", label[k], field[k]); PickAdd(line, -1); }
    gx_wdoc_counts(doc, &words, &chars, &pars);
    sprintf(line, "Pages %lu   Words %lu   Characters %lu   Paragraphs %lu", (unsigned long)pages.n, (unsigned long)words, (unsigned long)chars, (unsigned long)pars); PickAdd(line, -1);
    DateLine(line, "Created", m.created); PickAdd(line, -1);
    DateLine(line, "Saved", m.modified); PickAdd(line, -1);
    k = Pick();
    if (k < 0) break;
    if (k > 4) continue;
    strcpy(buf, field[k]);
    keep = askMax; askMax = size[k];
    if (AskText(label[k], buf)) {
      strcpy(field[k], buf);
      if (!m.created) m.created = (gx_u32)time(NULL);
      if (gx_meta_put(&doc->c, &m) == 0) dirty = 1;
    }
    askMax = keep;
  }
  CaretOn();
}

/* a new, untitled document from a built-in (0..2) or from a file */
static void UseTemplate(gx_wdoc *d) {
  if (!d) { SysBeep(); return; }
  FreeDocument();
  doc = d; curPath[0] = 0; curIsSample = 0; pendFace = pendFont = pendSize = -1; dirty = 0;
  InvalFace(); SetDocText("", 0);
  ShowDocument();
}
static void OpenTemplate(const char *path) {
  LoadDocument(path);
  curPath[0] = 0; curIsSample = 0;
  ShowDocument();
}
/* The files ending .TPL beside the program, except the default one. */
static void ListTemplates(void) {
  static OpenRecGS op; static DirEntryRecGS de; static RefNumRecGS cl;
  static GSString255 dir; static ResultBuf255 name;
  dir.length = (Word)strlen(TPL_DIR); memcpy(dir.text, TPL_DIR, dir.length);
  memset(&op, 0, sizeof op); op.pCount = 2; op.pathname = &dir;
  OpenGS(&op);
  if (toolerror()) return;
  name.bufSize = sizeof name;
  memset(&de, 0, sizeof de); de.pCount = 5; de.refNum = op.refNum; de.base = 1; de.displacement = 1; de.name = &name;
  for (;;) {
    char n[20]; int len;
    GetDirEntryGS(&de);
    if (toolerror()) break;
    len = name.bufString.length;
    if (len < 5 || len > 15) continue;
    memcpy(n, name.bufString.text, (size_t)len); n[len] = 0;
    if ((n[len - 4] == '.') && (n[len - 3] | 32) == 't' && (n[len - 2] | 32) == 'p' && (n[len - 1] | 32) == 'l' && strcmp(n, "NORMAL.TPL")) PickAdd(n, -1);
  }
  cl.pCount = 1; cl.refNum = op.refNum; CloseGS(&cl);
}
static void PersonalTemplates(void) {
  char path[40]; int k;
  if (!ConfirmClose()) return;
  PickClear("Personal Templates");
  ListTemplates();
  if (!pickN) { Ask("No personal templates yet.", "OK", NULL); return; }
  k = Pick();
  if (k < 0) return;
  sprintf(path, "%s%.15s", TPL_DIR, pickName[k]);
  OpenTemplate(path);
}
static void NewFromTemplate(void) {
  static SFReplyRec reply; static char prompt[] = "\pOpen a template:";
  char path[130]; int k, n;
  PickClear("New from Template");
  PickAdd("Letter", -1); PickAdd("Memo", -1); PickAdd("Report", -1); PickAdd("Personal templates...", -1); PickAdd("Another file...", -1);
  k = Pick();
  if (k < 0) return;
  if (k == 3) { PersonalTemplates(); return; }
  if (!ConfirmClose()) return;
  if (k < 3) { UseTemplate(gx_wdoc_template(k)); return; }
  Park();
  Ready(); SFGetFile(100, 50, (Pointer)prompt, NULL, NULL, &reply);
  if (!reply.good) return;
  n = (unsigned char)reply.fullPathname[0];
  memcpy(path, reply.fullPathname + 1, (size_t)n); path[n] = 0;
  OpenTemplate(path);
}
static void SaveAsTemplate(void) {
  static char name[FIND_MAX + 1] = ""; char path[40]; int i, ok1 = 1, keep = askMax;
  if (!Editable()) return;
  askMax = 11;
  ok1 = AskText("Template name:", name);
  askMax = keep;
  if (!ok1 || !name[0]) return;
  for (i = 0; name[i]; i++) if (!((name[i] | 32) >= 'a' && (name[i] | 32) <= 'z') && !(i && ((name[i] >= '0' && name[i] <= '9') || name[i] == '.'))) ok1 = 0;
  if (!ok1) { Ask("Use letters, digits and periods.", "OK", NULL); return; }
  sprintf(path, "%s%.11s.TPL", TPL_DIR, name);
  if (!WriteTo(path)) Ask("Could not write beside the program.", "OK", NULL);
}

/* Signed inches, two places. */
static void WriteSigned(char *out, long v) {
  if (v < 0) { *out++ = '-'; v = -v; }
  WriteInches(out, (gx_u16)v);
}
/* Put a paragraph value on every paragraph of the selection; join makes it one undo step with the one before. */
static int ParValue(gx_u8 id, long value, int join) {
  gx_u8 v[2]; gx_u32 lo = SelLo(), hi = SelHi(), off = lo, st, pi; int n = 0;
  v[0] = (gx_u8)value; v[1] = (gx_u8)(value >> 8);
  do {
    pi = gx_story_par_index(ES(), off, &st);
    if (gx_story_par_prop(ES(), off, id, v, 2) != GX_OK) break;
    if (join || n) gx_story_undo_join(ES());
    n++;
    off = st + ES()->pars[pi].len;
  } while (off < hi && off < ES()->tlen);
  return join || n;
}
static void DoIndentSpacing(void) {
  static const gx_u8 ids[6] = { GP_INDENT_L, GP_INDENT_R, GP_INDENT_FIRST, GP_SPACE_BEFORE, GP_SPACE_AFTER, GP_LINE_SPACING };
  static char t[FIND_MAX + 1]; gx_eff e; long was[6], v[6]; char a[14], b[14], c[14]; const char *p; int i, changed = 0;
  if (!Editable() || cellStory) { SysBeep(); return; }
  gx_eff_par(&doc->c, ES(), SelLo(), &e);
  was[0] = e.indent_l - (e.list ? GX_LIST_INDENT * (e.level + 1) : 0);
  was[1] = e.indent_r; was[2] = e.indent_first; was[3] = e.space_before; was[4] = e.space_after; was[5] = e.line_pct;
  WriteSigned(a, was[0]); WriteSigned(b, was[1]); WriteSigned(c, was[2]);
  sprintf(t, "%s %s %s", a, b, c);
  if (!AskText("Indent (in): left right first", t)) return;
  for (p = t, i = 0; i < 3; i++) if (!gx_read_num(&p, 576L, &v[i]) || v[i] > 6L * 576L || v[i] < (i == 2 ? -6L * 576L : 0)) { SysBeep(); return; }
  sprintf(t, "%ld %ld %ld", (was[3] + 4) / 8, (was[4] + 4) / 8, was[5]);
  if (!AskText("Before, after (pt), line spacing %", t)) return;
  for (p = t, i = 3; i < 6; i++) if (!gx_read_num(&p, i == 5 ? 1L : 8L, &v[i]) || v[i] < (i == 5 ? 50 : 0) || v[i] > (i == 5 ? 500 : 1584)) { SysBeep(); return; }
  /* only what was typed differently: paragraphs of a selection keep their own other values */
  { char x[14], y[14]; for (i = 0; i < 6; i++) {
      if (i < 3) { WriteSigned(x, was[i]); WriteSigned(y, v[i]); if (!strcmp(x, y)) continue; }
      else if (i < 5 ? v[i] == (was[i] + 4) / 8 * 8 : v[i] == was[i]) continue;
      changed = ParValue(ids[i], v[i], changed);
    } }
  if (changed) RefreshPars(0);
}
#define MAX_TABS 8
static void DoTabs(void) {
  static char t[FIND_MAX + 1]; static gx_u8 v[MAX_TABS * 3]; gx_eff e; int n;
  if (!Editable() || cellStory) { SysBeep(); return; }
  gx_eff_par(&doc->c, ES(), SelLo(), &e);
  gx_tabs_format(e.tabs, (int)e.tabn > MAX_TABS ? MAX_TABS : (int)e.tabn, t, sizeof t);
  if (!AskText("Tab stops (in): 1 3c 4r 5.5d", t)) return;
  n = gx_tabs_parse(t, v, MAX_TABS);
  if (n < 0) { Ask("Inches up to 22, then c, r or d.", "OK", NULL); return; }
  ForPars(GP_TABS, n ? v : NULL, (gx_u32)n * 3, -1);
}
static void DoDate(void) {               /* plain text, in the date formats Slides' date field uses */
  time_t now; struct tm *tm; int i, k;
  if (!Editable()) return;
  now = time(NULL); tm = localtime(&now);
  if (!tm) { SysBeep(); return; }
  gx_set_now(tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min);
  PickClear("Insert Date");
  for (i = 0; i < GX_NDATEFMT; i++) PickAdd(gx_date_text(i), -1);
  k = Pick();
  if (k >= 0 && k < GX_NDATEFMT) InsertBytes((const gx_u8 *)gx_date_text(k), (gx_u32)strlen(gx_date_text(k)));
  CaretOn();
}
static void DoListStyle(void) {
  int k;
  if (!Editable() || cellStory) { SysBeep(); return; }
  PickClear("Multilevel List (Tab, Shift-Tab: level)");
  PickAdd("1.  a.  i.", -1); PickAdd("1.  1.1.  1.1.1.", -1); PickAdd("Bullets by level", -1); PickAdd("No list", -1);
  k = Pick();
  if (k >= 0 && gx_story_set_list(&doc->c, ES(), SelLo(), SelHi(), k == 0 ? GL_NUMBER : k == 1 ? GL_OUTLINE : k == 2 ? GL_BULLET : GL_NONE)) RefreshPars(1);
  CaretOn();
}
static void DoPageBorder(int kind) {
  gx_sect s; gx_u32 sect = CurSect();
  if (!Editable()) return;
  gx_sect_get(doc, sect, &s);
  if (s.border == kind) return;
  s.border = (gx_u8)kind;
  if (gx_page_change(doc, &pageUndo, sect, &s)) SysBeep(); else dirty = 1;
  RefreshAll();
}

/* A menu item too long for its menu opens a list; each line is one of the old commands. */
static int Submenu(int item) {
  static const char *const border[] = { "None", "Single Line", "Double Line", "Thick Line", "Shadow" };
  static const char *const paper[] = { "Letter", "Legal", "A4" };
  static const char *const cols[] = { "One Column", "Two Columns", "Three Columns" };
  static const char *const head[] = { "Different First Page", "Different Odd & Even", "Link to Previous", "Remove Header", "Remove Footer" };
  static const char *const ins[] = { "Row Above", "Row Below", "Column Left", "Column Right" };
  static const char *const del[] = { "Row", "Column", "Cells...", "Table" };
  static const char *const sel[] = { "Cell", "Row", "Column", "Table" };
  static const char *const sort[] = { "A to Z", "Z to A" };
  static const char *const tsty[] = { "Apply...", "New...", "Modify...", "Delete..." };
  static const char *const cas[] = { "UPPERCASE", "lowercase", "Title Case" };
  static const char *const text[] = { "Black", "Red", "Blue", "Green" };
  static const char *const mark[] = { "No Highlight", "Yellow", "Blue", "Green", "Pink" };
  static const char *const shade[] = { "Gray", "Yellow", "No Shading" };
  static const struct { int item; const char *title; const char *const *name; int n, id[5]; } sub[] = {
    { 680, "Paper Size", paper, 3, { 423, 424, 425 } },
    { 681, "Columns", cols, 3, { 426, 427, 428 } },
    { 682, "Header Options", head, 5, { 406, 407, 408, 404, 405 } },
    { 683, "Insert", ins, 4, { tab_RowAbove, tab_RowBelow, tab_ColLeft, tab_ColRight } },
    { 684, "Delete", del, 4, { tab_DelRow, tab_DelCol, 604, tab_Delete } },
    { 685, "Select", sel, 4, { 600, 601, 602, 603 } },
    { 686, "Sort", sort, 2, { 608, 609 } },
    { 687, "Table Style", tsty, 4, { 611, 612, 613, 614 } },
    { 688, "Change Case", cas, 3, { 315, 316, 317 } },
    { 689, "Text Color", text, 4, { 350, 351, 352, 353 } },
    { 690, "Highlight", mark, 5, { 354, 355, 356, 357, 358 } },
    { 691, "Shading", shade, 3, { 394, 395, 396 } },
    { 692, "Page Border (this section)", border, 5, { 435, 436, 437, 438, 439 } } };
  int i, k;
  for (i = 0; i < (int)(sizeof sub / sizeof sub[0]); i++) if (sub[i].item == item) {
    PickClear(sub[i].title);
    for (k = 0; k < sub[i].n; k++) PickAdd(sub[i].name[k], -1);
    k = Pick();
    CaretOn();
    return k < 0 || k >= sub[i].n ? 0 : sub[i].id[k];
  }
  return item;
}

/* None, Bullets, Numbering from the panel: set, not toggle */
static void SetList(int kind) {
  if (!Editable() || cellStory) { SysBeep(); return; }
  if (gx_story_set_list(&doc->c, ES(), SelLo(), SelHi(), kind)) RefreshPars(1);
}

/* Commands that work on a layout still being made: they leave the document, or go by RefreshLook, RedrawAfterEdit,
 * SetCaret or Rezoom. */
static int NearOnly(int item) {
  return (item >= 251 && item <= 263) || item == 264 || item == 265 || (item >= 270 && item <= 277) || (item >= 280 && item <= 285) ||
         (item >= 290 && item <= 297) || (item >= 300 && item <= 307) || (item >= 320 && item <= 326) || (item >= 340 && item <= 342) ||
         (item >= 380 && item <= 384) || item == 628 || item == 629 || item == 700 || item == 710 || (item >= 720 && item <= 722);
}
static void HandleMenu(int item) {
  int menu = (int)(lastEvent.wmTaskData >> 16);   /* read now: the save dialog reuses lastEvent */
  /* with no document open the other commands would use a document that is not there, which hangs the machine */
  if (!docWindow && item != 263 && item != file_Open && item != file_OpenDlg && item != file_Quit && item != apple_About) { SysBeep(); HiliteMenu(0, menu); return; }
  item = Submenu(item);
  if (behind && !NearOnly(item)) LayRest();
  if (item == 670 || item == 671) { TableSize(item == 671); HiliteMenu(0, menu); return; }
  if (item >= tab_Insert && item <= tab_AutoFit) { TableCommand(item); HiliteMenu(0, menu); return; }
  switch (item) {
    case 306:        DoList(GL_BULLET); break;
    case 720: case 721: case 722: SetList(item == 720 ? GL_NONE : item == 721 ? GL_BULLET : GL_NUMBER); break;
    case 307:        DoList(GL_NUMBER); break;
    case 313:        DoPageBreak(); break;
    case 385:        PageWidth(); break;
    case 400:        EditHF(CurPage(), 0); break;
    case 401:        EditHF(CurPage(), 1); break;
    case 402:        CloseHF(); break;
    case 403:        PageNumber(); break;
    case 404:        RemoveHF(0); break;
    case 405:        RemoveHF(1); break;
    case 406:        ToggleSectFlag(GSF_FIRST_DIFFERENT); break;
    case 407:        ToggleSectFlag(GSF_ODD_EVEN); break;
    case 408:        LinkPrevious(); break;
    case 409:        GoSection(-1); break;
    case 410:        GoSection(1); break;
    case 411:        DoHFPosition(); break;
    case 412:        DoNumberFormat(); break;
    case 420:        DoMargins(); break;
    case 421: case 422: DoOrientation(item - 421); break;
    case 423: case 424: case 425: DoPaper(item - 423); break;
    case 426: case 427: case 428: DoColumns(item - 425); break;
    case 429:        DoSectionBreak(); break;
    case 435: case 436: case 437: case 438: case 439: DoPageBorder(item - 435); break;
    case 710:        pn_toggle(docWindow, DOC_TOP); if (docWindow) { CaretOff(); StartDoc(); DrawContents(); } break;
    case 700:        showMarks = !showMarks; CheckMItem(showMarks, 700); if (docWindow) { CaretOff(); StartDoc(); DrawContents(); } break;
    case 701:        DoIndentSpacing(); break;
    case 702:        DoTabs(); break;
    case 703:        DoListStyle(); break;
    case 704:        DoDate(); break;
    case 430:        DoColumnBreak(); break;
    case 314:        DoWordCount(); break;
    case 315: case 316: case 317: DoCase(item - 315); break;
    case 318:        CopyFormat(); break;
    case 319:        PasteFormat(); break;
    case 380:        ToggleRuler(); break;
    case 381:        if (docWindow) { ZoomWindow(docWindow); StartDoc(); DrawContents(); } break;
    case 382:        Rezoom(100); break;
    case 383:        Rezoom(150); break;
    case 384:        Rezoom(200); break;
    case 390:        DoFootnote(); break;
    case 391:        EditFootnote(); break;
    case 392:        InsertSymbol(); break;
    case 393:        DoBorder(); break;
    case 394:        DoShade(0x777); break;
    case 395:        DoShade(0xFF0); break;
    case 396:        DoShade(-1); break;
    case 340:        DoFace(GF_STRIKE); break;
    case 341:        DoFace(GF_SUPER); break;
    case 342:        DoFace(GF_SUB); break;
    case 350:        DoColor(GP_COLOR, -1); break;
    case 351:        DoColor(GP_COLOR, 0x700); break;
    case 352:        DoColor(GP_COLOR, 0x007); break;
    case 353:        DoColor(GP_COLOR, 0x070); break;
    case 354:        DoColor(GP_BG, -1); break;
    case 355:        DoColor(GP_BG, 0xFF0); break;
    case 356:        DoColor(GP_BG, 0x77F); break;
    case 357:        DoColor(GP_BG, 0x7F7); break;
    case 358:        DoColor(GP_BG, 0xF77); break;
    case file_Open:    if (ConfirmClose()) { LoadDocument(SAMPLE_PATH); ShowDocument(); } break;
    case file_OpenDlg: if (OpenWithDialog()) ShowDocument(); break;
    case 265:        DoUndoRedo(0); break;          /* Edit > Undo (not a reserved system-edit id) */
    case 251:        DoCut(); break;
    case 252:        DoCopy(); break;
    case 253:        DoPaste(); break;
    case 254:        if (blk) ClearBlock(); else DeleteSelection(); break;
    case 600: case 601: case 602: case 603: case 604: case 605: case 606: case 608: case 609:
    case 611: case 612: case 613: case 614: case 615: CellsCommand(item); break;
    case 616:        SortCommand(0); break;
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
    case 620:        PasteSpecial(); break;
    case 621:        FindPrevious(); break;
    case 622:        DoReplace(); break;
    case 623:        GoBack(); break;
    case 626:        ClearAllFormatting(); break;
    case 627:        NextFootnote(); break;
    case 628: case 629: PageMove(item == 628 ? -1 : 1, extMode); break;
    case 631:        ExtendCommand(); break;
    case 632:        ColumnCommand(); break;
    case 640:        StyleGallery(); break;
    case 641:        StylesPane(); break;
    case 642:        CreateStyle(); break;
    case 643:        ModifyStyle(); break;
    case 644:        UpdateStyle(); break;
    case 645:        DeleteStyle(); break;
    case 646:        ManageStyles(); break;
    case 647:        StyleInspector(); break;
    case 648:        SetDefaultStyles(); break;
    case 649:        ApplyStylesCommand(); break;
    case 650:        CharStyleCommand(); break;
    case 660:        NewFromTemplate(); break;
    case 661:        SaveAsTemplate(); break;
    case 662:        PersonalTemplates(); break;
    case 663:        Properties(); break;
    case 326:        if (doc) gx_style_heading3(doc); DoStyle("Heading 3"); break;
    case 320:        DoStyle("Normal"); break;
    case 321:        DoStyle("Heading 1"); break;
    case 322:        DoStyle("Heading 2"); break;
    case 323:        DoStyle("Title"); break;
    case 324:        DoStyle("Strong"); break;
    case 325:        DoStyle("Emphasis"); break;
    case file_Close: if (ConfirmClose()) CloseDocWindow(); break;
    case file_Quit:  if (ConfirmClose()) done = 1; break;
    case 264:        DoUndoRedo(1); break;
    case apple_About:
      if (!ConfirmClose()) break;                              /* the message takes the document's place */
      SetDocText("GSX-Write 0.8.2 - part of the GSX Office Suite (MIT).", 1);
      OpenDocWindow();
      if (docWindow) { StartDoc(); DrawContents(); }
      break;
    default: break;
  }
  HiliteMenu(0, menu);
}

/* a panel button or a Control-click menu line: run it as if chosen from the menu bar */
static void PanelCommand(int item) {
  Park();
  lastEvent.wmTaskData = 0x00020000L | (LongWord)item;     /* HandleMenu un-highlights menu 2: harmless */
  HandleMenu(item);
}

/* ---- main ---------------------------------------------------------------------------------- */

static const pn_item writeButtons[] = {
  { "", 0, 0, 0, PN_DROP, 96 },
  { "B", 270, 1 }, { "I", 271, 0 }, { "U", 272, 0 },
  { "", 274, 1, PI_LEFT }, { "", 275, 0, PI_CENTER }, { "", 276, 0, PI_RIGHT }, { "", 277, 0, PI_JUST },
  { "", 1, 1, 0, PN_DROP, 44 },
  { "", tab_Insert, 0, PI_TABLE, PN_RIGHT } };
static const struct { const char *name; int id; } parStyle[7] = {
  { "Normal", 320 }, { "Heading 1", 321 }, { "Heading 2", 322 }, { "Heading 3", 326 }, { "Title", 323 }, { "Strong", 324 }, { "Emphasis", 325 } };

static int PanelPressed(int id) {
  gx_u8 face;
  if (!docWindow || !Editable()) return 0;
  if (id >= 274 && id <= 277)
    return EffAt(ES(), SelLo())->align == (id == 274 ? GA_LEFT : id == 275 ? GA_CENTER : id == 276 ? GA_RIGHT : GA_JUSTIFY);
  if (id < 270 || id > 272) return 0;
  face = (pendFace >= 0 && anchor == caret) ? (gx_u8)pendFace
       : EffAt(ES(), anchor != caret ? SelLo() : caret > 0 ? caret - 1 : 0)->face;
  return (face & (id == 270 ? GF_BOLD : id == 271 ? GF_ITALIC : GF_UNDERLINE)) != 0;
}

static const char *PanelValue(int drop) {
  int on = docWindow && Editable(); gx_u32 ps, i; gx_u8 id;
  if (drop == 1) { int list = on ? EffAt(ES(), SelLo())->list : GL_NONE; return list == GL_NUMBER || list == GL_OUTLINE ? "1." : "\xA5"; }
  if (!on) return "Normal";
  id = ES()->pars[gx_story_par_index(ES(), SelLo(), &ps)].style;
  for (i = 0; i < doc->c.nstyles; i++) if (doc->c.styles[i].id == id) return doc->c.styles[i].name;
  return "Normal";
}

static int PanelList(int drop, pn_item *out) {
  int i;
  if (drop == 0) { for (i = 0; i < 7; i++) { out[i].label = parStyle[i].name; out[i].id = parStyle[i].id; } return 7; }
  out[0].label = "None"; out[0].id = 720; out[1].label = "Bullets"; out[1].id = 721; out[2].label = "Numbering"; out[2].id = 722;
  out[3].label = "Multilevel List..."; out[3].id = 703;
  out[4].label = "Increase Indent"; out[4].id = 300; out[4].gap = 1; out[5].label = "Decrease Indent"; out[5].id = 301;
  return 6;
}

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
  lastEvent.wmTaskMask = 0x1F7FL;   /* not 0x80: a click in the button panel must not take the front from the document */
  ShowCursor();
  pn_init(writeButtons, sizeof writeButtons / sizeof writeButtons[0], PanelPressed, PanelValue, PanelList);
  LoadDocument(SAMPLE_PATH);
  OpenDocWindow();
  done = 0;
  do {
    Park(); Ready();
    event = TaskMaster(0x076E, &lastEvent);
    pn_idle(event);
    if ((ruler || docH > 16383) && docWindow && Editable()) {        /* a scroll moves only the pixels: redraw the ruler */
      Rect vis; int far; StartDoc(); GetPortRect(&vis);
      far = base + vis.v2 > 16383 || base + orgY + vis.v2 - vis.v1 > 16383;      /* where the Window Manager moves none: redraw all */
      if ((ruler || far) && (vis.h1 != orgX || vis.v1 != orgY)) { CaretOff(); StartDoc(); DrawFrom(far || vis.h1 != orgX ? 0 : vis.v2); }
    }
    switch (event) {
      case wInSpecial:
      case wInMenuBar:  HandleMenu((int)lastEvent.wmTaskData); break;
      case wInGoAway:   if (ConfirmClose()) CloseDocWindow(); break;
      case wInContent:
        if ((GrafPortPtr)lastEvent.wmTaskData == pn_win) { int id = pn_click(lastEvent.where, docWindow); if (id) PanelCommand(id); }
        else ClickInContent();
        break;
      case keyDownEvt:
      case autoKeyEvt:  TypeKey((int)(lastEvent.message & 0xFF), lastEvent.modifiers); break;
      default:
        if (docWindow && (behind || redraw || sizeDue)) LayIdle();
        if (docWindow && Editable() && anchor == caret && !blk) {   /* blink the caret about twice a second */
          LongWord now = TickCount();
          if (now - lastBlink >= 30) { lastBlink = now; if (caretShown) CaretOff(); else CaretOn(); }
        }
        break;
    }
    if (event) inputAt = TickCount();
  } while (!done);
  CloseDocWindow();
  FreeDocument();
  if (docText) free(docText);
  enddesk();
  return 0;
}
