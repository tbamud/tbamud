/* Regression coverage for world editor (redit, oedit, medit) delete targeting,
 * unsaved/failed delete guards, and OLC_SCRIPT cleanup on delete. */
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
#include "fight.h"
#include "spells.h"
#include "modify.h"
#include "improved-edit.h"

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
struct attack_hit_type attack_hit_text[] = {
  { "hit", "hits" },
  { "sting", "stings" }
};
const char *trade_letters[] = {
  "Good", "Evil", "Neutral", "Magic User", "Cleric", "Thief", "Warrior", "\n"
};
const char *shop_bits[] = {
  "WILL_FIGHT", "USES_BANK", "UNLIMITED_CASH", "\n"
};
struct spell_info_type spell_info[TOP_SPELL_DEFINE + 1];

/* Output capture for write_to_output() */
static char out_buf[8192];
static size_t out_len = 0;

static void clear_output(void)
{
  out_buf[0] = '\0';
  out_len = 0;
}

size_t write_to_output(struct descriptor_data *d, const char *txt, ...)
{
  va_list args;
  int n;
  (void)d;
  if (!txt || out_len + 1 >= sizeof(out_buf))
    return 0;
  va_start(args, txt);
  n = vsnprintf(out_buf + out_len, sizeof(out_buf) - out_len, txt, args);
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

obj_rnum real_object(obj_vnum vnum)
{
  obj_rnum i;
  if (!obj_index || top_of_objt == NOTHING)
    return NOTHING;
  for (i = 0; i <= top_of_objt; i++)
    if (obj_index[i].vnum == vnum)
      return i;
  return NOTHING;
}

mob_rnum real_mobile(mob_vnum vnum)
{
  mob_rnum i;
  if (!mob_index || top_of_mobt == NOBODY)
    return NOBODY;
  for (i = 0; i <= top_of_mobt; i++)
    if (mob_index[i].vnum == vnum)
      return i;
  return NOBODY;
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

trig_rnum real_trigger(trig_vnum vnum)
{
  (void)vnum;
  return NOTHING;
}

/* Minimal stubs for linked OLC modules */
void clear_object(struct obj_data *obj)
{
  if (!obj)
    return;
  memset(obj, 0, sizeof(*obj));
  obj->item_number = NOTHING;
  obj->in_room = NOWHERE;
  obj->worn_on = NOWHERE;
}

void smash_tilde(char *str) { (void)str; }
void string_write(struct descriptor_data *d, char **writeto, size_t len, long mailto, void *data)
{ (void)d; (void)writeto; (void)len; (void)mailto; (void)data; }
void dg_script_menu(struct descriptor_data *d) { (void)d; }
int dg_script_edit_parse(struct descriptor_data *d, char *arg) { (void)d; (void)arg; return 0; }
void assign_triggers(void *i, int type) { (void)i; (void)type; }
void script_save_to_disk(FILE *fp, void *item, int type) { (void)fp; (void)item; (void)type; }
int save_triggers(zone_rnum zone_num) { (void)zone_num; return TRUE; }
int save_quests(zone_rnum zone_num) { (void)zone_num; return TRUE; }
int save_config(zone_rnum nowhere) { (void)nowhere; return TRUE; }
SPECIAL(shop_keeper) { (void)ch; (void)me; (void)cmd; (void)argument; return 0; }
void free_quest(struct aq_data *quest) { free(quest); }
void free_action(struct social_messg *mess) { free(mess); }
void free_help(struct help_index_element *h) { free(h); }
void free_olc_ibt(struct ibt_data *ibt) { free(ibt); }
void free_message_list(struct message_list *mlist) { free(mlist); }
void affect_remove(struct char_data *ch, struct affected_type *af) { (void)ch; (void)af; }
void obj_from_room(struct obj_data *object) { (void)object; }
void obj_to_room(struct obj_data *object, room_rnum room) { (void)object; (void)room; }
void obj_from_obj(struct obj_data *obj) { (void)obj; }
void obj_to_obj(struct obj_data *obj, struct obj_data *obj_to) { (void)obj; (void)obj_to; }
void obj_to_char(struct obj_data *object, struct char_data *ch) { (void)object; (void)ch; }
void extract_obj(struct obj_data *obj) { (void)obj; }

/* Minimal dg_olc_script_copy matching src/dg_olc.c so tests exercise OLC_SCRIPT
 * allocation and freeing without pulling all of dg_olc.c. */
void dg_olc_script_copy(struct descriptor_data *d)
{
  struct trig_proto_list *origscript, *editscript;

  if (OLC_ITEM_TYPE(d) == MOB_TRIGGER)
    origscript = OLC_MOB(d)->proto_script;
  else if (OLC_ITEM_TYPE(d) == OBJ_TRIGGER)
    origscript = OLC_OBJ(d)->proto_script;
  else
    origscript = OLC_ROOM(d)->proto_script;

  if (origscript) {
    CREATE(editscript, struct trig_proto_list, 1);
    OLC_SCRIPT(d) = editscript;
    while (origscript) {
      editscript->vnum = origscript->vnum;
      origscript = origscript->next;
      if (origscript)
        CREATE(editscript->next, struct trig_proto_list, 1);
      editscript = editscript->next;
    }
  } else {
    OLC_SCRIPT(d) = NULL;
  }
}

static struct trig_proto_list *make_proto_trig(trig_vnum vnum)
{
  struct trig_proto_list *node;
  CREATE(node, struct trig_proto_list, 1);
  node->vnum = vnum;
  node->next = NULL;
  return node;
}

static struct descriptor_data *make_builder(const char *name)
{
  struct descriptor_data *d;
  struct char_data *ch;

  CREATE(d, struct descriptor_data, 1);
  CREATE(ch, struct char_data, 1);
  CREATE(ch->player_specials, struct player_special_data, 1);
  ch->player.name = strdup(name);
  ch->player.level = LVL_IMPL;
  GET_OLC_ZONE(ch) = ALL_PERMISSION;
  ch->desc = d;
  d->character = ch;
  STATE(d) = CON_PLAYING;
  d->next = descriptor_list;
  descriptor_list = d;
  return d;
}

static void free_builder(struct descriptor_data *d)
{
  struct descriptor_data **pp;
  if (!d)
    return;
  if (d->olc) {
    if (OLC_ROOM(d) && OLC_SCRIPT(d)) {
      OLC_ROOM(d)->proto_script = OLC_SCRIPT(d);
      OLC_SCRIPT(d) = NULL;
    } else if (OLC_OBJ(d) && OLC_SCRIPT(d)) {
      OLC_OBJ(d)->proto_script = OLC_SCRIPT(d);
      free_proto_script(OLC_OBJ(d), OBJ_TRIGGER);
      OLC_SCRIPT(d) = NULL;
    } else if (OLC_MOB(d) && OLC_SCRIPT(d)) {
      OLC_MOB(d)->proto_script = OLC_SCRIPT(d);
      OLC_SCRIPT(d) = NULL;
    }
    cleanup_olc(d, CLEANUP_ALL);
  }
  for (pp = &descriptor_list; *pp; pp = &(*pp)->next) {
    if (*pp == d) {
      *pp = d->next;
      break;
    }
  }
  if (d->character) {
    free(d->character->player_specials);
    free(d->character->player.name);
    free(d->character);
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

static void open_oedit(struct descriptor_data *d, obj_vnum vnum)
{
  obj_rnum rnum;
  CREATE(d->olc, struct oasis_olc_data, 1);
  OLC_ZNUM(d) = real_zone_by_thing(vnum);
  OLC_NUM(d) = vnum;
  if ((rnum = real_object(vnum)) != NOTHING) {
    oedit_setup_existing(d, rnum);
  } else {
    CREATE(OLC_OBJ(d), struct obj_data, 1);
    clear_object(OLC_OBJ(d));
    OLC_OBJ(d)->name = strdup("unfinished object");
    OLC_OBJ(d)->description = strdup("An unfinished object is lying here.");
    OLC_OBJ(d)->short_description = strdup("an unfinished object");
    OLC_ITEM_TYPE(d) = OBJ_TRIGGER;
    OLC_OBJ(d)->proto_script = OLC_SCRIPT(d) = NULL;
    OLC_VAL(d) = 0;
  }
  OLC_MODE(d) = OEDIT_MAIN_MENU;
  STATE(d) = CON_OEDIT;
}

static void open_medit(struct descriptor_data *d, mob_vnum vnum)
{
  mob_rnum rnum;
  CREATE(d->olc, struct oasis_olc_data, 1);
  OLC_ZNUM(d) = real_zone_by_thing(vnum);
  OLC_NUM(d) = vnum;
  if ((rnum = real_mobile(vnum)) != NOBODY) {
    medit_setup_existing(d, rnum);
  } else {
    CREATE(OLC_MOB(d), struct char_data, 1);
    clear_char(OLC_MOB(d));
    GET_MOB_RNUM(OLC_MOB(d)) = NOBODY;
    GET_ALIAS(OLC_MOB(d)) = strdup("mob unfinished");
    GET_SDESC(OLC_MOB(d)) = strdup("the unfinished mob");
    GET_LDESC(OLC_MOB(d)) = strdup("An unfinished mob stands here.\r\n");
    GET_DDESC(OLC_MOB(d)) = strdup("It looks unfinished.\r\n");
    OLC_MOB(d)->player_specials = &dummy_mob;
    SET_BIT_AR(MOB_FLAGS(OLC_MOB(d)), MOB_ISNPC);
    OLC_ITEM_TYPE(d) = MOB_TRIGGER;
    OLC_MOB(d)->proto_script = OLC_SCRIPT(d) = NULL;
    OLC_VAL(d) = 0;
  }
  OLC_MODE(d) = MEDIT_MAIN_MENU;
  STATE(d) = CON_MEDIT;
}

static void feed_redit(struct descriptor_data *d, const char *input)
{
  char buf[MAX_INPUT_LENGTH];
  strlcpy(buf, input, sizeof(buf));
  redit_parse(d, buf);
}

static void feed_oedit(struct descriptor_data *d, const char *input)
{
  char buf[MAX_INPUT_LENGTH];
  strlcpy(buf, input, sizeof(buf));
  oedit_parse(d, buf);
}

static void feed_medit(struct descriptor_data *d, const char *input)
{
  char buf[MAX_INPUT_LENGTH];
  strlcpy(buf, input, sizeof(buf));
  medit_parse(d, buf);
}

static void feed_zedit(struct descriptor_data *d, const char *input)
{
  char buf[MAX_INPUT_LENGTH];
  strlcpy(buf, input, sizeof(buf));
  zedit_parse(d, buf);
}

static void feed_sedit(struct descriptor_data *d, const char *input)
{
  char buf[MAX_INPUT_LENGTH];
  strlcpy(buf, input, sizeof(buf));
  sedit_parse(d, buf);
}

static void read_log(char *buf, size_t cap)
{
  size_t n;
  fflush(logfile);
  rewind(logfile);
  n = fread(buf, 1, cap - 1, logfile);
  buf[n] = '\0';
}

void setUp(void)
{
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

  top_of_trigt = 1;
  CREATE(trig_index, struct index_data *, 1);
  CREATE(trig_index[0], struct index_data, 1);
  trig_index[0]->vnum = 3000;
  CREATE(trig_index[0]->proto, struct trig_data, 1);
  trig_index[0]->proto->name = strdup("test trigger");

  /* Two zones: zone 0 (vnums 0-99) and zone 30 (vnums 3000-3099) */
  top_of_zone_table = 1;
  CREATE(zone_table, struct zone_data, 2);
  zone_table[0].number = 0;
  zone_table[0].bot = 0;
  zone_table[0].top = 99;
  zone_table[0].name = strdup("Void");
  zone_table[0].builders = strdup("None.");
  CREATE(zone_table[0].cmd, struct reset_com, 1);
  zone_table[0].cmd[0].command = 'S';

  zone_table[1].number = 30;
  zone_table[1].bot = 3000;
  zone_table[1].top = 3099;
  zone_table[1].name = strdup("Test Zone");
  zone_table[1].builders = strdup("None.");
  CREATE(zone_table[1].cmd, struct reset_com, 1);
  zone_table[1].cmd[0].command = 'S';

  /* Rooms: 0 (The Void), 3000, 3001, 3002 */
  top_of_world = 3;
  CREATE(world, struct room_data, 4);
  {
    room_vnum vnums[4] = { 0, 3000, 3001, 3002 };
    for (i = 0; i < 4; i++) {
      char name[64];
      world[i].number = vnums[i];
      world[i].zone = (i == 0) ? 0 : 1;
      snprintf(name, sizeof(name), "Room %d", vnums[i]);
      world[i].name = strdup(name);
      world[i].description = strdup("A room.\r\n");
      if (vnums[i] == 3002)
        world[i].proto_script = make_proto_trig(3000);
    }
  }

  /* Objects: 3000, 3001, 3002 */
  top_of_objt = 2;
  CREATE(obj_index, struct index_data, 3);
  CREATE(obj_proto, struct obj_data, 3);
  for (i = 0; i < 3; i++) {
    char sdesc[64];
    clear_object(&obj_proto[i]);
    obj_index[i].vnum = 3000 + i;
    obj_proto[i].item_number = i;
    snprintf(sdesc, sizeof(sdesc), "object %d", 3000 + i);
    obj_proto[i].name = strdup(sdesc);
    obj_proto[i].short_description = strdup(sdesc);
    obj_proto[i].description = strdup("An object lies here.");
    if (i == 2)
      obj_proto[i].proto_script = make_proto_trig(3001);
  }

  /* Mobiles: 3000, 3001, 3002 */
  top_of_mobt = 2;
  CREATE(mob_index, struct index_data, 3);
  CREATE(mob_proto, struct char_data, 3);
  for (i = 0; i < 3; i++) {
    char sdesc[64];
    clear_char(&mob_proto[i]);
    mob_index[i].vnum = 3000 + i;
    mob_proto[i].nr = i;
    mob_proto[i].player_specials = &dummy_mob;
    SET_BIT_AR(MOB_FLAGS(&mob_proto[i]), MOB_ISNPC);
    snprintf(sdesc, sizeof(sdesc), "mobile %d", 3000 + i);
    GET_ALIAS(&mob_proto[i]) = strdup(sdesc);
    GET_SDESC(&mob_proto[i]) = strdup(sdesc);
    GET_LDESC(&mob_proto[i]) = strdup("A mobile stands here.\r\n");
    GET_DDESC(&mob_proto[i]) = strdup("A mobile.\r\n");
    if (i == 2)
      mob_proto[i].proto_script = make_proto_trig(3002);
  }

  clear_output();
}

void tearDown(void)
{
  int i;

  while (descriptor_list)
    free_builder(descriptor_list);

  /* Delete shops before freeing save_list because delete_shop() queues a
   * save-list entry that would otherwise leak across setUp() resets. */
  while (top_shop >= 0 && shop_index)
    delete_shop(0, NULL);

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

  if (obj_proto) {
    for (i = 0; i <= (int)top_of_objt; i++) {
      free_object_strings(&obj_proto[i]);
      free_proto_script(&obj_proto[i], OBJ_TRIGGER);
    }
    free(obj_proto);
    obj_proto = NULL;
  }
  free(obj_index);
  obj_index = NULL;

  if (mob_proto) {
    for (i = 0; i <= (int)top_of_mobt; i++) {
      free_mobile_strings(&mob_proto[i]);
      free_proto_script(&mob_proto[i], MOB_TRIGGER);
    }
    free(mob_proto);
    mob_proto = NULL;
  }
  free(mob_index);
  mob_index = NULL;

  if (zone_table) {
    for (i = 0; i <= (int)top_of_zone_table; i++) {
      free(zone_table[i].name);
      free(zone_table[i].builders);
      if (zone_table[i].cmd) {
        int j;

        for (j = 0; zone_table[i].cmd[j].command != 'S'; j++) {
          free(zone_table[i].cmd[j].sarg1);
          free(zone_table[i].cmd[j].sarg2);
        }
        free(zone_table[i].cmd);
      }
    }
    free(zone_table);
    zone_table = NULL;
  }

  if (trig_index) {
    for (i = 0; i < top_of_trigt; i++) {
      if (trig_index[i]) {
        if (trig_index[i]->proto) {
          free(trig_index[i]->proto->name);
          free(trig_index[i]->proto);
        }
        free(trig_index[i]);
      }
    }
    free(trig_index);
    trig_index = NULL;
    top_of_trigt = 0;
  }

  if (logfile) {
    fclose(logfile);
    logfile = NULL;
  }
}

/* 1. redit: W) Copy followed by X) Delete deletes the edited room, not source */
static void test_redit_delete_after_copy_targets_edited_room(void)
{
  struct descriptor_data *d = make_builder("Builder");
  open_redit(d, 3001);

  feed_redit(d, "w");
  feed_redit(d, "3002"); /* copies room 3002 (which also has a trigger) */
  TEST_ASSERT_NOT_NULL(OLC_SCRIPT(d));

  clear_output();
  feed_redit(d, "x");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Are you sure you want to delete room 3001? "));
  TEST_ASSERT_EQUAL_INT(REDIT_DELETE, OLC_MODE(d));

  clear_output();
  feed_redit(d, "y");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Room deleted."));
  TEST_ASSERT_NULL(d->olc);
  TEST_ASSERT_EQUAL_INT(CON_PLAYING, STATE(d));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3001));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, real_room(3002));
}

/* 2. oedit: W) Copy followed by X) Delete deletes the edited object, not source */
static void test_oedit_delete_after_copy_targets_edited_object(void)
{
  struct descriptor_data *d = make_builder("Builder");
  open_oedit(d, 3001);

  feed_oedit(d, "w");
  feed_oedit(d, "3002"); /* copies object 3002 (which also has a trigger) */
  TEST_ASSERT_NOT_NULL(OLC_SCRIPT(d));

  clear_output();
  feed_oedit(d, "x");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Are you sure you want to delete object 3001? "));
  TEST_ASSERT_EQUAL_INT(OEDIT_DELETE, OLC_MODE(d));

  clear_output();
  feed_oedit(d, "y");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Object deleted."));
  TEST_ASSERT_NULL(d->olc);
  TEST_ASSERT_EQUAL_INT(CON_PLAYING, STATE(d));
  TEST_ASSERT_EQUAL_UINT16(NOTHING, real_object(3001));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOTHING, real_object(3002));
}

