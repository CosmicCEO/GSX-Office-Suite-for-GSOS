/* Sheet editing: insert and delete rows or columns, copy, restyle. References in formulas follow the cells. */
#include "gsx_ref.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

static gx_u16 neww[GX_MAX_COLS];
static int map[256];     /* new place of each sheet */

/* Deletes (to < 0) or moves a sheet, rewriting every reference that names a sheet. */
static int reorder(gx_grid *g, gx_u32 from, long to) {
  Ed d; gx_u32 s, i, k; gx_sheet *sh;
  if (from >= g->nsheets || to >= (long)g->nsheets || (to < 0 && g->nsheets < 2)) return GX_E_LIMIT;
  for (s = 0; s < 256; s++) {
    k = s;
    if (s == from) { map[s] = to < 0 ? -1 : (int)to; continue; }
    if (s > from) k--;
    if (to >= 0 && k >= (gx_u32)to) k++;
    map[s] = (int)k;
  }
  memset(&d, 0, sizeof d); d.map = map;
  for (s = 0; s < g->nsheets; s++) for (i = 0; i < g->sheets[s]->ncells; i++) {
    gx_gcell *c = &g->sheets[s]->cells[i];
    if (c->type == GC_FORMULA && s != from) { d.own = (int)s; if (rewrite(c, &d)) return GX_E_NOMEM; }
    else if (c->type == GC_FORMULA && to >= 0) { d.own = (int)s; if (rewrite(c, &d)) return GX_E_NOMEM; }
  }
  for (s = 0, k = 0; s < g->nnames; s++) {
    gx_name n = g->names[s];
    if (map[n.sheet] < 0) continue;
    n.sheet = (gx_u8)map[n.sheet]; g->names[k++] = n;
  }
  g->nnames = k;
  sh = g->sheets[from];
  memmove(g->sheets + from, g->sheets + from + 1, (g->nsheets - from - 1) * sizeof g->sheets[0]);
  if (to < 0) { g->nsheets--; gx_sheet_free(sh); }
  else { memmove(g->sheets + to + 1, g->sheets + to, (g->nsheets - 1 - (gx_u32)to) * sizeof g->sheets[0]); g->sheets[to] = sh; }
  return gx_grid_recalc(g);
}
int gx_grid_delete_sheet(gx_grid *g, gx_u32 index) { return reorder(g, index, -1L); }
int gx_grid_move_sheet(gx_grid *g, gx_u32 from, gx_u32 to) { return reorder(g, from, (long)to); }
int gx_grid_rename_sheet(gx_grid *g, gx_u32 index, const char *name) {
  gx_u32 i; size_t n = strlen(name);
  if (index >= g->nsheets || !n || n > 31 || strpbrk(name, "!'[]:*?/\\")) return GX_E_FORMAT;
  for (i = 0; i < g->nsheets; i++) {
    const char *a = g->sheets[i]->name, *b = name;
    while (*a && toupper((unsigned char)*a) == toupper((unsigned char)*b)) a++, b++;
    if (i != index && !*a && !*b) return GX_E_FORMAT;
  }
  strcpy(g->sheets[index]->name, name);
  return GX_OK;
}

/* one rectangle under an insert or delete; 0 if nothing is left of it */
static int adjust_rect(const Ed *d, int sheet, gx_u32 *r1, gx_u16 *c1, gx_u32 *r2, gx_u16 *c2) {
  Ref a, b;
  a.row = *r1; a.col = *c1; a.fl = 0; b.row = *r2; b.col = *c2; b.fl = 0;
  if (!adjust(d, sheet, &a, &b)) return 0;
  *r1 = (gx_u32)a.row; *c1 = (gx_u16)a.col; *r2 = (gx_u32)b.row; *c2 = (gx_u16)b.col;
  return 1;
}
static void shift_rules(gx_rules *l, const Ed *d) {
  gx_u32 i, keep;
  for (i = 0, keep = 0; i < l->n; i++) { gx_crule c = l->v[i]; if (adjust_rect(d, d->target, &c.r1, &c.c1, &c.r2, &c.c2)) l->v[keep++] = c; }
  l->n = keep;
}
/* merged blocks, tables, validation areas, rules and names follow the cells */
static void shift_areas(gx_grid *g, gx_sheet *sh, const Ed *d) {
  gx_u32 i, keep;
  for (i = 0, keep = 0; i < sh->nmerges; i++) { gx_merge m = sh->merges[i]; if (adjust_rect(d, d->target, &m.r1, &m.c1, &m.r2, &m.c2) && (m.r1 != m.r2 || m.c1 != m.c2)) sh->merges[keep++] = m; }   /* one cell is not a merge: it would not load */
  sh->nmerges = keep;
  for (i = 0, keep = 0; i < sh->ntables; i++) { gx_tbl t = sh->tables[i]; if (adjust_rect(d, d->target, &t.r1, &t.c1, &t.r2, &t.c2)) sh->tables[keep++] = t; }
  sh->ntables = keep;
  for (i = 0, keep = 0; i < sh->ndvals; i++) { gx_dval v = sh->dvals[i]; if (adjust_rect(d, d->target, &v.r1, &v.c1, &v.r2, &v.c2)) sh->dvals[keep++] = v; }
  sh->ndvals = keep;
  shift_rules(&sh->cond, d);
  shift_rules(&sh->filt, d);
  for (i = 0, keep = 0; i < g->nnames; i++) { gx_name n = g->names[i]; if (adjust_rect(d, (int)n.sheet, &n.r1, &n.c1, &n.r2, &n.c2)) g->names[keep++] = n; }
  g->nnames = keep;
}

/* Only formulas that read the inserted cells, or that lost some of what they read, can have a new value. All others moved
 * along with their cells. d has no band when whole rows or columns move: then the ones after the edge keep their neighbours. */
static int recalc_moved(gx_grid *g, const Ed *d) {
  gx_area a; long at = (long)d->at, first = d->n > 0 || !at ? at : at - 1, last = d->n > 0 ? at + d->n - 1 : at;
  if (!d->columns && g->sheets[d->target]->ntables) last++;    /* a table that lost its first row, or got it back, has another header row */
  if (d->band) last = d->columns ? (long)GX_MAX_COLS - 1 : (long)GX_MAX_ROWS - 1;
  a.sheet = (gx_u32)d->target; a.r1 = 0; a.r2 = GX_MAX_ROWS - 1u; a.c1 = 0; a.c2 = GX_MAX_COLS - 1u;
  if (d->columns) { a.c1 = (gx_u16)first; a.c2 = (gx_u16)last; if (d->band) { a.r1 = (gx_u32)d->lo; a.r2 = (gx_u32)d->hi; } }
  else { a.r1 = (gx_u32)first; a.r2 = (gx_u32)last; if (d->band) { a.c1 = (gx_u16)d->lo; a.c2 = (gx_u16)d->hi; } }
  return gx_formula_eval_moved(g, g->calc_ok ? &a : NULL);
}

static int by_place(const void *a, const void *b);
/* What inserting or deleting (d) does to a formula on sheet own. u: the opposite edit. 0: nothing. 1: it moves references and u
 * moves them back. 2: u does not. 3: nor would the formula be calculated again after u.
 * Without u the edit is made, in place: a reference keeps its size and #REF! is smaller, so this cannot fail. */
