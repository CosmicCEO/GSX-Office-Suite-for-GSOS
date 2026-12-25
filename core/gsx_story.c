#include "gsx_doc.h"
#include <stdlib.h>
#include <string.h>

int gx_is_marker(gx_u8 b) { return b == GM_FOREIGN || b == GM_OBJECT || b == GM_FOOTREF || b == GM_FIELD; }

#define GROW(arr, n, cap, T) do { if ((n) + 1 > (cap)) { gx_u32 nc_ = (cap) ? (cap) * 2 : 8; T *np_ = (T *)gx_realloc((arr), nc_ * (gx_u32)sizeof(T)); if (!np_) return GX_E_NOMEM; (arr) = np_; (cap) = nc_; } } while (0)

static int cap_pars(gx_story *s) { GROW(s->pars, s->npars, s->cappars, gx_par); return GX_OK; }
static int cap_runs(gx_story *s) { GROW(s->runs, s->nruns, s->capruns, gx_run); return GX_OK; }
static int cap_marks(gx_story *s) { GROW(s->marks, s->nmarks, s->capmarks, gx_mark); return GX_OK; }

static int ensure_text(gx_story *s, gx_u32 extra) {
  gx_u32 need = s->tlen + extra;
  if (need < s->tlen) return GX_E_LIMIT;
  if (need > s->tcap) {
    gx_u32 nc = s->tcap ? s->tcap : 64; gx_u8 *np;
    while (nc < need) nc *= 2;
    np = (gx_u8 *)gx_realloc(s->text, nc); if (!np) return GX_E_NOMEM;
    s->text = np; s->tcap = nc;
  }
  return GX_OK;
}
static int par_insert_slot(gx_story *s, gx_u32 at) {
  GROW(s->pars, s->npars, s->cappars, gx_par);
  memmove(&s->pars[at + 1], &s->pars[at], (s->npars - at) * sizeof(gx_par));
  memset(&s->pars[at], 0, sizeof(gx_par)); s->npars++; return GX_OK;
}
static int run_insert_slot(gx_story *s, gx_u32 at) {
  GROW(s->runs, s->nruns, s->capruns, gx_run);
  memmove(&s->runs[at + 1], &s->runs[at], (s->nruns - at) * sizeof(gx_run));
  memset(&s->runs[at], 0, sizeof(gx_run)); s->nruns++; return GX_OK;
}
static void par_remove(gx_story *s, gx_u32 at) {
  gx_props_free(&s->pars[at].props);
  memmove(&s->pars[at], &s->pars[at + 1], (s->npars - at - 1) * sizeof(gx_par)); s->npars--;
}
static void run_remove(gx_story *s, gx_u32 at) {
  gx_props_free(&s->runs[at].props);
  memmove(&s->runs[at], &s->runs[at + 1], (s->nruns - at - 1) * sizeof(gx_run)); s->nruns--;
}

gx_story *gx_story_new(gx_u32 oid, gx_u8 role) {
  gx_story *s = (gx_story *)gx_alloc(sizeof(gx_story));
  if (!s) return NULL;
  s->oid = oid; s->role = role; s->undo_on = 1;
  if (ensure_text(s, 1) || par_insert_slot(s, 0) || run_insert_slot(s, 0)) { gx_story_free(s); return NULL; }
  s->text[0] = GM_CR; s->tlen = 1; s->pars[0].len = 1; s->runs[0].len = 1;
  return s;
}
static void free_content(gx_story *s) {
  gx_u32 i;
  for (i = 0; i < s->npars; i++) gx_props_free(&s->pars[i].props);
  for (i = 0; i < s->nruns; i++) gx_props_free(&s->runs[i].props);
  for (i = 0; i < s->nmarks; i++) gx_free(s->marks[i].data);
  gx_node_free_list(s->extras);
  gx_free(s->text); gx_free(s->pars); gx_free(s->runs); gx_free(s->marks);
  s->text = NULL; s->pars = NULL; s->runs = NULL; s->marks = NULL; s->extras = NULL;
  s->tlen = s->tcap = s->npars = s->cappars = s->nruns = s->capruns = s->nmarks = s->capmarks = 0;
}
static const gx_u16 ELEM[4] = { 1, sizeof(gx_par), sizeof(gx_run), sizeof(gx_mark) };
static void free_items(int k, void *p, gx_u32 n) {
  gx_u32 i;
  for (i = 0; i < n; i++) {
    if (k == 1) gx_props_free(&((gx_par *)p)[i].props);
    else if (k == 2) gx_props_free(&((gx_run *)p)[i].props);
    else if (k == 3) gx_free(((gx_mark *)p)[i].data);
  }
}
static void free_step(gx_ustep *u) { int k; for (k = 0; k < 4; k++) { free_items(k, u->a[k].p, u->a[k].n); gx_free(u->a[k].p); } gx_free(u); }
static void free_steps(gx_ustep **top, int *n) { gx_ustep *u; while ((u = *top) != NULL) { *top = u->next; free_step(u); } *n = 0; }
void gx_story_free(gx_story *s) {
  if (!s) return;
  free_content(s);
  free_steps(&s->undo, &s->nundo); free_steps(&s->redo, &s->nredo);
  gx_free(s);
}

int gx_story_check(const gx_story *s) {
  gx_u32 i, sum = 0, mk = 0;
  if (!s->tlen || s->text[s->tlen - 1] != GM_CR) return 1;
  for (i = 0; i < s->npars; i++) { if (!s->pars[i].len) return 2; sum += s->pars[i].len; }
  if (sum != s->tlen) return 3;
  sum = 0; for (i = 0; i < s->nruns; i++) { if (!s->runs[i].len) return 4; sum += s->runs[i].len; }
  if (sum != s->tlen) return 5;
  { gx_u32 pos = 0; for (i = 0; i < s->npars; i++) { pos += s->pars[i].len; if (s->text[pos - 1] != GM_CR) return 6; } }
  { const gx_u8 *t = s->text; gx_u32 crs = 0;        /* every paragraph ends in a CR (above), so as many CRs as paragraphs */
    for (i = 0; i < s->tlen; i++, t++) {
      if (*t == GM_CR) crs++;
      else if (*t <= GM_FIELD && gx_is_marker(*t)) mk++;
    }
    if (crs != s->npars) return 7; }
  if (mk != s->nmarks) return 8;
  return 0;
}

