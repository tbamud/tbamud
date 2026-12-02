/* Regression tests for do_areas() filtering and output buffering in act.informative.c. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "unity.h"

#include "conf.h"
#include "sysdep.h"
#include "structs.h"
#include "utils.h"
#include "comm.h"
#include "interpreter.h"
#include "db.h"
#include "screen.h"
#include "act.h"

/* db.c is not linked. */
struct zone_data *zone_table = NULL;
zone_rnum top_of_zone_table = -1;

/* interpreter.c is not linked (avoiding cmd_info[] pulling unrelated do_*
 * handlers in under ASan). */
char *one_argument(char *argument, char *first_arg)
{
  if (!argument) {
    *first_arg = '\0';
    return NULL;
  }
  while (*argument && isspace((unsigned char)*argument))
    argument++;
  while (*argument && !isspace((unsigned char)*argument)) {
    *first_arg++ = LOWER(*argument);
    argument++;
  }
  *first_arg = '\0';
  return argument;
}

/* Capture output sent via both send_to_char() and page_string() into a
 * growable buffer so listings larger than MAX_STRING_LENGTH are preserved. */
static char *shown = NULL;
static size_t shown_len = 0;
static size_t shown_cap = 0;

static void reset_shown(void)
{
  if (!shown) {
    shown_cap = 4096;
    shown = (char *)malloc(shown_cap);
    TEST_ASSERT_NOT_NULL(shown);
  }
  shown[0] = '\0';
  shown_len = 0;
}

static void append_shown(const char *str, size_t len)
{
  if (shown_len + len + 1 > shown_cap) {
    size_t new_cap = shown_cap ? shown_cap : 4096;

    while (new_cap < shown_len + len + 1)
      new_cap *= 2;
    shown = (char *)realloc(shown, new_cap);
    TEST_ASSERT_NOT_NULL(shown);
    shown_cap = new_cap;
  }
  memcpy(shown + shown_len, str, len);
  shown_len += len;
  shown[shown_len] = '\0';
}

size_t send_to_char(struct char_data *ch, const char *messg, ...)
{
  char tmp[MAX_INPUT_LENGTH];
  va_list args;
  int n;

  (void)ch;
  va_start(args, messg);
  n = vsnprintf(tmp, sizeof(tmp), messg, args);
  va_end(args);
  if (n > 0) {
    size_t copy_len = (size_t)n < sizeof(tmp) ? (size_t)n : sizeof(tmp) - 1;
    append_shown(tmp, copy_len);
    return copy_len;
  }
  return 0;
}

void page_string(struct descriptor_data *d, char *str, int keep_internal)
{
  (void)d;
  /* do_areas() frees its output buffer right after paging, so the pager must
   * copy the string internally rather than keep a pointer to freed memory. */
  TEST_ASSERT_EQUAL_INT(TRUE, keep_internal);
  append_shown(str, strlen(str));
}

#define MAX_TEST_ZONES 16
#define LARGE_ZONE_COUNT 1200

static struct zone_data zones[MAX_TEST_ZONES];
static int num_zones;
static struct zone_data *heap_zones = NULL;
static char **heap_zone_names = NULL;
static int heap_zone_count = 0;
static struct char_data viewer;
static struct player_special_data viewer_specials;

static void free_heap_zones(void)
{
  int i;

  if (heap_zone_names) {
    for (i = 0; i < heap_zone_count; i++)
      free(heap_zone_names[i]);
    free(heap_zone_names);
    heap_zone_names = NULL;
  }
  free(heap_zones);
  heap_zones = NULL;
  heap_zone_count = 0;
}

void setUp(void)
{
  logfile = stderr;
  reset_shown();
  free_heap_zones();
  memset(zones, 0, sizeof(zones));
  num_zones = 0;
  zone_table = zones;
  top_of_zone_table = -1;

  memset(&viewer, 0, sizeof(viewer));
  memset(&viewer_specials, 0, sizeof(viewer_specials));
  viewer.player_specials = &viewer_specials;
  SET_BIT_AR(PRF_FLAGS(&viewer), PRF_COLOR_1);
}

void tearDown(void)
{
  free_heap_zones();
  free(shown);
  shown = NULL;
  shown_len = 0;
  shown_cap = 0;
}

