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

extern bitvector_t autowiz_asciiflag_conv(char *flag);
extern int autowiz_render_index(const char *index_contents, char *out, size_t out_size);

void parse_at(char *str)
{
  (void)str;
}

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

void mudlog(int type, int level, int file, const char *format, ...)
{
  va_list args;

  (void)type;
  (void)level;
  (void)file;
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
 * diagonal exits in memory so saving the zone later does not strip D6-D9
 * blocks from disk. */
void test_setup_dir_retains_diagonal_exit_when_diagonals_disabled(void)
{
  struct room_data rooms[1];
  FILE *fp;

  memset(rooms, 0, sizeof(rooms));
  rooms[0].number = 3000;
  world = rooms;
  top_of_world = 0;
  CONFIG_DIAGONAL_DIRS = NO;

  fp = tmpfile();
  TEST_ASSERT_NOT_NULL(fp);
  fputs("A diagonal path.\n~\ngate~\n1 3005 3001\n", fp);
  rewind(fp);

  setup_dir(fp, 0, NORTHEAST);
  fclose(fp);

  TEST_ASSERT_NOT_NULL(world[0].dir_option[NORTHEAST]);
  TEST_ASSERT_EQUAL_INT(1, logged_with("Diagonal direction disabled"));
  TEST_ASSERT_EQUAL_STRING("A diagonal path.\r\n", world[0].dir_option[NORTHEAST]->general_description);
  TEST_ASSERT_EQUAL_STRING("gate", world[0].dir_option[NORTHEAST]->keyword);
  TEST_ASSERT_EQUAL_INT(EX_ISDOOR, world[0].dir_option[NORTHEAST]->exit_info);
  TEST_ASSERT_EQUAL_UINT16(3005, world[0].dir_option[NORTHEAST]->key);
  TEST_ASSERT_EQUAL_UINT16(3001, world[0].dir_option[NORTHEAST]->to_room);

  free(world[0].dir_option[NORTHEAST]->general_description);
  free(world[0].dir_option[NORTHEAST]->keyword);
  free(world[0].dir_option[NORTHEAST]);
  world[0].dir_option[NORTHEAST] = NULL;
  world = NULL;
  top_of_world = 0;
}

/* On a boot with diagonals disabled, reset_zone_door() must validate against
 * NUM_OF_DIRS so lock resets on retained diagonal doors still apply and stay
 * 'D' (rather than turning into '*' and being dropped by save_zone()). */
void test_reset_zone_door_preserves_and_locks_disabled_diagonal_door(void)
{
  struct zone_data zone;
  struct reset_com cmds[4];
  struct room_data rooms[1];
  struct room_direction_data ne_exit;

  memset(&zone, 0, sizeof(zone));
  memset(cmds, 0, sizeof(cmds));
  memset(rooms, 0, sizeof(rooms));
  memset(&ne_exit, 0, sizeof(ne_exit));

  zone.number = 30;
  zone.cmd = cmds;
  rooms[0].number = 3000;
  ne_exit.exit_info = EX_ISDOOR;
  rooms[0].dir_option[NORTHEAST] = &ne_exit;

  /* Valid D7 lock reset, missing D6 door, out-of-range dir, sentinel. */
  cmds[0].command = 'D'; cmds[0].arg1 = 0; cmds[0].arg2 = NORTHEAST; cmds[0].arg3 = 2; cmds[0].line = 1;
  cmds[1].command = 'D'; cmds[1].arg1 = 0; cmds[1].arg2 = NORTHWEST; cmds[1].arg3 = 2; cmds[1].line = 2;
  cmds[2].command = 'D'; cmds[2].arg1 = 0; cmds[2].arg2 = NUM_OF_DIRS; cmds[2].arg3 = 2; cmds[2].line = 3;
  cmds[3].command = 'S';

  zone_table = &zone;
  top_of_zone_table = 0;
  world = rooms;
  top_of_world = 0;
  CONFIG_DIAGONAL_DIRS = NO;

  reset_zone_door(0, 0);
  TEST_ASSERT_EQUAL_CHAR('D', cmds[0].command);
  TEST_ASSERT_TRUE(IS_SET(ne_exit.exit_info, EX_CLOSED));
  TEST_ASSERT_TRUE(IS_SET(ne_exit.exit_info, EX_LOCKED));
  TEST_ASSERT_EQUAL_INT(0, log_count);

  /* Re-enabling diagonals exposes the already-locked door and intact reset. */
  CONFIG_DIAGONAL_DIRS = YES;
  TEST_ASSERT_EQUAL_CHAR('D', cmds[0].command);
  TEST_ASSERT_TRUE(IS_SET(ne_exit.exit_info, EX_LOCKED));

  /* Missing doors and out-of-range directions are still disabled to '*'. */
  CONFIG_DIAGONAL_DIRS = NO;
  reset_zone_door(0, 1);
  TEST_ASSERT_EQUAL_CHAR('*', cmds[1].command);
  reset_zone_door(0, 2);
  TEST_ASSERT_EQUAL_CHAR('*', cmds[2].command);
  TEST_ASSERT_EQUAL_INT(2, logged_with("door does not exist"));

  world = NULL;
  top_of_world = 0;
  zone_table = NULL;
  top_of_zone_table = 0;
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
  RUN_TEST(test_setup_dir_retains_diagonal_exit_when_diagonals_disabled);
  RUN_TEST(test_reset_zone_door_preserves_and_locks_disabled_diagonal_door);
  return UNITY_END();
}
