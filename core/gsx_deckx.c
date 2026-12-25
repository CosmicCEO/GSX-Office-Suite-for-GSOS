/* GSX Deck, 0.7: deck and slide properties, layouts, master view, themes and schemes, arranging, slide size. */
#include "gsx_deck.h"
#include <string.h>

static void put8(gx_props *p, gx_u8 id, gx_u8 v) { gx_props_set(p, id, &v, 1); }

void gx_free_boxes(gx_box *b, gx_u32 n) {
  gx_u32 i; if (!b) return;
  for (i = 0; i < n; i++) gx_props_free(&b[i].p);
  gx_free(b);
}
int gx_copy_box(gx_box *to, const gx_box *from) {
  *to = *from; to->p.p = NULL; to->p.len = 0;
  return gx_props_copy(&to->p, &from->p);
}
static gx_box *push_box(gx_box **list, gx_u32 *n, const gx_box *b) {
  gx_box *p = (gx_box *)gx_realloc(*list, (*n + 1) * (gx_u32)sizeof(gx_box));
  if (!p) return NULL;
  *list = p; p[*n] = *b; return &p[(*n)++];
}
static int text_box(gx_deck *d, gx_box **list, gx_u32 *n, gx_u8 kind, gx_u8 role, int x, int y, int w, int h, const char *text) {
  gx_box b; gx_story *st;
  memset(&b, 0, sizeof b);
  b.oid = gx_common_new_oid(&d->c); b.kind = kind; b.role = role; b.x = (gx_s16)x; b.y = (gx_s16)y; b.w = (gx_u16)w; b.h = (gx_u16)h;
  b.fill = b.line = GX_NOCOLOR;
  if (GX_BOX_HAS_STORY(kind)) {
    if (!(st = gx_common_new_story(&d->c, 0))) return GX_E_NOMEM;
    if (gx_story_set_utf8(st, text, (gx_u32)strlen(text))) return GX_E_NOMEM;
    b.ref = st->oid;
  } else { b.line = 0; b.linew = 1; gx_box_set_linew(&b, gx_box_linew(&b, d->sh), d->sh); }
  return push_box(list, n, &b) ? GX_OK : GX_E_NOMEM;
}

/* ---------- layouts ---------- */
const char *gx_deck_layout_name(const gx_deck *d, gx_u32 i) {
  static const char *std[4] = { "Title Slide", "Title and Content", "Title Only", "Blank" };
  if (i >= d->nlayouts) return "";
  if (d->layouts[i].name[0]) return d->layouts[i].name;
  return i < 4 ? std[i] : "Layout";
}
int gx_deck_layout_index(const gx_deck *d, gx_u32 oid) {
  gx_u32 i; for (i = 0; i < d->nlayouts; i++) if (d->layouts[i].oid == oid) return (int)i;
  return -1;
}
int gx_deck_rename_layout(gx_deck *d, gx_u32 i, const char *name) {
  if (i >= d->nlayouts || !*name) return GX_E_FORMAT;
  strncpy(d->layouts[i].name, name, GX_NAME_LEN - 1); d->layouts[i].name[GX_NAME_LEN - 1] = 0; return GX_OK;
}
int gx_deck_insert_layout(gx_deck *d, const char *name) {
  gx_layout_def *l; gx_ph *ph;
  if (d->nlayouts >= 32) return GX_E_LIMIT;
  ph = (gx_ph *)gx_alloc(2 * (gx_u32)sizeof *ph); if (!ph) return GX_E_NOMEM;
  memset(ph, 0, 2 * sizeof *ph);
  ph[0].role = GR_TITLE; ph[0].x = 480; ph[0].y = 300; ph[0].w = (gx_u16)(d->sw - 960); ph[0].h = 600;
  ph[1].role = GR_BODY; ph[1].x = 480; ph[1].y = 1100; ph[1].w = (gx_u16)(d->sw - 960); ph[1].h = (gx_u16)(d->sh - 1420);
  l = (gx_layout_def *)gx_realloc(d->layouts, (d->nlayouts + 1) * (gx_u32)sizeof *l); if (!l) { gx_free(ph); return GX_E_NOMEM; }
  d->layouts = l; l += d->nlayouts; memset(l, 0, sizeof *l);
  l->oid = gx_common_new_oid(&d->c); l->master_oid = d->masters[0].oid; l->ph = ph; l->nph = 2;
  d->nlayouts++;
  gx_deck_rename_layout(d, d->nlayouts - 1, *name ? name : "Custom Layout");
  return (int)(d->nlayouts - 1);
}
static void drop_art(gx_deck *d, gx_box *b, gx_u32 n) {
  gx_u32 i; for (i = 0; i < n; i++) if (GX_BOX_HAS_STORY(b[i].kind) && b[i].ref) gx_deck_drop_box_story(d, b[i].ref);
  gx_free_boxes(b, n);
}
int gx_deck_delete_layout(gx_deck *d, gx_u32 i) {
  gx_u32 k;
  if (i >= d->nlayouts || d->nlayouts < 2) return GX_E_FORMAT;
  for (k = 0; k < d->nslides; k++) if (d->slides[k].layout_oid == d->layouts[i].oid) return GX_E_LIMIT;
  gx_free(d->layouts[i].ph); drop_art(d, d->layouts[i].boxes, d->layouts[i].nboxes);
  memmove(&d->layouts[i], &d->layouts[i + 1], (d->nlayouts - i - 1) * sizeof(gx_layout_def));
  d->nlayouts--; return GX_OK;
}

