/* Regression tests verifying that diagonal exits retained in memory while
 * CONFIG_DIAGONAL_DIRS is disabled remain inaccessible to explicit door
 * commands, directional look, and ASCII map traversal. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "unity.h"

#include "../src/asciimap.c"
#include "act.h"

static struct room_data rooms[3];
static struct room_direction_data ne_exit, sw_exit;
static struct char_data actor;
static struct player_special_data actor_specials;
static struct descriptor_data actor_desc;
static char output_buf[4096];

struct zone_data *zone_table = NULL;
struct index_data **trig_index = NULL;

int door_mtrigger(struct char_data *actor_ch, int subcmd, int dir)
{
  (void)actor_ch;
  (void)subcmd;
  (void)dir;
  return 1;
}

int door_wtrigger(struct char_data *actor_ch, int subcmd, int dir)
{
  (void)actor_ch;
  (void)subcmd;
  (void)dir;
  return 1;
}

size_t send_to_char(struct char_data *ch, const char *messg, ...)
{
  va_list args;
  size_t len = strlen(output_buf);
  int wrote;

  (void)ch;
  va_start(args, messg);
  wrote = vsnprintf(output_buf + len, sizeof(output_buf) - len, messg, args);
  va_end(args);
  return wrote > 0 ? (size_t)wrote : 0;
}

void setUp(void)
{
  memset(rooms, 0, sizeof(rooms));
  memset(&ne_exit, 0, sizeof(ne_exit));
  memset(&sw_exit, 0, sizeof(sw_exit));
  memset(&actor, 0, sizeof(actor));
  memset(&actor_specials, 0, sizeof(actor_specials));
  memset(&actor_desc, 0, sizeof(actor_desc));
  output_buf[0] = '\0';

  /* Room 0 is the void; MapArea() requires to_room > 0. */
  rooms[0].number = 0;
  rooms[1].number = 3000;
  rooms[1].sector_type = SECT_CITY;
  rooms[2].number = 3001;
  rooms[2].sector_type = SECT_FOREST;

  ne_exit.general_description = "A diagonal path.\r\n";
  ne_exit.keyword = "gate";
  ne_exit.exit_info = EX_ISDOOR;
  ne_exit.key = NOTHING;
  ne_exit.to_room = 2;

  sw_exit.general_description = "Back to the square.\r\n";
  sw_exit.keyword = "gate";
  sw_exit.exit_info = EX_ISDOOR;
  sw_exit.key = NOTHING;
  sw_exit.to_room = 1;

  rooms[1].dir_option[NORTHEAST] = &ne_exit;
  rooms[2].dir_option[SOUTHWEST] = &sw_exit;

  world = rooms;
  top_of_world = 2;

  actor.player_specials = &actor_specials;
  actor.desc = &actor_desc;
  actor_desc.character = &actor;
  GET_POS(&actor) = POS_STANDING;
  GET_LEVEL(&actor) = 1;
  IN_ROOM(&actor) = 1;

  CONFIG_DIAGONAL_DIRS = NO;
  CONFIG_OK = "Okay.\r\n";
}

void tearDown(void)
{
  world = NULL;
  top_of_world = 0;
  CONFIG_DIAGONAL_DIRS = NO;
}

static void test_door_command_ignores_disabled_diagonal_exit(void)
{
  char cmd_disabled[] = "gate northeast";
  char cmd_enabled[] = "gate northeast";

  CONFIG_DIAGONAL_DIRS = NO;
  do_gen_door(&actor, cmd_disabled, 0, SCMD_CLOSE);
  TEST_ASSERT_FALSE(IS_SET(ne_exit.exit_info, EX_CLOSED));
  TEST_ASSERT_FALSE(IS_SET(sw_exit.exit_info, EX_CLOSED));
  TEST_ASSERT_NOT_NULL(strstr(output_buf, "I really don't see how you can close anything there."));

  output_buf[0] = '\0';
  CONFIG_DIAGONAL_DIRS = YES;
  do_gen_door(&actor, cmd_enabled, 0, SCMD_CLOSE);
  TEST_ASSERT_TRUE(IS_SET(ne_exit.exit_info, EX_CLOSED));
  TEST_ASSERT_TRUE(IS_SET(sw_exit.exit_info, EX_CLOSED));
}

static void test_look_in_direction_hides_disabled_diagonal_exit(void)
{
  char arg_disabled[] = "northeast";
  char arg_enabled[] = "northeast";

  SET_BIT(ne_exit.exit_info, EX_CLOSED);

  CONFIG_DIAGONAL_DIRS = NO;
  do_look(&actor, arg_disabled, 0, SCMD_LOOK);
  TEST_ASSERT_NOT_NULL(strstr(output_buf, "Nothing special there..."));
  TEST_ASSERT_NULL(strstr(output_buf, "A diagonal path."));
  TEST_ASSERT_NULL(strstr(output_buf, "gate"));

  output_buf[0] = '\0';
  CONFIG_DIAGONAL_DIRS = YES;
  do_look(&actor, arg_enabled, 0, SCMD_LOOK);
  TEST_ASSERT_NOT_NULL(strstr(output_buf, "A diagonal path."));
  TEST_ASSERT_NOT_NULL(strstr(output_buf, "The gate is closed."));
}

static void reset_map_grid(void)
{
  int x, y;

  for (x = 0; x < MAX_MAP; x++)
    for (y = 0; y < MAX_MAP; y++)
      map[x][y] = !(y % 2) ? DOOR_NONE : SECT_EMPTY;
}

static void test_map_area_hides_disabled_diagonal_exit_and_room(void)
{
  const int centre = MAX_MAP / 2;
  const int min = centre - 6;
  const int max = centre + 6;
  const int dx_door = door_offsets[NORTHEAST][0];
  const int dy_door = door_offsets[NORTHEAST][1];
  const int dx_room = offsets[NORTHEAST][0];
  const int dy_room = offsets[NORTHEAST][1];

  reset_map_grid();
  CONFIG_DIAGONAL_DIRS = NO;
  MapArea(1, &actor, centre, centre, min, max, 0, 0, FALSE);
  TEST_ASSERT_EQUAL_INT(SECT_HERE, map[centre][centre]);
  TEST_ASSERT_NOT_EQUAL_INT(DOOR_DIAGNE, map[centre + dx_door][centre + dy_door]);
  TEST_ASSERT_EQUAL_INT(SECT_EMPTY, map[centre + dx_room][centre + dy_room]);

  reset_map_grid();
  CONFIG_DIAGONAL_DIRS = YES;
  MapArea(1, &actor, centre, centre, min, max, 0, 0, FALSE);
  TEST_ASSERT_EQUAL_INT(DOOR_DIAGNE, map[centre + dx_door][centre + dy_door]);
  TEST_ASSERT_EQUAL_INT(SECT_FOREST, map[centre + dx_room][centre + dy_room]);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_door_command_ignores_disabled_diagonal_exit);
  RUN_TEST(test_look_in_direction_hides_disabled_diagonal_exit);
  RUN_TEST(test_map_area_hides_disabled_diagonal_exit_and_room);
  return UNITY_END();
}