gx_u32 gx_story_par_index(const gx_story *s, gx_u32 off, gx_u32 *start) {
  const gx_par *p = s->pars; gx_u32 i, n = s->npars, pos = 0;
  for (i = 0; i < n; i++, p++) { if (off < pos + p->len) { if (start) *start = pos; return i; } pos += p->len; }
  if (start) { *start = pos - s->pars[n - 1].len; }
  return n - 1;
}
gx_u32 gx_story_run_index(const gx_story *s, gx_u32 off, gx_u32 *start) {
  const gx_run *r = s->runs; gx_u32 i, n = s->nruns, pos = 0;
  for (i = 0; i < n; i++, r++) { if (off < pos + r->len) { if (start) *start = pos; return i; } pos += r->len; }
  if (start) { *start = pos - s->runs[n - 1].len; }
  return n - 1;
}
gx_u32 gx_story_marker_index(const gx_story *s, gx_u32 off) {
  const gx_u8 *t = s->text; gx_u32 i, n = 0; if (off > s->tlen) off = s->tlen;
  if (!s->nmarks) return 0;
  for (i = 0; i < off; i++, t++) if (*t <= GM_FIELD && gx_is_marker(*t)) n++;
  return n;
}

/* ---------- undo ---------- */
static void story_arrays(gx_story *s, void ***p, gx_u32 **n, gx_u32 **cap, int k) {
  switch (k) {
    case 0: *p = (void **)&s->text; *n = &s->tlen; *cap = &s->tcap; break;
    case 1: *p = (void **)&s->pars; *n = &s->npars; *cap = &s->cappars; break;
    case 2: *p = (void **)&s->runs; *n = &s->nruns; *cap = &s->capruns; break;
    default: *p = (void **)&s->marks; *n = &s->nmarks; *cap = &s->capmarks; break;
  }
}
/* Copy the middles of s that pre/suf in u delimit into u. */
static int capture(gx_story *s, gx_ustep *u) {
  int k;
  for (k = 0; k < 4; k++) {
    void **p; gx_u32 *n, *cap, m, i; gx_span *a = &u->a[k];
    story_arrays(s, &p, &n, &cap, k); m = *n - a->pre - a->suf;
    if (!m) continue;
    a->p = gx_alloc(m * ELEM[k]); if (!a->p) return GX_E_NOMEM;
    memcpy(a->p, (gx_u8 *)*p + a->pre * ELEM[k], m * ELEM[k]); a->n = m;
    if (k == 1 || k == 2) for (i = 0; i < m; i++) {          /* the copy owns its own properties */
      gx_props *to = k == 1 ? &((gx_par *)a->p)[i].props : &((gx_run *)a->p)[i].props, from = *to;
      to->p = NULL; to->len = 0;
      if (gx_props_copy(to, &from)) { while (++i < m) { to = k == 1 ? &((gx_par *)a->p)[i].props : &((gx_run *)a->p)[i].props; to->p = NULL; to->len = 0; } return GX_E_NOMEM; }
    }
    if (k == 3) for (i = 0; i < m; i++) {
      gx_mark *mk = &((gx_mark *)a->p)[i]; const gx_u8 *from = mk->data;
      mk->data = (gx_u8 *)gx_alloc(mk->len);
      if (!mk->data) { while (++i < m) ((gx_mark *)a->p)[i].data = NULL; return GX_E_NOMEM; }
      if (mk->len) memcpy(mk->data, from, mk->len);
    }
  }
  return GX_OK;
}
/* All the memory for one undo step (u and the records joined to it) before anything changes: a failure part way
 * through would leave the text half undone. */
static int reserve(gx_story *s, gx_ustep *u) {
  gx_u32 n[4], most[4]; gx_ustep *q; void **p; gx_u32 *np, *cap; int k;
  for (k = 0; k < 4; k++) { story_arrays(s, &p, &np, &cap, k); n[k] = most[k] = *np; }
  for (q = u; q; q = q->joined ? q->next : NULL) for (k = 0; k < 4; k++) {
    gx_span *a = &q->a[k]; gx_u32 m = n[k] - a->pre - a->suf;
    if (m && !(a->spare = gx_alloc(m * ELEM[k]))) goto nomem;
    n[k] = a->pre + a->n + a->suf; if (n[k] > most[k]) most[k] = n[k];
  }
  for (k = 0; k < 4; k++) {
    story_arrays(s, &p, &np, &cap, k);
    if (most[k] > *cap) { void *bigger = gx_realloc(*p, most[k] * ELEM[k]); if (!bigger) goto nomem; *p = bigger; *cap = most[k]; }
  }
  return GX_OK;
nomem:
  for (q = u; q; q = q->joined ? q->next : NULL) for (k = 0; k < 4; k++) { gx_free(q->a[k].spare); q->a[k].spare = NULL; }
  return GX_E_NOMEM;
}
/* 2: the two items are the same. 1: paragraphs or runs that differ in length only, so their first *both characters
 * still look alike. 0: different. */
static int same_item(int k, const void *a, const void *b, gx_u32 *both) {
  gx_u32 x, y;
  switch (k) {
    case 1: { const gx_par *p = (const gx_par *)a, *q = (const gx_par *)b; if (p->style != q->style || !gx_props_equal(&p->props, &q->props)) return 0; x = p->len; y = q->len; break; }
    case 2: { const gx_run *p = (const gx_run *)a, *q = (const gx_run *)b; if (p->style != q->style || !gx_props_equal(&p->props, &q->props)) return 0; x = p->len; y = q->len; break; }
    default: { const gx_mark *p = (const gx_mark *)a, *q = (const gx_mark *)b; return p->len == q->len && (!p->len || !memcmp(p->data, q->data, p->len)) ? 2 : 0; }
  }
  if (x == y) return 2;
  *both = x < y ? x : y; return 1;
}
/* Characters covered by the first n items of array k. */
static gx_u32 chars_in(const gx_story *s, int k, gx_u32 n) {
  gx_u32 i, pos = 0;
  if (k == 0) return n;
  if (k == 1) { for (i = 0; i < n; i++) pos += s->pars[i].len; return pos; }
  if (k == 2) { for (i = 0; i < n; i++) pos += s->runs[i].len; return pos; }
  for (i = 0; n && i < s->tlen; i++) if (gx_is_marker(s->text[i])) n--;      /* just past marker n-1 */
  return i;
}
/* Narrow chg_head and chg_tail by what a swap changed. A step often records the whole story (formatting), so the
 * items that came out equal are trimmed from both ends. u now holds the old ones. */
