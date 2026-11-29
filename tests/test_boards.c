/* Exercise bulletin board saving, failure preservation, and retry against an
 * isolated etc/ directory. */
#include "conf.h"
#include "sysdep.h"
#include "unity.h"
#include "structs.h"
#include "utils.h"
#include "comm.h"
#include "db.h"
#include "boards.h"
#include "interpreter.h"
#include "handler.h"
#include "improved-edit.h"
#include "modify.h"
#include "genolc.h"

#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
#include <direct.h>
#include <windows.h>
#define test_mkdir(path) _mkdir(path)
#define test_chdir(path) _chdir(path)
#define test_rmdir(path) _rmdir(path)
#define test_getcwd(buf, size) _getcwd(buf, size)
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#define test_mkdir(path) mkdir(path, 0700)
#define test_chdir(path) chdir(path)
#define test_rmdir(path) rmdir(path)
#define test_getcwd(buf, size) getcwd(buf, size)
#endif

static int fail_fwrite_at = 0;
static int fwrite_calls = 0;
static int fail_fflush = FALSE;
static int fail_fclose = FALSE;
static int fail_install = FALSE;
static int install_calls = 0;

static size_t test_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream)
{
  fwrite_calls++;
  if (fail_fwrite_at > 0 && fwrite_calls == fail_fwrite_at) {
    errno = ENOSPC;
    return 0;
  }
  return fwrite(ptr, size, nmemb, stream);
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

/* Reach static board state and inject deterministic write/flush/close/install
 * failures while delegating normal installs to real genolc_install_file(). */
#define fwrite test_fwrite
#define fflush test_fflush
#define fclose test_fclose
#define genolc_install_file test_install_file
#include "boards.c"
#undef genolc_install_file
#undef fclose
#undef fflush
#undef fwrite

#define TEST_BOARD     0
#define BOARD_FILE     LIB_ETC "board.mortal"
#define BOARD_TMP      BOARD_FILE ".tmp"
#define TEST_LOG_FILE  "board_test.log"

/* Stubs for unrelated MUD subsystems referenced by boards.c and genolc.c. */
obj_rnum real_object(obj_vnum vnum) { (void)vnum; return NOTHING; }
int find_command(const char *command) { (void)command; return -1; }
int isname(const char *str, const char *namelist)
{
  (void)str;
  (void)namelist;
  return 0;
}
int is_number(const char *str) { (void)str; return 0; }
char *delete_doubledollar(char *string) { return string; }
void string_write(struct descriptor_data *d, char **writeto, size_t len,
                  long mailto, void *data)
{
  (void)d;
  (void)writeto;
  (void)len;
  (void)mailto;
  (void)data;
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

static int file_exists(const char *path)
{
  FILE *fp = fopen(path, "rb");
  if (!fp)
    return FALSE;
  fclose(fp);
  return TRUE;
}

static int count_board_temp_files(void)
{
  int count = 0;
#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
  WIN32_FIND_DATAA fd;
  HANDLE h = FindFirstFileA(LIB_ETC "board.mortal.tmp.*", &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      count++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
  }
#else
  DIR *dir = opendir("etc");
  struct dirent *ent;
  const char *prefix = "board.mortal.tmp.";
  size_t prefix_len = strlen(prefix);

  TEST_ASSERT_NOT_NULL(dir);
  while ((ent = readdir(dir)) != NULL) {
    if (strncmp(ent->d_name, prefix, prefix_len) == 0)
      count++;
  }
  closedir(dir);
#endif
  return count;
}

static void remove_board_temp_files(void)
{
#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
  WIN32_FIND_DATAA fd;
  HANDLE h = FindFirstFileA(LIB_ETC "board.mortal.tmp.*", &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      char path[MAX_PATH];
      snprintf(path, sizeof(path), LIB_ETC "%s", fd.cFileName);
      remove(path);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
  }
#else
  DIR *dir = opendir("etc");
  struct dirent *ent;
  const char *prefix = "board.mortal.tmp.";
  size_t prefix_len = strlen(prefix);

  if (!dir)
    return;
  while ((ent = readdir(dir)) != NULL) {
    if (strncmp(ent->d_name, prefix, prefix_len) == 0) {
      char path[512];
      snprintf(path, sizeof(path), LIB_ETC "%s", ent->d_name);
      remove(path);
    }
  }
  closedir(dir);
#endif
}

static void write_raw_file(const char *path, const char *data, size_t len)
{
  FILE *fp = fopen(path, "wb");
  TEST_ASSERT_NOT_NULL(fp);
  TEST_ASSERT_EQUAL_UINT(len, fwrite(data, 1, len, fp));
  TEST_ASSERT_EQUAL_INT(0, fclose(fp));
}

static size_t read_entire_file(const char *path, char *buf, size_t cap)
{
  FILE *fp = fopen(path, "rb");
  size_t len;

  TEST_ASSERT_NOT_NULL(fp);
  len = fread(buf, 1, cap, fp);
  TEST_ASSERT_EQUAL_INT(0, ferror(fp));
  TEST_ASSERT_NOT_EQUAL(0, feof(fp));
  fclose(fp);
  return len;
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

static int add_board_post(int board_type, int level, const char *heading, const char *body)
{
  int ind = num_of_msgs[board_type];
  int slot = find_slot();

  TEST_ASSERT_TRUE(ind < MAX_BOARD_MESSAGES);
  TEST_ASSERT_TRUE(slot >= 0);

  msg_index[board_type][ind].slot_num = slot;
  msg_index[board_type][ind].level = level;
  msg_index[board_type][ind].heading = strdup(heading);
  msg_index[board_type][ind].heading_len = 0;
  msg_index[board_type][ind].message_len = 0;
  msg_storage[slot] = body ? strdup(body) : NULL;
  num_of_msgs[board_type]++;
  return slot;
}

static void reset_all_board_state(void)
{
  int i, j;

  board_clear_all();
  for (i = 0; i < INDEX_SIZE; i++) {
    msg_storage[i] = NULL;
    msg_storage_taken[i] = 0;
  }
  for (i = 0; i < NUM_OF_BOARDS; i++) {
    num_of_msgs[i] = 0;
    for (j = 0; j < MAX_BOARD_MESSAGES; j++) {
      memset(&msg_index[i][j], 0, sizeof(struct board_msginfo));
      msg_index[i][j].slot_num = -1;
    }
  }
}

void setUp(void)
{
  descriptor_list = NULL;
  fail_fwrite_at = 0;
  fwrite_calls = 0;
  fail_fflush = FALSE;
  fail_fclose = FALSE;
  fail_install = FALSE;
  install_calls = 0;

  reset_all_board_state();
#if !defined(CIRCLE_WINDOWS) && !defined(_WIN32)
  chmod("etc", 0700);
#endif
  remove(BOARD_FILE);
  remove(BOARD_TMP);
  test_rmdir(BOARD_TMP);
  remove_board_temp_files();
  reset_log_capture();
}

void tearDown(void)
{
  descriptor_list = NULL;
  reset_all_board_state();
#if !defined(CIRCLE_WINDOWS) && !defined(_WIN32)
  chmod("etc", 0700);
#endif
  remove(BOARD_FILE);
  remove(BOARD_TMP);
  test_rmdir(BOARD_TMP);
  remove_board_temp_files();
  if (logfile && logfile != stderr) {
    fclose(logfile);
    logfile = stderr;
  }
  remove(TEST_LOG_FILE);
}

static void test_save_and_reload_roundtrip(void)
{
  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Alice)      :: First post", "Hello board.\r\n");
  add_board_post(TEST_BOARD, 20, "Mon Nov 25 2026 (Bob)        :: Second post", "Second body.\r\n");

  board_save_board(TEST_BOARD);

  TEST_ASSERT_EQUAL_INT(1, install_calls);
  TEST_ASSERT_TRUE(file_exists(BOARD_FILE));
  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());

  reset_all_board_state();
  board_load_board(TEST_BOARD);

  TEST_ASSERT_EQUAL_INT(2, num_of_msgs[TEST_BOARD]);
  TEST_ASSERT_EQUAL_INT(10, MSG_LEVEL(TEST_BOARD, 0));
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Alice)      :: First post", MSG_HEADING(TEST_BOARD, 0));
  TEST_ASSERT_EQUAL_STRING("Hello board.\r\n", msg_storage[MSG_SLOTNUM(TEST_BOARD, 0)]);
  TEST_ASSERT_EQUAL_INT(20, MSG_LEVEL(TEST_BOARD, 1));
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Bob)        :: Second post", MSG_HEADING(TEST_BOARD, 1));
  TEST_ASSERT_EQUAL_STRING("Second body.\r\n", msg_storage[MSG_SLOTNUM(TEST_BOARD, 1)]);
}

