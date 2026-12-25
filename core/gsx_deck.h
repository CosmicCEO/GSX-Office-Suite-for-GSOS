/* GSX Deck family: slides with masters, layouts, six box kinds, notes, transitions (no animations). */
#ifndef GSX_DECK_H
#define GSX_DECK_H
#include "gsx_doc.h"

enum { GB_TEXT = 1, GB_IMAGE = 2, GB_RECT = 3, GB_ROUND = 4, GB_ELLIPSE = 5, GB_LINE = 6, GB_TABLE = 7 };
/* A table box is a story: each paragraph is a row, tabs separate its cells. */
#define GX_BOX_HAS_STORY(k) ((k) == GB_TEXT || (k) == GB_TABLE)
enum { GR_NONE = 0, GR_TITLE = 1, GR_BODY = 2, GR_SUBTITLE = 3, GR_FOOTER = 4, GR_NUMBER = 5, GR_IMAGE = 6 };
#define GR_DATE 10             /* the master's date box (7-9 are below) */
enum { GT_NONE = 0, GT_CUT, GT_FADE, GT_WIPE, GT_PUSH, GT_COVER, GT_UNCOVER, GT_SPLIT, GT_BLINDS, GT_MAXKIND = GT_BLINDS };
#define GX_NOCOLOR 255
#define GX_MAX_SLIDES 999
#define GX_MAX_BOXES 64

typedef struct {
  gx_u32 oid; gx_u8 kind, role, fill, line, linew;
  gx_s16 x, y; gx_u16 w, h;
  gx_u32 ref;                  /* story oid (text) or image oid (preserved IMAG) */
  gx_props p;                  /* BX_*; owned by the box */
} gx_box;
typedef struct { gx_u8 role; gx_s16 x, y; gx_u16 w, h; gx_u32 style_oid; } gx_ph;
typedef struct { gx_u32 oid; gx_u8 bg; gx_box *boxes; gx_u32 nboxes; } gx_master;
#define GX_NAME_LEN 24
typedef struct { gx_u32 oid, master_oid; gx_ph *ph; gx_u32 nph; char name[GX_NAME_LEN]; gx_box *boxes; gx_u32 nboxes; } gx_layout_def;  /* boxes: art on the layout */
typedef struct { gx_u8 kind, advance, dir; gx_u16 duration_ms, delay_ms; } gx_trans;
typedef struct {
  gx_u32 oid, layout_oid, notes_oid; gx_box *boxes; gx_u32 nboxes; gx_trans tran; gx_node *extras;
  gx_props p;                  /* SL_* */
} gx_slide;
typedef struct {
  gx_common c; gx_u16 sw, sh;
  gx_master *masters; gx_u32 nmasters;
  gx_layout_def *layouts; gx_u32 nlayouts;
  gx_slide *slides; gx_u32 nslides;
  gx_props p;                  /* DP_* */
  gx_master nm, hm;            /* notes and handout masters */
} gx_deck;

