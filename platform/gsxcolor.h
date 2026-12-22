/* Document palette colours as QuickDraw II 640-mode dither values, shared by the three apps. */
/* The sixteen dithered colours of the standard 640 palette, as $0RGB. */
static const gx_u16 qdRgb[16] = { 0x000, 0x007, 0x770, 0x777, 0x700, 0x707, 0xF70, 0xF77, 0x070, 0x077, 0x7F0, 0x7F7, 0x777, 0x77F, 0xFF7, 0xFFF };
static int QDColorIn(const gx_common *cm, gx_u8 idx, int none) {
  int i, best = none; unsigned dist = 0xFFFF; gx_u16 c;
  if (!cm || idx >= cm->npalette) return none;
  c = cm->palette[idx];
  for (i = 0; i < 16; i++) {
    int r = (int)((c >> 8) & 15) - (int)((qdRgb[i] >> 8) & 15), g = (int)((c >> 4) & 15) - (int)((qdRgb[i] >> 4) & 15), b = (int)(c & 15) - (int)(qdRgb[i] & 15);
    unsigned d = (unsigned)(r * r + g * g + b * b);
    if (d < dist) { dist = d; best = i; }
  }
  return best;
}

/* SetSolidPenPat keeps two bits in 640 mode; the sixteen dithers need the whole pattern byte */
static void Dither(int n) { static unsigned char pat[32]; memset(pat, n * 17, sizeof pat); SetPenPat((Pointer)pat); }
