/* Flag fields and the unknown-flag check in src/db.c.
 *
 * db.c is included rather than linked so its static helpers can be called
 * directly.  It brings its own definitions of the world globals, so this
 * suite does not link test_stubs.c; section GC drops the rest of db.c, which
 * needs the running game. */
#include <stdarg.h>
#include <string.h>

#include "unity.h"
#include "../src/db.c"
#include "genolc.h"
#include "genwld.h"
#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
#include <direct.h>
#include <windows.h>
#define test_mkdir(path) _mkdir(path)
#define test_chdir(path) _chdir(path)
#define test_rmdir(path) _rmdir(path)
#define test_getcwd(buf, size) _getcwd(buf, size)
#else
#include <sys/stat.h>
#define test_mkdir(path) mkdir(path, 0700)
#define test_chdir(path) chdir(path)
#define test_rmdir(path) rmdir(path)
#define test_getcwd(buf, size) getcwd(buf, size)
#endif

extern bitvector_t autowiz_asciiflag_conv(char *flag);
extern int autowiz_render_index(const char *index_contents, char *out, size_t out_size);

void mudlog(int type, int level, int file, const char *format, ...)
{
  (void)type;
  (void)level;
  (void)file;
  (void)format;
}

void script_save_to_disk(FILE *fp, void *item, int type)
{
  (void)fp;
  (void)item;
  (void)type;
}

char *convert_from_tabs(char *text)
{
  return text;
}

void parse_at(char *str)
{
  (void)str;
}

#if !defined(HAVE_STRLCPY)
size_t strlcpy(char *dest, const char *source, size_t totalsize)
{
  size_t len = strlen(source);
  if (totalsize > 0) {
    size_t copy = len < totalsize - 1 ? len : totalsize - 1;
    memcpy(dest, source, copy);
    dest[copy] = '\0';
  }
  return len;
}
#endif

int get_line(FILE *fl, char *buf, size_t bufsize)
{
  int lines = 0;
  size_t sl = 0;

  if (bufsize < 2)
    return 0;

  do {
    if (!fgets(buf, bufsize, fl))
      return 0;
    lines++;
    sl = strlen(buf);
    if (sl > 0 && buf[sl - 1] != '\n') {
      int c;
      while ((c = getc(fl)) != EOF && c != '\n')
        ;
    }
  } while (*buf == '*' || *buf == '\n' || *buf == '\r');

  while (sl > 0 && (buf[sl - 1] == '\n' || buf[sl - 1] == '\r'))
    buf[--sl] = '\0';

  return lines;
}

#ifdef UNITY_SUPPORT_64
#define TEST_ASSERT_FLAGS(expected, actual) TEST_ASSERT_EQUAL_HEX64((expected), (actual))
#else
#define TEST_ASSERT_FLAGS(expected, actual) TEST_ASSERT_EQUAL_HEX32((expected), (actual))
#endif

#define LOG_LINES 64

static char logged[LOG_LINES][256];
static int log_count;

void basic_mud_log(const char *format, ...)
{
  va_list args;

  if (log_count < LOG_LINES) {
    va_start(args, format);
    vsnprintf(logged[log_count], sizeof(logged[0]), format, args);
    va_end(args);
  }
  log_count++;
}

/* How many logged lines contain text. */
static int logged_with(const char *text)
{
  int i, found = 0;

  for (i = 0; i < log_count && i < LOG_LINES; i++)
    if (strstr(logged[i], text))
      found++;
  return found;
}

void setUp(void)
{
  log_count = 0;
}

void tearDown(void)
{
}

/* sprintascii() in genolc.c writes bit n of a flag field as the nth of these. */
static const char flag_letters[] = "abcdefghijklmnopqrstuvwxyzABCDEF";

