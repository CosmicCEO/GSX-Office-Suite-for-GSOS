#include "gsx_doc.h"
#include <string.h>

void gx_common_init(gx_common *c, gx_u16 fam) {
  memset(c, 0, sizeof *c); c->major = 0; c->minor = 1; c->fam = fam; c->next_oid = 1;
}
void gx_common_free(gx_common *c) {
  gx_u32 i;
  for (i = 0; i < c->nstyles; i++) gx_props_free(&c->styles[i].props);
  for (i = 0; i < c->nstories; i++) gx_story_free(c->stories[i]);
  gx_free(c->fonts); gx_free(c->styles); gx_free(c->stories); gx_node_free_list(c->extras);
  memset(c, 0, sizeof *c);
}
gx_u32 gx_common_new_oid(gx_common *c) { return c->next_oid++; }
void gx_common_oid_floor(gx_common *c, gx_u32 oid) { if (oid >= c->next_oid) c->next_oid = oid + 1; }

gx_story *gx_common_new_story(gx_common *c, gx_u8 role) {
  gx_story *s = gx_story_new(gx_common_new_oid(c), role);
  if (!s) return NULL;
  if (c->nstories == c->capstories) {
    gx_u32 nc = c->capstories ? c->capstories * 2 : 8; gx_story **np = (gx_story **)gx_realloc(c->stories, nc * (gx_u32)sizeof(gx_story *));
    if (!np) { gx_story_free(s); return NULL; }
    c->stories = np; c->capstories = nc;
  }
  c->stories[c->nstories++] = s; return s;
}
/* Table cells are asked for in the order their stories are kept, so look just after the last answer first: a search
 * from the start for each of a few hundred cells took 20 s at 2.8 MHz. */
gx_story *gx_common_find_story(const gx_common *c, gx_u32 oid) {
  static gx_u32 next = 0; gx_u32 i; gx_story **p;
  if (next < c->nstories && c->stories[next]->oid == oid) return c->stories[next++];
  for (i = 0, p = c->stories; i < c->nstories; i++, p++) if ((*p)->oid == oid) { next = i + 1; return *p; }
  return NULL;
}
int gx_common_add_font(gx_common *c, const char *name) {
  gx_u32 i; gx_font *np;
  for (i = 0; i < c->nfonts; i++) if (!strcmp(c->fonts[i].name, name)) return (int)i;
  if (c->nfonts >= 255) return -1;
  np = (gx_font *)gx_realloc(c->fonts, (c->nfonts + 1) * (gx_u32)sizeof(gx_font)); if (!np) return -1;
  c->fonts = np; memset(&c->fonts[c->nfonts], 0, sizeof(gx_font));
  strncpy(c->fonts[c->nfonts].name, name, 63); return (int)c->nfonts++;
}
int gx_common_add_style(gx_common *c, gx_u8 kind, const char *name, gx_u8 based) {
  gx_style *np; gx_u8 id = 0; gx_u32 i;
  if (c->nstyles >= 254) return -1;
  for (i = 0; i < c->nstyles; i++) if (c->styles[i].id >= id) id = (gx_u8)(c->styles[i].id + 1);
  if (c->nstyles == 0) id = 0;
  np = (gx_style *)gx_realloc(c->styles, (c->nstyles + 1) * (gx_u32)sizeof(gx_style)); if (!np) return -1;
  c->styles = np; memset(&c->styles[c->nstyles], 0, sizeof(gx_style));
  c->styles[c->nstyles].id = id; c->styles[c->nstyles].kind = kind; c->styles[c->nstyles].based = based;
  c->styles[c->nstyles].next = 255; strncpy(c->styles[c->nstyles].name, name, 63);
  c->nstyles++; return id;
}
int gx_common_remove_style(gx_common *c, gx_u8 id) {
  gx_u32 i;
  for (i = 0; i < c->nstyles; i++) if (c->styles[i].id == id) {
    gx_props_free(&c->styles[i].props);
    memmove(c->styles + i, c->styles + i + 1, (c->nstyles - i - 1) * sizeof(gx_style));
    c->nstyles--; return GX_OK;
  }
  return GX_E_FORMAT;
}
gx_style *gx_common_style(const gx_common *c, gx_u8 id) {
  gx_u32 i; for (i = 0; i < c->nstyles; i++) if (c->styles[i].id == id) return &c->styles[i];
  return NULL;
}
int gx_common_add_color(gx_common *c, gx_u16 rgb) {
  gx_u32 i; rgb &= 0x0FFF;
  for (i = 0; i < c->npalette; i++) if (c->palette[i] == rgb) return (int)i;
  if (c->npalette >= 32) return -1;
  c->palette[c->npalette] = rgb; return c->npalette++;
}

