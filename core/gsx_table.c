/* Table editing, list numbers and counts for GSX-Write. A merged cell keeps the cells it covers (flag bit 0),
 * so their text comes back when it is split. */
#include "gsx_doc.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static gx_u32 span(const gx_cell *c) { return c->colspan ? c->colspan : 1u; }
static gx_u32 rspan(const gx_cell *c) { return c->rowspan ? c->rowspan : 1u; }

static int new_cell(gx_wdoc *d, gx_cell *ce) {
  gx_story *s = gx_common_new_story(&d->c, 1);
  memset(ce, 0, sizeof *ce); if (!s) return GX_E_NOMEM;
  ce->story_oid = s->oid; ce->colspan = 1; ce->rowspan = 1; return GX_OK;
}

gx_u32 gx_table_anchor(const gx_table *t, gx_u32 idx) {
  gx_u32 r = idx / t->cols, c = idx % t->cols, ar, ac;
  if (!(t->cells[idx].flags & 1)) return idx;
  for (ar = r + 1; ar-- > 0;) for (ac = c + 1; ac-- > 0;) {
    const gx_cell *a = &t->cells[ar * t->cols + ac];
    if (!(a->flags & 1) && ar + rspan(a) > r && ac + span(a) > c) return ar * t->cols + ac;
  }
  return idx;
}

int gx_table_insert_row(gx_wdoc *d, gx_table *t, gx_u32 at) {
  gx_cell *cells; gx_u16 *rowh; gx_u8 *fl; gx_u32 c, r, cols = t->cols;
  if (at > t->rows || t->rows >= 1000) return GX_E_LIMIT;
  cells = (gx_cell *)gx_alloc((t->rows + 1) * cols * (gx_u32)sizeof(gx_cell)); rowh = (gx_u16 *)gx_alloc((t->rows + 1) * 2u); fl = (gx_u8 *)gx_alloc(t->rows + 1);
  if (!cells || !rowh || !fl) goto fail;
  for (c = 0; c < cols; c++) if (new_cell(d, &cells[at * cols + c])) goto fail;
  for (r = 0; r < at; r++) for (c = 0; c < cols; c++) {              /* a merge that reaches past the new row grows */
    gx_cell *ce = &t->cells[r * cols + c]; gx_u32 k;
    if (!(ce->flags & 1) && r + rspan(ce) > at) { ce->rowspan++; for (k = c; k < c + span(ce) && k < cols; k++) cells[at * cols + k].flags |= 1; }
  }
  memcpy(cells, t->cells, at * cols * sizeof(gx_cell)); memcpy(cells + (at + 1) * cols, t->cells + at * cols, (t->rows - at) * cols * sizeof(gx_cell));
  memcpy(rowh, t->rowh, at * 2u); memcpy(rowh + at + 1, t->rowh + at, (t->rows - at) * 2u);
  memcpy(fl, t->rowflags, at); memcpy(fl + at + 1, t->rowflags + at, t->rows - at);
  gx_free(t->cells); gx_free(t->rowh); gx_free(t->rowflags); t->cells = cells; t->rowh = rowh; t->rowflags = fl; t->rows++;
  return GX_OK;
fail:
  gx_free(cells); gx_free(rowh); gx_free(fl); return GX_E_NOMEM;
}

int gx_table_delete_row(gx_table *t, gx_u32 r) {
  gx_u32 c, i, cols = t->cols;
  if (r >= t->rows || t->rows < 2) return GX_E_LIMIT;
  for (i = 0; i < r * cols; i++) if (!(t->cells[i].flags & 1) && i / cols + rspan(&t->cells[i]) > r) t->cells[i].rowspan--;
  for (c = 0; c < cols; c++) {
    gx_cell *ce = &t->cells[r * cols + c];
    if (!(ce->flags & 1) && rspan(ce) > 1) {                          /* the merge starts here: move it down a row */
      gx_cell *below = &t->cells[(r + 1) * cols + c]; below->flags &= (gx_u8)~1; below->colspan = ce->colspan; below->rowspan = (gx_u16)(rspan(ce) - 1);
    }
    gx_props_free(&ce->props);
  }
  memmove(t->cells + r * cols, t->cells + (r + 1) * cols, (t->rows - r - 1) * cols * sizeof(gx_cell));
  memmove(t->rowh + r, t->rowh + r + 1, (t->rows - r - 1) * 2u); memmove(t->rowflags + r, t->rowflags + r + 1, t->rows - r - 1);
  t->rows--; return GX_OK;
}