void test_asciiflag_conv_reads_each_letter_sprintascii_writes_as_its_bit(void)
{
  char field[2] = "";
  int i;

  for (i = 0; flag_letters[i]; i++) {
    field[0] = flag_letters[i];
    TEST_ASSERT_FLAGS((bitvector_t)1 << i, asciiflag_conv(field));
  }
  TEST_ASSERT_EQUAL_INT(0, log_count);
}

/* 'F' is bit 31.  As `1 << 31` on an int it came back negative, and on a
 * 64-bit bitvector_t that set bits 32-63 as well. */
void test_asciiflag_conv_reads_F_as_bit_31_alone(void)
{
  char all[sizeof(flag_letters)];

  TEST_ASSERT_FLAGS((bitvector_t)1 << 31, asciiflag_conv("F"));

  strcpy(all, flag_letters);
  TEST_ASSERT_FLAGS((bitvector_t)0xFFFFFFFFUL, asciiflag_conv(all));
  TEST_ASSERT_EQUAL_INT(0, log_count);
}

void test_asciiflag_conv_reads_numeric_fields_as_numbers(void)
{
  TEST_ASSERT_FLAGS(0, asciiflag_conv("0"));
  TEST_ASSERT_FLAGS(1024, asciiflag_conv("1024"));
  TEST_ASSERT_EQUAL_INT(0, log_count);
}

/* 'G' would be bit 32, which no flag field holds.  The shift count wrapped
 * on x86, so it used to set bit 0, the 'a' flag. */
void test_asciiflag_conv_reports_and_ignores_letters_past_F(void)
{
  char field[8];

  strcpy(field, "G");
  TEST_ASSERT_FLAGS(0, asciiflag_conv(field));
  TEST_ASSERT_EQUAL_INT(1, log_count);
  TEST_ASSERT_EQUAL_INT(1, logged_with("SYSERR"));
  TEST_ASSERT_EQUAL_INT(1, logged_with("'G'"));

  log_count = 0;
  strcpy(field, "aZc");
  TEST_ASSERT_FLAGS(((bitvector_t)1 << 0) | ((bitvector_t)1 << 2), asciiflag_conv(field));
  TEST_ASSERT_EQUAL_INT(1, log_count);
  TEST_ASSERT_EQUAL_INT(1, logged_with("'Z'"));
}

/* Old affect fields name each bit one lower than tbaMUD does, because
 * AFF_DONTUSE took bit 0. */
void test_asciiflag_conv_aff_reads_each_letter_one_bit_up(void)
{
  char field[2] = "";
  int i;

  for (i = 0; flag_letters[i] != 'F'; i++) {
    field[0] = flag_letters[i];
    TEST_ASSERT_FLAGS((bitvector_t)1 << (i + 1), asciiflag_conv_aff(field));
  }
  TEST_ASSERT_EQUAL_INT(0, log_count);
}

/* 'E' is bit 31 here, and 'F' would be bit 32: that one wrapped to bit 0,
 * AFF_DONTUSE. */
void test_asciiflag_conv_aff_reads_E_as_bit_31_and_ignores_F(void)
{
  char field[8];

  strcpy(field, "E");
  TEST_ASSERT_FLAGS((bitvector_t)1 << 31, asciiflag_conv_aff(field));
  TEST_ASSERT_EQUAL_INT(0, log_count);

  strcpy(field, "aF");
  TEST_ASSERT_FLAGS((bitvector_t)1 << 1, asciiflag_conv_aff(field));
  TEST_ASSERT_EQUAL_INT(1, log_count);
  TEST_ASSERT_EQUAL_INT(1, logged_with("'F'"));
}

void test_check_bitvector_names_passes_known_bits(void)
{
  int flags[RF_ARRAY_MAX] = { 0 };

  flags[0] = asciiflag_conv("abcd");
  TEST_ASSERT_EQUAL_INT(FALSE, check_bitvector_names(flags[0], 0, 4, "room #1", "room"));
  TEST_ASSERT_EQUAL_INT(0, log_count);
}

/* Bits 32 and up of the old loop were `1 << flagnum` wrapping back to
 * bits 0-31, so every set bit was also reported 32 higher. */
