/* Exercise clean_pfiles(), remove_player(), build_player_index(), and
 * save_player_index() failure preservation against an isolated player-file
 * directory tree. */
#include "conf.h"
#include "sysdep.h"
#include "unity.h"
#include "structs.h"
#include "utils.h"
#include "db.h"
#include "handler.h"
#include "pfdefaults.h"
#include "dg_scripts.h"
#include "comm.h"
#include "interpreter.h"
#include "genolc.h"
#include "config.h"
#include "quest.h"
#include "spells.h"

#include <stdarg.h>

#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
#include <direct.h>
#include <io.h>
#include <windows.h>
#define test_mkdir(path) _mkdir(path)
#define test_chdir(path) _chdir(path)
#define test_rmdir(path) _rmdir(path)
#define test_getcwd(buf, size) _getcwd(buf, size)
#define test_access(path) _access((path), 0)
#else
#include <sys/stat.h>
#include <unistd.h>
#define test_mkdir(path) mkdir((path), 0700)
#define test_chdir(path) chdir(path)
#define test_rmdir(path) rmdir(path)
#define test_getcwd(buf, size) getcwd((buf), (size))
#define test_access(path) access((path), F_OK)
#endif

static int open_streams = 0;
static int fail_fprintf_at = 0;
static int fprintf_calls = 0;
static int fail_fputs = FALSE;
static int fail_fflush = FALSE;
static int fail_fclose = FALSE;
static int fail_install = FALSE;
static int install_calls = 0;

static FILE *test_fopen(const char *path, const char *mode)
{
  FILE *fp = fopen(path, mode);
  if (fp)
    open_streams++;
  return fp;
}

static int test_fprintf(FILE *stream, const char *fmt, ...)
{
  va_list ap;
  int rc;

  fprintf_calls++;
  if (fail_fprintf_at > 0 && fprintf_calls == fail_fprintf_at) {
    errno = ENOSPC;
    return -1;
  }

  va_start(ap, fmt);
  rc = vfprintf(stream, fmt, ap);
  va_end(ap);
  return rc;
}

static int test_fputs(const char *s, FILE *stream)
{
  if (fail_fputs) {
    errno = ENOSPC;
    return EOF;
  }
  return fputs(s, stream);
}

static int test_fflush(FILE *stream)
{
  if (fail_fflush) {
    errno = ENOSPC;
    return EOF;
  }
  return fflush(stream);
}

static int test_fclose(FILE *stream)
{
  int rc = fclose(stream);
  open_streams--;
  if (fail_fclose) {
    errno = EIO;
    return EOF;
  }
  return rc;
}

static int test_install_file(const char *scratch, const char *dest)
{
  install_calls++;
  if (fail_install) {
    errno = EACCES;
    return FALSE;
  }
  return genolc_install_file(scratch, dest);
}

/* Inject deterministic write/flush/close/install failures and track stream
 * leaks in players.c while delegating normal installs to genolc_install_file(). */
#define fopen test_fopen
#define fprintf test_fprintf
#define fputs test_fputs
#define fflush test_fflush
#define fclose test_fclose
#define genolc_install_file test_install_file
#include "players.c"
#undef genolc_install_file
#undef fclose
#undef fflush
#undef fputs
#undef fprintf
#undef fopen

#define PLAYER_INDEX_PATH LIB_PLRFILES INDEX_FILE
#define PLAYER_INDEX_TMP  PLAYER_INDEX_PATH ".tmp"
#define TEST_LOG_FILE     "players_test.log"
#define ARRAY_LEN(a)      (sizeof(a) / sizeof((a)[0]))

int top_of_p_table = -1;
int top_of_p_file = -1;
long top_idnum = 0;

/* Stock autowipe thresholds matching src/config.c. */
struct pclean_criteria_data pclean_criteria[] = {
  { 0, 0 },
  { 1, 4 },
  { 4, 7 },
  { 10, 30 },
  { LVL_IMMORT - 1, 60 },
  { LVL_IMPL, 90 },
  { -1, 0 }
};

/* Local flag decoder for test index fixtures (db.c collides with test_stubs.c). */
bitvector_t asciiflag_conv(char *flag)
{
  bitvector_t flags = 0;
  int is_num = TRUE;
  char *p;

  for (p = flag; *p; p++) {
    if (islower((unsigned char)*p))
      flags |= 1U << (*p - 'a');
    else if (isupper((unsigned char)*p))
      flags |= 1U << (26 + (*p - 'A'));
    if (!isdigit((unsigned char)*p) && (*p != '-' || p != flag))
      is_num = FALSE;
  }
  return is_num ? (bitvector_t)atol(flag) : flags;
}

