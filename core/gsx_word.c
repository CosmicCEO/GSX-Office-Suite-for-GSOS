#include "gsx_doc.h"
#include <string.h>

static void put16(gx_props *p, gx_u8 id, gx_u16 v) { gx_u8 b[2]; b[0] = (gx_u8)(v & 255); b[1] = (gx_u8)(v >> 8); gx_props_set(p, id, b, 2); }
static void put8(gx_props *p, gx_u8 id, gx_u8 v) { gx_props_set(p, id, &v, 1); }

gx_wdoc *gx_wdoc_new(void) {
  gx_wdoc *d = (gx_wdoc *)gx_alloc(sizeof(gx_wdoc)); int st;
  if (!d) return NULL;
  gx_common_init(&d->c, GFAM_WORD);
  gx_common_add_font(&d->c, "Times"); gx_common_add_font(&d->c, "Helvetica"); gx_common_add_font(&d->c, "Courier");
  gx_common_add_color(&d->c, 0x0000); gx_common_add_color(&d->c, 0x0FFF);
  st = gx_common_add_style(&d->c, GS_PARA, "Normal", 255);
  put8(&d->c.styles[st].props, GP_FONT, 0); put16(&d->c.styles[st].props, GP_SIZE, 96); put8(&d->c.styles[st].props, GP_ALIGN, GA_LEFT);
  st = gx_common_add_style(&d->c, GS_PARA, "Heading 1", 0);
  put8(&d->c.styles[st].props, GP_FONT, 1); put16(&d->c.styles[st].props, GP_SIZE, 128); put8(&d->c.styles[st].props, GP_FACE, GF_BOLD);
  put16(&d->c.styles[st].props, GP_SPACE_BEFORE, 96); put16(&d->c.styles[st].props, GP_SPACE_AFTER, 48);
  st = gx_common_add_style(&d->c, GS_PARA, "Heading 2", 0);
  put8(&d->c.styles[st].props, GP_FONT, 1); put16(&d->c.styles[st].props, GP_SIZE, 112); put8(&d->c.styles[st].props, GP_FACE, GF_BOLD);
  put16(&d->c.styles[st].props, GP_SPACE_BEFORE, 64); put16(&d->c.styles[st].props, GP_SPACE_AFTER, 32);
  st = gx_common_add_style(&d->c, GS_PARA, "Title", 0);
  put8(&d->c.styles[st].props, GP_FONT, 1); put16(&d->c.styles[st].props, GP_SIZE, 192); put8(&d->c.styles[st].props, GP_ALIGN, GA_CENTER);
  st = gx_common_add_style(&d->c, GS_CHAR, "Strong", 255); put8(&d->c.styles[st].props, GP_FACE, GF_BOLD);
  st = gx_common_add_style(&d->c, GS_CHAR, "Emphasis", 255); put8(&d->c.styles[st].props, GP_FACE, GF_ITALIC);
  d->body = gx_common_new_story(&d->c, 0);
  d->sect.present = 1; d->sect.pagew = 4896; d->sect.pageh = 6336;
  d->sect.mt = d->sect.mb = d->sect.ml = d->sect.mr = 576; d->sect.columns = 1;
  if (!d->body) { gx_wdoc_free(d); return NULL; }
  return d;
}
static void table_free(gx_table *t) {
  gx_u32 i;
  if (!t) return;
  for (i = 0; i < t->rows * t->cols; i++) gx_props_free(&t->cells[i].props);
  gx_free(t->colw); gx_free(t->rowflags); gx_free(t->rowh); gx_free(t->cells); gx_node_free_list(t->extras); gx_free(t);
}
void gx_wdoc_free(gx_wdoc *d) {
  gx_u32 i;
  if (!d) return;
  for (i = 0; i < d->ntables; i++) table_free(d->tables[i]);
  gx_free(d->tables); gx_common_free(&d->c); gx_free(d);
}
gx_table *gx_wdoc_find_table(const gx_wdoc *d, gx_u32 oid) {
  gx_u32 i; for (i = 0; i < d->ntables; i++) if (d->tables[i]->oid == oid) return d->tables[i];
  return NULL;
}
static gx_table *table_alloc(gx_u32 rows, gx_u32 cols) {
  gx_table *t;
  if (!rows || !cols || rows > 65535 || cols > 255) return NULL;
  t = (gx_table *)gx_alloc(sizeof *t); if (!t) return NULL;
  t->rows = rows; t->cols = cols;
  t->colw = (gx_u16 *)gx_alloc(cols * 2u); t->rowflags = (gx_u8 *)gx_alloc(rows); t->rowh = (gx_u16 *)gx_alloc(rows * 2u);
  t->cells = (gx_cell *)gx_alloc(rows * cols * (gx_u32)sizeof(gx_cell));
  if (!t->colw || !t->rowflags || !t->rowh || !t->cells) { table_free(t); return NULL; }
  return t;
}
gx_table *gx_wdoc_insert_table(gx_wdoc *d, gx_u32 off, gx_u32 rows, gx_u32 cols) {
  gx_story *b = d->body; gx_table *t, **nt; gx_u32 ps, i, avail;
  gx_u8 cr = GM_CR; gx_wbuf pw;
  t = table_alloc(rows, cols); if (!t) return NULL;
  t->oid = gx_common_new_oid(&d->c);
  avail = d->sect.pagew > d->sect.ml + d->sect.mr ? (gx_u32)(d->sect.pagew - d->sect.ml - d->sect.mr) : 4000;
  for (i = 0; i < cols; i++) t->colw[i] = (gx_u16)(avail / cols);
  for (i = 0; i < rows * cols; i++) {
    gx_story *cs = gx_common_new_story(&d->c, 1);
    if (!cs) { table_free(t); return NULL; }
    t->cells[i].story_oid = cs->oid; t->cells[i].colspan = 1; t->cells[i].rowspan = 1;
  }
  nt = (gx_table **)gx_realloc(d->tables, (d->ntables + 1) * (gx_u32)sizeof(gx_table *));
  if (!nt) { table_free(t); return NULL; }
  d->tables = nt;
  if (off > b->tlen - 1) off = b->tlen - 1;
  gx_story_par_index(b, off, &ps);
  if (off != ps) { if (gx_story_insert(b, off, &cr, 1)) { table_free(t); return NULL; } off++; }
  if (gx_story_insert(b, off, &cr, 1)) { table_free(t); return NULL; }
  gx_wb_init(&pw); gx_wb_u32(&pw, t->oid);
  if (gx_story_insert_marker(b, off, GM_OBJECT, pw.p, pw.len)) { gx_wb_free(&pw); table_free(t); return NULL; }
  gx_wb_free(&pw);
  d->tables[d->ntables++] = t; return t;
}