void test_check_bitvector_names_reports_only_the_unknown_bit(void)
{
  int flags[RF_ARRAY_MAX] = { 0 };

  flags[0] = asciiflag_conv("af");
  TEST_ASSERT_EQUAL_INT(TRUE, check_bitvector_names(flags[0], 0, 4, "room #1", "room"));
  TEST_ASSERT_EQUAL_INT(1, log_count);
  TEST_ASSERT_EQUAL_INT(1, logged_with("bit 5 ("));
}

/* A flag word holding 'F' is negative as the int the world arrays keep.
 * Widened to a 64-bit bitvector_t it had bits 31-63 set, and the old loop
 * reported bit 63 (and bit 32, for the 'a') along with bit 31. */
void test_check_bitvector_names_reports_bit_31_once(void)
{
  int flags[RF_ARRAY_MAX] = { 0 };

  flags[0] = asciiflag_conv("aF");
  TEST_ASSERT_TRUE(flags[0] < 0);
  TEST_ASSERT_EQUAL_INT(TRUE, check_bitvector_names(flags[0], 0, 4, "room #1", "room"));
  TEST_ASSERT_EQUAL_INT(1, log_count);
  TEST_ASSERT_EQUAL_INT(1, logged_with("bit 31 ("));
  TEST_ASSERT_EQUAL_INT(0, logged_with("bit 32 ("));
  TEST_ASSERT_EQUAL_INT(0, logged_with("bit 63 ("));
}

/* With a name for every bit of the word, nothing in it is unknown. */
void test_check_bitvector_names_passes_a_fully_named_word(void)
{
  int flags[RF_ARRAY_MAX] = { 0 };
  char all[sizeof(flag_letters)];

  strcpy(all, flag_letters);
  flags[0] = asciiflag_conv(all);
  TEST_ASSERT_EQUAL_INT(FALSE, check_bitvector_names(flags[0], 0, 32, "room #1", "room"));
  TEST_ASSERT_EQUAL_INT(FALSE, check_bitvector_names(flags[0], 0, 40, "room #1", "room"));
  TEST_ASSERT_EQUAL_INT(0, log_count);
}

/* namecount == 0 used to shift right by the full type width. */
void test_check_bitvector_names_handles_zero_known_bits(void)
{
  int flags[RF_ARRAY_MAX] = { 0 };

  TEST_ASSERT_EQUAL_INT(FALSE, check_bitvector_names(flags[0], 0, 0, "room #1", "room"));
  TEST_ASSERT_EQUAL_INT(0, log_count);

  flags[0] = asciiflag_conv("a");
  TEST_ASSERT_EQUAL_INT(TRUE, check_bitvector_names(flags[0], 0, 0, "room #1", "room"));
  TEST_ASSERT_EQUAL_INT(1, log_count);
  TEST_ASSERT_EQUAL_INT(1, logged_with("bit 0 ("));
}

/* Words past word 0 represent bits 32 and up.  When a table defines 17
 * flags, 'a' in word 1 is bit 32 (unknown), and when a table defines 40
 * flags, word 1 knows bits 32-39 ('a'-'h') and rejects bit 40 ('i'). */
void test_check_bitvector_names_validates_second_word_against_absolute_bits(void)
{
  int flags[RF_ARRAY_MAX] = { 0 };

  flags[1] = asciiflag_conv("a");
  TEST_ASSERT_EQUAL_INT(TRUE, check_bitvector_names(flags[1], 1, 17, "room #1", "room"));
  TEST_ASSERT_EQUAL_INT(1, log_count);
  TEST_ASSERT_EQUAL_INT(1, logged_with("bit 32 (0 through 16 known)"));

  log_count = 0;
  flags[1] = asciiflag_conv("abcdefgh");
  TEST_ASSERT_EQUAL_INT(FALSE, check_bitvector_names(flags[1], 1, 40, "room #1", "room"));
  TEST_ASSERT_EQUAL_INT(0, log_count);

  flags[1] = asciiflag_conv("i");
  TEST_ASSERT_EQUAL_INT(TRUE, check_bitvector_names(flags[1], 1, 40, "room #1", "room"));
  TEST_ASSERT_EQUAL_INT(1, log_count);
  TEST_ASSERT_EQUAL_INT(1, logged_with("bit 40 (0 through 39 known)"));
}