int gx_table_insert_col(gx_wdoc *d, gx_table *t, gx_u32 at) {
  gx_cell *cells; gx_u16 *colw; gx_u32 r, c, n = t->cols + 1;
  if (at > t->cols || t->cols >= 63) return GX_E_LIMIT;
  cells = (gx_cell *)gx_alloc(t->rows * n * (gx_u32)sizeof(gx_cell)); colw = (gx_u16 *)gx_alloc(n * 2u);
  if (!cells || !colw) goto fail;
  for (r = 0; r < t->rows; r++) if (new_cell(d, &cells[r * n + at])) goto fail;
  for (r = 0; r < t->rows; r++) for (c = 0; c < at; c++) {
    gx_cell *ce = &t->cells[r * t->cols + c]; gx_u32 k;
    if (!(ce->flags & 1) && c + span(ce) > at) { ce->colspan++; for (k = r; k < r + rspan(ce) && k < t->rows; k++) cells[k * n + at].flags |= 1; }
  }
  for (r = 0; r < t->rows; r++) for (c = 0; c < t->cols; c++) cells[r * n + c + (c >= at)] = t->cells[r * t->cols + c];
  for (c = 0; c < t->cols; c++) colw[c + (c >= at)] = t->colw[c];
  colw[at] = t->colw[at < t->cols ? at : t->cols - 1];
  gx_free(t->cells); gx_free(t->colw); t->cells = cells; t->colw = colw; t->cols = n;
  return GX_OK;
fail:
  gx_free(cells); gx_free(colw); return GX_E_NOMEM;
}

int gx_table_delete_col(gx_table *t, gx_u32 col) {
  gx_u32 r, c, o = 0;
  if (col >= t->cols || t->cols < 2) return GX_E_LIMIT;
  for (r = 0; r < t->rows; r++) {
    for (c = 0; c < col; c++) { gx_cell *ce = &t->cells[r * t->cols + c]; if (!(ce->flags & 1) && c + span(ce) > col) ce->colspan--; }
    { gx_cell *ce = &t->cells[r * t->cols + col];
      if (!(ce->flags & 1) && span(ce) > 1) { gx_cell *next = ce + 1; next->flags &= (gx_u8)~1; next->colspan = (gx_u16)(span(ce) - 1); next->rowspan = ce->rowspan; } }
  }
  for (r = 0; r < t->rows; r++) for (c = 0; c < t->cols; c++) {
    if (c == col) { gx_props_free(&t->cells[r * t->cols + c].props); continue; }
    t->cells[o++] = t->cells[r * t->cols + c];
  }
  memmove(t->colw + col, t->colw + col + 1, (t->cols - col - 1) * 2u);
  t->cols--; return GX_OK;
}

int gx_table_merge_right(gx_table *t, gx_u32 idx) {
  gx_cell *a, *b; gx_u32 c, k;
  if (idx >= t->rows * t->cols) return GX_E_FORMAT;
  a = &t->cells[idx]; c = idx % t->cols;
  if ((a->flags & 1) || rspan(a) != 1 || c + span(a) >= t->cols) return GX_E_LIMIT;
  b = &t->cells[idx + span(a)];
  if ((b->flags & 1) || rspan(b) != 1) return GX_E_LIMIT;
  k = span(b); b->flags |= 1; b->colspan = 1; a->colspan = (gx_u16)(span(a) + k);
  return GX_OK;
}

int gx_table_split(gx_table *t, gx_u32 idx) {
  gx_cell *a; gx_u32 k;
  if (idx >= t->rows * t->cols) return GX_E_FORMAT;
  a = &t->cells[idx];
  if ((a->flags & 1) || span(a) < 2 || rspan(a) != 1) return GX_E_LIMIT;
  for (k = 1; k < span(a); k++) t->cells[idx + k].flags &= (gx_u8)~1;
  a->colspan = 1; return GX_OK;
}