/* ---------- reset ---------- */
static void strip_formatting(gx_story *st) {
  static const gx_u8 cid[] = { GP_FONT, GP_SIZE, GP_FACE, GP_COLOR, GP_BG, GP_CAPS, GP_SPACING };
  static const gx_u8 pid[] = { GP_ALIGN, GP_INDENT_L, GP_INDENT_R, GP_INDENT_FIRST, GP_SPACE_BEFORE, GP_SPACE_AFTER, GP_LINE_SPACING, GP_TABS, GP_LIST };
  gx_u32 off, start = 0, pi; unsigned k;
  if (!st->tlen) return;
  for (k = 0; k < sizeof cid; k++) gx_story_format(st, 0, st->tlen, cid[k], NULL, 0);
  for (off = 0; off < st->tlen; off = start + st->pars[pi].len) {
    pi = gx_story_par_index(st, off, &start);
    for (k = 0; k < sizeof pid; k++) gx_story_par_prop(st, off, pid[k], NULL, 0);
  }
}
static int title_style(const gx_deck *d) {
  gx_u32 k; for (k = 0; k < d->c.nstyles; k++) if (!strcmp(d->c.styles[k].name, "Title")) return d->c.styles[k].id;
  return -1;
}
static int placed(gx_u8 role) { return role == GR_TITLE || role == GR_BODY || role == GR_SUBTITLE || role == GR_TEXT || role == GR_IMAGE || role == GR_TABLEPH; }
static int like(gx_u8 a, gx_u8 b) { return a == b || ((a == GR_BODY || a == GR_SUBTITLE) && (b == GR_BODY || b == GR_SUBTITLE)); }
int gx_deck_set_layout(gx_deck *d, gx_u32 i, gx_u32 oid) {
  gx_slide *s; const gx_layout_def *l = gx_deck_find_layout(d, oid); gx_u32 p, k; gx_u8 used[GX_MAX_BOXES];
  if (i >= d->nslides || !l) return GX_E_FORMAT;
  s = &d->slides[i];
  memset(used, 0, sizeof used);
  for (p = 0; p < l->nph; p++) {
    const gx_ph *h = &l->ph[p]; gx_box *b = NULL;
    for (k = 0; k < s->nboxes; k++) if (!used[k] && like(s->boxes[k].role, h->role)) { used[k] = 1; b = &s->boxes[k]; break; }
    if (!b) {
      int rc = gx_deck_add_box(d, s, h->role == GR_TABLEPH ? GB_TABLE : h->role == GR_IMAGE ? GB_RECT : GB_TEXT, h->x, h->y, h->w, h->h, &b);
      if (rc) return rc;
      used[s->nboxes - 1] = 1;
      if (b->kind == GB_TABLE) gx_story_set_utf8(gx_deck_box_story(d, b), "\t\t\n\t\t\n\t\t", 8);
    }
    b->role = h->role; b->x = h->x; b->y = h->y; b->w = h->w; b->h = h->h;
  }
  for (k = s->nboxes; k-- > 0; ) {          /* a placeholder the new layout does not have goes only if it is empty */
    const gx_story *st;
    if (used[k] || !placed(s->boxes[k].role) || s->boxes[k].kind != GB_TEXT) continue;
    st = gx_deck_box_story(d, &s->boxes[k]);
    if (!st || st->tlen <= 1) gx_deck_delete_box(d, s, k);
  }
  s->layout_oid = oid;
  gx_deck_slide_defaults(d, i);
  return GX_OK;
}
int gx_deck_reset_slide(gx_deck *d, gx_u32 i) {
  gx_slide *s; const gx_layout_def *l; gx_u32 p, k; gx_u8 used[GX_MAX_BOXES];
  if (i >= d->nslides) return GX_E_FORMAT;
  s = &d->slides[i];
  if (!(l = gx_deck_find_layout(d, s->layout_oid))) return GX_E_FORMAT;
  memset(used, 0, sizeof used);
  for (p = 0; p < l->nph; p++) {
    const gx_ph *h = &l->ph[p]; gx_box *b = NULL; gx_story *st;
    gx_u8 kind = h->role == GR_TABLEPH ? GB_TABLE : h->role == GR_IMAGE ? GB_RECT : GB_TEXT;
    for (k = 0; k < s->nboxes; k++) if (!used[k] && s->boxes[k].role == h->role) { used[k] = 1; b = &s->boxes[k]; break; }
    if (!b) {
      int rc = gx_deck_add_box(d, s, kind, h->x, h->y, h->w, h->h, &b);
      if (rc) return rc;
      b->role = h->role; used[s->nboxes - 1] = 1;
      if (kind == GB_TABLE) gx_story_set_utf8(gx_deck_box_story(d, b), "\t\t\n\t\t\n\t\t", 8);
    }
    b->x = h->x; b->y = h->y; b->w = h->w; b->h = h->h;
    if (kind == GB_TEXT) {
      b->fill = b->line = GX_NOCOLOR; b->linew = 0; gx_props_free(&b->p);
      if ((st = gx_deck_box_story(d, b))) {
        strip_formatting(st);
        if (h->role == GR_TITLE && title_style(d) >= 0 && st->tlen) {
          gx_u32 off, start = 0, pi;
          for (off = 0; off < st->tlen; off = start + st->pars[pi].len) { pi = gx_story_par_index(st, off, &start); gx_story_par_style(st, off, (gx_u8)title_style(d)); }
        }
      }
    }
  }
  gx_deck_slide_defaults(d, i);
  return GX_OK;
}

/* ---------- master view ---------- */
static int is_ph(gx_u8 role) { return role == GR_TITLE || role == GR_BODY || role == GR_SUBTITLE || role == GR_IMAGE || role == GR_TEXT || role == GR_TABLEPH; }
static const char *prompt_of(gx_u8 role) {
  switch (role) {
    case GR_TITLE: return "Click to edit title style";
    case GR_BODY: return "Click to edit text styles";
    case GR_SUBTITLE: return "Subtitle style";
    case GR_TABLEPH: return "Table\t\n\t";
    default: return "Text";
  }
}
static const gx_ph *model_ph(const gx_deck *d, gx_u8 role) {      /* what the slide master shows: the layouts' first such place */
  gx_u32 i, j, at = d->nlayouts > 1 ? 1 : 0;
  for (i = 0; i < d->nlayouts; i++) { const gx_layout_def *l = &d->layouts[(at + i) % d->nlayouts]; for (j = 0; j < l->nph; j++) if (l->ph[j].role == role) return &l->ph[j]; }
  return NULL;
}
static int ensure_side_masters(gx_deck *d) {
  int w = d->sw, h = d->sh;
  if (!d->nm.nboxes) {
    if (text_box(d, &d->nm.boxes, &d->nm.nboxes, GB_RECT, GR_IMAGE, w / 5, 100, w * 3 / 5, h * 3 / 5, "")) return GX_E_NOMEM;
    if (text_box(d, &d->nm.boxes, &d->nm.nboxes, GB_TEXT, GR_BODY, 200, h * 3 / 5 + 200, w - 400, h * 2 / 5 - 300, "Notes text")) return GX_E_NOMEM;
  }
  if (!d->hm.nboxes) {
    if (text_box(d, &d->hm.boxes, &d->hm.nboxes, GB_TEXT, GR_TITLE, 200, 100, w / 2, 300, "Header")) return GX_E_NOMEM;
    if (text_box(d, &d->hm.boxes, &d->hm.nboxes, GB_TEXT, GR_FOOTER, 200, h - 400, w / 2, 300, "Footer")) return GX_E_NOMEM;
  }
  return GX_OK;
}
static void take_boxes(gx_slide *pg, gx_box **list, gx_u32 *n) { pg->boxes = *list; pg->nboxes = *n; *list = NULL; *n = 0; }