static int effect(gx_gcell *c, int own, const Ed *d, const Ed *u) {
  gx_u8 *p = c->tok, *q = p + c->ntok; int got = 0, at = d->columns ? 0 : 2;
  while (p < q) {
    gx_u8 *start = p, *o, t = *p++; int sheet = own;
    if (t == T_SHEET) { if (q - p < 2) return 3; sheet = *p++; t = *p++; }
    o = p;
    switch (t) {
      case T_REF: case T_RANGE: {
        Ref a, b; unsigned lo, hi; int range = t == T_RANGE, there;
        p += range ? 10 : 5; if (p > q) return 3;
        if (sheet != d->target) break;
        lo = hi = U16(o + at); if (range) hi = U16(o + 5 + at);
        if (lo <= hi && hi < d->at) break;                         /* all of it lies before the place */
        a.col = U16(o); a.row = U16(o + 2); b = a; if (range) { b.col = U16(o + 5); b.row = U16(o + 7); }
        there = adjust(d, sheet, &a, range ? &b : NULL);
        if (u) {
          got = 1;
          if (!there || !adjust(u, sheet, &a, range ? &b : NULL) || a.col != (long)U16(o) || a.row != (long)U16(o + 2) ||
              (range && (b.col != (long)U16(o + 5) || b.row != (long)U16(o + 7)))) return lo <= hi && d->n < 0 ? 2 : 3;
        } else if (there) {
          lo = (unsigned)(d->columns ? a.col : a.row); o[at] = (gx_u8)lo; o[at + 1] = (gx_u8)(lo >> 8);
          if (range) { hi = (unsigned)(d->columns ? b.col : b.row); o[5 + at] = (gx_u8)hi; o[6 + at] = (gx_u8)(hi >> 8); }
        } else {
          start[0] = T_ERR; start[1] = GE_REF; memmove(start + 2, p, (size_t)(q - p));
          q -= p - (start + 2); p = start + 2; c->ntok = (gx_u32)(q - c->tok);
        }
        break; }
      case T_NUM: p += 8; break;
      case T_STR: while (p < q && (*p & 0x80)) p++; p++; break;
      case T_BOOL: case T_ERR: p++; break;
      case T_NAME: if (p < q) p += *p + 1; break;
      case T_FUNCN: if (p < q) p += *p + 2; break;
      case T_FUNC: p += 3; break;
      default: break;
    }
  }
  return got;
}
/* Moves cells, references, sizes and areas, or refuses and changes nothing. Nothing is calculated. */
static int shift_op(gx_grid *g, Ed *d) {
  gx_sheet *sh = g->sheets[d->target]; gx_u32 s, i; gx_gcell *c, *to; long limit = d->columns ? (long)GX_MAX_COLS : (long)GX_MAX_ROWS, at = (long)d->at, n = d->n;
#define ALONG(c) (d->columns ? (long)(c)->col : (long)(c)->row)
#define MOVES(c) (ALONG(c) >= at && (!d->band || (d->columns ? (long)(c)->row >= d->lo && (long)(c)->row <= d->hi : (long)(c)->col >= d->lo && (long)(c)->col <= d->hi)))
  if (n > 0) for (c = sh->cells, i = sh->ncells; i; i--, c++)        /* refuse rather than push data off the sheet */
    if (MOVES(c) && ALONG(c) + n >= limit) return GX_E_LIMIT;
  if (n > 0 && !d->columns && !d->band && d->at < sh->nrowh) {
    gx_u16 *np = (gx_u16 *)gx_realloc(sh->rowh, (sh->nrowh + (gx_u32)n) * 2u); if (!np) return GX_E_LIMIT;
    sh->rowh = np;
  }
  /* from here on nothing can fail */
  for (s = 0; s < g->nsheets; s++) for (c = g->sheets[s]->cells, i = g->sheets[s]->ncells; i; i--, c++) if (c->type == GC_FORMULA) effect(c, (int)s, d, NULL);
  for (c = to = sh->cells, i = sh->ncells; i; i--, c++) {
    if (MOVES(c)) {
      long x = shifted(ALONG(c), d, 0, limit);
      if (x < 0) { gx_free(c->tok); sh->ncells--; continue; }
      if (d->columns) c->col = (gx_u16)x; else c->row = (gx_u32)x;
    }
    if (to != c) *to = *c;
    to++;
  }
#undef MOVES
#undef ALONG
  if (d->band) { if (sh->ncells) qsort(sh->cells, sh->ncells, sizeof sh->cells[0], by_place); }     /* else they stay sorted */
  else if (d->columns) {
    memset(neww, 0, sizeof neww);
    for (i = 0; i < GX_MAX_COLS; i++) { long x = shifted((long)i, d, 0, limit); if (x >= 0) neww[x] = sh->colw[i]; }
    memcpy(sh->colw, neww, sizeof neww);
  } else if (d->at < sh->nrowh) {
    if (n > 0) {
      gx_u16 *np = sh->rowh; memmove(np + at + n, np + at, (sh->nrowh - at) * 2u); memset(np + at, 0, (size_t)n * 2u); sh->nrowh += (gx_u32)n;
    } else {
      gx_u32 cut = (gx_u32)(-n); if (cut > sh->nrowh - at) cut = sh->nrowh - at;
      memmove(sh->rowh + at, sh->rowh + at + cut, (sh->nrowh - at - cut) * 2u); sh->nrowh -= cut;
    }
  }
  shift_areas(g, sh, d);
  return GX_OK;
}
static int shift_ed(const gx_grid *g, const gx_shift *op, Ed *d) {
  long limit = op->columns ? (long)GX_MAX_COLS : (long)GX_MAX_ROWS;
  if (op->sheet >= g->nsheets) return GX_E_FORMAT;
  if (!op->n || op->at >= (gx_u32)limit || op->n >= limit || -op->n >= limit) return GX_E_LIMIT;
  memset(d, 0, sizeof *d); d->shift = 1; d->target = (int)op->sheet; d->columns = op->columns; d->at = op->at; d->n = op->n;
  d->band = op->band; d->lo = (long)op->lo; d->hi = (long)op->hi;
  return GX_OK;
}
int gx_grid_shift(gx_grid *g, gx_sheet *sh, int columns, gx_u32 at, long n) {
  gx_shift op; Ed d; int rc;
  memset(&op, 0, sizeof op); op.columns = columns; op.at = at; op.n = n;
  while (op.sheet < g->nsheets && g->sheets[op.sheet] != sh) op.sheet++;
  if ((rc = shift_ed(g, &op, &d)) || (rc = shift_op(g, &d))) return rc;
  return recalc_moved(g, &d);
}

int gx_shift_recalc(gx_grid *g, const gx_shift *op) { Ed d; int rc = shift_ed(g, op, &d); return rc ? rc : recalc_moved(g, &d); }

/* ---------- undoing an insert or delete ----------
 * 's', u8 sheet, u8 flags (1 columns, 2 band, 4 delete, 8 calculate everything), vu at, count, lo, hi: the edit to make; lstr the
 * defined names as they are in memory; vu count, the formulas that edit does not restore: u8 sheet, vu row, col, lstr tokens;
 * then a cell record (gx_cells_snap) with the deleted cells and all else that the sheet holds. */
int gx_shift_snap(const gx_grid *g, const gx_shift *op, gx_wbuf *w) {
  Ed d, u; gx_area a; gx_wbuf list; gx_u32 s, i, n = 0; int rc, all = 0; const gx_gcell *c; gx_u32 count = (gx_u32)(op->n < 0 ? -op->n : op->n);
  if ((rc = shift_ed(g, op, &d))) return rc;
  u = d; u.n = -d.n;
  a.sheet = op->sheet; a.r1 = a.r2 = 0; a.c1 = a.c2 = 0;
  if (op->n < 0) {                                         /* what is about to go */
    gx_u32 last = op->at + count - 1, limit = op->columns ? GX_MAX_COLS : GX_MAX_ROWS; if (last >= limit) last = limit - 1;
    a.r2 = GX_MAX_ROWS - 1; a.c2 = GX_MAX_COLS - 1;
    if (op->columns) { a.c1 = (gx_u16)op->at; a.c2 = (gx_u16)last; if (op->band) { a.r1 = op->lo; a.r2 = op->hi; } }
    else { a.r1 = op->at; a.r2 = last; if (op->band) { a.c1 = (gx_u16)op->lo; a.c2 = (gx_u16)op->hi; } }
  }
  gx_wb_init(&list);
  for (s = 0; s < g->nsheets; s++) for (c = g->sheets[s]->cells, i = g->sheets[s]->ncells; i; i--, c++) {
    int k;
    if (c->type != GC_FORMULA || (op->n < 0 && s == a.sheet && c->row >= a.r1 && c->row <= a.r2 && c->col >= a.c1 && c->col <= a.c2)) continue;
    if ((k = effect((gx_gcell *)c, (int)s, &d, &u)) < 2) continue;
    if (k == 3) all = 8;
    n++; gx_wb_u8(&list, (gx_u8)s); gx_wb_vu(&list, c->row); gx_wb_vu(&list, c->col); gx_wb_lstr(&list, c->tok, c->ntok);
  }
  gx_wb_u8(w, 's'); gx_wb_u8(w, (gx_u8)op->sheet); gx_wb_u8(w, (gx_u8)((op->columns ? 1 : 0) | (op->band ? 2 : 0) | (op->n > 0 ? 4 : 0) | all));
  gx_wb_vu(w, op->at); gx_wb_vu(w, count); gx_wb_vu(w, op->lo); gx_wb_vu(w, op->hi);
  gx_wb_lstr(w, (const gx_u8 *)g->names, g->nnames * (gx_u32)sizeof(gx_name));
  gx_wb_vu(w, n); gx_wb_bytes(w, list.p, list.len);
  rc = list.err; gx_wb_free(&list);
  if (!rc) rc = gx_cells_snap(g, &a, 1, w);
  return rc ? rc : w->err;
}
static int shift_first(gx_grid *g, void *d) { return shift_op(g, (Ed *)d); }
int gx_shift_swap(gx_grid *g, const gx_u8 *rec, gx_u32 len, gx_wbuf *inverse, gx_shift *op) {
  gx_rbuf r; Ed d; gx_u32 i, n, nn, got = 0; int flags, rc = GX_E_FORMAT; const gx_u8 *np; gx_name *names = NULL; gx_gcell *v = NULL, *c; gx_area done;
  gx_rb_init(&r, rec, len); memset(op, 0, sizeof *op);
  if (gx_rb_u8(&r) != 's') return GX_E_FORMAT;
  op->sheet = gx_rb_u8(&r); flags = gx_rb_u8(&r); op->columns = flags & 1; op->band = (flags & 2) != 0;
  op->at = gx_rb_vu(&r); op->n = (long)gx_rb_vu(&r); op->lo = gx_rb_vu(&r); op->hi = gx_rb_vu(&r); if (flags & 4) op->n = -op->n;
  nn = gx_rb_vu(&r); np = gx_rb_take(&r, nn); n = gx_rb_vu(&r);
  if (r.err || nn % sizeof(gx_name) || n > GX_MAX_CELLS || (rc = shift_ed(g, op, &d))) return rc;
  /* all that can fail comes before the first change */
  names = (gx_name *)gx_alloc(nn + 1); v = (gx_gcell *)gx_alloc((n + 1) * (gx_u32)sizeof(gx_gcell));
  if (!names || !v) { rc = GX_E_NOMEM; goto out; }
  if (nn) memcpy(names, np, (size_t)nn);
  for (; got < n; got++) {
    gx_u32 k; const gx_u8 *t; c = &v[got];
    c->type = gx_rb_u8(&r); c->row = gx_rb_vu(&r); c->col = (gx_u16)gx_rb_vu(&r); k = gx_rb_vu(&r); t = gx_rb_take(&r, k);     /* type: the sheet */
    if (r.err || !k || c->type >= g->nsheets) { rc = GX_E_FORMAT; goto out; }
    if (!(c->tok = (gx_u8 *)gx_alloc(k))) { rc = GX_E_NOMEM; goto out; }
    memcpy(c->tok, t, (size_t)k); c->ntok = k;
  }
  if ((rc = gx_shift_snap(g, op, inverse)) || (rc = gx_cells_swap_after(g, rec + r.pos, len - r.pos, NULL, &done, shift_first, &d))) goto out;
  if (op->n < 0 && (nn != g->nnames * (gx_u32)sizeof(gx_name) || (nn && memcmp(names, g->names, (size_t)nn)))) flags |= 8;
  { gx_name *t = g->names; g->names = names; names = t; g->nnames = nn / (gx_u32)sizeof(gx_name); }
  for (i = 0; i < n; i++) {
    c = gx_sheet_cell(g->sheets[v[i].type], v[i].row, v[i].col);
    if (c && c->type == GC_FORMULA) { gx_u8 *t = c->tok; c->tok = v[i].tok; c->ntok = v[i].ntok; v[i].tok = t; }
  }
  if (flags & 8) g->calc_ok = 0;                          /* then gx_shift_recalc calculates everything */
out:
  while (got) { got--; gx_free(v[got].tok); }
  gx_free(v); gx_free(names);
  return rc;
}

