/* GSX core: spreadsheet model, formulas, number formats, CSV, GSX I/O. */
#ifndef GSX_GRID_H
#define GSX_GRID_H
#include "gsx_doc.h"

enum { GC_BLANK = 0, GC_NUM = 1, GC_STR = 2, GC_BOOL = 3, GC_ERR = 4, GC_FORMULA = 5 };
enum { GE_DIV0 = 0, GE_NA = 1, GE_NAME = 2, GE_NULL = 3, GE_NUM = 4, GE_REF = 5, GE_VALUE = 6 };
#define GX_MAX_ROWS 65535u
#define GX_MAX_COLS 255u

typedef struct {
  gx_u32 row; gx_u16 col; gx_u8 type; gx_u32 xf;
  double num; gx_u32 str;                 /* number / bool in num; str = shared-string index */
  gx_u8 err;
  gx_u8 *tok; gx_u32 ntok;                /* formula tokens (type == GC_FORMULA) */
  gx_u8 ctype; double cnum; gx_u32 cstr; gx_u8 cerr;   /* cached result: GC_NUM/STR/BOOL/ERR/BLANK */
  gx_u8 vis;                              /* transient: recalculation state; GX_CHANGED after a recalculation */
} gx_gcell;

typedef struct { gx_u32 r1; gx_u16 c1; gx_u32 r2; gx_u16 c2; } gx_merge;
#define GX_NAME_LEN 32
enum { GX_TB_HEADER = 1, GX_TB_TOTAL = 2, GX_TB_BANDR = 4, GX_TB_FIRST = 8, GX_TB_LAST = 16, GX_TB_BANDC = 32 };
typedef struct { char name[GX_NAME_LEN]; gx_u32 r1, r2; gx_u16 c1, c2; gx_u8 flags, style; } gx_tbl;   /* r1 is the heading row; with a total row it is r2 */
typedef struct { gx_u32 r1, r2; gx_u16 c1, c2; char rule[80]; } gx_dval;   /* rule: "whole 1..10 ? prompt ! message" */
typedef struct { char name[GX_NAME_LEN]; gx_u8 sheet; gx_u32 r1, r2; gx_u16 c1, c2; } gx_name;   /* workbook scope */
/* A highlight rule (conditional formatting) or one column filter condition: what a cell must show, over a block. */
enum { GX_OP_GT = 0, GX_OP_LT = 1, GX_OP_BETWEEN = 2, GX_OP_EQ = 3, GX_OP_CONTAINS = 4, GX_OP_NOT = 5 /* filters: hide this shown text */ };
#define GX_RULE_TEXT 32
#define GX_MAX_RULES 512
/* Highlight rules: fg, bg are palette indexes, 0 = unchanged. Filter conditions: fg = the list has no heading row, bg = GX_FILT_OR
 * when it is an alternative to the condition before it on the same column. */
typedef struct { gx_u32 r1, r2; gx_u16 c1, c2; gx_u8 op, fg, bg; char a[GX_RULE_TEXT], b[GX_RULE_TEXT]; } gx_crule;
#define GX_FILT_OR 1
typedef struct { gx_crule *v; gx_u32 n; } gx_rules;
#define GX_NCATS 7       /* function library: Financial, Logical, Text, Date & Time, Lookup, Math & Trig, More */
typedef struct {
  gx_u32 oid; char name[64];
  gx_gcell *cells; gx_u32 ncells, cap;    /* sorted by (row, col) */
  gx_u16 colw[GX_MAX_COLS]; gx_u16 defcolw;   /* 0 = unset: use defcolw */
  gx_u16 *rowh; gx_u32 nrowh; gx_u16 defrowh;
  gx_merge *merges; gx_u32 nmerges;
  gx_u32 frozen_rows, frozen_cols;
  gx_tbl *tables; gx_u32 ntables;
  gx_dval *dvals; gx_u32 ndvals;
  gx_rules cond;                          /* conditional formatting: a later rule wins */
  gx_rules filt;                          /* column filters: r1..r2 is the list, c1 == c2 the column, fg 1 = no heading row */
  char header[64], footer[64];            /* "left|center|right"; printed from 1.0 */
  gx_node *extras;
} gx_sheet;

typedef struct { gx_u8 font; gx_u16 size8; gx_u8 face, fg, bg, halign, valign; gx_u32 numfmt; gx_u8 borders; } gx_xf;

