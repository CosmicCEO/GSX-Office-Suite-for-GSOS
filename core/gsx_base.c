#include "gsx_base.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef __ORCAC__
#include <memory.h>
#endif
void gx_move(void *to, const void *from, gx_u32 n) {
#ifdef __ORCAC__
  if (n) BlockMove((Pointer)from, (Pointer)to, (long)n);       /* ORCA's memmove is a byte loop */
#else
  memmove(to, from, n);
#endif
}

const gx_u8 GX_MAGIC[8] = {0x89, 'G', 'S', 'X', 0x0D, 0x0A, 0x1A, 0x0A};

const char *gx_errstr(int e) {
  switch (e) {
    case GX_OK: return "ok";
    case GX_E_NOMEM: return "out of memory";
    case GX_E_TRUNC: return "truncated or malformed data";
    case GX_E_MAGIC: return "not a GSX file";
    case GX_E_VERSION: return "unsupported version";
    case GX_E_CRITICAL: return "unknown critical chunk";
    case GX_E_FORMAT: return "invalid structure";
    case GX_E_LIMIT: return "limit exceeded";
    case GX_E_FAMILY: return "wrong document family";
    case GX_E_IO: return "I/O error";
  }
  return "error";
}

/* ---------- memory ---------- */
void *gx_alloc(gx_u32 n) { void *p = calloc(n ? n : 1, 1); return p; }
void *gx_realloc(void *p, gx_u32 n) { return realloc(p, n ? n : 1); }
void gx_free(void *p) { free(p); }
char *gx_strdup(const char *s) {
  size_t n = strlen(s) + 1; char *d = (char *)gx_alloc((gx_u32)n);
  if (d) memcpy(d, s, n);
  return d;
}

/* ---------- write buffer ---------- */
void gx_wb_init(gx_wbuf *w) { w->p = NULL; w->len = w->cap = 0; w->err = 0; }
void gx_wb_free(gx_wbuf *w) { gx_free(w->p); gx_wb_init(w); }
static int wb_room(gx_wbuf *w, gx_u32 n) {
  gx_u32 need;
  if (w->err) return 0;
  if (n > 0xFFFFFFFFu - w->len) { w->err = GX_E_LIMIT; return 0; }
  need = w->len + n;
  if (need > w->cap) {
    gx_u32 nc = w->cap ? w->cap : 64; gx_u8 *np;
    while (nc < need) { if (nc > 0x7FFFFFFFu) { nc = need; break; } nc *= 2; }
    np = (gx_u8 *)gx_realloc(w->p, nc);
    if (!np) { w->err = GX_E_NOMEM; return 0; }
    w->p = np; w->cap = nc;
  }
  return 1;
}
void gx_wb_bytes(gx_wbuf *w, const void *d, gx_u32 n) {
  if (!n || !wb_room(w, n)) return;
  memcpy(w->p + w->len, d, n); w->len += n;
}
void gx_wb_u8(gx_wbuf *w, gx_u8 v) { if (wb_room(w, 1)) w->p[w->len++] = v; }
void gx_wb_u16(gx_wbuf *w, gx_u16 v) { gx_wb_u8(w, (gx_u8)(v & 255)); gx_wb_u8(w, (gx_u8)(v >> 8)); }
void gx_wb_s16(gx_wbuf *w, gx_s16 v) { gx_wb_u16(w, (gx_u16)v); }
void gx_wb_u32(gx_wbuf *w, gx_u32 v) { gx_wb_u16(w, (gx_u16)(v & 0xFFFF)); gx_wb_u16(w, (gx_u16)(v >> 16)); }
void gx_wb_vu(gx_wbuf *w, gx_u32 v) {
  while (v >= 0x80) { gx_wb_u8(w, (gx_u8)((v & 0x7F) | 0x80)); v >>= 7; }
  gx_wb_u8(w, (gx_u8)v);
}
void gx_wb_pstr(gx_wbuf *w, const char *s) {
  size_t n = strlen(s); if (n > 255) n = 255;
  gx_wb_u8(w, (gx_u8)n); gx_wb_bytes(w, s, (gx_u32)n);
}
void gx_wb_lstr(gx_wbuf *w, const void *d, gx_u32 n) { gx_wb_vu(w, n); gx_wb_bytes(w, d, n); }
/* IEEE binary64 <-> 8 little-endian bytes, by arithmetic only. A byte copy of a double is not portable: ORCA/C
 * passes doubles in the wider SANE extended form, so the bytes at &v are not IEEE (seen on a real run: 1.0 came
 * out as 00 00 00 00 00 00 00 80). frexp/ldexp/floor work on the value, whatever its in-memory layout.
 * Negative zero is written as positive zero. NaN is written as a quiet NaN and read back as 0. */