/* Callbacks referenced by genolc.c's save_types[] table (retained under ASan). */
int save_mobiles(zone_rnum rznum) { (void)rznum; return FALSE; }
int save_objects(zone_rnum vznum) { (void)vznum; return FALSE; }
int save_shops(zone_rnum zone_num) { (void)zone_num; return FALSE; }
int save_rooms(zone_rnum rnum) { (void)rnum; return FALSE; }
int save_zone(zone_rnum zone_num) { (void)zone_num; return FALSE; }
int save_config(IDXTYPE nowhere) { (void)nowhere; return FALSE; }
int save_quests(zone_rnum zone_num) { (void)zone_num; return FALSE; }
int save_triggers(zone_rnum zrnum) { (void)zrnum; return FALSE; }

struct index_spec {
  long id;
  const char *name;
  int level;
  bitvector_t flags;
  time_t last;
};

static const char *const test_names[] = {
  "adam", "alice", "beth", "bob", "cara", "dave", "edna", "erin"
};

static void reset_fault_injection(void)
{
  open_streams = 0;
  fail_fprintf_at = 0;
  fprintf_calls = 0;
  fail_fputs = FALSE;
  fail_fflush = FALSE;
  fail_fclose = FALSE;
  fail_install = FALSE;
  install_calls = 0;
}

static void reset_log_capture(void)
{
  if (logfile && logfile != stderr)
    fclose(logfile);
  logfile = fopen(TEST_LOG_FILE, "w+b");
  TEST_ASSERT_NOT_NULL(logfile);
}

static void read_log_capture(char *buf, size_t cap)
{
  size_t len;

  TEST_ASSERT_NOT_NULL(logfile);
  fflush(logfile);
  rewind(logfile);
  len = fread(buf, 1, cap - 1, logfile);
  buf[len] = '\0';
}

static size_t read_entire_file(const char *path, char *buf, size_t cap)
{
  FILE *fp = fopen(path, "rb");
  size_t len;

  TEST_ASSERT_NOT_NULL(fp);
  len = fread(buf, 1, cap - 1, fp);
  TEST_ASSERT_EQUAL_INT(0, ferror(fp));
  TEST_ASSERT_NOT_EQUAL(0, feof(fp));
  fclose(fp);
  buf[len] = '\0';
  return len;
}

static void create_files(const char *name, int all_modes)
{
  char filename[MAX_STRING_LENGTH];
  int mode, start = all_modes ? 0 : PLR_FILE;

  for (mode = start; mode < MAX_FILES; mode++) {
    FILE *fp;
    TEST_ASSERT_TRUE(get_filename(filename, sizeof(filename), mode, name));
    fp = fopen(filename, "w");
    TEST_ASSERT_NOT_NULL(fp);
    TEST_ASSERT_TRUE(fputs("stub\n", fp) >= 0);
    TEST_ASSERT_EQUAL_INT(0, fclose(fp));
  }
}

static void assert_files(const char *name, int all_modes, int expected)
{
  char filename[MAX_STRING_LENGTH];
  int mode, start = all_modes ? 0 : PLR_FILE;

  for (mode = start; mode < MAX_FILES; mode++) {
    TEST_ASSERT_TRUE(get_filename(filename, sizeof(filename), mode, name));
    TEST_ASSERT_EQUAL_INT(expected, test_access(filename) == 0);
  }
}

static void load_specs(const struct index_spec *specs, size_t count, int all_modes)
{
  FILE *fp = fopen(PLAYER_INDEX_PATH, "w");
  char bits[64];
  size_t i;

  TEST_ASSERT_NOT_NULL(fp);
  for (i = 0; i < count; i++) {
    sprintascii(bits, specs[i].flags);
    TEST_ASSERT_TRUE(fprintf(fp, "%ld %s %d %s %ld\n",
                             specs[i].id, specs[i].name, specs[i].level,
                             *bits ? bits : "0", (long)specs[i].last) > 0);
    create_files(specs[i].name, all_modes);
  }
  TEST_ASSERT_TRUE(fputs("~\n", fp) >= 0);
  TEST_ASSERT_EQUAL_INT(0, fclose(fp));

  build_player_index();
  TEST_ASSERT_EQUAL_INT((int)count - 1, top_of_p_table);
}