/* 3. oedit: deleting after a lower-vnum object was removed still targets OLC_NUM */
static void test_oedit_delete_after_table_shift_targets_edited_object(void)
{
  struct descriptor_data *d = make_builder("Builder");
  open_oedit(d, 3002);

  /* Another builder deletes 3000; 3002 shifts from rnum 2 to rnum 1. */
  TEST_ASSERT_NOT_EQUAL_UINT16(NOTHING, delete_object(real_object(3000)));
  TEST_ASSERT_EQUAL_UINT16(1, real_object(3002));

  clear_output();
  feed_oedit(d, "x");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Are you sure you want to delete object 3002? "));

  clear_output();
  feed_oedit(d, "y");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Object deleted."));
  TEST_ASSERT_EQUAL_UINT16(NOTHING, real_object(3002));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOTHING, real_object(3001));
}

/* 4. medit: W) Copy of last mobile + X) Delete deletes edited mobile safely */
static void test_medit_delete_after_copy_targets_edited_mobile(void)
{
  struct descriptor_data *d = make_builder("Builder");
  open_medit(d, 3001);

  feed_medit(d, "w");
  feed_medit(d, "3002"); /* rnum == top_of_mobt, also has a trigger */
  TEST_ASSERT_NOT_NULL(OLC_SCRIPT(d));

  clear_output();
  feed_medit(d, "x");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Are you sure you want to delete mobile 3001? "));
  TEST_ASSERT_EQUAL_INT(MEDIT_DELETE, OLC_MODE(d));

  clear_output();
  feed_medit(d, "y");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Mobile deleted."));
  TEST_ASSERT_NULL(d->olc);
  TEST_ASSERT_EQUAL_INT(CON_PLAYING, STATE(d));
  TEST_ASSERT_EQUAL_UINT16(NOBODY, real_mobile(3001));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOBODY, real_mobile(3002));
}

/* 5. Unsaved records refuse X) Delete up front without touching copied source */
static void test_unsaved_records_refuse_delete_upfront(void)
{
  struct descriptor_data *dr = make_builder("RoomBuilder");
  struct descriptor_data *do_ = make_builder("ObjBuilder");
  struct descriptor_data *dm = make_builder("MobBuilder");

  open_redit(dr, 3099);
  feed_redit(dr, "w");
  feed_redit(dr, "3001");
  clear_output();
  feed_redit(dr, "x");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "never been saved"));
  TEST_ASSERT_NOT_NULL(dr->olc);
  TEST_ASSERT_EQUAL_INT(REDIT_MAIN_MENU, OLC_MODE(dr));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, real_room(3001));

  open_oedit(do_, 3099);
  feed_oedit(do_, "w");
  feed_oedit(do_, "3001");
  clear_output();
  feed_oedit(do_, "x");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "never been saved"));
  TEST_ASSERT_NOT_NULL(do_->olc);
  TEST_ASSERT_EQUAL_INT(OEDIT_MAIN_MENU, OLC_MODE(do_));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOTHING, real_object(3001));

  open_medit(dm, 3099);
  feed_medit(dm, "w");
  feed_medit(dm, "3001");
  clear_output();
  feed_medit(dm, "x");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "never been saved"));
  TEST_ASSERT_NOT_NULL(dm->olc);
  TEST_ASSERT_EQUAL_INT(MEDIT_MAIN_MENU, OLC_MODE(dm));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOBODY, real_mobile(3001));
}

/* 6. Failed confirmation keeps editor open and logs no SYSERR in medit */
static void test_failed_delete_keeps_session_open_and_no_syserr(void)
{
  char logbuf[4096];
  struct descriptor_data *dr = make_builder("RoomBuilder");
  struct descriptor_data *do_ = make_builder("ObjBuilder");
  struct descriptor_data *dm = make_builder("MobBuilder");

  /* Room 0 (The Void): exists so X prompts, but delete_room(0) refuses. */
  open_redit(dr, 0);
  feed_redit(dr, "x");
  TEST_ASSERT_EQUAL_INT(REDIT_DELETE, OLC_MODE(dr));
  clear_output();
  feed_redit(dr, "y");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Couldn't delete the room!"));
  TEST_ASSERT_NOT_NULL(dr->olc);
  TEST_ASSERT_EQUAL_INT(REDIT_MAIN_MENU, OLC_MODE(dr));
  TEST_ASSERT_EQUAL_INT(CON_REDIT, STATE(dr));

  /* Object disappears between X prompt and 'y' confirmation. */
  open_oedit(do_, 3001);
  feed_oedit(do_, "x");
  TEST_ASSERT_EQUAL_INT(OEDIT_DELETE, OLC_MODE(do_));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOTHING, delete_object(real_object(3001)));
  clear_output();
  feed_oedit(do_, "y");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Couldn't delete the object!"));
  TEST_ASSERT_NOT_NULL(do_->olc);
  TEST_ASSERT_EQUAL_INT(OEDIT_MAIN_MENU, OLC_MODE(do_));
  TEST_ASSERT_EQUAL_INT(CON_OEDIT, STATE(do_));

  /* Mobile disappears between X prompt and 'y' confirmation: no SYSERR. */
  open_medit(dm, 3001);
  feed_medit(dm, "x");
  TEST_ASSERT_EQUAL_INT(MEDIT_DELETE, OLC_MODE(dm));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOBODY, delete_mobile(real_mobile(3001)));
  clear_output();
  feed_medit(dm, "y");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Couldn't delete the mobile!"));
  TEST_ASSERT_NOT_NULL(dm->olc);
  TEST_ASSERT_EQUAL_INT(MEDIT_MAIN_MENU, OLC_MODE(dm));
  TEST_ASSERT_EQUAL_INT(CON_MEDIT, STATE(dm));

  read_log(logbuf, sizeof(logbuf));
  TEST_ASSERT_NULL_MESSAGE(strstr(logbuf, "SYSERR"), logbuf);
}