int gx_deck_mv_open(gx_deck *d, gx_mview *mv) {
  gx_u32 n = d->nlayouts + 3, i, j; gx_slide *pg; int ts = title_style(d), r;
  if (mv->open) return GX_OK;
  if (ensure_side_masters(d)) return GX_E_NOMEM;
  pg = (gx_slide *)gx_alloc(n * (gx_u32)sizeof *pg); if (!pg) return GX_E_NOMEM;
  memset(pg, 0, (size_t)(n * sizeof *pg));
  for (i = 0; i < n; i++) { pg[i].oid = gx_common_new_oid(&d->c); pg[i].layout_oid = d->layouts[0].oid; }
  take_boxes(&pg[0], &d->masters[0].boxes, &d->masters[0].nboxes);
  for (r = GR_TITLE; r <= GR_BODY; r++) {
    const gx_ph *h = model_ph(d, (gx_u8)r);
    if (!h) continue;
    if (text_box(d, &pg[0].boxes, &pg[0].nboxes, GB_TEXT, (gx_u8)r, h->x, h->y, h->w, h->h, prompt_of((gx_u8)r))) goto fail;
    if (r == GR_TITLE && ts >= 0) { gx_story *st = gx_deck_box_story(d, &pg[0].boxes[pg[0].nboxes - 1]); gx_story_par_style(st, 0, (gx_u8)ts); }
  }
  for (i = 0; i < d->nlayouts; i++) {
    gx_layout_def *l = &d->layouts[i]; gx_slide *s = &pg[1 + i];
    s->layout_oid = l->oid;
    take_boxes(s, &l->boxes, &l->nboxes);
    for (j = 0; j < l->nph; j++) {
      const gx_ph *h = &l->ph[j]; gx_u8 kind = h->role == GR_TABLEPH ? GB_TABLE : h->role == GR_IMAGE ? GB_RECT : GB_TEXT;
      if (text_box(d, &s->boxes, &s->nboxes, kind, h->role, h->x, h->y, h->w, h->h, prompt_of(h->role))) goto fail;
      if (h->role == GR_TITLE && ts >= 0) { gx_story *st = gx_deck_box_story(d, &s->boxes[s->nboxes - 1]); gx_story_par_style(st, 0, (gx_u8)ts); }
    }
  }
  take_boxes(&pg[n - 2], &d->nm.boxes, &d->nm.nboxes);
  take_boxes(&pg[n - 1], &d->hm.boxes, &d->hm.nboxes);
  mv->slides = d->slides; mv->nslides = d->nslides; mv->open = 1;
  d->slides = pg; d->nslides = n;
  gx_deck_defaults(d);
  return GX_OK;
fail:
  mv->slides = d->slides; mv->nslides = d->nslides; mv->open = 1; d->slides = pg; d->nslides = n;
  gx_deck_mv_close(d, mv);
  return GX_E_NOMEM;
}
/* the master's text look goes into the named style */
static void restyle(gx_deck *d, const gx_box *b, int id) {
  gx_story *st = gx_deck_box_story(d, b); gx_style *s; gx_eff e; gx_u8 v[2];
  if (!st || !st->tlen || id < 0 || !(s = gx_common_style(&d->c, (gx_u8)id))) return;
  gx_eff_char(&d->c, st, 0, &e);
  put8(&s->props, GP_FONT, e.font); v[0] = (gx_u8)e.size8; v[1] = (gx_u8)(e.size8 >> 8); gx_props_set(&s->props, GP_SIZE, v, 2);
  put8(&s->props, GP_FACE, e.face);
  if (e.color != 255) put8(&s->props, GP_COLOR, e.color);
  if (b->role == GR_TITLE) put8(&s->props, GP_ALIGN, e.align);
}
static int same_place(int x, int y, int w, int h, const gx_ph *o) { return x == o->x && y == o->y && w == o->w && h == o->h; }
/* a master placeholder moved: the layouts and slides that sat where it was follow */
static void follow(gx_deck *d, gx_slide *slides, gx_u32 nslides, const gx_ph *old, const gx_box *now) {
  gx_u32 i, j;
  if (same_place(now->x, now->y, now->w, now->h, old)) return;
  for (i = 0; i < nslides; i++) for (j = 0; j < slides[i].nboxes; j++) {
    gx_box *b = &slides[i].boxes[j];
    if (b->role == old->role && same_place(b->x, b->y, b->w, b->h, old)) { b->x = now->x; b->y = now->y; b->w = now->w; b->h = now->h; }
  }
  for (i = 0; i < d->nlayouts; i++) for (j = 0; j < d->layouts[i].nph; j++) {
    gx_ph *h = &d->layouts[i].ph[j];
    if (h->role == old->role && same_place(h->x, h->y, h->w, h->h, old)) { h->x = now->x; h->y = now->y; h->w = now->w; h->h = now->h; }
  }
}
int gx_deck_mv_close(gx_deck *d, gx_mview *mv) {
  gx_slide *pg = d->slides; gx_u32 n = d->nslides, i, j, k; int rc = GX_OK, r;
  gx_ph old[2]; int have[2];
  if (!mv->open) return GX_OK;
  for (r = 0; r < 2; r++) { const gx_ph *h = model_ph(d, (gx_u8)(GR_TITLE + r)); have[r] = h != NULL; if (h) old[r] = *h; }
  /* layouts: placeholders become places again, the rest stays as art */
  for (i = 0; i < d->nlayouts && i + 3 < n; i++) {
    gx_layout_def *l = &d->layouts[i]; gx_slide *s = &pg[1 + i]; gx_ph *ph; gx_u32 np = 0;
    ph = (gx_ph *)gx_alloc((s->nboxes + 1) * (gx_u32)sizeof *ph);
    if (!ph) { rc = GX_E_NOMEM; continue; }
    for (j = 0, k = 0; j < s->nboxes; j++) {
      gx_box *b = &s->boxes[j];
      if (is_ph(b->role)) {
        gx_u32 m; memset(&ph[np], 0, sizeof *ph);
        ph[np].role = b->role; ph[np].x = b->x; ph[np].y = b->y; ph[np].w = b->w; ph[np].h = b->h;
        for (m = 0; m < l->nph; m++) if (l->ph[m].role == b->role) ph[np].style_oid = l->ph[m].style_oid;
        np++;
        if (GX_BOX_HAS_STORY(b->kind) && b->ref) gx_deck_drop_box_story(d, b->ref);
        gx_props_free(&b->p);
      } else s->boxes[k++] = *b;
    }
    gx_free(l->ph); l->ph = ph; l->nph = np;
    l->boxes = s->boxes; l->nboxes = k; s->boxes = NULL; s->nboxes = 0;
  }
  /* slide master */
  for (j = 0, k = 0; j < pg[0].nboxes; j++) {
    gx_box *b = &pg[0].boxes[j];
    if (b->role == GR_TITLE || b->role == GR_BODY) {
      r = b->role - GR_TITLE;
      restyle(d, b, r == 0 ? title_style(d) : 0);
      if (have[r]) follow(d, mv->slides, mv->nslides, &old[r], b);
      if (b->ref) gx_deck_drop_box_story(d, b->ref);
      gx_props_free(&b->p);
    } else pg[0].boxes[k++] = *b;
  }
  d->masters[0].boxes = pg[0].boxes; d->masters[0].nboxes = k; pg[0].boxes = NULL; pg[0].nboxes = 0;
  d->nm.boxes = pg[n - 2].boxes; d->nm.nboxes = pg[n - 2].nboxes;
  d->hm.boxes = pg[n - 1].boxes; d->hm.nboxes = pg[n - 1].nboxes;
  for (i = 0; i < n; i++) if (pg[i].notes_oid) gx_deck_drop_box_story(d, pg[i].notes_oid);
  gx_free(pg);
  d->slides = mv->slides; d->nslides = mv->nslides; mv->open = 0;
  return rc;
}