static void assert_table_matches(const char *const *names, const long *ids, size_t count)
{
  size_t i;

  TEST_ASSERT_EQUAL_INT((int)count - 1, top_of_p_table);
  TEST_ASSERT_NOT_NULL(player_table);
  for (i = 0; i < count; i++) {
    TEST_ASSERT_EQUAL_STRING(names[i], player_table[i].name);
    TEST_ASSERT_EQUAL_INT((int)ids[i], (int)player_table[i].id);
  }
}

static void append_player_entry(const struct index_spec *spec)
{
  char name_buf[64];
  int pos;

  strlcpy(name_buf, spec->name, sizeof(name_buf));
  pos = create_entry(name_buf);
  player_table[pos].id = spec->id;
  player_table[pos].level = spec->level;
  player_table[pos].flags = spec->flags;
  player_table[pos].last = spec->last;
}

void setUp(void)
{
  reset_fault_injection();
  free_player_index();
  top_of_p_table = -1;
  top_of_p_file = -1;
  top_idnum = 0;
  remove(PLAYER_INDEX_PATH);
  remove(PLAYER_INDEX_TMP);
  test_rmdir(PLAYER_INDEX_TMP);
  logfile = stderr;
}

void tearDown(void)
{
  char filename[MAX_STRING_LENGTH];
  size_t i;
  int mode;

  reset_fault_injection();
  if (logfile && logfile != stderr) {
    fclose(logfile);
    logfile = stderr;
  }
  remove(TEST_LOG_FILE);
  free_player_index();
  top_of_p_table = -1;
  top_of_p_file = -1;
  top_idnum = 0;
  remove(PLAYER_INDEX_PATH);
  remove(PLAYER_INDEX_TMP);
  test_rmdir(PLAYER_INDEX_TMP);
  for (i = 0; i < ARRAY_LEN(test_names); i++)
    for (mode = 0; mode < MAX_FILES; mode++)
      if (get_filename(filename, sizeof(filename), mode, test_names[i]))
        remove(filename);
}

static void test_clean_pfiles_removes_consecutive_expired_and_deleted_players(void)
{
  time_t now = time(0);
  const struct index_spec specs[] = {
    { 1, "alice", 1,  0,              now - 10 * SECS_PER_REAL_DAY },
    { 2, "bob",   1,  0,              now - 10 * SECS_PER_REAL_DAY },
    { 3, "cara",  10, PINDEX_DELETED, now },
    { 4, "dave",  4,  0,              now - 10 * SECS_PER_REAL_DAY },
    { 5, "erin",  10, 0,              now - 1 * SECS_PER_REAL_DAY }
  };
  const char *const kept_names[] = { "erin" };
  const long kept_ids[] = { 5 };
  size_t i;

  load_specs(specs, ARRAY_LEN(specs), TRUE);
  clean_pfiles();

  assert_table_matches(kept_names, kept_ids, ARRAY_LEN(kept_names));
  for (i = 0; i < 4; i++)
    assert_files(specs[i].name, TRUE, FALSE);
  assert_files("erin", TRUE, TRUE);

  free_player_index();
  top_of_p_table = -1;
  build_player_index();
  assert_table_matches(kept_names, kept_ids, ARRAY_LEN(kept_names));
}

static void test_clean_pfiles_preserves_nodelete_active_and_order(void)
{
  time_t now = time(0);
  const struct index_spec specs[] = {
    { 1, "adam",  5,        0,                                now - 2 * SECS_PER_REAL_DAY },
    { 2, "alice", 1,        0,                                now - 10 * SECS_PER_REAL_DAY },
    { 3, "beth",  1,        PINDEX_NODELETE | PINDEX_DELETED, now - 100 * SECS_PER_REAL_DAY },
    { 4, "bob",   20,       PINDEX_DELETED,                   now },
    { 5, "cara",  0,        0,                                now - 10 },
    { 6, "dave",  10,       0,                                now - 5 * SECS_PER_REAL_DAY },
    { 7, "erin",  LVL_IMPL, 0,                                now - 100 * SECS_PER_REAL_DAY },
    { 8, "edna",  1,        0,                                now - 1 * SECS_PER_REAL_DAY }
  };
  const char *const kept_names[] = { "adam", "beth", "dave", "edna" };
  const long kept_ids[] = { 1, 3, 6, 8 };
  const char *const removed[] = { "alice", "bob", "cara", "erin" };
  size_t i;

  load_specs(specs, ARRAY_LEN(specs), FALSE);
  clean_pfiles();

  assert_table_matches(kept_names, kept_ids, ARRAY_LEN(kept_names));
  for (i = 0; i < ARRAY_LEN(kept_names); i++)
    assert_files(kept_names[i], FALSE, TRUE);
  for (i = 0; i < ARRAY_LEN(removed); i++)
    assert_files(removed[i], FALSE, FALSE);

  free_player_index();
  top_of_p_table = -1;
  build_player_index();
  assert_table_matches(kept_names, kept_ids, ARRAY_LEN(kept_names));
}