int gx_grid_copy_cell(gx_grid *g, gx_sheet *sh, gx_u32 sr, gx_u16 sc, gx_u32 dr, gx_u16 dc) {
  gx_gcell *from = gx_sheet_cell(sh, sr, sc), *to, copy; gx_u8 *tok = NULL;
  if (sr == dr && sc == dc) return GX_OK;
  if (!from) return gx_sheet_clear(sh, dr, dc);
  copy = *from;                                        /* touch below may move the cell array */
  if (copy.ntok) { tok = (gx_u8 *)gx_alloc(copy.ntok); if (!tok) return GX_E_NOMEM; memcpy(tok, copy.tok, (size_t)copy.ntok); }
  to = gx_sheet_touch(sh, dr, dc);
  if (!to) { gx_free(tok); return GX_E_LIMIT; }
  gx_free(to->tok);
  *to = copy; to->row = dr; to->col = dc; to->tok = tok;
  gx_grid_move_refs(g, to, (long)dr - (long)sr, (long)dc - (long)sc);
  return GX_OK;
}

int gx_grid_restyle(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int what, gx_u32 value) {
  gx_u32 r; gx_u16 c; gx_gcell *first = gx_sheet_cell(sh, r1, c1); int on = 1;
  if (what == GX_XF_WRAP) on = !first || !(g->xfs[first->xf].valign & GX_WRAP);
  if (what == GX_XF_FACE) on = !first || (g->xfs[first->xf].face & value) != value;    /* all on, or all off */
  for (r = r1; r <= r2; r++) for (c = c1; c <= c2; c++) {
    gx_gcell *x = gx_sheet_touch(sh, r, c); gx_xf xf; int id;
    if (!x) return GX_E_LIMIT;
    xf = g->xfs[x->xf];
    if (what == GX_XF_FACE) xf.face = (gx_u8)(on ? (xf.face | value) : (xf.face & ~value));
    else if (what == GX_XF_HALIGN) xf.halign = (gx_u8)value;
    else if (what == GX_XF_FONT) xf.font = (gx_u8)value;
    else if (what == GX_XF_SIZE) xf.size8 = (gx_u16)value;
    else if (what == GX_XF_WRAP) xf.valign = (gx_u8)(on ? (xf.valign | GX_WRAP) : (xf.valign & ~GX_WRAP));
    else if (what == GX_XF_INDENT) {
      int lv = (int)((xf.valign & GX_INDENT_MASK) >> GX_INDENT_SHIFT) + (value ? 1 : -1);
      lv = lv < 0 ? 0 : lv > 7 ? 7 : lv;
      xf.valign = (gx_u8)((xf.valign & ~GX_INDENT_MASK) | (lv << GX_INDENT_SHIFT));
    } else if (what == GX_XF_FG) xf.fg = (gx_u8)value;
    else if (what == GX_XF_BG) xf.bg = (gx_u8)value;
    else if (what == GX_XF_BORDERS) xf.borders = (gx_u8)value;
    else if (what == GX_XF_VALIGN) xf.valign = (gx_u8)((xf.valign & ~GX_VALIGN_MASK) | (value & GX_VALIGN_MASK));
    else if (what == GX_XF_EDGE) xf.borders = (gx_u8)(xf.borders | value);
    else xf.numfmt = value;
    id = gx_grid_xf_add(g, &xf);
    if (id < 0) return GX_E_NOMEM;
    x->xf = (gx_u32)id;
  }
  return GX_OK;
}

void gx_numfmt_decimals(const char *code, int delta, char *out, size_t cap) {
  size_t n, i, last = 0; int has = 0;
  if (!strcmp(code, "General")) code = "0";
  n = strlen(code);
  if (n + 3 > cap) { if (cap) out[0] = 0; return; }
  strcpy(out, code);
  for (i = 0; i < n; i++) if (out[i] == '0' || out[i] == '#') { last = i; has = 1; }
  if (!has) return;
  if (delta > 0) {
    if (memchr(out, '.', n)) { memmove(out + last + 2, out + last + 1, n - last); out[last + 1] = '0'; }
    else { memmove(out + last + 3, out + last + 1, n - last); out[last + 1] = '.'; out[last + 2] = '0'; }
  } else if (memchr(out, '.', n) && out[last] == '0') {
    size_t cut = (last && out[last - 1] == '.') ? 2 : 1;
    memmove(out + last + 1 - cut, out + last + 1, n - last);
  }
}

int gx_grid_rename_name(gx_grid *g, const char *from, const char *to) {
  Ed d; gx_u32 s, i; static char old[GX_NAME_LEN];
  gx_name *n = gx_grid_name(g, from); gx_tbl *t = n ? NULL : gx_grid_table_named(g, from, NULL);
  if ((!n && !t) || !gx_name_valid(to) || (ci_cmp(from, to) && (gx_grid_name(g, to) || gx_grid_table_named(g, to, NULL)))) return GX_E_FORMAT;
  strcpy(old, n ? n->name : t->name);
  strcpy(n ? n->name : t->name, to);
  memset(&d, 0, sizeof d); d.was = old; d.now = to;
  for (s = 0; s < g->nsheets; s++) for (i = 0; i < g->sheets[s]->ncells; i++) {
    gx_gcell *c = &g->sheets[s]->cells[i];
    if (c->type == GC_FORMULA) { d.own = (int)s; if (rewrite(c, &d)) return GX_E_NOMEM; }
  }
  return gx_grid_recalc(g);
}