int gx_load_check_head(gx_common *c) {
  if (c->major > 0) return GX_E_VERSION;
  if (c->features & ~GFT_KNOWN_MASK) return GX_E_VERSION;
  return GX_OK;
}

int gx_common_take(gx_common *c, const gx_node *n, int *consumed) {
  gx_rbuf r; int rc = GX_OK; *consumed = 1;
  if (!memcmp(n->tag, "HEAD", 4)) {
    gx_rb_init(&r, n->data, n->len);
    c->major = gx_rb_u8(&r); c->minor = gx_rb_u8(&r); c->fam = gx_rb_u16(&r); c->features = gx_rb_u32(&r); c->flags = gx_rb_u32(&r);
    if (r.err) return GX_E_FORMAT;
    return GX_OK;
  }
  if (!memcmp(n->tag, "COLR", 4)) {
    gx_u8 cnt, i; gx_rb_init(&r, n->data, n->len); cnt = gx_rb_u8(&r);
    if (cnt > 32) return GX_E_LIMIT;
    for (i = 0; i < cnt; i++) c->palette[i] = (gx_u16)(gx_rb_u16(&r) & 0x0FFF);
    c->npalette = cnt; return r.err ? GX_E_FORMAT : GX_OK;
  }
  if (!memcmp(n->tag, "FONT", 4)) {
    gx_u8 cnt, i, j; gx_rb_init(&r, n->data, n->len); cnt = gx_rb_u8(&r);
    gx_free(c->fonts); c->nfonts = 0;                             /* a damaged file can hold two: the last one counts */
    c->fonts = (gx_font *)gx_alloc((gx_u32)(cnt + 1) * (gx_u32)sizeof(gx_font)); if (!c->fonts) return GX_E_NOMEM;
    for (i = 0; i < cnt; i++) {
      gx_u8 ns;
      if (gx_rb_pstr(&r, c->fonts[i].name, 64)) return GX_E_FORMAT;
      ns = gx_rb_u8(&r); if (ns > 4) { rc = GX_E_LIMIT; }
      for (j = 0; j < ns; j++) { char tmp[64]; if (gx_rb_pstr(&r, tmp, 64)) return GX_E_FORMAT; if (j < 4) strcpy(c->fonts[i].subs[j], tmp); }
      c->fonts[i].nsubs = ns > 4 ? 4 : ns;
    }
    c->nfonts = cnt; return rc ? rc : (r.err ? GX_E_FORMAT : GX_OK);
  }
  if (!memcmp(n->tag, "STYL", 4)) {
    gx_u8 cnt, i; gx_rb_init(&r, n->data, n->len); cnt = gx_rb_u8(&r);
    while (c->nstyles) gx_props_free(&c->styles[--c->nstyles].props);
    gx_free(c->styles);
    c->styles = (gx_style *)gx_alloc((gx_u32)(cnt + 1) * (gx_u32)sizeof(gx_style)); if (!c->styles) return GX_E_NOMEM;
    for (i = 0; i < cnt; i++) {
      gx_style *st = &c->styles[i]; gx_u32 pl; const gx_u8 *pv;
      st->id = gx_rb_u8(&r); st->kind = gx_rb_u8(&r); st->based = gx_rb_u8(&r); st->next = gx_rb_u8(&r);
      if (gx_rb_pstr(&r, st->name, 64)) return GX_E_FORMAT;
      pl = gx_rb_vu(&r); pv = gx_rb_take(&r, pl);
      if (r.err) { c->nstyles = i; return GX_E_FORMAT; }
      if (pl && !gx_props_valid(pv, pl)) { c->nstyles = i; return GX_E_FORMAT; }
      if (pl) { st->props.p = (gx_u8 *)gx_alloc(pl); if (!st->props.p) { c->nstyles = i; return GX_E_NOMEM; } memcpy(st->props.p, pv, pl); st->props.len = pl; }
      c->nstyles = (gx_u32)i + 1;
    }
    return GX_OK;
  }
  if (!memcmp(n->tag, "STRY", 4)) {
    int err = 0; gx_story *s = gx_story_from_node(n, &err);
    if (!s) return err ? err : GX_E_FORMAT;
    if (c->nstories == c->capstories) {
      gx_u32 nc = c->capstories ? c->capstories * 2 : 8; gx_story **np = (gx_story **)gx_realloc(c->stories, nc * (gx_u32)sizeof(gx_story *));
      if (!np) { gx_story_free(s); return GX_E_NOMEM; }
      c->stories = np; c->capstories = nc;
    }
    c->stories[c->nstories++] = s; gx_common_oid_floor(c, s->oid); return GX_OK;
  }
  *consumed = 0; return GX_OK;
}

