/* Regression coverage for CON_REDIT lock checks in do_dig(), buildwalk(),
 * and redit_find_new_vnum() in src/oasis_copy.c. */
#include "conf.h"
#include "sysdep.h"
#include "unity.h"
#include "structs.h"
#include "utils.h"
#include "comm.h"
#include "db.h"
#include "handler.h"
#include "interpreter.h"
#include "shop.h"
#include "boards.h"
#include "genolc.h"
#include "genmob.h"
#include "genobj.h"
#include "genwld.h"
#include "genzon.h"
#include "genshp.h"
#include "oasis.h"
#include "dg_scripts.h"
#include "dg_olc.h"
#include "constants.h"
#include "modify.h"
#include "improved-edit.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* Globals not defined in test_stubs.c */
struct zone_data *zone_table = NULL;
zone_rnum top_of_zone_table = 0;
struct char_data *mob_proto = NULL;
struct shop_data *shop_index = NULL;
int top_shop = -1;
struct board_info_type board_info[NUM_OF_BOARDS];
struct index_data **trig_index = NULL;
int top_of_trigt = 0;
struct trig_data *trigger_list = NULL;

/* Output capture for send_to_char() */
static char out_buf[4096];
static size_t out_len = 0;

static void clear_output(void)
{
  out_buf[0] = '\0';
  out_len = 0;
}

size_t send_to_char(struct char_data *ch, const char *messg, ...)
{
  va_list args;
  int n;
  (void)ch;
  if (!messg || out_len + 1 >= sizeof(out_buf))
    return 0;
  va_start(args, messg);
  n = vsnprintf(out_buf + out_len, sizeof(out_buf) - out_len, messg, args);
  va_end(args);
  if (n > 0) {
    size_t added = (size_t)n;
    if (out_len + added >= sizeof(out_buf))
      out_len = sizeof(out_buf) - 1;
    else
      out_len += added;
  }
  return n > 0 ? (size_t)n : 0;
}

/* Minimal parser helpers used by oasis_copy.c (avoids linking interpreter.c) */
void skip_spaces(char **string)
{
  for (; **string && isspace((unsigned char)**string); (*string)++)
    ;
}

char *one_argument(char *argument, char *first_arg)
{
  skip_spaces(&argument);
  while (*argument && !isspace((unsigned char)*argument)) {
    *(first_arg++) = (char)tolower((unsigned char)*argument);
    argument++;
  }
  *first_arg = '\0';
  return argument;
}

char *two_arguments(char *argument, char *first_arg, char *second_arg)
{
  return one_argument(one_argument(argument, first_arg), second_arg);
}

int is_number(const char *str)
{
  if (!str || !*str)
    return 0;
  if (*str == '-')
    str++;
  if (!*str)
    return 0;
  while (*str)
    if (!isdigit((unsigned char)*(str++)))
      return 0;
  return 1;
}

int search_block(char *arg, const char **list, int exact)
{
  int i, l;
  l = (int)strlen(arg);
  if (exact) {
    for (i = 0; **(list + i) != '\n'; i++)
      if (!str_cmp(arg, *(list + i)))
        return i;
  } else {
    if (!l)
      l = 1;
    for (i = 0; **(list + i) != '\n'; i++)
      if (!strn_cmp(arg, *(list + i), l))
        return i;
  }
  return -1;
}

int is_name(const char *str, const char *namelist)
{
  (void)str;
  (void)namelist;
  return 0;
}

/* Lookup doubles over the test tables */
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

obj_rnum real_object(obj_vnum vnum) { (void)vnum; return NOTHING; }
mob_rnum real_mobile(mob_vnum vnum) { (void)vnum; return NOBODY; }
shop_rnum real_shop(shop_vnum vnum) { (void)vnum; return NOWHERE; }
trig_rnum real_trigger(trig_vnum vnum) { (void)vnum; return NOTHING; }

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

