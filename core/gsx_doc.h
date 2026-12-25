/* GSX core: shared document parts, stories (text engine), Word documents. */
#ifndef GSX_DOC_H
#define GSX_DOC_H
#include "gsx_base.h"

/* property ids (spec 4.1) */
enum {
  GP_FONT = 1, GP_SIZE = 2, GP_FACE = 3, GP_COLOR = 4, GP_BG = 5,
  GP_ALIGN = 10, GP_INDENT_L = 11, GP_INDENT_R = 12, GP_INDENT_FIRST = 13,
  GP_SPACE_BEFORE = 14, GP_SPACE_AFTER = 15, GP_LINE_SPACING = 16, GP_TABS = 17,
  GP_KEEP_NEXT = 18, GP_PAGE_BREAK_BEFORE = 19, GP_LIST = 20, GP_SECT = 21, GP_BORDER = 30, GP_SHADING = 32, GP_TBL_BAND = 33, GP_TBL_FLAGS = 34,
  GP_FORMULA = 43,   /* table cell: formula, NUL, the result it last wrote */
  GP_CAPS = 40,      /* 1 all capitals, 2 small capitals */
  GP_SPACING = 41,   /* signed eighth-points added after each character */
  GP_LINK = 42       /* hyperlink: kind, then slide oid or text */
};
/* face bits = QuickDraw II text face bits */
enum { GF_BOLD = 1, GF_ITALIC = 2, GF_UNDERLINE = 4, GF_OUTLINE = 8, GF_SHADOW = 16,
       GF_STRIKE = 32, GF_SUPER = 64, GF_SUB = 128 };          /* the last three are ours, not QuickDraw's */
enum { GL_NONE = 0, GL_BULLET = 1, GL_NUMBER = 2, GL_OUTLINE = 3 };   /* outline: 1. 1.1. 1.1.1. */              /* first byte of GP_LIST; the second is the level */
#define GX_LIST_INDENT 288                                       /* eighth-points per list level */
enum { GA_LEFT = 0, GA_CENTER = 1, GA_RIGHT = 2, GA_JUSTIFY = 3 };
/* marker bytes in story text */
#define GM_FOREIGN 0x01
#define GM_OBJECT  0x1C
#define GM_FOOTREF 0x1D
#define GM_FIELD   0x1E
#define GM_SOFTHYPHEN 0x1F
#define GM_CR 0x0D
#define GM_COLBREAK 0x0E
int gx_is_marker(gx_u8 b);

/* feature bits */
enum { GFT_TABLES = 1u<<0, GFT_FOOTNOTES = 1u<<1, GFT_FIELDS = 1u<<2, GFT_HEADFOOT = 1u<<3, GFT_LISTS = 1u<<4,
       GFT_IMAGES = 1u<<5, GFT_FORMULAS = 1u<<6, GFT_MERGED = 1u<<7, GFT_TRANSITIONS = 1u<<8,
       GFT_NOTES = 1u<<9, GFT_MASTERS = 1u<<10, GFT_KNOWN_MASK = 0x7FFu };
enum { GFAM_WORD = 1, GFAM_GRID = 2, GFAM_DECK = 3 };

/* ---------- story ---------- */
typedef struct { gx_u32 len; gx_u8 style; gx_props props; } gx_par;
typedef struct { gx_u32 len; gx_u8 style; gx_props props; } gx_run;
typedef struct { gx_u8 *data; gx_u32 len; } gx_mark;          /* raw record incl. length prefixes */
#define GX_UNDO_MAX 32
/* Undo keeps only what an edit changed: for text, paragraphs, runs and marks (in that order), the old middle
 * between pre unchanged items at the front and suf at the back. */
typedef struct { void *p; gx_u32 n, pre, suf; void *spare; } gx_span;   /* spare: room reserved while undoing */
typedef struct gx_ustep { struct gx_ustep *next; int joined; gx_span a[4]; } gx_ustep;   /* joined: one step with next */

typedef struct gx_story {
  gx_u32 oid; gx_u8 role;
  gx_u8 *text; gx_u32 tlen, tcap;
  gx_par *pars; gx_u32 npars, cappars;
  gx_run *runs; gx_u32 nruns, capruns;
  gx_mark *marks; gx_u32 nmarks, capmarks;
  gx_node *extras;                     /* unknown ancillary chunks inside STRY */
  gx_ustep *undo, *redo; int nundo, nredo;     /* newest first; the counts are steps, not records */
  int undo_on;
  gx_u32 edits;                        /* undo steps made minus undone: orders story edits against page setup */
  gx_u32 chg_head, chg_tail;           /* after undo or redo: characters at the front and back that did not change */
} gx_story;