/* 7. medit: W) Copy onto an existing mobile keeps the edited mobile's rnum/vnum */
static void test_medit_copy_onto_existing_preserves_target_rnum_and_vnum(void)
{
  struct descriptor_data *d = make_builder("Builder");

  GET_LEVEL(&mob_proto[0]) = 25;
  open_medit(d, 3001);

  feed_medit(d, "w");
  feed_medit(d, "3000");

  /* Before saving, the working copy must already carry the edited mobile's rnum. */
  TEST_ASSERT_EQUAL_UINT16(1, GET_MOB_RNUM(OLC_MOB(d)));
  TEST_ASSERT_EQUAL_INT(25, GET_LEVEL(OLC_MOB(d)));

  feed_medit(d, "q");
  feed_medit(d, "y");

  TEST_ASSERT_NULL(d->olc);
  TEST_ASSERT_EQUAL_INT(CON_PLAYING, STATE(d));
  TEST_ASSERT_EQUAL_UINT16(1, real_mobile(3001));
  TEST_ASSERT_EQUAL_UINT16(1, GET_MOB_RNUM(&mob_proto[1]));
  TEST_ASSERT_EQUAL_UINT16(3001, GET_MOB_VNUM(&mob_proto[1]));
  TEST_ASSERT_EQUAL_INT(25, GET_LEVEL(&mob_proto[1]));
  TEST_ASSERT_EQUAL_STRING("mobile 3000", GET_ALIAS(&mob_proto[1]));
  TEST_ASSERT_EQUAL_UINT16(0, GET_MOB_RNUM(&mob_proto[0]));
  TEST_ASSERT_EQUAL_UINT16(3000, GET_MOB_VNUM(&mob_proto[0]));
}

/* 8. medit: W) Copy onto an unsaved mobile keeps NOBODY even if source is deleted */
static void test_medit_copy_onto_new_mobile_keeps_nobody_rnum(void)
{
  struct descriptor_data *d = make_builder("Builder");

  open_medit(d, 3099);
  feed_medit(d, "w");
  feed_medit(d, "3002"); /* rnum == top_of_mobt */

  TEST_ASSERT_EQUAL_UINT16(NOBODY, GET_MOB_RNUM(OLC_MOB(d)));

  /* Deleting the copied source shrinks mob_proto; cancelling must still free cleanly. */
  TEST_ASSERT_NOT_EQUAL_UINT16(NOBODY, delete_mobile(real_mobile(3002)));
  feed_medit(d, "q");
  feed_medit(d, "n");

  TEST_ASSERT_NULL(d->olc);
  TEST_ASSERT_EQUAL_INT(CON_PLAYING, STATE(d));
}

/* 9. add_mobile: existing target updates rnum before check_mobile_strings() */
static void test_add_mobile_existing_fixes_nobody_rnum_before_string_check(void)
{
  struct char_data draft;
  char logbuf[4096];
  int rnum;

  clear_char(&draft);
  GET_MOB_RNUM(&draft) = NOBODY;
  draft.player_specials = &dummy_mob;
  SET_BIT_AR(MOB_FLAGS(&draft), MOB_ISNPC);
  GET_ALIAS(&draft) = strdup("");
  GET_SDESC(&draft) = strdup("draft mob");
  GET_LDESC(&draft) = strdup("A draft mob stands here.\r\n");
  GET_DDESC(&draft) = strdup("A draft mobile.\r\n");

  rnum = add_mobile(&draft, 3001);

  TEST_ASSERT_EQUAL_INT(1, rnum);
  TEST_ASSERT_EQUAL_UINT16(1, GET_MOB_RNUM(&draft));
  TEST_ASSERT_EQUAL_UINT16(1, GET_MOB_RNUM(&mob_proto[1]));
  TEST_ASSERT_EQUAL_UINT16(3001, GET_MOB_VNUM(&mob_proto[1]));

  read_log(logbuf, sizeof(logbuf));
  TEST_ASSERT_NOT_NULL_MESSAGE(strstr(logbuf, "Mob #3001 has an invalid alias list."), logbuf);

  free_mobile_strings(&draft);
}

static void open_sedit(struct descriptor_data *d, shop_vnum vnum,
                       mob_rnum keeper, const obj_rnum *products, int nprod)
{
  int i;
  CREATE(d->olc, struct oasis_olc_data, 1);
  OLC_ZNUM(d) = real_zone_by_thing(vnum);
  OLC_NUM(d) = vnum;
  CREATE(OLC_SHOP(d), struct shop_data, 1);
  S_KEEPER(OLC_SHOP(d)) = keeper;
  S_NOITEM1(OLC_SHOP(d)) = strdup("%s Sorry.");
  S_NOITEM2(OLC_SHOP(d)) = strdup("%s Nope.");
  S_NOCASH1(OLC_SHOP(d)) = strdup("%s Broke.");
  S_NOCASH2(OLC_SHOP(d)) = strdup("%s Poor.");
  S_NOBUY(OLC_SHOP(d)) = strdup("%s No buy.");
  S_BUY(OLC_SHOP(d)) = strdup("%s Buy %d.");
  S_SELL(OLC_SHOP(d)) = strdup("%s Sell %d.");
  CREATE(OLC_SHOP(d)->producing, obj_vnum, nprod + 1);
  for (i = 0; i < nprod; i++)
    S_PRODUCT(OLC_SHOP(d), i) = products[i];
  S_PRODUCT(OLC_SHOP(d), nprod) = NOTHING;
  CREATE(S_ROOMS(OLC_SHOP(d)), room_rnum, 1);
  S_ROOM(OLC_SHOP(d), 0) = NOWHERE;
  CREATE(S_NAMELISTS(OLC_SHOP(d)), struct shop_buy_data, 1);
  S_BUYTYPE(OLC_SHOP(d), 0) = NOTHING;
  OLC_MODE(d) = SEDIT_MAIN_MENU;
  STATE(d) = CON_SEDIT;
}

static void open_zedit(struct descriptor_data *d, room_vnum vnum,
                       const struct reset_com *cmds, int ncmds)
{
  int i;
  zone_rnum znum = real_zone_by_thing(vnum);
  CREATE(d->olc, struct oasis_olc_data, 1);
  OLC_ZNUM(d) = znum;
  OLC_NUM(d) = vnum;
  CREATE(OLC_ZONE(d), struct zone_data, 1);
  OLC_ZONE(d)->name = strdup(zone_table[znum].name ? zone_table[znum].name : "Zone");
  OLC_ZONE(d)->builders = strdup(zone_table[znum].builders ? zone_table[znum].builders : "None.");
  OLC_ZONE(d)->bot = zone_table[znum].bot;
  OLC_ZONE(d)->top = zone_table[znum].top;
  OLC_ZONE(d)->lifespan = zone_table[znum].lifespan;
  OLC_ZONE(d)->reset_mode = zone_table[znum].reset_mode;
  OLC_ZONE(d)->min_level = -1;
  OLC_ZONE(d)->max_level = -1;
  CREATE(OLC_ZONE(d)->cmd, struct reset_com, 1);
  OLC_ZONE(d)->cmd[0].command = 'S';
  for (i = 0; i < ncmds; i++) {
    struct reset_com copy = cmds[i];
    add_cmd_to_list(&OLC_ZONE(d)->cmd, &copy, i);
  }
  OLC_MODE(d) = ZEDIT_MAIN_MENU;
  STATE(d) = CON_ZEDIT;
}

/* 10. Deleting a room updates other open redit exits and zedit commands */
static void test_redit_delete_updates_other_open_redit_and_zedit(void)
{
  struct descriptor_data *del = make_builder("Deleter");
  struct descriptor_data *dr = make_builder("OtherRedit");
  struct descriptor_data *dz1 = make_builder("OtherZedit");
  struct descriptor_data *dz2 = make_builder("MidEditDoorZedit");
  struct descriptor_data *dz3 = make_builder("MidEditVarZedit");
  room_rnum r3000 = real_room(3000);
  room_rnum r3002 = real_room(3002);
  struct reset_com cmds1[6];
  struct reset_com cmds2[1];
  struct reset_com cmds3[1];

  /* Other redit: NORTH -> deleted (3000), EAST -> top_of_world (3002), SOUTH -> NOWHERE. */
  open_redit(dr, 3050);
  CREATE(OLC_ROOM(dr)->dir_option[NORTH], struct room_direction_data, 1);
  OLC_ROOM(dr)->dir_option[NORTH]->to_room = r3000;
  CREATE(OLC_ROOM(dr)->dir_option[EAST], struct room_direction_data, 1);
  OLC_ROOM(dr)->dir_option[EAST]->to_room = r3002;
  CREATE(OLC_ROOM(dr)->dir_option[SOUTH], struct room_direction_data, 1);
  OLC_ROOM(dr)->dir_option[SOUTH]->to_room = NOWHERE;

  /* zedit opened on surviving room 3002 holds M/O/D/R/T/V commands for r3002. */
  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'M'; cmds1[0].arg3 = r3002;
  cmds1[1].command = 'O'; cmds1[1].arg3 = r3002;
  cmds1[2].command = 'D'; cmds1[2].arg1 = r3002; cmds1[2].arg2 = SOUTH;
  cmds1[3].command = 'R'; cmds1[3].arg1 = r3002;
  cmds1[4].command = 'T'; cmds1[4].arg3 = r3002;
  cmds1[5].command = 'V'; cmds1[5].arg3 = r3002;
  open_zedit(dz1, 3002, cmds1, 6);

  /* Mid-edit 'D' on surviving higher room 3002 shifts arg1 cleanly. */
  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'D'; cmds2[0].arg1 = r3002;
  open_zedit(dz2, 3002, cmds2, 1);
  OLC_MODE(dz2) = ZEDIT_ARG2;
  OLC_VAL(dz2) = 0;

  /* Mid-edit 'V' at ZEDIT_SARG1 on room 3002 shifts arg3 cleanly. */
  memset(cmds3, 0, sizeof(cmds3));
  cmds3[0].command = 'V'; cmds3[0].arg3 = r3002;
  open_zedit(dz3, 3002, cmds3, 1);
  OLC_MODE(dz3) = ZEDIT_SARG1;
  OLC_VAL(dz3) = 0;

  /* Delete room 3000 (rnum 1); room 3002 shifts from 3 to 2. */
  open_redit(del, 3000);
  clear_output();
  feed_redit(del, "x");
  feed_redit(del, "y");
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3000));
  TEST_ASSERT_EQUAL_UINT16(2, real_room(3002));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Room 3000 has been deleted; 1 exit"));

  /* Other redit's exits are updated and redrawing the menu is ASan-clean. */
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, OLC_ROOM(dr)->dir_option[NORTH]->to_room);
  TEST_ASSERT_EQUAL_UINT16(real_room(3002), OLC_ROOM(dr)->dir_option[EAST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, OLC_ROOM(dr)->dir_option[SOUTH]->to_room);
  clear_output();
  feed_redit(dr, "z");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "3002"));

  /* Open zedit commands on surviving room 3002 all shift down; door dir untouched. */
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz1)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz1)->cmd[0].arg3);
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(dz1)->cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz1)->cmd[1].arg3);
  TEST_ASSERT_EQUAL_CHAR('D', OLC_ZONE(dz1)->cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz1)->cmd[2].arg1);
  TEST_ASSERT_EQUAL_INT(SOUTH, OLC_ZONE(dz1)->cmd[2].arg2);
  TEST_ASSERT_EQUAL_CHAR('R', OLC_ZONE(dz1)->cmd[3].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz1)->cmd[3].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', OLC_ZONE(dz1)->cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz1)->cmd[4].arg3);
  TEST_ASSERT_EQUAL_CHAR('V', OLC_ZONE(dz1)->cmd[5].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz1)->cmd[5].arg3);

  /* Mid-edit sessions on surviving room 3002 keep their mode with shifted rnums. */
  TEST_ASSERT_EQUAL_CHAR('D', OLC_ZONE(dz2)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz2)->cmd[0].arg1);
  TEST_ASSERT_EQUAL_INT(ZEDIT_ARG2, OLC_MODE(dz2));

  TEST_ASSERT_EQUAL_CHAR('V', OLC_ZONE(dz3)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz3)->cmd[0].arg3);
  TEST_ASSERT_EQUAL_INT(ZEDIT_SARG1, OLC_MODE(dz3));
}

