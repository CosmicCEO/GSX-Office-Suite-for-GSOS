/* GSX core: base types, byte buffers, chunk container.
 * Portable C99. Sizes use explicit-width types so the same code compiles
 * for a 16-bit-int target (ORCA/C) once gx_u32 maps to unsigned long. */
#ifndef GSX_BASE_H
#define GSX_BASE_H
#include <stddef.h>
#include <stdint.h>

typedef uint8_t  gx_u8;
typedef uint16_t gx_u16;
typedef uint32_t gx_u32;
typedef int16_t  gx_s16;
typedef int32_t  gx_s32;

/* Error codes (0 = ok). */
enum {
  GX_OK = 0, GX_E_NOMEM = 1, GX_E_TRUNC = 2, GX_E_MAGIC = 3, GX_E_VERSION = 4,
  GX_E_CRITICAL = 5, GX_E_FORMAT = 6, GX_E_LIMIT = 7, GX_E_FAMILY = 8, GX_E_IO = 9
};
const char *gx_errstr(int e);

/* Limits (spec section 10). */
#define GX_MAX_DEPTH   8
#define GX_MAX_NODES   200000u
#define GX_MAX_CHUNK   0x00FFFFFFu

/* ---- write buffer ---- */
typedef struct { gx_u8 *p; gx_u32 len, cap; int err; } gx_wbuf;
void gx_wb_init(gx_wbuf *w);
void gx_wb_free(gx_wbuf *w);
void gx_wb_u8(gx_wbuf *w, gx_u8 v);
void gx_wb_u16(gx_wbuf *w, gx_u16 v);
void gx_wb_u32(gx_wbuf *w, gx_u32 v);
void gx_wb_vu(gx_wbuf *w, gx_u32 v);
void gx_wb_s16(gx_wbuf *w, gx_s16 v);
void gx_wb_bytes(gx_wbuf *w, const void *d, gx_u32 n);
void gx_wb_pstr(gx_wbuf *w, const char *s);          /* u8 length + bytes (<=255) */
void gx_wb_lstr(gx_wbuf *w, const void *d, gx_u32 n); /* vu length + bytes */
void gx_wb_f64(gx_wbuf *w, double v);                 /* IEEE binary64, little-endian */

/* ---- read buffer (bounds-checked; sets err instead of overrunning) ---- */
typedef struct { const gx_u8 *p; gx_u32 len, pos; int err; } gx_rbuf;
void gx_rb_init(gx_rbuf *r, const void *p, gx_u32 len);
gx_u8  gx_rb_u8(gx_rbuf *r);
gx_u16 gx_rb_u16(gx_rbuf *r);
gx_u32 gx_rb_u32(gx_rbuf *r);
gx_s16 gx_rb_s16(gx_rbuf *r);
gx_u32 gx_rb_vu(gx_rbuf *r);
double gx_rb_f64(gx_rbuf *r);
const gx_u8 *gx_rb_take(gx_rbuf *r, gx_u32 n);        /* NULL + err on overrun */
int    gx_rb_pstr(gx_rbuf *r, char *out, gx_u32 outcap); /* copies, NUL-terminates; 0 ok */
int    gx_rb_eof(const gx_rbuf *r);

/* ---- memory ---- */
void *gx_alloc(gx_u32 n);                  /* zeroed */
void *gx_realloc(void *p, gx_u32 n);
void  gx_free(void *p);
void  gx_move(void *to, const void *from, gx_u32 n);   /* memmove; on the IIgs the Memory Manager's block move */
char *gx_strdup(const char *s);

/* ---- chunk tree ---- */
#define GX_F_ANCHORED 0x01
#define GX_F_VOLATILE 0x02
#define GX_F_GROUP    0x04

typedef struct gx_node {
  char tag[5];
  gx_u8 flags;
  gx_u8 parsed;                  /* first node of a parsed tree: one block holds all of it, and data points into the file */
  gx_u8 *data; gx_u32 len;       /* payload (for groups: unused, kids hold content) */
  struct gx_node *kids;          /* first child (groups) */
  struct gx_node *next;          /* next sibling */
} gx_node;

gx_node *gx_node_new(const char *tag, gx_u8 flags);
gx_node *gx_node_clone(const gx_node *n);                 /* deep copy of one node + kids, not siblings */
void     gx_node_free_list(gx_node *n);                   /* frees siblings and kids */
int      gx_node_set(gx_node *n, const void *d, gx_u32 len);
void     gx_node_append(gx_node **list, gx_node *n);      /* append at end of sibling list */
void     gx_node_add_kid(gx_node *parent, gx_node *kid);
gx_node *gx_node_find(gx_node *list, const char *tag);    /* first sibling with tag */
gx_node *gx_node_clone_list(const gx_node *n);
int      gx_tag_critical(const char *tag);                /* first letter uppercase */

/* Parse a whole GSX file into a list of top-level nodes (excluding ENDS).
 * Returns GX_OK or an error; *out is NULL on error. The nodes point into data, so it must stay in memory until the
 * list is freed. Read the tree, or clone what is to be kept: never change it, or free or move a part of it. */
int  gx_parse(const void *data, gx_u32 len, gx_node **out);
/* Serialize magic + nodes + ENDS. */
int  gx_serialize(const gx_node *list, gx_wbuf *w);

extern const gx_u8 GX_MAGIC[8];

/* ---- property lists (TLV: u8 id, vu len, value). Canonical form sorted by id. ---- */
typedef struct { gx_u8 *p; gx_u32 len; } gx_props;
void gx_props_free(gx_props *pr);
int  gx_props_set(gx_props *pr, gx_u8 id, const void *val, gx_u32 vlen);   /* replace or add */
void gx_props_del(gx_props *pr, gx_u8 id);
const gx_u8 *gx_props_next(const gx_u8 **q, const gx_u8 *end, gx_u8 *id, gx_u32 *n);
const gx_u8 *gx_props_get(const gx_props *pr, gx_u8 id, gx_u32 *vlen);     /* NULL if absent */
int  gx_props_copy(gx_props *dst, const gx_props *src);
int  gx_props_equal(const gx_props *a, const gx_props *b);
int  gx_props_valid(const gx_u8 *p, gx_u32 len);                           /* well-formed TLV? */
gx_u16 gx_props_u16(const gx_props *pr, gx_u8 id, gx_u16 def);
gx_u8  gx_props_u8(const gx_props *pr, gx_u8 id, gx_u8 def);

/* ---- Mac OS Roman <-> UTF-8 ---- */
gx_u32 gx_macroman_to_unicode(gx_u8 b);
int    gx_unicode_to_macroman(gx_u32 cp);   /* -1 if unmappable */
int    gx_utf8_decode(const gx_u8 *s, gx_u32 n, gx_u32 *cp);   /* returns bytes used, 0 on error */
int    gx_utf8_encode(gx_u32 cp, gx_u8 out[4]);                /* returns length */
#endif