static int add(gx_node **list, gx_node *n, gx_wbuf *w) {
  int e = w->err; if (!n) { gx_wb_free(w); return GX_E_NOMEM; }
  if (!e) e = gx_node_set(n, w->p, w->len);
  gx_wb_free(w);
  if (e) { gx_node_free_list(n); return e; }
  gx_node_append(list, n); return GX_OK;
}

int gx_common_emit(const gx_common *c, gx_u32 features, gx_node **list) {
  gx_wbuf w; gx_u32 i, j; int rc;
  gx_wb_init(&w); gx_wb_u8(&w, c->major); gx_wb_u8(&w, c->minor); gx_wb_u16(&w, c->fam); gx_wb_u32(&w, features); gx_wb_u32(&w, c->flags);
  if ((rc = add(list, gx_node_new("HEAD", 0), &w))) return rc;
  if (c->npalette) {
    gx_wb_init(&w); gx_wb_u8(&w, c->npalette); for (i = 0; i < c->npalette; i++) gx_wb_u16(&w, c->palette[i]);
    if ((rc = add(list, gx_node_new("COLR", 0), &w))) return rc;
  }
  if (c->nfonts) {
    gx_wb_init(&w); gx_wb_u8(&w, (gx_u8)c->nfonts);
    for (i = 0; i < c->nfonts; i++) { gx_wb_pstr(&w, c->fonts[i].name); gx_wb_u8(&w, c->fonts[i].nsubs); for (j = 0; j < c->fonts[i].nsubs; j++) gx_wb_pstr(&w, c->fonts[i].subs[j]); }
    if ((rc = add(list, gx_node_new("FONT", 0), &w))) return rc;
  }
  if (c->nstyles) {
    gx_wb_init(&w); gx_wb_u8(&w, (gx_u8)c->nstyles);
    for (i = 0; i < c->nstyles; i++) {
      const gx_style *st = &c->styles[i];
      gx_wb_u8(&w, st->id); gx_wb_u8(&w, st->kind); gx_wb_u8(&w, st->based); gx_wb_u8(&w, st->next); gx_wb_pstr(&w, st->name);
      gx_wb_vu(&w, st->props.len); gx_wb_bytes(&w, st->props.p, st->props.len);
    }
    if ((rc = add(list, gx_node_new("STYL", 0), &w))) return rc;
  }
  return GX_OK;
}
int gx_common_emit_stories(const gx_common *c, gx_node **list) {
  gx_u32 i;
  for (i = 0; i < c->nstories; i++) {
    int err = 0; gx_node *n = gx_story_to_node(c->stories[i], &err);
    if (!n) return err ? err : GX_E_NOMEM;
    gx_node_append(list, n);
  }
  return GX_OK;
}