/* Would deleting row (by_row) or column lose typed text? */
int gx_table_has_text(const gx_wdoc *d, const gx_table *t, gx_u32 row, gx_u32 col, int by_row) {
  gx_u32 k, n = by_row ? t->cols : t->rows;
  for (k = 0; k < n; k++) {
    const gx_story *s = gx_common_find_story(&d->c, t->cells[by_row ? row * t->cols + k : k * t->cols + col].story_oid);
    if (s && s->tlen > 1) return 1;
  }
  return 0;
}

gx_table *gx_wdoc_table_at(const gx_wdoc *d, gx_u32 off) {
  const gx_story *s = d->body; gx_u32 start = 0, p = gx_story_par_index(s, off, &start); gx_rbuf r;
  if (s->pars[p].len != 2 || s->text[start] != GM_OBJECT) return NULL;
  { gx_u32 mi = gx_story_marker_index(s, start); gx_rb_init(&r, s->marks[mi].data, s->marks[mi].len); }
  return gx_wdoc_find_table(d, gx_rb_u32(&r));
}

/* Counts the numbered paragraphs of the same level directly above; deeper levels are skipped, anything else ends it. */
gx_u32 gx_story_list_number(const gx_common *c, const gx_story *s, gx_u32 off) {
  gx_eff e; gx_u32 start = 0, n = 1; gx_u8 level, kind;
  gx_story_par_index(s, off, &start);
  gx_eff_par(c, s, start, &e);
  if (e.list != GL_NUMBER && e.list != GL_OUTLINE) return 0;
  kind = e.list; level = e.level;
  while (start > 0) {
    gx_u32 prev = 0; gx_story_par_index(s, start - 1, &prev); gx_eff_par(c, s, prev, &e);
    start = prev;
    if (!e.list || e.level < level) break;
    if (e.level > level) continue;
    if (e.list != kind) break;
    n++;
  }
  return n;
}

void gx_list_marker(const gx_common *c, const gx_story *s, gx_u32 off, char *out) {
  static const char bullet[3] = { (char)0xA5, 'o', (char)0xD0 };   /* Mac Roman bullet, o, dash */
  gx_eff e; gx_u32 start = 0, at[9]; int level, want, k;
  out[0] = 0;
  gx_story_par_index(s, off, &start);
  gx_eff_par(c, s, start, &e);
  level = e.level;
  if (e.list == GL_BULLET) { out[0] = bullet[level % 3]; out[1] = 0; }
  else if (e.list == GL_NUMBER) {                        /* 1. a. i. and round again */
    gx_page_label(gx_story_list_number(c, s, start), level % 3 == 0 ? GN_ARABIC : level % 3 == 1 ? GN_LOWER : GN_ROMAN_LOWER, out);
    strcat(out, ".");
  } else if (e.list == GL_OUTLINE) {                     /* each level's number, from the nearest paragraph at that level */
    for (k = 0; k < 9; k++) at[k] = 0xFFFFFFFFUL;
    at[level] = start; want = level - 1;
    while (want >= 0 && start > 0) {
      gx_story_par_index(s, start - 1, &start);
      gx_eff_par(c, s, start, &e);
      if (e.list != GL_OUTLINE) break;
      if (e.level <= want) { at[e.level] = start; want = e.level - 1; }
    }
    for (k = 0; k <= level; k++) sprintf(out + strlen(out), "%lu.", at[k] == 0xFFFFFFFFUL ? 1UL : (unsigned long)gx_story_list_number(c, s, at[k]));
  }
}

static int list_apply(const gx_common *c, gx_story *s, gx_u32 lo, gx_u32 hi, int kind, int dir) {
  gx_u32 off = lo, st = 0, p; gx_eff e; gx_u8 v[2]; int n = 0, lv;
  do {
    p = gx_story_par_index(s, off, &st);
    gx_eff_par(c, s, st, &e);
    lv = e.list ? e.level + dir : 0;
    if (!dir ? kind || e.list : e.list && lv >= 0 && lv <= 8) {
      v[0] = (gx_u8)(dir ? e.list : kind); v[1] = (gx_u8)lv;
      if (gx_story_par_prop(s, st, GP_LIST, v[0] ? v : NULL, v[0] ? 2 : 0) != GX_OK) break;
      if (n++) gx_story_undo_join(s);
    }
    off = st + s->pars[p].len;
  } while (off < hi && off < s->tlen);
  return n;
}
int gx_story_set_list(const gx_common *c, gx_story *s, gx_u32 lo, gx_u32 hi, int kind) { return list_apply(c, s, lo, hi, kind, 0); }
int gx_story_list_level(const gx_common *c, gx_story *s, gx_u32 lo, gx_u32 hi, int dir) { return list_apply(c, s, lo, hi, 0, dir); }

