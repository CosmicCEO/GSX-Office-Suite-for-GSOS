#include "gsx_doc.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* Named styles and templates for Write. Style ids share one space with table styles; kind tells them apart. */
static const char *builtinName[] = {"Normal", "Heading 1", "Heading 2", "Heading 3", "Title", "Strong", "Emphasis"};
static const gx_u8 runIds[] = {GP_FONT, GP_SIZE, GP_FACE, GP_COLOR, GP_BG};
static const gx_u8 parIds[] = {GP_ALIGN, GP_INDENT_L, GP_INDENT_R, GP_INDENT_FIRST, GP_SPACE_BEFORE, GP_SPACE_AFTER, GP_LINE_SPACING, GP_LIST};
static const char *faceWord[] = {"bold", "italic", "underline"};
static const char *alignWord[] = {"left", "center", "right", "justify"};
static const char *colorWord[] = {"black", "red", "blue", "green"};
static const gx_u16 colorRgb[] = {0x000, 0x700, 0x007, 0x070};

static void set8(gx_props *p, gx_u8 id, gx_u8 v) { gx_props_set(p, id, &v, 1); }
static void set16(gx_props *p, gx_u8 id, int v) { gx_u8 b[2]; b[0] = (gx_u8)v; b[1] = (gx_u8)((v >> 8) & 255); gx_props_set(p, id, b, 2); }

int gx_style_find(const gx_wdoc *d, const char *name) {
  gx_u32 i;
  for (i = 0; i < d->c.nstyles; i++) if (!strcmp(d->c.styles[i].name, name)) return d->c.styles[i].id;
  return -1;
}
int gx_style_heading3(gx_wdoc *d) {
  int id = gx_style_find(d, "Heading 3"); gx_props *p;
  if (id >= 0) return id;
  id = gx_common_add_style(&d->c, GS_PARA, "Heading 3", 0);
  if (id < 0) return -1;
  p = &gx_common_style(&d->c, (gx_u8)id)->props;
  set8(p, GP_FONT, 1); set16(p, GP_SIZE, 96); set8(p, GP_FACE, GF_BOLD); set16(p, GP_SPACE_BEFORE, 48); set16(p, GP_SPACE_AFTER, 24);
  return id;
}
int gx_style_builtin(const gx_wdoc *d, int id) {
  const gx_style *st = gx_common_style(&d->c, (gx_u8)id); int i;
  if (!st) return 0;
  for (i = 0; i < 7; i++) if (!strcmp(st->name, builtinName[i])) return 1;
  return 0;
}

/* the look of the text at off, written into a style's properties */
static void capture(gx_wdoc *d, const gx_story *s, gx_u32 off, gx_style *st) {
  gx_eff c, p;
  gx_eff_char(&d->c, s, off, &c); gx_eff_par(&d->c, s, off, &p);
  set8(&st->props, GP_FONT, c.font); set16(&st->props, GP_SIZE, c.size8); set8(&st->props, GP_FACE, c.face);
  if (c.color != 255) set8(&st->props, GP_COLOR, c.color); else gx_props_del(&st->props, GP_COLOR);
  if (st->kind != GS_PARA) return;
  set8(&st->props, GP_ALIGN, p.align);
  set16(&st->props, GP_INDENT_L, p.list ? p.indent_l - GX_LIST_INDENT * (p.level + 1) : p.indent_l);
  set16(&st->props, GP_INDENT_R, p.indent_r); set16(&st->props, GP_INDENT_FIRST, p.indent_first);
  set16(&st->props, GP_SPACE_BEFORE, p.space_before); set16(&st->props, GP_SPACE_AFTER, p.space_after); set16(&st->props, GP_LINE_SPACING, p.line_pct);
}
int gx_style_capture(gx_wdoc *d, const gx_story *s, gx_u32 off, gx_u8 kind, const char *name) {
  int id; gx_u32 st;
  if (!name[0] || gx_style_find(d, name) >= 0) return -1;
  id = gx_common_add_style(&d->c, kind, name, kind == GS_PARA ? s->pars[gx_story_par_index(s, off, &st)].style : 255);
  if (id < 0) return -1;
  capture(d, s, off, gx_common_style(&d->c, (gx_u8)id));
  return id;
}

/* drop direct run formatting of [off, off+n) as part of the step already begun */
static void strip_runs(gx_story *s, gx_u32 off, gx_u32 n, int joined) {
  int i;
  for (i = 0; i < 5; i++) if (gx_story_format(s, off, n, runIds[i], NULL, 0) == GX_OK) { if (joined || i) gx_story_undo_join(s); }
}
int gx_style_update(gx_wdoc *d, gx_story *s, gx_u32 off, int id) {
  gx_style *st = gx_common_style(&d->c, (gx_u8)id); gx_u32 start, p; int i;
  if (!st) return GX_E_FORMAT;
  if (off >= s->tlen) off = s->tlen - 1;
  if (st->kind == GS_CHAR) { capture(d, s, off, st); return GX_OK; }
  capture(d, s, off, st);
  p = gx_story_par_index(s, off, &start);
  gx_story_par_style(s, start, (gx_u8)id);
  for (i = 0; i < 7; i++) if (gx_story_par_prop(s, start, parIds[i], NULL, 0) == GX_OK) gx_story_undo_join(s);   /* the list stays */
  strip_runs(s, start, s->pars[p].len, 1);
  return GX_OK;
}