/* 11. Deleting an object updates open sedit produce lists and zedit commands */
static void test_oedit_delete_updates_other_open_sedit_and_zedit(void)
{
  struct descriptor_data *del = make_builder("Deleter");
  struct descriptor_data *ds = make_builder("OtherSedit");
  struct descriptor_data *dz1 = make_builder("OtherZedit");
  struct descriptor_data *dz2 = make_builder("MidEditCancelled");
  struct descriptor_data *dz3 = make_builder("MidEditUnpopulatedArg3");
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);
  obj_rnum o2 = real_object(3002);
  obj_rnum products[3] = { o0, o1, o2 };
  struct reset_com cmds1[7];
  struct reset_com cmds2[1];
  struct reset_com cmds3[1];

  open_sedit(ds, 3000, NOBODY, products, 3);

  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'O'; cmds1[0].arg1 = o1;
  cmds1[1].command = 'G'; cmds1[1].arg1 = o2;
  cmds1[2].command = 'E'; cmds1[2].arg1 = o0;
  cmds1[3].command = 'P'; cmds1[3].arg1 = o0; cmds1[3].arg3 = o1;
  cmds1[4].command = 'P'; cmds1[4].arg1 = o2; cmds1[4].arg3 = o0;
  cmds1[5].command = 'R'; cmds1[5].arg2 = o1;
  cmds1[6].command = 'R'; cmds1[6].arg2 = o2;
  open_zedit(dz1, 3000, cmds1, 7);

  /* Mid-edit 'P' with arg1 == deleted object -> cancelled & back to main menu. */
  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'P'; cmds2[0].arg1 = o1; cmds2[0].arg3 = 9999;
  open_zedit(dz2, 3000, cmds2, 1);
  OLC_MODE(dz2) = ZEDIT_ARG3;
  OLC_VAL(dz2) = 0;

  /* Mid-edit 'P' at ZEDIT_ARG3: arg1 shifts, unpopulated arg3 is not inspected. */
  memset(cmds3, 0, sizeof(cmds3));
  cmds3[0].command = 'P'; cmds3[0].arg1 = o2; cmds3[0].arg3 = o1;
  open_zedit(dz3, 3000, cmds3, 1);
  OLC_MODE(dz3) = ZEDIT_ARG3;
  OLC_VAL(dz3) = 0;

  /* Delete object 3001 (rnum 1); 3002 shifts from 2 to 1. */
  open_oedit(del, 3001);
  feed_oedit(del, "x");
  feed_oedit(del, "y");
  TEST_ASSERT_EQUAL_UINT16(NOTHING, real_object(3001));
  TEST_ASSERT_EQUAL_UINT16(1, real_object(3002));

  /* Open sedit produce list dropped 3001 and shifted 3002 down. */
  TEST_ASSERT_EQUAL_UINT16(real_object(3000), S_PRODUCT(OLC_SHOP(ds), 0));
  TEST_ASSERT_EQUAL_UINT16(real_object(3002), S_PRODUCT(OLC_SHOP(ds), 1));
  TEST_ASSERT_EQUAL_UINT16(NOTHING, S_PRODUCT(OLC_SHOP(ds), 2));

  /* Open zedit commands updated cleanly. */
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz1)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(dz1)->cmd[0].orig_cmd);
  TEST_ASSERT_EQUAL_CHAR('G', OLC_ZONE(dz1)->cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), OLC_ZONE(dz1)->cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('E', OLC_ZONE(dz1)->cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), OLC_ZONE(dz1)->cmd[2].arg1);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz1)->cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('P', OLC_ZONE(dz1)->cmd[3].orig_cmd);
  TEST_ASSERT_EQUAL_CHAR('P', OLC_ZONE(dz1)->cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), OLC_ZONE(dz1)->cmd[4].arg1);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), OLC_ZONE(dz1)->cmd[4].arg3);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz1)->cmd[5].command);
  TEST_ASSERT_EQUAL_CHAR('R', OLC_ZONE(dz1)->cmd[5].orig_cmd);
  TEST_ASSERT_EQUAL_CHAR('R', OLC_ZONE(dz1)->cmd[6].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), OLC_ZONE(dz1)->cmd[6].arg2);

  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz2)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT(ZEDIT_MAIN_MENU, OLC_MODE(dz2));

  TEST_ASSERT_EQUAL_CHAR('P', OLC_ZONE(dz3)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), OLC_ZONE(dz3)->cmd[0].arg1);
  TEST_ASSERT_EQUAL_INT(ZEDIT_ARG3, OLC_MODE(dz3));
}

/* 12. Deleting a mobile updates open medit rnums, sedit keepers, and zedit 'M' */
static void test_medit_delete_updates_other_open_medit_sedit_and_zedit(void)
{
  struct descriptor_data *del = make_builder("Deleter");
  struct descriptor_data *dm1 = make_builder("TopMobEditor");
  struct descriptor_data *dm2 = make_builder("SameMobEditor");
  struct descriptor_data *dm3 = make_builder("CopiedNewMobEditor");
  struct descriptor_data *ds1 = make_builder("DeletedKeeperShop");
  struct descriptor_data *ds2 = make_builder("ShiftedKeeperShop");
  struct descriptor_data *ds3 = make_builder("NoKeeperShop");
  struct descriptor_data *dz1 = make_builder("OtherZedit");
  struct descriptor_data *dz2 = make_builder("MidEditZedit");
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);
  mob_rnum m2 = real_mobile(3002);
  struct reset_com cmds1[3];
  struct reset_com cmds2[1];

  /* dm1 edits the highest-index mobile (3002, rnum == top_of_mobt). */
  open_medit(dm1, 3002);
  /* dm2 holds the rnum of the mobile about to be deleted (3001). */
  open_medit(dm2, 3001);
  TEST_ASSERT_EQUAL_UINT16(m1, GET_MOB_RNUM(OLC_MOB(dm2)));
  /* dm3 copied 3001 onto an unsaved vnum; master (#388) keeps its rnum NOBODY. */
  open_medit(dm3, 3099);
  feed_medit(dm3, "w");
  feed_medit(dm3, "3001");
  TEST_ASSERT_EQUAL_UINT16(NOBODY, GET_MOB_RNUM(OLC_MOB(dm3)));

  open_sedit(ds1, 3000, m1, NULL, 0);
  open_sedit(ds2, 3001, m2, NULL, 0);
  open_sedit(ds3, 3002, NOBODY, NULL, 0);

  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'M'; cmds1[0].arg1 = m0;
  cmds1[1].command = 'M'; cmds1[1].arg1 = m1;
  cmds1[2].command = 'M'; cmds1[2].arg1 = m2;
  open_zedit(dz1, 3000, cmds1, 3);

  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'M'; cmds2[0].arg1 = m1;
  open_zedit(dz2, 3000, cmds2, 1);
  OLC_MODE(dz2) = ZEDIT_ARG2;
  OLC_VAL(dz2) = 0;

  /* Delete mobile 3001 (rnum 1); 3002 shifts from 2 to 1. */
  open_medit(del, 3001);
  clear_output();
  feed_medit(del, "x");
  feed_medit(del, "y");
  TEST_ASSERT_EQUAL_UINT16(NOBODY, real_mobile(3001));
  TEST_ASSERT_EQUAL_UINT16(1, real_mobile(3002));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Mobile 3001 has been deleted and cleared as keeper"));

  /* Other open medit sessions have updated rnums and quit cleanly under ASan. */
  TEST_ASSERT_EQUAL_UINT16(real_mobile(3002), GET_MOB_RNUM(OLC_MOB(dm1)));
  TEST_ASSERT_EQUAL_UINT16(NOBODY, GET_MOB_RNUM(OLC_MOB(dm2)));
  TEST_ASSERT_EQUAL_UINT16(NOBODY, GET_MOB_RNUM(OLC_MOB(dm3)));
  OLC_VAL(dm1) = 1;
  feed_medit(dm1, "q");
  feed_medit(dm1, "n");
  TEST_ASSERT_NULL(dm1->olc);
  OLC_VAL(dm2) = 1;
  feed_medit(dm2, "q");
  feed_medit(dm2, "n");
  TEST_ASSERT_NULL(dm2->olc);
  feed_medit(dm3, "q");
  feed_medit(dm3, "n");
  TEST_ASSERT_NULL(dm3->olc);

  /* Open sedit keepers updated; NOBODY stays NOBODY. */
  TEST_ASSERT_EQUAL_UINT16(NOBODY, S_KEEPER(OLC_SHOP(ds1)));
  TEST_ASSERT_EQUAL_UINT16(real_mobile(3002), S_KEEPER(OLC_SHOP(ds2)));
  TEST_ASSERT_EQUAL_UINT16(NOBODY, S_KEEPER(OLC_SHOP(ds3)));

  /* Open zedit 'M' commands updated and mid-edit session pulled to main menu. */
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz1)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), OLC_ZONE(dz1)->cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz1)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz1)->cmd[1].orig_cmd);
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz1)->cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3002), OLC_ZONE(dz1)->cmd[2].arg1);

  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz2)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT(ZEDIT_MAIN_MENU, OLC_MODE(dz2));
}

/* 13. Deleting a room updates diagonal draft exits even with diagonals disabled */
static void test_redit_delete_renumbers_diagonal_draft_exit(void)
{
  struct descriptor_data *del = make_builder("Deleter");
  struct descriptor_data *dr = make_builder("OtherRedit");
  int saved = CONFIG_DIAGONAL_DIRS;

  CONFIG_DIAGONAL_DIRS = TRUE;
  open_redit(dr, 3050);
  CREATE(OLC_ROOM(dr)->dir_option[NORTHEAST], struct room_direction_data, 1);
  OLC_ROOM(dr)->dir_option[NORTHEAST]->to_room = real_room(3002);
  CREATE(OLC_ROOM(dr)->dir_option[SOUTHWEST], struct room_direction_data, 1);
  OLC_ROOM(dr)->dir_option[SOUTHWEST]->to_room = real_room(3000);

  CONFIG_DIAGONAL_DIRS = FALSE;
  open_redit(del, 3000);
  feed_redit(del, "x");
  feed_redit(del, "y");
  CONFIG_DIAGONAL_DIRS = saved;

  TEST_ASSERT_EQUAL_UINT16(real_room(3002), OLC_ROOM(dr)->dir_option[NORTHEAST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, OLC_ROOM(dr)->dir_option[SOUTHWEST]->to_room);
}

/* 14. Deleting a room refuses while another builder has zedit open on that room */
static void test_redit_delete_refuses_when_zedit_targets_room(void)
{
  struct descriptor_data *del = make_builder("Deleter");
  struct descriptor_data *dz = make_builder("ZoneEditor");
  struct reset_com cmds[1];
  char logbuf[4096];

  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'D';
  cmds[0].arg1 = real_room(3000);
  cmds[0].arg2 = NORTH;
  open_zedit(dz, 3000, cmds, 1);

  /* Builder edits the zone name in zedit before someone tries to delete room 3000. */
  feed_zedit(dz, "z");
  feed_zedit(dz, "Renamed Zone");
  TEST_ASSERT_EQUAL_INT(1, OLC_ZONE(dz)->number);

  /* Case A: upfront refusal when pressing X while zedit holds room 3000. */
  open_redit(del, 3000);
  clear_output();
  feed_redit(del, "x");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "currently open in zedit by ZoneEditor"));
  TEST_ASSERT_EQUAL_INT(REDIT_MAIN_MENU, OLC_MODE(del));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, real_room(3000));

  /* Case B: confirmation-time refusal if zedit opens between X and Y. */
  OLC_MODE(del) = REDIT_DELETE;
  clear_output();
  feed_redit(del, "y");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "currently open in zedit by ZoneEditor"));
  TEST_ASSERT_EQUAL_INT(REDIT_MAIN_MENU, OLC_MODE(del));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, real_room(3000));

  /* zedit builder saves their zone header cleanly with no SYSERR. */
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);
  TEST_ASSERT_EQUAL_STRING("Renamed Zone", zone_table[1].name);

  read_log(logbuf, sizeof(logbuf));
  TEST_ASSERT_NULL_MESSAGE(strstr(logbuf, "SYSERR"), logbuf);

  /* Once zedit exits, deleting room 3000 succeeds. */
  feed_redit(del, "x");
  feed_redit(del, "y");
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3000));
}