static void test_clean_pfiles_empties_table_when_all_removed(void)
{
  time_t now = time(0);
  const struct index_spec specs[] = {
    { 1, "alice", 1,  0,              now - 10 * SECS_PER_REAL_DAY },
    { 2, "bob",   10, PINDEX_DELETED, now },
    { 3, "cara",  4,  0,              now - 10 * SECS_PER_REAL_DAY }
  };
  char contents[16];
  FILE *fp;
  size_t i, len;

  load_specs(specs, ARRAY_LEN(specs), TRUE);
  clean_pfiles();

  TEST_ASSERT_EQUAL_INT(-1, top_of_p_table);
  TEST_ASSERT_NULL(player_table);
  for (i = 0; i < ARRAY_LEN(specs); i++)
    assert_files(specs[i].name, TRUE, FALSE);

  fp = fopen(PLAYER_INDEX_PATH, "r");
  TEST_ASSERT_NOT_NULL(fp);
  len = fread(contents, 1, sizeof(contents) - 1, fp);
  TEST_ASSERT_EQUAL_INT(EOF, fgetc(fp));
  TEST_ASSERT_EQUAL_INT(0, ferror(fp));
  TEST_ASSERT_EQUAL_INT(0, fclose(fp));
  contents[len] = '\0';
  TEST_ASSERT_EQUAL_STRING("~\n", contents);
}

static void test_clean_pfiles_handles_missing_index(void)
{
  build_player_index();
  TEST_ASSERT_EQUAL_INT(-1, top_of_p_table);
  TEST_ASSERT_NULL(player_table);

  clean_pfiles();
  TEST_ASSERT_EQUAL_INT(-1, top_of_p_table);
  TEST_ASSERT_NULL(player_table);
}

static void test_empty_index_closes_file_and_allows_saving_first_player(void)
{
  const struct index_spec first = { 1, "alice", 5, PINDEX_NODELETE, 123456 };
  const char *const expected_names[] = { "alice" };
  const long expected_ids[] = { 1 };
  FILE *fp;

  fp = fopen(PLAYER_INDEX_PATH, "w");
  TEST_ASSERT_NOT_NULL(fp);
  TEST_ASSERT_TRUE(fputs("~\n", fp) >= 0);
  TEST_ASSERT_EQUAL_INT(0, fclose(fp));

  open_streams = 0;
  build_player_index();
  TEST_ASSERT_EQUAL_INT(-1, top_of_p_table);
  TEST_ASSERT_NULL(player_table);
  TEST_ASSERT_EQUAL_INT(0, open_streams);

  append_player_entry(&first);
  install_calls = 0;
  save_player_index();

  TEST_ASSERT_EQUAL_INT(1, install_calls);
  TEST_ASSERT_EQUAL_INT(0, open_streams);
  TEST_ASSERT_NOT_EQUAL(0, test_access(PLAYER_INDEX_TMP));

  free_player_index();
  top_of_p_table = -1;
  build_player_index();
  TEST_ASSERT_EQUAL_INT(0, open_streams);
  assert_table_matches(expected_names, expected_ids, ARRAY_LEN(expected_names));
  TEST_ASSERT_EQUAL_INT(5, player_table[0].level);
  TEST_ASSERT_EQUAL_UINT(PINDEX_NODELETE, player_table[0].flags);
  TEST_ASSERT_EQUAL_INT(123456, (int)player_table[0].last);
}

