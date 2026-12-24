/* Safe save, shared by Write, Grids and Slides. The new file is written and checked beside the old one, which is
 * replaced only after that: a full disk or a failed write leaves the old file as it was. */

/* `path` with its last name replaced. GS/OS paths use ':' or '/'. */
static void sf_sibling(char *out, const char *path, const char *name) {
  size_t n = strlen(path);
  while (n && path[n - 1] != ':' && path[n - 1] != '/') n--;
  memcpy(out, path, n); strcpy(out + n, name);
}

#ifdef __ORCAC__
static void sf_failed(void) {
  AlertWindow(0, NULL, (Ref)"53/The file was not saved. The disk may be full or locked, or memory is low. The earlier copy is unchanged./^#0");
}
#endif

static int sf_write(const char *path, const unsigned char *p, size_t len) {
  static char tmp[160], old[160];
  FILE *f; int good;
  if (strlen(path) > 140) return 0;
  sf_sibling(tmp, path, "GSX.SAVING");
  sf_sibling(old, path, "GSX.PREVIOUS");
  f = fopen(tmp, "wb");
  if (!f) return 0;
  good = fwrite(p, 1, len, f) == len;
  if (fclose(f)) good = 0;
  if (good) {                              /* fclose does not report every failed write: check the length on disk */
    f = fopen(tmp, "rb");
    good = f != NULL && !fseek(f, 0L, SEEK_END) && ftell(f) == (long)len;
    if (f) fclose(f);
  }
  if (!good) { remove(tmp); return 0; }
  f = fopen(path, "rb");
  if (!f) return rename(tmp, path) == 0;          /* nothing to replace */
  fclose(f);
  remove(old);
  if (rename(path, old)) { remove(tmp); return 0; }
  if (rename(tmp, path)) { rename(old, path); remove(tmp); return 0; }
  remove(old);
  return 1;
}
