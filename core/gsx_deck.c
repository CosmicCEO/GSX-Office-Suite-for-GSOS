#include "gsx_deck.h"
#include <string.h>

static void put8(gx_props *p, gx_u8 id, gx_u8 v) { gx_props_set(p, id, &v, 1); }
static void put16(gx_props *p, gx_u8 id, gx_u16 v) { gx_u8 b[2]; b[0] = (gx_u8)v; b[1] = (gx_u8)(v >> 8); gx_props_set(p, id, b, 2); }

/* ---------- lifetime ---------- */
static void free_slide(gx_slide *s) { gx_free_boxes(s->boxes, s->nboxes); gx_node_free_list(s->extras); gx_props_free(&s->p); }
void gx_deck_free(gx_deck *d) {
  gx_u32 i;
  if (!d) return;
  for (i = 0; i < d->nmasters; i++) gx_free_boxes(d->masters[i].boxes, d->masters[i].nboxes);
  for (i = 0; i < d->nlayouts; i++) { gx_free(d->layouts[i].ph); gx_free_boxes(d->layouts[i].boxes, d->layouts[i].nboxes); }
  gx_free_boxes(d->nm.boxes, d->nm.nboxes); gx_free_boxes(d->hm.boxes, d->hm.nboxes); gx_props_free(&d->p);
  for (i = 0; i < d->nslides; i++) free_slide(&d->slides[i]);
  gx_free(d->masters); gx_free(d->layouts); gx_free(d->slides);
  gx_common_free(&d->c); gx_free(d);
}
static void *grow(void *p, gx_u32 n, gx_u32 sz) { if (n >= 0x7FFFFFFFu / sz) return NULL; return gx_realloc(p, (n + 1) * sz); }

gx_layout_def *gx_deck_find_layout(const gx_deck *d, gx_u32 oid) { gx_u32 i; for (i = 0; i < d->nlayouts; i++) if (d->layouts[i].oid == oid) return &d->layouts[i]; return NULL; }
gx_slide *gx_deck_find_slide(const gx_deck *d, gx_u32 oid) { gx_u32 i; for (i = 0; i < d->nslides; i++) if (d->slides[i].oid == oid) return &d->slides[i]; return NULL; }
static gx_master *find_master(const gx_deck *d, gx_u32 oid) { gx_u32 i; for (i = 0; i < d->nmasters; i++) if (d->masters[i].oid == oid) return &d->masters[i]; return NULL; }

static int add_layout(gx_deck *d, gx_u32 master, const gx_ph *ph, gx_u32 n) {
  gx_layout_def *l = (gx_layout_def *)grow(d->layouts, d->nlayouts, sizeof *l);
  if (!l) return GX_E_NOMEM;
  d->layouts = l; l += d->nlayouts; memset(l, 0, sizeof *l);
  l->ph = (gx_ph *)gx_alloc(n * (gx_u32)sizeof(gx_ph)); if (n && !l->ph) return GX_E_NOMEM;
  memcpy(l->ph, ph, n * sizeof(gx_ph)); l->nph = n; l->master_oid = master; l->oid = gx_common_new_oid(&d->c);
  d->nlayouts++; return GX_OK;
}

gx_deck *gx_deck_new(void) {
  gx_deck *d = (gx_deck *)gx_alloc(sizeof *d); int st; gx_master *m; gx_ph a[2];
  if (!d) return NULL;
  gx_common_init(&d->c, GFAM_DECK); d->sw = 5760; d->sh = 4320;
  gx_common_add_font(&d->c, "Helvetica"); gx_common_add_font(&d->c, "Times");
  gx_common_add_color(&d->c, 0x0000); gx_common_add_color(&d->c, 0x0FFF);
  { static const gx_u16 acc[6] = { 0x007, 0x700, 0x070, 0x770, 0x707, 0x077 }; int i; for (i = 0; i < 6; i++) gx_common_add_color(&d->c, acc[i]); }
  put8(&d->p, DP_SLOTS, 1);
  st = gx_common_add_style(&d->c, GS_PARA, "Normal", 255);
  put8(&d->c.styles[st].props, GP_FONT, 0); put16(&d->c.styles[st].props, GP_SIZE, 192);
  st = gx_common_add_style(&d->c, GS_PARA, "Title", 0);
  put8(&d->c.styles[st].props, GP_FONT, 0); put16(&d->c.styles[st].props, GP_SIZE, 288); put8(&d->c.styles[st].props, GP_FACE, GF_BOLD); put8(&d->c.styles[st].props, GP_ALIGN, GA_CENTER);
  d->masters = (gx_master *)gx_alloc(sizeof *m); if (!d->masters) { gx_deck_free(d); return NULL; }
  m = &d->masters[0]; m->oid = gx_common_new_oid(&d->c); m->bg = 1; d->nmasters = 1;
  memset(a, 0, sizeof a);
  a[0].role = GR_TITLE; a[0].x = 480; a[0].y = 1700; a[0].w = 4800; a[0].h = 700;
  a[1].role = GR_SUBTITLE; a[1].x = 480; a[1].y = 2500; a[1].w = 4800; a[1].h = 500;
  if (add_layout(d, m->oid, a, 2)) { gx_deck_free(d); return NULL; }
  a[0].role = GR_TITLE; a[0].x = 480; a[0].y = 300; a[0].w = 4800; a[0].h = 600;
  a[1].role = GR_BODY; a[1].x = 480; a[1].y = 1100; a[1].w = 4800; a[1].h = 2900;
  if (add_layout(d, m->oid, a, 2) || gx_deck_std_layouts(d)) { gx_deck_free(d); return NULL; }
  return d;
}

int gx_deck_std_layouts(gx_deck *d) {
  gx_ph a[1]; int rc;
  memset(a, 0, sizeof a);
  a[0].role = GR_TITLE; a[0].x = 480; a[0].y = 300; a[0].w = 4800; a[0].h = 600;
  if (d->nlayouts < 3 && (rc = add_layout(d, d->masters[0].oid, a, 1))) return rc;
  if (d->nlayouts < 4 && (rc = add_layout(d, d->masters[0].oid, a, 0))) return rc;
  return GX_OK;
}

gx_box *gx_deck_master_find(const gx_deck *d, gx_u8 role) {
  gx_u32 i; gx_master *m = &d->masters[0];
  for (i = 0; i < m->nboxes; i++) if (m->boxes[i].role == role) return &m->boxes[i];
  return NULL;
}