#ifdef __ORCAC__
/* A double in a variable (not a parameter) is stored as IEEE binary64, so no SANE arithmetic is needed. */
static union { double d; gx_u8 b[8]; } f64u;
static int f64_frac(const gx_u8 *q) { return (q[6] & 15) | q[5] | q[4] | q[3] | q[2] | q[1] | q[0]; }
#endif
void gx_wb_f64(gx_wbuf *w, double v0) {
#ifdef __ORCAC__
  f64u.d = v0;
  if ((f64u.b[7] & 0x7F) == 0x7F && (f64u.b[6] & 0xF0) == 0xF0 && f64_frac(f64u.b)) { memset(f64u.b, 0, 8); f64u.b[7] = 0x7F; f64u.b[6] = 0xF8; }
  else if (!(f64u.b[7] & 0x7F) && !f64u.b[6] && !f64_frac(f64u.b)) f64u.b[7] = 0;     /* -0.0 is written as 0.0 */
  gx_wb_bytes(w, f64u.b, 8);
#else
  gx_u8 b[8]; int i, neg = 0, be = 0, e = 0; double f = 0.0, m, q;
  double v = v0;          /* assignment rounds an extended-precision argument to a true double */
  for (i = 0; i < 8; i++) b[i] = 0;
  if (v != v) { b[7] = 0x7F; b[6] = 0xF8; gx_wb_bytes(w, b, 8); return; }
  if (v < 0.0) { neg = 1; v = -v; }
  if (v - v != 0.0) { be = 0x7FF; }                         /* infinity */
  else if (v != 0.0) {
    m = frexp(v, &e); be = e + 1022;
    if (be >= 1) f = ldexp(m * 2.0 - 1.0, 52); else { be = 0; f = ldexp(v, 1074); }   /* normal / subnormal */
  }
  for (i = 0; i < 6; i++) { q = floor(f / 256.0); b[i] = (gx_u8)(int)(f - q * 256.0); f = q; }
  b[6] = (gx_u8)(((int)f & 15) | ((be & 15) << 4));
  b[7] = (gx_u8)((neg ? 0x80 : 0) | (be >> 4));
  gx_wb_bytes(w, b, 8);
#endif
}

