/* The button panel under the menu bar and the Control-click pop-up menu, shared by Write, Grids and Slides.
 * A button or a menu line is only a menu item id: the program hands it to its own menu handler, so it does exactly
 * what the menu does, undo included.
 *
 * The panel is a window of its own behind the document window. fQContent lets it take clicks without coming to
 * the front. The document window is moved down to make room, so nothing inside it has to know about the panel. */
#define PANEL_ITEM 710                  /* View > Button Panel */
#define PANEL_TOP 13                    /* the line under the menu bar */
#define PANEL_H 14
#define PN_MAX 16

typedef struct { const char *label; int id; int gap; } pn_item;    /* gap: space, or a rule, before this one */

static GrafPortPtr pn_win = NULL, pn_popwin = NULL;
static int pn_on = 1;
static const pn_item *pn_btn, *pn_list;
static int pn_nbtn, pn_nlist, pn_wide;
static int pn_left[PN_MAX], pn_right[PN_MAX];
static WmTaskRec pn_task;

static int pn_top(int plain) { return pn_on ? plain + PANEL_H : plain; }     /* where the document's content starts */

static void pn_draw(void) {
  int i, x = 4; Rect r;
  SetRect(&r, 0, 0, 640, PANEL_H); EraseRect(&r);
  for (i = 0; i < pn_nbtn; i++) {
    const char *t = pn_btn[i].label; int w;
    x += pn_btn[i].gap ? 8 : 2;
    if (!t[1]) SetTextFace(t[0] == 'B' ? 1 : t[0] == 'I' ? 2 : 0);    /* B I U look like what they do */
    w = CStringWidth((Pointer)t);
    pn_left[i] = x; x += w + (t[1] ? 8 : 14); pn_right[i] = x;
    SetRect(&r, pn_left[i], 1, pn_right[i], 12); FrameRect(&r);
    MoveTo(pn_left[i] + (t[1] ? 4 : 7), 10); DrawCString((char *)t);
    if (t[0] == 'U' && !t[1]) { MoveTo(pn_left[i] + 7, 11); LineTo(pn_left[i] + 6 + w, 11); }
    SetTextFace(0);
  }
}

static void pn_open(GrafPortPtr behind) {          /* NULL: in front of whatever is there */
  static ParamList wp;
  if (!pn_on || pn_win) return;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0x0060;              /* visible, content clicks without selecting */
  wp.wMaxH = 200; wp.wMaxW = 640;
  wp.wPosition.v1 = PANEL_TOP; wp.wPosition.h1 = 0; wp.wPosition.v2 = PANEL_TOP + PANEL_H - 1; wp.wPosition.h2 = 640;
  wp.wPlane = behind ? behind : (GrafPortPtr)topMost;
  pn_win = NewWindow(&wp);
  if (pn_win) { SetContentDraw((VoidProcPtr)pn_draw, pn_win); StartDrawing(pn_win); pn_draw(); }
}

static void pn_init(const pn_item *b, int n) { pn_btn = b; pn_nbtn = n; CheckMItem(1, PANEL_ITEM); pn_open(NULL); }

/* A click in the panel, held until the button is let go over it. Returns the menu item, or 0. */
static int pn_click(Point where) {
  int i; Rect r; Point q; int in, was = 0;
  StartDrawing(pn_win);
  GlobalToLocal(&where);
  for (i = 0; i < pn_nbtn; i++) if (where.h >= pn_left[i] && where.h < pn_right[i]) break;
  if (i == pn_nbtn) return 0;
  SetRect(&r, pn_left[i] + 1, 2, pn_right[i] - 1, 11);
  do {
    GetMouse(&q);
    in = q.h >= pn_left[i] && q.h < pn_right[i] && q.v >= 0 && q.v < PANEL_H;
    if (in != was) { InvertRect(&r); was = in; }
  } while (StillDown(0));
  if (was) InvertRect(&r);
  return was ? pn_btn[i].id : 0;
}