/* ---------- editing ---------- */
static int slide_add_box(gx_deck *d, gx_slide *s, gx_u8 kind, gx_s16 x, gx_s16 y, gx_u16 w, gx_u16 h, gx_u8 role, gx_box **out) {
  gx_box *b; gx_story *st = NULL;
  if (kind < GB_TEXT || kind > GB_TABLE) return GX_E_FORMAT;
  if (s->nboxes >= GX_MAX_BOXES) return GX_E_LIMIT;
  b = (gx_box *)grow(s->boxes, s->nboxes, sizeof *b); if (!b) return GX_E_NOMEM;
  if (GX_BOX_HAS_STORY(kind)) { st = gx_common_new_story(&d->c, 0); if (!st) return GX_E_NOMEM; }
  s->boxes = b; b += s->nboxes; memset(b, 0, sizeof *b);
  b->oid = gx_common_new_oid(&d->c); b->kind = kind; b->role = role; b->x = x; b->y = y; b->w = w; b->h = h;
  b->fill = GX_NOCOLOR; b->line = GX_NOCOLOR; b->linew = 0; b->ref = st ? st->oid : 0;
  if (!GX_BOX_HAS_STORY(kind) && kind != GB_IMAGE) { b->line = 0; b->linew = 1; gx_box_set_linew(b, gx_box_linew(b, d->sh), d->sh); }
  s->nboxes++; if (out) *out = b; return GX_OK;
}
int gx_deck_add_box(gx_deck *d, gx_slide *s, gx_u8 kind, gx_s16 x, gx_s16 y, gx_u16 w, gx_u16 h, gx_box **out) { return slide_add_box(d, s, kind, x, y, w, h, 0, out); }