/* ---------- read buffer ---------- */
void gx_rb_init(gx_rbuf *r, const void *p, gx_u32 len) { r->p = (const gx_u8 *)p; r->len = len; r->pos = 0; r->err = 0; }
const gx_u8 *gx_rb_take(gx_rbuf *r, gx_u32 n) {
  const gx_u8 *q;
  if (r->err) return NULL;
  if (n > r->len - r->pos) { r->err = GX_E_TRUNC; return NULL; }
  q = r->p + r->pos; r->pos += n; return q;
}
gx_u8 gx_rb_u8(gx_rbuf *r) {                                   /* no call to gx_rb_take: loading reads mostly single bytes */
  if (r->err) return 0;
  if (r->pos >= r->len) { r->err = GX_E_TRUNC; return 0; }
  return r->p[r->pos++];
}
gx_u16 gx_rb_u16(gx_rbuf *r) { const gx_u8 *q = gx_rb_take(r, 2); return q ? (gx_u16)(q[0] | (q[1] << 8)) : 0; }
gx_s16 gx_rb_s16(gx_rbuf *r) { return (gx_s16)gx_rb_u16(r); }
gx_u32 gx_rb_u32(gx_rbuf *r) {
  const gx_u8 *q = gx_rb_take(r, 4);
  return q ? ((gx_u32)q[0] | ((gx_u32)q[1] << 8) | ((gx_u32)q[2] << 16) | ((gx_u32)q[3] << 24)) : 0;
}
gx_u32 gx_rb_vu(gx_rbuf *r) {
  gx_u32 v = 0; int shift = 0, i;
  if (!r->err && r->pos < r->len && !(r->p[r->pos] & 0x80)) return r->p[r->pos++];       /* one byte, the usual case */
  for (i = 0; i < 5; i++) {
    gx_u8 b = gx_rb_u8(r);
    if (r->err) return 0;
    if (shift == 28 && (b & 0x70)) { r->err = GX_E_FORMAT; return 0; }  /* > 32 bits */
    v |= (gx_u32)(b & 0x7F) << shift;
    if (!(b & 0x80)) return v;
    shift += 7;
  }
  r->err = GX_E_FORMAT; return 0;
}
double gx_rb_f64(gx_rbuf *r) {
#ifdef __ORCAC__
  const gx_u8 *q = gx_rb_take(r, 8);
  if (!q || ((q[7] & 0x7F) == 0x7F && (q[6] & 0xF0) == 0xF0 && f64_frac(q))) return 0;
  memcpy(f64u.b, q, 8); return f64u.d;
#else
  const gx_u8 *q = gx_rb_take(r, 8); double f = 0.0, v; int i, be, neg;
  if (!q) return 0;
  neg = q[7] >> 7; be = ((q[7] & 0x7F) << 4) | (q[6] >> 4);
  for (i = 5; i >= 0; i--) f = f * 256.0 + (double)q[i];
  f += (double)(q[6] & 15) * 281474976710656.0;             /* bits 48..51 */
  if (be == 0x7FF) v = (f == 0.0) ? HUGE_VAL : 0.0;
  else if (be == 0) v = ldexp(f, -1074);
  else v = ldexp(f + 4503599627370496.0, be - 1075);
  return neg ? -v : v;
#endif
}
int gx_rb_pstr(gx_rbuf *r, char *out, gx_u32 outcap) {
  gx_u8 n = gx_rb_u8(r); const gx_u8 *q = gx_rb_take(r, n);
  if (r->err || !q) return GX_E_TRUNC;
  if (outcap) { gx_u32 c = n < outcap - 1 ? n : outcap - 1; memcpy(out, q, c); out[c] = 0; }
  return 0;
}
int gx_rb_eof(const gx_rbuf *r) { return r->pos >= r->len; }

/* ---------- chunk tree ---------- */
gx_node *gx_node_new(const char *tag, gx_u8 flags) {
  gx_node *n = (gx_node *)gx_alloc(sizeof(gx_node));
  if (!n) return NULL;
  memcpy(n->tag, tag, 4); n->tag[4] = 0; n->flags = flags; return n;
}
int gx_node_set(gx_node *n, const void *d, gx_u32 len) {
  gx_u8 *c = NULL;
  if (len) { c = (gx_u8 *)gx_alloc(len); if (!c) return GX_E_NOMEM; memcpy(c, d, len); }
  gx_free(n->data); n->data = c; n->len = len; return GX_OK;
}
void gx_node_append(gx_node **list, gx_node *n) {
  gx_node **pp = list; while (*pp) pp = &(*pp)->next; *pp = n;
}
void gx_node_add_kid(gx_node *parent, gx_node *kid) { gx_node_append(&parent->kids, kid); }
gx_node *gx_node_find(gx_node *list, const char *tag) {
  for (; list; list = list->next) if (!memcmp(list->tag, tag, 4)) return list;
  return NULL;
}
void gx_node_free_list(gx_node *n) {
  if (n && n->parsed) { gx_free(n); return; }
  while (n) { gx_node *nx = n->next; gx_node_free_list(n->kids); gx_free(n->data); gx_free(n); n = nx; }
}
gx_node *gx_node_clone(const gx_node *n) {
  gx_node *c = gx_node_new(n->tag, n->flags);
  if (!c) return NULL;
  if (n->len && gx_node_set(c, n->data, n->len)) { gx_node_free_list(c); return NULL; }
  if (n->kids) { c->kids = gx_node_clone_list(n->kids); if (!c->kids) { gx_node_free_list(c); return NULL; } }
  return c;
}
gx_node *gx_node_clone_list(const gx_node *n) {
  gx_node *head = NULL, **tail = &head;
  for (; n; n = n->next) {
    gx_node *c = gx_node_clone(n);
    if (!c) { gx_node_free_list(head); return NULL; }
    *tail = c; tail = &c->next;
  }
  return head;
}
int gx_tag_critical(const char *tag) { return tag[0] >= 'A' && tag[0] <= 'Z'; }