static void test_failed_fwrite_preserves_existing_posts_and_retries(void)
{
  char before[4096], after[4096], logbuf[1024];
  size_t before_len, after_len;

  add_board_post(TEST_BOARD, 12, "Mon Nov 25 2026 (Alice)      :: Existing post", "Keep me safe.\r\n");
  board_save_board(TEST_BOARD);
  before_len = read_entire_file(BOARD_FILE, before, sizeof(before));

  add_board_post(TEST_BOARD, 15, "Mon Nov 25 2026 (Bob)        :: New post", "Retry me later.\r\n");
  install_calls = 0;
  fwrite_calls = 0;
  fail_fwrite_at = 3; /* fail mid-write after header + first record */
  reset_log_capture();

  board_save_board(TEST_BOARD);

  TEST_ASSERT_EQUAL_INT(0, install_calls);
  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());
  after_len = read_entire_file(BOARD_FILE, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);

  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, "Unable to write board file"));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, strerror(ENOSPC)));

  /* Retry without fault injection succeeds and writes both posts. */
  fail_fwrite_at = 0;
  board_save_board(TEST_BOARD);

  TEST_ASSERT_EQUAL_INT(1, install_calls);
  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());

  reset_all_board_state();
  board_load_board(TEST_BOARD);
  TEST_ASSERT_EQUAL_INT(2, num_of_msgs[TEST_BOARD]);
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Alice)      :: Existing post", MSG_HEADING(TEST_BOARD, 0));
  TEST_ASSERT_EQUAL_STRING("Keep me safe.\r\n", msg_storage[MSG_SLOTNUM(TEST_BOARD, 0)]);
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Bob)        :: New post", MSG_HEADING(TEST_BOARD, 1));
  TEST_ASSERT_EQUAL_STRING("Retry me later.\r\n", msg_storage[MSG_SLOTNUM(TEST_BOARD, 1)]);
}

