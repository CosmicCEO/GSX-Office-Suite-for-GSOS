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

/* A cell's text without its closing return, cut to the formula results' length. */
static void cell_now(const gx_story *s, char *out) {
  gx_u32 n = s->tlen ? s->tlen - 1 : 0;
  if (n > 31) n = 31;
  memcpy(out, s->text, n); out[n] = 0;
}
static int put_cell(gx_story *s, const char *text) {          /* the old formatting carries over */
  gx_u32 old = s->tlen - 1, n = (gx_u32)strlen(text); int rc;
  if (n && (rc = gx_story_insert(s, old, text, n))) return rc;
  if (old) { if ((rc = gx_story_delete(s, 0, old))) return rc; if (n) gx_story_undo_join(s); }
  return GX_OK;
}
static int keep(gx_props *p, const char *expr, const char *result) {
  static char v[200]; size_t a = strlen(expr), b = strlen(result);
  if (a + b + 1 > sizeof v) return GX_E_LIMIT;
  memcpy(v, expr, a + 1); memcpy(v + a + 1, result, b);
  return gx_props_set(p, GP_FORMULA, v, (gx_u32)(a + 1 + b));
}
int gx_table_set_formula(gx_wdoc *d, gx_table *t, gx_u32 idx, const char *expr) {
  static char out[32]; gx_story *s; int rc;
  if ((rc = gx_table_formula(d, t, idx, expr, out))) return rc;
  if (!(s = gx_common_find_story(&d->c, t->cells[idx].story_oid))) return GX_E_FORMAT;
  if ((rc = keep(&t->cells[idx].props, expr, out))) return rc;
  return put_cell(s, out);
}
int gx_table_recalc(gx_wdoc *d, gx_table *t) {
  static char expr[160], was[32], now[32], out[32]; gx_u32 i, pass; int changed = 0, moved = 1;
  for (pass = 0; pass < 3 && moved; pass++) {              /* formulas that read formulas settle in a few passes */
    moved = 0;
    for (i = 0; i < t->rows * t->cols; i++) {
      gx_u32 n, a; const gx_u8 *v = gx_props_get(&t->cells[i].props, GP_FORMULA, &n); gx_story *s; gx_ustep *top, *u;
      if (!v || !(s = gx_common_find_story(&d->c, t->cells[i].story_oid))) continue;
      for (a = 0; a < n && v[a]; a++) ;
      if (a >= n || a >= sizeof expr || n - a - 1 >= sizeof was) { gx_props_del(&t->cells[i].props, GP_FORMULA); continue; }
      memcpy(expr, v, a + 1); memcpy(was, v + a + 1, n - a - 1); was[n - a - 1] = 0;
      cell_now(s, now);
      if (strcmp(now, was)) { gx_props_del(&t->cells[i].props, GP_FORMULA); continue; }     /* typed over */
      if (gx_table_formula(d, t, i, expr, out) || !strcmp(out, was)) continue;
      top = s->undo; s->undo_on = top != NULL;      /* not the user's edit: part of the last step, if any */
      if (!put_cell(s, out) && !keep(&t->cells[i].props, expr, out)) { moved = 1; changed++; }
      for (u = s->undo; u != top; u = u->next) if (!u->joined && u->next) { u->joined = 1; s->nundo--; s->edits--; }
      s->undo_on = 1;
    }
  }
  return changed;
}