static int tag_valid(const gx_u8 *t) {
  int i; for (i = 0; i < 4; i++) { gx_u8 c = t[i]; if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) return 0; }
  return 1;
}

/* 16-bit halves: a 32-bit shift is slow on the IIgs, and few chunks pass 64 KB. */
static gx_u32 chunk_size(const gx_u8 *p) {
  gx_u32 n = (gx_u16)(p[4] | (p[5] << 8));
  if (p[6]) n |= (gx_u32)p[6] << 16;
  return n;
}
/* Every check on the chunks from p to end, and their number. Nothing is built from a file that fails one. */
static int check_seq(const gx_u8 *p, const gx_u8 *end, int depth, gx_u32 *count, int *saw_end) {
  while (p < end) {
    gx_u32 left = (gx_u32)(end - p), size; int rc;
    if (left < 8) return GX_E_TRUNC;
    if (!tag_valid(p)) return GX_E_FORMAT;
    if (p[7] & 0xF8) return GX_E_FORMAT;                           /* reserved flag bits */
    size = chunk_size(p);
    if (size > left - 8) return GX_E_TRUNC;
    if (++*count > GX_MAX_NODES) return GX_E_LIMIT;
    if (!depth && !memcmp(p, "ENDS", 4)) { *saw_end = 1; return GX_OK; }
    if (p[7] & GX_F_GROUP) {
      if (depth + 1 > GX_MAX_DEPTH) return GX_E_LIMIT;
      if ((rc = check_seq(p + 8, p + 8 + size, depth + 1, count, saw_end))) return rc;
    }
    p += 8 + size;
  }
  return GX_OK;
}
/* Nodes for chunks that check_seq passed, taken from *spare. */
static gx_node *fill_seq(const gx_u8 *p, const gx_u8 *end, int top, gx_node **spare) {
  gx_node *head = NULL, **tail = &head;
  while (p < end && !(top && !memcmp(p, "ENDS", 4))) {
    gx_u32 size = chunk_size(p); gx_node *n = (*spare)++;
    memcpy(n->tag, p, 4); n->tag[4] = 0; n->flags = p[7]; n->parsed = 0;
    n->data = NULL; n->len = 0; n->kids = n->next = NULL;
    p += 8;
    if (n->flags & GX_F_GROUP) n->kids = fill_seq(p, p + size, 0, spare);
    else if (size) { n->data = (gx_u8 *)p; n->len = size; }
    p += size;
    *tail = n; tail = &n->next;
  }
  return head;
}

int gx_parse(const void *data, gx_u32 len, gx_node **out) {
  const gx_u8 *p = (const gx_u8 *)data; gx_u32 count = 0; int saw_end = 0, rc; gx_node *block;
  *out = NULL;
  if (len < 8 || memcmp(p, GX_MAGIC, 8)) return GX_E_MAGIC;
  rc = check_seq(p + 8, p + len, 0, &count, &saw_end);
  if (rc) return rc;
  if (!saw_end) return GX_E_TRUNC;
  if (!--count) return GX_OK;                                      /* only ENDS */
  block = (gx_node *)gx_realloc(NULL, count * (gx_u32)sizeof(gx_node));     /* fill_seq sets every field */
  if (!block) return GX_E_NOMEM;
  *out = block; fill_seq(p + 8, p + len, 1, &block); (*out)->parsed = 1;
  return GX_OK;
}

/* Groups go straight into the one buffer and get their length afterwards: a buffer per level would hold the file
 * several times over, and memory is short at save time. */