gx_story *gx_story_new(gx_u32 oid, gx_u8 role);
void gx_story_free(gx_story *s);
int  gx_story_check(const gx_story *s);                         /* invariants; 0 = ok */
int  gx_story_insert(gx_story *s, gx_u32 off, const void *text, gx_u32 n);
int  gx_story_insert_marker(gx_story *s, gx_u32 off, gx_u8 byte, const void *payload, gx_u32 plen);
int  gx_story_delete(gx_story *s, gx_u32 off, gx_u32 n);
int  gx_story_format(gx_story *s, gx_u32 off, gx_u32 n, gx_u8 id, const void *val, gx_u32 vlen); /* val NULL = remove */
int  gx_story_set_run_style(gx_story *s, gx_u32 off, gx_u32 n, gx_u8 style);
int  gx_story_par_prop(gx_story *s, gx_u32 off, gx_u8 id, const void *val, gx_u32 vlen);
int  gx_story_par_style(gx_story *s, gx_u32 off, gx_u8 style);
gx_u32 gx_story_par_index(const gx_story *s, gx_u32 off, gx_u32 *start);   /* paragraph containing off */
gx_u32 gx_story_run_index(const gx_story *s, gx_u32 off, gx_u32 *start);
gx_u32 gx_story_marker_index(const gx_story *s, gx_u32 off);               /* markers strictly before off */
int  gx_story_undo(gx_story *s);
int  gx_story_redo(gx_story *s);
enum { GX_FIND_CASE = 1, GX_FIND_WORD = 2 };
long gx_story_find(const gx_story *s, gx_u32 from, const char *what, gx_u32 n, int flags);    /* offset, or -1 */
enum { GX_CASE_UPPER = 0, GX_CASE_LOWER = 1, GX_CASE_TITLE = 2, GX_CASE_SENTENCE = 3, GX_CASE_TOGGLE = 4 };
int  gx_story_change_case(gx_story *s, gx_u32 off, gx_u32 n, int mode);   /* A-Z only; formatting stays; one undo step */
long gx_story_replace_all(gx_story *s, const char *what, gx_u32 n, const char *with, gx_u32 m, int flags);   /* count; one undo step */
void gx_story_undo_join(gx_story *s);   /* make the last edit part of the one before it */
gx_node *gx_story_to_node(const gx_story *s, int *err);
gx_story *gx_story_from_node(const gx_node *n, int *err);
gx_story *gx_story_clone(const gx_story *s);
int  gx_text_compare(const gx_u8 *a, gx_u32 na, const gx_u8 *b, gx_u32 nb);    /* numbers by value, else letters without case */
int  gx_story_sort_pars(gx_story *s, gx_u32 off, gx_u32 n, int descending);    /* the paragraphs the range touches */
int  gx_story_move_par(gx_story *s, gx_u32 off, int dir, gx_u32 *newoff);       /* one paragraph up or down */
long gx_story_find_back(const gx_story *s, gx_u32 before, const char *what, gx_u32 n, int flags);
/* text conversion */
int  gx_story_set_utf8(gx_story *s, const char *utf8, gx_u32 n);           /* replaces contents */
int  gx_story_to_utf8(const gx_story *s, gx_wbuf *w);                      /* markers: foreign -> its char, others skipped */
int  gx_foreign_payload(const char *utf8, gx_u32 n, gx_wbuf *w);           /* builds a marker record */

/* ---------- common document parts ---------- */
typedef struct { char name[64]; gx_u8 nsubs; char subs[4][64]; } gx_font;
typedef struct { gx_u8 id, kind, based, next; char name[64]; gx_props props; } gx_style;
enum { GS_PARA = 0, GS_CHAR = 1, GS_TABLE = 2, GS_CELL = 3 };

typedef struct {
  gx_u8 major, minor; gx_u16 fam; gx_u32 features, flags;
  gx_u16 palette[32]; gx_u8 npalette;
  gx_font *fonts; gx_u32 nfonts;
  gx_style *styles; gx_u32 nstyles;
  gx_story **stories; gx_u32 nstories, capstories;
  gx_node *extras;                    /* unknown ancillary + known-but-unmodeled chunks, order kept */
  gx_u32 next_oid;
} gx_common;