/* ---------- themes, colour and font schemes, effects, backgrounds ---------- */
const char *const gx_theme_names[] = { "Office", "Ocean", "Forest", "Sunset", "Slate", "Typewriter" };
const char *const gx_colors_names[] = { "Office", "Blue", "Green", "Red", "Violet", "Grayscale", "Warm" };
const char *const gx_fonts_names[] = { "Helvetica", "Times", "Helvetica / Times", "Times / Geneva", "Courier" };
const char *const gx_effect_names[] = { "Flat", "Shadow", "Heavy outline" };
const char *const gx_bgstyle_names[] = { "Plain", "Gradient", "Dark", "Pattern" };
const char *const gx_variant_names[] = { "Light", "Dark", "Shaded", "Patterned" };

static const gx_u16 colorSets[GX_NCOLORSETS][GX_SCHEME_SLOTS] = {
  { 0x000, 0xFFF, 0x007, 0x700, 0x070, 0x770, 0x707, 0x077 },
  { 0x007, 0xFFF, 0x007, 0x077, 0x77F, 0x707, 0x777, 0x7F7 },
  { 0x000, 0xFFF, 0x070, 0x770, 0x077, 0x7F0, 0x777, 0x7F7 },
  { 0x000, 0xFF7, 0x700, 0xF70, 0x770, 0x707, 0xF77, 0x777 },
  { 0x007, 0xFFF, 0x707, 0x77F, 0xF77, 0x007, 0x700, 0x777 },
  { 0x000, 0xFFF, 0x777, 0x000, 0x777, 0x000, 0x777, 0x000 },
  { 0x700, 0xFF7, 0xF70, 0x700, 0x770, 0x070, 0x707, 0x777 } };
static const char *const fontSets[GX_NFONTSETS][2] = { { "Helvetica", "Helvetica" }, { "Times", "Times" }, { "Helvetica", "Times" }, { "Times", "Geneva" }, { "Courier", "Courier" } };
/* colours, fonts, background style, effect */
static const gx_u8 themes[GX_NTHEMES][4] = { { 0, 0, 0, 0 }, { 1, 2, 1, 0 }, { 2, 1, 0, 1 }, { 6, 3, 1, 1 }, { 5, 0, 2, 2 }, { 3, 4, 3, 0 } };