/* Case-blind replace in what each cell was typed as. A result that is no longer a valid formula stays as it was. */
static char was[512], now[512];
/* Replace in one cell's typed text. 0: no match or it cannot be stored, 1: done, 2: done and the cell is now empty. */
static int replace_cell(gx_grid *g, gx_sheet *sh, gx_gcell *c, const char *what, const char *with) {
  size_t n = strlen(what), m = strlen(with);
  if (!n) return 0;
    const char *p; size_t k, len = 0; int hit = 0, ep;
    gx_u32 row = c->row; gx_u16 col = c->col;
    if (c->type == GC_STR) { if (strlen(gx_grid_str(g, c->str)) >= sizeof was) return 0; strcpy(was, gx_grid_str(g, c->str)); }
    else if (c->type == GC_NUM) sprintf(was, "%.15g", c->num);
    else if (c->type == GC_FORMULA) {
      gx_wbuf w; gx_wb_init(&w);
      if (gx_grid_formula_text(g, c, &w) || w.err || w.len >= sizeof was - 1) { gx_wb_free(&w); return 0; }
      was[0] = '='; memcpy(was + 1, w.p, (size_t)w.len); was[w.len + 1] = 0; gx_wb_free(&w);
    } else return 0;
    for (p = was; *p;) {
      for (k = 0; k < n && toupper((unsigned char)p[k]) == toupper((unsigned char)what[k]); k++) ;
      if (k == n && len + m < sizeof now - 1) { memcpy(now + len, with, m); len += m; p += n; hit = 1; }
      else if (len < sizeof now - 1) now[len++] = *p++;
      else break;
    }
    if (!hit || *p) return 0;
    now[len] = 0;
    if (c->type == GC_FORMULA) { if (now[0] != '=' || !now[1] || gx_grid_set_formula(g, sh, row, col, now + 1, &ep)) return 0; }
    else if (c->type == GC_STR) { if (gx_grid_set_string(g, sh, row, col, now)) return 0; }
    else if (gx_grid_set_input(g, sh, row, col, now)) return 0;
    return len ? 1 : 2;
}
long gx_grid_replace(gx_grid *g, gx_sheet *sh, const char *what, const char *with) {
  gx_u32 i; long count = 0; int k;
  if (!what[0]) return 0;
  for (i = 0; i < sh->ncells; i++) {
    if ((k = replace_cell(g, sh, &sh->cells[i], what, with)) != 0) count++;
    if (k == 2) i--;                                    /* the cell went away: the next one took its place */
  }
  return count;
}
int gx_grid_replace_at(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, const char *what, const char *with) {
  gx_gcell *c = gx_sheet_cell(sh, row, col);
  return c && what[0] && replace_cell(g, sh, c, what, with) != 0;
}
/* A second sheet with the same cells, sizes, merges, rules and tables (renamed), placed after the one copied. */
/* A validation condition is kept as text ("list =Items"): swap one name for another in its formula. */
static void rename_in_rule(gx_dval *v, const char *from, const char *to) {
  static char out[sizeof v->rule + GX_NAME_LEN]; static char word[GX_NAME_LEN];
  const char *p = strchr(v->rule, ' '), *end, *q; size_t len, n; int quoted = 0, hit = 0;
  if (!p || p[1] != '=') return;
  p++;
  len = (size_t)(p - v->rule); memcpy(out, v->rule, len);
  end = strstr(p, " ? "); q = strstr(p, " ! ");
  if (!end || (q && q < end)) end = q;
  if (!end) end = p + strlen(p);
  while (p < end) {
    for (n = 0; !quoted && p + n < end && (isalnum((unsigned char)p[n]) || p[n] == '_' || p[n] == '.'); n++) ;
    if (!n) { if (*p == '"') quoted = !quoted; n = 1; q = p; }
    else {
      q = p;
      if (n < GX_NAME_LEN) { memcpy(word, p, n); word[n] = 0; if (!ci_cmp(word, from) && p[n] != '(' && p[n] != '!') { q = to; hit = 1; } }
    }
    { size_t m = q == to ? strlen(to) : n; if (len + m >= sizeof v->rule) return; memcpy(out + len, q, m); len += m; }
    p += n;
  }
  if (!hit || len + strlen(end) >= sizeof v->rule) return;
  strcpy(out + len, end);
  strcpy(v->rule, out);
}
static int rename_on_sheet(gx_sheet *b, int own, const char *was_, const char *now_) {
  Ed d; gx_u32 i;
  for (i = 0; i < b->ncells; i++) {
    gx_gcell *c = &b->cells[i];
    if (c->type != GC_FORMULA) continue;
    memset(&d, 0, sizeof d); d.was = was_; d.now = now_; d.own = own;
    if (rewrite(c, &d)) return GX_E_NOMEM;
  }
  for (i = 0; i < b->ndvals; i++) rename_in_rule(&b->dvals[i], was_, now_);
  return GX_OK;
}
static void free_name(const gx_grid *g, const char *base, char *to) {
  unsigned k;
  for (k = 2; k < 1000; k++) { snprintf(to, GX_NAME_LEN, "%.26s_%u", base, k); if (!gx_grid_table_named(g, to, NULL) && !gx_grid_name(g, to)) break; }
}
/* As desktop spreadsheets do, what the copy says about the original sheet, its tables or the names that point into it
 * comes to mean the copy. Names are workbook-wide, so the copy's get a number: Total becomes Total_2. */
static int follow_copy(gx_grid *g, gx_sheet *b, const gx_sheet *a, gx_u32 from) {
  Ed d; gx_u32 i, t, n; int own = (int)g->nsheets - 1, rc;     /* b is still last */
  static char old[GX_NAME_LEN], to[GX_NAME_LEN];
  for (i = 0; i < 256; i++) map[i] = (int)i;
  map[from] = own;
  for (i = 0; i < b->ncells; i++) {
    gx_gcell *c = &b->cells[i];
    if (c->type != GC_FORMULA) continue;
    memset(&d, 0, sizeof d); d.map = map; d.own = own;
    if (rewrite(c, &d)) return GX_E_NOMEM;
  }
  for (t = 0; t < a->ntables; t++) if ((rc = rename_on_sheet(b, own, a->tables[t].name, b->tables[t].name))) return rc;
  for (i = 0, n = g->nnames; i < n; i++) {
    gx_name m = g->names[i];                                   /* defining may move the list */
    if (m.sheet != from) continue;
    strcpy(old, m.name);
    free_name(g, old, to);
    if ((rc = gx_grid_define_name(g, to, (gx_u32)own, m.r1, m.c1, m.r2, m.c2))) return rc;
    if ((rc = rename_on_sheet(b, own, old, to))) return rc;
  }
  return GX_OK;
}
int gx_grid_copy_sheet(gx_grid *g, gx_u32 from) {
  gx_sheet *a, *b = NULL; char name[40]; gx_u32 i, k; int rc;
  if (from >= g->nsheets) return GX_E_FORMAT;
  a = g->sheets[from];
  for (i = 0, k = 0; i < g->nnames; i++) if (g->names[i].sheet == from) k++;
  if (g->nnames + k > 256) return GX_E_LIMIT;                  /* refuse before anything is added */
  for (k = 2; k < 100 && !b; k++) { snprintf(name, sizeof name, "%.26s (%u)", a->name, (unsigned)k); b = gx_grid_add_sheet(g, name); }
  if (!b) return GX_E_LIMIT;
  memcpy(b->colw, a->colw, sizeof b->colw); b->defcolw = a->defcolw; b->defrowh = a->defrowh;
  b->frozen_rows = a->frozen_rows; b->frozen_cols = a->frozen_cols;
  memcpy(b->header, a->header, sizeof b->header); memcpy(b->footer, a->footer, sizeof b->footer);
  if (a->nrowh) { if (!(b->rowh = (gx_u16 *)gx_alloc(a->nrowh * 2u))) return GX_E_NOMEM; memcpy(b->rowh, a->rowh, a->nrowh * 2u); b->nrowh = a->nrowh; }
  if (a->nmerges) { if (!(b->merges = (gx_merge *)gx_alloc(a->nmerges * (gx_u32)sizeof(gx_merge)))) return GX_E_NOMEM; memcpy(b->merges, a->merges, a->nmerges * sizeof(gx_merge)); b->nmerges = a->nmerges; }
  if (a->ndvals) { if (!(b->dvals = (gx_dval *)gx_alloc(a->ndvals * (gx_u32)sizeof(gx_dval)))) return GX_E_NOMEM; memcpy(b->dvals, a->dvals, a->ndvals * sizeof(gx_dval)); b->ndvals = a->ndvals; }
  for (i = 0; i < a->ncells; i++) {
    const gx_gcell *s = &a->cells[i]; gx_gcell *d = gx_sheet_touch(b, s->row, s->col);
    if (!d) return GX_E_NOMEM;
    *d = *s; d->tok = NULL; d->ntok = 0;
    if (s->ntok) { if (!(d->tok = (gx_u8 *)gx_alloc(s->ntok))) return GX_E_NOMEM; memcpy(d->tok, s->tok, s->ntok); d->ntok = s->ntok; }
  }
  for (i = 0; i < a->cond.n; i++) if (gx_rules_add(&b->cond, &a->cond.v[i])) return GX_E_NOMEM;
  for (i = 0; i < a->filt.n; i++) if (gx_rules_add(&b->filt, &a->filt.v[i])) return GX_E_NOMEM;
  if (a->ntables) { if (!(b->tables = (gx_tbl *)gx_alloc((a->ntables + 1) * (gx_u32)sizeof(gx_tbl)))) return GX_E_NOMEM; }
  for (i = 0; i < a->ntables; i++) {
    static char to[GX_NAME_LEN];
    b->tables[i] = a->tables[i]; b->tables[i].name[0] = 0; b->ntables = i + 1;      /* unnamed while a free name is sought */
    free_name(g, a->tables[i].name, to);
    strcpy(b->tables[i].name, to);
  }
  if ((rc = follow_copy(g, b, a, from))) return rc;
  return gx_grid_move_sheet(g, g->nsheets - 1, from + 1);
}

gx_merge *gx_sheet_merge_at(const gx_sheet *sh, gx_u32 row, gx_u16 col) {
  gx_u32 i;
  for (i = 0; i < sh->nmerges; i++) {
    gx_merge *m = &sh->merges[i];
    if (row >= m->r1 && row <= m->r2 && col >= m->c1 && col <= m->c2) return m;
  }
  return NULL;
}

int gx_grid_unmerge(gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  gx_u32 i, keep = 0; int n = 0;
  for (i = 0; i < sh->nmerges; i++) {
    gx_merge m = sh->merges[i];
    if (r2 < m.r1 || r1 > m.r2 || c2 < m.c1 || c1 > m.c2) sh->merges[keep++] = m; else n++;
  }
  sh->nmerges = keep;
  return n;
}