int gx_deck_add_slide(gx_deck *d, gx_u32 layout_oid, gx_u32 at, gx_u32 *oid_out) {
  gx_layout_def *l = gx_deck_find_layout(d, layout_oid); gx_slide *s, ns; gx_u32 i;
  if (!l) return GX_E_FORMAT;
  if (d->nslides >= GX_MAX_SLIDES) return GX_E_LIMIT;
  if (at > d->nslides) at = d->nslides;
  s = (gx_slide *)grow(d->slides, d->nslides, sizeof *s); if (!s) return GX_E_NOMEM;
  d->slides = s; memmove(&s[at + 1], &s[at], (d->nslides - at) * sizeof *s); d->nslides++;
  memset(&ns, 0, sizeof ns); ns.oid = gx_common_new_oid(&d->c); ns.layout_oid = layout_oid; s[at] = ns;
  for (i = 0; i < l->nph; i++) {
    gx_box *b = NULL; int rc;
    rc = slide_add_box(d, &d->slides[at], l->ph[i].role == GR_TABLEPH ? GB_TABLE : l->ph[i].role == GR_IMAGE ? GB_RECT : GB_TEXT, l->ph[i].x, l->ph[i].y, l->ph[i].w, l->ph[i].h, l->ph[i].role, &b);
    if (rc) { gx_deck_delete_slide(d, at); return rc; }
    if (l->ph[i].role == GR_TABLEPH) gx_story_set_utf8(gx_common_find_story(&d->c, b->ref), "\t\t\n\t\t\n\t\t", 8);
    if (l->ph[i].role == GR_TITLE) { gx_story *st = gx_common_find_story(&d->c, b->ref); gx_u32 k; for (k = 0; k < d->c.nstyles; k++) if (!strcmp(d->c.styles[k].name, "Title")) gx_story_par_style(st, 0, d->c.styles[k].id); }
  }
  gx_deck_slide_defaults(d, at);
  if (oid_out) *oid_out = ns.oid; return GX_OK;
}
void gx_deck_drop_box_story(gx_deck *d, gx_u32 oid) {
  gx_u32 j, k;
  for (j = 0; j < d->c.nstories; j++) if (d->c.stories[j]->oid == oid) { gx_story_free(d->c.stories[j]); for (k = j + 1; k < d->c.nstories; k++) d->c.stories[k - 1] = d->c.stories[k]; d->c.nstories--; break; }
}
static void drop_stories_of(gx_deck *d, gx_slide *s) {
  gx_u32 i, j, k;
  for (i = 0; i < s->nboxes; i++) if (GX_BOX_HAS_STORY(s->boxes[i].kind) && s->boxes[i].ref) { gx_u32 oid = s->boxes[i].ref; for (j = 0; j < d->c.nstories; j++) if (d->c.stories[j]->oid == oid) { gx_story_free(d->c.stories[j]); for (k = j + 1; k < d->c.nstories; k++) d->c.stories[k - 1] = d->c.stories[k]; d->c.nstories--; break; } }
  if (s->notes_oid) { for (j = 0; j < d->c.nstories; j++) if (d->c.stories[j]->oid == s->notes_oid) { gx_story_free(d->c.stories[j]); for (k = j + 1; k < d->c.nstories; k++) d->c.stories[k - 1] = d->c.stories[k]; d->c.nstories--; break; } }
}
int gx_deck_delete_slide(gx_deck *d, gx_u32 i) {
  if (i >= d->nslides) return GX_E_FORMAT;
  drop_stories_of(d, &d->slides[i]); free_slide(&d->slides[i]);
  memmove(&d->slides[i], &d->slides[i + 1], (d->nslides - i - 1) * sizeof(gx_slide)); d->nslides--; return GX_OK;
}
/* A copy of story `oid` under a new oid; 0 on failure. */
static gx_u32 copy_story(gx_deck *d, gx_u32 oid) {
  gx_story *src = gx_common_find_story(&d->c, oid), *slot, *cp; gx_u32 id;
  if (!src) return 0;
  slot = gx_common_new_story(&d->c, src->role); if (!slot) return 0;   /* reserves the list entry and the oid */
  cp = gx_story_clone(src); if (!cp) return 0;
  id = slot->oid; cp->oid = id; d->c.stories[d->c.nstories - 1] = cp; gx_story_free(slot);
  return id;
}
int gx_deck_duplicate_slide(gx_deck *d, gx_u32 index, gx_u32 *oid_out) {
  gx_slide *s, ns; const gx_slide *o; gx_u32 i;
  if (index >= d->nslides) return GX_E_FORMAT;
  if (d->nslides >= GX_MAX_SLIDES) return GX_E_LIMIT;
  s = (gx_slide *)grow(d->slides, d->nslides, sizeof *s); if (!s) return GX_E_NOMEM;
  d->slides = s; o = &s[index];
  ns = *o; ns.oid = gx_common_new_oid(&d->c); ns.nboxes = 0; ns.notes_oid = 0; ns.extras = NULL; ns.p.p = NULL; ns.p.len = 0;
  ns.boxes = (gx_box *)gx_alloc((o->nboxes + 1) * (gx_u32)sizeof(gx_box)); if (!ns.boxes) return GX_E_NOMEM;
  if (gx_props_copy(&ns.p, &o->p)) goto fail;
  for (i = 0; i < o->nboxes; i++) {
    gx_box b;
    if (gx_copy_box(&b, &o->boxes[i])) goto fail;
    b.oid = gx_common_new_oid(&d->c);
    if (GX_BOX_HAS_STORY(b.kind) && b.ref && !(b.ref = copy_story(d, b.ref))) { gx_props_free(&b.p); goto fail; }
    ns.boxes[ns.nboxes++] = b;
  }
  if (o->notes_oid && !(ns.notes_oid = copy_story(d, o->notes_oid))) goto fail;
  if (o->extras && !(ns.extras = gx_node_clone_list(o->extras))) goto fail;
  memmove(&s[index + 2], &s[index + 1], (d->nslides - index - 1) * sizeof *s); s[index + 1] = ns; d->nslides++;
  if (oid_out) *oid_out = ns.oid;
  return GX_OK;
fail:
  drop_stories_of(d, &ns); free_slide(&ns); return GX_E_NOMEM;
}
int gx_deck_move_slide(gx_deck *d, gx_u32 from, gx_u32 to) {
  gx_slide t;
  if (from >= d->nslides || to >= d->nslides) return GX_E_FORMAT;
  if (from == to) return GX_OK;
  t = d->slides[from];
  if (from < to) memmove(&d->slides[from], &d->slides[from + 1], (to - from) * sizeof t); else memmove(&d->slides[to + 1], &d->slides[to], (from - to) * sizeof t);
  d->slides[to] = t; return GX_OK;
}
int gx_deck_delete_box(gx_deck *d, gx_slide *s, gx_u32 i) {
  gx_slide tmp;
  if (i >= s->nboxes) return GX_E_FORMAT;
  tmp = *s; tmp.nboxes = 1; tmp.boxes = &s->boxes[i]; tmp.notes_oid = 0; drop_stories_of(d, &tmp);
  gx_props_free(&s->boxes[i].p);
  memmove(&s->boxes[i], &s->boxes[i + 1], (s->nboxes - i - 1) * sizeof(gx_box)); s->nboxes--; return GX_OK;
}
gx_story *gx_deck_box_story(const gx_deck *d, const gx_box *b) {
  static gx_u32 hint[8], last;          /* where stories were found: looked at first, then the one after the last */
  gx_u32 *h = &hint[(int)b->ref & 7], i, k, n = d->c.nstories;
  if (!GX_BOX_HAS_STORY(b->kind) || !b->ref) return NULL;
  if (*h < n && d->c.stories[*h]->oid == b->ref) return d->c.stories[*h];
  for (i = last + 1, k = n; k; k--, i++) {
    if (i >= n) i = 0;
    if (d->c.stories[i]->oid == b->ref) { *h = last = i; return d->c.stories[i]; }
  }
  return NULL;
}
int gx_deck_master_box(gx_deck *d, gx_u8 role, const char *u) {
  gx_master *m = &d->masters[0]; gx_box *b = gx_deck_master_find(d, role); gx_slide tmp; int rc;
  memset(&tmp, 0, sizeof tmp); tmp.boxes = m->boxes; tmp.nboxes = m->nboxes;
  if (!u) {
    if (!b) return GX_OK;
    rc = gx_deck_delete_box(d, &tmp, (gx_u32)(b - m->boxes));
  } else {
    if (!b) {
      rc = slide_add_box(d, &tmp, GB_TEXT, (gx_s16)(role == GR_NUMBER ? 4800 : 480), 3900, (gx_u16)(role == GR_NUMBER ? 700 : 3900), 300, role, &b);
      m->boxes = tmp.boxes; m->nboxes = tmp.nboxes;
      if (rc) return rc;
    }
    return gx_story_set_utf8(gx_deck_box_story(d, b), u, (gx_u32)strlen(u));
  }
  m->boxes = tmp.boxes; m->nboxes = tmp.nboxes;
  return rc;
}
gx_story *gx_deck_notes(gx_deck *d, gx_slide *s, int create) {
  if (s->notes_oid) return gx_common_find_story(&d->c, s->notes_oid);
  if (!create) return NULL;
  { gx_story *st = gx_common_new_story(&d->c, 2); if (st) s->notes_oid = st->oid; return st; }
}
int gx_deck_set_transition(gx_deck *d, gx_slide *s, const gx_trans *t) {
  (void)d;
  if (t->kind > GT_MAXKIND || t->advance > 1 || t->dir > 3 || t->duration_ms > 10000 || t->delay_ms > 60000) return GX_E_FORMAT;
  s->tran = *t; if (t->kind == GT_NONE) memset(&s->tran, 0, sizeof s->tran); return GX_OK;
}

