/* The button panel under the menu bar and the Control-click pop-up menu, shared by Write, Grids and Slides.
 * A button or a menu line is only a menu item id: the program hands it to its own menu handler, so it does exactly
 * what the menu does, undo included.
 *
 * The panel is a window of its own behind the document window. fQContent lets it take clicks without coming to
 * the front. The document window is moved down to make room, so nothing inside it has to know about the panel. */
#define PANEL_ITEM 710                  /* View > Button Panel */
#define PANEL_TOP 13                    /* the line under the menu bar */
#define PANEL_H 14
#define PN_MAX 24

enum { PI_NONE, PI_LEFT, PI_CENTER, PI_RIGHT, PI_JUST, PI_DECMORE, PI_DECLESS, PI_SORT, PI_MERGE, PI_TABLE, PI_SHEET, PI_SLIDE,
       PI_RECT, PI_ELLIPSE, PI_LINE, PI_FILL, PI_LINESTYLE };
#define PN_DROP  1      /* shows a current value and opens a list; id is the drop-down's number, w its width */
#define PN_RIGHT 2      /* this and every later button sit at the far right */

/* 16 x 9, one string a row */
static const char *const pn_art[16][9] = {
  { "", "############", "", "########", "", "############", "", "########", "" },
  { "", "############", "", "  ########", "", "############", "", "  ########", "" },
  { "", "############", "", "    ########", "", "############", "", "    ########", "" },
  { "", "############", "", "############", "", "############", "", "############", "" },
  { "    #", "   ##", "  ############", "   ##", "    #", "", "      ###  ###", "      # #  # #", "  ##  ###  ###" },
  { "           #", "           ##", "  ############", "           ##", "           #", "", "       ###", "       # #", "   ##  ###" },
  { "  ##        #", " #  #       #", " ####       #", " #  #       #", "            #", " ####     #####", "   #       ###", "  #         #", " ####" },
  { "################", "#      ##      #", "#  #   ##   #  #", "#   #  ##  #   #", "# #### ## #### #", "#   #  ##  #   #", "#  #   ##   #  #", "#      ##      #", "################" },
  { "################", "#    #    #    #", "################", "#    #    #    #", "################", "#    #    #    #", "################", "", "" },
  { "######", "#    #", "################", "#              #", "#      ##      #", "#    ######    #", "#      ##      #", "#              #", "################" },
  { "################", "#              #", "#      ##      #", "#      ##      #", "#    ######    #", "#      ##      #", "#      ##      #", "#              #", "################" },
  { "", "##############", "#            #", "#            #", "#            #", "#            #", "#            #", "##############", "" },
  { "", "    ######", "  ##      ##", " #          #", " #          #", " #          #", "  ##      ##", "    ######", "" },
  { "            ##", "          ##", "         #", "       ##", "     ##", "    #", "  ##", "##", "" },
  { "", "############", "############", "############", "############", "############", "############", "############", "" },
  { "", "##############", "##############", "##############", "", "", "##############", "", "" }
};

typedef struct { const char *label; int id; int gap; int icon; int flags; int w; } pn_item;    /* gap: space, or a rule, before this one */

static GrafPortPtr pn_win = NULL, pn_popwin = NULL;
static int pn_on = 1;
static const pn_item *pn_btn, *pn_list;
static int pn_nbtn, pn_nlist, pn_wide;
static int pn_left[PN_MAX], pn_right[PN_MAX];
static WmTaskRec pn_task;

/* what the program tells the panel: is this button on, what a drop-down shows, and what it lists */
static int (*pn_pressed)(int id) = NULL;
static const char *(*pn_value)(int drop) = NULL;
static int (*pn_fill)(int drop, pn_item *out) = NULL;
static int pn_was[PN_MAX];              /* was the button drawn pressed */
static char pn_shown[PN_MAX][24];       /* and what a drop-down was showing */
static int pn_dirty = 1;

static int pn_top(int plain) { return pn_on ? plain + PANEL_H : plain; }     /* where the document's content starts */

static int pn_width(const pn_item *it) {
  if (it->flags & PN_DROP) return it->w;
  if (it->icon) return 22;
  return CStringWidth((Pointer)it->label) + (it->label[1] ? 8 : 14);
}

static int pn_changed(int i) {
  const pn_item *it = &pn_btn[i];
  if (it->flags & PN_DROP) return pn_value && strncmp(pn_value(it->id), pn_shown[i], sizeof pn_shown[i] - 1) != 0;
  return (pn_pressed ? pn_pressed(it->id) : 0) != pn_was[i];
}

/* Copied as one image: drawn a line at a time, the icons added half a second to opening a program. */
static void pn_art_at(int which, int x, int y) {
  static unsigned char bits[9][8];           /* 640 mode: two bits a pixel, 11 white, 00 black; rows of 8 bytes */
  static LocInfo img;
  Rect r; int row, col;
  memset(bits, 0xFF, sizeof bits);
  for (row = 0; row < 9; row++) {
    const char *t = pn_art[which - 1][row];
    for (col = 0; t[col]; col++) if (t[col] == '#') bits[row][col >> 2] &= (unsigned char)~(0xC0 >> ((col & 3) << 1));
  }
  img.portSCB = 0x80; img.ptrToPixImage = (Pointer)bits; img.width = 8;
  SetRect(&img.boundsRect, 0, 0, 32, 9);
  SetRect(&r, 0, 0, 16, 9);
  PPToPort(&img, &r, x, y, modeCopy);
}

