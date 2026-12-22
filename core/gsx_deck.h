/* GSX Deck family: slides with masters, layouts, six box kinds, notes, transitions (no animations). */
#ifndef GSX_DECK_H
#define GSX_DECK_H
#include "gsx_doc.h"

enum { GB_TEXT = 1, GB_IMAGE = 2, GB_RECT = 3, GB_ROUND = 4, GB_ELLIPSE = 5, GB_LINE = 6, GB_TABLE = 7 };
/* A table box is a story: each paragraph is a row, tabs separate its cells. */
#define GX_BOX_HAS_STORY(k) ((k) == GB_TEXT || (k) == GB_TABLE)
enum { GR_NONE = 0, GR_TITLE = 1, GR_BODY = 2, GR_SUBTITLE = 3, GR_FOOTER = 4, GR_NUMBER = 5, GR_IMAGE = 6 };
enum { GT_NONE = 0, GT_CUT, GT_FADE, GT_WIPE, GT_PUSH, GT_COVER, GT_UNCOVER, GT_SPLIT, GT_BLINDS, GT_MAXKIND = GT_BLINDS };
#define GX_NOCOLOR 255
#define GX_MAX_SLIDES 999
#define GX_MAX_BOXES 64

typedef struct {
  gx_u32 oid; gx_u8 kind, role, fill, line, linew;
  gx_s16 x, y; gx_u16 w, h;
  gx_u32 ref;                  /* story oid (text) or image oid (preserved IMAG) */
} gx_box;
typedef struct { gx_u8 role; gx_s16 x, y; gx_u16 w, h; gx_u32 style_oid; } gx_ph;
typedef struct { gx_u32 oid; gx_u8 bg; gx_box *boxes; gx_u32 nboxes; } gx_master;
typedef struct { gx_u32 oid, master_oid; gx_ph *ph; gx_u32 nph; } gx_layout_def;
typedef struct { gx_u8 kind, advance, dir; gx_u16 duration_ms, delay_ms; } gx_trans;
typedef struct {
  gx_u32 oid, layout_oid, notes_oid; gx_box *boxes; gx_u32 nboxes; gx_trans tran; gx_node *extras;
} gx_slide;
typedef struct {
  gx_common c; gx_u16 sw, sh;
  gx_master *masters; gx_u32 nmasters;
  gx_layout_def *layouts; gx_u32 nlayouts;
  gx_slide *slides; gx_u32 nslides;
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
#endif