/* ---------- defaults, order, clipboard ---------- */
void gx_deck_slide_defaults(gx_deck *d, gx_u32 i) {
  gx_u32 j, k, off, n;
  gx_u8 title = 0;
  for (k = 0; k < d->c.nstyles; k++) if (!strcmp(d->c.styles[k].name, "Title")) title = d->c.styles[k].id;
  for (j = 0; j < d->slides[i].nboxes; j++) {
    const gx_box *b = &d->slides[i].boxes[j]; gx_story *st;
    gx_u8 id = b->role == GR_BODY ? GP_LIST : GP_ALIGN, val[2];
    if ((b->role != GR_BODY && b->role != GR_SUBTITLE && b->role != GR_TITLE) || !(st = gx_deck_box_story(d, b))) continue;
    if (b->role == GR_TITLE) {          /* replacing a story's text puts it back to Normal: a title keeps the title style */
      for (k = 0; k < st->npars; k++) if (st->pars[k].style == 0) st->pars[k].style = title;
      continue;
    }
    val[0] = (gx_u8)(b->role == GR_BODY ? GL_BULLET : GA_CENTER); val[1] = 0;
    for (k = 0, off = 0; k < st->npars; off += st->pars[k].len, k++)
      if (!gx_props_get(&st->pars[k].props, id, &n)) gx_props_set(&st->pars[k].props, id, val, b->role == GR_BODY ? 2 : 1);
  }
}
void gx_deck_defaults(gx_deck *d) { gx_u32 i; for (i = 0; i < d->nslides; i++) gx_deck_slide_defaults(d, i); }
int gx_deck_order_box(gx_slide *s, gx_u32 i, int how) {
  gx_box t; gx_u32 to;
  if (i >= s->nboxes) return -1;
  to = how == GO_FRONT ? s->nboxes - 1 : how == GO_BACK ? 0 : how == GO_FORWARD ? (i + 1 < s->nboxes ? i + 1 : i) : (i ? i - 1 : 0);
  t = s->boxes[i];
  if (to > i) memmove(&s->boxes[i], &s->boxes[i + 1], (to - i) * sizeof t); else if (to < i) memmove(&s->boxes[to + 1], &s->boxes[to], (i - to) * sizeof t);
  s->boxes[to] = t; return (int)to;
}
/* story `oid` of `from` as a new story of `to`; 0 on failure */
static gx_u32 bring_story(gx_deck *to, gx_deck *from, gx_u32 oid) {
  gx_story *src = gx_common_find_story(&from->c, oid), *slot, *cp; gx_u32 id;
  if (!src) return 0;
  slot = gx_common_new_story(&to->c, src->role); if (!slot) return 0;
  cp = gx_story_clone(src); if (!cp) return 0;
  id = slot->oid; cp->oid = id; to->c.stories[to->c.nstories - 1] = cp; gx_story_free(slot);
  return id;
}
/* a palette index of `from` as one of `to` */
static gx_u8 bring_color(gx_deck *to, const gx_deck *from, gx_u8 c) {
  int i;
  if (c == GX_NOCOLOR || c >= from->c.npalette) return GX_NOCOLOR;
  i = gx_common_add_color(&to->c, from->c.palette[c]);
  return i < 0 ? GX_NOCOLOR : (gx_u8)i;
}
/* shortcut: text colours and fonts keep their index numbers; remap them if pasting between decks changes them. */
static int bring_box(gx_deck *to, gx_slide *s, gx_deck *from, const gx_box *src) {
  gx_box *b, x = *src;
  if (s->nboxes >= GX_MAX_BOXES) return GX_E_LIMIT;
  b = (gx_box *)grow(s->boxes, s->nboxes, sizeof *b); if (!b) return GX_E_NOMEM;
  s->boxes = b;
  if (gx_copy_box(&x, src)) return GX_E_NOMEM;
  if (GX_BOX_HAS_STORY(x.kind) && x.ref && !(x.ref = bring_story(to, from, x.ref))) { gx_props_free(&x.p); return GX_E_NOMEM; }
  x.oid = gx_common_new_oid(&to->c); x.fill = bring_color(to, from, x.fill); x.line = bring_color(to, from, x.line);
  s->boxes[s->nboxes++] = x; return GX_OK;
}
static int bring_slide(gx_deck *to, gx_deck *from, const gx_slide *src, int box, gx_u32 at) {
  gx_slide *s, ns; gx_u32 i; int rc = GX_OK; const gx_layout_def *l = gx_deck_find_layout(from, src->layout_oid);
  if (to->nslides >= GX_MAX_SLIDES) return GX_E_LIMIT;
  if (at > to->nslides) at = to->nslides;
  memset(&ns, 0, sizeof ns);
  ns.oid = gx_common_new_oid(&to->c); ns.tran = src->tran;
  if (gx_props_copy(&ns.p, &src->p)) return GX_E_NOMEM;
  ns.layout_oid = gx_deck_find_layout(to, src->layout_oid) ? src->layout_oid : to->layouts[l && l->nph < to->nlayouts && l->nph == 1 ? 2 : 0].oid;
  s = (gx_slide *)grow(to->slides, to->nslides, sizeof *s); if (!s) return GX_E_NOMEM;
  to->slides = s; memmove(&s[at + 1], &s[at], (to->nslides - at) * sizeof *s); s[at] = ns; to->nslides++;
  if (from == to && src >= s + at) src++;                              /* it moved */
  for (i = 0; i < src->nboxes && !rc; i++) if (box < 0 || (gx_u32)box == i) rc = bring_box(to, &to->slides[at], from, &src->boxes[i]);
  if (!rc && box < 0 && src->notes_oid && !(to->slides[at].notes_oid = bring_story(to, from, src->notes_oid))) rc = GX_E_NOMEM;
  if (rc) gx_deck_delete_slide(to, at);
  return rc;
}
gx_deck *gx_deck_clip(gx_deck *d, gx_u32 slide, int box) {
  gx_deck *c;
  if (slide >= d->nslides || (box >= 0 && (gx_u32)box >= d->slides[slide].nboxes)) return NULL;
  c = gx_deck_new(); if (!c) return NULL;
  if (bring_slide(c, d, &d->slides[slide], box, 0)) { gx_deck_free(c); return NULL; }
  return c;
}
int gx_deck_paste_slide(gx_deck *d, gx_deck *clip, gx_u32 at) { return clip && clip->nslides ? bring_slide(d, clip, &clip->slides[0], -1, at) : GX_E_FORMAT; }
int gx_deck_paste_box(gx_deck *d, gx_slide *s, gx_deck *clip, gx_u32 *idx) {
  int rc;
  if (!clip || !clip->nslides || !clip->slides[0].nboxes) return GX_E_FORMAT;
  rc = bring_box(d, s, clip, &clip->slides[0].boxes[0]);
  if (!rc && idx) *idx = s->nboxes - 1;
  return rc;
}

int gx_deck_dup_box(gx_deck *d, gx_slide *s, gx_u32 i, int dx, int dy, gx_u32 *idx) {
  gx_box src; int rc;
  if (i >= s->nboxes) return GX_E_FORMAT;
  src = s->boxes[i];                       /* bring_box may move the list */
  if ((rc = bring_box(d, s, d, &src))) return rc;
  s->boxes[s->nboxes - 1].x = (gx_s16)(src.x + dx); s->boxes[s->nboxes - 1].y = (gx_s16)(src.y + dy);
  if (idx) *idx = s->nboxes - 1;
  return GX_OK;
}

/* ---------- outline / text ---------- */
static gx_box *role_box(gx_slide *s, gx_u8 role) { gx_u32 i; for (i = 0; i < s->nboxes; i++) if (s->boxes[i].role == role) return &s->boxes[i]; return NULL; }
static int set_box_text(gx_deck *d, gx_box *b, const char *u, gx_u32 n) { gx_story *st = gx_deck_box_story(d, b); return st ? gx_story_set_utf8(st, u, n) : GX_E_FORMAT; }