/* Stubs for unrelated OLC editors referenced by oasis_copy.c / oasis.c / redit.c */
void oedit_save_internally(struct descriptor_data *d) { (void)d; }
void oedit_setup_existing(struct descriptor_data *d, int rnum) { (void)d; (void)rnum; }
void medit_save_internally(struct descriptor_data *d) { (void)d; }
void medit_setup_existing(struct descriptor_data *d, int rnum) { (void)d; (void)rnum; }
void sedit_save_internally(struct descriptor_data *d) { (void)d; }
void sedit_setup_existing(struct descriptor_data *d, int rnum) { (void)d; (void)rnum; }
void trigedit_save(struct descriptor_data *d) { (void)d; }
void trigedit_setup_existing(struct descriptor_data *d, int rnum) { (void)d; (void)rnum; }
int free_mobile(struct char_data *mob) { free(mob); return TRUE; }
void free_object_strings(struct obj_data *obj) { (void)obj; }
void free_shop(struct shop_data *shop) { free(shop); }
void free_quest(struct aq_data *quest) { free(quest); }
void free_action(struct social_messg *mess) { free(mess); }
void free_help(struct help_index_element *h) { free(h); }
void free_olc_ibt(struct ibt_data *ibt) { free(ibt); }
void free_message_list(struct message_list *mlist) { free(mlist); }
void smash_tilde(char *str) { (void)str; }
void string_write(struct descriptor_data *d, char **writeto, size_t len, long mailto, void *data)
{ (void)d; (void)writeto; (void)len; (void)mailto; (void)data; }
void dg_olc_script_copy(struct descriptor_data *d) { OLC_SCRIPT(d) = NULL; }
void dg_script_menu(struct descriptor_data *d) { (void)d; }
int dg_script_edit_parse(struct descriptor_data *d, char *arg) { (void)d; (void)arg; return 0; }
void assign_triggers(void *i, int type) { (void)i; (void)type; }
void script_save_to_disk(FILE *fp, void *item, int type) { (void)fp; (void)item; (void)type; }
int save_mobiles(zone_rnum rznum) { (void)rznum; return TRUE; }
int save_objects(zone_rnum rznum) { (void)rznum; return TRUE; }
int save_triggers(zone_rnum zone_num) { (void)zone_num; return TRUE; }
int save_shops(zone_rnum zone_num) { (void)zone_num; return TRUE; }
int save_quests(zone_rnum zone_num) { (void)zone_num; return TRUE; }
int save_config(zone_rnum nowhere) { (void)nowhere; return TRUE; }
void obj_from_room(struct obj_data *object) { (void)object; }
void obj_to_room(struct obj_data *object, room_rnum room) { (void)object; (void)room; }

static struct descriptor_data *make_builder(const char *name, room_vnum start_vnum)
{
  struct descriptor_data *d;
  struct char_data *ch;
  room_rnum rnum = real_room(start_vnum);

  CREATE(d, struct descriptor_data, 1);
  CREATE(ch, struct char_data, 1);
  CREATE(ch->player_specials, struct player_special_data, 1);
  ch->player.name = strdup(name);
  ch->player.level = LVL_IMPL;
  GET_OLC_ZONE(ch) = ALL_PERMISSION;
  ch->desc = d;
  d->character = ch;
  STATE(d) = CON_PLAYING;
  IN_ROOM(ch) = rnum;
  ch->next = character_list;
  character_list = ch;
  if (rnum != NOWHERE) {
    ch->next_in_room = world[rnum].people;
    world[rnum].people = ch;
  }
  d->next = descriptor_list;
  descriptor_list = d;
  return d;
}

static void free_builder(struct descriptor_data *d)
{
  struct descriptor_data **pp;
  struct char_data **cp;

  if (!d)
    return;
  if (d->olc)
    cleanup_olc(d, CLEANUP_ALL);
  for (pp = &descriptor_list; *pp; pp = &(*pp)->next) {
    if (*pp == d) {
      *pp = d->next;
      break;
    }
  }
  if (d->character) {
    struct char_data *ch = d->character;
    if (IN_ROOM(ch) != NOWHERE && world && IN_ROOM(ch) <= top_of_world) {
      for (cp = &world[IN_ROOM(ch)].people; *cp; cp = &(*cp)->next_in_room) {
        if (*cp == ch) {
          *cp = ch->next_in_room;
          break;
        }
      }
    }
    for (cp = &character_list; *cp; cp = &(*cp)->next) {
      if (*cp == ch) {
        *cp = ch->next;
        break;
      }
    }
    free(ch->player_specials);
    free(ch->player.name);
    free(ch);
  }
  free(d);
}

