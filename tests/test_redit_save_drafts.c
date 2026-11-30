/* Regression coverage for redit_save_internally() updating open CON_REDIT and
 * CON_ZEDIT drafts when a new room is inserted into world[], and for
 * new_command() zero-initializing newly inserted reset_com entries. */
#include "conf.h"
#include "sysdep.h"
#include "unity.h"
#include "structs.h"
#include "utils.h"
#include "comm.h"
#include "db.h"
#include "genolc.h"
#include "genwld.h"
#include "genzon.h"
#include "oasis.h"
#include "dg_scripts.h"
#include "dg_olc.h"

#include <string.h>

struct zone_data *zone_table = NULL;
zone_rnum top_of_zone_table = 0;

/* World table lookup over the dynamically resized world[] array. */
room_rnum real_room(room_vnum vnum)
{
  room_rnum i;

  if (!world)
    return NOWHERE;

  for (i = 0; i <= top_of_world; i++)
    if (world[i].number == vnum)
      return i;

  return NOWHERE;
}

zone_rnum real_zone(zone_vnum vnum)
{
  zone_rnum i;

  if (!zone_table)
    return NOWHERE;

  for (i = 0; i <= top_of_zone_table; i++)
    if (zone_table[i].number == vnum)
      return i;

  return NOWHERE;
}

/* Minimal stubs for helpers invoked by add_room() / redit_save_internally(). */
void update_wait_events(struct room_data *to, struct room_data *from)
{
  (void)to;
  (void)from;
}

void assign_triggers(void *i, int type)
{
  (void)i;
  (void)type;
}

void extract_script(void *thing, int type)
{
  (void)thing;
  (void)type;
}

void extract_script_triggers(struct script_data *sc)
{
  (void)sc;
}

void free_proto_script(void *thing, int type)
{
  (void)thing;
  (void)type;
}

void dg_olc_script_copy(struct descriptor_data *d)
{
  OLC_SCRIPT(d) = NULL;
}

static struct room_data *make_draft_room(room_vnum vnum, zone_rnum znum)
{
  struct room_data *room;

  CREATE(room, struct room_data, 1);
  room->number = vnum;
  room->zone = znum;
  room->name = strdup("Draft Room");
  room->description = strdup("Draft description.\r\n");
  return room;
}

static struct room_direction_data *make_exit(room_rnum to_room)
{
  struct room_direction_data *dir;

  CREATE(dir, struct room_direction_data, 1);
  dir->to_room = to_room;
  dir->keyword = strdup("door");
  dir->general_description = strdup("An exit.\r\n");
  return dir;
}

static void free_test_room(struct room_data *room)
{
  int j;

  if (!room)
    return;

  free(room->name);
  free(room->description);
  for (j = 0; j < NUM_OF_DIRS; j++) {
    if (room->dir_option[j]) {
      free(room->dir_option[j]->keyword);
      free(room->dir_option[j]->general_description);
      free(room->dir_option[j]);
    }
  }
}

static void init_world_rooms(const room_vnum *vnums, int count)
{
  int i;

  CREATE(world, struct room_data, count);
  top_of_world = count - 1;
  for (i = 0; i < count; i++) {
    world[i].number = vnums[i];
    world[i].zone = 0;
    world[i].name = strdup("Existing Room");
    world[i].description = strdup("Existing description.\r\n");
  }
}

void setUp(void)
{
  extern FILE *logfile;

  logfile = stderr;
  descriptor_list = NULL;
  character_list = NULL;
  world = NULL;
  top_of_world = 0;
  r_mortal_start_room = 0;
  r_immort_start_room = 0;
  r_frozen_start_room = 0;
  memset(&config_info, 0, sizeof(config_info));

  CREATE(zone_table, struct zone_data, 1);
  top_of_zone_table = 0;
  zone_table[0].number = 1;
  zone_table[0].bot = 0;
  zone_table[0].top = 999;
  CREATE(zone_table[0].cmd, struct reset_com, 1);
  zone_table[0].cmd[0].command = 'S';
}

void tearDown(void)
{
  room_rnum i;

  if (world) {
    for (i = 0; i <= top_of_world; i++)
      free_test_room(&world[i]);
    free(world);
    world = NULL;
  }
  top_of_world = 0;

  if (zone_table) {
    free(zone_table[0].cmd);
    free(zone_table);
    zone_table = NULL;
  }
  top_of_zone_table = 0;

  descriptor_list = NULL;
  free_save_list();
  save_list = NULL;
}