gx_deck *gx_deck_new(void);                       /* 4:3 slide, one master, layouts: Title, Title+Body */
void gx_deck_free(gx_deck *d);
gx_layout_def *gx_deck_find_layout(const gx_deck *d, gx_u32 oid);
gx_slide *gx_deck_find_slide(const gx_deck *d, gx_u32 oid);
int  gx_deck_add_slide(gx_deck *d, gx_u32 layout_oid, gx_u32 at, gx_u32 *oid_out);   /* instantiates placeholders as text boxes */
int  gx_deck_delete_slide(gx_deck *d, gx_u32 index);
int  gx_deck_duplicate_slide(gx_deck *d, gx_u32 index, gx_u32 *oid_out);    /* copy goes after the original */
int  gx_deck_move_slide(gx_deck *d, gx_u32 from, gx_u32 to);
int  gx_deck_add_box(gx_deck *d, gx_slide *s, gx_u8 kind, gx_s16 x, gx_s16 y, gx_u16 w, gx_u16 h, gx_box **out);
int  gx_deck_delete_box(gx_deck *d, gx_slide *s, gx_u32 index);
gx_story *gx_deck_box_story(const gx_deck *d, const gx_box *b);
gx_story *gx_deck_notes(gx_deck *d, gx_slide *s, int create);
int  gx_deck_set_transition(gx_deck *d, gx_slide *s, const gx_trans *t);   /* validates kind/dir */
/* Bullets on body boxes and centred subtitles, for paragraphs that say nothing about it (GL_NONE turns them off). */
void gx_deck_defaults(gx_deck *d);
void gx_deck_slide_defaults(gx_deck *d, gx_u32 i);                       /* for one slide */
enum { GO_FRONT = 1, GO_FORWARD, GO_BACKWARD, GO_BACK };
int  gx_deck_order_box(gx_slide *s, gx_u32 i, int how);                  /* the box's new index, or -1 */
/* Copy and paste. A clip is a deck of one slide holding the slide (box < 0) or one box; free it with gx_deck_free. */
gx_deck *gx_deck_clip(gx_deck *d, gx_u32 slide, int box);
int  gx_deck_paste_slide(gx_deck *d, gx_deck *clip, gx_u32 at);
int  gx_deck_paste_box(gx_deck *d, gx_slide *s, gx_deck *clip, gx_u32 *idx);   /* the clip's first box, on top */
int  gx_deck_std_layouts(gx_deck *d);             /* adds "Title only" and "Blank" to a deck that has only two layouts */
int  gx_deck_master_box(gx_deck *d, gx_u8 role, const char *utf8);  /* sets the master's footer or number box; NULL removes it */
gx_box *gx_deck_master_find(const gx_deck *d, gx_u8 role);
int  gx_deck_from_outline(gx_deck *d, const char *utf8, gx_u32 n);          /* "Title" lines; tab-indented lines become body */
int  gx_deck_to_text(const gx_deck *d, gx_wbuf *w);                         /* slide titles/bodies/notes as UTF-8 */
int  gx_deck_save(const gx_deck *d, gx_wbuf *out);
int  gx_deck_load(const void *data, gx_u32 len, gx_deck **out);
/* An undo record of some slides, much smaller than the saved deck: it puts back the n slides now at `at`, with their
 * text and notes, in place of the del slides that will be there after the change (n = del = 1: a slide is edited; n = 0,
 * del = 1: one is added). swap applies a record and writes its inverse; GX_E_FORMAT if the deck no longer has the number
 * of slides the change should have left. On an error the deck is unchanged. Palette, fonts and layouts only ever grow
 * between two whole-deck records, so they are not in it. */
#define GX_IS_SLIDES(p) ((p)[0] == 's')
int  gx_slides_snap(const gx_deck *d, gx_u32 at, gx_u32 n, gx_u32 del, gx_wbuf *w);
int  gx_slides_swap(gx_deck *d, const gx_u8 *rec, gx_u32 len, gx_wbuf *inverse);

/* ---- 0.7: properties, layouts, masters, themes, arranging, sizes (gsx_deckx.c) ---- */
enum { BX_VALIGN = 1, BX_ML, BX_MT, BX_MR, BX_MB, BX_NOWRAP, BX_AUTOFIT, BX_COLS, BX_LINK, BX_TABLE, BX_EFFECT, BX_DASH, BX_CAP, BX_JOIN, BX_ALPHA, BX_LINEPT };
/* Line style: the width is BX_LINEPT (u16, hundredths of a point); gx_box.linew is the pre-0.7.3 width in pixels of a
 * 150-row slide, kept near it for older readers. The others are one-byte properties, absent = 0. BX_ALPHA: see-through quarters, 0..3. */
enum { GLD_SOLID, GLD_DASH, GLD_DOT, GLD_DASHDOT, GLD_LONGDASH, GLD_N };
enum { GLC_FLAT, GLC_SQUARE, GLC_ROUND };
enum { GLJ_MITER, GLJ_BEVEL, GLJ_ROUND };
#define GLJ_SOLID 8                /* gx_thick_frame: the whole area inside those corners, for the fill */
enum { SL_HIDDEN = 1, SL_HIDEBG, SL_BG, SL_NOCLICK };
enum { DP_THEME = 1, DP_VARIANT, DP_COLORS, DP_FONTS, DP_EFFECT, DP_BGSTYLE, DP_BG, DP_SLOTS,
       DP_TITLE = 16, DP_SUBJECT, DP_AUTHOR, DP_KEYWORDS, DP_COMMENTS, DP_PERPAGE };