static void test_failed_fprintf_preserves_existing_index_and_retries(void)
{
  const struct index_spec initial[] = {
    { 1, "alice", 10, 0,               1000 },
    { 2, "bob",   20, PINDEX_NODELETE, 2000 }
  };
  const struct index_spec added = { 3, "cara", 30, 0, 3000 };
  const char *const updated_names[] = { "alice", "bob", "cara" };
  const long updated_ids[] = { 1, 2, 3 };
  char before[512], after[512], logbuf[1024];
  size_t before_len, after_len;

  load_specs(initial, ARRAY_LEN(initial), FALSE);
  before_len = read_entire_file(PLAYER_INDEX_PATH, before, sizeof(before));

  append_player_entry(&added);
  fprintf_calls = 0;
  fail_fprintf_at = 2;
  install_calls = 0;
  reset_log_capture();

  save_player_index();

  TEST_ASSERT_EQUAL_INT(0, install_calls);
  TEST_ASSERT_EQUAL_INT(0, open_streams);
  TEST_ASSERT_NOT_EQUAL(0, test_access(PLAYER_INDEX_TMP));
  after_len = read_entire_file(PLAYER_INDEX_PATH, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);

  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, "Unable to write player index"));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, strerror(ENOSPC)));

  /* A later save succeeds and updates the index on disk. */
  fail_fprintf_at = 0;
  save_player_index();

  TEST_ASSERT_EQUAL_INT(1, install_calls);
  TEST_ASSERT_EQUAL_INT(0, open_streams);
  TEST_ASSERT_NOT_EQUAL(0, test_access(PLAYER_INDEX_TMP));

  free_player_index();
  top_of_p_table = -1;
  build_player_index();
  assert_table_matches(updated_names, updated_ids, ARRAY_LEN(updated_names));
}

static void test_failed_terminator_fflush_and_fclose_preserve_existing_index(void)
{
  const struct index_spec initial[] = {
    { 1, "alice", 10, 0, 1000 }
  };
  const struct index_spec added = { 2, "bob", 20, 0, 2000 };
  char before[512], after[512], logbuf[1024];
  size_t before_len, after_len;

  load_specs(initial, ARRAY_LEN(initial), FALSE);
  before_len = read_entire_file(PLAYER_INDEX_PATH, before, sizeof(before));
  append_player_entry(&added);

  /* Failure writing the trailing terminator. */
  fail_fputs = TRUE;
  install_calls = 0;
  reset_log_capture();
  save_player_index();
  fail_fputs = FALSE;

  TEST_ASSERT_EQUAL_INT(0, install_calls);
  TEST_ASSERT_EQUAL_INT(0, open_streams);
  TEST_ASSERT_NOT_EQUAL(0, test_access(PLAYER_INDEX_TMP));
  after_len = read_entire_file(PLAYER_INDEX_PATH, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);
  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, strerror(ENOSPC)));

  /* Failure flushing buffered output. */
  fail_fflush = TRUE;
  reset_log_capture();
  save_player_index();
  fail_fflush = FALSE;

  TEST_ASSERT_EQUAL_INT(0, install_calls);
  TEST_ASSERT_EQUAL_INT(0, open_streams);
  TEST_ASSERT_NOT_EQUAL(0, test_access(PLAYER_INDEX_TMP));
  after_len = read_entire_file(PLAYER_INDEX_PATH, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);
  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, strerror(ENOSPC)));

  /* Failure closing the stream. */
  fail_fclose = TRUE;
  reset_log_capture();
  save_player_index();
  fail_fclose = FALSE;

  TEST_ASSERT_EQUAL_INT(0, install_calls);
  TEST_ASSERT_EQUAL_INT(0, open_streams);
  TEST_ASSERT_NOT_EQUAL(0, test_access(PLAYER_INDEX_TMP));
  after_len = read_entire_file(PLAYER_INDEX_PATH, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);
  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, strerror(EIO)));
}

static void test_failed_open_temp_preserves_existing_index(void)
{
  const struct index_spec initial[] = {
    { 1, "alice", 10, 0, 1000 }
  };
  const struct index_spec added = { 2, "bob", 20, 0, 2000 };
  char before[512], after[512], logbuf[1024];
  size_t before_len, after_len;

  load_specs(initial, ARRAY_LEN(initial), FALSE);
  before_len = read_entire_file(PLAYER_INDEX_PATH, before, sizeof(before));
  append_player_entry(&added);

  TEST_ASSERT_EQUAL_INT(0, test_mkdir(PLAYER_INDEX_TMP));
  install_calls = 0;
  reset_log_capture();
  save_player_index();

  TEST_ASSERT_EQUAL_INT(0, install_calls);
  TEST_ASSERT_EQUAL_INT(0, open_streams);
  after_len = read_entire_file(PLAYER_INDEX_PATH, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);

  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, "Could not open temporary player index"));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, PLAYER_INDEX_TMP));

  TEST_ASSERT_EQUAL_INT(0, test_rmdir(PLAYER_INDEX_TMP));
}