static void note_change(gx_story *s, const gx_ustep *u) {
  int k;
  for (k = 0; k < 4; k++) {
    void **p; gx_u32 *n, *cap, m, was, cp = 0, cs = 0, from, to, t, head = 0, tail = 0; const gx_span *a = &u->a[k]; const gx_u8 *now, *old = (const gx_u8 *)a->p;
    story_arrays(s, &p, &n, &cap, k); m = *n - a->pre - a->suf; was = a->n; now = (const gx_u8 *)*p + a->pre * ELEM[k];
    if (!k) {                                   /* the text: a call and a 32-bit multiply per byte take seconds */
      const gx_u8 *a1 = now, *b1 = old; gx_u32 lim = m < was ? m : was;
      while (cp < lim && *a1++ == *b1++) cp++;
      lim -= cp; a1 = now + m; b1 = old + was;
      while (cs < lim && *--a1 == *--b1) cs++;
    } else {
      while (cp < m && cp < was && same_item(k, now + cp * ELEM[k], old + cp * ELEM[k], &head) == 2) cp++;
      while (cs < m - cp && cs < was - cp && same_item(k, now + (m - 1 - cs) * ELEM[k], old + (was - 1 - cs) * ELEM[k], &tail) == 2) cs++;
    }
    if (cp == m && cp == was) continue;
    from = a->pre + cp; to = a->pre + m - cs;                               /* items that differ, as they are now */
    if (k == 3) { t = 0; if (from) t = chars_in(s, k, from); from = t; }    /* up to the next marker: just past the one before */
    else from = chars_in(s, k, from);
    from += head; t = s->tlen - chars_in(s, k, to) + tail;
    if (from < s->chg_head) s->chg_head = from;
    if (t < s->chg_tail) s->chg_tail = t;
  }
}
/* Put u's middles into s and the ones they replace into u, so that u then takes the change back. */
static void swap_step(gx_story *s, gx_ustep *u) {
  int k;
  for (k = 0; k < 4; k++) {
    void **p; gx_u32 *n, *cap, m; gx_span *a = &u->a[k]; gx_u8 *at;
    story_arrays(s, &p, &n, &cap, k); m = *n - a->pre - a->suf; at = (gx_u8 *)*p + a->pre * ELEM[k];
    if (m) memcpy(a->spare, at, m * ELEM[k]);
    if (m != a->n && a->suf) gx_move(at + a->n * ELEM[k], at + m * ELEM[k], a->suf * ELEM[k]);
    if (a->n) memcpy(at, a->p, a->n * ELEM[k]);
    *n = a->pre + a->n + a->suf;
    gx_free(a->p); a->p = a->spare; a->spare = NULL; a->n = m;
  }
}
/* Record what an edit is about to change: f = pre, suf for text, paragraphs, runs, marks; NULL: everything. */
static int begin_edit(gx_story *s, const gx_u32 *f) {
  gx_ustep *u, **q; int k, rc, steps = 0;
  if (!s->undo_on) { free_steps(&s->undo, &s->nundo); free_steps(&s->redo, &s->nredo); return GX_OK; }   /* the records no longer fit */
  u = (gx_ustep *)gx_alloc(sizeof *u); if (!u) return GX_E_NOMEM;
  if (f) for (k = 0; k < 4; k++) { u->a[k].pre = f[k * 2]; u->a[k].suf = f[k * 2 + 1]; }
  if ((rc = capture(s, u))) { free_step(u); return rc; }
  free_steps(&s->redo, &s->nredo);
  u->next = s->undo; s->undo = u; s->nundo++; s->edits++;
  if (s->nundo > GX_UNDO_MAX) {                        /* forget the oldest step, all of its records */
    for (q = &s->undo; *q; q = &(*q)->next) if (!(*q)->joined && ++steps == GX_UNDO_MAX) { q = &(*q)->next; break; }
    { int dummy; free_steps(q, &dummy); }
    s->nundo = GX_UNDO_MAX;
  }
  return GX_OK;
}
static int step(gx_story *s, gx_ustep **from, gx_ustep **to) {
  int first = 1, prev = 0, more, rc;
  if ((rc = reserve(s, *from))) return rc;
  s->chg_head = s->chg_tail = (gx_u32)-1;
  do {
    gx_ustep *u = *from;
    swap_step(s, u);
    note_change(s, u);
    *from = u->next; more = u->joined && *from;
    u->joined = first ? 0 : prev; prev = more; first = 0;
    u->next = *to; *to = u;
  } while (more);
  if (s->chg_head > s->tlen) s->chg_head = s->tlen;                 /* nothing differed */
  if (s->chg_tail > s->tlen - s->chg_head) s->chg_tail = s->tlen - s->chg_head;
  return GX_OK;
}
int gx_story_undo(gx_story *s) {
  int rc;
  if (!s->undo) return GX_E_FORMAT;
  if ((rc = step(s, &s->undo, &s->redo))) return rc;
  s->nundo--; s->nredo++; s->edits--; return GX_OK;
}
void gx_story_undo_join(gx_story *s) {
  gx_ustep *u = s->undo;
  if (!s->undo_on || s->nundo < 2) return;
  while (u->joined) u = u->next;               /* the oldest record of the last step */
  u->joined = 1; s->nundo--; s->edits--;
}
int gx_story_redo(gx_story *s) {
  int rc;
  if (!s->redo) return GX_E_FORMAT;
  if ((rc = step(s, &s->redo, &s->undo))) return rc;
  s->nredo--; s->nundo++; s->edits++; return GX_OK;
}

/* ---------- editing ---------- */
int gx_story_insert(gx_story *s, gx_u32 off, const void *textv, gx_u32 n) {
  const gx_u8 *t = (const gx_u8 *)textv; gx_u32 i, ncr = 0, p, pstart, k, prev, rc;
  if (!n) return GX_OK;
  for (i = 0; i < n; i++) {
    if (gx_is_marker(t[i])) return GX_E_FORMAT;
    if (t[i] < 0x20 && t[i] != 0x09 && t[i] != 0x0B && t[i] != 0x0C && t[i] != GM_COLBREAK && t[i] != GM_CR && t[i] != GM_SOFTHYPHEN) return GX_E_FORMAT;
    if (t[i] == GM_CR) ncr++;
  }
  if (off > s->tlen - 1) off = s->tlen - 1;
  p = gx_story_par_index(s, off, &pstart);
  { gx_u32 rs, f[8]; prev = (off == 0) ? 0 : gx_story_run_index(s, off - 1, &rs);
    f[0] = off; f[1] = s->tlen - off; f[2] = p; f[3] = s->npars - p - 1; f[4] = prev; f[5] = s->nruns - prev - 1; f[6] = s->nmarks; f[7] = 0;
    if ((rc = begin_edit(s, f))) return rc; }
  if ((rc = ensure_text(s, n))) return rc;
  gx_move(s->text + off + n, s->text + off, s->tlen - off); memcpy(s->text + off, t, n); s->tlen += n;
  s->runs[prev].len += n;      /* extend the run to the left of off (or the first run at 0) */
  k = off - pstart;            /* p and pstart: paragraph lengths are still the old ones */
  if (!ncr) { s->pars[p].len += n; return GX_OK; }
  { gx_u32 oldlen = s->pars[p].len, tail = oldlen - k, seg_start = 0, made = 0;
    gx_par base = s->pars[p];
    for (i = 0, prev = 0; i < n; i++) {
      if (t[i] == GM_CR) {
        gx_u32 plen = (i + 1 - prev) + (made == 0 ? k : 0);
        if (made == 0) { s->pars[p].len = plen; }
        else {
          if ((rc = par_insert_slot(s, p + made))) return rc;
          s->pars[p + made].len = plen; s->pars[p + made].style = base.style;
          if ((rc = gx_props_copy(&s->pars[p + made].props, &s->pars[p].props))) return rc;
          gx_props_del(&s->pars[p + made].props, GP_SECT);      /* a section starts once */
        }
        made++; prev = i + 1; seg_start = prev;
      }
    }
    /* final piece: remaining inserted bytes + tail of original */
    if ((rc = par_insert_slot(s, p + made))) return rc;
    s->pars[p + made].len = (n - seg_start) + tail; s->pars[p + made].style = base.style;
    if ((rc = gx_props_copy(&s->pars[p + made].props, &s->pars[p].props))) return rc;
    if (made) gx_props_del(&s->pars[p + made].props, GP_SECT);
  }
  return GX_OK;
}