int gx_deck_from_outline(gx_deck *d, const char *u, gx_u32 n) {
  gx_u32 i = 0, body_layout = d->nlayouts > 1 ? d->layouts[1].oid : d->layouts[0].oid;
  while (i < n) {
    gx_u32 ls = i, le; int tabs = 0; gx_u32 sid; gx_slide *s;
    while (i < n && u[i] != '\n') i++;
    le = i; if (i < n) i++;
    if (le > ls && u[le - 1] == '\r') le--;
    while (ls < le && u[ls] == '\t') { ls++; tabs++; }
    if (ls == le) continue;
    if (tabs == 0 || d->nslides == 0) {
      gx_box *tb;
      if (gx_deck_add_slide(d, body_layout, d->nslides, &sid)) return GX_E_NOMEM;
      s = &d->slides[d->nslides - 1]; tb = role_box(s, GR_TITLE);
      if (tb && set_box_text(d, tb, u + ls, le - ls)) return GX_E_NOMEM;
    } else {
      gx_box *bb; gx_story *st; gx_wbuf w; int rc = 0;
      s = &d->slides[d->nslides - 1]; bb = role_box(s, GR_BODY); if (!bb) continue;
      st = gx_deck_box_story(d, bb); if (!st) continue;
      gx_wb_init(&w); rc = gx_story_to_utf8(st, &w);
      if (!rc) { if (w.len && w.p[w.len - 1] == '\n') w.len--; if (w.len) gx_wb_u8(&w, '\n'); gx_wb_bytes(&w, u + ls, le - ls); if (w.err) rc = w.err; }
      if (!rc) rc = gx_story_set_utf8(st, (const char *)w.p, w.len);
      gx_wb_free(&w); if (rc) return rc;
    }
  }
  gx_deck_defaults(d);
  return GX_OK;
}
int gx_deck_to_text(const gx_deck *d, gx_wbuf *w) {
  gx_u32 i, j; char hdr[32];
  for (i = 0; i < d->nslides; i++) {
    const gx_slide *s = &d->slides[i]; gx_story *nt;
    { gx_u32 v = i + 1, k = 0; char t[12]; do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v); memcpy(hdr, "--- Slide ", 10); { gx_u32 p = 10; while (k) hdr[p++] = t[--k]; memcpy(hdr + p, " ---\n", 6); } gx_wb_bytes(w, hdr, (gx_u32)strlen(hdr)); }
    for (j = 0; j < s->nboxes; j++) { gx_story *st = gx_deck_box_story(d, &s->boxes[j]); if (st) { int rc = gx_story_to_utf8(st, w); if (rc) return rc; } }
    nt = s->notes_oid ? gx_common_find_story(&d->c, s->notes_oid) : NULL;
    if (nt) { int rc; gx_wb_bytes(w, "Notes: ", 7); rc = gx_story_to_utf8(nt, w); if (rc) return rc; }
  }
  return w->err;
}

/* ---------- save ---------- */
int gx_deck_put(gx_node *parent, const char *tag, gx_wbuf *w) {
  gx_node *k = gx_node_new(tag, 0); int rc;
  if (!k || w->err) { gx_node_free_list(k); gx_wb_free(w); return GX_E_NOMEM; }
  rc = gx_node_set(k, w->p, w->len); gx_wb_free(w);
  if (rc) { gx_node_free_list(k); return rc; }
  gx_node_add_kid(parent, k); return GX_OK;
}
static void wbox(gx_wbuf *w, const gx_box *b) {
  gx_wb_u32(w, b->oid); gx_wb_u8(w, b->kind); gx_wb_s16(w, b->x); gx_wb_s16(w, b->y); gx_wb_u16(w, b->w); gx_wb_u16(w, b->h);
  gx_wb_u8(w, b->fill); gx_wb_u8(w, b->line); gx_wb_u8(w, b->linew); gx_wb_u8(w, b->role); gx_wb_u32(w, b->ref);
}
void gx_deck_wboxes(gx_wbuf *w, const gx_box *b, gx_u32 n) { gx_u32 i; gx_wb_u16(w, (gx_u16)n); for (i = 0; i < n; i++) wbox(w, &b[i]); }