static gx_u8 *prop_byte(gx_props *p, gx_u8 id) { gx_u32 n; const gx_u8 *v = gx_props_get(p, id, &n); return v && n ? (gx_u8 *)v : NULL; }
static void map_byte(gx_u8 *v, const gx_u8 *map, gx_u32 n) { if (v && *v < n) *v = map[*v]; }
static void map_boxes(gx_box *b, gx_u32 n, const gx_u8 *map, gx_u32 nm) {
  gx_u32 i;
  for (i = 0; i < n; i++) {
    map_byte(&b[i].fill, map, nm); map_byte(&b[i].line, map, nm);
    if (b[i].kind == GB_TABLE) {
      static gx_dtab t; gx_u32 len; int r, c;
      if (!gx_props_get(&b[i].p, BX_TABLE, &len)) continue;
      /* the blob keeps its own size; only the fill bytes change */
      { const gx_u8 *v = gx_props_get(&b[i].p, BX_TABLE, &len); gx_u8 *w = (gx_u8 *)v; gx_u32 at;
        if (len < 4) continue;
        t.rows = v[0]; t.cols = v[1]; at = 4 + 2u * t.cols + 2u * t.rows;
        for (r = 0; r < t.rows; r++) for (c = 0; c < t.cols; c++, at += 7) if (at + 7 <= len) map_byte(&w[at], map, nm); }
    }
  }
}
/* Give the scheme its own palette places 0..7; a deck from before 0.7 has other colours there. */
static int reserve_slots(gx_deck *d) {
  gx_u16 old[32], pal[32]; gx_u8 map[32]; gx_u32 nold = d->c.npalette, n = GX_SCHEME_SLOTS, i, j;
  if (gx_props_u8(&d->p, DP_SLOTS, 0)) return GX_OK;
  memcpy(old, d->c.palette, sizeof old);
  memcpy(pal, colorSets[0], sizeof colorSets[0]);
  for (i = 0; i < nold; i++) {
    for (j = 0; j < n && pal[j] != old[i]; j++) ;
    if (j == n) { if (n >= 32) return GX_E_LIMIT; pal[n++] = old[i]; }
    map[i] = (gx_u8)j;
  }
  memcpy(d->c.palette, pal, sizeof pal); d->c.npalette = (gx_u8)n;
  for (i = 0; i < d->nslides; i++) { map_boxes(d->slides[i].boxes, d->slides[i].nboxes, map, nold); map_byte(prop_byte(&d->slides[i].p, SL_BG) ? prop_byte(&d->slides[i].p, SL_BG) + 1 : NULL, map, nold); }
  for (i = 0; i < d->nmasters; i++) { map_boxes(d->masters[i].boxes, d->masters[i].nboxes, map, nold); map_byte(&d->masters[i].bg, map, nold); }
  for (i = 0; i < d->nlayouts; i++) map_boxes(d->layouts[i].boxes, d->layouts[i].nboxes, map, nold);
  map_boxes(d->nm.boxes, d->nm.nboxes, map, nold); map_boxes(d->hm.boxes, d->hm.nboxes, map, nold);
  for (i = 0; i < d->c.nstories; i++) {
    gx_story *s = d->c.stories[i];
    for (j = 0; j < s->nruns; j++) { map_byte(prop_byte(&s->runs[j].props, GP_COLOR), map, nold); map_byte(prop_byte(&s->runs[j].props, GP_BG), map, nold); }
    for (j = 0; j < s->npars; j++) { map_byte(prop_byte(&s->pars[j].props, GP_COLOR), map, nold); map_byte(prop_byte(&s->pars[j].props, GP_BG), map, nold); }
  }
  for (i = 0; i < d->c.nstyles; i++) { map_byte(prop_byte(&d->c.styles[i].props, GP_COLOR), map, nold); map_byte(prop_byte(&d->c.styles[i].props, GP_BG), map, nold); }
  put8(&d->p, DP_SLOTS, 1);
  return GX_OK;
}
static void set_slots(gx_deck *d, int set, int rotate) {
  int i;
  for (i = 0; i < GX_SCHEME_SLOTS; i++) d->c.palette[i] = colorSets[set][i < 2 ? i : 2 + (i - 2 + rotate) % 6];
  if (d->c.npalette < GX_SCHEME_SLOTS) d->c.npalette = GX_SCHEME_SLOTS;
}
int gx_deck_colors(gx_deck *d, int i) {
  int rc;
  if (i < 0 || i >= GX_NCOLORSETS) return GX_E_FORMAT;
  if ((rc = reserve_slots(d))) return rc;
  set_slots(d, i, 0); put8(&d->p, DP_COLORS, (gx_u8)i); return GX_OK;
}
static void style_font(gx_deck *d, int id, const char *name) {
  gx_style *s = id >= 0 ? gx_common_style(&d->c, (gx_u8)id) : NULL; int f = gx_common_add_font(&d->c, name);
  if (s && f >= 0) put8(&s->props, GP_FONT, (gx_u8)f);
}
int gx_deck_fonts(gx_deck *d, int i) {
  if (i < 0 || i >= GX_NFONTSETS) return GX_E_FORMAT;
  style_font(d, title_style(d), fontSets[i][0]); style_font(d, 0, fontSets[i][1]);
  put8(&d->p, DP_FONTS, (gx_u8)i); return GX_OK;
}
void gx_deck_effect(gx_deck *d, int i) { put8(&d->p, DP_EFFECT, (gx_u8)(i >= 0 && i < GX_NEFFECTS ? i : 0)); }
void gx_deck_bg_set(gx_deck *d, gx_slide *s, const gx_bg *bg) {
  gx_u32 i; gx_u8 v[3];
  if (bg) { v[0] = bg->kind; v[1] = bg->c1; v[2] = bg->c2; }
  if (s) { if (bg) gx_props_set(&s->p, SL_BG, v, 3); else gx_props_del(&s->p, SL_BG); return; }
  if (bg) gx_props_set(&d->p, DP_BG, v, 3); else gx_props_del(&d->p, DP_BG);
  for (i = 0; i < d->nslides; i++) gx_props_del(&d->slides[i].p, SL_BG);
}
int gx_deck_bg_get(const gx_deck *d, const gx_slide *s, gx_bg *bg) {
  gx_u32 n; const gx_u8 *v = NULL;
  if (s) v = gx_props_get(&s->p, SL_BG, &n);
  if (!v || n < 3) v = gx_props_get(&d->p, DP_BG, &n);
  if (v && n >= 3) { bg->kind = v[0]; bg->c1 = v[1]; bg->c2 = v[2]; return 1; }
  bg->kind = GFILL_SOLID; bg->c1 = bg->c2 = d->nmasters ? d->masters[0].bg : 1;
  return 0;
}
void gx_deck_bg_style(gx_deck *d, int i) {
  gx_bg b;
  if (reserve_slots(d) || i < 0 || i >= GX_NBGSTYLES) return;
  put8(&d->p, DP_BGSTYLE, (gx_u8)i);
  if (i == 0) { if (d->nmasters) d->masters[0].bg = 1; gx_deck_bg_set(d, NULL, NULL); return; }
  b.kind = (gx_u8)(i == 1 ? GFILL_GRADIENT : i == 2 ? GFILL_SOLID : GFILL_PATTERN);
  b.c1 = (gx_u8)(i == 2 ? 0 : 1); b.c2 = (gx_u8)(i == 2 ? 0 : i == 1 ? 6 : 4);
  gx_deck_bg_set(d, NULL, &b);
}
int gx_deck_variant(gx_deck *d, int i) {
  static const int style[GX_NVARIANTS] = { 0, 2, 1, 3 };
  int rc, set = gx_props_u8(&d->p, DP_COLORS, 0);
  if (i < 0 || i >= GX_NVARIANTS) return GX_E_FORMAT;
  if ((rc = reserve_slots(d))) return rc;
  set_slots(d, set < GX_NCOLORSETS ? set : 0, i);
  gx_deck_bg_style(d, style[i]);
  put8(&d->p, DP_VARIANT, (gx_u8)i); return GX_OK;
}
/* the theme's own art on the slide master (role GR_THEMEART, removed by the next theme) */
static int theme_art(gx_deck *d, int i) {
  gx_master *m = &d->masters[0]; gx_u32 j, k; gx_box b;
  for (j = 0, k = 0; j < m->nboxes; j++) { if (m->boxes[j].role == GR_THEMEART) gx_props_free(&m->boxes[j].p); else m->boxes[k++] = m->boxes[j]; }
  m->nboxes = k;
  if (i == 0) return GX_OK;
  memset(&b, 0, sizeof b);
  b.oid = gx_common_new_oid(&d->c); b.kind = GB_RECT; b.role = GR_THEMEART; b.line = GX_NOCOLOR; b.fill = (gx_u8)(2 + (i - 1) % 3);
  if (i == 1 || i == 3) { b.x = 0; b.y = (gx_s16)(d->sh - 250); b.w = d->sw; b.h = 250; }
  else if (i == 2) { b.x = 0; b.y = 0; b.w = 250; b.h = d->sh; }
  else { b.x = 0; b.y = 0; b.w = d->sw; b.h = 180; }
  return push_box(&m->boxes, &m->nboxes, &b) ? GX_OK : GX_E_NOMEM;
}
int gx_deck_theme(gx_deck *d, int i) {
  int rc;
  if (i < 0 || i >= GX_NTHEMES) return GX_E_FORMAT;
  if ((rc = gx_deck_colors(d, themes[i][0]))) return rc;
  if ((rc = gx_deck_fonts(d, themes[i][1]))) return rc;
  gx_deck_bg_style(d, themes[i][2]); gx_deck_effect(d, themes[i][3]);
  put8(&d->p, DP_THEME, (gx_u8)i); put8(&d->p, DP_VARIANT, 0);
  return theme_art(d, i);
}

