/* Compile src/util/autowiz.c with its entry points renamed so test_db can
 * exercise the real autowiz flag decoder and wizlist reader directly against
 * the same player index records as db.c. */
#define main           autowiz_main
#define initialize     autowiz_initialize
#define read_file      autowiz_read_file
#define add_name       autowiz_add_name
#define sort_names     autowiz_sort_names
#define write_wizlist  autowiz_write_wizlist
#define CAP            autowiz_CAP
#define get_line       autowiz_get_line
#define asciiflag_conv autowiz_asciiflag_conv
#define level_params   autowiz_level_params
#define levels         autowiz_levels

#include "../src/util/autowiz.c"

#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
#include <direct.h>
#include <windows.h>
#define aw_mkdir(p) _mkdir(p)
#define aw_chdir(p) _chdir(p)
#define aw_rmdir(p) _rmdir(p)
#define aw_getcwd(b, s) _getcwd(b, s)
#else
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#define aw_mkdir(p) mkdir((p), 0700)
#define aw_chdir(p) chdir(p)
#define aw_rmdir(p) rmdir(p)
#define aw_getcwd(b, s) getcwd(b, s)
#endif

static void autowiz_free_levels(void)
{
  struct level_rec *lvl = autowiz_levels;

  while (lvl) {
    struct level_rec *next_lvl = lvl->next;
    struct name_rec *nm = lvl->names;

    while (nm) {
      struct name_rec *next_nm = nm->next;
      free(nm);
      nm = next_nm;
    }
    free(lvl);
    lvl = next_lvl;
  }
  autowiz_levels = NULL;
}

/* Run autowiz's real read_file() + write_wizlist() against an isolated
 * plrfiles/index directory and return the rendered wizlist in out. */
int autowiz_render_index(const char *index_contents, char *out, size_t out_size)
{
  char orig_cwd[4096], tmp_dir[4096];
  FILE *fp;
  size_t nread;
  int ok = 0;

  if (!out || out_size == 0)
    return 0;
  out[0] = '\0';

  if (!aw_getcwd(orig_cwd, sizeof(orig_cwd)))
    return 0;

#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
  {
    char root[MAX_PATH];

    if (!GetTempPathA(sizeof(root), root) ||
        !GetTempFileNameA(root, "awz", 0, tmp_dir))
      return 0;
    if (!DeleteFileA(tmp_dir) || aw_mkdir(tmp_dir) != 0)
      return 0;
  }
#else
  strcpy(tmp_dir, "/tmp/tbamud-db-autowiz-XXXXXX");
  if (!mkdtemp(tmp_dir))
    return 0;
#endif

  if (aw_chdir(tmp_dir) != 0) {
    aw_rmdir(tmp_dir);
    return 0;
  }
  if (aw_mkdir("plrfiles") != 0)
    goto cleanup_dir;

  fp = fopen("plrfiles/index", "w");
  if (!fp)
    goto cleanup_plrfiles;
  fputs(index_contents, fp);
  fclose(fp);

  autowiz_free_levels();
  autowiz_initialize();
  autowiz_read_file();
  autowiz_sort_names();

  fp = fopen("wizlist.out", "w+");
  if (fp) {
    autowiz_write_wizlist(fp, LVL_IMMORT, LVL_IMPL);
    rewind(fp);
    nread = fread(out, 1, out_size - 1, fp);
    out[nread] = '\0';
    fclose(fp);
    ok = 1;
  }

  autowiz_free_levels();
  remove("wizlist.out");
  remove("plrfiles/index");
cleanup_plrfiles:
  aw_rmdir("plrfiles");
cleanup_dir:
  if (aw_chdir(orig_cwd) != 0)
    ok = 0;
  aw_rmdir(tmp_dir);
  return ok;
}