static gx_u32 deck_features(const gx_deck *d) {
  gx_u32 f = GFT_MASTERS, i, j;
  for (i = 0; i < d->c.nstories; i++) if (memchr(d->c.stories[i]->text, GM_FIELD, (size_t)d->c.stories[i]->tlen)) f |= GFT_FIELDS;
  for (i = 0; i < d->nslides; i++) {
    if (d->slides[i].tran.kind) f |= GFT_TRANSITIONS;
    if (d->slides[i].notes_oid) f |= GFT_NOTES;
    for (j = 0; j < d->slides[i].nboxes; j++) { if (d->slides[i].boxes[j].kind == GB_IMAGE) f |= GFT_IMAGES; if (d->slides[i].boxes[j].kind == GB_TABLE) f |= GFT_TABLES; }
  }
  return f;
}
static int put_slide(const gx_slide *s, gx_node *m) {
  gx_wbuf w; int rc;
  gx_wb_init(&w); gx_wb_u32(&w, s->oid); gx_wb_u32(&w, s->layout_oid); if ((rc = gx_deck_put(m, "SHDR", &w))) return rc;
  gx_wb_init(&w); gx_deck_wboxes(&w, s->boxes, s->nboxes); if ((rc = gx_deck_put(m, "BOXS", &w))) return rc;
  gx_wb_init(&w); gx_wb_u32(&w, s->notes_oid); if ((rc = gx_deck_put(m, "NOTE", &w))) return rc;
  gx_wb_init(&w); gx_wb_u8(&w, s->tran.kind); gx_wb_u16(&w, s->tran.duration_ms); gx_wb_u8(&w, s->tran.advance); gx_wb_u16(&w, s->tran.delay_ms); gx_wb_u8(&w, s->tran.dir);
  if ((rc = gx_deck_put(m, "TRAN", &w))) return rc;
  if ((rc = gx_deckx_save_slide(s, m))) return rc;
  if (s->extras) { gx_node *x = gx_node_clone_list(s->extras); gx_node **pp = &m->kids; if (!x) return GX_E_NOMEM; while (*pp) pp = &(*pp)->next; *pp = x; }
  return GX_OK;
}
int gx_deck_save(const gx_deck *d, gx_wbuf *out) {
  gx_node *list = NULL, *g, *m; gx_wbuf w; int rc; gx_u32 i, j;
  if ((rc = gx_common_emit(&d->c, deck_features(d), &list))) goto done;
  if ((rc = gx_common_emit_stories(&d->c, &list))) goto done;
  g = gx_node_new("DECK", GX_F_GROUP); if (!g) { rc = GX_E_NOMEM; goto done; } gx_node_append(&list, g);
  gx_wb_init(&w); gx_wb_u16(&w, d->sw); gx_wb_u16(&w, d->sh); if ((rc = gx_deck_put(g, "DHDR", &w))) goto done;
  m = gx_node_new("MAST", GX_F_GROUP); if (!m) { rc = GX_E_NOMEM; goto done; } gx_node_add_kid(g, m);
  for (i = 0; i < d->nmasters; i++) { gx_wb_init(&w); gx_wb_u32(&w, d->masters[i].oid); gx_wb_u8(&w, d->masters[i].bg); gx_deck_wboxes(&w, d->masters[i].boxes, d->masters[i].nboxes); if ((rc = gx_deck_put(m, "MSTR", &w))) goto done; }
  m = gx_node_new("LAYT", GX_F_GROUP); if (!m) { rc = GX_E_NOMEM; goto done; } gx_node_add_kid(g, m);
  for (i = 0; i < d->nlayouts; i++) {
    const gx_layout_def *l = &d->layouts[i];
    gx_wb_init(&w); gx_wb_u32(&w, l->oid); gx_wb_u32(&w, l->master_oid); gx_wb_u8(&w, (gx_u8)l->nph);
    for (j = 0; j < l->nph; j++) { gx_wb_u8(&w, l->ph[j].role); gx_wb_s16(&w, l->ph[j].x); gx_wb_s16(&w, l->ph[j].y); gx_wb_u16(&w, l->ph[j].w); gx_wb_u16(&w, l->ph[j].h); gx_wb_u32(&w, l->ph[j].style_oid); }
    if ((rc = gx_deck_put(m, "LYUT", &w))) goto done;
  }
  for (i = 0; i < d->nslides; i++) {
    m = gx_node_new("SLID", GX_F_GROUP); if (!m) { rc = GX_E_NOMEM; goto done; } gx_node_add_kid(g, m);
    if ((rc = put_slide(&d->slides[i], m))) goto done;
  }
  if ((rc = gx_deckx_save(d, g))) goto done;
  { gx_node *x = gx_node_clone_list(d->c.extras); if (d->c.extras && !x) { rc = GX_E_NOMEM; goto done; } if (x) gx_node_append(&list, x); }
  rc = gx_serialize(list, out);
done:
  gx_node_free_list(list); return rc;
}