/* ---------- arranging and size ---------- */
#define PICKED(m, i) ((m)[(i) >> 5] & ((gx_u32)1 << ((i) & 31)))
int gx_deck_align(const gx_deck *d, gx_slide *s, const gx_u32 mask[2], int how) {
  gx_box *b[GX_MAX_BOXES]; gx_u32 i, j, n = 0; long x0 = 32767, y0 = 32767, x1 = 0, y1 = 0, total = 0, at, gap;
  for (i = 0; i < s->nboxes && i < GX_MAX_BOXES; i++) if (PICKED(mask, i)) b[n++] = &s->boxes[i];
  if (!n) return GX_E_FORMAT;
  for (i = 0; i < n; i++) {
    if (b[i]->x < x0) x0 = b[i]->x;
    if (b[i]->y < y0) y0 = b[i]->y;
    if ((long)b[i]->x + b[i]->w > x1) x1 = (long)b[i]->x + b[i]->w;
    if ((long)b[i]->y + b[i]->h > y1) y1 = (long)b[i]->y + b[i]->h;
  }
  if (n == 1 || (how >= GAL_DIST_H && n < 3)) { x0 = 0; y0 = 0; x1 = d->sw; y1 = d->sh; }
  if (how < GAL_DIST_H) {
    for (i = 0; i < n; i++) switch (how) {
      case GAL_LEFT: b[i]->x = (gx_s16)x0; break;
      case GAL_CENTER: b[i]->x = (gx_s16)((x0 + x1 - b[i]->w) / 2); break;
      case GAL_RIGHT: b[i]->x = (gx_s16)(x1 - b[i]->w); break;
      case GAL_TOP: b[i]->y = (gx_s16)y0; break;
      case GAL_MIDDLE: b[i]->y = (gx_s16)((y0 + y1 - b[i]->h) / 2); break;
      default: b[i]->y = (gx_s16)(y1 - b[i]->h); break;
    }
    return GX_OK;
  }
  for (i = 1; i < n; i++) {                                     /* in order along the axis */
    gx_box *t = b[i];
    for (j = i; j > 0 && (how == GAL_DIST_H ? b[j - 1]->x > t->x : b[j - 1]->y > t->y); j--) b[j] = b[j - 1];
    b[j] = t;
  }
  for (i = 0; i < n; i++) total += how == GAL_DIST_H ? b[i]->w : b[i]->h;
  at = how == GAL_DIST_H ? x0 : y0;
  gap = (how == GAL_DIST_H ? x1 - x0 : y1 - y0) - total;
  /* two objects spread over the slide get equal space outside them too */
  if (n < 3) { gap /= (long)(n + 1); at += gap; } else gap /= (long)(n - 1);
  for (i = 0; i < n; i++) {
    if (how == GAL_DIST_H) { b[i]->x = (gx_s16)at; at += b[i]->w + gap; } else { b[i]->y = (gx_s16)at; at += b[i]->h + gap; }
  }
  return GX_OK;
}
static void scale_boxes(gx_box *b, gx_u32 n, long w, long h, long sw, long sh) {
  gx_u32 i;
  for (i = 0; i < n; i++) { b[i].x = (gx_s16)(b[i].x * w / sw); b[i].w = (gx_u16)(b[i].w * w / sw); b[i].y = (gx_s16)(b[i].y * h / sh); b[i].h = (gx_u16)(b[i].h * h / sh); }
}
int gx_deck_set_size(gx_deck *d, gx_u16 w, gx_u16 h) {
  gx_u32 i, j; long sw = d->sw, sh = d->sh;
  if (w < 576 || h < 576 || w > 16128 || h > 16128) return GX_E_FORMAT;     /* 1 to 28 inches */
  for (i = 0; i < d->nslides; i++) scale_boxes(d->slides[i].boxes, d->slides[i].nboxes, w, h, sw, sh);
  for (i = 0; i < d->nmasters; i++) scale_boxes(d->masters[i].boxes, d->masters[i].nboxes, w, h, sw, sh);
  for (i = 0; i < d->nlayouts; i++) {
    scale_boxes(d->layouts[i].boxes, d->layouts[i].nboxes, w, h, sw, sh);
    for (j = 0; j < d->layouts[i].nph; j++) { gx_ph *p = &d->layouts[i].ph[j]; p->x = (gx_s16)((long)p->x * w / sw); p->w = (gx_u16)((long)p->w * w / sw); p->y = (gx_s16)((long)p->y * h / sh); p->h = (gx_u16)((long)p->h * h / sh); }
  }
  scale_boxes(d->nm.boxes, d->nm.nboxes, w, h, sw, sh); scale_boxes(d->hm.boxes, d->hm.nboxes, w, h, sw, sh);
  d->sw = w; d->sh = h; return GX_OK;
}

int gx_story_paste_from(gx_story *dst, gx_u32 at, const gx_story *src, gx_u32 off, gx_u32 n) {
  gx_u32 r, rs = 0, lo, hi; int rc;
  if (!n || off > src->tlen || n > src->tlen - off) return GX_E_FORMAT;
  { gx_u32 i, from = off, done = 0;                       /* markers go in one at a time, with their records */
    for (i = off; i <= off + n; i++) {
      if (i < off + n && !gx_is_marker(src->text[i])) continue;
      if (i > from) { if ((rc = gx_story_insert(dst, at + from - off, src->text + from, i - from))) return rc; if (done) gx_story_undo_join(dst); done = 1; }
      if (i < off + n) {
        const gx_mark *m = &src->marks[gx_story_marker_index(src, i)];
        if ((rc = gx_story_insert_marker(dst, at + i - off, src->text[i], m->data, m->len))) return rc;
        if (done) gx_story_undo_join(dst);
        done = 1;
      }
      from = i + 1;
    } }
  for (r = 0; r < src->nruns; rs += src->runs[r].len, r++) {
    gx_rbuf rb;
    lo = rs > off ? rs : off; hi = rs + src->runs[r].len < off + n ? rs + src->runs[r].len : off + n;
    if (lo >= hi) continue;
    if (src->runs[r].style && gx_story_set_run_style(dst, at + lo - off, hi - lo, src->runs[r].style) == GX_OK) gx_story_undo_join(dst);
    gx_rb_init(&rb, src->runs[r].props.p, src->runs[r].props.len);
    while (!gx_rb_eof(&rb)) {
      gx_u8 id = gx_rb_u8(&rb); gx_u32 len = gx_rb_vu(&rb); const gx_u8 *v = gx_rb_take(&rb, len);
      if (rb.err) break;
      if (gx_story_format(dst, at + lo - off, hi - lo, id, v, len) == GX_OK) gx_story_undo_join(dst);
    }
  }
  return GX_OK;
}