static void open_redit(struct descriptor_data *d, room_vnum vnum)
{
  room_rnum rnum;
  CREATE(d->olc, struct oasis_olc_data, 1);
  OLC_ZNUM(d) = real_zone_by_thing(vnum);
  OLC_NUM(d) = vnum;
  if ((rnum = real_room(vnum)) != NOWHERE) {
    redit_setup_existing(d, rnum);
  } else {
    CREATE(OLC_ROOM(d), struct room_data, 1);
    OLC_ROOM(d)->name = strdup("An unfinished room");
    OLC_ROOM(d)->description = strdup("You are in an unfinished room.\r\n");
    OLC_ROOM(d)->number = NOWHERE;
    OLC_ITEM_TYPE(d) = WLD_TRIGGER;
    OLC_ROOM(d)->proto_script = OLC_SCRIPT(d) = NULL;
    OLC_VAL(d) = 0;
  }
  OLC_MODE(d) = REDIT_MAIN_MENU;
  STATE(d) = CON_REDIT;
}

static void run_dig(struct char_data *ch, const char *args)
{
  char buf[MAX_INPUT_LENGTH];
  strlcpy(buf, args, sizeof(buf));
  do_dig(ch, buf, 0, 0);
}

static void init_world(const room_vnum *vnums, int count, room_vnum zone30_top)
{
  int i;

  top_of_zone_table = 1;
  CREATE(zone_table, struct zone_data, 2);
  zone_table[0].number = 0;
  zone_table[0].bot = 0;
  zone_table[0].top = 99;
  CREATE(zone_table[0].cmd, struct reset_com, 1);
  zone_table[0].cmd[0].command = 'S';

  zone_table[1].number = 30;
  zone_table[1].bot = 3000;
  zone_table[1].top = zone30_top;
  CREATE(zone_table[1].cmd, struct reset_com, 1);
  zone_table[1].cmd[0].command = 'S';

  top_of_world = (room_rnum)(count - 1);
  CREATE(world, struct room_data, count);
  for (i = 0; i < count; i++) {
    char name[64];
    world[i].number = vnums[i];
    world[i].zone = (vnums[i] < 100) ? 0 : 1;
    snprintf(name, sizeof(name), "Room %d", vnums[i]);
    world[i].name = strdup(name);
    world[i].description = strdup("A room.\r\n");
  }
}

static void reset_world(void)
{
  int i;

  while (descriptor_list)
    free_builder(descriptor_list);

  free_save_list();
  save_list = NULL;

  if (world) {
    for (i = 0; i <= (int)top_of_world; i++) {
      free_room_strings(&world[i]);
      free_proto_script(&world[i], WLD_TRIGGER);
    }
    free(world);
    world = NULL;
  }

  if (zone_table) {
    for (i = 0; i <= (int)top_of_zone_table; i++)
      free(zone_table[i].cmd);
    free(zone_table);
    zone_table = NULL;
  }
}

void setUp(void)
{
  static const room_vnum default_vnums[] = { 0, 3000, 3001 };
  int i;

  logfile = tmpfile();
  TEST_ASSERT_NOT_NULL(logfile);

  memset(&config_info, 0, sizeof(config_info));
  CONFIG_OLC_SAVE = FALSE;
  descriptor_list = NULL;
  character_list = NULL;
  object_list = NULL;
  save_list = NULL;
  r_mortal_start_room = 0;
  r_immort_start_room = 0;
  r_frozen_start_room = 0;
  top_shop = -1;
  shop_index = NULL;
  for (i = 0; i < NUM_OF_BOARDS; i++)
    BOARD_RNUM(i) = NOTHING;

  init_world(default_vnums, 3, 3099);
  clear_output();
}