int gx_story_insert_marker(gx_story *s, gx_u32 off, gx_u8 byte, const void *payload, gx_u32 plen) {
  gx_u32 mi, rs, r, pstart, p, rc; gx_mark m;
  if (!gx_is_marker(byte)) return GX_E_FORMAT;
  if (off > s->tlen - 1) off = s->tlen - 1;
  mi = gx_story_marker_index(s, off); p = gx_story_par_index(s, off, &pstart); r = (off == 0) ? 0 : gx_story_run_index(s, off - 1, &rs);
  { gx_u32 f[8]; f[0] = off; f[1] = s->tlen - off; f[2] = p; f[3] = s->npars - p - 1; f[4] = r; f[5] = s->nruns - r - 1; f[6] = mi; f[7] = s->nmarks - mi;
    if ((rc = begin_edit(s, f))) return rc; }
  if ((rc = ensure_text(s, 1))) return rc;
  GROW(s->marks, s->nmarks, s->capmarks, gx_mark);
  m.data = NULL; m.len = plen;
  if (plen) { m.data = (gx_u8 *)gx_alloc(plen); if (!m.data) return GX_E_NOMEM; memcpy(m.data, payload, plen); }
  memmove(&s->marks[mi + 1], &s->marks[mi], (s->nmarks - mi) * sizeof(gx_mark)); s->marks[mi] = m; s->nmarks++;
  gx_move(s->text + off + 1, s->text + off, s->tlen - off); s->text[off] = byte; s->tlen++;
  s->runs[r].len++; s->pars[p].len++;
  return GX_OK;
}

int gx_story_delete(gx_story *s, gx_u32 off, gx_u32 n) {
  gx_u32 p0, q, s0, sq, i, rc, m0, m1;
  if (off >= s->tlen - 1) return GX_OK;
  if (off + n > s->tlen - 1) n = s->tlen - 1 - off;
  if (!n) return GX_OK;
  m0 = gx_story_marker_index(s, off); m1 = m0;
  if (s->nmarks) for (i = off; i < off + n; i++) if (gx_is_marker(s->text[i])) m1++;
  p0 = gx_story_par_index(s, off, &s0); q = gx_story_par_index(s, off + n, &sq);
  { gx_u32 rs, f[8], r0 = gx_story_run_index(s, off, &rs), r1 = gx_story_run_index(s, off + n - 1, &rs);
    f[0] = off; f[1] = s->tlen - off - n; f[2] = p0; f[3] = s->npars - q - 1; f[4] = r0; f[5] = s->nruns - r1 - 1; f[6] = m0; f[7] = s->nmarks - m1;
    if ((rc = begin_edit(s, f))) return rc; }
  /* markers */
  for (i = m0; i < m1; i++) gx_free(s->marks[i].data);
  if (m1 > m0) { memmove(&s->marks[m0], &s->marks[m1], (s->nmarks - m1) * sizeof(gx_mark)); s->nmarks -= (m1 - m0); }
  /* paragraphs: merge p0..q where q holds first byte after range */
  { gx_u32 total = 0; for (i = p0; i <= q; i++) total += s->pars[i].len;
    s->pars[p0].len = total - n;
    for (i = q; i > p0; i--) par_remove(s, i); }
  /* runs: shrink */
  { gx_u32 pos = 0, a = off, b = off + n;
    for (i = 0; i < s->nruns; i++) {
      gx_u32 rs = pos, re = pos + s->runs[i].len, ov;
      pos = re;
      if (re <= a || rs >= b) continue;
      ov = (re < b ? re : b) - (rs > a ? rs : a);
      s->runs[i].len -= ov;
    }
    for (i = s->nruns; i-- > 0;) if (!s->runs[i].len) run_remove(s, i);
  }
  gx_move(s->text + off, s->text + off + n, s->tlen - off - n); s->tlen -= n;
  return GX_OK;
}

static int split_run(gx_story *s, gx_u32 pos) {   /* ensure a run boundary at pos */
  gx_u32 rs, r, rc;
  if (pos == 0 || pos >= s->tlen) return GX_OK;
  r = gx_story_run_index(s, pos, &rs);
  if (rs == pos) return GX_OK;
  if ((rc = run_insert_slot(s, r + 1))) return rc;
  s->runs[r + 1].len = s->runs[r].len - (pos - rs); s->runs[r].len = pos - rs; s->runs[r + 1].style = s->runs[r].style;
  return gx_props_copy(&s->runs[r + 1].props, &s->runs[r].props);
}
static void merge_runs(gx_story *s) {
  gx_u32 i = 0;
  while (i + 1 < s->nruns) {
    if (s->runs[i].style == s->runs[i + 1].style && gx_props_equal(&s->runs[i].props, &s->runs[i + 1].props)) {
      s->runs[i].len += s->runs[i + 1].len; run_remove(s, i + 1);
    } else i++;
  }
}
int gx_story_format(gx_story *s, gx_u32 off, gx_u32 n, gx_u8 id, const void *val, gx_u32 vlen) {
  gx_u32 pos = 0, i, rc;
  if (off >= s->tlen || !n) return GX_OK;
  if (off + n > s->tlen) n = s->tlen - off;
  if ((rc = begin_edit(s, NULL))) return rc;
  if ((rc = split_run(s, off)) || (rc = split_run(s, off + n))) return rc;
  for (i = 0; i < s->nruns; i++) {
    gx_u32 rs = pos; pos += s->runs[i].len;
    if (rs >= off && pos <= off + n) {
      if (val) { if ((rc = gx_props_set(&s->runs[i].props, id, val, vlen))) return rc; }
      else gx_props_del(&s->runs[i].props, id);
    }
  }
  merge_runs(s); return GX_OK;
}
int gx_story_set_run_style(gx_story *s, gx_u32 off, gx_u32 n, gx_u8 style) {
  gx_u32 pos = 0, i, rc;
  if (off >= s->tlen || !n) return GX_OK;
  if (off + n > s->tlen) n = s->tlen - off;
  if ((rc = begin_edit(s, NULL))) return rc;
  if ((rc = split_run(s, off)) || (rc = split_run(s, off + n))) return rc;
  for (i = 0; i < s->nruns; i++) { gx_u32 rs = pos; pos += s->runs[i].len; if (rs >= off && pos <= off + n) s->runs[i].style = style; }
  merge_runs(s); return GX_OK;
}
int gx_story_par_prop(gx_story *s, gx_u32 off, gx_u8 id, const void *val, gx_u32 vlen) {
  gx_u32 st, p, rc;
  if (off >= s->tlen) off = s->tlen - 1;
  if ((rc = begin_edit(s, NULL))) return rc;
  p = gx_story_par_index(s, off, &st);
  if (val) return gx_props_set(&s->pars[p].props, id, val, vlen);
  gx_props_del(&s->pars[p].props, id); return GX_OK;
}
int gx_story_par_style(gx_story *s, gx_u32 off, gx_u8 style) {
  gx_u32 st, p, rc;
  if (off >= s->tlen) off = s->tlen - 1;
  if ((rc = begin_edit(s, NULL))) return rc;
  p = gx_story_par_index(s, off, &st); s->pars[p].style = style; return GX_OK;
}

