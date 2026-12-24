/* Text drawing shared by GSX-Write and GSX-Slides: font families, a character width cache, the 16 colours and one
 * run of styled text. The program that includes this defines Common() (the open document's shared parts, or NULL)
 * and FacePt() (the point size to draw a size-in-eighth-points at). */
static const gx_common *Common(void);
static int FacePt(gx_u16 size8, gx_u8 face);

/* Fonts are stored by name in the document; map the names this system ships to Font Manager family numbers.
 * 0 means the system font (Shaston), which is also used for names we do not know. */
static const char *famName[6] = { "Shaston", "Geneva", "Helvetica", "Times", "Courier", "Venice" };
static const Word famNum[6] = { 0, geneva, helvetica, times, courier, venice };

static Word FamOf(gx_u8 font) {
  int i; const gx_common *cm = Common();
  const char *n;
  if (!cm || font >= cm->nfonts) return 0;
  n = cm->fonts[font].name;                     /* runs per character: one index, at most one strcmp */
  switch (n[0]) { case 'G': i = 1; break; case 'H': i = 2; break; case 'T': i = 3; break; case 'C': i = 4; break; case 'V': i = 5; break; default: return 0; }
  return strcmp(n, famName[i]) ? 0 : famNum[i];
}

/* The QuickDraw font is per window, so forget what is selected whenever drawing starts in a window. */
static long curFont = -1;
static void UseFont(Word fam, int pt) {
  long key = fam ? ((long)fam << 8) | pt : 0;
  if (key == curFont) return;
  curFont = key;
  if (!fam) SetFont(GetSysFont());
  else { FontID id; id.fidRec.famNum = fam; id.fidRec.fontStyle = 0; id.fidRec.fontSize = (Byte)pt; InstallFont(id, 0); }
}

/* Character widths in pixels, cached per font, size and face: a Toolbox call per character is far too slow on a IIgs. */
#define WSLOTS 8
static unsigned char wcache[WSLOTS][256];  /* 255 = not measured yet */
static Word wfam[WSLOTS]; static int wpt[WSLOTS], wkey[WSLOTS];  /* wkey is face + 1, 0 = empty slot (clearing it empties the cache); no long math per character */
static int wlast = 0, wnext = 0, wgen = 0;   /* wgen changes whenever a slot is refilled */

static int PxWidth(gx_u8 font, gx_u16 size8, gx_u8 face, unsigned char ch) {
  Word fam = FamOf(font); int pt = FacePt(size8, face), f = (face & 31) + 1, key = fam ? pt : 0, i; unsigned char *w;
  if (wkey[wlast] != f || wfam[wlast] != fam || wpt[wlast] != key) {
    for (i = 0; i < WSLOTS && (wkey[i] != f || wfam[i] != fam || wpt[i] != key); i++) ;
    if (i == WSLOTS) { i = wnext; wnext = (wnext + 1) % WSLOTS; wkey[i] = f; wfam[i] = fam; wpt[i] = key; memset(wcache[i], 255, 256); wgen++; }
    wlast = i;
  }
  w = &wcache[wlast][ch];
  if (*w == 255) { int v; UseFont(fam, pt); SetTextFace(face); v = CharWidth(ch); SetTextFace(0); *w = (unsigned char)(v > 254 ? 254 : v); }
  return *w;
}

/* Draw bytes of a story from start for len, switching text face where the character attributes change.
 * The pen must already be at the baseline start. Control bytes (markers, line ends) are skipped. */
/* Draw one run; the underline is drawn by hand because the face bit did not show on the device. */
#include "gsxcolor.h"
static int QDColor(gx_u8 idx, int none) { return QDColorIn(Common(), idx, none); }

/* one run of the same look; the pen stays on the baseline. QuickDraw text colours keep only two bits in 640 mode,
 * so text is drawn black on white and then painted: OR turns the black pixels into the text colour, and BIC with the
 * opposite pattern turns the white ones into the highlight. */
static void DrawRun(const char *buf, int n, gx_u8 face, int fg, int bg) {
  Point a, b; int dy = (face & GF_SUPER) ? -4 : (face & GF_SUB) ? 2 : 0;
  SetTextFace(face & 27);                              /* the QuickDraw bits except underline */
  Move(0, dy);
  GetPen(&a);
  DrawText((Pointer)buf, n);
  GetPen(&b);
  if (face & (GF_UNDERLINE | GF_STRIKE)) {
    if (face & GF_UNDERLINE) { MoveTo(a.h, a.v + 1); LineTo(b.h - 1, a.v + 1); }
    if (face & GF_STRIKE) { MoveTo(a.h, a.v - 3); LineTo(b.h - 1, a.v - 3); }
  }
  if (fg != 0 || bg != 15) {
    static FontInfoRecord fi; Rect r;
    GetFontInfo(&fi);
    SetRect(&r, a.h, a.v - fi.ascent, b.h, a.v + fi.descent);
    if (fg != 0) { SetPenMode(modeOR); Dither(fg); PaintRect(&r); }
    if (bg != 15) { SetPenMode(modeBIC); Dither(15 - bg); PaintRect(&r); }
    SetPenMode(modeCopy); SetSolidPenPat(0);
  }
  MoveTo(b.h, b.v - dy);
}