/* autowiz reads the same player index file as db.c/players.c, so its flag
 * reader must apply the same 32-bit bounds: 'G' must be ignored rather than
 * wrapping to bit 0 (PINDEX_DELETED) and dropping a wizard from the wizlist. */
void test_autowiz_matches_db_flag_reader_and_keeps_wizard_with_G_flag(void)
{
  char field[2] = "";
  char wizlist[1024];
  int i;
  const char *index_text =
    "1 merlin 34 G 1000\n"
    "2 gone 34 a 1000\n"
    "3 hidden 34 d 1000\n"
    "~\n";

  for (i = 0; flag_letters[i]; i++) {
    field[0] = flag_letters[i];
    TEST_ASSERT_FLAGS(asciiflag_conv(field), autowiz_asciiflag_conv(field));
  }
  TEST_ASSERT_FLAGS(asciiflag_conv("0"), autowiz_asciiflag_conv("0"));
  TEST_ASSERT_FLAGS(asciiflag_conv("1024"), autowiz_asciiflag_conv("1024"));

  log_count = 0;
  TEST_ASSERT_FLAGS(0, asciiflag_conv("G"));
  TEST_ASSERT_FLAGS(0, autowiz_asciiflag_conv("G"));
  TEST_ASSERT_FLAGS(asciiflag_conv("aZc"), autowiz_asciiflag_conv("aZc"));

  TEST_ASSERT_EQUAL_INT(1, autowiz_render_index(index_text, wizlist, sizeof(wizlist)));
  TEST_ASSERT_NOT_NULL(strstr(wizlist, "Merlin"));
  TEST_ASSERT_NULL(strstr(wizlist, "Gone"));
  TEST_ASSERT_NULL(strstr(wizlist, "Hidden"));
}

/* Loading a world with CONFIG_DIAGONAL_DIRS disabled must still retain
 * diagonal exits in memory so renumbering and saving the zone later do not
 * strip D6-D9 blocks from disk. */