typedef struct {
  gx_common c;
  char **sst; gx_u32 nsst, capsst;       /* shared strings, UTF-8 */
  char **fmts; gx_u32 nfmts;             /* number format codes; index 0 = "General" */
  gx_xf *xfs; gx_u32 nxfs;               /* index 0 = default */
  gx_sheet **sheets; gx_u32 nsheets;
  gx_name *names; gx_u32 nnames;
  gx_u8 calc_ok;                          /* values are current and only dependents need recalculating after an edit */
} gx_grid;
/* A file saved with calc_ok set carries this number, and loading it sets calc_ok again: no recalculation is needed.
 * Raise it whenever a function or operator gives another result than before, so that older files are calculated once more. */
#define GX_CALC_ID 1
#define GX_CHANGED(c) ((c)->vis == 4)    /* the last recalculation changed this formula's value */
typedef struct { gx_u32 sheet, r1, r2; gx_u16 c1, c2; } gx_area;

gx_grid *gx_grid_new(void);                    /* one empty sheet "Sheet1" */
void gx_grid_free(gx_grid *g);
void gx_sheet_free(gx_sheet *sh);
gx_sheet *gx_grid_add_sheet(gx_grid *g, const char *name);
gx_u32 gx_grid_sst_add(gx_grid *g, const char *s);        /* interned; returns index */
int  gx_grid_fmt_add(gx_grid *g, const char *code);       /* interned; returns index */
int  gx_grid_xf_add(gx_grid *g, const gx_xf *xf);         /* interned; returns index */
const char *gx_grid_str(const gx_grid *g, gx_u32 idx);

gx_gcell *gx_sheet_cell(const gx_sheet *sh, gx_u32 row, gx_u16 col);                 /* NULL if absent */
gx_gcell *gx_sheet_touch(gx_sheet *sh, gx_u32 row, gx_u16 col);                      /* create blank if absent */
int  gx_sheet_clear(gx_sheet *sh, gx_u32 row, gx_u16 col);
int  gx_grid_set_number(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, double v);
int  gx_grid_set_string(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, const char *utf8);
int  gx_grid_set_bool(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, int v);
int  gx_grid_set_formula(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, const char *text, int *errpos);  /* text without leading '=' */
int  gx_grid_set_input(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, const char *text);   /* typed input: number, =formula, TRUE/FALSE, else text */
int  gx_grid_reads_as_number(const char *text);                                      /* would typing it store a number? */
void gx_grid_edit_number(const gx_grid *g, const gx_gcell *c, char *out, size_t cap);   /* entry-line text of a number cell */
int  gx_grid_recalc(gx_grid *g);
/* The only change since the last recalculation is inside a (typed values or formulas): recalculate what depends on it. */
int  gx_grid_recalc_area(gx_grid *g, const gx_area *a);
/* Only the looks of a changed. last: gx_sheet_last before that. Values do not depend on looks, but some functions stop at the
 * last used row, and a blank cell that only has a format counts as used. */
int  gx_grid_recalc_look(gx_grid *g, const gx_area *a, gx_u32 last);
gx_u32 gx_sheet_last(const gx_sheet *sh);                                            /* the last row with a cell; 0 if none */
/* Undo of a change inside a block of cells without saving the document. whole: also what the sheet holds besides cells (sizes,
 * merges, rules, tables, frozen rows); else only the block's column widths.
 * swap: put a record back, writing what was there to inverse. done: where values changed, to recalculate; r1 > r2 if nowhere. */
int  gx_cells_snap(const gx_grid *g, const gx_area *a, int whole, gx_wbuf *w);
int  gx_cells_swap(gx_grid *g, const gx_u8 *rec, gx_u32 n, gx_wbuf *inverse, gx_area *done);
gx_u32 gx_cells_head(const gx_u8 *rec, gx_u32 n, gx_area *a);  /* a: its block. Two records that are equal up to the result differ only in cells */
#define GX_IS_CELLS(p) ((p)[0] == 'c')     /* a cell record, not a saved document */
/* Inserting (n > 0) or deleting (n < 0) rows or columns from `at` on; band: only the cells of columns (rows) lo..hi move. */
typedef struct { gx_u32 sheet, at, lo, hi; long n; int columns, band; } gx_shift;
/* Undo record for op, taken before it: the opposite edit and what that would not bring back. */
int  gx_shift_snap(const gx_grid *g, const gx_shift *op, gx_wbuf *w);
/* Apply such a record, or change nothing; inverse gets the record that takes it back, op what was done: recalculate that. */
int  gx_shift_swap(gx_grid *g, const gx_u8 *rec, gx_u32 n, gx_wbuf *inverse, gx_shift *op);
int  gx_shift_recalc(gx_grid *g, const gx_shift *op);
#define GX_IS_SHIFT(p) ((p)[0] == 's')
int  gx_grid_formula_text(const gx_grid *g, const gx_gcell *c, gx_wbuf *w);          /* unparse (no '=') */
int  gx_grid_display(const gx_grid *g, const gx_sheet *sh, const gx_gcell *c, gx_wbuf *w);  /* formatted text of the value */
int  gx_grid_cell_ref(gx_wbuf *w, gx_u32 row, gx_u16 col);                           /* "A1" */
int  gx_grid_parse_ref(const char *s, gx_u32 *row, gx_u16 *col);                     /* "A1" -> 0-based; 0 ok */
int  gx_grid_sort(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, gx_u16 keycol, int descending);
/* editing (gsx_edit.c) */
enum { GX_XF_FACE = 0, GX_XF_HALIGN = 1, GX_XF_NUMFMT = 2, GX_XF_FONT = 3, GX_XF_SIZE = 4, GX_XF_WRAP = 5,
       GX_XF_INDENT = 6 /* value 1: one level in, 0: one out */, GX_XF_FG = 7, GX_XF_BG = 8, GX_XF_BORDERS = 9,
       GX_XF_VALIGN = 10 /* GX_VA_* */, GX_XF_EDGE = 11 /* add GX_BD_* edges to what is there */ };   /* fg, bg: palette index, 0 = the default */