static void test_failed_fflush_preserves_existing_posts(void)
{
  char before[4096], after[4096], logbuf[1024];
  size_t before_len, after_len;

  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Alice)      :: Saved", "Intact.\r\n");
  board_save_board(TEST_BOARD);
  before_len = read_entire_file(BOARD_FILE, before, sizeof(before));

  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Bob)        :: Unflushed", "Pending.\r\n");
  install_calls = 0;
  fail_fflush = TRUE;
  reset_log_capture();

  board_save_board(TEST_BOARD);

  TEST_ASSERT_EQUAL_INT(0, install_calls);
  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());
  after_len = read_entire_file(BOARD_FILE, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);

  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, "Unable to write board file"));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, strerror(ENOSPC)));
}

static void test_failed_fclose_preserves_existing_posts(void)
{
  char before[4096], after[4096], logbuf[1024];
  size_t before_len, after_len;

  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Alice)      :: Saved", "Intact.\r\n");
  board_save_board(TEST_BOARD);
  before_len = read_entire_file(BOARD_FILE, before, sizeof(before));

  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Bob)        :: Unclosed", "Pending.\r\n");
  install_calls = 0;
  fail_fclose = TRUE;
  reset_log_capture();

  board_save_board(TEST_BOARD);

  TEST_ASSERT_EQUAL_INT(0, install_calls);
  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());
  after_len = read_entire_file(BOARD_FILE, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);

  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, "Unable to write board file"));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, strerror(EIO)));
}