static void ser_list(const gx_node *n, gx_wbuf *w, int depth) {
  for (; n; n = n->next) {
    if (n->flags & GX_F_GROUP) {
      gx_u32 at, len;
      if (depth + 1 > GX_MAX_DEPTH) { w->err = GX_E_LIMIT; return; }
      gx_wb_bytes(w, n->tag, 4); at = w->len; gx_wb_u32(w, 0);
      ser_list(n->kids, w, depth + 1);
      if (w->err) return;
      len = w->len - at - 4;
      if (len > GX_MAX_CHUNK) { w->err = GX_E_LIMIT; return; }
      w->p[at] = (gx_u8)(len & 255); w->p[at + 1] = (gx_u8)((len >> 8) & 255); w->p[at + 2] = (gx_u8)((len >> 16) & 255); w->p[at + 3] = n->flags;
    } else {
      if (n->len > GX_MAX_CHUNK) { w->err = GX_E_LIMIT; return; }
      gx_wb_bytes(w, n->tag, 4); gx_wb_u32(w, n->len | ((gx_u32)n->flags << 24));
      gx_wb_bytes(w, n->data, n->len);
    }
    if (w->err) return;
  }
}
static gx_u32 ser_size(const gx_node *n, int depth) {
  gx_u32 total = 0;
  for (; n; n = n->next) total += 8 + (!(n->flags & GX_F_GROUP) ? n->len : depth < GX_MAX_DEPTH ? ser_size(n->kids, depth + 1) : 0);
  return total;
}
int gx_serialize(const gx_node *list, gx_wbuf *w) {
  if (!w->cap) {                          /* the exact size at once: doubling needs up to three times the file */
    gx_u32 size = 16 + ser_size(list, 0);
    w->p = (gx_u8 *)gx_realloc(NULL, size);
    if (w->p) w->cap = size;
  }
  gx_wb_bytes(w, GX_MAGIC, 8);
  ser_list(list, w, 0);
  gx_wb_bytes(w, "ENDS", 4); gx_wb_u32(w, 0);
  return w->err;
}

/* ---------- property lists ---------- */
void gx_props_free(gx_props *pr) { gx_free(pr->p); pr->p = NULL; pr->len = 0; }
int gx_props_valid(const gx_u8 *p, gx_u32 len) {
  gx_rbuf r;
  gx_rb_init(&r, p, len);
  while (!gx_rb_eof(&r)) { gx_u32 n; gx_rb_u8(&r); n = gx_rb_vu(&r); gx_rb_take(&r, n); if (r.err) return 0; }
  return 1;
}
/* One record (id, length, bytes) from *q. NULL at the end or on damage. No reader object: this runs for every
 * run and paragraph of every redraw. */
const gx_u8 *gx_props_next(const gx_u8 **q, const gx_u8 *end, gx_u8 *id, gx_u32 *n) {
  const gx_u8 *p = *q; gx_u32 len;
  if (p >= end || p + 1 >= end) return NULL;
  *id = *p++; len = *p++;
  if (len & 0x80) { gx_rbuf r; gx_rb_init(&r, p - 1, (gx_u32)(end - p + 1)); len = gx_rb_vu(&r); if (r.err) return NULL; p += r.pos - 1; }
  if (len > (gx_u32)(end - p)) return NULL;
  *n = len; *q = p + len; return p;
}
const gx_u8 *gx_props_get(const gx_props *pr, gx_u8 id, gx_u32 *vlen) {
  const gx_u8 *q = pr->p, *end, *v; gx_u8 i; gx_u32 n;
  if (!pr->len) return NULL;
  end = q + pr->len;
  while ((v = gx_props_next(&q, end, &i, &n)) != NULL) {
    if (i == id) { if (vlen) *vlen = n; return v; }
    if (i > id) break;
  }
  return NULL;
}
int gx_props_set(gx_props *pr, gx_u8 id, const void *val, gx_u32 vlen) {
  gx_wbuf w; gx_rbuf r; int placed = 0;
  gx_wb_init(&w); gx_rb_init(&r, pr->p, pr->len);
  while (!gx_rb_eof(&r)) {
    gx_u8 i = gx_rb_u8(&r); gx_u32 n = gx_rb_vu(&r); const gx_u8 *v = gx_rb_take(&r, n);
    if (r.err) { gx_wb_free(&w); return GX_E_FORMAT; }
    if (!placed && i >= id) {
      gx_wb_u8(&w, id); gx_wb_vu(&w, vlen); gx_wb_bytes(&w, val, vlen); placed = 1;
      if (i == id) continue;
    }
    gx_wb_u8(&w, i); gx_wb_vu(&w, n); gx_wb_bytes(&w, v, n);
  }
  if (!placed) { gx_wb_u8(&w, id); gx_wb_vu(&w, vlen); gx_wb_bytes(&w, val, vlen); }
  if (w.err) { int e = w.err; gx_wb_free(&w); return e; }
  gx_free(pr->p); pr->p = w.p; pr->len = w.len; return GX_OK;
}
void gx_props_del(gx_props *pr, gx_u8 id) {
  gx_wbuf w; gx_rbuf r; gx_wb_init(&w); gx_rb_init(&r, pr->p, pr->len);
  while (!gx_rb_eof(&r)) {
    gx_u8 i = gx_rb_u8(&r); gx_u32 n = gx_rb_vu(&r); const gx_u8 *v = gx_rb_take(&r, n);
    if (r.err) break;
    if (i != id) { gx_wb_u8(&w, i); gx_wb_vu(&w, n); gx_wb_bytes(&w, v, n); }
  }
  if (w.err) { gx_wb_free(&w); return; }
  gx_free(pr->p); pr->p = w.p; pr->len = w.len;
}
int gx_props_copy(gx_props *dst, const gx_props *src) {
  gx_u8 *c = NULL;
  if (src->len) { c = (gx_u8 *)gx_alloc(src->len); if (!c) return GX_E_NOMEM; memcpy(c, src->p, src->len); }
  gx_free(dst->p); dst->p = c; dst->len = src->len; return GX_OK;
}
int gx_props_equal(const gx_props *a, const gx_props *b) {
  return a->len == b->len && (a->len == 0 || !memcmp(a->p, b->p, a->len));
}
gx_u16 gx_props_u16(const gx_props *pr, gx_u8 id, gx_u16 def) {
  gx_u32 n; const gx_u8 *v = gx_props_get(pr, id, &n);
  return (v && n >= 2) ? (gx_u16)(v[0] | (v[1] << 8)) : def;
}
gx_u8 gx_props_u8(const gx_props *pr, gx_u8 id, gx_u8 def) {
  gx_u32 n; const gx_u8 *v = gx_props_get(pr, id, &n);
  return (v && n >= 1) ? v[0] : def;
}