/* ---------- serialization ---------- */
static int marker_record_len(gx_u8 kind, gx_rbuf *r) {   /* advances r over one record */
  gx_u32 n;
  switch (kind) {
    case GM_FOREIGN: n = gx_rb_vu(r); gx_rb_take(r, n); break;
    case GM_OBJECT: case GM_FOOTREF: gx_rb_take(r, 4); break;
    case GM_FIELD: gx_rb_take(r, 2); n = gx_rb_vu(r); gx_rb_take(r, n); break;
    default: r->err = GX_E_FORMAT;
  }
  return r->err;
}

gx_node *gx_story_to_node(const gx_story *s, int *err) {
  gx_node *g = gx_node_new("STRY", GX_F_GROUP), *k; gx_wbuf w; gx_u32 i; int rc = 0;
  if (!g) { if (err) *err = GX_E_NOMEM; return NULL; }
  /* SHDR */
  gx_wb_init(&w); gx_wb_u32(&w, s->oid); gx_wb_u8(&w, s->role);
  k = gx_node_new("SHDR", 0); if (!k || (rc = w.err) || (rc = gx_node_set(k, w.p, w.len))) goto fail;
  gx_node_add_kid(g, k); gx_wb_free(&w);
  k = gx_node_new("TEXT", 0); if (!k || (rc = gx_node_set(k, s->text, s->tlen))) goto fail; gx_node_add_kid(g, k);
  gx_wb_init(&w);
  for (i = 0; i < s->npars; i++) { gx_wb_vu(&w, s->pars[i].len); gx_wb_u8(&w, s->pars[i].style); gx_wb_vu(&w, s->pars[i].props.len); gx_wb_bytes(&w, s->pars[i].props.p, s->pars[i].props.len); }
  k = gx_node_new("PARS", 0); if (!k || (rc = w.err) || (rc = gx_node_set(k, w.p, w.len))) goto fail; gx_node_add_kid(g, k); gx_wb_free(&w);
  gx_wb_init(&w);
  for (i = 0; i < s->nruns; i++) { gx_wb_vu(&w, s->runs[i].len); gx_wb_u8(&w, s->runs[i].style); gx_wb_vu(&w, s->runs[i].props.len); gx_wb_bytes(&w, s->runs[i].props.p, s->runs[i].props.len); }
  k = gx_node_new("RUNS", 0); if (!k || (rc = w.err) || (rc = gx_node_set(k, w.p, w.len))) goto fail; gx_node_add_kid(g, k); gx_wb_free(&w);
  if (s->nmarks) {
    gx_wb_init(&w);
    for (i = 0; i < s->nmarks; i++) gx_wb_bytes(&w, s->marks[i].data, s->marks[i].len);
    k = gx_node_new("MRKS", 0); if (!k || (rc = w.err) || (rc = gx_node_set(k, w.p, w.len))) goto fail; gx_node_add_kid(g, k); gx_wb_free(&w);
  }
  if (s->extras) { gx_node *c = gx_node_clone_list(s->extras); if (!c) { rc = GX_E_NOMEM; goto fail2; } { gx_node **pp = &g->kids; while (*pp) pp = &(*pp)->next; *pp = c; } }
  if (err) { *err = 0; }
  return g;
fail: if (!rc) rc = GX_E_NOMEM; gx_node_free_list(k); gx_wb_free(&w);
fail2: gx_node_free_list(g); if (err) *err = rc; return NULL;
}

