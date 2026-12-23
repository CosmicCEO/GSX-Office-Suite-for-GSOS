/* GSX Office: the start screen of the GSX Office Suite. One window lists the apps; click a row (or press its
 * letter) to run it. An app is started with the GS/OS Quit call (QuitGS with a pathname), so it replaces this
 * program the way the Finder starts a document application; no OS change, no extra tool set.
 *
 * Apps are looked up next to this program ("1/" is the application directory), then in the current directory.
 * An app whose row has ready = 0 is drawn plain and only beeps (none at present).
 *
 * v0.1. Written against the ORCA/C 2.3 Toolbox headers, same program shape as gsxgrid.c. */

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
#include <gsos.h>

#define apple_About  257
#define file_Quit    256

#define NAPPS   3
#define ROW_H   34
#define ROW_Y0  26
#define ROW_X0  12
#define ROW_X1  428

typedef struct { const char *label, *desc, *exe; char key; int ready; } AppRow;

static const AppRow apps[NAPPS] = {
  { "GSX-Write",  "Documents: open, edit, style, tables, save",      "gsxwrite",   'w', 1 },
  { "GSX-Grids",  "Spreadsheets: formulas, number formats, save",    "gsxgrids",   'g', 1 },
  { "GSX-Slides", "Presentations: slide list, show with transitions", "gsxslides", 's', 1 },
};

static int done;
static WmTaskRec lastEvent;
static GrafPortPtr win = NULL;
static char winTitle[] = "\pGSX Office";
static const char *message = NULL;

/* ---- drawing -------------------------------------------------------------------------------- */

static void DrawContents(void) {
  Rect r; int i;
  MoveTo(ROW_X0, 14);
  DrawText((Pointer)"Choose an application:", 22);
  for (i = 0; i < NAPPS; i++) {
    int y = ROW_Y0 + i * ROW_H;
    SetRect(&r, ROW_X0, y, ROW_X1, y + ROW_H - 4);
    EraseRect(&r);
    FrameRect(&r);
    MoveTo(r.h1 + 8, r.v1 + 13);
    SetTextFace(apps[i].ready ? 1 : 0);              /* bold when it can be started */
    DrawText((Pointer)apps[i].label, (int)strlen(apps[i].label));
    SetTextFace(0);
    MoveTo(r.h1 + 8, r.v1 + 25);
    DrawText((Pointer)apps[i].desc, (int)strlen(apps[i].desc));
  }
  if (message) {
    MoveTo(ROW_X0, ROW_Y0 + NAPPS * ROW_H + 8);
    DrawText((Pointer)message, (int)strlen(message));
  }
}

static void Redraw(void) {
  Rect r;
  if (!win) return;
  StartDrawing(win);
  SetRect(&r, 0, 0, 440, 160);
  EraseRect(&r);
  DrawContents();
}

static void OpenWin(void) {
  static ParamList wp;
  if (win) return;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0xC0E4;             /* title, close, movable; no scroll bars */
  wp.wTitle      = (Pointer)winTitle;
  wp.wDataH = 150; wp.wDataW = 440;
  wp.wMaxH = 150;  wp.wMaxW = 440;
  wp.wPosition.v1 = 30; wp.wPosition.h1 = 90; wp.wPosition.v2 = 188; wp.wPosition.h2 = 540;
  wp.wPlane = (GrafPortPtr)topMost;
  win = NewWindow(&wp);
  if (win) {
    SetContentDraw((VoidProcPtr)DrawContents, win);
    Redraw();
  }
}

/* ---- starting an app ---------------------------------------------------------------------- */

static void Boot(void) {
  startdesk(640);
  SetSysBar(NewMenuBar(NULL)); SetMenuBar(NULL);   /* fresh bar: a QuitGS launch can leave the last app's menus */
  InsertMenu(NewMenu(">>  File \\N2\r"
                     "--Quit\\N256*Qq\r"
                     ".\r"), 0);
  InsertMenu(NewMenu(">>@\\XN1\r"
                     "--About GSX Office\\N257V\r"
                     ".\r"), 0);
  FixAppleMenu(1);
  FixMenuBar();
  DrawMenuBar();
  lastEvent.wmTaskMask = 0x1FFFL;
  ShowCursor();
  win = NULL;
  OpenWin();
}

static int Exists(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  fclose(f);
  return 1;
}

/* Quit to another program. Returns only when GS/OS refuses (the desktop is back up then). */
static void QuitTo(const char *path) {
  static GSString255 gs;
  QuitRecGS q;
  size_t n = strlen(path);
  if (n > 250) return;
  gs.length = (Word)n;
  memcpy(gs.text, path, n);
  q.pCount = 2;
  q.pathname = &gs;
  q.flags = 0x8000;                    /* restartable: this program comes back when the app quits */
  QuitGS(&q);
}

static void Launch(int i) {
  static char path[40];
  if (i < 0 || i >= NAPPS) return;
  if (!apps[i].ready) { SysBeep(); message = "That app is not available yet."; Redraw(); return; }
  strcpy(path, "1/"); strcat(path, apps[i].exe);
  if (!Exists(path)) { strcpy(path, apps[i].exe); }
  if (!Exists(path)) {
    SysBeep();
    message = "Could not find that app next to GSX Office.";
    Redraw();
    return;
  }
  CloseWindow(win); win = NULL;
  enddesk();
  QuitTo(path);
  Boot();                              /* only reached when the quit failed */
  message = "GS/OS could not start that app.";
  Redraw();
}

static void ClickInContent(void) {
  Point p = lastEvent.where;
  int i;
  if (!win) return;
  StartDrawing(win);
  GlobalToLocal(&p);
  if (p.h < ROW_X0 || p.h >= ROW_X1 || p.v < ROW_Y0) return;
  i = (p.v - ROW_Y0) / ROW_H;
  Launch(i);
}

static void TypeKey(int ch) {
  int i;
  if (ch >= 'A' && ch <= 'Z') ch += 32;
  if (ch >= '1' && ch <= '0' + NAPPS) { Launch(ch - '1'); return; }
  for (i = 0; i < NAPPS; i++) if (apps[i].key == ch) { Launch(i); return; }
}

static void HandleMenu(int item) {
  switch (item) {
    case file_Quit: done = 1; break;
    case apple_About:
      message = "GSX Office 0.7.4 - Word, Grid and Slides for GS/OS (MIT).";
      Redraw();
      break;
    default: break;
  }
  HiliteMenu(0, (int)(lastEvent.wmTaskData >> 16));
}

int main(void) {
  int event;
  Boot();
  done = 0;
  do {
    event = TaskMaster(0x076E, &lastEvent);
    switch (event) {
      case wInSpecial:
      case wInMenuBar:  HandleMenu((int)lastEvent.wmTaskData); break;
      case wInGoAway:   done = 1; break;
      case wInContent:  ClickInContent(); break;
      case keyDownEvt:
      case autoKeyEvt:  TypeKey((int)(lastEvent.message & 0xFF)); break;
      default: break;
    }
  } while (!done);
  if (win) CloseWindow(win);
  enddesk();
  return 0;
}
