/* Sections, columns, headers and pagination. */
#include "../core/gsx_doc.h"
#include "t.h"
#include <string.h>

static gx_u16 mm(void *c, gx_u8 f, gx_u16 sz, gx_u8 face, gx_u8 ch) { (void)c; (void)f; (void)face; (void)ch; return (gx_u16)(sz / 2); }

static void paged(const gx_wdoc *d, gx_layout *g, gx_layout *p, gx_pages *pg) {
  CHECK(gx_layout_story(&d->c, d, d->body, 0, 0, mm, NULL, g) == 0);
  CHECK(gx_paginate(d, g, 96, p, pg) == 0);
}

int main(void) {
  gx_wdoc *d = gx_wdoc_new(), *e = NULL; gx_layout g, p; gx_pages pg; gx_sect s; gx_wbuf w; char buf[16]; gx_u32 i; gx_story *h;
  for (i = 0; i < 80; i++) CHECK(gx_story_insert(d->body, d->body->tlen - 1, "line\r", 5) == 0);
  paged(d, &g, &p, &pg);
  CHECK(pg.n == 2 && p.lines[0].y == 576 && p.lines[0].x == 576);
  CHECK(p.lines[p.nlines - 1].page == 1 && p.lines[p.nlines - 1].y > pg.p[1].y);
  gx_layout_free(&g); gx_layout_free(&p); gx_pages_free(&pg);

  s = d->sect; s.columns = 2; s.gap = 288; CHECK(gx_sect_put(d, 0, &s) == 0);
  paged(d, &g, &p, &pg);
  CHECK(pg.n == 1 && p.lines[p.nlines - 1].x == 576 + gx_sect_colwidth(&s) + 288);
  gx_layout_free(&g); gx_layout_free(&p); gx_pages_free(&pg);

  CHECK(gx_sect_break(d, 50) == 0 && gx_sect_count(d) == 2);
  gx_sect_get(d, 1, &s); s.columns = 1; s.num_start = 7; CHECK(gx_sect_put(d, 1, &s) == 0);
  h = gx_sect_make_story(d, 0, 0, GH_MAIN); CHECK(h && gx_story_insert(h, 0, "Head", 4) == 0);
  CHECK(gx_sect_story(d, 1, 0, GH_MAIN) == h->oid);                 /* linked to previous */
  CHECK(gx_sect_story(d, 1, 1, GH_MAIN) == 0);
  paged(d, &g, &p, &pg);
  CHECK(pg.n >= 2 && pg.p[1].sect == 1 && pg.p[1].first && pg.p[1].number == 7);
  gx_layout_free(&g); gx_layout_free(&p); gx_pages_free(&pg);

  CHECK(gx_story_insert(d->body, 52, "\r", 1) == 0 && gx_sect_count(d) == 2);   /* splitting does not copy the break */
  CHECK(gx_story_insert(d->body, 2, "\x0e", 1) == 0);
  paged(d, &g, &p, &pg);
  CHECK(p.lines[1].y == p.lines[0].y && p.lines[1].x > p.lines[0].x);     /* column break */
  gx_layout_free(&g); gx_layout_free(&p); gx_pages_free(&pg);

  gx_wb_init(&w); CHECK(gx_wdoc_save(d, &w) == 0 && gx_wdoc_load(w.p, w.len, &e) == 0);
  CHECK(gx_sect_count(e) == 2 && gx_sect_story(e, 1, 0, GH_MAIN) == h->oid && e->sect.columns == 2);
  gx_wb_free(&w); gx_wdoc_free(e);

  CHECK(gx_sect_unlink(d, 1, 0, GH_MAIN) == 0 && gx_sect_story(d, 1, 0, GH_MAIN) != h->oid);
  CHECK(gx_common_find_story(&d->c, gx_sect_story(d, 1, 0, GH_MAIN))->tlen == h->tlen);
  CHECK(gx_sect_drop_story(d, 1, 0, GH_MAIN) == 0);
  CHECK(gx_sect_drop_story(d, 0, 0, GH_MAIN) == 0 && gx_sect_story(d, 1, 0, GH_MAIN) == 0);
  gx_page_label(14, GN_ROMAN_UPPER, buf); CHECK(!strcmp(buf, "XIV"));
  gx_page_label(28, GN_LOWER, buf); CHECK(!strcmp(buf, "bb"));
  gx_page_label(3, GN_ARABIC, buf); CHECK(!strcmp(buf, "3"));
  gx_wdoc_free(d);
  { gx_wdoc *u = gx_wdoc_new(); static gx_pageundo pu; gx_sect a, b; gx_story *bd = u->body;
    gx_story_insert(bd, 0, "one", 3);
    gx_sect_get(u, 0, &a); b = a; b.ml = 1152; CHECK(gx_page_change(u, &pu, 0, &b) == 0 && u->sect.ml == 1152);
    gx_story_insert(bd, 0, "two", 3);
    CHECK(!gx_page_undo(u, &pu, 0));                       /* the later text edit is undone first */
    CHECK(gx_story_undo(bd) == 0 && gx_page_undo(u, &pu, 0) && u->sect.ml == a.ml);
    CHECK(gx_page_undo(u, &pu, 1) && u->sect.ml == 1152);
    CHECK(gx_story_redo(bd) == 0 && !gx_page_undo(u, &pu, 0) && !gx_page_undo(u, &pu, 1));
    gx_wdoc_free(u); }
  DONE();
}