void gx_common_init(gx_common *c, gx_u16 fam);
void gx_common_free(gx_common *c);
int  gx_common_take(gx_common *c, const gx_node *n, int *consumed);   /* HEAD COLR FONT STYL STRY */
int  gx_common_emit(const gx_common *c, gx_u32 features, gx_node **list);  /* HEAD COLR FONT STYL (not STRY) */
int  gx_common_emit_stories(const gx_common *c, gx_node **list);
gx_u32 gx_common_new_oid(gx_common *c);
gx_story *gx_common_new_story(gx_common *c, gx_u8 role);
gx_story *gx_common_find_story(const gx_common *c, gx_u32 oid);
int  gx_common_add_font(gx_common *c, const char *name);               /* returns index or -1 */
int  gx_common_add_style(gx_common *c, gx_u8 kind, const char *name, gx_u8 based);   /* returns id or -1 */
gx_style *gx_common_style(const gx_common *c, gx_u8 id);
int  gx_common_remove_style(gx_common *c, gx_u8 id);
int  gx_common_add_color(gx_common *c, gx_u16 rgb444);                 /* returns index or -1 */
void gx_common_oid_floor(gx_common *c, gx_u32 oid);
int  gx_load_check_head(gx_common *c);                                  /* version/features guard */

/* ---------- undo history for the grid and deck: whole saved documents ---------- */
#define GX_HIST_MAX 16
#define GX_HIST_BYTES 65536UL            /* undo and redo together; the newest step is always kept */
typedef struct { gx_u8 *p; gx_u32 n, tag; } gx_snap;
typedef struct { gx_snap s[2][GX_HIST_MAX]; int n[2]; gx_u32 bytes; } gx_hist;   /* [0] undo, [1] redo; start zeroed */
void gx_hist_clear(gx_hist *h);
/* Call before a change, with the saved document; takes w. tag is the caller's (cursor place). */
void gx_hist_mark(gx_hist *h, gx_wbuf *w, gx_u32 tag);
/* The same for a record of what was done, not of what was there: two equal ones in a row are two steps, not one. */
void gx_hist_add(gx_hist *h, gx_wbuf *w, gx_u32 tag);
/* Undo (redo=0) or redo: give the current document (cur is taken) and get the one to load, to be gx_free'd.
 * Steps that would change nothing are skipped. Returns 0 if there is none. */
int  gx_hist_step(gx_hist *h, int redo, gx_wbuf *cur, gx_u32 curtag, gx_u8 **p, gx_u32 *n, gx_u32 *tag);

/* The newest step (NULL if none), for callers that keep steps which are not whole documents. */
const gx_snap *gx_hist_top(const gx_hist *h, int redo);
void gx_hist_drop_top(gx_hist *h, int redo);
void gx_hist_swap(gx_hist *h, int redo, gx_wbuf *inverse, gx_u32 tag);   /* the top step was applied: keep its inverse */

/* ---------- document properties: the "meta" chunk, kept in extras ---------- */
typedef struct { char title[64], author[64], subject[64], keywords[64], comments[128]; gx_u32 created, modified; } gx_meta;
void gx_meta_get(const gx_common *c, gx_meta *m);
int  gx_meta_put(gx_common *c, const gx_meta *m);