gx_story *gx_story_from_node(const gx_node *n, int *err) {
  gx_story *s = NULL; const gx_node *k, *shdr = NULL, *text = NULL, *pars = NULL, *runs = NULL, *mrks = NULL;
  gx_rbuf r; gx_u32 i, sum; int rc = GX_OK;
  if (err) *err = 0;
  if (!(n->flags & GX_F_GROUP)) { if (err) *err = GX_E_FORMAT; return NULL; }
  for (k = n->kids; k; k = k->next) {
    if (!memcmp(k->tag, "SHDR", 4) && !shdr) shdr = k;
    else if (!memcmp(k->tag, "TEXT", 4) && !text) text = k;
    else if (!memcmp(k->tag, "PARS", 4) && !pars) pars = k;
    else if (!memcmp(k->tag, "RUNS", 4) && !runs) runs = k;
    else if (!memcmp(k->tag, "MRKS", 4) && !mrks) mrks = k;
    else if (gx_tag_critical(k->tag)) { if (err) *err = GX_E_CRITICAL; return NULL; }
  }
  if (!shdr || !text || !text->len) { if (err) *err = GX_E_FORMAT; return NULL; }
  s = (gx_story *)gx_alloc(sizeof(gx_story)); if (!s) { if (err) *err = GX_E_NOMEM; return NULL; }
  s->undo_on = 1;
  gx_rb_init(&r, shdr->data, shdr->len); s->oid = gx_rb_u32(&r); s->role = gx_rb_u8(&r);
  if (r.err) { rc = GX_E_FORMAT; goto bad; }
  if ((rc = ensure_text(s, text->len))) goto bad;
  memcpy(s->text, text->data, text->len); s->tlen = text->len;
  if (s->text[s->tlen - 1] != GM_CR) { rc = GX_E_FORMAT; goto bad; }
  /* PARS (default: split at CR) */
  if (pars) {
    gx_rb_init(&r, pars->data, pars->len); sum = 0;
    while (!gx_rb_eof(&r)) {
      gx_u32 len = gx_rb_vu(&r), pl; gx_u8 st = gx_rb_u8(&r); const gx_u8 *pv; gx_par *pp;
      pl = gx_rb_vu(&r); pv = gx_rb_take(&r, pl);
      if (r.err || !len) { rc = GX_E_FORMAT; goto bad; }
      if (pl && !gx_props_valid(pv, pl)) { rc = GX_E_FORMAT; goto bad; }
      if ((rc = cap_pars(s))) goto bad;
      pp = &s->pars[s->npars++]; memset(pp, 0, sizeof *pp); pp->len = len; pp->style = st;
      if (pl) { pp->props.p = (gx_u8 *)gx_alloc(pl); if (!pp->props.p) { rc = GX_E_NOMEM; goto bad; } memcpy(pp->props.p, pv, pl); pp->props.len = pl; }
      if (len > s->tlen - sum || s->text[sum + len - 1] != GM_CR) { rc = GX_E_FORMAT; goto bad; }
      sum += len;
    }
    if (sum != s->tlen) { rc = GX_E_FORMAT; goto bad; }
  } else {
    gx_u32 start = 0;
    for (i = 0; i < s->tlen; i++) if (s->text[i] == GM_CR) {
      if ((rc = cap_pars(s))) goto bad;
      memset(&s->pars[s->npars], 0, sizeof(gx_par)); s->pars[s->npars++].len = i + 1 - start; start = i + 1;
    }
  }
  if (runs) {
    gx_rb_init(&r, runs->data, runs->len); sum = 0;
    while (!gx_rb_eof(&r)) {
      gx_u32 len = gx_rb_vu(&r), pl; gx_u8 st = gx_rb_u8(&r); const gx_u8 *pv; gx_run *rr;
      pl = gx_rb_vu(&r); pv = gx_rb_take(&r, pl);
      if (r.err || !len) { rc = GX_E_FORMAT; goto bad; }
      if (pl && !gx_props_valid(pv, pl)) { rc = GX_E_FORMAT; goto bad; }
      if ((rc = cap_runs(s))) goto bad;
      rr = &s->runs[s->nruns++]; memset(rr, 0, sizeof *rr); rr->len = len; rr->style = st;
      if (pl) { rr->props.p = (gx_u8 *)gx_alloc(pl); if (!rr->props.p) { rc = GX_E_NOMEM; goto bad; } memcpy(rr->props.p, pv, pl); rr->props.len = pl; }
      if (len > s->tlen - sum) { rc = GX_E_FORMAT; goto bad; }
      sum += len;
    }
    if (sum != s->tlen) { rc = GX_E_FORMAT; goto bad; }
  } else {
    if ((rc = cap_runs(s))) goto bad;
    memset(&s->runs[0], 0, sizeof(gx_run)); s->runs[0].len = s->tlen; s->nruns = 1;
  }
  /* One pass over the text: a record for each marker, and as many CRs as paragraphs (each ends in one, above). With
   * the checks above, that is all gx_story_check looks for. */
  { gx_rbuf mr; const gx_u8 *t = s->text; gx_u32 left, crs = 0;
    gx_rb_init(&mr, mrks ? mrks->data : NULL, mrks ? mrks->len : 0);
    for (left = s->tlen; left; left--, t++) if (*t <= GM_FIELD) {
      gx_u32 at = mr.pos; gx_mark *m;
      if (*t == GM_CR) { crs++; continue; }
      if (!gx_is_marker(*t)) continue;
      if (marker_record_len(*t, &mr)) { rc = GX_E_FORMAT; goto bad; }
      if ((rc = cap_marks(s))) goto bad;
      m = &s->marks[s->nmarks]; m->len = mr.pos - at; m->data = (gx_u8 *)gx_alloc(m->len);
      if (!m->data) { rc = GX_E_NOMEM; goto bad; }
      memcpy(m->data, mrks->data + at, m->len); s->nmarks++;
    }
    if (!gx_rb_eof(&mr) || crs != s->npars) { rc = GX_E_FORMAT; goto bad; }
  }
  /* extras */
  for (k = n->kids; k; k = k->next) {
    if (k == shdr || k == text || k == pars || k == runs || k == mrks) continue;
    { gx_node *c = gx_node_clone(k); if (!c) { rc = GX_E_NOMEM; goto bad; } gx_node_append(&s->extras, c); }
  }
  return s;
bad:
  if (err) { *err = rc ? rc : GX_E_FORMAT; }
  gx_story_free(s); return NULL;
}

gx_story *gx_story_clone(const gx_story *s) {
  int err; gx_node *n = gx_story_to_node(s, &err); gx_story *c;
  if (!n) { return NULL; }
  c = gx_story_from_node(n, &err); gx_node_free_list(n); return c;
}

/* ---------- text conversion ---------- */
int gx_foreign_payload(const char *utf8, gx_u32 n, gx_wbuf *w) { gx_wb_lstr(w, utf8, n); return w->err; }

int gx_story_set_utf8(gx_story *s, const char *utf8, gx_u32 n) {
  gx_u8 *buf = (gx_u8 *)gx_alloc(n + 2); gx_u32 i = 0, o = 0, rc = GX_OK;
  gx_u32 nm = 0; struct { gx_u32 pos; gx_u8 bytes[4]; int len; } *fm = NULL; gx_u32 fmcap = 0;
  gx_story *tmp;
  if (!buf) return GX_E_NOMEM;
  while (i < n) {
    gx_u32 cp; int used; int mr;
    gx_u8 c = (gx_u8)utf8[i];
    if (c == '\r') { buf[o++] = GM_CR; i++; if (i < n && utf8[i] == '\n') i++; continue; }
    if (c == '\n') { buf[o++] = GM_CR; i++; continue; }
    if (c == '\t') { buf[o++] = 0x09; i++; continue; }
    if (c < 0x20 || c == 0x7F) { i++; continue; }
    used = gx_utf8_decode((const gx_u8 *)utf8 + i, n - i, &cp);
    if (!used) { used = 1; cp = 0xFFFD; }
    i += (gx_u32)used;
    if (cp == 0x00A0 || (cp >= 0x80 && (mr = gx_unicode_to_macroman(cp)) >= 0)) { mr = gx_unicode_to_macroman(cp); buf[o++] = (gx_u8)mr; }
    else if (cp < 0x80) buf[o++] = (gx_u8)cp;
    else {
      if (nm == fmcap) { gx_u32 nc = fmcap ? fmcap * 2 : 8; void *np = gx_realloc(fm, nc * 8u); if (!np) { rc = GX_E_NOMEM; goto done; } fm = np; fmcap = nc; }
      fm[nm].pos = o; fm[nm].len = gx_utf8_encode(cp, fm[nm].bytes); nm++; buf[o++] = GM_FOREIGN;
    }
  }
  if (o && buf[o - 1] == GM_CR) o--;   /* the story's own final CR terminates the last paragraph */
  tmp = gx_story_new(s->oid, s->role);
  if (!tmp) { rc = GX_E_NOMEM; goto done; }
  tmp->undo_on = 0;
  /* build by inserting plain runs between markers */
  { gx_u32 start = 0, k;
    for (k = 0; k <= nm; k++) {
      gx_u32 end = (k < nm) ? fm[k].pos : o;
      if (end > start) {
        gx_u32 at = tmp->tlen - 1;
        if ((rc = gx_story_insert(tmp, at, buf + start, end - start))) { gx_story_free(tmp); goto done; }
      }
      if (k < nm) {
        gx_wbuf pw; gx_wb_init(&pw); gx_foreign_payload((const char *)fm[k].bytes, (gx_u32)fm[k].len, &pw);
        rc = gx_story_insert_marker(tmp, tmp->tlen - 1, GM_FOREIGN, pw.p, pw.len); gx_wb_free(&pw);
        if (rc) { gx_story_free(tmp); goto done; }
        start = fm[k].pos + 1;
      }
    }
  }
  if (s->undo && (rc = begin_edit(s, NULL))) { gx_story_free(tmp); goto done; }   /* with a history, this is a step of it */
  if (!s->undo) { free_steps(&s->redo, &s->nredo); s->edits++; }
  {
    gx_story keep;
    { gx_node *x = s->extras; s->extras = tmp->extras; tmp->extras = x; }   /* unknown chunks stay: undo does not record them */
    keep = *s;
    free_content(s);
    *s = *tmp; s->undo = keep.undo; s->redo = keep.redo; s->nundo = keep.nundo; s->nredo = keep.nredo; s->undo_on = keep.undo_on; s->edits = keep.edits;
    gx_free(tmp);
  }
done:
  gx_free(fm); gx_free(buf); return rc;
}

