/* Table formulas for GSX-Write, worked out by the Grids engine: the table's text becomes a sheet. */
#include "gsx_doc.h"
#include "gsx_grid.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>

static char text[128], expr2[160];

/* The words ABOVE, BELOW, LEFT and RIGHT become the range of cells on that side. */
static int expand(const char *p, gx_u32 r, gx_u32 c, const gx_table *t) {
  static const char *W[4] = {"ABOVE", "BELOW", "LEFT", "RIGHT"}; size_t o = 0; int k;
  if (*p == '=') p++;
  while (*p) {
    for (k = 0; k < 4; k++) { size_t i = 0; while (W[k][i] && toupper((unsigned char)p[i]) == W[k][i]) i++; if (!W[k][i]) break; }
    if (k < 4) {
      gx_u32 r1 = r, r2 = r; gx_u16 c1 = (gx_u16)c, c2 = (gx_u16)c; gx_wbuf w;
      if (k == 0) { if (!r) return 1; r1 = 0; r2 = r - 1; }
      else if (k == 1) { if (r + 1 >= t->rows) return 1; r1 = r + 1; r2 = t->rows - 1; }
      else if (k == 2) { if (!c) return 1; c1 = 0; c2 = (gx_u16)(c - 1); }
      else { if (c + 1 >= t->cols) return 1; c1 = (gx_u16)(c + 1); c2 = (gx_u16)(t->cols - 1); }
      gx_wb_init(&w); gx_grid_cell_ref(&w, r1, c1); gx_wb_u8(&w, ':'); gx_grid_cell_ref(&w, r2, c2);
      if (w.err || o + w.len >= sizeof expr2 - 1) { gx_wb_free(&w); return 1; }
      memcpy(expr2 + o, w.p, w.len); o += w.len; gx_wb_free(&w);
      p += strlen(W[k]);
    } else { if (o >= sizeof expr2 - 1) return 1; expr2[o++] = *p++; }
  }
  expr2[o] = 0;
  return !o;
}

int gx_table_formula(gx_wdoc *d, const gx_table *t, gx_u32 idx, const char *expr, char *out) {
  gx_grid *g; gx_sheet *sh; gx_u32 r, c; const gx_gcell *x; gx_wbuf w; int rc = GX_E_FORMAT;
  if (idx >= t->rows * t->cols || t->cols + 2u >= GX_MAX_COLS) return GX_E_FORMAT;
  if (expand(expr, idx / t->cols, idx % t->cols, t)) return GX_E_FORMAT;
  if (!(g = gx_grid_new())) return GX_E_NOMEM;
  sh = g->sheets[0];
  for (r = 0; r < t->rows; r++) for (c = 0; c < t->cols; c++) {
    const gx_story *s; gx_u32 i, n = 0; char *end; double v;
    if (r * t->cols + c == idx) continue;                      /* the answer's own cell: not part of the sum */
    s = gx_common_find_story(&d->c, t->cells[r * t->cols + c].story_oid);
    if (!s) continue;
    for (i = 0; i + 1 < s->tlen && n < sizeof text - 1; i++)
      if (s->text[i] >= 0x20 && !gx_is_marker(s->text[i]) && s->text[i] != ',' && s->text[i] != '$') text[n++] = (char)s->text[i];
    text[n] = 0;
    if (!n) continue;
    v = strtod(text, &end);
    if (!*end) gx_grid_set_number(g, sh, r, (gx_u16)c, v); else gx_grid_set_string(g, sh, r, (gx_u16)c, text);
  }
  if (!gx_grid_set_formula(g, sh, 0, (gx_u16)(t->cols + 1), expr2, NULL) && !gx_grid_recalc(g) && (x = gx_sheet_cell(sh, 0, (gx_u16)(t->cols + 1))) != NULL) {
    gx_wb_init(&w);
    if (!gx_grid_display(g, sh, x, &w) && w.len < 31) { memcpy(out, w.p, w.len); out[w.len] = 0; rc = GX_OK; }
    gx_wb_free(&w);
  }
  gx_grid_free(g); return rc;
}