/* ---------- Word document ---------- */
typedef struct { gx_u32 story_oid; gx_u16 colspan, rowspan; gx_u8 flags; gx_props props; } gx_cell;
typedef struct {
  gx_u32 oid; gx_u8 style, flags;
  gx_u32 cols, rows;
  gx_u16 *colw;             /* cols */
  gx_u8 *rowflags; gx_u16 *rowh;   /* rows */
  gx_cell *cells;           /* rows*cols */
  gx_node *extras;
} gx_table;
typedef struct {
  int present; gx_u16 pagew, pageh, mt, mb, ml, mr, gap; gx_u8 columns, flags;
  gx_u32 header_oid, footer_oid;                 /* 0: same as the section before */
  gx_u32 first_header, first_footer, even_header, even_footer;
  gx_u16 head_top, foot_bottom;                  /* distance of header and footer from the page edge; 0 = 36 pt */
  gx_u8 num_format; gx_u16 num_start;            /* page numbers; start 0 = continue */
  gx_u8 border;                                  /* page border, GPB_* */
} gx_sect;
enum { GSF_FIRST_DIFFERENT = 1, GSF_ODD_EVEN = 2 };              /* gx_sect.flags */
enum { GN_ARABIC = 0, GN_LOWER = 1, GN_UPPER = 2, GN_ROMAN_LOWER = 3, GN_ROMAN_UPPER = 4 };
enum { GPB_NONE = 0, GPB_SINGLE = 1, GPB_DOUBLE = 2, GPB_THICK = 3, GPB_SHADOW = 4 };
enum { GH_MAIN = 0, GH_FIRST = 1, GH_EVEN = 2 };
enum { GFD_PAGE = 1, GFD_PAGES = 2, GFD_DATE = 3 };              /* GM_FIELD type byte; a date's second byte is its format */
/* Date and time fields show the time last given here (month 1..12, hour 0..23). */
#define GX_NDATEFMT 8
void gx_set_now(int year, int month, int day, int hour, int minute);
const char *gx_date_text(int fmt);
const char *gx_date_field(const gx_story *s, gx_u32 off);           /* NULL if the marker at off is not a date */
typedef struct {
  gx_common c;
  gx_story *body;
  gx_table **tables; gx_u32 ntables;
  gx_sect sect;
} gx_wdoc;

gx_wdoc *gx_wdoc_new(void);                       /* blank doc: body story, default styles, US Letter */
void gx_wdoc_free(gx_wdoc *d);
gx_table *gx_wdoc_find_table(const gx_wdoc *d, gx_u32 oid);
gx_table *gx_wdoc_insert_table(gx_wdoc *d, gx_u32 off, gx_u32 rows, gx_u32 cols);  /* own paragraph at off */
int  gx_wdoc_save(const gx_wdoc *d, gx_wbuf *w);
int  gx_wdoc_load(const void *data, gx_u32 len, gx_wdoc **out);
int  gx_wdoc_to_text(const gx_wdoc *d, gx_wbuf *w);   /* UTF-8, tables as tab-separated rows */
int  gx_wdoc_from_text(gx_wdoc *d, const char *utf8, gx_u32 n);
int  gx_wdoc_peek_family(const void *data, gx_u32 len, int *fam);

/* ---------- table editing, list numbers, counts ---------- */
int gx_table_insert_row(gx_wdoc *d, gx_table *t, gx_u32 at);     /* at = 0..rows */
int gx_table_delete_row(gx_table *t, gx_u32 r);                  /* the last row cannot go */
int gx_table_insert_col(gx_wdoc *d, gx_table *t, gx_u32 at);
int gx_table_delete_col(gx_table *t, gx_u32 c);
int gx_table_merge_right(gx_table *t, gx_u32 idx);               /* cell idx takes the cell to its right */
int gx_table_split(gx_table *t, gx_u32 idx);                     /* undo a horizontal merge */
gx_u32 gx_table_anchor(const gx_table *t, gx_u32 idx);           /* the cell that is shown at idx */
int gx_table_has_text(const gx_wdoc *d, const gx_table *t, gx_u32 row, gx_u32 col, int by_row);
gx_table *gx_wdoc_table_at(const gx_wdoc *d, gx_u32 off);        /* table whose block paragraph holds off */
/* table extras */
#define GX_ROW_HEADER 1u                  /* in gx_table.rowflags: repeats at the top of each page the table continues on */
enum { GX_EDGE_TOP = 1, GX_EDGE_LEFT = 2, GX_EDGE_BOTTOM = 4, GX_EDGE_RIGHT = 8 };   /* cell GP_BORDER; absent = all */
enum { GTS_HEAVY_HEAD = 1, GTS_NO_BORDERS = 2 };                                    /* style GP_TBL_FLAGS */
int  gx_table_sort_rows(gx_wdoc *d, gx_table *t, gx_u32 col, int descending);       /* header rows stay */
int  gx_table_delete_cell(gx_wdoc *d, gx_table *t, gx_u32 idx, int up);             /* the cells after it close up */
void gx_table_builtin_styles(gx_wdoc *d);                                           /* added once, by name */
int  gx_table_new_style(gx_wdoc *d, const char *name, int head, int band, int flags);  /* palette index, -1 none; id or -1 */
int  gx_table_set_style(gx_wdoc *d, const char *name, int head, int band, int flags);
int  gx_table_delete_style(gx_wdoc *d, const char *name);
int  gx_table_style_id(const gx_wdoc *d, const char *name);                          /* or -1 */
int  gx_table_cell_shade(const gx_wdoc *d, const gx_table *t, gx_u32 idx);           /* own shading, else the style's; 255 none */
int  gx_table_style_flags(const gx_wdoc *d, const gx_table *t);
/* "=SUM(ABOVE)", "=A1*B2" ... for the cell at idx, worked out by the Grids formula engine; 0 ok, out 32 bytes */
int  gx_table_formula(gx_wdoc *d, const gx_table *t, gx_u32 idx, const char *expr, char *out);
int  gx_table_set_formula(gx_wdoc *d, gx_table *t, gx_u32 idx, const char *expr);   /* write the result and keep the formula */
int  gx_table_recalc(gx_wdoc *d, gx_table *t);      /* cells changed; a cell typed over loses its formula */
gx_u32 gx_story_list_number(const gx_common *c, const gx_story *s, gx_u32 off);   /* 1.. for a numbered paragraph */
/* The number or bullet of the list paragraph at off; empty for other paragraphs. out: 40 bytes */
void gx_list_marker(const gx_common *c, const gx_story *s, gx_u32 off, char *out);
/* For the paragraphs [lo, hi) touches, as one undo step; both return how many changed.
 * set_list: kind 0 removes, else levels are kept. list_level: move list paragraphs dir levels, within 0..8. */