void tearDown(void)
{
  reset_world();

  if (logfile) {
    fclose(logfile);
    logfile = NULL;
  }
}

/* 1. dig refuses to create a room vnum already open in another builder's redit */
static void test_dig_refuses_unsaved_target_open_in_redit(void)
{
  struct descriptor_data *da = make_builder("BuilderA", 3000);
  struct descriptor_data *db = make_builder("BuilderB", 3000);

  open_redit(da, 3050);

  clear_output();
  run_dig(db->character, "north 3050");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "currently being edited by BuilderA"));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3050));
  TEST_ASSERT_NULL(world[real_room(3000)].dir_option[NORTH]);
}

/* 2. dig refuses to link into an existing room open in another builder's redit */
static void test_dig_refuses_existing_target_open_in_redit(void)
{
  struct descriptor_data *da = make_builder("BuilderA", 3001);
  struct descriptor_data *db = make_builder("BuilderB", 3000);

  open_redit(da, 3001);

  clear_output();
  run_dig(db->character, "north 3001");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "currently being edited by BuilderA"));
  TEST_ASSERT_NULL(world[real_room(3000)].dir_option[NORTH]);
  TEST_ASSERT_NULL(world[real_room(3001)].dir_option[SOUTH]);
}

/* 3. dig refuses to add or remove exits on a room open in another builder's redit */
static void test_dig_refuses_source_room_open_in_redit(void)
{
  struct descriptor_data *da = make_builder("BuilderA", 3000);
  struct descriptor_data *db = make_builder("BuilderB", 3000);
  room_rnum r3000 = real_room(3000);

  CREATE(world[r3000].dir_option[EAST], struct room_direction_data, 1);
  world[r3000].dir_option[EAST]->to_room = real_room(3001);

  open_redit(da, 3000);

  clear_output();
  run_dig(db->character, "north 3050");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "currently being edited by BuilderA"));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3050));
  TEST_ASSERT_NULL(world[real_room(3000)].dir_option[NORTH]);

  clear_output();
  run_dig(db->character, "east -1");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "currently being edited by BuilderA"));
  TEST_ASSERT_NOT_NULL(world[real_room(3000)].dir_option[EAST]);
}

/* 4. buildwalk skips vnums open in redit and allocates the next free vnum */
static void test_buildwalk_skips_vnums_open_in_redit(void)
{
  struct descriptor_data *da = make_builder("BuilderA", 3000);
  struct descriptor_data *db = make_builder("BuilderB", 3000);
  room_rnum r3000, r3003;

  SET_BIT_AR(PRF_FLAGS(db->character), PRF_BUILDWALK);
  open_redit(da, 3002);

  clear_output();
  TEST_ASSERT_EQUAL_INT(1, buildwalk(db->character, NORTH));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3002));
  r3003 = real_room(3003);
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, r3003);
  r3000 = real_room(3000);
  TEST_ASSERT_NOT_NULL(world[r3000].dir_option[NORTH]);
  TEST_ASSERT_EQUAL_UINT16(r3003, world[r3000].dir_option[NORTH]->to_room);
  TEST_ASSERT_NOT_NULL(world[r3003].dir_option[SOUTH]);
  TEST_ASSERT_EQUAL_UINT16(r3000, world[r3003].dir_option[SOUTH]->to_room);
}

/* 5. buildwalk skips an open zone-bottom vnum without colliding with existing rooms */
static void test_buildwalk_skips_locked_zone_bottom_and_existing_rooms(void)
{
  static const room_vnum vnums[] = { 0, 3001 };
  struct descriptor_data *da, *db;

  reset_world();
  init_world(vnums, 2, 3005);

  da = make_builder("BuilderA", 3001);
  db = make_builder("BuilderB", 3001);
  SET_BIT_AR(PRF_FLAGS(db->character), PRF_BUILDWALK);

  /* Zone bottom 3000 is unused and open in redit; 3001 already exists. */
  open_redit(da, 3000);

  clear_output();
  TEST_ASSERT_EQUAL_INT(1, buildwalk(db->character, NORTH));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3000));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, real_room(3001));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, real_room(3002));
}