enum { GFILL_SOLID = 1, GFILL_GRADIENT = 2, GFILL_PATTERN = 3 };
typedef struct { gx_u8 kind, c1, c2; } gx_bg;
enum { GLK_SLIDE = 1, GLK_NEXT, GLK_PREV, GLK_FIRST, GLK_LAST, GLK_END, GLK_URL };
enum { GR_TEXT = 7, GR_TABLEPH = 8, GR_THEMEART = 9 };  /* extra placeholder roles; art a theme put on the master */
#define GX_SCHEME_SLOTS 8                              /* palette 0..7 follow the colour scheme: dark, light, accents */

void gx_free_boxes(gx_box *b, gx_u32 n);
int  gx_copy_box(gx_box *to, const gx_box *from);      /* plain copy plus its own props */
/* line width in hundredths of a point; sh is the deck's slide height (576 to the inch) */
gx_u16 gx_box_linew(const gx_box *b, gx_u16 sh);
void gx_box_set_linew(gx_box *b, gx_u16 pt100, gx_u16 sh);
int  gx_line_px(gx_u16 pt100, int page_h, gx_u16 sh);    /* rows on a slide drawn page_h tall, at least 1 */
const char *gx_deck_layout_name(const gx_deck *d, gx_u32 i);
int  gx_deck_layout_index(const gx_deck *d, gx_u32 oid);
int  gx_deck_insert_layout(gx_deck *d, const char *name);             /* a title-and-content layout at the end; its index */
int  gx_deck_rename_layout(gx_deck *d, gx_u32 i, const char *name);
int  gx_deck_delete_layout(gx_deck *d, gx_u32 i);                     /* refused while a slide uses it, or for the last one */
int  gx_deck_set_layout(gx_deck *d, gx_u32 slide, gx_u32 layout_oid);  /* move the slide to another layout, keeping its text */
int  gx_deck_reset_slide(gx_deck *d, gx_u32 i);                       /* placeholders back to the layout's places and looks */

/* Master view: the slides are swapped for one editable page per master: slide master, each layout, notes master,
 * handout master. Close writes the pages back and restores the slides. */
typedef struct { gx_slide *slides; gx_u32 nslides; int open; } gx_mview;
int  gx_deck_mv_open(gx_deck *d, gx_mview *mv);
int  gx_deck_mv_close(gx_deck *d, gx_mview *mv);

extern const char *const gx_theme_names[]; extern const char *const gx_colors_names[]; extern const char *const gx_fonts_names[];
extern const char *const gx_effect_names[]; extern const char *const gx_bgstyle_names[]; extern const char *const gx_variant_names[];
enum { GX_NTHEMES = 6, GX_NCOLORSETS = 7, GX_NFONTSETS = 5, GX_NEFFECTS = 3, GX_NBGSTYLES = 4, GX_NVARIANTS = 4 };
int  gx_deck_theme(gx_deck *d, int i);
int  gx_deck_variant(gx_deck *d, int i);
int  gx_deck_colors(gx_deck *d, int i);
int  gx_deck_fonts(gx_deck *d, int i);
void gx_deck_effect(gx_deck *d, int i);
void gx_deck_bg_style(gx_deck *d, int i);
int  gx_deck_bg_get(const gx_deck *d, const gx_slide *s, gx_bg *bg);  /* what is behind a slide (NULL: the master) */
void gx_deck_bg_set(gx_deck *d, gx_slide *s, const gx_bg *bg);        /* s NULL: every slide; bg NULL: follow the theme */

/* mask: bit i of mask[i / 32] is box i. One box aligns to the slide. */
enum { GAL_LEFT, GAL_CENTER, GAL_RIGHT, GAL_TOP, GAL_MIDDLE, GAL_BOTTOM, GAL_DIST_H, GAL_DIST_V };
int  gx_deck_align(const gx_deck *d, gx_slide *s, const gx_u32 mask[2], int how);
int  gx_deck_set_size(gx_deck *d, gx_u16 w, gx_u16 h);                /* boxes and placeholders scale with it */
/* copy [off, off+n) of src, with its character formatting, into dst at at */
int  gx_story_paste_from(gx_story *dst, gx_u32 at, const gx_story *src, gx_u32 off, gx_u32 n);