/* ---------- Mac OS Roman / UTF-8 ---------- */
static const gx_u16 MR[256] = {
#include "gsx_macroman.inc"
};
gx_u32 gx_macroman_to_unicode(gx_u8 b) { return MR[b]; }
int gx_unicode_to_macroman(gx_u32 cp) {
  int i;
  if (cp < 0x80) return (int)cp;
  if (cp > 0xFFFF) return -1;
  for (i = 0x80; i < 256; i++) if (MR[i] == cp) return i;
  return -1;
}
int gx_utf8_decode(const gx_u8 *s, gx_u32 n, gx_u32 *cp) {
  gx_u8 c; int need, i; gx_u32 v;
  if (!n) return 0;
  c = s[0];
  if (c < 0x80) { *cp = c; return 1; }
  if (c >= 0xC2 && c < 0xE0) { need = 1; v = c & 0x1F; }
  else if (c >= 0xE0 && c < 0xF0) { need = 2; v = c & 0x0F; }
  else if (c >= 0xF0 && c < 0xF5) { need = 3; v = c & 0x07; }
  else return 0;
  if ((gx_u32)need >= n) return 0;
  for (i = 1; i <= need; i++) { if ((s[i] & 0xC0) != 0x80) return 0; v = (v << 6) | (s[i] & 0x3F); }
  if ((need == 2 && v < 0x800) || (need == 3 && (v < 0x10000 || v > 0x10FFFF)) || (v >= 0xD800 && v <= 0xDFFF)) return 0;
  *cp = v; return need + 1;
}
int gx_utf8_encode(gx_u32 cp, gx_u8 out[4]) {
  if (cp < 0x80) { out[0] = (gx_u8)cp; return 1; }
  if (cp < 0x800) { out[0] = (gx_u8)(0xC0 | (cp >> 6)); out[1] = (gx_u8)(0x80 | (cp & 0x3F)); return 2; }
  if (cp < 0x10000) { out[0] = (gx_u8)(0xE0 | (cp >> 12)); out[1] = (gx_u8)(0x80 | ((cp >> 6) & 0x3F)); out[2] = (gx_u8)(0x80 | (cp & 0x3F)); return 3; }
  out[0] = (gx_u8)(0xF0 | (cp >> 18)); out[1] = (gx_u8)(0x80 | ((cp >> 12) & 0x3F)); out[2] = (gx_u8)(0x80 | ((cp >> 6) & 0x3F)); out[3] = (gx_u8)(0x80 | (cp & 0x3F)); return 4;
}