/* 6. buildwalk reports no free vnums when the only free vnum is open in redit */
static void test_buildwalk_fails_when_only_free_vnum_is_open_in_redit(void)
{
  static const room_vnum vnums[] = { 0, 3000, 3001 };
  struct descriptor_data *da, *db;

  reset_world();
  init_world(vnums, 3, 3002);

  da = make_builder("BuilderA", 3000);
  db = make_builder("BuilderB", 3000);
  SET_BIT_AR(PRF_FLAGS(db->character), PRF_BUILDWALK);

  open_redit(da, 3002);

  clear_output();
  TEST_ASSERT_EQUAL_INT(0, buildwalk(db->character, NORTH));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "No free vnums are available"));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3002));
  TEST_ASSERT_NULL(world[real_room(3000)].dir_option[NORTH]);
}

/* 7. buildwalk refuses to mutate the builder's current room if open in redit */
static void test_buildwalk_refuses_when_current_room_open_in_redit(void)
{
  struct descriptor_data *da = make_builder("BuilderA", 3000);
  struct descriptor_data *db = make_builder("BuilderB", 3000);

  SET_BIT_AR(PRF_FLAGS(db->character), PRF_BUILDWALK);
  open_redit(da, 3000);

  clear_output();
  TEST_ASSERT_EQUAL_INT(0, buildwalk(db->character, NORTH));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "currently being edited by BuilderA"));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3002));
  TEST_ASSERT_NULL(world[real_room(3000)].dir_option[NORTH]);
}

/* 8. lock messages respect PERS() visibility when editor is wizinvis above builder */
static void test_lock_messages_hide_invisible_editor_name(void)
{
  struct descriptor_data *da = make_builder("SecretImm", 3000);
  struct descriptor_data *db = make_builder("BuilderB", 3000);

  da->character->player.level = LVL_IMPL;
  GET_INVIS_LEV(da->character) = LVL_IMPL;
  db->character->player.level = LVL_BUILDER;
  SET_BIT_AR(PRF_FLAGS(db->character), PRF_BUILDWALK);

  /* Target room lock in do_dig() */
  open_redit(da, 3050);
  clear_output();
  run_dig(db->character, "north 3050");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "currently being edited by an immortal"));
  TEST_ASSERT_NULL(strstr(out_buf, "SecretImm"));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3050));
  TEST_ASSERT_NULL(world[real_room(3000)].dir_option[NORTH]);

  /* Source room lock in do_dig() and buildwalk() */
  cleanup_olc(da, CLEANUP_ALL);
  STATE(da) = CON_PLAYING;
  open_redit(da, 3000);

  clear_output();
  run_dig(db->character, "north 3050");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "currently being edited by an immortal"));
  TEST_ASSERT_NULL(strstr(out_buf, "SecretImm"));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3050));
  TEST_ASSERT_NULL(world[real_room(3000)].dir_option[NORTH]);

  clear_output();
  TEST_ASSERT_EQUAL_INT(0, buildwalk(db->character, NORTH));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "currently being edited by an immortal"));
  TEST_ASSERT_NULL(strstr(out_buf, "SecretImm"));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3002));
  TEST_ASSERT_NULL(world[real_room(3000)].dir_option[NORTH]);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_dig_refuses_unsaved_target_open_in_redit);
  RUN_TEST(test_dig_refuses_existing_target_open_in_redit);
  RUN_TEST(test_dig_refuses_source_room_open_in_redit);
  RUN_TEST(test_buildwalk_skips_vnums_open_in_redit);
  RUN_TEST(test_buildwalk_skips_locked_zone_bottom_and_existing_rooms);
  RUN_TEST(test_buildwalk_fails_when_only_free_vnum_is_open_in_redit);
  RUN_TEST(test_buildwalk_refuses_when_current_room_open_in_redit);
  RUN_TEST(test_lock_messages_hide_invisible_editor_name);
  return UNITY_END();
}