/* ---------- file ---------- */
static void wprops(gx_wbuf *w, const gx_box *b, gx_u32 n) {
  gx_u32 i, c = 0;
  for (i = 0; i < n; i++) if (b[i].p.len) c++;
  gx_wb_u16(w, (gx_u16)c);
  for (i = 0; i < n; i++) if (b[i].p.len) { gx_wb_u16(w, (gx_u16)i); gx_wb_vu(w, b[i].p.len); gx_wb_bytes(w, b[i].p.p, b[i].p.len); }
}
static int rprop_blob(gx_rbuf *r, gx_props *p, gx_u32 len) {
  const gx_u8 *v = gx_rb_take(r, len);
  if (r->err || (len && !gx_props_valid(v, len))) return GX_E_FORMAT;
  gx_props_free(p);
  if (!len) return GX_OK;
  if (!(p->p = (gx_u8 *)gx_alloc(len))) return GX_E_NOMEM;
  memcpy(p->p, v, len); p->len = len; return GX_OK;
}
static int rprops(gx_rbuf *r, gx_box *b, gx_u32 n) {
  gx_u32 c = gx_rb_u16(r), k; int rc;
  for (k = 0; k < c && !r->err; k++) {
    gx_u32 i = gx_rb_u16(r), len = gx_rb_vu(r);
    if (r->err || i >= n) return GX_E_FORMAT;
    if ((rc = rprop_blob(r, &b[i].p, len))) return rc;
  }
  return r->err ? GX_E_FORMAT : GX_OK;
}
static int has_props(const gx_box *b, gx_u32 n) { gx_u32 i; for (i = 0; i < n; i++) if (b[i].p.len) return 1; return 0; }
int gx_deckx_save_slide(const gx_slide *s, gx_node *g) {
  gx_wbuf w; int rc;
  if (s->p.len) { gx_wb_init(&w); gx_wb_bytes(&w, s->p.p, s->p.len); if ((rc = gx_deck_put(g, "xSPR", &w))) return rc; }
  if (has_props(s->boxes, s->nboxes)) { gx_wb_init(&w); wprops(&w, s->boxes, s->nboxes); if ((rc = gx_deck_put(g, "xBXP", &w))) return rc; }
  return GX_OK;
}
int gx_deckx_take_slide(gx_slide *s, const gx_node *k) {
  gx_rbuf r; int rc;
  gx_rb_init(&r, k->data, k->len);
  if (!memcmp(k->tag, "xSPR", 4)) rc = rprop_blob(&r, &s->p, k->len);
  else if (!memcmp(k->tag, "xBXP", 4)) rc = rprops(&r, s->boxes, s->nboxes);
  else return 0;
  return rc ? rc : 1;
}
static int save_side(gx_node *g, const char *tag, const gx_master *m) {
  gx_wbuf w;
  if (!m->nboxes) return GX_OK;
  gx_wb_init(&w); gx_deck_wboxes(&w, m->boxes, m->nboxes); wprops(&w, m->boxes, m->nboxes);
  return gx_deck_put(g, tag, &w);
}
int gx_deckx_save(const gx_deck *d, gx_node *g) {
  gx_wbuf w; int rc; gx_u32 i;
  if (d->p.len) { gx_wb_init(&w); gx_wb_bytes(&w, d->p.p, d->p.len); if ((rc = gx_deck_put(g, "xDPR", &w))) return rc; }
  if (d->nmasters && has_props(d->masters[0].boxes, d->masters[0].nboxes)) { gx_wb_init(&w); wprops(&w, d->masters[0].boxes, d->masters[0].nboxes); if ((rc = gx_deck_put(g, "xMBP", &w))) return rc; }
  for (i = 0; i < d->nlayouts; i++) {
    const gx_layout_def *l = &d->layouts[i];
    if (!l->name[0] && !l->nboxes) continue;
    gx_wb_init(&w); gx_wb_u32(&w, l->oid); gx_wb_pstr(&w, l->name); gx_deck_wboxes(&w, l->boxes, l->nboxes); wprops(&w, l->boxes, l->nboxes);
    if ((rc = gx_deck_put(g, "xLYX", &w))) return rc;
  }
  if ((rc = save_side(g, "xNMA", &d->nm))) return rc;
  return save_side(g, "xHMA", &d->hm);
}
static int stories_present(const gx_deck *d, const gx_box *b, gx_u32 n) {
  gx_u32 i; for (i = 0; i < n; i++) if (GX_BOX_HAS_STORY(b[i].kind) && b[i].ref && !gx_common_find_story(&d->c, b[i].ref)) return 0;
  return 1;
}
static int load_boxes(const gx_deck *d, gx_rbuf *r, gx_box **out, gx_u32 *n) {
  int rc;
  if (*out) return GX_E_FORMAT;
  if ((rc = gx_deck_rboxes(r, out, n))) return rc;
  if (!stories_present(d, *out, *n)) return GX_E_FORMAT;
  return rprops(r, *out, *n);
}
int gx_deckx_take(gx_deck *d, const gx_node *k) {
  gx_rbuf r; int rc = GX_OK;
  gx_rb_init(&r, k->data, k->len);
  if (!memcmp(k->tag, "xDPR", 4)) rc = rprop_blob(&r, &d->p, k->len);
  else if (!memcmp(k->tag, "xMBP", 4)) { if (!d->nmasters) return GX_E_FORMAT; rc = rprops(&r, d->masters[0].boxes, d->masters[0].nboxes); }
  else if (!memcmp(k->tag, "xLYX", 4)) {
    gx_u32 oid = gx_rb_u32(&r); int i = gx_deck_layout_index(d, oid);
    if (r.err || i < 0 || gx_rb_pstr(&r, d->layouts[i].name, GX_NAME_LEN)) return GX_E_FORMAT;
    rc = load_boxes(d, &r, &d->layouts[i].boxes, &d->layouts[i].nboxes);
  }
  else if (!memcmp(k->tag, "xNMA", 4)) rc = load_boxes(d, &r, &d->nm.boxes, &d->nm.nboxes);
  else if (!memcmp(k->tag, "xHMA", 4)) rc = load_boxes(d, &r, &d->hm.boxes, &d->hm.nboxes);
  else return 0;
  return rc ? rc : 1;
}

/* ---------- 0.7.2: fonts, date, line geometry ---------- */
/* runs of a table's text with no font or size of their own: with font >= 0 they get it. The number of such runs. */
static int plain_runs(const gx_deck *d, const gx_box *list, gx_u32 nb, int font) {
  gx_u32 i; int n = 0;
  for (i = 0; i < nb; i++) {
    gx_story *st = list[i].kind == GB_TABLE ? gx_deck_box_story(d, &list[i]) : NULL; gx_u32 pos = 0;
    while (st && pos < st->tlen) {
      gx_u32 rs = 0, len, k, ln; const gx_run *run = &st->runs[gx_story_run_index(st, pos, &rs)];
      len = run->len;
      if (!gx_props_get(&run->props, GP_FONT, &ln) && !gx_props_get(&run->props, GP_SIZE, &ln)) {
        for (k = rs; k < rs + len && st->text[k] < 32 && st->text[k] != GM_FIELD; k++) ;
        if (font >= 0) { gx_u8 v = (gx_u8)font; if (gx_story_format(st, rs, len, GP_FONT, &v, 1) == GX_OK) n++; }
        else if (k < rs + len) n++;                  /* only text the user can see counts */
      }
      pos = rs + len;
    }
  }
  return n;
}
static int plain_tables(const gx_deck *d, int font) {
  gx_u32 i; int n = plain_runs(d, d->nm.boxes, d->nm.nboxes, font) + plain_runs(d, d->hm.boxes, d->hm.nboxes, font);
  for (i = 0; i < d->nslides; i++) n += plain_runs(d, d->slides[i].boxes, d->slides[i].nboxes, font);
  for (i = 0; i < d->nmasters; i++) n += plain_runs(d, d->masters[i].boxes, d->masters[i].nboxes, font);
  for (i = 0; i < d->nlayouts; i++) n += plain_runs(d, d->layouts[i].boxes, d->layouts[i].nboxes, font);
  return n;
}
int gx_deck_plain_table_text(const gx_deck *d) { return plain_tables(d, -1) != 0; }
int gx_deck_replace_font(gx_deck *d, const char *from, const char *to) {
  gx_u32 i; int n = 0;
  if (!strcmp(from, to)) return 0;
  if (!strcmp(from, "Shaston") && gx_deck_plain_table_text(d)) {   /* give that text the font, then rename it with the rest */
    int f = gx_common_add_font(&d->c, from);
    if (f >= 0) n = plain_tables(d, f);
  }
  for (i = 0; i < d->c.nfonts; i++) if (!strcmp(d->c.fonts[i].name, from)) {
    memset(d->c.fonts[i].name, 0, sizeof d->c.fonts[i].name); strncpy(d->c.fonts[i].name, to, sizeof d->c.fonts[i].name - 1);
    d->c.fonts[i].nsubs = 0; n++;                  /* every reference is by place in this list */
  }
  return n;
}
int gx_deck_master_date(gx_deck *d, int fmt, const char *fixed) {
  gx_box *b; gx_story *st; int rc; gx_u8 rec[3];
  gx_deck_master_box(d, GR_DATE, NULL);
  if (fmt < 0) return GX_OK;
  if ((rc = gx_deck_master_box(d, GR_DATE, fixed ? fixed : ""))) return rc;
  b = gx_deck_master_find(d, GR_DATE);
  b->x = (gx_s16)((long)d->sw * 25 / 48); b->w = (gx_u16)((long)d->sw * 7 / 24);       /* between footer and number */
  b->y = (gx_s16)((long)d->sh * 65 / 72);
  if (fixed) return GX_OK;
  st = gx_deck_box_story(d, b); rec[0] = GFD_DATE; rec[1] = (gx_u8)fmt; rec[2] = 0;
  return gx_story_insert_marker(st, 0, GM_FIELD, rec, 3);
}