void test_setup_dir_and_save_rooms_preserve_diagonal_exit_when_diagonals_disabled(void)
{
  struct zone_data zone;
  struct room_data rooms[2];
  char cwd[4096], temp[4096], saved[4096];
  FILE *fp;
  size_t length;

  TEST_ASSERT_NOT_NULL(test_getcwd(cwd, sizeof(cwd)));
#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
  {
    char root[MAX_PATH];
    TEST_ASSERT_TRUE(GetTempPathA(sizeof(root), root) != 0);
    TEST_ASSERT_TRUE(GetTempFileNameA(root, "dbd", 0, temp) != 0);
    TEST_ASSERT_TRUE(DeleteFileA(temp) != 0);
    TEST_ASSERT_EQUAL_INT(0, test_mkdir(temp));
  }
#else
  strcpy(temp, "/tmp/tbamud-db-diag-XXXXXX");
  TEST_ASSERT_NOT_NULL(mkdtemp(temp));
#endif
  TEST_ASSERT_EQUAL_INT(0, test_chdir(temp));
  TEST_ASSERT_EQUAL_INT(0, test_mkdir("world"));
  TEST_ASSERT_EQUAL_INT(0, test_mkdir("world/wld"));

  memset(&zone, 0, sizeof(zone));
  zone.number = 30;
  zone.bot = 3000;
  zone.top = 3001;

  memset(rooms, 0, sizeof(rooms));
  rooms[0].number = 3000;
  rooms[0].zone = 0;
  rooms[0].name = "Start";
  rooms[0].description = "A room.\n";
  rooms[1].number = 3001;
  rooms[1].zone = 0;
  rooms[1].name = "Target";
  rooms[1].description = "Another room.\n";

  zone_table = &zone;
  top_of_zone_table = 0;
  world = rooms;
  top_of_world = 1;
  CONFIG_DIAGONAL_DIRS = NO;

  fp = fopen("exit_d7.txt", "wb");
  TEST_ASSERT_NOT_NULL(fp);
  fputs("A diagonal path.\n~\ngate~\n1 3005 3001\n", fp);
  fclose(fp);

  fp = fopen("exit_d7.txt", "r");
  TEST_ASSERT_NOT_NULL(fp);
  setup_dir(fp, 0, NORTHEAST);
  fclose(fp);

  TEST_ASSERT_NOT_NULL(world[0].dir_option[NORTHEAST]);
  TEST_ASSERT_EQUAL_INT(1, logged_with("Diagonal direction disabled"));
  TEST_ASSERT_EQUAL_UINT16(3001, world[0].dir_option[NORTHEAST]->to_room);

  renum_world();
  TEST_ASSERT_EQUAL_UINT16(1, world[0].dir_option[NORTHEAST]->to_room);

  TEST_ASSERT_TRUE(save_rooms(0));

  fp = fopen("world/wld/30.wld", "rb");
  TEST_ASSERT_NOT_NULL(fp);
  length = fread(saved, 1, sizeof(saved) - 1, fp);
  TEST_ASSERT_EQUAL_INT(EOF, fgetc(fp));
  TEST_ASSERT_EQUAL_INT(0, ferror(fp));
  fclose(fp);
  saved[length] = '\0';

  strip_cr(saved);
  TEST_ASSERT_NOT_NULL(strstr(saved, "D7\nA diagonal path.\n~\ngate~\n1 3005 3001\n"));

  free(world[0].dir_option[NORTHEAST]->general_description);
  free(world[0].dir_option[NORTHEAST]->keyword);
  free(world[0].dir_option[NORTHEAST]);
  world[0].dir_option[NORTHEAST] = NULL;
  free_save_list();
  save_list = NULL;
  world = NULL;
  top_of_world = 0;
  zone_table = NULL;
  top_of_zone_table = 0;

  remove("exit_d7.txt");
  remove("world/wld/30.wld");
  remove("world/wld/30.new");
  test_rmdir("world/wld");
  test_rmdir("world");
  TEST_ASSERT_EQUAL_INT(0, test_chdir(cwd));
  TEST_ASSERT_EQUAL_INT(0, test_rmdir(temp));
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_asciiflag_conv_reads_each_letter_sprintascii_writes_as_its_bit);
  RUN_TEST(test_asciiflag_conv_reads_F_as_bit_31_alone);
  RUN_TEST(test_asciiflag_conv_reads_numeric_fields_as_numbers);
  RUN_TEST(test_asciiflag_conv_reports_and_ignores_letters_past_F);
  RUN_TEST(test_asciiflag_conv_aff_reads_each_letter_one_bit_up);
  RUN_TEST(test_asciiflag_conv_aff_reads_E_as_bit_31_and_ignores_F);
  RUN_TEST(test_check_bitvector_names_passes_known_bits);
  RUN_TEST(test_check_bitvector_names_reports_only_the_unknown_bit);
  RUN_TEST(test_check_bitvector_names_reports_bit_31_once);
  RUN_TEST(test_check_bitvector_names_passes_a_fully_named_word);
  RUN_TEST(test_check_bitvector_names_handles_zero_known_bits);
  RUN_TEST(test_check_bitvector_names_validates_second_word_against_absolute_bits);
  RUN_TEST(test_autowiz_matches_db_flag_reader_and_keeps_wizard_with_G_flag);
  RUN_TEST(test_setup_dir_and_save_rooms_preserve_diagonal_exit_when_diagonals_disabled);
  return UNITY_END();
}