static void init_uniform_zones(int count, int min_level, int max_level)
{
  int i;

  free_heap_zones();
  heap_zones = (struct zone_data *)calloc((size_t)count, sizeof(struct zone_data));
  heap_zone_names = (char **)calloc((size_t)count, sizeof(char *));
  TEST_ASSERT_NOT_NULL(heap_zones);
  TEST_ASSERT_NOT_NULL(heap_zone_names);
  heap_zone_count = count;

  for (i = 0; i < count; i++) {
    char tmp[64];

    snprintf(tmp, sizeof(tmp), "Custom Zone %04d", i + 1);
    heap_zone_names[i] = strdup(tmp);
    TEST_ASSERT_NOT_NULL(heap_zone_names[i]);
    heap_zones[i].number = i + 1;
    heap_zones[i].name = heap_zone_names[i];
    heap_zones[i].min_level = min_level;
    heap_zones[i].max_level = max_level;
    SET_BIT_AR(heap_zones[i].zone_flags, ZONE_GRID);
  }

  zone_table = heap_zones;
  top_of_zone_table = count - 1;
}

static void add_zone(const char *name, int min_level, int max_level, bool on_grid)
{
  struct zone_data *z;

  TEST_ASSERT_TRUE_MESSAGE(num_zones < MAX_TEST_ZONES, "MAX_TEST_ZONES is too small");
  z = &zones[num_zones];
  z->number = num_zones + 1;
  z->name = (char *)name;
  z->min_level = min_level;
  z->max_level = max_level;
  if (on_grid)
    SET_BIT_AR(z->zone_flags, ZONE_GRID);
  top_of_zone_table = num_zones;
  num_zones++;
}

static void run_areas(const char *arg)
{
  char buf[MAX_INPUT_LENGTH];

  reset_shown();
  snprintf(buf, sizeof(buf), "%s", arg);
  do_areas(&viewer, buf, 0, 0);
}

static bool zone_shown(const char *name)
{
  return strstr(shown, name) != NULL;
}

static bool zone_shown_in_color(const char *name, const char *color)
{
  char needle[128];

  snprintf(needle, sizeof(needle), "%s%s", color, name);
  return strstr(shown, needle) != NULL;
}

static bool overlap_legend_shown(void)
{
  return strstr(shown, "may have some creatures outside the specified range") != NULL;
}