int  gx_story_set_list(const gx_common *c, gx_story *s, gx_u32 lo, gx_u32 hi, int kind);
int  gx_story_list_level(const gx_common *c, gx_story *s, gx_u32 lo, gx_u32 hi, int dir);
/* ---------- typed values (gsx_style.c) ---------- */
/* Next signed decimal in *p (spaces and commas skipped), times unit. 0 if there is none. */
int  gx_read_num(const char **p, long unit, long *out);
/* "1 3c 4.5d" (inches; l c r d) to GP_TABS bytes in rising order: the number of stops, or -1 if not understood. */
int  gx_tabs_parse(const char *s, gx_u8 *v, int max);
void gx_tabs_format(const gx_u8 *v, int n, char *out, int cap);
void gx_wdoc_counts(const gx_wdoc *d, gx_u32 *words, gx_u32 *chars, gx_u32 *pars);

/* ---------- named styles, templates (gsx_style.c) ---------- */
int  gx_style_find(const gx_wdoc *d, const char *name);                           /* id or -1 */
int  gx_style_heading3(gx_wdoc *d);                                               /* added once; id */
int  gx_style_builtin(const gx_wdoc *d, int id);                                  /* cannot be deleted */
int  gx_style_capture(gx_wdoc *d, const gx_story *s, gx_u32 off, gx_u8 kind, const char *name);  /* new style that looks like off; id or -1 */
int  gx_style_update(gx_wdoc *d, gx_story *s, gx_u32 off, int id);                /* style takes the look at off, direct formatting goes */
void gx_style_describe(const gx_wdoc *d, int id, char *out);                      /* "Times 12 bold center"; out: 80 bytes */
int  gx_style_modify(gx_wdoc *d, int id, const char *text);                       /* the same words; 0 ok */
int  gx_style_delete(gx_wdoc *d, int id);                                         /* users of it go back to Normal */
int  gx_story_clear_format(gx_story *s, gx_u32 off, gx_u32 n);                    /* runs and paragraphs back to Normal */
int  gx_story_promote(gx_wdoc *d, gx_story *s, gx_u32 off, int dir);              /* dir -1 promote, 1 demote: list level or heading */
gx_wdoc *gx_wdoc_blank_like(const gx_wdoc *src);                                  /* empty text; styles, fonts, colours, page of src */
enum { GTPL_LETTER = 0, GTPL_MEMO = 1, GTPL_REPORT = 2 };
gx_wdoc *gx_wdoc_template(int which);