/* internal to the deck files */
int  gx_deck_put(gx_node *parent, const char *tag, gx_wbuf *w);
void gx_deck_wboxes(gx_wbuf *w, const gx_box *b, gx_u32 n);
int  gx_deck_rboxes(gx_rbuf *r, gx_box **out, gx_u32 *n);
int  gx_deckx_save(const gx_deck *d, gx_node *deck_group);
int  gx_deckx_save_slide(const gx_slide *s, gx_node *slide_group);
int  gx_deckx_take(gx_deck *d, const gx_node *k);                      /* 1 taken, 0 not ours, < 0 error */
int  gx_deckx_take_slide(gx_slide *s, const gx_node *k);
void gx_deck_drop_box_story(gx_deck *d, gx_u32 oid);

/* ---- 0.7.2 ---- */
/* copy box i on top of its own slide, moved by (dx, dy) */
int  gx_deck_dup_box(gx_deck *d, gx_slide *s, gx_u32 i, int dx, int dy, gx_u32 *idx);
/* every use of the font called `from` shows `to`; the number of font entries and table runs changed.
 * Table text with no font or size of its own shows in Shaston, so it counts as Shaston. */
int  gx_deck_plain_table_text(const gx_deck *d);
int  gx_deck_replace_font(gx_deck *d, const char *from, const char *to);
/* The date on every slide: a field in the format `fmt`, or the fixed text; fmt < 0 removes it. */
int  gx_deck_master_date(gx_deck *d, int fmt, const char *fixed);
/* Line geometry in 640-mode pixels (one is half as wide as it is tall); w is the line's height-wise thickness. */
typedef void (*gx_seg_fn)(void *ctx, int x0, int y0, int x1, int y1);
typedef void (*gx_span_fn)(void *ctx, int y, int x0, int x1);              /* row y, columns x0 .. x1-1 */
void gx_dash_seg(int x0, int y0, int x1, int y1, int w, int dash, gx_seg_fn f, void *ctx);
void gx_thick_seg(int x0, int y0, int x1, int y1, int w, int cap, gx_span_fn f, void *ctx);
void gx_thick_frame(int x0, int y0, int x1, int y1, int w, int join, gx_span_fn f, void *ctx);

/* ---- 0.7: table boxes (gsx_dtable.c) ----
 * The text stays a story (row per paragraph, tabs between cells); sizes, styles and cells sit in BX_TABLE. */
#define GX_DT_ROWS 16
#define GX_DT_COLS 10
enum { GTO_HEADER = 1, GTO_TOTAL = 2, GTO_BANDROWS = 4, GTO_FIRSTCOL = 8, GTO_LASTCOL = 16, GTO_BANDCOLS = 32 };
typedef struct { gx_u8 fill, borders, halign, valign, margin, cs, rs; } gx_dcell;   /* cs == 0: covered by a merge */
typedef struct {
  gx_u8 rows, cols, style, opts;
  gx_u16 colw[GX_DT_COLS];              /* shares of the box width */
  gx_u16 rowh[GX_DT_ROWS];              /* eighth-points; 0 = one line */
  gx_dcell c[GX_DT_ROWS][GX_DT_COLS];
} gx_dtab;
extern const char *const gx_dt_style_names[];
enum { GX_DT_NSTYLES = 5 };
int  gx_dtab_get(const gx_deck *d, const gx_box *b, gx_dtab *t);
int  gx_dtab_put(gx_box *b, const gx_dtab *t);
void gx_dtab_text(const gx_story *s, int r, int c, gx_u32 *start, gx_u32 *end);   /* bytes of a cell */
void gx_dtab_cell_at(const gx_story *s, gx_u32 off, int *r, int *c);
int  gx_dtab_insert_row(gx_deck *d, gx_box *b, int at);
int  gx_dtab_delete_row(gx_deck *d, gx_box *b, int at);
int  gx_dtab_insert_col(gx_deck *d, gx_box *b, int at);
int  gx_dtab_delete_col(gx_deck *d, gx_box *b, int at);
int  gx_dtab_merge(gx_deck *d, gx_box *b, int r0, int c0, int r1, int c1);
int  gx_dtab_split(gx_deck *d, gx_box *b, int r, int c, int rows);      /* side by side, or one above the other */
void gx_dtab_distribute(gx_dtab *t, int rows, gx_u16 box_h);
/* The look of a cell: fill slot (255 none) and whether its text is bold. */
void gx_dtab_look(const gx_dtab *t, int r, int c, gx_u8 *fill, int *bold);
#endif