/* 15. Saving zedit preserves surviving G/E/P siblings, drops '*', and rejects orphaned G */
static void test_zedit_save_preserves_siblings_and_drops_disabled_commands(void)
{
  struct descriptor_data *del_obj = make_builder("ObjDeleter");
  struct descriptor_data *del_mob = make_builder("MobDeleter");
  struct descriptor_data *dz1 = make_builder("ObjSiblingZedit");
  struct descriptor_data *dz2 = make_builder("MobOrphanZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);
  obj_rnum o2 = real_object(3002);
  struct reset_com cmds1[8];
  struct reset_com cmds2[3];

  /* Part A: M, G(o1), G(o2), E(o1), E(o0), O(o0), P(o1->o0), P(o2->o0). */
  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'M'; cmds1[0].arg1 = m0; cmds1[0].arg2 = 1; cmds1[0].arg3 = r3000;
  cmds1[1].command = 'G'; cmds1[1].if_flag = 1; cmds1[1].arg1 = o1; cmds1[1].arg2 = 5;
  cmds1[2].command = 'G'; cmds1[2].if_flag = 1; cmds1[2].arg1 = o2; cmds1[2].arg2 = 5;
  cmds1[3].command = 'E'; cmds1[3].if_flag = 1; cmds1[3].arg1 = o1; cmds1[3].arg2 = 5; cmds1[3].arg3 = 0;
  cmds1[4].command = 'E'; cmds1[4].if_flag = 1; cmds1[4].arg1 = o0; cmds1[4].arg2 = 5; cmds1[4].arg3 = 1;
  cmds1[5].command = 'O'; cmds1[5].arg1 = o0; cmds1[5].arg2 = 1; cmds1[5].arg3 = r3000;
  cmds1[6].command = 'P'; cmds1[6].if_flag = 1; cmds1[6].arg1 = o1; cmds1[6].arg2 = 5; cmds1[6].arg3 = o0;
  cmds1[7].command = 'P'; cmds1[7].if_flag = 1; cmds1[7].arg1 = o2; cmds1[7].arg2 = 5; cmds1[7].arg3 = o0;
  open_zedit(dz1, 3000, cmds1, 8);
  OLC_ZONE(dz1)->age = 1;

  /* Delete object 3001; 3002 shifts to rnum 1. */
  open_oedit(del_obj, 3001);
  feed_oedit(del_obj, "x");
  feed_oedit(del_obj, "y");

  /* Save zedit: surviving G(3002), E(3000), and P(3002->3000) must survive with no '*'. */
  feed_zedit(dz1, "q");
  feed_zedit(dz1, "y");
  TEST_ASSERT_NULL(dz1->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)m0, zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[3].arg1);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), zone_table[1].cmd[4].arg1);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[4].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);

  /* Part B: M(m0), M(m1), G(o0). Deleting m1 must NOT attach G(o0) to m0. */
  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'M'; cmds2[0].arg1 = m0; cmds2[0].arg2 = 1; cmds2[0].arg3 = r3000;
  cmds2[1].command = 'M'; cmds2[1].arg1 = m1; cmds2[1].arg2 = 1; cmds2[1].arg3 = r3000;
  cmds2[2].command = 'G'; cmds2[2].if_flag = 1; cmds2[2].arg1 = real_object(3000); cmds2[2].arg2 = 5;
  open_zedit(dz2, 3000, cmds2, 3);
  OLC_ZONE(dz2)->age = 1;

  open_medit(del_mob, 3001);
  feed_medit(del_mob, "x");
  feed_medit(del_mob, "y");

  feed_zedit(dz2, "q");
  feed_zedit(dz2, "y");
  TEST_ASSERT_NULL(dz2->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 16. Deleting an object refreshes sedit products and cancels SEDIT_DELETE_PRODUCT */
static void test_oedit_delete_refreshes_sedit_delete_product_prompt(void)
{
  struct descriptor_data *del = make_builder("ObjDeleter");
  struct descriptor_data *ds = make_builder("ShopEditor");
  obj_rnum products[3] = {
    real_object(3000), real_object(3001), real_object(3002)
  };

  /* Shop lists 0=3000, 1=3001, 2=3002; builder enters Delete Product prompt. */
  open_sedit(ds, 3000, NOBODY, products, 3);
  feed_sedit(ds, "p");
  feed_sedit(ds, "d");
  TEST_ASSERT_EQUAL_INT(SEDIT_DELETE_PRODUCT, OLC_MODE(ds));

  /* Another builder deletes 3000; rows shift to 0=3001, 1=3002. */
  open_oedit(del, 3000);
  clear_output();
  feed_oedit(del, "x");
  feed_oedit(del, "y");

  TEST_ASSERT_EQUAL_INT(SEDIT_PRODUCTS_MENU, OLC_MODE(ds));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "3001"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "3002"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "pending deletion was cancelled"));
  TEST_ASSERT_EQUAL_UINT16(real_object(3001), S_PRODUCT(OLC_SHOP(ds), 0));
  TEST_ASSERT_EQUAL_UINT16(real_object(3002), S_PRODUCT(OLC_SHOP(ds), 1));
  TEST_ASSERT_EQUAL_UINT16(NOTHING, S_PRODUCT(OLC_SHOP(ds), 2));

  /* An in-flight "1" (intended for old row 1 = 3001) must NOT remove 3002. */
  feed_sedit(ds, "1");
  TEST_ASSERT_EQUAL_UINT16(real_object(3001), S_PRODUCT(OLC_SHOP(ds), 0));
  TEST_ASSERT_EQUAL_UINT16(real_object(3002), S_PRODUCT(OLC_SHOP(ds), 1));
  TEST_ASSERT_EQUAL_UINT16(NOTHING, S_PRODUCT(OLC_SHOP(ds), 2));

  /* Re-selecting from the updated list removes 3001 (row 0) cleanly. */
  feed_sedit(ds, "p");
  feed_sedit(ds, "d");
  feed_sedit(ds, "0");
  TEST_ASSERT_EQUAL_UINT16(real_object(3002), S_PRODUCT(OLC_SHOP(ds), 0));
  TEST_ASSERT_EQUAL_UINT16(NOTHING, S_PRODUCT(OLC_SHOP(ds), 1));
}