/* ---------- save ---------- */
static gx_u32 compute_features(const gx_wdoc *d) {
  gx_u32 f = 0, i, k;
  if (d->ntables) f |= GFT_TABLES;
  for (i = 0; i < d->c.nstories; i++) {
    const gx_story *s = d->c.stories[i];
    for (k = 0; k < s->tlen; k++) { if (s->text[k] == GM_FOOTREF) f |= GFT_FOOTNOTES; if (s->text[k] == GM_FIELD) f |= GFT_FIELDS; }
  }
  if (d->sect.present && (d->sect.header_oid || d->sect.footer_oid)) f |= GFT_HEADFOOT;
  for (i = 0; i < d->c.nstyles; i++) if (gx_props_get(&d->c.styles[i].props, GP_LIST, NULL)) f |= GFT_LISTS;
  for (i = 0; i < d->c.nstories; i++) for (k = 0; k < d->c.stories[i]->npars; k++) if (gx_props_get(&d->c.stories[i]->pars[k].props, GP_LIST, NULL)) f |= GFT_LISTS;
  for (i = 0; i < d->ntables; i++) for (k = 0; k < d->tables[i]->rows * d->tables[i]->cols; k++) if (d->tables[i]->cells[k].colspan > 1 || d->tables[i]->cells[k].rowspan > 1) f |= GFT_MERGED;
  { const gx_node *n; for (n = d->c.extras; n; n = n->next) if (!memcmp(n->tag, "IMAG", 4)) f |= GFT_IMAGES; }
  return f;
}
static gx_node *table_node(const gx_table *t, int *err) {
  gx_node *g = gx_node_new("TABL", GX_F_GROUP), *k; gx_wbuf w; gx_u32 r, c; int rc = 0;
  if (!g) { *err = GX_E_NOMEM; return NULL; }
  gx_wb_init(&w); gx_wb_u32(&w, t->oid); gx_wb_u8(&w, t->style); gx_wb_u8(&w, t->flags); gx_wb_vu(&w, t->cols); gx_wb_vu(&w, t->rows);
  k = gx_node_new("THDR", 0); if (!k || w.err || (rc = gx_node_set(k, w.p, w.len))) goto fail; gx_node_add_kid(g, k); gx_wb_free(&w);
  gx_wb_init(&w); for (c = 0; c < t->cols; c++) gx_wb_u16(&w, t->colw[c]);
  k = gx_node_new("COLW", 0); if (!k || w.err || (rc = gx_node_set(k, w.p, w.len))) goto fail; gx_node_add_kid(g, k); gx_wb_free(&w);
  gx_wb_init(&w);
  for (r = 0; r < t->rows; r++) {
    gx_wb_u8(&w, t->rowflags[r]); gx_wb_u16(&w, t->rowh[r]);
    for (c = 0; c < t->cols; c++) {
      const gx_cell *ce = &t->cells[r * t->cols + c];
      gx_wb_u32(&w, ce->story_oid); gx_wb_vu(&w, ce->colspan); gx_wb_vu(&w, ce->rowspan); gx_wb_u8(&w, ce->flags);
      gx_wb_vu(&w, ce->props.len); gx_wb_bytes(&w, ce->props.p, ce->props.len);
    }
  }
  k = gx_node_new("ROWS", 0); if (!k || w.err || (rc = gx_node_set(k, w.p, w.len))) goto fail; gx_node_add_kid(g, k); gx_wb_free(&w);
  if (t->extras) { gx_node *x = gx_node_clone_list(t->extras); if (!x) { rc = GX_E_NOMEM; goto fail2; } { gx_node **pp = &g->kids; while (*pp) pp = &(*pp)->next; *pp = x; } }
  return g;
fail: if (!rc) rc = w.err ? w.err : GX_E_NOMEM; gx_node_free_list(k); gx_wb_free(&w);
fail2: gx_node_free_list(g); *err = rc; return NULL;
}
int gx_wdoc_save(const gx_wdoc *d, gx_wbuf *out) {
  gx_node *list = NULL; int rc; gx_u32 i; gx_wbuf w;
  if ((rc = gx_common_emit(&d->c, compute_features(d), &list))) goto done;
  if (d->sect.present) {
    gx_node *n = gx_node_new("SECT", 0); gx_wb_init(&w);
    gx_wb_u16(&w, d->sect.pagew); gx_wb_u16(&w, d->sect.pageh); gx_wb_u16(&w, d->sect.mt); gx_wb_u16(&w, d->sect.mb); gx_wb_u16(&w, d->sect.ml); gx_wb_u16(&w, d->sect.mr);
    gx_wb_u8(&w, d->sect.columns); gx_wb_u16(&w, d->sect.gap); gx_wb_u32(&w, d->sect.header_oid); gx_wb_u32(&w, d->sect.footer_oid); gx_wb_u8(&w, d->sect.flags);
    if (!n || w.err || (rc = gx_node_set(n, w.p, w.len))) { rc = rc ? rc : GX_E_NOMEM; gx_node_free_list(n); gx_wb_free(&w); goto done; }
    gx_wb_free(&w); gx_node_append(&list, n);
  }
  if ((rc = gx_common_emit_stories(&d->c, &list))) goto done;
  for (i = 0; i < d->ntables; i++) { gx_node *t = table_node(d->tables[i], &rc); if (!t) goto done; gx_node_append(&list, t); }
  { gx_node *x = gx_node_clone_list(d->c.extras); if (d->c.extras && !x) { rc = GX_E_NOMEM; goto done; } if (x) gx_node_append(&list, x); }
  rc = gx_serialize(list, out);
done:
  gx_node_free_list(list); return rc;
}