void gx_style_describe(const gx_wdoc *d, int id, char *out) {
  const gx_style *st = gx_common_style(&d->c, (gx_u8)id); const gx_u8 *v; gx_u32 n; int i, face, col;
  out[0] = 0;
  if (!st) return;
  if ((v = gx_props_get(&st->props, GP_FONT, &n)) && v[0] < d->c.nfonts) sprintf(out, "%.20s ", d->c.fonts[v[0]].name);
  if (gx_props_get(&st->props, GP_SIZE, &n)) sprintf(out + strlen(out), "%u ", (unsigned)(gx_props_u16(&st->props, GP_SIZE, 96) / 8));
  face = gx_props_u8(&st->props, GP_FACE, 0);
  for (i = 0; i < 3; i++) if (face & (1 << i)) { strcat(out, faceWord[i]); strcat(out, " "); }
  col = gx_props_u8(&st->props, GP_COLOR, 255);
  if (col < d->c.npalette) for (i = 1; i < 4; i++) if (d->c.palette[col] == colorRgb[i]) { strcat(out, colorWord[i]); strcat(out, " "); }
  if (st->kind == GS_PARA && gx_props_get(&st->props, GP_ALIGN, &n)) strcat(out, alignWord[gx_props_u8(&st->props, GP_ALIGN, 0) & 3]);
  n = (gx_u32)strlen(out);
  if (n && out[n - 1] == ' ') out[n - 1] = 0;
}
int gx_style_modify(gx_wdoc *d, int id, const char *text) {
  gx_style *st = gx_common_style(&d->c, (gx_u8)id); char w[24]; int i, k, font = -1, size = 0, face = 0, align = -1, col = -1; const char *p = text;
  static const char *fonts[] = {"Shaston", "Geneva", "Helvetica", "Times", "Courier", "Venice"};
  if (!st) return GX_E_FORMAT;
  for (;;) {
    while (*p == ' ') p++;
    if (!*p) break;
    for (k = 0; *p && *p != ' '; p++) if (k < 23) w[k++] = *p;
    w[k] = 0;
    if (w[0] >= '0' && w[0] <= '9') { size = atoi(w); if (size < 6 || size > 72) return GX_E_FORMAT; continue; }
    for (i = 0; i < 6 && strcmp(w, fonts[i]); i++) ;
    if (i < 6) { font = i; continue; }
    for (i = 0; i < 3 && strcmp(w, faceWord[i]); i++) ;
    if (i < 3) { face |= 1 << i; continue; }
    for (i = 0; i < 4 && strcmp(w, alignWord[i]); i++) ;
    if (i < 4) { align = i; continue; }
    for (i = 0; i < 4 && strcmp(w, colorWord[i]); i++) ;
    if (i < 4) { col = i; continue; }
    return GX_E_FORMAT;
  }
  if (font >= 0) set8(&st->props, GP_FONT, (gx_u8)gx_common_add_font(&d->c, fonts[font]));
  if (size) set16(&st->props, GP_SIZE, size * 8);
  set8(&st->props, GP_FACE, (gx_u8)face);                          /* the words name the whole face */
  if (col >= 0) set8(&st->props, GP_COLOR, (gx_u8)gx_common_add_color(&d->c, colorRgb[col]));
  if (align >= 0 && st->kind == GS_PARA) set8(&st->props, GP_ALIGN, (gx_u8)align);
  return GX_OK;
}

int gx_style_delete(gx_wdoc *d, int id) {
  gx_u32 i, k;
  if (!gx_common_style(&d->c, (gx_u8)id) || gx_style_builtin(d, id)) return GX_E_FORMAT;
  for (i = 0; i < d->c.nstories; i++) {
    gx_story *s = d->c.stories[i];
    for (k = 0; k < s->npars; k++) if (s->pars[k].style == id) s->pars[k].style = 0;
    for (k = 0; k < s->nruns; k++) if (s->runs[k].style == id) s->runs[k].style = 0;
  }
  for (i = 0; i < d->c.nstyles; i++) if (d->c.styles[i].based == id) d->c.styles[i].based = 0;
  return gx_common_remove_style(&d->c, (gx_u8)id);
}