/* 17. Saving zedit drops orphaned mobile/object T and V instead of moving them */
static void test_zedit_save_drops_orphaned_tv_for_deleted_mob_and_obj(void)
{
  struct descriptor_data *del_mob = make_builder("MobDeleter");
  struct descriptor_data *del_obj1 = make_builder("ObjDeleter1");
  struct descriptor_data *del_obj2 = make_builder("ObjDeleter2");
  struct descriptor_data *dz_mob = make_builder("MobTvZedit");
  struct descriptor_data *dz_obj = make_builder("ObjTvZedit");
  struct descriptor_data *dz_give = make_builder("GiveTvZedit");
  struct descriptor_data *dz_keep = make_builder("SurvivingTvZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);
  obj_rnum o2 = real_object(3002);
  struct reset_com cmds_mob[4];
  struct reset_com cmds_obj[4];
  struct reset_com cmds_give[4];
  struct reset_com cmds_keep[7];

  /* Case A: M(m0), M(m1), T(MOB_TRIGGER), V(MOB_TRIGGER) -> delete m1. */
  memset(cmds_mob, 0, sizeof(cmds_mob));
  cmds_mob[0].command = 'M'; cmds_mob[0].arg1 = m0; cmds_mob[0].arg2 = 1; cmds_mob[0].arg3 = r3000;
  cmds_mob[1].command = 'M'; cmds_mob[1].arg1 = m1; cmds_mob[1].arg2 = 1; cmds_mob[1].arg3 = r3000;
  cmds_mob[2].command = 'T'; cmds_mob[2].if_flag = 1; cmds_mob[2].arg1 = MOB_TRIGGER; cmds_mob[2].arg2 = 0; cmds_mob[2].arg3 = r3000;
  cmds_mob[3].command = 'V'; cmds_mob[3].if_flag = 1; cmds_mob[3].arg1 = MOB_TRIGGER; cmds_mob[3].arg2 = 0; cmds_mob[3].arg3 = r3000;
  open_zedit(dz_mob, 3000, cmds_mob, 4);
  OLC_ZONE(dz_mob)->age = 1;

  open_medit(del_mob, 3001);
  feed_medit(del_mob, "x");
  feed_medit(del_mob, "y");

  feed_zedit(dz_mob, "q");
  feed_zedit(dz_mob, "y");
  TEST_ASSERT_NULL(dz_mob->olc);

  /* T and V belonged to deleted m1 and must not move onto m0. */
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);

  /* Case B: O(o0), O(o1), T(OBJ_TRIGGER), V(OBJ_TRIGGER) -> delete o1. */
  memset(cmds_obj, 0, sizeof(cmds_obj));
  cmds_obj[0].command = 'O'; cmds_obj[0].arg1 = o0; cmds_obj[0].arg2 = 1; cmds_obj[0].arg3 = r3000;
  cmds_obj[1].command = 'O'; cmds_obj[1].arg1 = o1; cmds_obj[1].arg2 = 1; cmds_obj[1].arg3 = r3000;
  cmds_obj[2].command = 'T'; cmds_obj[2].if_flag = 1; cmds_obj[2].arg1 = OBJ_TRIGGER; cmds_obj[2].arg2 = 0; cmds_obj[2].arg3 = r3000;
  cmds_obj[3].command = 'V'; cmds_obj[3].if_flag = 1; cmds_obj[3].arg1 = OBJ_TRIGGER; cmds_obj[3].arg2 = 0; cmds_obj[3].arg3 = r3000;
  open_zedit(dz_obj, 3000, cmds_obj, 4);
  OLC_ZONE(dz_obj)->age = 1;

  open_oedit(del_obj1, 3001);
  feed_oedit(del_obj1, "x");
  feed_oedit(del_obj1, "y");

  feed_zedit(dz_obj, "q");
  feed_zedit(dz_obj, "y");
  TEST_ASSERT_NULL(dz_obj->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);

  /* Case C: M(m0), G(o0), G(o2), T(OBJ_TRIGGER) -> delete o2 (now rnum 1). */
  o0 = real_object(3000);
  o2 = real_object(3002);
  memset(cmds_give, 0, sizeof(cmds_give));
  cmds_give[0].command = 'M'; cmds_give[0].arg1 = real_mobile(3000); cmds_give[0].arg2 = 1; cmds_give[0].arg3 = r3000;
  cmds_give[1].command = 'G'; cmds_give[1].if_flag = 1; cmds_give[1].arg1 = o0; cmds_give[1].arg2 = 5;
  cmds_give[2].command = 'G'; cmds_give[2].if_flag = 1; cmds_give[2].arg1 = o2; cmds_give[2].arg2 = 5;
  cmds_give[3].command = 'T'; cmds_give[3].if_flag = 1; cmds_give[3].arg1 = OBJ_TRIGGER; cmds_give[3].arg2 = 0; cmds_give[3].arg3 = r3000;
  open_zedit(dz_give, 3000, cmds_give, 4);
  OLC_ZONE(dz_give)->age = 1;

  open_oedit(del_obj2, 3002);
  feed_oedit(del_obj2, "x");
  feed_oedit(del_obj2, "y");

  feed_zedit(dz_give, "q");
  feed_zedit(dz_give, "y");
  TEST_ASSERT_NULL(dz_give->olc);

  /* G(o0) survives, but T(OBJ_TRIGGER) for deleted G(o2) does not move to o0. */
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);

  /* Case D: Valid T/V targeting surviving loads and rooms are all preserved. */
  memset(cmds_keep, 0, sizeof(cmds_keep));
  cmds_keep[0].command = 'M'; cmds_keep[0].arg1 = real_mobile(3000); cmds_keep[0].arg2 = 1; cmds_keep[0].arg3 = r3000;
  cmds_keep[1].command = 'T'; cmds_keep[1].if_flag = 1; cmds_keep[1].arg1 = MOB_TRIGGER; cmds_keep[1].arg2 = 0; cmds_keep[1].arg3 = r3000;
  cmds_keep[2].command = 'V'; cmds_keep[2].if_flag = 1; cmds_keep[2].arg1 = MOB_TRIGGER; cmds_keep[2].arg2 = 0; cmds_keep[2].arg3 = r3000;
  cmds_keep[3].command = 'O'; cmds_keep[3].arg1 = real_object(3000); cmds_keep[3].arg2 = 1; cmds_keep[3].arg3 = r3000;
  cmds_keep[4].command = 'T'; cmds_keep[4].if_flag = 1; cmds_keep[4].arg1 = OBJ_TRIGGER; cmds_keep[4].arg2 = 0; cmds_keep[4].arg3 = r3000;
  cmds_keep[5].command = 'V'; cmds_keep[5].if_flag = 1; cmds_keep[5].arg1 = OBJ_TRIGGER; cmds_keep[5].arg2 = 0; cmds_keep[5].arg3 = r3000;
  cmds_keep[6].command = 'T'; cmds_keep[6].if_flag = 0; cmds_keep[6].arg1 = WLD_TRIGGER; cmds_keep[6].arg2 = 0; cmds_keep[6].arg3 = r3000;
  open_zedit(dz_keep, 3000, cmds_keep, 7);
  OLC_ZONE(dz_keep)->age = 1;

  feed_zedit(dz_keep, "q");
  feed_zedit(dz_keep, "y");
  TEST_ASSERT_NULL(dz_keep->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('V', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_CHAR('V', zone_table[1].cmd[5].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[6].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[7].command);
}

/* 18. Deleting a mobile/object cleans dependent live zone_table commands too */
static void test_live_zone_table_cleans_dependent_cmds_on_mob_and_obj_delete(void)
{
  struct descriptor_data *del_mob = make_builder("MobDeleter");
  struct descriptor_data *del_obj = make_builder("ObjDeleter");
  struct descriptor_data *dz = make_builder("RoomYZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  room_rnum rZ = real_room(3002);
  mob_rnum mA = real_mobile(3000);
  mob_rnum mB = real_mobile(3001);
  mob_rnum mC = real_mobile(3002);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);
  obj_rnum o2 = real_object(3002);
  struct reset_com y_cmds[4];

  /* Seed live zone_table with M(A in X), M(B in Y), G(o0), T(OBJ_TRIGGER), E(o2), M(C in Z). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 7);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = mA; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = mB; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'G'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = o0; zone_table[1].cmd[2].arg2 = 5;
  zone_table[1].cmd[3].command = 'T'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = OBJ_TRIGGER; zone_table[1].cmd[3].arg2 = 0; zone_table[1].cmd[3].arg3 = rY;
  zone_table[1].cmd[4].command = 'E'; zone_table[1].cmd[4].if_flag = 1; zone_table[1].cmd[4].arg1 = o2; zone_table[1].cmd[4].arg2 = 5; zone_table[1].cmd[4].arg3 = 0;
  zone_table[1].cmd[5].command = 'M'; zone_table[1].cmd[5].arg1 = mC; zone_table[1].cmd[5].arg2 = 1; zone_table[1].cmd[5].arg3 = rZ;
  zone_table[1].cmd[6].command = 'S';

  /* Open zedit on room Y holding Y's commands. */
  y_cmds[0] = zone_table[1].cmd[1];
  y_cmds[1] = zone_table[1].cmd[2];
  y_cmds[2] = zone_table[1].cmd[3];
  y_cmds[3] = zone_table[1].cmd[4];
  open_zedit(dz, 3001, y_cmds, 4);
  OLC_ZONE(dz)->age = 1;

  /* Delete mobile B (3001); dependent G/T/E in live table must go with it. */
  open_medit(del_mob, 3001);
  feed_medit(del_mob, "x");
  feed_medit(del_mob, "y");

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3002), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);

  /* Saving zedit on room Y must leave only M(A in X) and M(C in Z). */
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3002), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);

  /* Live object delete also cleans up immediately following OBJ_TRIGGER T/V. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = o0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = o1; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'T'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = OBJ_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = rY;
  zone_table[1].cmd[3].command = 'V'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = OBJ_TRIGGER; zone_table[1].cmd[3].arg2 = 0; zone_table[1].cmd[3].arg3 = rY;
  zone_table[1].cmd[4].command = 'S';

  open_oedit(del_obj, 3001);
  feed_oedit(del_obj, "x");
  feed_oedit(del_obj, "y");

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 19. Saving zedit keeps P when its named container survives an unrelated O delete */
static void test_zedit_save_keeps_p_targeting_surviving_named_container(void)
{
  struct descriptor_data *del = make_builder("ObjDeleter");
  struct descriptor_data *dz1 = make_builder("KeepNamedContainerZedit");
  struct descriptor_data *dz2 = make_builder("DropUnloadedContainerZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum chest = real_object(3000);
  obj_rnum lamp = real_object(3001);
  obj_rnum key = real_object(3002);
  struct reset_com cmds1[3];
  struct reset_com cmds2[2];

  /* O(chest), O(lamp), P(key -> chest) with if_flag = 0. */
  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'O'; cmds1[0].arg1 = chest; cmds1[0].arg2 = 1; cmds1[0].arg3 = r3000;
  cmds1[1].command = 'O'; cmds1[1].arg1 = lamp; cmds1[1].arg2 = 1; cmds1[1].arg3 = r3000;
  cmds1[2].command = 'P'; cmds1[2].if_flag = 0; cmds1[2].arg1 = key; cmds1[2].arg2 = 1; cmds1[2].arg3 = chest;
  open_zedit(dz1, 3000, cmds1, 3);
  OLC_ZONE(dz1)->age = 1;

  /* O(lamp), P(key -> chest) where chest was NOT loaded in this room. */
  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'O'; cmds2[0].arg1 = lamp; cmds2[0].arg2 = 1; cmds2[0].arg3 = r3000;
  cmds2[1].command = 'P'; cmds2[1].if_flag = 0; cmds2[1].arg1 = key; cmds2[1].arg2 = 1; cmds2[1].arg3 = chest;
  open_zedit(dz2, 3001, cmds2, 2);
  OLC_ZONE(dz2)->age = 1;

  /* Delete unrelated lamp (3001); key (3002) shifts to rnum 1. */
  open_oedit(del, 3001);
  feed_oedit(del, "x");
  feed_oedit(del, "y");

  /* Room 3000: chest survived, so P(key -> chest) must be preserved. */
  feed_zedit(dz1, "q");
  feed_zedit(dz1, "y");
  TEST_ASSERT_NULL(dz1->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[1].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);

  /* Room 3001: lamp was the only object load and chest is not loaded here -> P dropped. */
  feed_zedit(dz2, "q");
  feed_zedit(dz2, "y");
  TEST_ASSERT_NULL(dz2->olc);

  /* Room 3000's two commands remain; nothing was added for room 3001. */
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 20. Deleting a room resets matching S_ROOMS in open sedit without shifting higher vnums */
static void test_redit_delete_updates_open_sedit_rooms_and_save_preserves_zero(void)
{
  struct descriptor_data *del = make_builder("RoomDeleter");
  struct descriptor_data *ds = make_builder("ShopEditor");
  struct shop_data live_shop;

  /* Seed a live shop 3000 operating in rooms 3001 and 3002. */
  memset(&live_shop, 0, sizeof(live_shop));
  S_NUM(&live_shop) = 3000;
  S_KEEPER(&live_shop) = NOBODY;
  S_NOITEM1(&live_shop) = strdup("%s Sorry.");
  S_NOITEM2(&live_shop) = strdup("%s Nope.");
  S_NOCASH1(&live_shop) = strdup("%s Broke.");
  S_NOCASH2(&live_shop) = strdup("%s Poor.");
  S_NOBUY(&live_shop) = strdup("%s No buy.");
  S_BUY(&live_shop) = strdup("%s Buy %d.");
  S_SELL(&live_shop) = strdup("%s Sell %d.");
  CREATE(S_PRODUCTS(&live_shop), obj_vnum, 1);
  S_PRODUCT(&live_shop, 0) = NOTHING;
  CREATE(S_ROOMS(&live_shop), room_vnum, 3);
  S_ROOM(&live_shop, 0) = 3001;
  S_ROOM(&live_shop, 1) = 3002;
  S_ROOM(&live_shop, 2) = NOWHERE;
  CREATE(S_NAMELISTS(&live_shop), struct shop_buy_data, 1);
  S_BUYTYPE(&live_shop, 0) = NOTHING;
  add_shop(&live_shop);
  free(S_NOITEM1(&live_shop));
  free(S_NOITEM2(&live_shop));
  free(S_NOCASH1(&live_shop));
  free(S_NOCASH2(&live_shop));
  free(S_NOBUY(&live_shop));
  free(S_BUY(&live_shop));
  free(S_SELL(&live_shop));
  free(S_PRODUCTS(&live_shop));
  free(S_ROOMS(&live_shop));
  free(S_NAMELISTS(&live_shop));

  /* Open sedit on shop 3000 before deleting room 3001. */
  CREATE(ds->olc, struct oasis_olc_data, 1);
  OLC_ZNUM(ds) = real_zone_by_thing(3000);
  OLC_NUM(ds) = 3000;
  sedit_setup_existing(ds, real_shop(3000));
  OLC_MODE(ds) = SEDIT_MAIN_MENU;
  STATE(ds) = CON_SEDIT;

  open_redit(del, 3001);
  clear_output();
  feed_redit(del, "x");
  feed_redit(del, "y");
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3001));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Room 3001 has been deleted; 1 room entry"));

  /* Both live shop_index and open sedit draft reset 3001 -> 0 and keep 3002 unchanged. */
  TEST_ASSERT_EQUAL_UINT16(0, SHOP_ROOM(0, 0));
  TEST_ASSERT_EQUAL_UINT16(3002, SHOP_ROOM(0, 1));
  TEST_ASSERT_EQUAL_UINT16(0, S_ROOM(OLC_SHOP(ds), 0));
  TEST_ASSERT_EQUAL_UINT16(3002, S_ROOM(OLC_SHOP(ds), 1));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, S_ROOM(OLC_SHOP(ds), 2));

  /* Saving the already-open shop must NOT restore deleted room 3001. */
  OLC_VAL(ds) = 1;
  feed_sedit(ds, "q");
  feed_sedit(ds, "y");
  TEST_ASSERT_NULL(ds->olc);
  TEST_ASSERT_EQUAL_UINT16(0, SHOP_ROOM(0, 0));
  TEST_ASSERT_EQUAL_UINT16(3002, SHOP_ROOM(0, 1));
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, SHOP_ROOM(0, 2));
}

