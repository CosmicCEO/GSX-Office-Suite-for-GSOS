/* platform/gsxfile.h is plain C: check it on the host. A full disk is checked on the emulator. */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "t.h"
#include "../core/gsx_base.h"
#include "../platform/gsxfile.h"

static int reads(const char *p, const char *want) {
  char b[64]; size_t n; FILE *f = fopen(p, "rb");
  if (!f) return 0;
  n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0;
  return !strcmp(b, want);
}
static void test_save_replaces(void) {
  remove("build/sf/DOC");
  CHECK(sf_write("build/sf/DOC", (const unsigned char *)"one", 3)); CHECK(reads("build/sf/DOC", "one"));
  CHECK(sf_write("build/sf/DOC", (const unsigned char *)"two!", 4)); CHECK(reads("build/sf/DOC", "two!"));
  CHECK(access("build/sf/GSX.SAVING", F_OK) != 0); CHECK(access("build/sf/GSX.PREVIOUS", F_OK) != 0);
}
static void test_failed_save_keeps_old(void) {
  chmod("build/sf", 0555);                              /* the new file cannot be created */
  CHECK(!sf_write("build/sf/DOC", (const unsigned char *)"three", 5));
  chmod("build/sf", 0755);
  CHECK(reads("build/sf/DOC", "two!"));
}
/* memory is short on the IIgs: nested groups are written into one buffer of exactly the final size */
static void test_serialize_one_buffer(void) {
  gx_node *g = gx_node_new("GRID", GX_F_GROUP), *s = gx_node_new("SHET", GX_F_GROUP), *c = gx_node_new("CELL", 0), *back = NULL;
  static unsigned char data[100]; gx_wbuf w;
  gx_node_set(c, data, sizeof data); gx_node_add_kid(s, c); gx_node_add_kid(g, s);
  gx_wb_init(&w);
  CHECK(!gx_serialize(g, &w)); CHECK(w.cap == w.len);
  CHECK(w.len == 8 + 8 + 8 + 8 + 100 + 8);
  CHECK(!gx_parse(w.p, w.len, &back) && back && back->kids && back->kids->kids && back->kids->kids->len == 100);
  gx_node_free_list(back); gx_node_free_list(g); gx_wb_free(&w);
}
int main(void) { mkdir("build", 0755); mkdir("build/sf", 0755); RUN(test_save_replaces); RUN(test_failed_save_keeps_old); RUN(test_serialize_one_buffer); DONE(); }
