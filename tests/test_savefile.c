/* platform/gsxfile.h is plain C: check it on the host. A full disk is checked on the emulator. */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "t.h"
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
int main(void) { mkdir("build", 0755); mkdir("build/sf", 0755); RUN(test_save_replaces); RUN(test_failed_save_keeps_old); DONE(); }
