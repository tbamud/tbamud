/* Regression tests for do_areas() output buffer growth in act.informative.c. */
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

static char *paged = NULL;
static char direct[1024];

size_t send_to_char(struct char_data *ch, const char *messg, ...)
{
  size_t len = strlen(direct);
  va_list args;

  (void)ch;
  va_start(args, messg);
  vsnprintf(direct + len, sizeof(direct) - len, messg, args);
  va_end(args);
  return strlen(direct) - len;
}

void page_string(struct descriptor_data *d, char *str, int keep_internal)
{
  (void)d;
  (void)keep_internal;
  free(paged);
  paged = strdup(str);
  TEST_ASSERT_NOT_NULL(paged);
}

#define LARGE_ZONE_COUNT 1200

static struct zone_data *zones = NULL;
static char **zone_names = NULL;
static int num_zones = 0;
static struct char_data viewer;
static struct player_special_data viewer_specials;

static void free_test_zones(void)
{
  int i;

  if (zone_names) {
    for (i = 0; i < num_zones; i++)
      free(zone_names[i]);
    free(zone_names);
    zone_names = NULL;
  }
  free(zones);
  zones = NULL;
  num_zones = 0;
  zone_table = NULL;
  top_of_zone_table = -1;
}

void setUp(void)
{
  logfile = stderr;
  free(paged);
  paged = NULL;
  memset(direct, 0, sizeof(direct));
  free_test_zones();

  memset(&viewer, 0, sizeof(viewer));
  memset(&viewer_specials, 0, sizeof(viewer_specials));
  viewer.player_specials = &viewer_specials;
  SET_BIT_AR(PRF_FLAGS(&viewer), PRF_COLOR_1);
}

void tearDown(void)
{
  free(paged);
  paged = NULL;
  free_test_zones();
}

static void init_uniform_zones(int count, int min_level, int max_level)
{
  int i;

  zones = (struct zone_data *)calloc((size_t)count, sizeof(struct zone_data));
  zone_names = (char **)calloc((size_t)count, sizeof(char *));
  TEST_ASSERT_NOT_NULL(zones);
  TEST_ASSERT_NOT_NULL(zone_names);
  num_zones = count;

  for (i = 0; i < count; i++) {
    char tmp[64];

    snprintf(tmp, sizeof(tmp), "Custom Zone %04d", i + 1);
    zone_names[i] = strdup(tmp);
    TEST_ASSERT_NOT_NULL(zone_names[i]);
    zones[i].number = i + 1;
    zones[i].name = zone_names[i];
    zones[i].min_level = min_level;
    zones[i].max_level = max_level;
    SET_BIT_AR(zones[i].zone_flags, ZONE_GRID);
  }

  zone_table = zones;
  top_of_zone_table = count - 1;
}

static void run_areas(const char *arg)
{
  char buf[MAX_INPUT_LENGTH];

  free(paged);
  paged = NULL;
  memset(direct, 0, sizeof(direct));
  snprintf(buf, sizeof(buf), "%s", arg);
  do_areas(&viewer, buf, 0, 0);
}

static void test_large_area_list_exceeds_max_string_length_without_truncation(void)
{
  init_uniform_zones(LARGE_ZONE_COUNT, 1, 20);

  run_areas("");
  TEST_ASSERT_NOT_NULL(paged);
  TEST_ASSERT_TRUE(strlen(paged) > MAX_STRING_LENGTH);
  TEST_ASSERT_NOT_NULL(strstr(paged, "Checking all areas."));
  TEST_ASSERT_NOT_NULL(strstr(paged, "Custom Zone 0001"));
  TEST_ASSERT_NOT_NULL(strstr(paged, "Custom Zone 1200"));
  TEST_ASSERT_NOT_NULL(strstr(paged, KYEL "1200" KNRM " areas found."));
}

static void test_large_overlapping_area_list_includes_overlap_legend(void)
{
  const char *footer;
  const char *legend;

  init_uniform_zones(LARGE_ZONE_COUNT, 5, 25);

  run_areas("1-10");
  TEST_ASSERT_NOT_NULL(paged);
  TEST_ASSERT_TRUE(strlen(paged) > MAX_STRING_LENGTH);
  TEST_ASSERT_NOT_NULL(strstr(paged, KRED "Custom Zone 0001"));
  TEST_ASSERT_NOT_NULL(strstr(paged, KRED "Custom Zone 1200"));

  footer = strstr(paged, KYEL "1200" KNRM " areas found.");
  legend = strstr(paged, "may have some creatures outside the specified range");
  TEST_ASSERT_NOT_NULL(footer);
  TEST_ASSERT_NOT_NULL(legend);
  TEST_ASSERT_TRUE(legend > footer);
}

static void test_empty_result_sends_no_areas_found_without_paging(void)
{
  init_uniform_zones(1, 20, 30);

  run_areas("1-5");
  TEST_ASSERT_NULL(paged);
  TEST_ASSERT_NOT_NULL(strstr(direct, "No areas found."));
}

static void test_long_zone_name_triggers_multi_doubling_growth(void)
{
  const size_t name_len = 10000;
  char *long_name;

  zones = (struct zone_data *)calloc(1, sizeof(struct zone_data));
  zone_names = (char **)calloc(1, sizeof(char *));
  long_name = (char *)malloc(name_len + 1);
  TEST_ASSERT_NOT_NULL(zones);
  TEST_ASSERT_NOT_NULL(zone_names);
  TEST_ASSERT_NOT_NULL(long_name);

  memset(long_name, 'A', name_len);
  long_name[0] = 'S';
  long_name[name_len - 1] = 'E';
  long_name[name_len] = '\0';

  zone_names[0] = long_name;
  num_zones = 1;
  zones[0].number = 1;
  zones[0].name = long_name;
  zones[0].min_level = 1;
  zones[0].max_level = 10;
  SET_BIT_AR(zones[0].zone_flags, ZONE_GRID);
  zone_table = zones;
  top_of_zone_table = 0;

  run_areas("1-10");
  TEST_ASSERT_NOT_NULL(paged);
  TEST_ASSERT_TRUE(strlen(paged) > name_len);
  TEST_ASSERT_NOT_NULL(strstr(paged, long_name));
  TEST_ASSERT_NOT_NULL(strstr(paged, KYEL "1" KNRM " area found."));
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_large_area_list_exceeds_max_string_length_without_truncation);
  RUN_TEST(test_large_overlapping_area_list_includes_overlap_legend);
  RUN_TEST(test_empty_result_sends_no_areas_found_without_paging);
  RUN_TEST(test_long_zone_name_triggers_multi_doubling_growth);
  return UNITY_END();
}