static void test_add_room_updates_open_redit_draft_and_preserves_nowhere(void)
{
  const room_vnum initial[] = { 100, 200, 300 };
  struct descriptor_data saver, other;
  struct oasis_olc_data saver_olc, other_olc;
  struct room_data *saver_room, *other_room;

  init_world_rooms(initial, 3);

  memset(&saver, 0, sizeof(saver));
  memset(&other, 0, sizeof(other));
  memset(&saver_olc, 0, sizeof(saver_olc));
  memset(&other_olc, 0, sizeof(other_olc));

  saver_room = make_draft_room(NOWHERE, 0);
  saver_olc.room = saver_room;
  saver_olc.number = 150;
  saver_olc.zone_num = 0;
  saver.olc = &saver_olc;
  STATE(&saver) = CON_REDIT;

  other_room = make_draft_room(200, 0);
  other_room->dir_option[NORTH] = make_exit(0);
  other_room->dir_option[EAST] = make_exit(1);
  other_room->dir_option[SOUTH] = make_exit(2);
  other_room->dir_option[WEST] = make_exit(NOWHERE);
  other_olc.room = other_room;
  other_olc.number = 200;
  other_olc.zone_num = 0;
  other.olc = &other_olc;
  STATE(&other) = CON_REDIT;

  saver.next = &other;
  descriptor_list = &saver;

  redit_save_internally(&saver);

  TEST_ASSERT_EQUAL_UINT16(1, real_room(150));
  TEST_ASSERT_EQUAL_UINT16(0, other_room->dir_option[NORTH]->to_room);
  TEST_ASSERT_EQUAL_UINT16(2, other_room->dir_option[EAST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(3, other_room->dir_option[SOUTH]->to_room);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, other_room->dir_option[WEST]->to_room);
  TEST_ASSERT_NULL(other_room->dir_option[UP]);

  free_test_room(saver_room);
  free(saver_room);
  free_test_room(other_room);
  free(other_room);
}

static void test_add_room_preserves_zedit_door_direction_and_shifts_room_refs(void)
{
  const room_vnum initial[] = { 100, 200, 300 };
  struct descriptor_data saver, zbuilder;
  struct oasis_olc_data saver_olc, zbuilder_olc;
  struct room_data *saver_room;
  struct zone_data draft_zone;
  struct reset_com cmds[14];

  init_world_rooms(initial, 3);

  memset(&saver, 0, sizeof(saver));
  memset(&zbuilder, 0, sizeof(zbuilder));
  memset(&saver_olc, 0, sizeof(saver_olc));
  memset(&zbuilder_olc, 0, sizeof(zbuilder_olc));
  memset(&draft_zone, 0, sizeof(draft_zone));
  memset(cmds, 0, sizeof(cmds));

  /* Insert at index 0 so room_num <= every door direction (0..DIR_COUNT-1). */
  saver_room = make_draft_room(NOWHERE, 0);
  saver_olc.room = saver_room;
  saver_olc.number = 50;
  saver_olc.zone_num = 0;
  saver.olc = &saver_olc;
  STATE(&saver) = CON_REDIT;

  cmds[0].command = 'D'; cmds[0].arg1 = 0;       cmds[0].arg2 = SOUTH; cmds[0].arg3 = 1;
  cmds[1].command = 'D'; cmds[1].arg1 = 2;       cmds[1].arg2 = NORTH; cmds[1].arg3 = 2;
  cmds[2].command = 'D'; cmds[2].arg1 = NOWHERE; cmds[2].arg2 = EAST;  cmds[2].arg3 = 0;
  cmds[3].command = 'R'; cmds[3].arg1 = 1;       cmds[3].arg2 = 10;    cmds[3].arg3 = -1;
  cmds[4].command = 'R'; cmds[4].arg1 = NOWHERE; cmds[4].arg2 = 10;    cmds[4].arg3 = -1;
  cmds[5].command = 'O'; cmds[5].arg1 = 5;       cmds[5].arg2 = 1;     cmds[5].arg3 = 0;
  cmds[6].command = 'M'; cmds[6].arg1 = 6;       cmds[6].arg2 = 2;     cmds[6].arg3 = 2;
  cmds[7].command = 'T'; cmds[7].arg1 = WLD_TRIGGER; cmds[7].arg2 = 3; cmds[7].arg3 = 1;
  cmds[8].command = 'V'; cmds[8].arg1 = WLD_TRIGGER; cmds[8].arg2 = 0; cmds[8].arg3 = NOWHERE;
  cmds[9].command = 'G'; cmds[9].arg1 = 7;       cmds[9].arg2 = 1;     cmds[9].arg3 = 0;
  cmds[10].command = 'P'; cmds[10].arg1 = 8;     cmds[10].arg2 = 1;    cmds[10].arg3 = 2;
  cmds[11].command = 'E'; cmds[11].arg1 = 9;     cmds[11].arg2 = 1;    cmds[11].arg3 = 1;
  cmds[12].command = '*'; cmds[12].arg1 = 0;     cmds[12].arg2 = 0;    cmds[12].arg3 = 0;
  cmds[13].command = 'S';

  draft_zone.cmd = cmds;
  zbuilder_olc.zone = &draft_zone;
  zbuilder.olc = &zbuilder_olc;
  STATE(&zbuilder) = CON_ZEDIT;

  saver.next = &zbuilder;
  descriptor_list = &saver;

  redit_save_internally(&saver);

  TEST_ASSERT_EQUAL_UINT16(0, real_room(50));

  /* 'D': arg1 shifts unless NOWHERE; arg2 (direction) and arg3 (state) stay intact. */
  TEST_ASSERT_EQUAL_INT(1, cmds[0].arg1);
  TEST_ASSERT_EQUAL_INT(SOUTH, cmds[0].arg2);
  TEST_ASSERT_EQUAL_INT(1, cmds[0].arg3);

  TEST_ASSERT_EQUAL_INT(3, cmds[1].arg1);
  TEST_ASSERT_EQUAL_INT(NORTH, cmds[1].arg2);
  TEST_ASSERT_EQUAL_INT(2, cmds[1].arg3);

  TEST_ASSERT_EQUAL_INT(NOWHERE, cmds[2].arg1);
  TEST_ASSERT_EQUAL_INT(EAST, cmds[2].arg2);

  /* 'R': arg1 shifts unless NOWHERE; arg2 (obj) stays intact. */
  TEST_ASSERT_EQUAL_INT(2, cmds[3].arg1);
  TEST_ASSERT_EQUAL_INT(10, cmds[3].arg2);
  TEST_ASSERT_EQUAL_INT(NOWHERE, cmds[4].arg1);

  /* 'O', 'M', 'T', 'V': arg3 shifts unless NOWHERE. */
  TEST_ASSERT_EQUAL_INT(1, cmds[5].arg3);
  TEST_ASSERT_EQUAL_INT(3, cmds[6].arg3);
  TEST_ASSERT_EQUAL_INT(2, cmds[7].arg3);
  TEST_ASSERT_EQUAL_INT(NOWHERE, cmds[8].arg3);

  /* Non-room commands remain untouched. */
  TEST_ASSERT_EQUAL_INT(0, cmds[9].arg3);
  TEST_ASSERT_EQUAL_INT(2, cmds[10].arg3);
  TEST_ASSERT_EQUAL_INT(1, cmds[11].arg3);
  TEST_ASSERT_EQUAL_INT(0, cmds[12].arg1);
  TEST_ASSERT_EQUAL_INT(0, cmds[12].arg3);

  /* Insert in the middle (rnum 2): room refs < 2 stay put, >= 2 shift. */
  free_test_room(saver_room);
  free(saver_room);
  saver_room = make_draft_room(NOWHERE, 0);
  saver_olc.room = saver_room;
  saver_olc.number = 150;

  redit_save_internally(&saver);

  TEST_ASSERT_EQUAL_UINT16(2, real_room(150));
  TEST_ASSERT_EQUAL_INT(1, cmds[0].arg1);
  TEST_ASSERT_EQUAL_INT(SOUTH, cmds[0].arg2);
  TEST_ASSERT_EQUAL_INT(4, cmds[1].arg1);
  TEST_ASSERT_EQUAL_INT(3, cmds[3].arg1);
  TEST_ASSERT_EQUAL_INT(1, cmds[5].arg3);
  TEST_ASSERT_EQUAL_INT(4, cmds[6].arg3);
  TEST_ASSERT_EQUAL_INT(3, cmds[7].arg3);

  free_test_room(saver_room);
  free(saver_room);
}

static void test_update_existing_room_does_not_shift_open_drafts(void)
{
  const room_vnum initial[] = { 100, 200, 300 };
  struct descriptor_data saver, other_redit, other_zedit;
  struct oasis_olc_data saver_olc, redit_olc, zedit_olc;
  struct room_data *saver_room, *other_room;
  struct zone_data draft_zone;
  struct reset_com cmds[3];

  init_world_rooms(initial, 3);

  memset(&saver, 0, sizeof(saver));
  memset(&other_redit, 0, sizeof(other_redit));
  memset(&other_zedit, 0, sizeof(other_zedit));
  memset(&saver_olc, 0, sizeof(saver_olc));
  memset(&redit_olc, 0, sizeof(redit_olc));
  memset(&zedit_olc, 0, sizeof(zedit_olc));
  memset(&draft_zone, 0, sizeof(draft_zone));
  memset(cmds, 0, sizeof(cmds));

  saver_room = make_draft_room(100, 0);
  saver_olc.room = saver_room;
  saver_olc.number = 100;
  saver_olc.zone_num = 0;
  saver.olc = &saver_olc;
  STATE(&saver) = CON_REDIT;

  other_room = make_draft_room(300, 0);
  other_room->dir_option[NORTH] = make_exit(2);
  redit_olc.room = other_room;
  other_redit.olc = &redit_olc;
  STATE(&other_redit) = CON_REDIT;

  cmds[0].command = 'M'; cmds[0].arg3 = 2;
  cmds[1].command = 'D'; cmds[1].arg1 = 2; cmds[1].arg2 = EAST;
  cmds[2].command = 'S';
  draft_zone.cmd = cmds;
  zedit_olc.zone = &draft_zone;
  other_zedit.olc = &zedit_olc;
  STATE(&other_zedit) = CON_ZEDIT;

  saver.next = &other_redit;
  other_redit.next = &other_zedit;
  descriptor_list = &saver;

  redit_save_internally(&saver);

  TEST_ASSERT_EQUAL_UINT16(2, other_room->dir_option[NORTH]->to_room);
  TEST_ASSERT_EQUAL_INT(2, cmds[0].arg3);
  TEST_ASSERT_EQUAL_INT(2, cmds[1].arg1);
  TEST_ASSERT_EQUAL_INT(EAST, cmds[1].arg2);

  free_test_room(saver_room);
  free(saver_room);
  free_test_room(other_room);
  free(other_room);
}

static void test_add_room_skips_incomplete_editor_descriptors_safely(void)
{
  const room_vnum initial[] = { 100, 200 };
  struct descriptor_data saver, z_no_olc, z_no_zone, z_no_cmd, r_no_olc, r_no_room;
  struct oasis_olc_data saver_olc, z_no_zone_olc, z_no_cmd_olc, r_no_room_olc;
  struct zone_data empty_zone;
  struct room_data *saver_room;

  init_world_rooms(initial, 2);

  memset(&saver, 0, sizeof(saver));
  memset(&z_no_olc, 0, sizeof(z_no_olc));
  memset(&z_no_zone, 0, sizeof(z_no_zone));
  memset(&z_no_cmd, 0, sizeof(z_no_cmd));
  memset(&r_no_olc, 0, sizeof(r_no_olc));
  memset(&r_no_room, 0, sizeof(r_no_room));
  memset(&saver_olc, 0, sizeof(saver_olc));
  memset(&z_no_zone_olc, 0, sizeof(z_no_zone_olc));
  memset(&z_no_cmd_olc, 0, sizeof(z_no_cmd_olc));
  memset(&r_no_room_olc, 0, sizeof(r_no_room_olc));
  memset(&empty_zone, 0, sizeof(empty_zone));

  saver_room = make_draft_room(NOWHERE, 0);
  saver_room->dir_option[NORTH] = make_exit(1);
  saver_olc.room = saver_room;
  saver_olc.number = 50;
  saver_olc.zone_num = 0;
  saver.olc = &saver_olc;
  STATE(&saver) = CON_REDIT;

  STATE(&z_no_olc) = CON_ZEDIT;

  z_no_zone.olc = &z_no_zone_olc;
  STATE(&z_no_zone) = CON_ZEDIT;

  z_no_cmd_olc.zone = &empty_zone;
  z_no_cmd.olc = &z_no_cmd_olc;
  STATE(&z_no_cmd) = CON_ZEDIT;

  STATE(&r_no_olc) = CON_REDIT;

  r_no_room.olc = &r_no_room_olc;
  STATE(&r_no_room) = CON_REDIT;

  saver.next = &z_no_olc;
  z_no_olc.next = &z_no_zone;
  z_no_zone.next = &z_no_cmd;
  z_no_cmd.next = &r_no_olc;
  r_no_olc.next = &r_no_room;
  descriptor_list = &saver;

  redit_save_internally(&saver);

  /* Saver descriptor itself is skipped; live world room got shifted by add_room(). */
  TEST_ASSERT_EQUAL_UINT16(0, real_room(50));
  TEST_ASSERT_EQUAL_UINT16(1, saver_room->dir_option[NORTH]->to_room);
  TEST_ASSERT_EQUAL_UINT16(2, world[0].dir_option[NORTH]->to_room);

  free_test_room(saver_room);
  free(saver_room);
}

static void test_add_room_updates_diagonal_draft_exit_while_diagonals_disabled(void)
{
  const room_vnum initial[] = { 100, 200, 300 };
  struct descriptor_data saver, other;
  struct oasis_olc_data saver_olc, other_olc;
  struct room_data *saver_room, *other_room;

  init_world_rooms(initial, 3);

  memset(&saver, 0, sizeof(saver));
  memset(&other, 0, sizeof(other));
  memset(&saver_olc, 0, sizeof(saver_olc));
  memset(&other_olc, 0, sizeof(other_olc));

  /* Draft created while diagonals are enabled. */
  CONFIG_DIAGONAL_DIRS = TRUE;
  other_room = make_draft_room(200, 0);
  other_room->dir_option[NORTHWEST] = make_exit(0);
  other_room->dir_option[NORTHEAST] = make_exit(2);
  other_room->dir_option[SOUTHWEST] = make_exit(NOWHERE);
  other_olc.room = other_room;
  other_olc.number = 200;
  other_olc.zone_num = 0;
  other.olc = &other_olc;
  STATE(&other) = CON_REDIT;

  /* Administrator disables diagonals before another builder inserts room 150. */
  CONFIG_DIAGONAL_DIRS = FALSE;

  saver_room = make_draft_room(NOWHERE, 0);
  saver_olc.room = saver_room;
  saver_olc.number = 150;
  saver_olc.zone_num = 0;
  saver.olc = &saver_olc;
  STATE(&saver) = CON_REDIT;

  saver.next = &other;
  descriptor_list = &saver;

  redit_save_internally(&saver);

  /* Re-enabling diagonals must still show the draft exits targeting the right rooms. */
  CONFIG_DIAGONAL_DIRS = TRUE;

  TEST_ASSERT_EQUAL_UINT16(1, real_room(150));
  TEST_ASSERT_EQUAL_UINT16(3, real_room(300));
  TEST_ASSERT_EQUAL_UINT16(0, other_room->dir_option[NORTHWEST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(3, other_room->dir_option[NORTHEAST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, other_room->dir_option[SOUTHWEST]->to_room);

  free_test_room(saver_room);
  free(saver_room);
  free_test_room(other_room);
  free(other_room);
}

static void test_two_open_drafts_do_not_alias_or_double_renumber_diagonal_exits(void)
{
  const room_vnum initial[] = { 100, 200, 300 };
  struct descriptor_data saver, draft1, draft2;
  struct oasis_olc_data saver_olc, draft1_olc, draft2_olc;
  struct room_data *saver_room;
  room_rnum saved_rnum;

  init_world_rooms(initial, 3);
  world[0].dir_option[NORTHEAST] = make_exit(1); /* room 200 */
  world[0].dir_option[SOUTHWEST] = make_exit(NOWHERE);

  memset(&saver, 0, sizeof(saver));
  memset(&draft1, 0, sizeof(draft1));
  memset(&draft2, 0, sizeof(draft2));
  memset(&saver_olc, 0, sizeof(saver_olc));
  memset(&draft1_olc, 0, sizeof(draft1_olc));
  memset(&draft2_olc, 0, sizeof(draft2_olc));

  /* Diagonals are disabled while both builders open/copy room 100. */
  CONFIG_DIAGONAL_DIRS = FALSE;

  draft1_olc.number = 100;
  draft1_olc.zone_num = 0;
  draft1.olc = &draft1_olc;
  redit_setup_existing(&draft1, 0);
  STATE(&draft1) = CON_REDIT;

  /* Second builder starts a draft for room 250 and uses W) Copy from room 100. */
  draft2_olc.number = 250;
  draft2_olc.zone_num = 0;
  draft2.olc = &draft2_olc;
  redit_setup_existing(&draft2, 0);
  STATE(&draft2) = CON_REDIT;

  TEST_ASSERT_NOT_NULL(OLC_ROOM(&draft1)->dir_option[NORTHEAST]);
  TEST_ASSERT_NOT_NULL(OLC_ROOM(&draft2)->dir_option[NORTHEAST]);
  TEST_ASSERT_TRUE(OLC_ROOM(&draft1)->dir_option[NORTHEAST] != world[0].dir_option[NORTHEAST]);
  TEST_ASSERT_TRUE(OLC_ROOM(&draft2)->dir_option[NORTHEAST] != world[0].dir_option[NORTHEAST]);
  TEST_ASSERT_TRUE(OLC_ROOM(&draft1)->dir_option[NORTHEAST] != OLC_ROOM(&draft2)->dir_option[NORTHEAST]);

  /* Third builder inserts room 150 at index 1 while diagonals are still disabled. */
  saver_room = make_draft_room(NOWHERE, 0);
  saver_olc.room = saver_room;
  saver_olc.number = 150;
  saver_olc.zone_num = 0;
  saver.olc = &saver_olc;
  STATE(&saver) = CON_REDIT;

  saver.next = &draft1;
  draft1.next = &draft2;
  descriptor_list = &saver;

  redit_save_internally(&saver);

  /* Re-enabling diagonals must show room 200 (rnum 2), not room 300 (rnum 3),
   * on the live room and both drafts. */
  CONFIG_DIAGONAL_DIRS = TRUE;

  TEST_ASSERT_EQUAL_UINT16(1, real_room(150));
  TEST_ASSERT_EQUAL_UINT16(2, real_room(200));
  TEST_ASSERT_EQUAL_UINT16(3, real_room(300));
  TEST_ASSERT_EQUAL_UINT16(2, world[0].dir_option[NORTHEAST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, world[0].dir_option[SOUTHWEST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(2, OLC_ROOM(&draft1)->dir_option[NORTHEAST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, OLC_ROOM(&draft1)->dir_option[SOUTHWEST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(2, OLC_ROOM(&draft2)->dir_option[NORTHEAST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, OLC_ROOM(&draft2)->dir_option[SOUTHWEST]->to_room);

  /* Saving draft2 and freeing both drafts while diagonals are disabled must
   * deep-copy and free all NUM_OF_DIRS slots without aliasing the live world. */
  CONFIG_DIAGONAL_DIRS = FALSE;
  redit_save_internally(&draft2);
  saved_rnum = real_room(250);
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, saved_rnum);
  TEST_ASSERT_TRUE(world[saved_rnum].dir_option[NORTHEAST] != OLC_ROOM(&draft2)->dir_option[NORTHEAST]);

  free_room(OLC_ROOM(&draft1));
  free_room(OLC_ROOM(&draft2));
  free_room(saver_room);

  TEST_ASSERT_EQUAL_UINT16(2, world[0].dir_option[NORTHEAST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(2, world[saved_rnum].dir_option[NORTHEAST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, world[saved_rnum].dir_option[SOUTHWEST]->to_room);
}

static void test_redit_save_preserves_exit_key_and_prunes_blank_exit(void)
{
  const room_vnum initial[] = { 100, 200 };
  struct descriptor_data saver;
  struct oasis_olc_data saver_olc;
  struct room_data *draft_room;
  struct room_direction_data *ne_exit, *n_exit, *blank_exit;
  room_rnum saved_rnum;

  init_world_rooms(initial, 2);

  memset(&saver, 0, sizeof(saver));
  memset(&saver_olc, 0, sizeof(saver_olc));

  draft_room = make_draft_room(100, 0);

  /* Diagonal exit with only a key configured (no destination, flags, or text). */
  CREATE(ne_exit, struct room_direction_data, 1);
  ne_exit->to_room = NOWHERE;
  ne_exit->key = 3010;
  draft_room->dir_option[NORTHEAST] = ne_exit;

  /* Exit with key vnum 0 configured must also be preserved (0 != NOTHING). */
  CREATE(n_exit, struct room_direction_data, 1);
  n_exit->to_room = NOWHERE;
  n_exit->key = 0;
  draft_room->dir_option[NORTH] = n_exit;

  /* Truly blank exit (to_room == NOWHERE, key == NOTHING, no flags/text) is pruned. */
  CREATE(blank_exit, struct room_direction_data, 1);
  blank_exit->to_room = NOWHERE;
  blank_exit->key = NOTHING;
  draft_room->dir_option[EAST] = blank_exit;

  saver_olc.room = draft_room;
  saver_olc.number = 100;
  saver_olc.zone_num = 0;
  saver.olc = &saver_olc;
  STATE(&saver) = CON_REDIT;
  descriptor_list = &saver;

  /* Saving after diagonals are disabled must still keep the diagonal exit's key. */
  CONFIG_DIAGONAL_DIRS = FALSE;
  redit_save_internally(&saver);

  saved_rnum = real_room(100);
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, saved_rnum);
  TEST_ASSERT_NOT_NULL(world[saved_rnum].dir_option[NORTHEAST]);
  TEST_ASSERT_EQUAL_UINT16(3010, world[saved_rnum].dir_option[NORTHEAST]->key);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, world[saved_rnum].dir_option[NORTHEAST]->to_room);
  TEST_ASSERT_NOT_NULL(world[saved_rnum].dir_option[NORTH]);
  TEST_ASSERT_EQUAL_UINT16(0, world[saved_rnum].dir_option[NORTH]->key);
  TEST_ASSERT_NULL(world[saved_rnum].dir_option[EAST]);

  free_room(draft_room);
}

static void test_new_command_zero_initializes_reset_com(void)
{
  struct zone_data draft_zone;

  memset(&draft_zone, 0, sizeof(draft_zone));
  CREATE(draft_zone.cmd, struct reset_com, 1);
  draft_zone.cmd[0].command = 'S';

  TEST_ASSERT_EQUAL_INT(1, new_command(&draft_zone, 0));
  TEST_ASSERT_EQUAL_CHAR('N', draft_zone.cmd[0].command);
  TEST_ASSERT_EQUAL_INT(0, draft_zone.cmd[0].if_flag);
  TEST_ASSERT_EQUAL_INT(0, draft_zone.cmd[0].arg1);
  TEST_ASSERT_EQUAL_INT(0, draft_zone.cmd[0].arg2);
  TEST_ASSERT_EQUAL_INT(0, draft_zone.cmd[0].arg3);
  TEST_ASSERT_EQUAL_INT(0, draft_zone.cmd[0].line);
  TEST_ASSERT_NULL(draft_zone.cmd[0].sarg1);
  TEST_ASSERT_NULL(draft_zone.cmd[0].sarg2);
  TEST_ASSERT_EQUAL_CHAR('S', draft_zone.cmd[1].command);

  free(draft_zone.cmd);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_add_room_updates_open_redit_draft_and_preserves_nowhere);
  RUN_TEST(test_add_room_preserves_zedit_door_direction_and_shifts_room_refs);
  RUN_TEST(test_update_existing_room_does_not_shift_open_drafts);
  RUN_TEST(test_add_room_skips_incomplete_editor_descriptors_safely);
  RUN_TEST(test_add_room_updates_diagonal_draft_exit_while_diagonals_disabled);
  RUN_TEST(test_two_open_drafts_do_not_alias_or_double_renumber_diagonal_exits);
  RUN_TEST(test_redit_save_preserves_exit_key_and_prunes_blank_exit);
  RUN_TEST(test_new_command_zero_initializes_reset_com);
  return UNITY_END();
}