static int by_place(const void *a, const void *b) {
  const gx_gcell *x = (const gx_gcell *)a, *y = (const gx_gcell *)b;
  if (x->row != y->row) return x->row < y->row ? -1 : 1;
  return x->col < y->col ? -1 : x->col > y->col;
}

int gx_grid_shift_cells(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int down, int insert) {
  Ed d; gx_u32 s, i; long n; int rc;
  if (r2 < r1 || c2 < c1) return GX_E_FORMAT;
  memset(&d, 0, sizeof d); d.shift = 1; d.band = 1; d.columns = !down; d.target = -1;
  d.at = down ? r1 : c1; n = down ? (long)(r2 - r1) + 1 : (long)(c2 - c1) + 1; d.n = insert ? n : -n;
  d.lo = down ? (long)c1 : (long)r1; d.hi = down ? (long)c2 : (long)r2;
  for (s = 0; s < g->nsheets; s++) if (g->sheets[s] == sh) d.target = (int)s;
  if (d.target < 0) return GX_E_FORMAT;
  for (i = 0; i < sh->nmerges + sh->ntables; i++) {    /* a merged block or a table cannot be torn apart */
    const gx_merge *m = i < sh->nmerges ? &sh->merges[i] : NULL; const gx_tbl *t = m ? NULL : &sh->tables[i - sh->nmerges];
    long a = down ? (long)(m ? m->c1 : t->c1) : (long)(m ? m->r1 : t->r1), b = down ? (long)(m ? m->c2 : t->c2) : (long)(m ? m->r2 : t->r2);
    long end = down ? (long)(m ? m->r2 : t->r2) : (long)(m ? m->c2 : t->c2);
    if (b >= d.lo && a <= d.hi && end >= (long)d.at && (a < d.lo || b > d.hi)) return GX_E_FORMAT;
  }
  if ((rc = shift_op(g, &d))) return rc;
  return recalc_moved(g, &d);
}

static int recalc_block(gx_grid *g, const gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  gx_area a; a.sheet = 0; a.r1 = r1; a.r2 = r2; a.c1 = c1; a.c2 = c2;
  while (g->sheets[a.sheet] != sh) a.sheet++;
  return gx_grid_recalc_area(g, &a);
}
int gx_grid_fill_series(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int down) {
  gx_u32 line, nlines = down ? (gx_u32)(c2 - c1) + 1 : r2 - r1 + 1, len = down ? r2 - r1 + 1 : (gx_u32)(c2 - c1) + 1, k; int done = 0;
  for (line = 0; line < nlines; line++) {
    gx_u32 r0 = down ? r1 : r1 + line; gx_u16 k0 = down ? (gx_u16)(c1 + line) : c1;
    gx_gcell *a = gx_sheet_cell(sh, r0, k0), *b; double first, step = 1; gx_u32 xf, from = 1;
    if (!a || a->type != GC_NUM) continue;
    first = a->num; xf = a->xf;
    b = len > 1 ? gx_sheet_cell(sh, down ? r0 + 1 : r0, down ? k0 : (gx_u16)(k0 + 1)) : NULL;
    if (b && b->type == GC_NUM) { step = b->num - first; from = 2; }
    for (k = from; k < len; k++) {
      gx_u32 r = down ? r0 + k : r0; gx_u16 c = down ? k0 : (gx_u16)(k0 + k); gx_gcell *x;
      if (gx_grid_set_number(g, sh, r, c, first + step * (double)k)) return GX_E_LIMIT;
      if ((x = gx_sheet_cell(sh, r, c)) != NULL) x->xf = xf;
      done = 1;
    }
  }
  return done ? recalc_block(g, sh, r1, c1, r2, c2) : GX_E_FORMAT;
}

/* ---------- tables ---------- */
static int overlaps(gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, gx_u32 s1, gx_u16 d1, gx_u32 s2, gx_u16 d2) { return !(r2 < s1 || r1 > s2 || c2 < d1 || c1 > d2); }
/* does the block touch a merged cell or a table other than `self`? */
static int taken(const gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, const gx_tbl *self) {
  gx_u32 i;
  for (i = 0; i < sh->nmerges; i++) if (overlaps(r1, c1, r2, c2, sh->merges[i].r1, sh->merges[i].c1, sh->merges[i].r2, sh->merges[i].c2)) return 1;
  for (i = 0; i < sh->ntables; i++) if (&sh->tables[i] != self && overlaps(r1, c1, r2, c2, sh->tables[i].r1, sh->tables[i].c1, sh->tables[i].r2, sh->tables[i].c2)) return 1;
  return 0;
}
gx_tbl *gx_grid_add_table(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int has_header) {
  gx_tbl *np, *t; char name[GX_NAME_LEN]; int i; gx_u16 c;
  if (r2 < r1 || (has_header && r2 == r1) || c2 >= GX_MAX_COLS || r2 + 1 >= GX_MAX_ROWS || sh->ntables >= 64 || taken(sh, r1, c1, r2, c2, NULL)) return NULL;
  if (!has_header) {                                      /* the data moves down and headings go above it */
    if (gx_grid_shift_cells(g, sh, r1, c1, r1, c2, 1, 1)) return NULL;
    r2++;
    for (c = c1; c <= c2; c++) { sprintf(name, "Column%u", (unsigned)(c - c1) + 1); gx_grid_set_string(g, sh, r1, c, name); }
  }
  for (i = 1; ; i++) { sprintf(name, "Table%d", i); if (!gx_grid_table_named(g, name, NULL) && !gx_grid_name(g, name)) break; }
  np = (gx_tbl *)gx_realloc(sh->tables, (sh->ntables + 1) * (gx_u32)sizeof(gx_tbl)); if (!np) return NULL;
  sh->tables = np; t = &np[sh->ntables++]; memset(t, 0, sizeof *t);
  strcpy(t->name, name); t->r1 = r1; t->c1 = c1; t->r2 = r2; t->c2 = c2; t->flags = GX_TB_HEADER | GX_TB_BANDR;
  gx_grid_recalc(g);
  return t;
}
void gx_sheet_remove_table(gx_sheet *sh, gx_tbl *t) {
  gx_u32 i = (gx_u32)(t - sh->tables);
  if (i >= sh->ntables) return;
  memmove(t, t + 1, (sh->ntables - i - 1) * sizeof *t); sh->ntables--;
}
/* The total row: "Total" at the left and SUBTOTAL over the last column (a sum, or a count of text). */
int gx_grid_table_total(gx_grid *g, gx_sheet *sh, gx_tbl *t, int on) {
  gx_u32 row, r; gx_u16 c, c1 = t->c1, c2 = t->c2; char f[48], col[4]; int used = 0, numbers = 0, ep, rc;
  if (!on == !(t->flags & GX_TB_TOTAL)) return GX_OK;
  if (!on) {
    for (c = c1; c <= c2; c++) gx_sheet_clear(sh, t->r2, c);
    t->r2--; t->flags &= (gx_u8)~GX_TB_TOTAL;
    return gx_grid_recalc(g);
  }
  row = t->r2 + 1;
  if (row >= GX_MAX_ROWS) return GX_E_LIMIT;
  for (c = c1; c <= c2; c++) { const gx_gcell *x = gx_sheet_cell(sh, row, c); if (x && x->type != GC_BLANK) used = 1; }
  if (used || taken(sh, row, c1, row, c2, t)) if ((rc = gx_grid_shift_cells(g, sh, row, c1, row, c2, 1, 1))) return rc;
  for (r = GX_TB_DATA(t); r < row; r++) { const gx_gcell *x = gx_sheet_cell(sh, r, c2); if (x && (x->type == GC_NUM || (x->type == GC_FORMULA && x->ctype == GC_NUM))) numbers = 1; }
  gx_col_name(c2, col);
  sprintf(f, "SUBTOTAL(%d,%s%u:%s%u)", numbers ? 109 : 103, col, (unsigned)GX_TB_DATA(t) + 1, col, (unsigned)(row > t->r1 + 1 ? row : row + 1));
  if (c1 != c2) gx_grid_set_string(g, sh, row, c1, "Total");
  if ((rc = gx_grid_set_formula(g, sh, row, c2, f, &ep))) return rc;
  if (numbers) {                                     /* a total shows in the column's number format */
    const gx_gcell *x = gx_sheet_cell(sh, row - 1, c2); gx_u32 xf = x ? x->xf : 0; gx_gcell *y = gx_sheet_touch(sh, row, c2);
    if (y && xf) y->xf = xf;
  }
  t->r2 = row; t->flags |= GX_TB_TOTAL;
  return gx_grid_recalc(g);
}
/* The heading row stays where it is; r2 is the last data row, c1..c2 must still cover part of the old table. */
/* A total row that is still the generated SUBTOTAL follows the new first data row. */
void gx_grid_table_header(gx_grid *g, gx_sheet *sh, gx_tbl *t, int on) {
  static char was[64], col[4]; gx_wbuf w; const gx_gcell *x; unsigned from, to; int fn = 0;
  if (!on == !(t->flags & GX_TB_HEADER)) return;
  from = (unsigned)GX_TB_DATA(t) + 1;
  t->flags ^= GX_TB_HEADER;
  to = (unsigned)GX_TB_DATA(t) + 1;
  if (!(t->flags & GX_TB_TOTAL) || !(x = gx_sheet_cell(sh, t->r2, t->c2)) || x->type != GC_FORMULA) return;
  gx_wb_init(&w); gx_col_name(t->c2, col);
  if (!gx_grid_formula_text(g, x, &w) && w.len < sizeof was) {
    memcpy(was, w.p, w.len); was[w.len] = 0;
    for (fn = 109; fn >= 103; fn -= 6) {
      static char expect[64];
      sprintf(expect, "SUBTOTAL(%d,%s%u:%s%u)", fn, col, from, col, (unsigned)t->r2);
      if (!strcmp(was, expect)) { sprintf(expect, "SUBTOTAL(%d,%s%u:%s%u)", fn, col, to, col, (unsigned)t->r2); gx_grid_set_formula(g, sh, t->r2, t->c2, expect, NULL); break; }
    }
  }
  gx_wb_free(&w);
}
int gx_grid_table_resize(gx_grid *g, gx_sheet *sh, gx_tbl *t, gx_u32 r2, gx_u16 c1, gx_u16 c2) {
  int total = (t->flags & GX_TB_TOTAL) != 0, rc;
  if (r2 <= t->r1 || r2 + 1 >= GX_MAX_ROWS || c2 < c1 || c2 >= GX_MAX_COLS || c2 < t->c1 || c1 > t->c2 || taken(sh, t->r1, c1, r2, c2, t)) return GX_E_FORMAT;
  if (total && (rc = gx_grid_table_total(g, sh, t, 0))) return rc;
  t->r2 = r2; t->c1 = c1; t->c2 = c2;
  if (total) return gx_grid_table_total(g, sh, t, 1);
  return gx_grid_recalc(g);
}