int gx_story_to_utf8(const gx_story *s, gx_wbuf *w) {
  gx_u32 i, mi = 0;
  for (i = 0; i < s->tlen; i++) {
    gx_u8 b = s->text[i];
    if (gx_is_marker(b)) {
      if (b == GM_FOREIGN) { gx_rbuf r; gx_u32 n; const gx_u8 *q; gx_rb_init(&r, s->marks[mi].data, s->marks[mi].len); n = gx_rb_vu(&r); q = gx_rb_take(&r, n); if (q) gx_wb_bytes(w, q, n); }
      mi++; continue;
    }
    if (b == GM_CR) { gx_wb_u8(w, '\n'); continue; }
    if (b == 0x0B || b == 0x0C) { gx_wb_u8(w, '\n'); continue; }
    if (b == GM_SOFTHYPHEN) continue;
    if (b == 0x09) { gx_wb_u8(w, '\t'); continue; }
    if (b < 0x20) continue;
    { gx_u8 o[4]; int n = gx_utf8_encode(gx_macroman_to_unicode(b), o); gx_wb_bytes(w, o, (gx_u32)n); }
  }
  return w->err;
}

/* ASCII case folding: accented Mac OS Roman letters match only themselves. */
static gx_u8 fold(gx_u8 c) { return (gx_u8)(c >= 'A' && c <= 'Z' ? c + 32 : c); }
static int wordy(gx_u8 c) { return (fold(c) >= 'a' && fold(c) <= 'z') || (c >= '0' && c <= '9') || c >= 128; }

long gx_story_find(const gx_story *s, gx_u32 from, const char *what, gx_u32 n, int flags) {
  gx_u32 i, k;
  if (!n || n > s->tlen) return -1;
  for (i = from; i + n <= s->tlen; i++) {
    for (k = 0; k < n; k++) {
      gx_u8 a = s->text[i + k], b = (gx_u8)what[k];
      if (flags & GX_FIND_CASE) { if (a != b) break; } else if (fold(a) != fold(b)) break;
    }
    if (k < n) continue;
    if ((flags & GX_FIND_WORD) && ((i && wordy(s->text[i - 1])) || (i + n < s->tlen && wordy(s->text[i + n])))) continue;
    return (long)i;
  }
  return -1;
}

int gx_story_change_case(gx_story *s, gx_u32 off, gx_u32 n, int mode) {
  gx_u32 i; int rc;
  if (off > s->tlen || n > s->tlen - off) return GX_E_FORMAT;
  if ((rc = begin_edit(s, NULL)) != GX_OK) return rc;
  for (i = off; i < off + n; i++) {
    gx_u8 c = fold(s->text[i]);
    if (c < 'a' || c > 'z') continue;
    if (mode == GX_CASE_TOGGLE) { s->text[i] = s->text[i] == c ? (gx_u8)(c - 32) : c; continue; }
    if (mode == GX_CASE_SENTENCE) {          /* a capital only for the first letter of a sentence or paragraph */
      gx_u32 j = i;
      while (j > 0 && (s->text[j - 1] == ' ' || s->text[j - 1] == '"')) j--;
      if (!j || s->text[j - 1] == GM_CR || (j < i && (s->text[j - 1] == '.' || s->text[j - 1] == '!' || s->text[j - 1] == '?'))) c = (gx_u8)(c - 32);
    }
    if (mode == GX_CASE_UPPER || (mode == GX_CASE_TITLE && (!i || !wordy(s->text[i - 1])))) c = (gx_u8)(c - 32);
    s->text[i] = c;
  }
  return GX_OK;
}

long gx_story_replace_all(gx_story *s, const char *what, gx_u32 n, const char *with, gx_u32 m, int flags) {
  long at, count = 0; gx_u32 from = 0;
  while ((at = gx_story_find(s, from, what, n, flags)) >= 0) {
    /* insert first, inside the match, so the new text keeps the old formatting; then drop the old bytes */
    if (m) {
      if (gx_story_insert(s, (gx_u32)at + 1, with, m)) break;
      if (count) gx_story_undo_join(s);
      if (n > 1) { if (gx_story_delete(s, (gx_u32)at + 1 + m, n - 1)) break; gx_story_undo_join(s); }
      if (gx_story_delete(s, (gx_u32)at, 1)) break;
      gx_story_undo_join(s);
    } else {
      if (gx_story_delete(s, (gx_u32)at, n)) break;
      if (count) gx_story_undo_join(s);
    }
    from = (gx_u32)at + m; count++;
  }
  return count;
}

/* ---------- sorting paragraphs ---------- */
/* 1 if the whole text is a number; "$" and "," are allowed, as typed in a table of amounts */
static int as_number(const gx_u8 *p, gx_u32 n, double *out) {
  char b[32]; char *end; gx_u32 i; int k = 0;
  for (i = 0; i < n; i++) if (p[i] != ',' && p[i] != '$' && p[i] != ' ' && p[i] >= 0x20) { if (k >= 30) return 0; b[k++] = (char)p[i]; }
  b[k] = 0;
  if (!k) return 0;
  *out = strtod(b, &end);
  return !*end;
}
int gx_text_compare(const gx_u8 *a, gx_u32 na, const gx_u8 *b, gx_u32 nb) {
  double x, y; gx_u32 i = 0, j = 0; int an = as_number(a, na, &x), bn = as_number(b, nb, &y);
  if (an && bn) return x < y ? -1 : x > y;
  if (an != bn) return an ? -1 : 1;
  for (;;) {
    int u, v;
    while (i < na && (a[i] < 0x20 || gx_is_marker(a[i]))) i++;
    while (j < nb && (b[j] < 0x20 || gx_is_marker(b[j]))) j++;
    if (i >= na || j >= nb) return i < na ? 1 : j < nb ? -1 : 0;
    u = fold(a[i++]); v = fold(b[j++]);
    if (u != v) return u < v ? -1 : 1;
  }
}