#define GX_INDENT_SHIFT 4
#define GX_INDENT_MASK  0x70u                 /* in gx_xf.valign: indent level 0..7 */
#define GX_VALIGN_MASK 0x0Fu                  /* in gx_xf.valign */
enum { GX_VA_DEFAULT = 0, GX_VA_TOP = 1, GX_VA_MIDDLE = 2, GX_VA_BOTTOM = 3 };
enum { GX_BD_ALL = 1, GX_BD_HEAVY_BOTTOM = 2, GX_BD_TOP = 4, GX_BD_LEFT = 8, GX_BD_BOTTOM = 16, GX_BD_RIGHT = 32 };   /* gx_xf.borders */
#define GX_NOCOLOR 0u                         /* so palette entry 0 of a sheet file is always black */
#define GX_WRAP   0x80u                       /* in gx_xf.valign */
#define GX_HIDDEN 0x8000u                     /* in a column width or row height; the size is kept for unhiding */
#define GX_FILTERED 0x4000u                   /* with GX_HIDDEN in a row height: a filter hid it */
int  gx_grid_delete_sheet(gx_grid *g, gx_u32 index);                    /* references to it become #REF! */
int  gx_grid_move_sheet(gx_grid *g, gx_u32 from, gx_u32 to);
int  gx_grid_rename_sheet(gx_grid *g, gx_u32 index, const char *name);   /* unique, 1..31 characters */   /* FACE toggles the given bits of the first cell */
int  gx_grid_shift(gx_grid *g, gx_sheet *sh, int columns, gx_u32 at, long n);   /* insert (n > 0) or delete (n < 0) rows or columns */
void gx_grid_move_refs(gx_grid *g, gx_gcell *c, long drow, long dcol);          /* relative references of one formula */
int  gx_grid_copy_cell(gx_grid *g, gx_sheet *sh, gx_u32 sr, gx_u16 sc, gx_u32 dr, gx_u16 dc);
int  gx_grid_restyle(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int what, gx_u32 value);
void gx_numfmt_decimals(const char *code, int delta, char *out, size_t cap);    /* one decimal more (1) or fewer (-1) */
long gx_grid_replace(gx_grid *g, gx_sheet *sh, const char *what, const char *with);   /* in typed text and formulas; cells changed */
int  gx_grid_replace_at(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, const char *what, const char *with);   /* one cell; 1 if changed */
int  gx_grid_copy_sheet(gx_grid *g, gx_u32 index);                      /* the copy follows the original */
gx_merge *gx_sheet_merge_at(const gx_sheet *sh, gx_u32 row, gx_u16 col);        /* NULL if the cell is not merged */
int  gx_grid_unmerge(gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2);   /* every merge touching the block; count */
/* Insert or delete a block of cells, shifting the cells below (down) or to the right of it. References follow. */
int  gx_grid_shift_cells(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int down, int insert);
/* Continue each column (down) or row of the block as a number series: the step is the second value less the first, or 1. */
int  gx_grid_fill_series(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int down);
int  gx_grid_set_merge(gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2);