/* ---------- data tools ---------- */
static void shown(const gx_grid *g, const gx_sheet *sh, gx_u32 r, gx_u16 c, char *out, size_t cap) {
  const gx_gcell *x = gx_sheet_cell(sh, r, c); gx_wbuf w; size_t n = 0;
  gx_wb_init(&w);
  if (x && x->type != GC_BLANK && !gx_grid_display(g, sh, x, &w) && !w.err) { n = w.len < cap - 1 ? (size_t)w.len : cap - 1; memcpy(out, w.p, n); }
  out[n] = 0; gx_wb_free(&w);
}
/* do two rows show the same text in the chosen columns? */
static int same_row(const gx_grid *g, const gx_sheet *sh, gx_u32 p, gx_u32 q, gx_u16 c1, gx_u16 c2, const gx_u8 *key) {
  static char a[128], b[128]; gx_u16 c;
  for (c = c1; c <= c2; c++) {
    if (key && !key[c - c1]) continue;
    shown(g, sh, p, c, a, sizeof a); shown(g, sh, q, c, b, sizeof b);
    if (ci_cmp(a, b)) return 0;
  }
  return 1;
}
long gx_grid_remove_dups(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, const gx_u8 *key) {
  gx_u32 r, to = r1, q, removed; gx_u16 c; const gx_tbl *t;
  if (r2 < r1 || c2 < c1) return -1;
  for (r = r1; r <= r2; r++) {
    for (q = r1; q < to && !same_row(g, sh, q, r, c1, c2, key); q++) ;
    if (q < to) continue;
    if (to != r) for (c = c1; c <= c2; c++) if (gx_grid_copy_cell(g, sh, r, c, to, c)) return -1;
    to++;
  }
  removed = r2 + 1 - to;
  if (removed) {
    t = gx_sheet_table_at(sh, r1, c1);
    if (t && t->c1 == c1 && t->c2 == c2) { if (gx_grid_shift_cells(g, sh, to, c1, r2, c2, 1, 0)) return -1; }    /* the table shrinks */
    else for (r = to; r <= r2; r++) for (c = c1; c <= c2; c++) gx_sheet_clear(sh, r, c);
  }
  gx_grid_recalc(g);
  return (long)removed;
}
int gx_grid_filter(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, const gx_merge *crit, int unique, int nohead, gx_u8 *keep) {
  static char head[64], want[64]; gx_ectx e; gx_u32 r, cr, q, s, i; gx_u16 cc, c; gx_u32 first;
  if (r2 <= r1 || c2 < c1 || (crit && crit->r2 <= crit->r1)) return GX_E_FORMAT;
  first = r1 + !nohead;
  memset(&e, 0, sizeof e); e.g = g;
  for (s = 0; s < g->nsheets && g->sheets[s] != sh; s++) ;
  for (r = first; r <= r2; r++) {
    int pass = crit == NULL;
    for (cr = crit ? crit->r1 + 1 : 0; !pass && cr <= crit->r2; cr++) {       /* any condition row, all of its cells */
      pass = 1;
      for (cc = crit->c1; pass && cc <= crit->c2; cc++) {
        gx_val v, k;
        k = cell_value(&e, s, cr, cc);
        if (k.t == V_BLANK) continue;
        shown(g, sh, crit->r1, cc, want, sizeof want);
        for (c = c1; c <= c2; c++) { shown(g, sh, r1, c, head, sizeof head); if (!ci_cmp(head, want)) break; }
        if (c > c2) { pass = 0; break; }
        v = cell_value(&e, s, r, c);
        if (k.t == V_STR && !strchr("<>=", k.s[0]) && strlen(k.s) < sizeof want - 1) {   /* plain text: "begins with" */
          sprintf(want, "%s*", k.s); k = v_str(&e, want);
        }
        pass = gx_criteria(&e, v, k);
      }
    }
    if (pass && unique) for (q = first; q < r; q++) if (keep[q - first] && same_row(g, sh, q, r, c1, c2, NULL)) { pass = 0; break; }
    keep[r - first] = (gx_u8)pass;
  }
  for (i = 0; i < e.narena; i++) gx_free(e.arena[i]);
  gx_free(e.arena);
  return GX_OK;
}
int gx_grid_split(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u32 r2, gx_u16 col, const char *delims, const int *widths, int nw, int dry) {
  static char text[256], part[256]; gx_u32 r; int widest = 0;
  for (r = r1; r <= r2; r++) {
    const gx_gcell *x = gx_sheet_cell(sh, r, col); const char *p; int k = 0; size_t pos = 0, len, xf;
    if (!x || x->type != GC_STR) continue;
    strncpy(text, gx_grid_str(g, x->str), sizeof text - 1); text[sizeof text - 1] = 0; xf = x->xf;
    len = strlen(text); p = text;
    for (;;) {
      size_t n = 0; int last;
      if (delims) {
        if (*p == '"') {                                    /* quoted: delimiters inside are text */
          for (p++; *p && !(*p == '"' && p[1] != '"'); p++) { if (*p == '"') p++; part[n++] = *p; }
          if (*p) p++;
        }
        while (*p && !strchr(delims, *p)) part[n++] = *p++;
        last = !*p;
        if (!last) { if (*p == ' ') while (p[1] == ' ') p++; p++; }
      } else {
        size_t end = k < nw && widths[k] > (int)pos && (size_t)widths[k] < len ? (size_t)widths[k] : len;
        n = end - pos; memcpy(part, text + pos, n); pos = end; last = pos >= len;
      }
      part[n] = 0;
      if (col + k >= GX_MAX_COLS) return -1;
      if (!dry) {
        gx_u16 c = (gx_u16)(col + k); gx_gcell *y; int rc;
        if (part[0] == '=' || part[0] == '\'') rc = gx_grid_set_string(g, sh, r, c, part);
        else rc = gx_grid_set_input(g, sh, r, c, part);
        if (rc) return -1;
        if (!k && (y = gx_sheet_cell(sh, r, c)) != NULL && !y->xf) y->xf = (gx_u32)xf;
      }
      k++;
      if (last) break;
    }
    if (k > widest) widest = k;
  }
  if (!dry && widest) recalc_block(g, sh, r1, col, r2, (gx_u16)(col + widest - 1));
  return widest;
}