/* ---------- load ---------- */
int gx_deck_rboxes(gx_rbuf *r, gx_box **out, gx_u32 *n) {
  gx_u32 cnt = gx_rb_u16(r), i; gx_box *b;
  if (r->err || cnt > GX_MAX_BOXES) return GX_E_FORMAT;
  b = (gx_box *)gx_alloc(cnt * (gx_u32)sizeof *b + 1); if (!b) return GX_E_NOMEM;
  memset(b, 0, (size_t)(cnt * (gx_u32)sizeof *b));
  for (i = 0; i < cnt; i++) {
    b[i].oid = gx_rb_u32(r); b[i].kind = gx_rb_u8(r); b[i].x = gx_rb_s16(r); b[i].y = gx_rb_s16(r); b[i].w = gx_rb_u16(r); b[i].h = gx_rb_u16(r);
    b[i].fill = gx_rb_u8(r); b[i].line = gx_rb_u8(r); b[i].linew = gx_rb_u8(r); b[i].role = gx_rb_u8(r); b[i].ref = gx_rb_u32(r);
    if (r->err || b[i].kind < GB_TEXT || b[i].kind > GB_TABLE) { gx_free(b); return GX_E_FORMAT; }
  }
  *out = b; *n = cnt; return GX_OK;
}
static int check_boxes(const gx_deck *d, const gx_box *b, gx_u32 n) {
  gx_u32 i; for (i = 0; i < n; i++) if (GX_BOX_HAS_STORY(b[i].kind) && b[i].ref && !gx_common_find_story(&d->c, b[i].ref)) return GX_E_FORMAT; return GX_OK;
}
static void in_points(gx_box *b, gx_u32 n, gx_u16 sh) {
  gx_u32 i; for (i = 0; i < n; i++) if (b[i].linew) gx_box_set_linew(&b[i], gx_box_linew(&b[i], sh), sh);
}
static int take_slide(gx_slide *sl, const gx_node *g) {
  const gx_node *s; int rc, have_h = 0, have_b = 0; gx_rbuf r;
  for (s = g->kids; s; s = s->next) {
    gx_rb_init(&r, s->data, s->len);
    if (!memcmp(s->tag, "SHDR", 4)) { sl->oid = gx_rb_u32(&r); sl->layout_oid = gx_rb_u32(&r); if (r.err || !gx_rb_eof(&r)) return GX_E_FORMAT; have_h = 1; }
    else if (!memcmp(s->tag, "BOXS", 4)) { if (have_b) return GX_E_FORMAT; if ((rc = gx_deck_rboxes(&r, &sl->boxes, &sl->nboxes))) return rc; if (!gx_rb_eof(&r)) return GX_E_FORMAT; have_b = 1; }
    else if (!memcmp(s->tag, "NOTE", 4)) { sl->notes_oid = gx_rb_u32(&r); if (r.err || !gx_rb_eof(&r)) return GX_E_FORMAT; }
    else if (!memcmp(s->tag, "TRAN", 4)) {
      sl->tran.kind = gx_rb_u8(&r); sl->tran.duration_ms = gx_rb_u16(&r); sl->tran.advance = gx_rb_u8(&r); sl->tran.delay_ms = gx_rb_u16(&r); sl->tran.dir = gx_rb_u8(&r);
      if (r.err || !gx_rb_eof(&r) || sl->tran.kind > GT_MAXKIND || sl->tran.advance > 1 || sl->tran.dir > 3) return GX_E_FORMAT;
    } else if ((rc = gx_deckx_take_slide(sl, s))) { if (rc < 0) return rc; }
    else if (gx_tag_critical(s->tag)) return GX_E_CRITICAL;
    else { gx_node *x = gx_node_clone(s); if (!x) return GX_E_NOMEM; gx_node_append(&sl->extras, x); }
  }
  return have_h ? GX_OK : GX_E_FORMAT;
}
static int load_deck(gx_deck *d, const gx_node *g) {
  const gx_node *k, *s; int rc, seen = 0; gx_rbuf r;
  for (k = g->kids; k; k = k->next) {
    if (!memcmp(k->tag, "DHDR", 4)) { gx_rb_init(&r, k->data, k->len); d->sw = gx_rb_u16(&r); d->sh = gx_rb_u16(&r); if (r.err || !gx_rb_eof(&r) || !d->sw || !d->sh) return GX_E_FORMAT; seen = 1; }
    else if (!memcmp(k->tag, "MAST", 4)) {
      for (s = k->kids; s; s = s->next) {
        gx_master *m;
        if (memcmp(s->tag, "MSTR", 4)) { if (gx_tag_critical(s->tag)) return GX_E_CRITICAL; continue; }
        m = (gx_master *)grow(d->masters, d->nmasters, sizeof *m); if (!m) return GX_E_NOMEM; d->masters = m; m += d->nmasters; memset(m, 0, sizeof *m); d->nmasters++;
        gx_rb_init(&r, s->data, s->len); m->oid = gx_rb_u32(&r); m->bg = gx_rb_u8(&r);
        if (r.err) return GX_E_FORMAT;
        if ((rc = gx_deck_rboxes(&r, &m->boxes, &m->nboxes))) return rc;
        if (!gx_rb_eof(&r)) return GX_E_FORMAT;
        gx_common_oid_floor(&d->c, m->oid);
      }
    } else if (!memcmp(k->tag, "LAYT", 4)) {
      for (s = k->kids; s; s = s->next) {
        gx_layout_def *l; gx_u32 np, j;
        if (memcmp(s->tag, "LYUT", 4)) { if (gx_tag_critical(s->tag)) return GX_E_CRITICAL; continue; }
        l = (gx_layout_def *)grow(d->layouts, d->nlayouts, sizeof *l); if (!l) return GX_E_NOMEM; d->layouts = l; l += d->nlayouts; memset(l, 0, sizeof *l); d->nlayouts++;
        gx_rb_init(&r, s->data, s->len); l->oid = gx_rb_u32(&r); l->master_oid = gx_rb_u32(&r); np = gx_rb_u8(&r);
        if (r.err) return GX_E_FORMAT;
        l->ph = (gx_ph *)gx_alloc(np * (gx_u32)sizeof(gx_ph) + 1); if (!l->ph) return GX_E_NOMEM; l->nph = np;
        for (j = 0; j < np; j++) { l->ph[j].role = gx_rb_u8(&r); l->ph[j].x = gx_rb_s16(&r); l->ph[j].y = gx_rb_s16(&r); l->ph[j].w = gx_rb_u16(&r); l->ph[j].h = gx_rb_u16(&r); l->ph[j].style_oid = gx_rb_u32(&r); }
        if (r.err || !gx_rb_eof(&r)) return GX_E_FORMAT;
        gx_common_oid_floor(&d->c, l->oid);
      }
    } else if (!memcmp(k->tag, "SLID", 4)) {
      gx_slide *sl;
      if (d->nslides >= GX_MAX_SLIDES) return GX_E_LIMIT;
      if (!d->nslides) {                  /* room for all that can follow, at once */
        gx_u32 n = 0; for (s = k; s && n < GX_MAX_SLIDES; s = s->next) n++;
        d->slides = (gx_slide *)gx_alloc(n * (gx_u32)sizeof *sl); if (!d->slides) return GX_E_NOMEM;
      }
      sl = d->slides; sl += d->nslides; memset(sl, 0, sizeof *sl); d->nslides++;
      if ((rc = take_slide(sl, k))) return rc;
      gx_common_oid_floor(&d->c, sl->oid);
    } else if ((rc = gx_deckx_take(d, k))) { if (rc < 0) return rc; }
    else if (gx_tag_critical(k->tag)) return GX_E_CRITICAL;
  }
  return seen ? GX_OK : GX_E_FORMAT;
}
int gx_deck_load(const void *data, gx_u32 len, gx_deck **out) {
  gx_node *list = NULL, *n; gx_deck *d = NULL; int rc, seen_head = 0, seen_deck = 0; gx_u32 i, j, high;
  *out = NULL;
  if ((rc = gx_parse(data, len, &list))) return rc;
  d = (gx_deck *)gx_alloc(sizeof *d); if (!d) { gx_node_free_list(list); return GX_E_NOMEM; }
  gx_common_init(&d->c, GFAM_DECK);
  for (n = list; n; n = n->next) {
    int consumed = 0;
    if (!seen_head && memcmp(n->tag, "HEAD", 4)) { rc = GX_E_FORMAT; goto bad; }
    if ((rc = gx_common_take(&d->c, n, &consumed))) goto bad;
    if (!memcmp(n->tag, "HEAD", 4)) { seen_head = 1; if (d->c.fam != GFAM_DECK) { rc = GX_E_FAMILY; goto bad; } if ((rc = gx_load_check_head(&d->c))) goto bad; }
    if (consumed) continue;
    if (!memcmp(n->tag, "DECK", 4)) { if (seen_deck) { rc = GX_E_FORMAT; goto bad; } if ((rc = load_deck(d, n))) goto bad; seen_deck = 1; }
    else if (!memcmp(n->tag, "IMAG", 4) || !gx_tag_critical(n->tag)) { gx_node *x = gx_node_clone(n); if (!x) { rc = GX_E_NOMEM; goto bad; } gx_node_append(&d->c.extras, x); }
    else { rc = GX_E_CRITICAL; goto bad; }
  }
  if (!seen_head || !seen_deck || !d->nmasters || !d->nlayouts) { rc = GX_E_FORMAT; goto bad; }
  /* no id twice. One above all before it is new; most files have nothing else, and comparing all pairs took seconds. */
  for (i = 0, high = 0; i < d->c.nstories; i++) {
    gx_u32 oid = d->c.stories[i]->oid;
    if (oid > high) high = oid; else for (j = 0; j < i; j++) if (d->c.stories[j]->oid == oid) { rc = GX_E_FORMAT; goto bad; }
  }
  for (i = 0; i < d->nlayouts; i++) if (!find_master(d, d->layouts[i].master_oid)) { rc = GX_E_FORMAT; goto bad; }
  for (i = 0; i < d->nmasters; i++) if (check_boxes(d, d->masters[i].boxes, d->masters[i].nboxes)) { rc = GX_E_FORMAT; goto bad; }
  for (i = 0, high = 0; i < d->nslides; i++) {
    const gx_slide *s = &d->slides[i];
    if (!gx_deck_find_layout(d, s->layout_oid) || check_boxes(d, s->boxes, s->nboxes) || (s->notes_oid && !gx_common_find_story(&d->c, s->notes_oid))) { rc = GX_E_FORMAT; goto bad; }
    if (s->oid > high) high = s->oid; else for (j = 0; j < i; j++) if (d->slides[j].oid == s->oid) { rc = GX_E_FORMAT; goto bad; }
  }
  /* pixel widths from older files become points */
  for (i = 0; i < d->nmasters; i++) in_points(d->masters[i].boxes, d->masters[i].nboxes, d->sh);
  for (i = 0; i < d->nlayouts; i++) in_points(d->layouts[i].boxes, d->layouts[i].nboxes, d->sh);
  for (i = 0; i < d->nslides; i++) in_points(d->slides[i].boxes, d->slides[i].nboxes, d->sh);
  in_points(d->nm.boxes, d->nm.nboxes, d->sh); in_points(d->hm.boxes, d->hm.nboxes, d->sh);
  gx_node_free_list(list); *out = d; return GX_OK;
bad:
  gx_node_free_list(list); gx_deck_free(d); return rc;
}