/* ---------- layout ---------- */
extern gx_u16 gx_layout_zoom;          /* percent; scales line heights (the measure function scales widths) */
#define GX_TABLE_NOBORDER 0x80u        /* in gx_table.flags */
typedef gx_u16 (*gx_measure_fn)(void *ctx, gx_u8 font, gx_u16 size8, gx_u8 face, gx_u8 ch);  /* advance in eighth-points */
typedef struct { gx_u8 font, face, align; gx_u16 size8; gx_s16 indent_l, indent_r, indent_first; gx_u16 space_before, space_after, line_pct;
                 gx_u8 color, back, list, level;
                 gx_u8 caps; signed char spacing; const gx_u8 *tabs; gx_u16 tabn; } gx_eff;   /* tabs: GP_TABS, 3 bytes a stop (position u16, GT_* kind) */                 /* color, back: palette index, 255 = none set */
void gx_eff_par(const gx_common *c, const gx_story *s, gx_u32 off, gx_eff *e);   /* paragraph level (align, indents, spacing, and its dominant char attrs) */
void gx_eff_char(const gx_common *c, const gx_story *s, gx_u32 off, gx_eff *e);  /* char attrs at off, on top of paragraph */

typedef struct { gx_u32 start, len; gx_u32 par; gx_s16 x; gx_u16 width; gx_u16 height; gx_u32 y; gx_u32 page; gx_u8 justify, brk; gx_u32 table_oid; gx_u16 slack; gx_u16 row, rep; } gx_line;   /* brk: the line ends in a page (2) or column (1) break; a table has one line per row; rep: height of header rows repeated above it */
typedef struct { gx_line *lines; gx_u32 nlines, cap; gx_u32 npages; gx_u32 *pary, *parline, npar, nsect, rest, yend; } gx_layout;   /* pary/parline: per paragraph, y at its start and index of its first line; rest: how many at the end of the story are not laid out yet; yend: y after the last one that is */
void gx_layout_free(gx_layout *l);
/* Lay out a story into width (eighth-points). line.y is relative to the top of the line's page content area.
 * page_h = 0 means a single unbounded page. Tables (d may be NULL if none) are laid out as one block line per table.
 * line.justify is set for justified lines that are not the last line of their paragraph. */
enum { GTAB_LEFT = 0, GTAB_CENTER = 1, GTAB_RIGHT = 2, GTAB_DECIMAL = 3 };
/* Width of the tab at byte k of s, xnow eighth-points from the margin, at gx_layout_zoom. */
gx_u32 gx_line_tab_origin(const gx_common *c, const gx_story *s, const gx_line *ln);   /* margin to the start of ln's text */
gx_u16 gx_tab_advance(const gx_common *c, const gx_story *s, gx_u32 k, gx_u32 xnow, gx_measure_fn m, void *ctx);
/* What is measured and drawn for ch under small or all capitals. */
void gx_glyph_caps(gx_u8 caps, gx_u8 *ch, gx_u16 *size8);
int  gx_layout_story(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_u16 page_h, gx_measure_fn m, void *ctx, gx_layout *out);
/* Row heights for a table at its stored column widths (rows entries). */
int  gx_table_row_heights(const gx_common *c, const gx_wdoc *d, const gx_table *t, gx_measure_fn m, void *ctx, gx_u16 *rowh);
int  gx_layout_doc(const gx_wdoc *d, gx_measure_fn m, void *ctx, gx_layout *out);    /* uses SECT margins and page size */
/* Incremental relayout after one edit, in place. `l` is the layout of the story before the edit (single page, from
 * gx_layout_story with page_h = 0 or a previous update); the edit inserted (delta > 0) or deleted (delta < 0) |delta|
 * bytes at offset eoff of the new story s. Only the paragraphs the edit touched are laid out again; the lines before are
 * kept and the lines after are shifted. The result is identical to a full gx_layout_story of s. Falls back to a full
 * layout when it cannot tell. On an error l is unchanged.
 * paged (may be NULL) is gx_paginate of the old l. When the edit moved no line, it is brought up to date as well and
 * lines [*lo, *hi) are the ones that now read differently; otherwise it is left alone, *lo > *hi, and the caller
 * paginates again. */
int  gx_layout_update(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx,
                      gx_layout *l, gx_u32 eoff, long delta, gx_layout *paged, gx_u32 *lo, gx_u32 *hi);
/* The same after any change, such as an undo or a new font: eoff to eoff+added is what differs now, delta the change in
 * length. paged, lo and hi as above; with paged NULL the other two are not used. */
int  gx_layout_splice(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx,
                      gx_layout *l, gx_u32 eoff, gx_u32 added, long delta, gx_layout *paged, gx_u32 *lo, gx_u32 *hi);