/* View > Button Panel: show or hide it, and move the document window out of its way or back. */
static void pn_toggle(GrafPortPtr doc, int plain) {
  Rect r; Point p; int v, bottom, w;
  pn_on = !pn_on;
  CheckMItem(pn_on, PANEL_ITEM);
  if (!pn_on && pn_win) { CloseWindow(pn_win); pn_win = NULL; }
  if (doc) {
    StartDrawing(doc); SetOrigin(0, 0);       /* the Window Manager wants the port at its own origin */
    GetPortRect(&r);
    p.h = 0; p.v = 0; LocalToGlobal(&p);
    w = r.h2 - r.h1; bottom = p.v + (r.v2 - r.v1);
    v = pn_on ? p.v + PANEL_H : p.v - PANEL_H;
    if (v < pn_top(plain)) v = pn_top(plain);
    if (bottom - v < 60) bottom = v + 60;
    MoveWindow(p.h, v, doc);
    SizeWindow((Word)w, (Word)(bottom - v), doc);
    { Rect z = *GetZoomRect(doc);             /* zooming must not cover the panel */
      z.v1 = pn_top(plain); SetZoomRect(&z, doc); }
  }
  pn_open(doc);
}

/* ---- the Control-click menu ---------------------------------------------------------------- */

#define PN_ROW 11

static void pn_popdraw(void) {
  int i, y = 2; Rect r;
  SetRect(&r, 0, 0, pn_wide, 200); EraseRect(&r);
  GetPortRect(&r); FrameRect(&r);
  for (i = 0; i < pn_nlist; i++) {
    if (pn_list[i].gap) { MoveTo(1, y + 1); LineTo(pn_wide - 2, y + 1); y += 3; }
    pn_left[i] = y;                         /* the panel's own positions are rebuilt by its next draw */
    MoveTo(10, y + 9); DrawCString((char *)pn_list[i].label);
    y += PN_ROW;
  }
}

/* Show the menu at `at` (global) and wait for a choice. A click outside it or Esc gives 0. */
static int pn_popup(GrafPortPtr doc, const pn_item *list, int n, Point at) {
  static ParamList wp; static EventRecord ev;
  int i, h = 4, hit = -1, result = -1, keep[PN_MAX]; Point q; Rect r;
  pn_list = list; pn_nlist = n; pn_wide = 0;
  StartDrawing(doc); SetOrigin(0, 0);   /* or the Window Manager repaints the wrong part of a scrolled document */
  memcpy(keep, pn_left, sizeof keep);
  for (i = 0; i < n; i++) {
    h += PN_ROW + (list[i].gap ? 3 : 0);
    if ((int)strlen(list[i].label) * 8 + 24 > pn_wide) pn_wide = (int)strlen(list[i].label) * 8 + 24;
  }
  if (at.h + pn_wide > 636) at.h = 636 - pn_wide;
  if (at.v + h > 198) at.v = 198 - h;
  if (at.v < PANEL_TOP + 1) at.v = PANEL_TOP + 1;
  memset(&wp, 0, sizeof wp);
  wp.paramLength = 78;
  wp.wFrameBits  = 0x0060;
  wp.wMaxH = 200; wp.wMaxW = 640;
  wp.wPosition.v1 = at.v; wp.wPosition.h1 = at.h; wp.wPosition.v2 = at.v + h; wp.wPosition.h2 = at.h + pn_wide;
  wp.wPlane = (GrafPortPtr)topMost;
  pn_popwin = NewWindow(&wp);
  if (!pn_popwin) { SysBeep(); return 0; }
  SetContentDraw((VoidProcPtr)pn_popdraw, pn_popwin);
  StartDrawing(pn_popwin); pn_popdraw();
  while (result < 0) {
    int got = GetNextEvent(0x002A, &ev);               /* mouse down, key down, auto key */
    int over = -1;
    GetMouse(&q);
    if (q.h > 0 && q.h < pn_wide - 1) for (i = 0; i < n; i++) if (q.v >= pn_left[i] && q.v < pn_left[i] + PN_ROW) over = i;
    if (over != hit) {
      if (hit >= 0) { SetRect(&r, 2, pn_left[hit], pn_wide - 2, pn_left[hit] + PN_ROW); InvertRect(&r); }
      if (over >= 0) { SetRect(&r, 2, pn_left[over], pn_wide - 2, pn_left[over] + PN_ROW); InvertRect(&r); }
      hit = over;
    }
    if (!got) continue;
    if (ev.what == mouseDownEvt) result = over >= 0 ? list[over].id : 0;
    else if ((ev.message & 0xFF) == 0x1B) result = 0;
  }
  CloseWindow(pn_popwin); pn_popwin = NULL;
  pn_task.wmTaskMask = 0x1FFFL;
  TaskMaster(0x0040, &pn_task);                        /* repaint what the menu covered before anything draws */
  memcpy(pn_left, keep, sizeof keep);
  return result;
}