int  gx_grid_test(const gx_grid *g, const gx_sheet *sh, gx_u32 row, gx_u16 col, int op, const char *a, const char *b);   /* a blank cell passes nothing but GX_OP_NOT */
int  gx_rules_add(gx_rules *list, const gx_crule *rule);                 /* GX_E_LIMIT when full */
/* Takes the block out of every rule; what a rule covers outside it stays. Rules touched, or -1: no room for the pieces (unchanged). */
int  gx_rules_remove(gx_rules *list, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2);
int  gx_grid_rule_number(const char *text, double *out);                 /* the number a rule's text means; 0: it is text */
void gx_grid_cond_look(const gx_grid *g, const gx_sheet *sh, gx_u32 row, gx_u16 col, int *fg, int *bg);   /* sets what the matching rules ask for */
int  gx_grid_apply_filters(gx_grid *g, gx_sheet *sh);                    /* hides and shows the rows of the filtered list; then recalculate those rows (SUBTOTAL) */
int  gx_grid_clear_filters(gx_sheet *sh);                                /* shows filtered rows and forgets the filters */
/* Format painter: repeats the srows x scols block of formats over the target. */
int  gx_grid_paint(gx_grid *g, gx_sheet *sh, const gx_u32 *xf, gx_u32 srows, gx_u32 scols, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2);
/* What the painter picked up: formats, and the merged blocks and highlight rules relative to the block's corner. */
typedef struct { gx_u32 rows, cols, nmerges; gx_u32 *xf; gx_merge *merges; gx_rules cond; } gx_brush;
int  gx_grid_brush_take(const gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, gx_brush *b);   /* b starts zeroed or freed */
/* Puts it over the block, repeating as needed: formats, merges and highlight rules replace what was there. Values stay. */
int  gx_grid_brush_paint(gx_grid *g, gx_sheet *sh, const gx_brush *b, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2);
void gx_brush_free(gx_brush *b);
const char *gx_func_category(int c);                     /* comma-separated function names */
int  gx_func_known(const char *name);
int  gx_func_count(void);
int  gx_name_valid(const char *s);                       /* a name that cannot be read as a cell or TRUE/FALSE */
gx_name *gx_grid_name(const gx_grid *g, const char *name);              /* case-blind; NULL if not defined */
int  gx_grid_define_name(gx_grid *g, const char *name, gx_u32 sheet, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2);   /* replaces */
void gx_grid_delete_name(gx_grid *g, gx_u32 index);
gx_tbl *gx_grid_table_named(const gx_grid *g, const char *name, gx_u32 *sheet);
gx_tbl *gx_sheet_table_at(const gx_sheet *sh, gx_u32 row, gx_u16 col);
/* gsx_edit.c: tables, data tools, validation, document properties */
int  gx_grid_rename_name(gx_grid *g, const char *from, const char *to);   /* a defined name or table; formulas follow */
gx_tbl *gx_grid_add_table(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int has_header);   /* NULL: overlaps a table or merge */
void gx_sheet_remove_table(gx_sheet *sh, gx_tbl *t);
void gx_grid_table_header(gx_grid *g, gx_sheet *sh, gx_tbl *t, int on);   /* off: the first row is data */
#define GX_TB_DATA(t) ((t)->r1 + (((t)->flags & GX_TB_HEADER) ? 1u : 0u))
int  gx_grid_table_total(gx_grid *g, gx_sheet *sh, gx_tbl *t, int on);
int  gx_grid_table_resize(gx_grid *g, gx_sheet *sh, gx_tbl *t, gx_u32 r2, gx_u16 c1, gx_u16 c2);
/* key[column - c1] != 0 is compared; returns rows removed, -1 on error */
long gx_grid_remove_dups(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, const gx_u8 *key);
/* keep[i] is set for data row r1 + 1 + i of a list whose first row holds headings (nohead: row r1 + i, row r1 is data too). crit: heading row plus condition rows, or NULL. */
int  gx_grid_filter(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, const gx_merge *crit, int unique, int nohead, gx_u8 *keep);
/* Splits the text of one column into the columns from it on: at any character of delims, or at nw widths. Returns the
 * widest row (0: nothing to split, -1: error); dry: change nothing. */
int  gx_grid_split(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u32 r2, gx_u16 col, const char *delims, const int *widths, int nw, int dry);
gx_dval *gx_sheet_dval_at(const gx_sheet *sh, gx_u32 row, gx_u16 col);
int  gx_grid_set_dval(gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, const char *rule);   /* "" or "any" removes; GX_E_FORMAT: bad rule */
int  gx_grid_dval_ok(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col);                  /* does the cell's value pass its rule */
void gx_grid_get_meta(const gx_grid *g, char *title, char *author);                      /* 64 bytes each */
int  gx_grid_set_meta(gx_grid *g, const char *title, const char *author);
int  gx_numfmt(const char *code, double v, gx_wbuf *w);                              /* formatted number, UTF-8 */

int  gx_grid_import_csv(gx_grid *g, gx_sheet *sh, const char *text, gx_u32 n, char delim);
int  gx_grid_export_csv(const gx_grid *g, const gx_sheet *sh, gx_wbuf *w, char delim, int values);

int  gx_grid_save(const gx_grid *g, gx_wbuf *w);
int  gx_grid_load(const void *data, gx_u32 len, gx_grid **out);
#endif