/* 21. Ordinary zedit save preserves OBJ/MOB T/V across a room-targeted T/V */
static void test_zedit_save_preserves_tv_across_room_trigger(void)
{
  struct descriptor_data *dz1 = make_builder("ObjRoomTrigZedit");
  struct descriptor_data *dz2 = make_builder("MobRoomTrigZedit");
  room_rnum r3000 = real_room(3000);
  room_rnum r3001 = real_room(3001);
  obj_rnum chest = real_object(3000);
  mob_rnum mob = real_mobile(3000);
  struct reset_com cmds1[3];
  struct reset_com cmds2[4];

  /* Room 3000: O(chest), T(room), T(object) -- nothing deleted. */
  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'O'; cmds1[0].arg1 = chest; cmds1[0].arg2 = 1; cmds1[0].arg3 = r3000;
  cmds1[1].command = 'T'; cmds1[1].if_flag = 1; cmds1[1].arg1 = WLD_TRIGGER; cmds1[1].arg2 = 0; cmds1[1].arg3 = r3000;
  cmds1[2].command = 'T'; cmds1[2].if_flag = 1; cmds1[2].arg1 = OBJ_TRIGGER; cmds1[2].arg2 = 0; cmds1[2].arg3 = r3000;
  open_zedit(dz1, 3000, cmds1, 3);
  OLC_ZONE(dz1)->age = 1;
  feed_zedit(dz1, "q");
  feed_zedit(dz1, "y");
  TEST_ASSERT_NULL(dz1->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)chest, zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT(WLD_TRIGGER, zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT(OBJ_TRIGGER, zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);

  /* Room 3001: M(mob), T(room), T(mob), V(mob) -- nothing deleted. */
  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'M'; cmds2[0].arg1 = mob; cmds2[0].arg2 = 1; cmds2[0].arg3 = r3001;
  cmds2[1].command = 'T'; cmds2[1].if_flag = 1; cmds2[1].arg1 = WLD_TRIGGER; cmds2[1].arg2 = 0; cmds2[1].arg3 = r3001;
  cmds2[2].command = 'T'; cmds2[2].if_flag = 1; cmds2[2].arg1 = MOB_TRIGGER; cmds2[2].arg2 = 0; cmds2[2].arg3 = r3001;
  cmds2[3].command = 'V'; cmds2[3].if_flag = 1; cmds2[3].arg1 = MOB_TRIGGER; cmds2[3].arg2 = 0; cmds2[3].arg3 = r3001;
  cmds2[3].sarg1 = "flag";
  cmds2[3].sarg2 = "on";
  open_zedit(dz2, 3001, cmds2, 4);
  OLC_ZONE(dz2)->age = 1;
  feed_zedit(dz2, "q");
  feed_zedit(dz2, "y");
  TEST_ASSERT_NULL(dz2->olc);

  /* Room 3001's 4 commands were inserted at the front, followed by room 3000's 3. */
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT(WLD_TRIGGER, zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT(MOB_TRIGGER, zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_CHAR('V', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT(MOB_TRIGGER, zone_table[1].cmd[3].arg1);
  TEST_ASSERT_EQUAL_STRING("flag", zone_table[1].cmd[3].sarg1);
  TEST_ASSERT_EQUAL_STRING("on", zone_table[1].cmd[3].sarg2);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[5].command);
  TEST_ASSERT_EQUAL_INT(WLD_TRIGGER, zone_table[1].cmd[5].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[6].command);
  TEST_ASSERT_EQUAL_INT(OBJ_TRIGGER, zone_table[1].cmd[6].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[7].command);
}

/* 22. Deleting a mobile cleans G/E across intervening ground O loads (zone 292 pattern) */
static void test_medit_delete_cleans_ge_across_intervening_ground_objects(void)
{
  struct descriptor_data *del = make_builder("MobDeleter");
  struct descriptor_data *dz = make_builder("RoomYZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum mSentinel = real_mobile(3000);
  mob_rnum mLeonna = real_mobile(3001);
  mob_rnum mNext = real_mobile(3002);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);
  obj_rnum o2 = real_object(3002);

  /* Live zone table mirrors stock zone 292:
   * M(Sentinel in X), M(Leonna in Y), O(ground1), O(ground2), T(obj for ground2),
   * E(jerkin), T(room), T(obj for jerkin), E(sword), G(key), M(Next in Y). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 12);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = mSentinel; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = mLeonna;   zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].arg1 = o0;        zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rY;
  zone_table[1].cmd[3].command = 'O'; zone_table[1].cmd[3].arg1 = o1;        zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = rY;
  zone_table[1].cmd[4].command = 'T'; zone_table[1].cmd[4].if_flag = 1; zone_table[1].cmd[4].arg1 = OBJ_TRIGGER; zone_table[1].cmd[4].arg2 = 0; zone_table[1].cmd[4].arg3 = rY;
  zone_table[1].cmd[5].command = 'E'; zone_table[1].cmd[5].if_flag = 1; zone_table[1].cmd[5].arg1 = o2; zone_table[1].cmd[5].arg2 = 1; zone_table[1].cmd[5].arg3 = WEAR_BODY;
  zone_table[1].cmd[6].command = 'T'; zone_table[1].cmd[6].if_flag = 1; zone_table[1].cmd[6].arg1 = WLD_TRIGGER; zone_table[1].cmd[6].arg2 = 0; zone_table[1].cmd[6].arg3 = rY;
  zone_table[1].cmd[7].command = 'T'; zone_table[1].cmd[7].if_flag = 1; zone_table[1].cmd[7].arg1 = OBJ_TRIGGER; zone_table[1].cmd[7].arg2 = 0; zone_table[1].cmd[7].arg3 = rY;
  zone_table[1].cmd[8].command = 'E'; zone_table[1].cmd[8].if_flag = 1; zone_table[1].cmd[8].arg1 = o0; zone_table[1].cmd[8].arg2 = 1; zone_table[1].cmd[8].arg3 = WEAR_WIELD;
  zone_table[1].cmd[9].command = 'G'; zone_table[1].cmd[9].if_flag = 1; zone_table[1].cmd[9].arg1 = o1; zone_table[1].cmd[9].arg2 = 1;
  zone_table[1].cmd[10].command = 'M'; zone_table[1].cmd[10].arg1 = mNext; zone_table[1].cmd[10].arg2 = 1; zone_table[1].cmd[10].arg3 = rY;
  zone_table[1].cmd[11].command = 'S';

  /* Also open zedit on room Y with room Y's 10 commands. */
  open_zedit(dz, 3001, &zone_table[1].cmd[1], 10);
  OLC_ZONE(dz)->age = 1;

  /* Delete Leonna (3001); mNext (3002) shifts to rnum 1. */
  open_medit(del, 3001);
  feed_medit(del, "x");
  feed_medit(del, "y");

  /* Live table: Sentinel, both ground Os, ground2's OBJ_TRIGGER, WLD_TRIGGER,
   * and Next survive; Leonna's E/E/G and jerkin's OBJ_TRIGGER are all gone. */
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)o0, zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)o1, zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT(OBJ_TRIGGER, zone_table[1].cmd[3].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT(WLD_TRIGGER, zone_table[1].cmd[4].arg1);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[5].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3002), zone_table[1].cmd[5].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[6].command);

  /* Saving the open zedit on room Y keeps the same surviving commands and does
   * not reintroduce Leonna's E/G. */
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)o0, zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)o1, zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT(OBJ_TRIGGER, zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT(WLD_TRIGGER, zone_table[1].cmd[3].arg1);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3002), zone_table[1].cmd[4].arg1);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[5].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[5].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[6].command);
}