static void pn_one(int i) {
  const pn_item *it = &pn_btn[i]; Rect r; int x = pn_left[i];
  SetRect(&r, x, 1, pn_right[i], 12); EraseRect(&r); FrameRect(&r);
  pn_was[i] = !(it->flags & PN_DROP) && pn_pressed ? pn_pressed(it->id) : 0;
  if (it->flags & PN_DROP) {
    static char t[24]; int room = it->w - 18, k;
    strncpy(t, pn_value ? pn_value(it->id) : "", sizeof t - 1); t[sizeof t - 1] = 0;
    strcpy(pn_shown[i], t);
    for (k = strlen(t); k && CStringWidth((Pointer)t) > room; ) t[--k] = 0;
    MoveTo(x + 4, 10); DrawCString(t);
    for (k = 0; k < 4; k++) { MoveTo(pn_right[i] - 11 + k, 5 + k); LineTo(pn_right[i] - 5 - k, 5 + k); }
  }
  else if (it->icon) pn_art_at(it->icon, x + 3, 2);
  else {
    const char *t = it->label;
    if (!t[1]) SetTextFace(t[0] == 'B' ? 1 : t[0] == 'I' ? 2 : 0);    /* B I U look like what they do */
    MoveTo(x + (t[1] ? 4 : 7), 10); DrawCString((char *)t);
    if (t[0] == 'U' && !t[1]) { MoveTo(x + 7, 11); LineTo(x + 6 + CStringWidth((Pointer)t), 11); }
    SetTextFace(0);
  }
  if (!(it->flags & PN_DROP) && pn_was[i]) { SetRect(&r, x + 1, 2, pn_right[i] - 1, 11); InvertRect(&r); }
}

static void pn_draw(void) {
  int i, k, x = 4; Rect r;
  SetRect(&r, 0, 0, 640, PANEL_H); EraseRect(&r);
  for (i = 0; i < pn_nbtn; i++) {
    x += pn_btn[i].gap ? 8 : 2;
    if (pn_btn[i].flags & PN_RIGHT) {
      int need = 0;
      for (k = i; k < pn_nbtn; k++) need += pn_width(&pn_btn[k]) + (k == i ? 0 : pn_btn[k].gap ? 8 : 2);
      if (636 - need > x) x = 636 - need;
    }
    pn_left[i] = x; x += pn_width(&pn_btn[i]); pn_right[i] = x;
    pn_one(i);
  }
}

/* redraw only the buttons whose state changed; the caller's port is left as it was */
static void pn_sync(void) {
  GrafPortPtr was; int i, drawing = 0;
  if (!pn_win) return;
  was = GetPort();
  for (i = 0; i < pn_nbtn; i++) {
    if (!pn_changed(i)) continue;
    if (!drawing) { StartDrawing(pn_win); drawing = 1; }
    pn_one(i);
  }
  if (drawing) SetPort(was);
}

/* Call once a pass of the event loop. The panel catches up a quarter second after the last event, when the
 * program has finished its own drawing, so typing and cursor movement are not slowed. */
static void pn_idle(int event) {
  static LongWord last = 0;
  if (event) { pn_dirty = 1; last = TickCount(); }
  else if (pn_dirty && TickCount() - last >= 15) { pn_sync(); pn_dirty = 0; }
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

static void pn_init(const pn_item *b, int n, int (*pressed)(int), const char *(*value)(int), int (*fill)(int, pn_item *)) {
  pn_btn = b; pn_nbtn = n; pn_pressed = pressed; pn_value = value; pn_fill = fill;
  CheckMItem(1, PANEL_ITEM); pn_open(NULL);
}

/* A click in the panel, held until the button is let go over it (a drop-down opens at once). Returns the menu item, or 0. */
static int pn_popup(GrafPortPtr doc, const pn_item *list, int n, Point at);

static int pn_click(Point where, GrafPortPtr doc) {
  int i; Rect r; Point q; int in, was = 0;
  StartDrawing(pn_win);
  GlobalToLocal(&where);
  for (i = 0; i < pn_nbtn; i++) if (where.h >= pn_left[i] && where.h < pn_right[i]) break;
  if (i == pn_nbtn) return 0;
  if (pn_btn[i].flags & PN_DROP) {
    static pn_item list[PN_MAX]; int n; Point at;
    if (!doc || !pn_fill) { SysBeep(); return 0; }
    memset(list, 0, sizeof list);
    n = pn_fill(pn_btn[i].id, list);
    at.h = pn_left[i]; at.v = PANEL_TOP + PANEL_H - 1;
    return n ? pn_popup(doc, list, n, at) : 0;
  }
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
