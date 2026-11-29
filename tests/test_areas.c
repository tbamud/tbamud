/* Regression tests for do_areas() level-range filtering in act.informative.c. */
#include <stdarg.h>
#include <stdio.h>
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

/* Capture output sent via both send_to_char() and page_string(). */
static char shown[MAX_STRING_LENGTH * 2];

size_t send_to_char(struct char_data *ch, const char *messg, ...)
{
  size_t len = strlen(shown);
  va_list args;

  (void)ch;
  va_start(args, messg);
  vsnprintf(shown + len, sizeof(shown) - len, messg, args);
  va_end(args);
  return strlen(shown) - len;
}

void page_string(struct descriptor_data *d, char *str, int keep_internal)
{
  size_t len = strlen(shown);

  (void)d;
  (void)keep_internal;
  snprintf(shown + len, sizeof(shown) - len, "%s", str);
}

#define MAX_TEST_ZONES 16

static struct zone_data zones[MAX_TEST_ZONES];
static int num_zones;
static struct char_data viewer;
static struct player_special_data viewer_specials;

void setUp(void)
{
  logfile = stderr;
  memset(shown, 0, sizeof(shown));
  memset(zones, 0, sizeof(zones));
  num_zones = 0;
  zone_table = zones;
  top_of_zone_table = -1;

  memset(&viewer, 0, sizeof(viewer));
  memset(&viewer_specials, 0, sizeof(viewer_specials));
  viewer.player_specials = &viewer_specials;
  SET_BIT_AR(PRF_FLAGS(&viewer), PRF_COLOR_1);
}

void tearDown(void) {}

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

  memset(shown, 0, sizeof(shown));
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
  return UNITY_END();
}