/* 23. Deleting an object cleans dependent OBJ_TRIGGER T/V across a WLD_TRIGGER */
static void test_oedit_delete_cleans_obj_tv_across_room_trigger(void)
{
  struct descriptor_data *del = make_builder("ObjDeleter");
  room_rnum r3000 = real_room(3000);
  obj_rnum oA = real_object(3000);
  obj_rnum oB = real_object(3001);
  obj_rnum oC = real_object(3002);

  /* Live zone table with no zedit open:
   * O(A), O(B), T(room), T(obj for B), V(obj for B), O(C), T(obj for C). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 8);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oA; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oB; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = r3000;
  zone_table[1].cmd[2].command = 'T'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = WLD_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = r3000;
  zone_table[1].cmd[3].command = 'T'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = OBJ_TRIGGER; zone_table[1].cmd[3].arg2 = 0; zone_table[1].cmd[3].arg3 = r3000;
  zone_table[1].cmd[4].command = 'V'; zone_table[1].cmd[4].if_flag = 1; zone_table[1].cmd[4].arg1 = OBJ_TRIGGER; zone_table[1].cmd[4].arg2 = 0; zone_table[1].cmd[4].arg3 = r3000;
  zone_table[1].cmd[4].sarg1 = strdup("b_var");
  zone_table[1].cmd[4].sarg2 = strdup("b_val");
  zone_table[1].cmd[5].command = 'O'; zone_table[1].cmd[5].arg1 = oC; zone_table[1].cmd[5].arg2 = 1; zone_table[1].cmd[5].arg3 = r3000;
  zone_table[1].cmd[6].command = 'T'; zone_table[1].cmd[6].if_flag = 1; zone_table[1].cmd[6].arg1 = OBJ_TRIGGER; zone_table[1].cmd[6].arg2 = 0; zone_table[1].cmd[6].arg3 = r3000;
  zone_table[1].cmd[7].command = 'S';

  open_oedit(del, 3001);
  feed_oedit(del, "x");
  feed_oedit(del, "y");

  /* O(A), T(room), O(C) (shifted), and C's T(obj) survive; B's T/V are gone. */
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT(WLD_TRIGGER, zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT(OBJ_TRIGGER, zone_table[1].cmd[3].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);
}

/* 24. Removing live/draft V commands frees sarg1/sarg2 once with no leak or UAF */
static void test_zone_v_cmd_sarg_ownership_no_leak_or_uaf(void)
{
  struct descriptor_data *del1 = make_builder("MobDeleter1");
  struct descriptor_data *del2 = make_builder("MobDeleter2");
  struct descriptor_data *dz = make_builder("VarZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);
  mob_rnum m2 = real_mobile(3002);

  /* Case A: delete mobile with a live V command and no zedit open. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m1; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = 'V'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = MOB_TRIGGER; zone_table[1].cmd[1].arg2 = 0; zone_table[1].cmd[1].arg3 = r3000;
  zone_table[1].cmd[1].sarg1 = strdup("orphan_name");
  zone_table[1].cmd[1].sarg2 = strdup("orphan_val");
  zone_table[1].cmd[2].command = 'S';

  open_medit(del1, 3001);
  feed_medit(del1, "x");
  feed_medit(del1, "y");
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[0].command);

  /* Case B: live zone_table and open zedit both hold deep copies of V sarg1/sarg2. */
  m0 = real_mobile(3000);
  m2 = real_mobile(3002);
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = 'V'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = MOB_TRIGGER; zone_table[1].cmd[1].arg2 = 0; zone_table[1].cmd[1].arg3 = r3000;
  zone_table[1].cmd[1].sarg1 = strdup("alive_name");
  zone_table[1].cmd[1].sarg2 = strdup("alive_val");
  zone_table[1].cmd[2].command = 'M'; zone_table[1].cmd[2].arg1 = m2; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = r3000;
  zone_table[1].cmd[3].command = 'V'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = MOB_TRIGGER; zone_table[1].cmd[3].arg2 = 0; zone_table[1].cmd[3].arg3 = r3000;
  zone_table[1].cmd[3].sarg1 = strdup("dead_name");
  zone_table[1].cmd[3].sarg2 = strdup("dead_val");
  zone_table[1].cmd[4].command = 'S';

  open_zedit(dz, 3000, zone_table[1].cmd, 4);
  OLC_ZONE(dz)->age = 1;

  /* Delete mobile 3002: frees live dead_name/dead_val; zedit draft keeps its own copies. */
  open_medit(del2, 3002);
  feed_medit(del2, "x");
  feed_medit(del2, "y");

  TEST_ASSERT_EQUAL_STRING("alive_name", OLC_ZONE(dz)->cmd[1].sarg1);
  TEST_ASSERT_EQUAL_STRING("dead_name", OLC_ZONE(dz)->cmd[3].sarg1);
  TEST_ASSERT_EQUAL_STRING("dead_val", OLC_ZONE(dz)->cmd[3].sarg2);

  /* Overwrite V[1]'s sarg1/sarg2 via zedit_parse to verify old copies are freed. */
  feed_zedit(dz, "e");
  feed_zedit(dz, "1");
  feed_zedit(dz, "v");
  feed_zedit(dz, "0");
  feed_zedit(dz, "0");
  feed_zedit(dz, "updated_name");
  feed_zedit(dz, "updated_val");

  /* Save zedit: drops dead_name/dead_val, deep-copies updated_name/updated_val
   * to zone_table, and cleanup_olc frees the draft copies cleanly. */
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('V', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_STRING("updated_name", zone_table[1].cmd[1].sarg1);
  TEST_ASSERT_EQUAL_STRING("updated_val", zone_table[1].cmd[1].sarg2);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

static void open_zedit_from_live(struct descriptor_data *d, room_vnum vnum)
{
  room_rnum rnum = real_room(vnum);
  CREATE(d->olc, struct oasis_olc_data, 1);
  OLC_ZNUM(d) = real_zone_by_thing(vnum);
  OLC_NUM(d) = vnum;
  zedit_setup(d, rnum);
  STATE(d) = CON_ZEDIT;
}

/* 25. Real zedit_setup() reconciles cross-room G owned by a deleted mobile */
static void test_zedit_setup_reconciles_cross_room_owner_on_mob_delete(void)
{
  struct descriptor_data *del = make_builder("MobDeleter");
  struct descriptor_data *dx = make_builder("RoomXZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum mA = real_mobile(3000);
  mob_rnum mB = real_mobile(3001);
  obj_rnum oChest = real_object(3000);
  obj_rnum oItem = real_object(3001);

  /* Live zone table across two rooms:
   * M(A in X), M(B in Y), O(chest in X), G(item for B).
   * zedit_setup(X) pulls G(item) into X's draft (inheriting cmd_room == X
   * from O(chest in X)) even though M(B in Y) is excluded from X's draft. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = mA;     zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = mB;     zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].arg1 = oChest; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rX;
  zone_table[1].cmd[3].command = 'G'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = oItem; zone_table[1].cmd[3].arg2 = 1;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(dx, 3000);
  TEST_ASSERT_EQUAL_INT(3, count_commands(OLC_ZONE(dx)->cmd));
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dx)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(dx)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('G', OLC_ZONE(dx)->cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dx)->cmd[2].owner_type);
  TEST_ASSERT_EQUAL_UINT16(mB, OLC_ZONE(dx)->cmd[2].owner_rnum);

  /* Delete B (3001): live table drops M(B) and G(item), and X's draft
   * disables G(item) in place. */
  open_medit(del, 3001);
  feed_medit(del, "x");
  feed_medit(del, "y");

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dx)->cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('G', OLC_ZONE(dx)->cmd[2].orig_cmd);

  /* Save a header-only edit on X: zone name updates, G(item) is NOT restored. */
  feed_zedit(dx, "z");
  feed_zedit(dx, "Renamed Zone");
  TEST_ASSERT_EQUAL_INT(1, OLC_ZONE(dx)->number);
  TEST_ASSERT_EQUAL_INT(0, OLC_ZONE(dx)->age);
  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);

  TEST_ASSERT_EQUAL_STRING("Renamed Zone", zone_table[1].name);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 26. Saving zedit keeps P when a mobile's G supplied the container and an unrelated O is deleted */
static void test_zedit_save_keeps_p_for_mob_carried_container_after_unrelated_o_delete(void)
{
  struct descriptor_data *del = make_builder("ObjDeleter");
  struct descriptor_data *dz = make_builder("BackpackZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum mOwner = real_mobile(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oLamp = real_object(3001);
  obj_rnum oKey = real_object(3002);

  /* M(owner), G(bag), O(lamp), P(key -> bag, if_flag=0). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = mOwner; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = 'G'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = oBag;  zone_table[1].cmd[1].arg2 = 1;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].arg1 = oLamp;  zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = r3000;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 0; zone_table[1].cmd[3].arg1 = oKey;  zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oBag;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(dz, 3000);
  OLC_ZONE(dz)->age = 1;

  /* Delete unrelated lamp (3001); key (3002) shifts to rnum 1. */
  open_oedit(del, 3001);
  feed_oedit(del, "x");
  feed_oedit(del, "y");

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  /* G(bag) supplied P.arg3, so P(key -> bag) survives. */
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[2].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 27. Deleting a mobile removes conditional P targeting a removed G/E container */
static void test_medit_delete_removes_conditional_p_for_removed_mob_bag(void)
{
  struct descriptor_data *del1 = make_builder("MobDeleter1");
  struct descriptor_data *del2 = make_builder("MobDeleter2");
  struct descriptor_data *dz = make_builder("BagZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum mB = real_mobile(3001);
  mob_rnum mC;
  obj_rnum oBag = real_object(3000);
  obj_rnum oKey = real_object(3002);

  /* Case A (no editor open): O(ground bag), M(B), G(bag), P(key -> bag, if_flag=1), T(obj). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 6);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oBag; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = mB;   zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = r3000;
  zone_table[1].cmd[2].command = 'G'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oBag; zone_table[1].cmd[2].arg2 = 1;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = oKey; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oBag;
  zone_table[1].cmd[4].command = 'T'; zone_table[1].cmd[4].if_flag = 1; zone_table[1].cmd[4].arg1 = OBJ_TRIGGER; zone_table[1].cmd[4].arg2 = 0; zone_table[1].cmd[4].arg3 = r3000;
  zone_table[1].cmd[5].command = 'S';

  open_medit(del1, 3001);
  feed_medit(del1, "x");
  feed_medit(del1, "y");

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)oBag, zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);

  /* Case B (with open zedit saved afterward): P is also dropped on save. */
  mC = real_mobile(3002);
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 6);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oBag; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = mC;   zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = r3000;
  zone_table[1].cmd[2].command = 'G'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oBag; zone_table[1].cmd[2].arg2 = 1;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = oKey; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oBag;
  zone_table[1].cmd[4].command = 'T'; zone_table[1].cmd[4].if_flag = 1; zone_table[1].cmd[4].arg1 = OBJ_TRIGGER; zone_table[1].cmd[4].arg2 = 0; zone_table[1].cmd[4].arg3 = r3000;
  zone_table[1].cmd[5].command = 'S';

  open_zedit_from_live(dz, 3000);
  OLC_ZONE(dz)->age = 1;

  open_medit(del2, 3002);
  feed_medit(del2, "x");
  feed_medit(del2, "y");

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)oBag, zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 28. Rejected ZEDIT_COMMAND_TYPE input ('S') preserves original command and list length */
static void test_zedit_rejected_command_type_preserves_command_and_list_length(void)
{
  struct descriptor_data *dz = make_builder("CmdTypeZedit");
  struct descriptor_data *del = make_builder("MobDeleter");
  room_rnum r3000 = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = m1; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = r3000;
  zone_table[1].cmd[2].command = 'V'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = MOB_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = r3000;
  zone_table[1].cmd[2].sarg1 = strdup("keep_name");
  zone_table[1].cmd[2].sarg2 = strdup("keep_val");
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dz, 3000);
  TEST_ASSERT_EQUAL_INT(3, count_commands(OLC_ZONE(dz)->cmd));

  /* Start editing row 0 and enter rejected 's' (the list terminator 'S'). */
  feed_zedit(dz, "e");
  feed_zedit(dz, "0");
  TEST_ASSERT_EQUAL_INT(ZEDIT_COMMAND_TYPE, OLC_MODE(dz));

  clear_output();
  feed_zedit(dz, "s");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Invalid choice"));
  TEST_ASSERT_EQUAL_INT(ZEDIT_COMMAND_TYPE, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT(3, count_commands(OLC_ZONE(dz)->cmd));
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('V', OLC_ZONE(dz)->cmd[2].command);
  TEST_ASSERT_EQUAL_STRING("keep_name", OLC_ZONE(dz)->cmd[2].sarg1);

  /* Concurrent deletion still sees row 1 past row 0, and disconnect cleanup
   * frees row 2's owned sarg1/sarg2 with zero leaks. */
  open_medit(del, 3001);
  feed_medit(del, "x");
  feed_medit(del, "y");
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz)->cmd[1].orig_cmd);

  cleanup_olc(dz, CLEANUP_ALL);
  TEST_ASSERT_NULL(dz->olc);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_redit_delete_after_copy_targets_edited_room);
  RUN_TEST(test_oedit_delete_after_copy_targets_edited_object);
  RUN_TEST(test_oedit_delete_after_table_shift_targets_edited_object);
  RUN_TEST(test_medit_delete_after_copy_targets_edited_mobile);
  RUN_TEST(test_unsaved_records_refuse_delete_upfront);
  RUN_TEST(test_failed_delete_keeps_session_open_and_no_syserr);
  RUN_TEST(test_medit_copy_onto_existing_preserves_target_rnum_and_vnum);
  RUN_TEST(test_medit_copy_onto_new_mobile_keeps_nobody_rnum);
  RUN_TEST(test_add_mobile_existing_fixes_nobody_rnum_before_string_check);
  RUN_TEST(test_redit_delete_updates_other_open_redit_and_zedit);
  RUN_TEST(test_oedit_delete_updates_other_open_sedit_and_zedit);
  RUN_TEST(test_medit_delete_updates_other_open_medit_sedit_and_zedit);
  RUN_TEST(test_redit_delete_renumbers_diagonal_draft_exit);
  RUN_TEST(test_redit_delete_refuses_when_zedit_targets_room);
  RUN_TEST(test_zedit_save_preserves_siblings_and_drops_disabled_commands);
  RUN_TEST(test_oedit_delete_refreshes_sedit_delete_product_prompt);
  RUN_TEST(test_zedit_save_drops_orphaned_tv_for_deleted_mob_and_obj);
  RUN_TEST(test_live_zone_table_cleans_dependent_cmds_on_mob_and_obj_delete);
  RUN_TEST(test_zedit_save_keeps_p_targeting_surviving_named_container);
  RUN_TEST(test_redit_delete_updates_open_sedit_rooms_and_save_preserves_zero);
  RUN_TEST(test_zedit_save_preserves_tv_across_room_trigger);
  RUN_TEST(test_medit_delete_cleans_ge_across_intervening_ground_objects);
  RUN_TEST(test_oedit_delete_cleans_obj_tv_across_room_trigger);
  RUN_TEST(test_zone_v_cmd_sarg_ownership_no_leak_or_uaf);
  RUN_TEST(test_zedit_setup_reconciles_cross_room_owner_on_mob_delete);
  RUN_TEST(test_zedit_save_keeps_p_for_mob_carried_container_after_unrelated_o_delete);
  RUN_TEST(test_medit_delete_removes_conditional_p_for_removed_mob_bag);
  RUN_TEST(test_zedit_rejected_command_type_preserves_command_and_list_length);
  return UNITY_END();
}
