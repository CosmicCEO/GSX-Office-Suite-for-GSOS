/*
 * GSX Word - Toolbox front end skeleton for GS/OS (ORCA/C).
 *
 * STATUS: UNTESTED. This file has never been compiled or run: there is no ORCA/C and no IIgs or
 * emulator in the environment where it was written. Every Toolbox call, header name, struct field and
 * tool-startup order below is written from memory of the IIgs Toolbox and is [verify] against the
 * Apple IIgs Toolbox Reference and the ORCA/C headers. Treat it as a design sketch of how the
 * portable core (core/*.c, tested on the host) plugs into an event loop, nothing more.
 *
 * Scope of the sketch: start the tools, a menu bar (Apple/File/Edit), one document window, open a
 * .GSX Word file (File > Open via Standard File), lay it out with the core and draw it, scroll
 * redraw on update events, Quit. No editing yet: key events and the Edit menu are stubs.
 */
#pragma lint -1
#pragma optimize -1
#include <types.h>
#include <quickdraw.h>
#include <event.h>
#include <window.h>
#include <menu.h>
#include <control.h>
#include <font.h>
#include <memory.h>
#include <misctool.h>
#include <tools.h>
#include <stdfile.h>
#include <stdio.h>
#include <stdlib.h>
#include "../core/gsx_doc.h"

#define MENU_APPLE 1
#define MENU_FILE  2
#define MENU_EDIT  3
#define ITEM_OPEN  256
#define ITEM_CLOSE 257
#define ITEM_QUIT  258

static Word userID;
static WindowPtr docWin;
static gx_wdoc *doc;
static gx_layout lay;
static Boolean done;

/* Core -> Toolbox: advance of one character in eighth-points, using the current QuickDraw font. [verify] */
static gx_u16 measure(void *ctx, gx_u8 font, gx_u16 size8, gx_u8 face, gx_u8 ch) {
  (void)ctx; (void)font; (void)size8; (void)face;
  return (gx_u16)(CharWidth(ch) * 8);
}

static void loadFile(const char *path) {
  FILE *f = fopen(path, "rb");
  long n; unsigned char *buf; gx_wdoc *d = NULL;
  if (!f) return;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  if (n <= 0 || n > 0x100000L) { fclose(f); return; }        /* 1 MB cap in this sketch */
  buf = (unsigned char *)malloc((size_t)n);
  if (buf && fread(buf, 1, (size_t)n, f) == (size_t)n && gx_wdoc_load(buf, (gx_u32)n, &d) == GX_OK) {
    if (doc) { gx_layout_free(&lay); gx_wdoc_free(doc); }
    doc = d; memset(&lay, 0, sizeof lay);
    gx_layout_doc(doc, measure, NULL, &lay);
    InvalRect(&((GrafPortPtr)docWin)->portRect);            /* [verify] field name */
  }
  free(buf); fclose(f);
}

/* Draw the laid-out body story, one line at a time. Page-less view: lines are stacked top to bottom. */
static void drawDoc(void) {
  gx_u32 i; Word y = 20;
  if (!doc) return;
  for (i = 0; i < lay.nlines; i++) {
    const gx_line *l = &lay.lines[i];
    char tmp[256]; gx_u32 n = l->len < 255 ? l->len : 255, k;
    for (k = 0; k < n; k++) { gx_u8 c = doc->body->text[l->start + k]; tmp[k] = (c < 32 || c == 0x0D) ? ' ' : (char)c; }
    tmp[n] = 0;
    MoveTo(8, y); DrawCString(tmp);                         /* [verify] DrawCString is in QD II */
    y += 12;
  }
}

static void doMenu(Long result) {
  Word item = (Word)(result & 0xFFFF);
  switch (item) {
    case ITEM_OPEN: {
      SFReplyRec2 reply;                                    /* [verify] type name and fields */
      SFGetFile2(20, 40, refIsPointer, "\pOpen GSX file:", NULL, NULL, &reply);
      if (reply.good) loadFile((char *)reply.pathRef + 1);  /* [verify] GS/OS path string handling */
      break;
    }
    case ITEM_CLOSE: if (docWin) { CloseWindow(docWin); docWin = NULL; } break;
    case ITEM_QUIT: done = TRUE; break;
  }
  HiliteMenu(FALSE, (Word)(result >> 16));
}

static void eventLoop(void) {
  EventRecord ev;
  while (!done) {
    if (TaskMaster(everyEvent, (WmTaskRecPtr)&ev)) {        /* [verify] TaskMaster record layout */
      switch (ev.what) {
        case wInMenuBar: doMenu(ev.wmTaskData); break;
        case updateEvt: BeginUpdate(docWin); drawDoc(); EndUpdate(docWin); break;
        default: break;
      }
    }
  }
}

int main(void) {
  /* Tool startup order and parameters: [verify]. ORCA/C's startup code may already start some tools. */
  userID = MMStartUp();
  /* ... MTStartUp, QDStartUp, EMStartUp, WindStartUp, MenuStartUp, CtlStartUp, FMStartUp, SFStartUp ... */
  /* ... build menus with NewMenu/InsertMenu/FixAppleMenu/FixMenuBar/DrawMenuBar, create the window
         with NewWindow(&params) using a 640-mode wide window, ShowWindow ... */
  eventLoop();
  if (doc) { gx_layout_free(&lay); gx_wdoc_free(doc); }
  /* ... shut tools down in reverse order, MMShutDown(userID) ... */
  return 0;
}