int gx_story_clear_format(gx_story *s, gx_u32 off, gx_u32 n) {
  gx_u32 pos, start, p, end = off + n; int i, rc;
  if (end > s->tlen) end = s->tlen;
  if ((rc = gx_story_set_run_style(s, off, end - off, 0))) return rc;
  strip_runs(s, off, end - off, 1);
  pos = off;
  do {
    p = gx_story_par_index(s, pos, &start);
    gx_story_par_style(s, start, 0); gx_story_undo_join(s);
    for (i = 0; i < 8; i++) if (gx_story_par_prop(s, start, parIds[i], NULL, 0) == GX_OK) gx_story_undo_join(s);
    pos = start + s->pars[p].len;
  } while (pos < end);
  return GX_OK;
}

static int heading_level(const gx_wdoc *d, int style) {
  const gx_style *st = gx_common_style(&d->c, (gx_u8)style);
  if (st && !strncmp(st->name, "Heading ", 8) && st->name[8] >= '1' && st->name[8] <= '3') return st->name[8] - '0';
  return 0;
}
int gx_story_promote(gx_wdoc *d, gx_story *s, gx_u32 off, int dir) {
  gx_u32 start, p; gx_eff e; int lv, k; gx_u8 v[2]; char name[10];
  if (off >= s->tlen) off = s->tlen - 1;
  p = gx_story_par_index(s, off, &start);
  gx_eff_par(&d->c, s, start, &e);
  if (e.list) {
    lv = e.level + dir;
    if (lv < 0 || lv > 8) return GX_E_FORMAT;
    v[0] = e.list; v[1] = (gx_u8)lv;
    return gx_story_par_prop(s, start, GP_LIST, v, 2);
  }
  lv = heading_level(d, s->pars[p].style);
  if (lv) lv += dir;
  else {                                              /* body text joins the headings: level of the one above (demote: one below) */
    for (k = (int)p - 1; k >= 0 && !(lv = heading_level(d, s->pars[k].style)); k--) ;
    if (!lv) lv = 1; else if (dir > 0) lv++;
  }
  if (lv < 1 || lv > 3) return GX_E_FORMAT;
  if (lv == 3) gx_style_heading3(d);
  strcpy(name, "Heading "); name[8] = (char)('0' + lv); name[9] = 0;
  k = gx_style_find(d, name);
  return k < 0 ? GX_E_FORMAT : gx_story_par_style(s, start, (gx_u8)k);
}

gx_wdoc *gx_wdoc_blank_like(const gx_wdoc *src) {
  gx_wdoc *d = gx_wdoc_new(); gx_u32 i; int k;
  if (!d) return NULL;
  for (i = 0; i < d->c.nstyles; i++) gx_props_free(&d->c.styles[i].props);
  d->c.nstyles = 0;
  for (i = 0; i < src->c.nstyles; i++) {
    const gx_style *a = &src->c.styles[i];
    if (gx_common_add_style(&d->c, a->kind, a->name, a->based) < 0) break;
    d->c.styles[i].id = a->id; d->c.styles[i].next = a->next;
    gx_props_copy(&d->c.styles[i].props, &a->props);
  }
  for (k = 0; k < (int)src->c.nfonts; k++) gx_common_add_font(&d->c, src->c.fonts[k].name);   /* same order: indices hold */
  d->c.npalette = src->c.npalette; memcpy(d->c.palette, src->c.palette, sizeof d->c.palette);
  d->sect = src->sect;
  d->sect.header_oid = d->sect.footer_oid = d->sect.first_header = d->sect.first_footer = d->sect.even_header = d->sect.even_footer = 0;
  return d;
}

gx_wdoc *gx_wdoc_template(int which) {
  static const char *text[] = {
    "Your Name\nStreet, City\n\nDate\n\nDear Name,\n\nWrite your letter here.\n\nSincerely,\n\nYour Name\n",
    "Memo\n\nTo: \nFrom: \nDate: \nSubject: \n\nWrite your memo here.\n",
    "Report Title\nIntroduction\nWhat this report is about.\nFindings\nWhat you found.\nConclusion\nWhat to do next.\n"};
  static const gx_u8 heads[3][7] = {{0}, {4, 0}, {4, 1, 0, 1, 0, 1, 0}};     /* per paragraph: 0 Normal, 1 Heading 1, 4 Title */
  gx_wdoc *d; gx_u32 p, n;
  if (which < 0 || which > 2) return NULL;
  d = gx_wdoc_new();
  if (!d) return NULL;
  n = (gx_u32)strlen(text[which]) - 1;                 /* the story keeps its own final paragraph end */
  if (gx_wdoc_from_text(d, text[which], n)) { gx_wdoc_free(d); return NULL; }
  for (p = 0; p < d->body->npars && p < 7; p++) {
    if (heads[which][p]) { int id = gx_style_find(d, builtinName[heads[which][p]]); if (id >= 0) d->body->pars[p].style = (gx_u8)id; }
  }
  return d;
}