/* ---------- load ---------- */
static int table_from_node(const gx_node *n, gx_table **out) {
  const gx_node *k, *th = NULL, *cw = NULL, *rw = NULL; gx_rbuf r; gx_table *t = NULL; gx_u32 cols, rows, i, c;
  for (k = n->kids; k; k = k->next) {
    if (!memcmp(k->tag, "THDR", 4) && !th) th = k; else if (!memcmp(k->tag, "COLW", 4) && !cw) cw = k; else if (!memcmp(k->tag, "ROWS", 4) && !rw) rw = k;
    else if (gx_tag_critical(k->tag)) return GX_E_CRITICAL;
  }
  if (!th || !cw || !rw) return GX_E_FORMAT;
  { gx_u32 oid; gx_u8 st, fl; gx_rb_init(&r, th->data, th->len); oid = gx_rb_u32(&r); st = gx_rb_u8(&r); fl = gx_rb_u8(&r); cols = gx_rb_vu(&r); rows = gx_rb_vu(&r);
    if (r.err) return GX_E_FORMAT;
    t = table_alloc(rows, cols); if (!t) return GX_E_LIMIT;
    t->oid = oid; t->style = st; t->flags = fl; }
  gx_rb_init(&r, cw->data, cw->len); for (c = 0; c < cols; c++) t->colw[c] = gx_rb_u16(&r);
  if (r.err) { table_free(t); return GX_E_FORMAT; }
  gx_rb_init(&r, rw->data, rw->len);
  for (i = 0; i < rows; i++) {
    t->rowflags[i] = gx_rb_u8(&r); t->rowh[i] = gx_rb_u16(&r);
    for (c = 0; c < cols; c++) {
      gx_cell *ce = &t->cells[i * cols + c]; gx_u32 pl; const gx_u8 *pv;
      ce->story_oid = gx_rb_u32(&r); ce->colspan = (gx_u16)gx_rb_vu(&r); ce->rowspan = (gx_u16)gx_rb_vu(&r); ce->flags = gx_rb_u8(&r);
      pl = gx_rb_vu(&r); pv = gx_rb_take(&r, pl);
      if (r.err || (pl && !gx_props_valid(pv, pl))) { table_free(t); return GX_E_FORMAT; }
      if (pl) { ce->props.p = (gx_u8 *)gx_alloc(pl); if (!ce->props.p) { table_free(t); return GX_E_NOMEM; } memcpy(ce->props.p, pv, pl); ce->props.len = pl; }
    }
  }
  if (!gx_rb_eof(&r)) { table_free(t); return GX_E_FORMAT; }
  for (k = n->kids; k; k = k->next) if (k != th && k != cw && k != rw) { gx_node *x = gx_node_clone(k); if (!x) { table_free(t); return GX_E_NOMEM; } gx_node_append(&t->extras, x); }
  *out = t; return GX_OK;
}