/* ---------- data validation ---------- */
enum { DV_WHOLE, DV_DECIMAL, DV_LIST, DV_DATE, DV_TIME, DV_LENGTH, DV_CUSTOM };
static const char *const DVNAME[] = {"whole", "decimal", "list", "date", "time", "length", "custom"};
static int dv_number(int type, const char *s, size_t n, double *out) {
  char b[32]; char *end; long h, m, sec = 0;
  while (n && *s == ' ') { s++; n--; }
  while (n && s[n - 1] == ' ') n--;
  if (!n || n >= sizeof b) return 0;
  memcpy(b, s, n); b[n] = 0;
  if (type == DV_DATE && gx_date_serial(b, out)) return 1;
  if (type == DV_TIME && strchr(b, ':')) {
    h = strtol(b, &end, 10); if (*end != ':') return 0;
    m = strtol(end + 1, &end, 10); if (*end == ':') sec = strtol(end + 1, &end, 10);
    if (*end || h < 0 || h > 23 || m < 0 || m > 59 || sec < 0 || sec > 59) return 0;
    *out = (h * 3600L + m * 60L + sec) / 86400.0; return 1;
  }
  *out = strtod(b, &end); return !*end;
}
/* The condition of a rule without its prompt and message. Returns the type, or -1. */
static int dv_split(const char *rule, char *cond, size_t cap) {
  int t; size_t n = 0; const char *p;
  for (t = 0; t < 7; t++) { n = strlen(DVNAME[t]); if (!strncmp(rule, DVNAME[t], n) && rule[n] == ' ') break; }
  if (t == 7) return -1;
  for (p = rule + n; *p == ' '; p++) ;
  for (n = 0; *p && n < cap - 1; p++) { if (*p == ' ' && (p[1] == '?' || p[1] == '!') && (p[2] == ' ' || !p[2])) break; cond[n++] = *p; }
  while (n && cond[n - 1] == ' ') n--;
  cond[n] = 0;
  return n ? t : -1;
}
/* "a..b", "not a..b", ">=x", "<=x", "<>x", ">x", "<x", "=x". have == NULL: only check the syntax. */
static int dv_range(int type, const char *cond, const double *have) {
  const char *dots; double a, b; int neg = 0, op = 0, hit;
  if (!strncmp(cond, "not ", 4)) { neg = 1; cond += 4; }
  if ((dots = strstr(cond, "..")) != NULL) {
    if (!dv_number(type, cond, (size_t)(dots - cond), &a) || !dv_number(type, dots + 2, strlen(dots + 2), &b)) return -1;
    hit = have && *have >= a && *have <= b;
  } else {
    if (!strncmp(cond, ">=", 2)) { op = 1; cond += 2; }
    else if (!strncmp(cond, "<=", 2)) { op = 2; cond += 2; }
    else if (!strncmp(cond, "<>", 2)) { op = 3; cond += 2; }
    else if (*cond == '>') { op = 4; cond++; }
    else if (*cond == '<') { op = 5; cond++; }
    else if (*cond == '=') cond++;
    else return -1;
    if (!dv_number(type, cond, strlen(cond), &a)) return -1;
    if (!have) return 1;
    hit = op == 1 ? *have >= a : op == 2 ? *have <= a : op == 3 ? *have != a : op == 4 ? *have > a : op == 5 ? *have < a : *have == a;
  }
  return have ? neg ? !hit : hit : 1;
}
gx_dval *gx_sheet_dval_at(const gx_sheet *sh, gx_u32 row, gx_u16 col) {
  gx_u32 i;
  for (i = sh->ndvals; i--;) { gx_dval *v = &sh->dvals[i]; if (row >= v->r1 && row <= v->r2 && col >= v->c1 && col <= v->c2) return v; }
  return NULL;
}
int gx_grid_set_dval(gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, const char *rule) {
  static char cond[80]; gx_dval *np, *v; gx_u32 i, keep; int t, none = !*rule || !strcmp(rule, "any");
  if (r2 < r1 || c2 < c1 || strlen(rule) >= sizeof v->rule) return GX_E_FORMAT;
  if (!none) {
    t = dv_split(rule, cond, sizeof cond);
    if (t < 0 || (t == DV_CUSTOM && (cond[0] != '=' || !cond[1])) || (t != DV_CUSTOM && t != DV_LIST && dv_range(t, cond, NULL) < 0)) return GX_E_FORMAT;
  }
  for (i = 0, keep = 0; i < sh->ndvals; i++) {           /* drop rules wholly inside the new area */
    const gx_dval *o = &sh->dvals[i];
    if (o->r1 >= r1 && o->r2 <= r2 && o->c1 >= c1 && o->c2 <= c2) continue;
    if (none && overlaps(r1, c1, r2, c2, o->r1, o->c1, o->r2, o->c2)) continue;      /* shortcut: clearing part of a rule removes all of it */
    sh->dvals[keep++] = *o;
  }
  sh->ndvals = keep;
  if (none) return GX_OK;
  if (sh->ndvals >= 256) return GX_E_LIMIT;
  np = (gx_dval *)gx_realloc(sh->dvals, (sh->ndvals + 1) * (gx_u32)sizeof(gx_dval)); if (!np) return GX_E_NOMEM;
  sh->dvals = np; v = &np[sh->ndvals++]; memset(v, 0, sizeof *v);
  v->r1 = r1; v->c1 = c1; v->r2 = r2; v->c2 = c2; strcpy(v->rule, rule);
  return GX_OK;
}
#define DV_ROW (GX_MAX_ROWS - 1u)
#define DV_COL (GX_MAX_COLS - 1u)
int gx_grid_dval_ok(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col) {
  static char cond[80], text[128], item[128];
  const gx_dval *v = gx_sheet_dval_at(sh, row, col); const gx_gcell *x = gx_sheet_cell(sh, row, col);
  int t; double d; gx_u8 ct;
  if (!v || !x || x->type == GC_BLANK || (t = dv_split(v->rule, cond, sizeof cond)) < 0) return 1;
  ct = x->type == GC_FORMULA ? x->ctype : x->type;
  d = x->type == GC_FORMULA ? x->cnum : x->num;
  shown(g, sh, row, col, text, sizeof text);
  if (t == DV_CUSTOM) {                                    /* the formula is written for the top left cell of the area */
    gx_gcell *s; int ep, pass = 0; gx_u32 dr = row - v->r1; long dc = (long)col - (long)v->c1;
    if (gx_grid_set_formula(g, sh, DV_ROW, DV_COL, cond + 1, &ep)) return 1;
    gx_grid_move_refs(g, gx_sheet_cell(sh, DV_ROW, DV_COL), (long)dr, dc);
    gx_grid_recalc(g);
    s = gx_sheet_cell(sh, DV_ROW, DV_COL);
    if (s) pass = (s->ctype == GC_BOOL || s->ctype == GC_NUM) && s->cnum != 0;
    gx_sheet_clear(sh, DV_ROW, DV_COL);
    gx_grid_recalc(g);
    return pass;
  }
  if (t == DV_LIST) {
    const char *p = cond; gx_u32 r1, r2, r; gx_u16 c1, c2, c; char *colon, *q, *o; const gx_name *n;
    if (*p == '=') {                                       /* a range on this sheet, or a name */
      const gx_sheet *from = sh;
      strcpy(item, p + 1); colon = strchr(item, ':'); if (colon) *colon = 0;
      if (!colon && (n = gx_grid_name(g, item)) != NULL) { from = g->sheets[n->sheet]; r1 = n->r1; c1 = n->c1; r2 = n->r2; c2 = n->c2; }
      else {
        for (q = o = item; *q; q++) if (*q != '$') *o++ = *q;
        *o = 0;
        if (colon) { for (q = o = colon + 1; *q; q++) if (*q != '$') *o++ = *q; *o = 0; }
        if (gx_grid_parse_ref(item, &r1, &c1) || gx_grid_parse_ref(colon ? colon + 1 : item, &r2, &c2)) return 1; }
      for (r = r1; r <= r2; r++) for (c = c1; c <= c2; c++) { shown(g, from, r, c, item, sizeof item); if (!ci_cmp(item, text)) return 1; }
      return 0;
    }
    for (;;) {
      const char *end = strchr(p, ','); size_t n2 = end ? (size_t)(end - p) : strlen(p);
      while (n2 && *p == ' ') { p++; n2--; }
      while (n2 && p[n2 - 1] == ' ') n2--;
      memcpy(item, p, n2); item[n2] = 0;
      if (!ci_cmp(item, text)) return 1;
      if (!end) return 0;
      p = end + 1;
    }
  }
  if (t == DV_LENGTH) d = (double)strlen(text);
  else if (ct != GC_NUM || (t == DV_WHOLE && d != floor(d))) return 0;
  return dv_range(t, cond, &d) == 1;
}

/* ---------- document properties: the ancillary "meta" chunk ---------- */
static const gx_node *meta_node(const gx_grid *g) { const gx_node *n; for (n = g->c.extras; n; n = n->next) if (!memcmp(n->tag, "meta", 4)) return n; return NULL; }
void gx_grid_get_meta(const gx_grid *g, char *title, char *author) {
  const gx_node *n = meta_node(g); gx_rbuf r;
  title[0] = 0; author[0] = 0;
  if (!n) return;
  gx_rb_init(&r, n->data, n->len);
  if (!gx_rb_pstr(&r, title, 64)) gx_rb_pstr(&r, author, 64);
}
int gx_grid_set_meta(gx_grid *g, const char *title, const char *author) {
  static char skip[256]; gx_node *n = (gx_node *)meta_node(g); gx_wbuf w; gx_rbuf r; int i, rc;
  gx_wb_init(&w); gx_wb_pstr(&w, title); gx_wb_pstr(&w, author);
  if (n) {                                                  /* keep the dates and id that follow */
    gx_rb_init(&r, n->data, n->len);
    gx_rb_pstr(&r, skip, sizeof skip); gx_rb_pstr(&r, skip, sizeof skip);
    if (!r.err) gx_wb_bytes(&w, r.p + r.pos, r.len - r.pos);
  } else {
    for (i = 0; i < 24; i++) gx_wb_u8(&w, 0);               /* created, modified, document id */
    n = gx_node_new("meta", 0);
    if (!n) { gx_wb_free(&w); return GX_E_NOMEM; }
    gx_node_append(&g->c.extras, n);
  }
  rc = w.err ? w.err : gx_node_set(n, w.p, w.len);
  gx_wb_free(&w);
  return rc;
}