void gx_wdoc_counts(const gx_wdoc *d, gx_u32 *words, gx_u32 *chars, gx_u32 *pars) {
  gx_u32 i, k, w = 0, ch = 0, p = 0;
  for (i = 0; i < d->c.nstories; i++) {
    const gx_story *s = d->c.stories[i]; int in = 0, any = 0;
    if (s->role > 1) continue;                                       /* body and cells */
    for (k = 0; k < s->tlen; k++) {
      gx_u8 b = s->text[k];
      if (b == GM_CR || b == 9 || b == 0x0B || b == 0x0C || b == ' ') {
        in = 0;
        if (b == ' ') ch++;
        if (b == GM_CR) { p += (gx_u32)any; any = 0; }
      } else if (!gx_is_marker(b)) { if (!in) w++; in = 1; any = 1; ch++; }
    }
  }
  *words = w; *chars = ch; *pars = p;
}

/* ---- sorting rows, deleting single cells ------------------------------------------------ */
static gx_u32 header_rows(const gx_table *t) { gx_u32 r = 0; while (r < t->rows && (t->rowflags[r] & GX_ROW_HEADER)) r++; return r; }

static int cell_compare(const gx_wdoc *d, const gx_table *t, gx_u32 a, gx_u32 b) {
  const gx_story *x = gx_common_find_story(&d->c, t->cells[a].story_oid), *y = gx_common_find_story(&d->c, t->cells[b].story_oid);
  return gx_text_compare(x ? x->text : NULL, x ? x->tlen - 1 : 0, y ? y->text : NULL, y ? y->tlen - 1 : 0);
}

int gx_table_sort_rows(gx_wdoc *d, gx_table *t, gx_u32 col, int descending) {
  gx_u32 r, j, cols = t->cols, top = header_rows(t);
  gx_cell *row;
  if (col >= cols || top + 2 > t->rows) return GX_E_FORMAT;
  for (r = 0; r < t->rows * cols; r++) if (rspan(&t->cells[r]) > 1) return GX_E_FORMAT;   /* rows tied by a merge cannot move */
  row = (gx_cell *)gx_alloc(cols * (gx_u32)sizeof(gx_cell));
  if (!row) return GX_E_NOMEM;
  for (r = top + 1; r < t->rows; r++) {                          /* stable insertion sort, rows in place */
    for (j = r; j > top; j--) {
      int c = cell_compare(d, t, (j - 1) * cols + col, j * cols + col); gx_u16 h; gx_u8 f;
      if (descending ? c >= 0 : c <= 0) break;
      memcpy(row, t->cells + (j - 1) * cols, cols * sizeof(gx_cell));
      memcpy(t->cells + (j - 1) * cols, t->cells + j * cols, cols * sizeof(gx_cell));
      memcpy(t->cells + j * cols, row, cols * sizeof(gx_cell));
      h = t->rowh[j - 1]; t->rowh[j - 1] = t->rowh[j]; t->rowh[j] = h;
      f = t->rowflags[j - 1]; t->rowflags[j - 1] = t->rowflags[j]; t->rowflags[j] = f;
    }
  }
  gx_free(row); return GX_OK;
}