/* A layout in parts. start makes a layout with no lines and every paragraph in rest. more lays out the next ones until
 * yend reaches `until`, or stop() (may be NULL; asked after each paragraph) returns nonzero, or rest is 0. The parts add
 * up to gx_layout_story's result. Row heights come from `was` (may be NULL), a layout made since any cell last changed.
 * update and splice work on a layout with a rest; they return an error, and change nothing, when the edit reaches into it. */
int  gx_layout_start(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_layout *out);
/* As start, with the first par paragraphs taken from `from`: a change further on in the text did not touch those. */
int  gx_layout_cut(const gx_common *c, const gx_wdoc *d, const gx_story *s, const gx_layout *from, gx_u32 par, gx_layout *out);
int  gx_layout_more(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx,
                    gx_layout *l, const gx_layout *was, gx_u32 until, int (*stop)(void));
/* Both take the heights of table rows from l: when the text or look of a cell changed, and nothing else, call this first.
 * 1: the row has a new height and the lines after it moved; 0: l is as it was; -1: the row is not in l, lay out again. */
int  gx_layout_row(const gx_common *c, const gx_wdoc *d, gx_measure_fn m, void *ctx, gx_layout *l, gx_u32 oid, gx_u32 row);
/* ---------- sections and pages ---------- */
/* Section 0 is d->sect; each later one is a GP_SECT property on the body paragraph that starts it (on a new page). */
gx_u32 gx_sect_count(const gx_wdoc *d);
gx_u32 gx_sect_of_par(const gx_wdoc *d, gx_u32 par);
int  gx_sect_get(const gx_wdoc *d, gx_u32 index, gx_sect *out);
int  gx_sect_put(gx_wdoc *d, gx_u32 index, const gx_sect *s);
int  gx_sect_break(gx_wdoc *d, gx_u32 off);                      /* end the paragraph at off and start a section there */
/* Page setup changes are not story edits: they keep their own undo, ordered against the body's edits. Start zeroed. */
#define GX_PAGE_UNDO 8
typedef struct { gx_u32 sect, mark; gx_sect s; } gx_pagestep;
typedef struct { gx_pagestep e[2][GX_PAGE_UNDO]; int n[2]; } gx_pageundo;     /* [0] undo, [1] redo */
int  gx_page_change(gx_wdoc *d, gx_pageundo *u, gx_u32 sect, const gx_sect *s);   /* gx_sect_put, remembered */
int  gx_page_undo(gx_wdoc *d, gx_pageundo *u, int redo);                          /* 1: a page setup step was taken */
gx_u16 gx_sect_colwidth(const gx_sect *s);                       /* text width of one column, eighth-points */
void gx_sect_encode(const gx_sect *s, gx_wbuf *w);
int  gx_sect_decode(const gx_u8 *p, gx_u32 n, gx_sect *s);
/* The header (footer = 0) or footer story in force for a section, following links to earlier sections; 0 if none. */
gx_u32 gx_sect_story(const gx_wdoc *d, gx_u32 index, int footer, int variant);
gx_story *gx_sect_make_story(gx_wdoc *d, gx_u32 index, int footer, int variant);    /* create it if absent */
int  gx_sect_drop_story(gx_wdoc *d, gx_u32 index, int footer, int variant);         /* unlink and empty it */
int  gx_sect_unlink(gx_wdoc *d, gx_u32 index, int footer, int variant);             /* copy the inherited story */
void gx_page_label(gx_u32 n, int format, char *out);             /* out: 16 bytes */

typedef struct { gx_u32 y, sect, number; gx_u16 w, h; gx_u8 first; } gx_page;   /* y, w, h in scaled eighth-points */
typedef struct { gx_page *p; gx_u32 n, cap; } gx_pages;
void gx_pages_free(gx_pages *pg);
int  gx_page_variant(const gx_sect *s, const gx_page *pg);       /* which header the page takes */
/* Flow a galley layout (gx_layout_story of the body with width 0 and page_h 0) into pages and columns. out has the
 * same lines with x and y in page coordinates, pages stacked gap apart. Sizes follow gx_layout_zoom. */
int  gx_paginate(const gx_wdoc *d, const gx_layout *galley, gx_u32 gap, gx_layout *out, gx_pages *pg);
gx_u32 gx_layout_story_height(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx);
#endif