typedef struct { gx_u32 off, len, run, nrun, mark, nmark; gx_u32 par; } SortPar;

static int reorder_pars(gx_story *s, gx_u32 off, gx_u32 n, int mode);
int gx_story_sort_pars(gx_story *s, gx_u32 off, gx_u32 n, int descending) { return reorder_pars(s, off, n, descending != 0); }
int gx_story_move_par(gx_story *s, gx_u32 off, int dir, gx_u32 *newoff) {   /* dir -1 up, 1 down; the offset follows the text */
  gx_u32 st, ot, p, a, rc;
  if (off >= s->tlen) off = s->tlen - 1;
  p = gx_story_par_index(s, off, &st);
  if (dir < 0 ? p == 0 : p + 1 >= s->npars) return GX_E_FORMAT;
  a = dir < 0 ? st - s->pars[p - 1].len : st;
  ot = s->pars[dir < 0 ? p - 1 : p + 1].len;
  if ((rc = reorder_pars(s, a, (dir < 0 ? ot : s->pars[p].len) + 1, 2))) return (int)rc;
  *newoff = dir < 0 ? off - ot : off + ot;
  return GX_OK;
}
static int reorder_pars(gx_story *s, gx_u32 off, gx_u32 n, int mode) {      /* 0 sort up, 1 sort down, 2 swap two */
  gx_u32 first, last, start = 0, pos, np, i, j, end, rc, rn = 0, mn = 0, tn = 0, run0, mark0, runs, marks, base;
  SortPar *it = NULL; gx_u8 *text = NULL; gx_par *pars = NULL; gx_run *rr = NULL; gx_mark *mm = NULL;
  if (off >= s->tlen) off = s->tlen - 1;
  first = gx_story_par_index(s, off, &start); base = start;
  last = gx_story_par_index(s, off + (n ? n - 1 : 0) >= s->tlen ? s->tlen - 1 : off + (n ? n - 1 : 0), &pos);
  np = last - first + 1;
  if (np < 2) return GX_E_FORMAT;
  for (i = 0, pos = base; i < np; i++) pos += s->pars[first + i].len;
  end = pos;
  if (mode != 2) for (i = base; i < end; i++) if (s->text[i] == GM_OBJECT) return GX_E_FORMAT;
  if ((rc = begin_edit(s, NULL))) return rc;
  for (i = 0, pos = base; i <= np; i++) { if ((rc = split_run(s, pos))) return rc; if (i < np) pos += s->pars[first + i].len; }
  run0 = gx_story_run_index(s, base, &start); mark0 = gx_story_marker_index(s, base);
  it = (SortPar *)gx_alloc(np * (gx_u32)sizeof(SortPar));
  if (!it) return GX_E_NOMEM;
  for (i = 0, pos = base; i < np; i++) {
    SortPar *p = &it[i]; gx_u32 got = 0;
    p->par = first + i; p->off = pos; p->len = s->pars[first + i].len;
    p->run = run0 + rn; while (got < p->len && run0 + rn < s->nruns) { got += s->runs[run0 + rn].len; rn++; }
    p->nrun = run0 + rn - p->run;
    p->mark = gx_story_marker_index(s, pos); pos += p->len; p->nmark = gx_story_marker_index(s, pos) - p->mark;
    mn += p->nmark;
  }
  runs = rn; marks = mn;
  if (mode == 2) { SortPar k = it[0]; it[0] = it[1]; it[1] = k; }
  else for (i = 1; i < np; i++) {                                /* insertion sort: stable, and lists are short */
    SortPar k = it[i];
    for (j = i; j; j--) {
      int c = gx_text_compare(s->text + it[j - 1].off, it[j - 1].len - 1, s->text + k.off, k.len - 1);
      if (mode ? c >= 0 : c <= 0) break;
      it[j] = it[j - 1];
    }
    it[j] = k;
  }
  text = (gx_u8 *)gx_alloc(end - base); pars = (gx_par *)gx_alloc(np * (gx_u32)sizeof(gx_par));
  rr = (gx_run *)gx_alloc(runs * (gx_u32)sizeof(gx_run)); mm = (gx_mark *)gx_alloc((marks + 1) * (gx_u32)sizeof(gx_mark));
  if (!text || !pars || !rr || !mm) { gx_free(it); gx_free(text); gx_free(pars); gx_free(rr); gx_free(mm); return GX_E_NOMEM; }
  for (i = 0, rn = 0, mn = 0; i < np; i++) {
    SortPar *p = &it[i];
    memcpy(text + tn, s->text + p->off, p->len); tn += p->len;
    pars[i] = s->pars[p->par];
    memcpy(rr + rn, s->runs + p->run, p->nrun * sizeof(gx_run)); rn += p->nrun;
    memcpy(mm + mn, s->marks + p->mark, p->nmark * sizeof(gx_mark)); mn += p->nmark;
  }
  /* a section or forced page break belongs to the place, not to the paragraph that moved */
  { static const gx_u8 ids[2] = { GP_SECT, GP_PAGE_BREAK_BEFORE }; gx_u32 q;
    for (q = 0; q < 2; q++) for (i = 0; i < np; i++) {
      gx_u32 len, len2; const gx_u8 *v = gx_props_get(&s->pars[first + i].props, ids[q], &len), *w = gx_props_get(&pars[i].props, ids[q], &len2);
      if (v || w) { gx_free(it); gx_free(text); gx_free(pars); gx_free(rr); gx_free(mm); return GX_E_FORMAT; }
    }
  }
  memcpy(s->text + base, text, end - base); memcpy(s->pars + first, pars, np * sizeof(gx_par));
  memcpy(s->runs + run0, rr, runs * sizeof(gx_run)); memcpy(s->marks + mark0, mm, marks * sizeof(gx_mark));
  gx_free(it); gx_free(text); gx_free(pars); gx_free(rr); gx_free(mm);
  merge_runs(s);
  return GX_OK;
}

/* the last match that starts before `before`, or -1 */
long gx_story_find_back(const gx_story *s, gx_u32 before, const char *what, gx_u32 n, int flags) {
  long at = gx_story_find(s, 0, what, n, flags), last = -1;
  while (at >= 0 && (gx_u32)at < before) { last = at; at = gx_story_find(s, (gx_u32)at + 1, what, n, flags); }
  return last;
}