gx_u16 gx_box_linew(const gx_box *b, gx_u16 sh) {
  gx_u32 n; const gx_u8 *v = gx_props_get(&b->p, BX_LINEPT, &n); long u;
  if (v && n >= 2) return (gx_u16)(v[0] | (v[1] << 8));
  u = ((long)b->linew * sh + 11) / 12;              /* a pixel is sh / 150 deck units; rounded up so it draws as before */
  return (gx_u16)(u > 65535L ? 65535L : u);
}
void gx_box_set_linew(gx_box *b, gx_u16 pt100, gx_u16 sh) {
  gx_u8 v[2]; long px = ((long)pt100 * 12 + sh / 2) / sh;
  b->linew = (gx_u8)(px > 255 ? 255 : pt100 && !px ? 1 : px);
  v[0] = (gx_u8)pt100; v[1] = (gx_u8)(pt100 >> 8);
  if (pt100) gx_props_set(&b->p, BX_LINEPT, v, 2); else gx_props_del(&b->p, BX_LINEPT);
}
int gx_line_px(gx_u16 pt100, int page_h, gx_u16 sh) {
  long w = ((long)pt100 * 8 * page_h + (long)sh * 50) / ((long)sh * 100);
  return w < 1 ? 1 : (int)w;
}

/* Lines are worked out in a space with square units: X = 4 * column, Y = 8 * row. */
static long root(long v) { long r = 0, b = 1L << 30; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return r; }
void gx_dash_seg(int x0, int y0, int x1, int y1, int w, int dash, gx_seg_fn f, void *ctx) {
  static const unsigned char pat[GLD_N][4] = { { 0, 0, 0, 0 }, { 4, 3, 4, 3 }, { 1, 2, 1, 2 }, { 4, 2, 1, 2 }, { 8, 3, 8, 3 } };
  long dx = x1 - x0, dy = y1 - y0, len = root(dx * dx / 4 + dy * dy), t = 0, unit = w < 3 ? 3 : w; int i;
  if (dash <= 0 || dash >= GLD_N || len <= 0) { f(ctx, x0, y0, x1, y1); return; }
  for (i = 0; t < len; i = (i + 2) & 3) {
    long a = t, b = t + pat[dash][i] * unit;
    if (b > len) b = len;
    f(ctx, x0 + (int)(dx * a / len), y0 + (int)(dy * a / len), x0 + (int)(dx * b / len), y0 + (int)(dy * b / len));
    t += (long)(pat[dash][i] + pat[dash][i + 1]) * unit;
  }
}
static void span(gx_span_fn f, void *ctx, int y, long a, long b) {       /* a, b in X units */
  int x0 = (int)((a + 2) >> 2), x1 = (int)((b + 2) >> 2);
  f(ctx, y, x0, x1 > x0 ? x1 : x0 + 1);
}
void gx_thick_seg(int px0, int py0, int px1, int py1, int w, int cap, gx_span_fn f, void *ctx) {
  long x0 = px0 * 4L, y0 = py0 * 8L, x1 = px1 * 4L, y1 = py1 * 8L, dx = x1 - x0, dy = y1 - y0, len = root(dx * dx + dy * dy), hw = w * 4L, nx, ny, qx[4], qy[4], lo, hi, Y; int i, y;
  if (!len) { dx = 8; len = 8; }
  if (cap == GLC_SQUARE) { x0 -= dx * hw / len; y0 -= dy * hw / len; x1 += dx * hw / len; y1 += dy * hw / len; }
  nx = -dy * hw / len; ny = dx * hw / len;
  qx[0] = x0 + nx; qy[0] = y0 + ny; qx[1] = x1 + nx; qy[1] = y1 + ny; qx[2] = x1 - nx; qy[2] = y1 - ny; qx[3] = x0 - nx; qy[3] = y0 - ny;
  lo = hi = qy[0]; for (i = 1; i < 4; i++) { if (qy[i] < lo) lo = qy[i]; if (qy[i] > hi) hi = qy[i]; }
  for (y = (int)(lo >> 3); y <= (int)(hi >> 3); y++) {               /* rows whose middle is inside */
    long a = 0x7FFFFFFFL, b = -0x7FFFFFFFL;
    Y = y * 8L + 4;
    if (Y < lo || Y > hi) continue;
    for (i = 0; i < 4; i++) {
      long ax = qx[i], ay = qy[i], bx = qx[(i + 1) & 3], by = qy[(i + 1) & 3], X;
      if ((Y < ay && Y < by) || (Y > ay && Y > by)) continue;
      if (ay == by) { if (ax < a) a = ax; if (ax > b) b = ax; X = bx; } else X = ax + (bx - ax) * (Y - ay) / (by - ay);
      if (X < a) a = X; if (X > b) b = X;
    }
    if (a <= b) span(f, ctx, y, a, b);
  }
  if (cap == GLC_ROUND)
    for (i = 0; i < 2; i++) {
      long cx = i ? x1 : x0, cy = i ? y1 : y0;
      for (y = (int)((cy - hw) >> 3); y <= (int)((cy + hw) >> 3); y++) {
        long d = y * 8L + 4 - cy, r;
        if (d < -hw || d > hw) continue;
        r = root(hw * hw - d * d); span(f, ctx, y, cx - r, cx + r);
      }
    }
}
/* The frame of a rectangle, inside it, w rows thick and 2w columns at the sides; corners per join. */
void gx_thick_frame(int x0, int y0, int x1, int y1, int w, int join, gx_span_fn f, void *ctx) {
  int y, r = w * 2, solid = join & GLJ_SOLID;          /* r: how far the corner treatment reaches, rows */
  join &= ~GLJ_SOLID;
  if (r > (y1 - y0) / 2) r = (y1 - y0) / 2;
  for (y = y0; y < y1; y++) {
    int d = y - y0 < y1 - 1 - y ? y - y0 : y1 - 1 - y, in = 0;
    if (d < r && join == GLJ_BEVEL) in = (r - d) * 2;
    else if (d < r && join == GLJ_ROUND) { long k = 2L * (r - d) - 1; in = (int)(r * 2 - root(4L * r * r - k * k)); }
    if (d < w || solid) f(ctx, y, x0 + in, x1 - in);
    else { f(ctx, y, x0 + in, x0 + 2 * w > x0 + in ? x0 + 2 * w : x0 + in + 1); f(ctx, y, x1 - 2 * w < x1 - in ? x1 - 2 * w : x1 - in - 1, x1 - in); }
  }
}