static void hist_drop(gx_hist *h, int k, int i) {
  h->bytes -= h->s[k][i].n; gx_free(h->s[k][i].p);
  h->n[k]--; memmove(&h->s[k][i], &h->s[k][i + 1], (size_t)(h->n[k] - i) * sizeof(gx_snap));
}
static void hist_push(gx_hist *h, int k, gx_wbuf *w, gx_u32 tag) {
  gx_u8 *p; gx_snap *e;
  if (w->err || !w->len) { gx_wb_free(w); return; }
  if (h->n[k] == GX_HIST_MAX) hist_drop(h, k, 0);
  while (h->bytes + w->len > GX_HIST_BYTES && (h->n[0] || h->n[1])) hist_drop(h, h->n[k] ? k : !k, 0);
  p = (gx_u8 *)gx_realloc(w->p, w->len);               /* give back the buffer's spare room */
  e = &h->s[k][h->n[k]++];
  e->p = p ? p : w->p; e->n = w->len; e->tag = tag; h->bytes += w->len;
  w->p = NULL; w->len = 0;
}
static int hist_same(const gx_hist *h, int k, const gx_wbuf *w) {
  const gx_snap *e;
  if (!h->n[k]) return 0;
  e = &h->s[k][h->n[k] - 1];
  return e->n == w->len && !memcmp(e->p, w->p, (size_t)w->len);
}
void gx_hist_clear(gx_hist *h) {
  int k;
  for (k = 0; k < 2; k++) while (h->n[k]) hist_drop(h, k, h->n[k] - 1);
}
void gx_hist_mark(gx_hist *h, gx_wbuf *w, gx_u32 tag) {
  while (h->n[1]) hist_drop(h, 1, h->n[1] - 1);
  if (hist_same(h, 0, w)) { h->s[0][h->n[0] - 1].tag = tag; gx_wb_free(w); return; }
  hist_push(h, 0, w, tag);
}
void gx_hist_add(gx_hist *h, gx_wbuf *w, gx_u32 tag) {
  while (h->n[1]) hist_drop(h, 1, h->n[1] - 1);
  hist_push(h, 0, w, tag);
}
int gx_hist_step(gx_hist *h, int redo, gx_wbuf *cur, gx_u32 curtag, gx_u8 **p, gx_u32 *n, gx_u32 *tag) {
  gx_snap e;
  while (hist_same(h, redo, cur)) hist_drop(h, redo, h->n[redo] - 1);
  if (cur->err || !h->n[redo]) { gx_wb_free(cur); return 0; }
  e = h->s[redo][--h->n[redo]]; h->bytes -= e.n;          /* ours now, so making room cannot free it */
  hist_push(h, !redo, cur, curtag);
  *p = e.p; *n = e.n; *tag = e.tag;
  return 1;
}

const gx_snap *gx_hist_top(const gx_hist *h, int redo) { return h->n[redo] ? &h->s[redo][h->n[redo] - 1] : NULL; }
void gx_hist_drop_top(gx_hist *h, int redo) { if (h->n[redo]) hist_drop(h, redo, h->n[redo] - 1); }
void gx_hist_swap(gx_hist *h, int redo, gx_wbuf *inverse, gx_u32 tag) { gx_hist_drop_top(h, redo); hist_push(h, !redo, inverse, tag); }

/* "meta" (spec): pstr title, pstr author, u32 created, u32 modified, 16-byte id; we add subject, keywords, comments. */
static void meta_str(gx_rbuf *r, char *out, gx_u32 max) {
  gx_u32 n, k; const gx_u8 *p;
  out[0] = 0;
  if (r->err || gx_rb_eof(r)) return;
  n = gx_rb_u8(r); p = gx_rb_take(r, n);
  if (r->err) return;
  k = n < max - 1 ? n : max - 1; memcpy(out, p, k); out[k] = 0;
}
void gx_meta_get(const gx_common *c, gx_meta *m) {
  const gx_node *x; gx_rbuf r;
  memset(m, 0, sizeof *m);
  for (x = c->extras; x; x = x->next) if (!memcmp(x->tag, "meta", 4)) break;
  if (!x) return;
  gx_rb_init(&r, x->data, x->len);
  meta_str(&r, m->title, sizeof m->title); meta_str(&r, m->author, sizeof m->author);
  m->created = gx_rb_u32(&r); m->modified = gx_rb_u32(&r); gx_rb_take(&r, 16);
  meta_str(&r, m->subject, sizeof m->subject); meta_str(&r, m->keywords, sizeof m->keywords); meta_str(&r, m->comments, sizeof m->comments);
}
int gx_meta_put(gx_common *c, const gx_meta *m) {
  gx_node *x; gx_wbuf w; int i, rc;
  for (x = c->extras; x; x = x->next) if (!memcmp(x->tag, "meta", 4)) break;
  if (!x) { x = gx_node_new("meta", 0); if (!x) return GX_E_NOMEM; gx_node_append(&c->extras, x); }
  gx_wb_init(&w);
  gx_wb_pstr(&w, m->title); gx_wb_pstr(&w, m->author); gx_wb_u32(&w, m->created); gx_wb_u32(&w, m->modified);
  for (i = 0; i < 4; i++) gx_wb_u32(&w, 0);
  gx_wb_pstr(&w, m->subject); gx_wb_pstr(&w, m->keywords); gx_wb_pstr(&w, m->comments);
  rc = w.err ? w.err : gx_node_set(x, w.p, w.len);
  gx_wb_free(&w);
  return rc;
}