int gx_table_delete_cell(gx_wdoc *d, gx_table *t, gx_u32 idx, int up) {
  gx_u32 r = idx / t->cols, c = idx % t->cols, i, n = up ? t->rows - r : t->cols - c, step = up ? t->cols : 1u;
  gx_cell gone; gx_story *s;
  if (idx >= t->rows * t->cols) return GX_E_FORMAT;
  for (i = 0; i < n; i++) { const gx_cell *x = &t->cells[idx + i * step]; if ((x->flags & 1) || span(x) > 1 || rspan(x) > 1) return GX_E_LIMIT; }
  gone = t->cells[idx];
  for (i = 0; i + 1 < n; i++) t->cells[idx + i * step] = t->cells[idx + (i + 1) * step];
  s = gx_common_find_story(&d->c, gone.story_oid);
  if (s && s->tlen > 1) gx_story_delete(s, 0, s->tlen - 1);
  gx_props_free(&gone.props); memset(&gone.props, 0, sizeof gone.props);
  t->cells[idx + (n - 1) * step] = gone;
  return GX_OK;
}

/* ---- table styles: entries of kind GS_TABLE; a table names one by id (0 = none) ------------ */
static int prop_color(gx_props *p, gx_u8 id, int color) {
  gx_u8 v = (gx_u8)color;
  if (color < 0) { gx_props_del(p, id); return GX_OK; }
  return gx_props_set(p, id, &v, 1);
}
int gx_table_style_id(const gx_wdoc *d, const char *name) {
  gx_u32 i;
  for (i = 0; i < d->c.nstyles; i++) if (d->c.styles[i].kind == GS_TABLE && !strcmp(d->c.styles[i].name, name)) return d->c.styles[i].id;
  return -1;
}
int gx_table_set_style(gx_wdoc *d, const char *name, int head, int band, int flags) {
  int id = gx_table_style_id(d, name); gx_style *st; gx_u8 f = (gx_u8)flags;
  if (id < 0 || !(st = gx_common_style(&d->c, (gx_u8)id))) return GX_E_FORMAT;
  if (prop_color(&st->props, GP_SHADING, head) || prop_color(&st->props, GP_TBL_BAND, band) || gx_props_set(&st->props, GP_TBL_FLAGS, &f, 1)) return GX_E_NOMEM;
  return GX_OK;
}
int gx_table_new_style(gx_wdoc *d, const char *name, int head, int band, int flags) {
  int id;
  if (!*name || gx_table_style_id(d, name) >= 0) return -1;
  id = gx_common_add_style(&d->c, GS_TABLE, name, 255);
  if (id < 0 || gx_table_set_style(d, name, head, band, flags)) return -1;
  return id;
}
int gx_table_delete_style(gx_wdoc *d, const char *name) {
  int id = gx_table_style_id(d, name); gx_u32 i;
  if (id < 0) return GX_E_FORMAT;
  for (i = 0; i < d->ntables; i++) if (d->tables[i]->style == (gx_u8)id) d->tables[i]->style = 0;
  return gx_common_remove_style(&d->c, (gx_u8)id);
}
void gx_table_builtin_styles(gx_wdoc *d) {
  int gray = gx_common_add_color(&d->c, 0x0777), yellow = gx_common_add_color(&d->c, 0x0FF7);
  gx_table_new_style(d, "Plain", -1, -1, 0);
  gx_table_new_style(d, "Header", gray, -1, GTS_HEAVY_HEAD);
  gx_table_new_style(d, "Banded", gray, yellow, GTS_HEAVY_HEAD);
  gx_table_new_style(d, "Open", -1, -1, GTS_HEAVY_HEAD | GTS_NO_BORDERS);
}
static const gx_style *table_style(const gx_wdoc *d, const gx_table *t) {
  const gx_style *st = t->style ? gx_common_style(&d->c, t->style) : NULL;
  return st && st->kind == GS_TABLE ? st : NULL;
}
int gx_table_cell_shade(const gx_wdoc *d, const gx_table *t, gx_u32 idx) {
  int own = gx_props_u8(&t->cells[idx].props, GP_SHADING, 255); const gx_style *st = table_style(d, t); gx_u32 r = idx / t->cols;
  if (own != 255 || !st) return own;
  if (!r) return gx_props_u8(&st->props, GP_SHADING, 255);
  return r & 1 ? 255 : gx_props_u8(&st->props, GP_TBL_BAND, 255);
}
int gx_table_style_flags(const gx_wdoc *d, const gx_table *t) {
  const gx_style *st = table_style(d, t);
  return st ? gx_props_u8(&st->props, GP_TBL_FLAGS, 0) : 0;
}