static void test_range_includes_strictly_contained_zone_in_cyan(void)
{
  add_zone("Dollhouse", 5, 10, TRUE);

  run_areas("1-20");
  TEST_ASSERT_TRUE(zone_shown_in_color("Dollhouse", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());

  /* Reversed range arguments swap lo/hi before filtering. */
  run_areas("20-1");
  TEST_ASSERT_TRUE(zone_shown_in_color("Dollhouse", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());
}

static void test_range_includes_boundary_touching_contained_zones_in_cyan(void)
{
  add_zone("Low Edge", 1, 10, TRUE);
  add_zone("High Edge", 10, 20, TRUE);
  add_zone("Single Level", 5, 5, TRUE);

  run_areas("1-20");
  TEST_ASSERT_TRUE(zone_shown_in_color("Low Edge", KCYN));
  TEST_ASSERT_TRUE(zone_shown_in_color("High Edge", KCYN));
  TEST_ASSERT_TRUE(zone_shown_in_color("Single Level", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());
}

static void test_range_within_larger_zone_shown_in_cyan(void)
{
  add_zone("Vast Realm", 1, 20, TRUE);

  run_areas("5-10");
  TEST_ASSERT_TRUE(zone_shown_in_color("Vast Realm", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());

  run_areas("10-20");
  TEST_ASSERT_TRUE(zone_shown_in_color("Vast Realm", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());

  run_areas("5-5");
  TEST_ASSERT_TRUE(zone_shown_in_color("Vast Realm", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());
}

static void test_partial_overlaps_shown_in_red_with_legend(void)
{
  add_zone("Low Overlap", 1, 10, TRUE);
  add_zone("High Overlap", 15, 25, TRUE);

  /* 5-20 overlaps Low Overlap from above (levels 1-4 outside) and
   * High Overlap from below (levels 21-25 outside). */
  run_areas("5-20");
  TEST_ASSERT_TRUE(zone_shown_in_color("Low Overlap", KRED));
  TEST_ASSERT_TRUE(zone_shown_in_color("High Overlap", KRED));
  TEST_ASSERT_TRUE(overlap_legend_shown());
}

static void test_disjoint_ranges_excluded(void)
{
  add_zone("Mid Zone", 5, 10, TRUE);

  run_areas("1-4");
  TEST_ASSERT_FALSE(zone_shown("Mid Zone"));
  TEST_ASSERT_NOT_NULL(strstr(shown, "No areas found."));

  run_areas("11-20");
  TEST_ASSERT_FALSE(zone_shown("Mid Zone"));
  TEST_ASSERT_NOT_NULL(strstr(shown, "No areas found."));
}

static void test_upper_bounded_only_zone_contained_in_zero_based_range(void)
{
  add_zone("Starter Cap", -1, 10, TRUE);

  /* "-20" and "0-20" parse as 0..20, which completely contains "Up to level 10". */
  run_areas("-20");
  TEST_ASSERT_TRUE(zone_shown_in_color("Starter Cap", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());

  run_areas("0-20");
  TEST_ASSERT_TRUE(zone_shown_in_color("Starter Cap", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());

  /* Starting at 1 omits level 0, so the zone partially overlaps and renders red. */
  run_areas("1-20");
  TEST_ASSERT_TRUE(zone_shown_in_color("Starter Cap", KRED));
  TEST_ASSERT_TRUE(overlap_legend_shown());

  run_areas("11-20");
  TEST_ASSERT_FALSE(zone_shown("Starter Cap"));
  TEST_ASSERT_NOT_NULL(strstr(shown, "No areas found."));
}

static void test_lower_bounded_only_zone_respects_range_bounds(void)
{
  add_zone("Endgame", 20, -1, TRUE);

  run_areas("1-10");
  TEST_ASSERT_FALSE(zone_shown("Endgame"));
  TEST_ASSERT_NOT_NULL(strstr(shown, "No areas found."));

  run_areas("10-30");
  TEST_ASSERT_TRUE(zone_shown_in_color("Endgame", KRED));
  TEST_ASSERT_TRUE(overlap_legend_shown());

  run_areas("20-30");
  TEST_ASSERT_TRUE(zone_shown_in_color("Endgame", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());

  run_areas("25-");
  TEST_ASSERT_TRUE(zone_shown_in_color("Endgame", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());
}

static void test_unbounded_all_levels_zone_always_shown_in_cyan(void)
{
  add_zone("Crossroads", -1, -1, TRUE);

  run_areas("");
  TEST_ASSERT_TRUE(zone_shown_in_color("Crossroads", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());

  run_areas("10");
  TEST_ASSERT_TRUE(zone_shown_in_color("Crossroads", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());

  run_areas("1-20");
  TEST_ASSERT_TRUE(zone_shown_in_color("Crossroads", KCYN));
  TEST_ASSERT_FALSE(overlap_legend_shown());
}

static void test_inverted_zone_bounds_do_not_match_ranges(void)
{
  add_zone("Inverted High", 20, 10, TRUE);
  add_zone("Inverted Zero", 20, 0, TRUE);

  run_areas("12-15");
  TEST_ASSERT_FALSE(zone_shown("Inverted High"));
  TEST_ASSERT_FALSE(zone_shown("Inverted Zero"));
  TEST_ASSERT_NOT_NULL(strstr(shown, "No areas found."));

  run_areas("1-5");
  TEST_ASSERT_FALSE(zone_shown("Inverted High"));
  TEST_ASSERT_FALSE(zone_shown("Inverted Zero"));
  TEST_ASSERT_NOT_NULL(strstr(shown, "No areas found."));

  run_areas("1-30");
  TEST_ASSERT_FALSE(zone_shown("Inverted High"));
  TEST_ASSERT_FALSE(zone_shown("Inverted Zero"));
  TEST_ASSERT_NOT_NULL(strstr(shown, "No areas found."));
}

static void test_off_grid_zone_is_hidden(void)
{
  add_zone("Hidden Workshop", 5, 10, FALSE);

  run_areas("");
  TEST_ASSERT_FALSE(zone_shown("Hidden Workshop"));
  TEST_ASSERT_NOT_NULL(strstr(shown, "No areas found."));

  run_areas("1-20");
  TEST_ASSERT_FALSE(zone_shown("Hidden Workshop"));
  TEST_ASSERT_NOT_NULL(strstr(shown, "No areas found."));
}

static void test_single_level_query(void)
{
  add_zone("Mid Zone", 5, 10, TRUE);
  add_zone("Starter Cap", -1, 10, TRUE);
  add_zone("Endgame", 20, -1, TRUE);
  add_zone("Inverted", 20, 10, TRUE);

  run_areas("7");
  TEST_ASSERT_TRUE(zone_shown_in_color("Mid Zone", KCYN));
  TEST_ASSERT_TRUE(zone_shown_in_color("Starter Cap", KCYN));
  TEST_ASSERT_FALSE(zone_shown("Endgame"));
  TEST_ASSERT_FALSE(zone_shown("Inverted"));
  TEST_ASSERT_FALSE(overlap_legend_shown());
}

/* Verify that complete rows 1..count (including padding, level range, and
 * CRLF) appear consecutively in order immediately after the header line,
 * followed directly by the expected count footer. */
static const char *assert_numbered_zones_in_order(int count, const char *color,
                                                  const char *level_text)
{
  const char *cursor = strstr(shown, "\r\n");
  char zone_name[32];
  char expected[128];
  int i;

  TEST_ASSERT_NOT_NULL(cursor);
  cursor += 2;

  for (i = 1; i <= count; i++) {
    int n;

    snprintf(zone_name, sizeof(zone_name), "Custom Zone %04d", i);
    n = snprintf(expected, sizeof(expected), "\tn(%3d) %s%-30s\tn \tc%s\tn\r\n",
                 i, color, zone_name, level_text);

    TEST_ASSERT_TRUE(n > 0 && (size_t)n < sizeof(expected));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, strncmp(cursor, expected, (size_t)n), expected);
    cursor += (size_t)n;
  }

  snprintf(expected, sizeof(expected), "%s%d%s area%s found.\r\n",
           KYEL, count, KNRM, count == 1 ? "" : "s");
  TEST_ASSERT_EQUAL_INT(0, strncmp(cursor, expected, strlen(expected)));
  return cursor + strlen(expected);
}

static void test_large_area_list_exceeds_max_string_length_without_truncation(void)
{
  const char *after_footer;

  init_uniform_zones(LARGE_ZONE_COUNT, 1, 20);

  run_areas("");
  TEST_ASSERT_TRUE(shown_len > MAX_STRING_LENGTH);
  TEST_ASSERT_NOT_NULL(strstr(shown, "Checking all areas.\r\n"));
  after_footer = assert_numbered_zones_in_order(LARGE_ZONE_COUNT, KCYN, "Levels 1 to 20");
  TEST_ASSERT_EQUAL_STRING("", after_footer);
  TEST_ASSERT_FALSE(overlap_legend_shown());
}

static void test_large_overlapping_area_list_includes_overlap_legend(void)
{
  const char *after_footer;

  init_uniform_zones(LARGE_ZONE_COUNT, 5, 25);

  run_areas("1-10");
  TEST_ASSERT_TRUE(shown_len > MAX_STRING_LENGTH);
  after_footer = assert_numbered_zones_in_order(LARGE_ZONE_COUNT, KRED, "Levels 5 to 25");
  TEST_ASSERT_NOT_NULL(strstr(after_footer, "may have some creatures outside the specified range"));
}

/* Deliberately uses a synthetic name larger than zedit/load_zones allow so a
 * single append forces multiple buffer doublings and exceeds MAX_STRING_LENGTH. */
static void test_long_zone_name_exceeds_max_string_length_without_truncation(void)
{
  const size_t name_len = MAX_STRING_LENGTH + 1000;
  char *long_name;

  free_heap_zones();
  heap_zones = (struct zone_data *)calloc(1, sizeof(struct zone_data));
  heap_zone_names = (char **)calloc(1, sizeof(char *));
  long_name = (char *)malloc(name_len + 1);
  TEST_ASSERT_NOT_NULL(heap_zones);
  TEST_ASSERT_NOT_NULL(heap_zone_names);
  TEST_ASSERT_NOT_NULL(long_name);

  memset(long_name, 'A', name_len);
  long_name[0] = 'S';
  long_name[name_len - 1] = 'E';
  long_name[name_len] = '\0';

  heap_zone_names[0] = long_name;
  heap_zone_count = 1;
  heap_zones[0].number = 1;
  heap_zones[0].name = long_name;
  heap_zones[0].min_level = 1;
  heap_zones[0].max_level = 10;
  SET_BIT_AR(heap_zones[0].zone_flags, ZONE_GRID);
  zone_table = heap_zones;
  top_of_zone_table = 0;

  run_areas("1-10");
  TEST_ASSERT_TRUE(shown_len > name_len);
  TEST_ASSERT_NOT_NULL(strstr(shown, long_name));
  TEST_ASSERT_NOT_NULL(strstr(shown, KYEL "1" KNRM " area found."));
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_range_includes_strictly_contained_zone_in_cyan);
  RUN_TEST(test_range_includes_boundary_touching_contained_zones_in_cyan);
  RUN_TEST(test_range_within_larger_zone_shown_in_cyan);
  RUN_TEST(test_partial_overlaps_shown_in_red_with_legend);
  RUN_TEST(test_disjoint_ranges_excluded);
  RUN_TEST(test_upper_bounded_only_zone_contained_in_zero_based_range);
  RUN_TEST(test_lower_bounded_only_zone_respects_range_bounds);
  RUN_TEST(test_unbounded_all_levels_zone_always_shown_in_cyan);
  RUN_TEST(test_inverted_zone_bounds_do_not_match_ranges);
  RUN_TEST(test_off_grid_zone_is_hidden);
  RUN_TEST(test_single_level_query);
  RUN_TEST(test_large_area_list_exceeds_max_string_length_without_truncation);
  RUN_TEST(test_large_overlapping_area_list_includes_overlap_legend);
  RUN_TEST(test_long_zone_name_exceeds_max_string_length_without_truncation);
  return UNITY_END();
}