int gx_wdoc_peek_family(const void *data, gx_u32 len, int *fam) {
  gx_node *l; int rc = gx_parse(data, len, &l); gx_node *h; gx_rbuf r;
  if (rc) return rc;
  h = gx_node_find(l, "HEAD");
  if (!h || h->len < 4) { gx_node_free_list(l); return GX_E_FORMAT; }
  gx_rb_init(&r, h->data, h->len); gx_rb_u8(&r); gx_rb_u8(&r); *fam = gx_rb_u16(&r);
  gx_node_free_list(l); return GX_OK;
}

int gx_wdoc_load(const void *data, gx_u32 len, gx_wdoc **out) {
  gx_node *list = NULL, *n; gx_wdoc *d = NULL; int rc, seen_head = 0; gx_u32 i, j;
  *out = NULL;
  if ((rc = gx_parse(data, len, &list))) return rc;
  d = (gx_wdoc *)gx_alloc(sizeof *d); if (!d) { gx_node_free_list(list); return GX_E_NOMEM; }
  gx_common_init(&d->c, GFAM_WORD);
  for (n = list; n; n = n->next) {
    int consumed = 0;
    if (!seen_head && memcmp(n->tag, "HEAD", 4)) { rc = GX_E_FORMAT; goto bad; }
    if ((rc = gx_common_take(&d->c, n, &consumed))) goto bad;
    if (!memcmp(n->tag, "HEAD", 4)) {
      seen_head = 1;
      if (d->c.fam != GFAM_WORD) { rc = GX_E_FAMILY; goto bad; }
      if ((rc = gx_load_check_head(&d->c))) goto bad;
    }
    if (consumed) continue;
    if (!memcmp(n->tag, "SECT", 4)) {
      gx_rbuf r; gx_rb_init(&r, n->data, n->len);
      d->sect.pagew = gx_rb_u16(&r); d->sect.pageh = gx_rb_u16(&r); d->sect.mt = gx_rb_u16(&r); d->sect.mb = gx_rb_u16(&r); d->sect.ml = gx_rb_u16(&r); d->sect.mr = gx_rb_u16(&r);
      d->sect.columns = gx_rb_u8(&r); d->sect.gap = gx_rb_u16(&r); d->sect.header_oid = gx_rb_u32(&r); d->sect.footer_oid = gx_rb_u32(&r); d->sect.flags = gx_rb_u8(&r);
      if (r.err) { rc = GX_E_FORMAT; goto bad; }
      d->sect.present = 1;
    } else if (!memcmp(n->tag, "TABL", 4)) {
      gx_table *t = NULL, **nt;
      if ((rc = table_from_node(n, &t))) goto bad;
      nt = (gx_table **)gx_realloc(d->tables, (d->ntables + 1) * (gx_u32)sizeof(gx_table *));
      if (!nt) { table_free(t); rc = GX_E_NOMEM; goto bad; }
      d->tables = nt; d->tables[d->ntables++] = t; gx_common_oid_floor(&d->c, t->oid);
    } else if (!memcmp(n->tag, "IMAG", 4) || !gx_tag_critical(n->tag)) {
      gx_node *x = gx_node_clone(n); if (!x) { rc = GX_E_NOMEM; goto bad; }
      gx_node_append(&d->c.extras, x);
    } else { rc = GX_E_CRITICAL; goto bad; }
  }
  if (!seen_head) { rc = GX_E_FORMAT; goto bad; }
  for (i = 0; i < d->c.nstories && !d->body; i++) if (d->c.stories[i]->role == 0) d->body = d->c.stories[i];
  if (!d->body) { rc = GX_E_FORMAT; goto bad; }
  for (i = 0; i < d->c.nstories; i++) for (j = i + 1; j < d->c.nstories; j++) if (d->c.stories[i]->oid == d->c.stories[j]->oid) { rc = GX_E_FORMAT; goto bad; }
  for (i = 0; i < d->ntables; i++) for (j = 0; j < d->tables[i]->rows * d->tables[i]->cols; j++)
    if (!gx_common_find_story(&d->c, d->tables[i]->cells[j].story_oid)) { rc = GX_E_FORMAT; goto bad; }
  gx_node_free_list(list); *out = d; return GX_OK;
bad:
  gx_node_free_list(list); gx_wdoc_free(d); return rc;
}