static void test_failed_install_preserves_existing_index_and_retries(void)
{
  const struct index_spec initial[] = {
    { 1, "alice", 10, 0, 1000 }
  };
  const struct index_spec added = { 2, "bob", 20, 0, 2000 };
  const char *const updated_names[] = { "alice", "bob" };
  const long updated_ids[] = { 1, 2 };
  char before[512], after[512], logbuf[1024];
  size_t before_len, after_len;

  load_specs(initial, ARRAY_LEN(initial), FALSE);
  before_len = read_entire_file(PLAYER_INDEX_PATH, before, sizeof(before));
  append_player_entry(&added);

  install_calls = 0;
  fail_install = TRUE;
  reset_log_capture();
  save_player_index();

  TEST_ASSERT_EQUAL_INT(1, install_calls);
  TEST_ASSERT_EQUAL_INT(0, open_streams);
  TEST_ASSERT_NOT_EQUAL(0, test_access(PLAYER_INDEX_TMP));
  after_len = read_entire_file(PLAYER_INDEX_PATH, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);

  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, "Unable to replace player index"));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, strerror(EACCES)));

  fail_install = FALSE;
  save_player_index();

  TEST_ASSERT_EQUAL_INT(2, install_calls);
  TEST_ASSERT_EQUAL_INT(0, open_streams);
  TEST_ASSERT_NOT_EQUAL(0, test_access(PLAYER_INDEX_TMP));

  free_player_index();
  top_of_p_table = -1;
  build_player_index();
  assert_table_matches(updated_names, updated_ids, ARRAY_LEN(updated_names));
}

int main(void)
{
  char cwd[4096], scratch[4096];
  int status;

  if (!test_getcwd(cwd, sizeof(cwd)))
    return 1;
#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
  {
    char root[MAX_PATH];
    if (!GetTempPathA(sizeof(root), root) ||
        !GetTempFileNameA(root, "plr", 0, scratch))
      return 1;
    if (!DeleteFileA(scratch) || test_mkdir(scratch))
      return 1;
  }
#else
  strcpy(scratch, "/tmp/tbamud-players-XXXXXX");
  if (!mkdtemp(scratch))
    return 1;
#endif

  if (test_chdir(scratch) ||
      test_mkdir("plrfiles") || test_mkdir("plrfiles/A-E") ||
      test_mkdir("plrobjs") || test_mkdir("plrobjs/A-E") ||
      test_mkdir("plrtext") || test_mkdir("plrtext/A-E") ||
      test_mkdir("plrvars") || test_mkdir("plrvars/A-E"))
    return 1;

  logfile = stderr;
  UNITY_BEGIN();
  RUN_TEST(test_clean_pfiles_removes_consecutive_expired_and_deleted_players);
  RUN_TEST(test_clean_pfiles_preserves_nodelete_active_and_order);
  RUN_TEST(test_clean_pfiles_empties_table_when_all_removed);
  RUN_TEST(test_clean_pfiles_handles_missing_index);
  RUN_TEST(test_empty_index_closes_file_and_allows_saving_first_player);
  RUN_TEST(test_failed_fprintf_preserves_existing_index_and_retries);
  RUN_TEST(test_failed_terminator_fflush_and_fclose_preserve_existing_index);
  RUN_TEST(test_failed_open_temp_preserves_existing_index);
  RUN_TEST(test_failed_install_preserves_existing_index_and_retries);
  status = UNITY_END();

  if (test_rmdir("plrfiles/A-E") || test_rmdir("plrfiles") ||
      test_rmdir("plrobjs/A-E") || test_rmdir("plrobjs") ||
      test_rmdir("plrtext/A-E") || test_rmdir("plrtext") ||
      test_rmdir("plrvars/A-E") || test_rmdir("plrvars") ||
      test_chdir(cwd) || test_rmdir(scratch))
    return 1;
  return status;
}
