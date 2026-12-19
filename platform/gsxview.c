/* GSX View: the smallest GSX front end. Opens a GSX Word file with the portable core and draws its text in a
 * desktop window. Written against the ORCA/C 2.3 Toolbox headers; the API shape (startdesk, menu strings,
 * TaskMaster, ParamList, SetContentDraw) comes from those headers and the documented samples.
 *
 * STATUS: written, not yet compiled. Every Toolbox call is unverified until it builds and runs.
 * Not part of `make check` (the host has no Toolbox).
 *
 * v0 limits: opens one fixed sample path, plain text only (non-ASCII shown as '?'), no scrolling, no editing.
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

#include "gsx_doc.h"

#define apple_About 257       /* menu item ids; 255, 256 and 250-254 are the pre-assigned Apple ids */
#define file_Close  255
#define file_Quit   256
#define file_Open   258

#define SAMPLE_PATH ":GSX.OFFICE:SAMPLES:WELCOME"
#define MAX_FILE    60000L    /* v0 reads the whole file into one buffer */
#define LINE_H      10

static int done;                       /* set when the program should stop */
static WmTaskRec lastEvent;            /* last event from TaskMaster */
static GrafPortPtr docWindow = NULL;
static char *docText = NULL;           /* NUL-terminated text of the open document, or a message */
static unsigned docTextIsMessage = 0;
static char winTitle[] = "\pGSX View";

/* ---- document ------------------------------------------------------------------------------ */

static void SetDocText(const char *s, unsigned isMessage) {
  if (docText) free(docText);
  docText = (char *)malloc(strlen(s) + 1);
  if (docText) strcpy(docText, s);
  docTextIsMessage = isMessage;
}

static void LoadDocument(const char *path) {
  FILE *f; unsigned char *buf; size_t n; gx_wdoc *doc = NULL; gx_wbuf text; int rc;
  f = fopen(path, "rb");
  if (!f) { SetDocText("Could not open the sample file.", 1); return; }
  buf = (unsigned char *)malloc((size_t)MAX_FILE);
  if (!buf) { fclose(f); SetDocText("Out of memory.", 1); return; }
  n = fread(buf, 1, (size_t)MAX_FILE, f);
  fclose(f);
  rc = gx_wdoc_load(buf, (gx_u32)n, &doc);
  free(buf);
  if (rc != 0 || !doc) { SetDocText("This is not a GSX Word file.", 1); return; }
  gx_wb_init(&text);
  gx_wdoc_to_text(doc, &text);
  gx_wb_u8(&text, 0);                  /* NUL terminate */
  if (text.err) SetDocText("Out of memory.", 1); else SetDocText((const char *)text.p, 0);
  gx_wb_free(&text);
  gx_wdoc_free(doc);
}

/* ---- drawing ------------------------------------------------------------------------------- */

static void DrawContents(void) {
  Rect r; const char *p; char line[96]; int y = LINE_H + 2, n;
  GetPortRect(&r);
  EraseRect(&r);
  if (!docText) return;
  for (p = docText; *p && y < r.v2 - r.v1; ) {
    n = 0;
    while (*p && *p != '\n' && *p != '\r') {
      unsigned char c = (unsigned char)*p++;
      if (c == '\t') { do { if (n < 95) line[n++] = ' '; } while (n < 95 && (n & 15)); }   /* tab: next 16-column stop */
      else if (n < 95) line[n++] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    line[n] = 0;
    if (*p == '\r' && p[1] == '\n') p++;
    if (*p) p++;
    MoveTo(4, y);
    DrawCString(line);
    y += LINE_H;
  }
}

static void OpenDocWindow(void) {
  static ParamList wp;
  if (docWindow) return;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;                 /* size of the window parameter list */
  wp.wFrameBits  = 0x80E4;             /* title, go-away, move: value taken from a documented sample */
  wp.wTitle      = (Pointer)winTitle;
  wp.wDataH = wp.wMaxH = 160;
  wp.wDataW = wp.wMaxW = 600;
  wp.wPosition.v1 = 25; wp.wPosition.h1 = 10; wp.wPosition.v2 = 188; wp.wPosition.h2 = 630;
  wp.wPlane = (GrafPortPtr)topMost;
  docWindow = NewWindow(&wp);
  if (docWindow) SetContentDraw((VoidProcPtr)DrawContents, docWindow);
}

static void CloseDocWindow(void) {
  if (docWindow) { CloseWindow(docWindow); docWindow = NULL; }
}

/* ---- menus --------------------------------------------------------------------------------- */

static void InitMenus(void) {
  InsertMenu(NewMenu(">> Edit \\N3\r"
                     "--Undo\\N250V*Zz\r"
                     "--Cut\\N251*Xx\r"
                     "--Copy\\N252*Cc\r"
                     "--Paste\\N253*Vv\r"
                     "--Clear\\N254\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>  File \\N2\r"
                     "--Open Sample\\N258*Oo\r"
                     "--Close\\N255V\r"
                     "--Quit\\N256*Qq\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>@\\XN1\r"
                     "--About GSX View\\N257V\r"
                     ".\r"), 0);
  FixAppleMenu(1);
  FixMenuBar();
  DrawMenuBar();
}

static void HandleMenu(int item) {
  switch (item) {
    case file_Open:  LoadDocument(SAMPLE_PATH); OpenDocWindow(); if (docWindow) { StartDrawing(docWindow); DrawContents(); } break;
    case file_Close: CloseDocWindow(); break;
    case file_Quit:  done = 1; break;
    case apple_About:
      SetDocText("GSX View 0.1 - part of the GSX Office Suite (MIT).", 1);
      OpenDocWindow();
      if (docWindow) { StartDrawing(docWindow); DrawContents(); }
      break;
    default: break;
  }
  HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
}

/* ---- main ---------------------------------------------------------------------------------- */

int main(void) {
  int event;
  startdesk(640);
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
      case wInGoAway:   CloseDocWindow(); break;
      default: break;
    }
  } while (!done);
  CloseDocWindow();
  if (docText) free(docText);
  enddesk();
  return 0;
}