/* ---------- text ---------- */
static int emit_story_text(const gx_wdoc *d, const gx_story *s, gx_wbuf *w) {
  gx_u32 i, mi = 0, pstart = 0; gx_wbuf tmp;
  for (i = 0; i < s->tlen; i++) {
    gx_u8 b = s->text[i];
    if (b == GM_OBJECT) {
      gx_rbuf r; gx_u32 oid; gx_table *t; gx_rb_init(&r, s->marks[mi].data, s->marks[mi].len); oid = gx_rb_u32(&r); t = gx_wdoc_find_table(d, oid);
      if (t) {
        gx_u32 rr, cc;
        for (rr = 0; rr < t->rows; rr++) {
          for (cc = 0; cc < t->cols; cc++) {
            gx_story *cs = gx_common_find_story(&d->c, t->cells[rr * t->cols + cc].story_oid);
            if (cc) gx_wb_u8(w, '\t');
            if (cs) { gx_wb_init(&tmp); gx_story_to_utf8(cs, &tmp); { gx_u32 q; for (q = 0; q < tmp.len; q++) { gx_u8 ch = tmp.p[q]; if (q + 1 == tmp.len && ch == '\n') break; gx_wb_u8(w, ch == '\n' || ch == '\t' ? ' ' : ch); } } gx_wb_free(&tmp); }
          }
          gx_wb_u8(w, '\n');
        }
      }
      mi++; (void)pstart; continue;
    }
    if (b == GM_FOREIGN) { gx_rbuf r; gx_u32 n; const gx_u8 *q; gx_rb_init(&r, s->marks[mi].data, s->marks[mi].len); n = gx_rb_vu(&r); q = gx_rb_take(&r, n); if (q) gx_wb_bytes(w, q, n); mi++; continue; }
    if (gx_is_marker(b)) { mi++; continue; }
    if (b == GM_CR) { /* a paragraph that held only an object marker already ended with its rows' newline */
      if (i > 0 && s->text[i - 1] == GM_OBJECT) continue;
      gx_wb_u8(w, '\n'); continue; }
    if (b == 0x0B || b == 0x0C) { gx_wb_u8(w, '\n'); continue; }
    if (b == GM_SOFTHYPHEN) continue;
    if (b == 0x09) { gx_wb_u8(w, '\t'); continue; }
    if (b < 0x20) continue;
    { gx_u8 o[4]; int n = gx_utf8_encode(gx_macroman_to_unicode(b), o); gx_wb_bytes(w, o, (gx_u32)n); }
  }
  return w->err;
}
int gx_wdoc_to_text(const gx_wdoc *d, gx_wbuf *w) { return emit_story_text(d, d->body, w); }
int gx_wdoc_from_text(gx_wdoc *d, const char *utf8, gx_u32 n) { return gx_story_set_utf8(d->body, utf8, n); }