static void test_failed_open_temp_preserves_existing_posts(void)
{
#if !defined(CIRCLE_WINDOWS) && !defined(_WIN32)
  char before[4096], after[4096];
  size_t before_len, after_len;

  if (geteuid() == 0)
    TEST_IGNORE_MESSAGE("Read-only directory check requires non-root user");

  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Alice)      :: Saved", "Intact.\r\n");
  board_save_board(TEST_BOARD);
  before_len = read_entire_file(BOARD_FILE, before, sizeof(before));

  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Bob)        :: Blocked", "Cannot open tmp.\r\n");
  TEST_ASSERT_EQUAL_INT(0, chmod("etc", 0500));
  install_calls = 0;

  board_save_board(TEST_BOARD);

  TEST_ASSERT_EQUAL_INT(0, chmod("etc", 0700));
  TEST_ASSERT_EQUAL_INT(0, install_calls);
  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());
  after_len = read_entire_file(BOARD_FILE, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);
#endif
}

static void test_existing_tmp_sibling_survives_save(void)
{
  const char sentinel[] = "other board live posts\r\n\x01\x02\x03";
  char sibling_after[128];
  size_t sibling_len;

  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Alice)      :: First", "First body.\r\n");
  board_save_board(TEST_BOARD);

  write_raw_file(BOARD_TMP, sentinel, sizeof(sentinel) - 1);

  add_board_post(TEST_BOARD, 15, "Mon Nov 25 2026 (Bob)        :: Second", "Second body.\r\n");
  board_save_board(TEST_BOARD);

  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());
  sibling_len = read_entire_file(BOARD_TMP, sibling_after, sizeof(sibling_after));
  TEST_ASSERT_EQUAL_UINT(sizeof(sentinel) - 1, sibling_len);
  TEST_ASSERT_EQUAL_MEMORY(sentinel, sibling_after, sizeof(sentinel) - 1);

  reset_all_board_state();
  board_load_board(TEST_BOARD);
  TEST_ASSERT_EQUAL_INT(2, num_of_msgs[TEST_BOARD]);
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Alice)      :: First", MSG_HEADING(TEST_BOARD, 0));
  TEST_ASSERT_EQUAL_STRING("First body.\r\n", msg_storage[MSG_SLOTNUM(TEST_BOARD, 0)]);
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Bob)        :: Second", MSG_HEADING(TEST_BOARD, 1));
  TEST_ASSERT_EQUAL_STRING("Second body.\r\n", msg_storage[MSG_SLOTNUM(TEST_BOARD, 1)]);
}

static void test_save_preserves_0600_mode_under_umask_022(void)
{
#if !defined(CIRCLE_WINDOWS) && !defined(_WIN32)
  struct stat st;
  mode_t old_umask;

  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Alice)      :: Private", "Restricted post.\r\n");
  board_save_board(TEST_BOARD);
  TEST_ASSERT_EQUAL_INT(0, chmod(BOARD_FILE, 0600));

  add_board_post(TEST_BOARD, 20, "Mon Nov 25 2026 (Bob)        :: Follow-up", "Still private.\r\n");
  old_umask = umask(022);
  board_save_board(TEST_BOARD);
  umask(old_umask);

  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());
  TEST_ASSERT_EQUAL_INT(0, stat(BOARD_FILE, &st));
  TEST_ASSERT_EQUAL_HEX(0600, st.st_mode & 0777);

  reset_all_board_state();
  board_load_board(TEST_BOARD);
  TEST_ASSERT_EQUAL_INT(2, num_of_msgs[TEST_BOARD]);
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Alice)      :: Private", MSG_HEADING(TEST_BOARD, 0));
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Bob)        :: Follow-up", MSG_HEADING(TEST_BOARD, 1));
#endif
}