/* ---------- undo of some slides ---------- */
/* 's', the number of slides in the deck, at, n, del, then the stories and the slides as in a file */
static int put_story(const gx_deck *d, gx_u32 oid, gx_node **list) {
  int err = 0; gx_node *n; const gx_story *st = oid ? gx_common_find_story(&d->c, oid) : NULL;
  if (!st) return GX_OK;
  if (!(n = gx_story_to_node(st, &err))) return err ? err : GX_E_NOMEM;
  gx_node_append(list, n); return GX_OK;
}
int gx_slides_snap(const gx_deck *d, gx_u32 at, gx_u32 n, gx_u32 del, gx_wbuf *w) {
  gx_node *list = NULL, *g; gx_u32 i, j; int rc = GX_OK;
  if (at > d->nslides || n > d->nslides - at) return GX_E_FORMAT;
  gx_wb_u8(w, 's'); gx_wb_u16(w, (gx_u16)d->nslides); gx_wb_u16(w, (gx_u16)at); gx_wb_u16(w, (gx_u16)n); gx_wb_u16(w, (gx_u16)del);
  for (i = at; i < at + n && !rc; i++) {
    const gx_slide *s = &d->slides[i];
    for (j = 0; j < s->nboxes && !rc; j++) if (GX_BOX_HAS_STORY(s->boxes[j].kind)) rc = put_story(d, s->boxes[j].ref, &list);
    if (!rc) rc = put_story(d, s->notes_oid, &list);
    if (rc) break;
    if (!(g = gx_node_new("SLID", GX_F_GROUP))) { rc = GX_E_NOMEM; break; }
    gx_node_append(&list, g); rc = put_slide(s, g);
  }
  if (!rc) rc = gx_serialize(list, w);
  gx_node_free_list(list); return rc ? rc : w->err;
}
int gx_slides_swap(gx_deck *d, const gx_u8 *rec, gx_u32 len, gx_wbuf *inverse) {
  gx_rbuf r; gx_u32 total, at, n, del, i, j, k, ns = 0, nst = 0; gx_node *list = NULL, *x; gx_slide *in = NULL, *s; gx_story **st = NULL; int rc;
  gx_rb_init(&r, rec, len);
  if (gx_rb_u8(&r) != 's') return GX_E_FORMAT;
  total = gx_rb_u16(&r); at = gx_rb_u16(&r); n = gx_rb_u16(&r); del = gx_rb_u16(&r);
  if (r.err || at > d->nslides || del > d->nslides - at || d->nslides - del + n != total) return GX_E_FORMAT;
  if ((rc = gx_slides_snap(d, at, del, n, inverse))) return rc;
  if ((rc = gx_parse(rec + r.pos, len - r.pos, &list))) return rc;
  for (x = list; x; x = x->next) if (!memcmp(x->tag, "STRY", 4)) nst++; else ns++;
  /* everything that can fail comes first: the deck is whole until all of the slides are ready */
  in = (gx_slide *)gx_alloc((ns + 1) * (gx_u32)sizeof *in); st = (gx_story **)gx_alloc((nst + 1) * (gx_u32)sizeof *st);
  rc = !in || !st ? GX_E_NOMEM : ns != n ? GX_E_FORMAT : GX_OK;
  if (!rc && n) { s = (gx_slide *)gx_realloc(d->slides, (d->nslides + n) * (gx_u32)sizeof *s); if (s) d->slides = s; else rc = GX_E_NOMEM; }
  if (!rc && d->c.nstories + nst > d->c.capstories) {
    gx_story **p = (gx_story **)gx_realloc(d->c.stories, (d->c.nstories + nst) * (gx_u32)sizeof *p);
    if (p) { d->c.stories = p; d->c.capstories = d->c.nstories + nst; } else rc = GX_E_NOMEM;
  }
  for (x = list, i = j = 0; x && !rc; x = x->next) {
    if (memcmp(x->tag, "STRY", 4)) rc = take_slide(&in[i++], x);
    else if (!(st[j++] = gx_story_from_node(x, &rc)) && !rc) rc = GX_E_NOMEM;
  }
  gx_node_free_list(list);
  if (rc) {
    if (in) for (i = 0; i < ns; i++) free_slide(&in[i]);
    if (st) for (j = 0; j < nst; j++) gx_story_free(st[j]);
    gx_free(in); gx_free(st); return rc;
  }
  for (i = at; i < at + del; i++) {               /* stories that stay keep their place in the list; the others go */
    s = &d->slides[i];
    for (j = 0; j <= s->nboxes; j++) {
      gx_u32 oid = j < s->nboxes ? (GX_BOX_HAS_STORY(s->boxes[j].kind) ? s->boxes[j].ref : 0) : s->notes_oid;
      for (k = 0; k < nst && st[k]->oid != oid; k++) ;
      if (oid && k == nst) gx_deck_drop_box_story(d, oid);
    }
    free_slide(s);
  }
  for (k = 0; k < nst; k++) {
    for (j = 0; j < d->c.nstories && d->c.stories[j]->oid != st[k]->oid; j++) ;
    if (j < d->c.nstories) gx_story_free(d->c.stories[j]); else d->c.nstories++;
    d->c.stories[j] = st[k];
  }
  memmove(&d->slides[at + n], &d->slides[at + del], (size_t)((d->nslides - at - del) * (gx_u32)sizeof *in));
  memcpy(&d->slides[at], in, (size_t)(n * (gx_u32)sizeof *in));
  d->nslides = total;
  gx_free(in); gx_free(st); return GX_OK;
}