/* ---------- highlight rules, column filters, format painter ---------- */
int gx_rules_remove(gx_rules *l, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  gx_rules out; gx_u32 i; int n = 0;
  memset(&out, 0, sizeof out);
  for (i = 0; i < l->n; i++) {
    gx_crule old = l->v[i], p; int k;
    if (!overlaps(r1, c1, r2, c2, old.r1, old.c1, old.r2, old.c2)) { if (gx_rules_add(&out, &old)) goto full; continue; }
    n++;
    for (k = 0; k < 4; k++) {                               /* what is above, below, left and right of the block */
      p = old;
      if (k == 0) { if (old.r1 >= r1) continue; p.r2 = r1 - 1; }
      else if (k == 1) { if (old.r2 <= r2) continue; p.r1 = r2 + 1; }
      else {
        if (p.r1 < r1) p.r1 = r1;
        if (p.r2 > r2) p.r2 = r2;
        if (k == 2) { if (old.c1 >= c1) continue; p.c2 = (gx_u16)(c1 - 1); }
        else { if (old.c2 <= c2) continue; p.c1 = (gx_u16)(c2 + 1); }
      }
      if (gx_rules_add(&out, &p)) goto full;
    }
  }
  gx_free(l->v); *l = out;
  return n;
full:
  gx_free(out.v);
  return -1;
}
/* A row shows if it passes every column's conditions. Rows the user hid stay hidden. */
int gx_grid_apply_filters(gx_grid *g, gx_sheet *sh) {
  gx_u32 r, i, first, last;
  if (!sh->filt.n) return GX_OK;
  first = sh->filt.v[0].r1 + (sh->filt.v[0].fg ? 0u : 1u); last = sh->filt.v[0].r2;
  if (last >= sh->nrowh) {
    gx_u16 *np = (gx_u16 *)gx_realloc(sh->rowh, (last + 1) * 2u);
    if (!np) return GX_E_NOMEM;
    memset(np + sh->nrowh, 0, (size_t)(last + 1 - sh->nrowh) * 2); sh->rowh = np; sh->nrowh = last + 1;
  }
  for (r = first; r <= last; r++) {
    int pass = 1;
    if ((sh->rowh[r] & (GX_HIDDEN | GX_FILTERED)) == GX_HIDDEN) continue;
    {                                                       /* conditions of one column sit together: AND, or OR where marked */
      int group = 1;
      for (i = 0; pass && i < sh->filt.n; i++) {
        const gx_crule *f = &sh->filt.v[i];
        if (i && (f->bg & GX_FILT_OR) && f->c1 == sh->filt.v[i - 1].c1) group |= gx_grid_test(g, sh, r, f->c1, f->op, f->a, f->b);
        else { pass = group; if (pass) group = gx_grid_test(g, sh, r, f->c1, f->op, f->a, f->b); }
      }
      pass = pass && group;
    }
    if (pass) sh->rowh[r] &= (gx_u16)~(GX_HIDDEN | GX_FILTERED); else sh->rowh[r] |= GX_HIDDEN | GX_FILTERED;
  }
  return GX_OK;
}
int gx_grid_clear_filters(gx_sheet *sh) {
  gx_u32 r; int n = 0;
  for (r = 0; r < sh->nrowh; r++) if (sh->rowh[r] & GX_FILTERED) sh->rowh[r] &= (gx_u16)~(GX_HIDDEN | GX_FILTERED), n++;
  sh->filt.n = 0;
  return n;
}
int gx_grid_paint(gx_grid *g, gx_sheet *sh, const gx_u32 *xf, gx_u32 srows, gx_u32 scols, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  gx_u32 r; gx_u16 c;
  if (!srows || !scols || r2 < r1 || c2 < c1 || r2 >= GX_MAX_ROWS || c2 >= GX_MAX_COLS) return GX_E_FORMAT;
  for (r = r1; r <= r2; r++) for (c = c1; c <= c2; c++) {
    gx_u32 v = xf[((r - r1) % srows) * scols + (c - c1) % scols];
    gx_gcell *x = gx_sheet_cell(sh, r, c);
    if (v >= g->nxfs) v = 0;
    if (!x && !v) continue;
    if (!x && !(x = gx_sheet_touch(sh, r, c))) return GX_E_LIMIT;
    x->xf = v;
  }
  return GX_OK;
}

void gx_brush_free(gx_brush *b) {
  gx_free(b->xf); gx_free(b->merges); gx_free(b->cond.v);
  memset(b, 0, sizeof *b);
}
int gx_grid_brush_take(const gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, gx_brush *b) {
  gx_u32 r, i, k = 0; gx_u16 c;
  if (r2 < r1 || c2 < c1 || r2 >= GX_MAX_ROWS || c2 >= GX_MAX_COLS) return GX_E_FORMAT;
  gx_brush_free(b);
  b->rows = r2 - r1 + 1; b->cols = (gx_u32)(c2 - c1) + 1;
  b->xf = (gx_u32 *)gx_alloc(b->rows * b->cols * (gx_u32)sizeof(gx_u32));
  if (!b->xf || (sh->nmerges && !(b->merges = (gx_merge *)gx_alloc(sh->nmerges * (gx_u32)sizeof(gx_merge))))) { gx_brush_free(b); return GX_E_NOMEM; }
  for (r = r1; r <= r2; r++) for (c = c1; c <= c2; c++) { const gx_gcell *x = gx_sheet_cell(sh, r, c); b->xf[k++] = x ? x->xf : 0; }
  for (i = 0; i < sh->nmerges; i++) {                       /* only blocks wholly inside */
    gx_merge m = sh->merges[i];
    if (m.r1 < r1 || m.r2 > r2 || m.c1 < c1 || m.c2 > c2) continue;
    m.r1 -= r1; m.r2 -= r1; m.c1 = (gx_u16)(m.c1 - c1); m.c2 = (gx_u16)(m.c2 - c1);
    b->merges[b->nmerges++] = m;
  }
  for (i = 0; i < sh->cond.n; i++) {                        /* each rule, cut to the block */
    gx_crule p = sh->cond.v[i];
    if (!overlaps(r1, c1, r2, c2, p.r1, p.c1, p.r2, p.c2)) continue;
    p.r1 = p.r1 > r1 ? p.r1 - r1 : 0; p.r2 = (p.r2 < r2 ? p.r2 : r2) - r1;
    p.c1 = (gx_u16)(p.c1 > c1 ? p.c1 - c1 : 0); p.c2 = (gx_u16)((p.c2 < c2 ? p.c2 : c2) - c1);
    if (gx_rules_add(&b->cond, &p)) { gx_brush_free(b); return GX_E_NOMEM; }
  }
  return GX_OK;
}
static int in_table(const gx_sheet *sh, const gx_merge *m) {
  gx_u32 i;
  for (i = 0; i < sh->ntables; i++) { const gx_tbl *t = &sh->tables[i]; if (overlaps(m->r1, m->c1, m->r2, m->c2, t->r1, t->c1, t->r2, t->c2)) return 1; }
  return 0;
}
int gx_grid_brush_paint(gx_grid *g, gx_sheet *sh, const gx_brush *b, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  gx_u32 i, tr, tc; int rc;
  if (!b->xf) return GX_E_FORMAT;
  if ((rc = gx_grid_paint(g, sh, b->xf, b->rows, b->cols, r1, c1, r2, c2))) return rc;
  gx_grid_unmerge(sh, r1, c1, r2, c2);
  for (tr = r1; tr <= r2; tr += b->rows) for (tc = c1; tc <= c2; tc += b->cols) for (i = 0; i < b->nmerges; i++) {
    gx_merge m = b->merges[i];
    m.r1 += tr; m.r2 += tr; m.c1 = (gx_u16)(m.c1 + tc); m.c2 = (gx_u16)(m.c2 + tc);
    if (m.r2 > r2 || m.c2 > c2 || in_table(sh, &m)) continue;
    if ((rc = gx_grid_set_merge(sh, m.r1, m.c1, m.r2, m.c2))) return rc;
  }
  if (gx_rules_remove(&sh->cond, r1, c1, r2, c2) < 0) return GX_E_LIMIT;
  for (i = 0; i < b->cond.n; i++) {
    const gx_crule *f = &b->cond.v[i];
    int all_r = f->r1 == 0 && f->r2 + 1 == b->rows, all_c = f->c1 == 0 && (gx_u32)f->c2 + 1 == b->cols;   /* one long rule, not one per repeat */
    for (tr = r1; tr <= r2; tr += b->rows) {
      for (tc = c1; tc <= c2; tc += b->cols) {
        gx_crule p = *f;
        p.r1 = tr + f->r1; p.r2 = all_r ? r2 : tr + f->r2; p.c1 = (gx_u16)(tc + f->c1); p.c2 = (gx_u16)(all_c ? c2 : tc + f->c2);
        if (p.r1 <= r2 && p.c1 <= c2) {
          if (p.r2 > r2) p.r2 = r2;
          if (p.c2 > c2) p.c2 = c2;
          if ((rc = gx_rules_add(&sh->cond, &p))) return rc;
        }
        if (all_c) break;
      }
      if (all_r) break;
    }
  }
  return GX_OK;
}