static void test_failed_install_preserves_existing_posts_and_retries(void)
{
  char before[4096], after[4096], logbuf[1024];
  size_t before_len, after_len;

  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Alice)      :: Original", "Original body.\r\n");
  board_save_board(TEST_BOARD);
  before_len = read_entire_file(BOARD_FILE, before, sizeof(before));

  add_board_post(TEST_BOARD, 18, "Mon Nov 25 2026 (Bob)        :: Update", "Updated body.\r\n");
  install_calls = 0;
  fail_install = TRUE;
  reset_log_capture();

  board_save_board(TEST_BOARD);

  TEST_ASSERT_EQUAL_INT(1, install_calls);
  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());
  after_len = read_entire_file(BOARD_FILE, after, sizeof(after));
  TEST_ASSERT_EQUAL_UINT(before_len, after_len);
  TEST_ASSERT_EQUAL_MEMORY(before, after, before_len);

  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, "Unable to replace board file"));
  TEST_ASSERT_NOT_NULL(strstr(logbuf, strerror(EACCES)));

  /* Subsequent retry succeeds and replaces the board file. */
  fail_install = FALSE;
  board_save_board(TEST_BOARD);

  TEST_ASSERT_EQUAL_INT(2, install_calls);
  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());

  reset_all_board_state();
  board_load_board(TEST_BOARD);
  TEST_ASSERT_EQUAL_INT(2, num_of_msgs[TEST_BOARD]);
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Alice)      :: Original", MSG_HEADING(TEST_BOARD, 0));
  TEST_ASSERT_EQUAL_STRING("Original body.\r\n", msg_storage[MSG_SLOTNUM(TEST_BOARD, 0)]);
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Bob)        :: Update", MSG_HEADING(TEST_BOARD, 1));
  TEST_ASSERT_EQUAL_STRING("Updated body.\r\n", msg_storage[MSG_SLOTNUM(TEST_BOARD, 1)]);
}

static void test_empty_board_removes_file_and_ignores_enoent(void)
{
  char logbuf[1024];

  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Alice)      :: Temporary", "Delete me.\r\n");
  board_save_board(TEST_BOARD);
  TEST_ASSERT_TRUE(file_exists(BOARD_FILE));

  board_delete_msg(TEST_BOARD, 0);
  reset_log_capture();
  board_save_board(TEST_BOARD);

  TEST_ASSERT_FALSE(file_exists(BOARD_FILE));
  TEST_ASSERT_EQUAL_INT(0, count_board_temp_files());
  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_EQUAL_STRING("", logbuf);

  /* Saving an already-empty board without a file on disk should not log an error. */
  board_save_board(TEST_BOARD);
  read_log_capture(logbuf, sizeof(logbuf));
  TEST_ASSERT_EQUAL_STRING("", logbuf);
}

static void test_in_progress_post_excluded_from_save(void)
{
  struct descriptor_data d;
  int draft_slot;

  memset(&d, 0, sizeof(d));
  add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Alice)      :: Finished", "Published.\r\n");
  draft_slot = add_board_post(TEST_BOARD, 10, "Mon Nov 25 2026 (Bob)        :: Draft", "Half written");
  d.str = &msg_storage[draft_slot];
  descriptor_list = &d;

  board_save_board(TEST_BOARD);
  descriptor_list = NULL;

  reset_all_board_state();
  board_load_board(TEST_BOARD);
  TEST_ASSERT_EQUAL_INT(1, num_of_msgs[TEST_BOARD]);
  TEST_ASSERT_EQUAL_STRING("Mon Nov 25 2026 (Alice)      :: Finished", MSG_HEADING(TEST_BOARD, 0));
  TEST_ASSERT_EQUAL_STRING("Published.\r\n", msg_storage[MSG_SLOTNUM(TEST_BOARD, 0)]);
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
        !GetTempFileNameA(root, "brd", 0, scratch))
      return 1;
    if (!DeleteFileA(scratch) || test_mkdir(scratch))
      return 1;
  }
#else
  strcpy(scratch, "/tmp/tbamud-boards-XXXXXX");
  if (!mkdtemp(scratch))
    return 1;
#endif
  if (test_chdir(scratch) || test_mkdir("etc"))
    return 1;

  UNITY_BEGIN();
  RUN_TEST(test_save_and_reload_roundtrip);
  RUN_TEST(test_failed_fwrite_preserves_existing_posts_and_retries);
  RUN_TEST(test_failed_fflush_preserves_existing_posts);
  RUN_TEST(test_failed_fclose_preserves_existing_posts);
  RUN_TEST(test_failed_open_temp_preserves_existing_posts);
  RUN_TEST(test_existing_tmp_sibling_survives_save);
  RUN_TEST(test_save_preserves_0600_mode_under_umask_022);
  RUN_TEST(test_failed_install_preserves_existing_posts_and_retries);
  RUN_TEST(test_empty_board_removes_file_and_ignores_enoent);
  RUN_TEST(test_in_progress_post_excluded_from_save);
  status = UNITY_END();

  if (test_rmdir("etc") || test_chdir(cwd) || test_rmdir(scratch))
    return 1;
  return status;
}
