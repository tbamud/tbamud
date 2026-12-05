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
  if (!world || top_of_world == NOWHERE)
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
  if (!zone_table || top_of_zone_table == NOWHERE)
    return NOWHERE;
  for (i = 0; i <= top_of_zone_table; i++)
    if (zone_table[i].number == vnum)
      return i;
  return NOWHERE;
}

trig_rnum real_trigger(trig_vnum vnum)
{
  int i;
  if (!trig_index)
    return NOTHING;
  for (i = 0; i < top_of_trigt; i++)
    if (trig_index[i] && trig_index[i]->vnum == vnum)
      return (trig_rnum)i;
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

/* 20. Rejected 's' at ZEDIT_COMMAND_TYPE does not hide later commands from deletion */
static void test_zedit_rejected_s_does_not_skip_object_delete_renumbering(void)
{
  struct descriptor_data *dz = make_builder("CmdTypeZedit");
  struct descriptor_data *del = make_builder("ObjDeleter");
  room_rnum r3000 = real_room(3000);
  struct reset_com cmds[2];

  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'M'; cmds[0].arg1 = real_mobile(3000); cmds[0].arg2 = 1; cmds[0].arg3 = r3000;
  cmds[1].command = 'O'; cmds[1].arg1 = real_object(3001); cmds[1].arg2 = 1; cmds[1].arg3 = r3000;
  open_zedit(dz, 3000, cmds, 2);

  /* Enter edit on row 0 and submit rejected 's' (the list terminator 'S'). */
  feed_zedit(dz, "e");
  feed_zedit(dz, "0");
  TEST_ASSERT_EQUAL_INT(ZEDIT_COMMAND_TYPE, OLC_MODE(dz));

  clear_output();
  feed_zedit(dz, "s");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Invalid choice"));
  TEST_ASSERT_EQUAL_INT(ZEDIT_COMMAND_TYPE, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT(2, count_commands(OLC_ZONE(dz)->cmd));

  /* Delete object 3000 during the retry prompt; object 3001 shifts from 1 to 0. */
  open_oedit(del, 3000);
  feed_oedit(del, "x");
  feed_oedit(del, "y");
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), OLC_ZONE(dz)->cmd[1].arg1);

  /* Retry row 0 with a valid command and save; row 1 must save as object 3001. */
  feed_zedit(dz, "m");
  feed_zedit(dz, "3000");
  feed_zedit(dz, "1");
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[1].arg1);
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

/* 21. Header-only zedit save preserves existing untagged '*' disabled entries */
static void test_zedit_header_only_save_preserves_untagged_disabled_star(void)
{
  struct descriptor_data *dz = make_builder("HeaderZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum o0 = real_object(3000);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = '*'; zone_table[1].cmd[1].orig_cmd = '\0'; /* boot-disabled '*' */
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = o0; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = r3000;
  zone_table[1].cmd[3].command = 'S';
  open_zedit_from_live(dz, 3000);

  /* Rename the zone only (header-only edit: number = 1, age = 0) and save. */
  feed_zedit(dz, "z");
  feed_zedit(dz, "Renamed Zone");
  TEST_ASSERT_EQUAL_INT(1, OLC_ZONE(dz)->number);
  TEST_ASSERT_EQUAL_INT(0, OLC_ZONE(dz)->age);
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  /* Existing untagged '*' must remain so the conditional O stays skipped. */
  TEST_ASSERT_EQUAL_STRING("Renamed Zone", zone_table[1].name);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('*', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT(1, zone_table[1].cmd[2].if_flag);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 22. delete_room: diagonal exits are updated and cleared when diagonals are disabled */
static void test_delete_room_updates_diagonal_exits_when_diagonals_disabled(void)
{
  struct room_direction_data *ne_exit, *nw_exit, *se_exit, *sw_exit;

  /* Room 3000 (rnum 1) has diagonal exits targeting room 3002 (rnum 3),
   * room 3001 (rnum 2, bare and described), and NOWHERE. */
  CREATE(ne_exit, struct room_direction_data, 1);
  ne_exit->to_room = real_room(3002);
  ne_exit->key = NOTHING;
  world[1].dir_option[NORTHEAST] = ne_exit;

  CREATE(nw_exit, struct room_direction_data, 1);
  nw_exit->to_room = real_room(3001);
  nw_exit->key = NOTHING;
  world[1].dir_option[NORTHWEST] = nw_exit;

  CREATE(se_exit, struct room_direction_data, 1);
  se_exit->to_room = real_room(3001);
  se_exit->key = NOTHING;
  se_exit->general_description = strdup("A rocky ledge.\r\n");
  world[1].dir_option[SOUTHEAST] = se_exit;

  CREATE(sw_exit, struct room_direction_data, 1);
  sw_exit->to_room = NOWHERE;
  sw_exit->key = NOTHING;
  sw_exit->general_description = strdup("An unfinished tunnel.\r\n");
  world[1].dir_option[SOUTHWEST] = sw_exit;

  CONFIG_DIAGONAL_DIRS = FALSE;
  TEST_ASSERT_TRUE(delete_room(real_room(3001)));

  TEST_ASSERT_EQUAL_UINT16(2, real_room(3002));
  TEST_ASSERT_NOT_NULL(world[1].dir_option[NORTHEAST]);
  TEST_ASSERT_EQUAL_UINT16(2, world[1].dir_option[NORTHEAST]->to_room);
  TEST_ASSERT_NULL(world[1].dir_option[NORTHWEST]);
  TEST_ASSERT_NOT_NULL(world[1].dir_option[SOUTHEAST]);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, world[1].dir_option[SOUTHEAST]->to_room);
  TEST_ASSERT_NOT_NULL(world[1].dir_option[SOUTHWEST]);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, world[1].dir_option[SOUTHWEST]->to_room);
}

/* 23. Saving zedit drops orphaned MOB/OBJ T/V after their target load is deleted */
static void test_zedit_save_drops_orphaned_tv_for_deleted_mob_and_obj(void)
{
  struct descriptor_data *del_mob = make_builder("MobDeleter");
  struct descriptor_data *del_obj = make_builder("ObjDeleter");
  struct descriptor_data *dz_mob = make_builder("MobTvZedit");
  struct descriptor_data *dz_obj = make_builder("ObjTvZedit");
  room_rnum r3000 = real_room(3000);
  room_rnum r3001 = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);
  struct reset_com mcmds[4];
  struct reset_com ocmds[4];

  /* Room 3000: M(A), M(B), T(MOB_TRIGGER), V(MOB_TRIGGER). */
  memset(mcmds, 0, sizeof(mcmds));
  mcmds[0].command = 'M'; mcmds[0].arg1 = m0; mcmds[0].arg2 = 1; mcmds[0].arg3 = r3000;
  mcmds[1].command = 'M'; mcmds[1].arg1 = m1; mcmds[1].arg2 = 1; mcmds[1].arg3 = r3000;
  mcmds[2].command = 'T'; mcmds[2].if_flag = 1; mcmds[2].arg1 = MOB_TRIGGER; mcmds[2].arg2 = 0; mcmds[2].arg3 = r3000;
  mcmds[3].command = 'V'; mcmds[3].if_flag = 1; mcmds[3].arg1 = MOB_TRIGGER; mcmds[3].arg2 = 0; mcmds[3].arg3 = r3000;
  open_zedit(dz_mob, 3000, mcmds, 4);
  OLC_ZONE(dz_mob)->age = 1;

  /* Room 3001: O(A), O(B), T(OBJ_TRIGGER), V(OBJ_TRIGGER). */
  memset(ocmds, 0, sizeof(ocmds));
  ocmds[0].command = 'O'; ocmds[0].arg1 = o0; ocmds[0].arg2 = 1; ocmds[0].arg3 = r3001;
  ocmds[1].command = 'O'; ocmds[1].arg1 = o1; ocmds[1].arg2 = 1; ocmds[1].arg3 = r3001;
  ocmds[2].command = 'T'; ocmds[2].if_flag = 1; ocmds[2].arg1 = OBJ_TRIGGER; ocmds[2].arg2 = 0; ocmds[2].arg3 = r3001;
  ocmds[3].command = 'V'; ocmds[3].if_flag = 1; ocmds[3].arg1 = OBJ_TRIGGER; ocmds[3].arg2 = 0; ocmds[3].arg3 = r3001;
  open_zedit(dz_obj, 3001, ocmds, 4);
  OLC_ZONE(dz_obj)->age = 1;

  open_medit(del_mob, 3001);
  feed_medit(del_mob, "x");
  feed_medit(del_mob, "y");

  feed_zedit(dz_mob, "q");
  feed_zedit(dz_mob, "y");
  TEST_ASSERT_NULL(dz_mob->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);

  open_oedit(del_obj, 3001);
  feed_oedit(del_obj, "x");
  feed_oedit(del_obj, "y");

  feed_zedit(dz_obj, "q");
  feed_zedit(dz_obj, "y");
  TEST_ASSERT_NULL(dz_obj->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 24. Live mobile/object delete cleans up dependent G/E/T/V in zone_table */
static void test_live_zone_table_cleans_dependent_cmds_on_mob_and_obj_delete(void)
{
  struct descriptor_data *del_mob = make_builder("MobDeleter");
  struct descriptor_data *del_obj = make_builder("ObjDeleter");
  struct descriptor_data *dz = make_builder("RoomYZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);
  mob_rnum m2 = real_mobile(3002);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 6);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = m1; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'G'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = o0; zone_table[1].cmd[2].arg2 = 1;
  zone_table[1].cmd[3].command = 'T'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = OBJ_TRIGGER; zone_table[1].cmd[3].arg2 = 0; zone_table[1].cmd[3].arg3 = rY;
  zone_table[1].cmd[4].command = 'M'; zone_table[1].cmd[4].arg1 = m2; zone_table[1].cmd[4].arg2 = 1; zone_table[1].cmd[4].arg3 = rY;
  zone_table[1].cmd[5].command = 'S';

  open_zedit_from_live(dz, 3001);
  OLC_ZONE(dz)->age = 1;

  open_medit(del_mob, 3001);
  feed_medit(del_mob, "x");
  feed_medit(del_mob, "y");

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3002), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3002), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);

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

/* 25. Deleting a mobile cleans G/E across intervening ground O loads (zone 292 pattern) */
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

  open_zedit_from_live(dz, 3001);
  OLC_ZONE(dz)->age = 1;

  open_medit(del, 3001);
  feed_medit(del, "x");
  feed_medit(del, "y");

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT(OBJ_TRIGGER, zone_table[1].cmd[3].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT(WLD_TRIGGER, zone_table[1].cmd[4].arg1);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[5].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3002), zone_table[1].cmd[5].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[6].command);

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT(OBJ_TRIGGER, zone_table[1].cmd[3].arg1);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT(WLD_TRIGGER, zone_table[1].cmd[4].arg1);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[5].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3002), zone_table[1].cmd[5].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[6].command);
}

/* 26. Deleting an object cleans dependent OBJ_TRIGGER T/V across a WLD_TRIGGER */
static void test_oedit_delete_cleans_obj_tv_across_room_trigger(void)
{
  struct descriptor_data *del = make_builder("ObjDeleter");
  room_rnum r3000 = real_room(3000);
  obj_rnum oA = real_object(3000);
  obj_rnum oB = real_object(3001);
  obj_rnum oC = real_object(3002);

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

/* 27. Removing live/draft V commands frees sarg1/sarg2 once with no leak or UAF */
static void test_zone_v_cmd_sarg_ownership_no_leak_or_uaf(void)
{
  struct descriptor_data *del1 = make_builder("MobDeleter1");
  struct descriptor_data *del2 = make_builder("MobDeleter2");
  struct descriptor_data *dz = make_builder("VarZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);
  mob_rnum m2 = real_mobile(3002);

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

  open_zedit_from_live(dz, 3000);
  OLC_ZONE(dz)->age = 1;

  open_medit(del2, 3002);
  feed_medit(del2, "x");
  feed_medit(del2, "y");

  TEST_ASSERT_EQUAL_STRING("alive_name", OLC_ZONE(dz)->cmd[1].sarg1);
  TEST_ASSERT_EQUAL_STRING("dead_name", OLC_ZONE(dz)->cmd[3].sarg1);
  TEST_ASSERT_EQUAL_STRING("dead_val", OLC_ZONE(dz)->cmd[3].sarg2);

  feed_zedit(dz, "e");
  feed_zedit(dz, "1");
  feed_zedit(dz, "v");
  feed_zedit(dz, "0");
  feed_zedit(dz, "0");
  feed_zedit(dz, "updated_name");
  feed_zedit(dz, "updated_val");

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('V', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_STRING("updated_name", zone_table[1].cmd[1].sarg1);
  TEST_ASSERT_EQUAL_STRING("updated_val", zone_table[1].cmd[1].sarg2);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 28. Deleting a mobile removes conditional P targeting a removed G/E container */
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
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);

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
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 29. Disabled G's stale pre-shift index does not drop valid conditional P into shifted chest */
static void test_zedit_disabled_g_stale_index_does_not_drop_shifted_container_p(void)
{
  struct descriptor_data *del = make_builder("ObjDeleter");
  struct descriptor_data *dz = make_builder("ShiftedChestZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oJunk = real_object(3000);  /* rnum 0 */
  obj_rnum oChest = real_object(3001); /* rnum 1 -> shifts to 0 after 3000 deleted */
  obj_rnum oKey = real_object(3002);   /* rnum 2 -> shifts to 1 after 3000 deleted */

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0;     zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = r3000;
  zone_table[1].cmd[2].command = 'G'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oJunk; zone_table[1].cmd[2].arg2 = 1;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = oKey; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oChest;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(dz, 3000);

  /* Delete object 3000 (rnum 0); chest 3001 shifts into index 0. */
  open_oedit(del, 3000);
  feed_oedit(del, "x");
  feed_oedit(del, "y");

  /* Live table keeps M, O(chest=0), P(key=1 -> chest=0). */
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[2].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);

  /* Saving zedit must ALSO keep P(key -> chest). */
  feed_zedit(dz, "z");
  feed_zedit(dz, "Renamed Zone");
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[2].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 30. Deleting outer container removes nested conditional P in live zone_table */
static void test_oedit_delete_outer_container_removes_nested_conditional_p(void)
{
  struct descriptor_data *del = make_builder("ObjDeleter");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oCoin = real_object(3002);

  /* O(bag in X), O(chest in Y), P(bag -> chest, if_flag=0), P(coin -> bag, if_flag=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oBag;   zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'P'; zone_table[1].cmd[2].if_flag = 0; zone_table[1].cmd[2].arg1 = oBag;  zone_table[1].cmd[2].arg2 = 2; zone_table[1].cmd[2].arg3 = oChest;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = oCoin; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oBag;
  zone_table[1].cmd[4].command = 'S';

  /* Delete outer chest (3001): removes O(chest), P(bag->chest), AND nested P(coin->bag). */
  open_oedit(del, 3001);
  feed_oedit(del, "x");
  feed_oedit(del, "y");

  /* Live table keeps only O(bag in X). */
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 31. Boot-disabled '*' preserves unconditional MOB_TRIGGER in zedit_save_internally() */
static void test_zedit_save_preserves_unconditional_tv_after_boot_disabled_star(void)
{
  struct descriptor_data *dz = make_builder("StarTvZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum m0 = real_mobile(3000);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = '*';
  zone_table[1].cmd[2].command = 'T'; zone_table[1].cmd[2].if_flag = 0; zone_table[1].cmd[2].arg1 = MOB_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = r3000;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dz, 3000);
  OLC_ZONE(dz)->age = 1;

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('*', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT(MOB_TRIGGER, zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 32. Deleting a zero-cap load cascades conditional dependents so they cannot slide */
static void test_delete_zero_cap_load_removes_conditional_dependents(void)
{
  struct descriptor_data *del_obj = make_builder("ObjDeleter");
  struct descriptor_data *del_mob = make_builder("MobDeleter");
  room_rnum r3000 = real_room(3000);
  mob_rnum mKept = real_mobile(3000);
  mob_rnum mDoomed = real_mobile(3001);
  obj_rnum oKept = real_object(3000);
  obj_rnum oDoomed = real_object(3001);

  /* O(kept, max 1), O(doomed, max 0), T(OBJ, if_flag=1): deleting doomed must
   * remove T so it cannot slide onto kept. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oKept;   zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oDoomed; zone_table[1].cmd[1].arg2 = 0; zone_table[1].cmd[1].arg3 = r3000;
  zone_table[1].cmd[2].command = 'T'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = OBJ_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = r3000;
  zone_table[1].cmd[3].command = 'S';

  open_oedit(del_obj, 3001);
  feed_oedit(del_obj, "x");
  feed_oedit(del_obj, "y");

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);

  /* M(kept, max 1), M(doomed, max 0), G(kept_obj, if_flag=1): deleting doomed
   * must remove G so it cannot slide onto mKept. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = mKept;   zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = r3000;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = mDoomed; zone_table[1].cmd[1].arg2 = 0; zone_table[1].cmd[1].arg3 = r3000;
  zone_table[1].cmd[2].command = 'G'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = real_object(3000); zone_table[1].cmd[2].arg2 = 1;
  zone_table[1].cmd[3].command = 'S';

  open_medit(del_mob, 3001);
  feed_medit(del_mob, "x");
  feed_medit(del_mob, "y");

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 33. REDIT_EXIT_KEY preserves key on blank input and rejects malformed/out-of-range input */
static void test_redit_exit_key_validates_input_and_preserves_on_blank(void)
{
  struct descriptor_data *d = make_builder("KeyBuilder");
  room_rnum r3000 = real_room(3000);

  open_redit(d, 3000);

  /* Open north exit menu and set a valid key vnum. */
  feed_redit(d, "5");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_MENU, OLC_MODE(d));
  TEST_ASSERT_NOT_NULL(OLC_ROOM(d)->dir_option[NORTH]);

  feed_redit(d, "4");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_KEY, OLC_MODE(d));
  feed_redit(d, "3010");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_MENU, OLC_MODE(d));
  TEST_ASSERT_EQUAL_UINT16(3010, OLC_ROOM(d)->dir_option[NORTH]->key);

  /* Blank / whitespace input leaves the configured key intact and returns to the menu. */
  feed_redit(d, "4");
  feed_redit(d, "");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_MENU, OLC_MODE(d));
  TEST_ASSERT_EQUAL_UINT16(3010, OLC_ROOM(d)->dir_option[NORTH]->key);

  feed_redit(d, "4");
  feed_redit(d, "   ");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_MENU, OLC_MODE(d));
  TEST_ASSERT_EQUAL_UINT16(3010, OLC_ROOM(d)->dir_option[NORTH]->key);

  /* Non-numeric, trailing-garbage, and out-of-range inputs are rejected without clobbering. */
  feed_redit(d, "4");
  clear_output();
  feed_redit(d, "abc");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_KEY, OLC_MODE(d));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Invalid key number"));
  TEST_ASSERT_EQUAL_UINT16(3010, OLC_ROOM(d)->dir_option[NORTH]->key);

  clear_output();
  feed_redit(d, "3010abc");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_KEY, OLC_MODE(d));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Invalid key number"));
  TEST_ASSERT_EQUAL_UINT16(3010, OLC_ROOM(d)->dir_option[NORTH]->key);

  clear_output();
  feed_redit(d, "65535");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_KEY, OLC_MODE(d));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Invalid key number"));
  TEST_ASSERT_EQUAL_UINT16(3010, OLC_ROOM(d)->dir_option[NORTH]->key);

  clear_output();
  feed_redit(d, "65536");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_KEY, OLC_MODE(d));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Invalid key number"));
  TEST_ASSERT_EQUAL_UINT16(3010, OLC_ROOM(d)->dir_option[NORTH]->key);

  /* Negative underflow below LONG_MIN must hit ERANGE rather than clearing to NOTHING. */
  clear_output();
  feed_redit(d, "-99999999999999999999999");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_KEY, OLC_MODE(d));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Invalid key number"));
  TEST_ASSERT_EQUAL_UINT16(3010, OLC_ROOM(d)->dir_option[NORTH]->key);

  /* Explicit -1 clears to NOTHING; explicit 0 sets 0; valid retry succeeds. */
  feed_redit(d, "-1");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_MENU, OLC_MODE(d));
  TEST_ASSERT_EQUAL_UINT16(NOTHING, OLC_ROOM(d)->dir_option[NORTH]->key);

  /* Blank input while key is NOTHING keeps NOTHING. */
  feed_redit(d, "4");
  feed_redit(d, "");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_MENU, OLC_MODE(d));
  TEST_ASSERT_EQUAL_UINT16(NOTHING, OLC_ROOM(d)->dir_option[NORTH]->key);

  /* Explicit 0 sets key 0 (pickable keyless door) and persists through save. */
  feed_redit(d, "4");
  feed_redit(d, "0");
  TEST_ASSERT_EQUAL_INT(REDIT_EXIT_MENU, OLC_MODE(d));
  TEST_ASSERT_EQUAL_UINT16(0, OLC_ROOM(d)->dir_option[NORTH]->key);

  feed_redit(d, "1");
  feed_redit(d, "3001");
  feed_redit(d, "0");
  feed_redit(d, "q");
  feed_redit(d, "y");
  TEST_ASSERT_NULL(d->olc);
  TEST_ASSERT_NOT_NULL(world[r3000].dir_option[NORTH]);
  TEST_ASSERT_EQUAL_UINT16(0, world[r3000].dir_option[NORTH]->key);
}

/* 34. Saving zedit keeps P targeting a container supplied by a mobile's G/E */
static void test_zedit_save_keeps_p_for_mob_carried_container(void)
{
  struct descriptor_data *dz1 = make_builder("BackpackZedit");
  struct descriptor_data *dz2 = make_builder("EquippedBagZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum mOwner = real_mobile(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds[3];

  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'M'; cmds[0].arg1 = mOwner; cmds[0].arg2 = 1; cmds[0].arg3 = r3000;
  cmds[1].command = 'G'; cmds[1].if_flag = 1; cmds[1].arg1 = oBag; cmds[1].arg2 = 1;
  cmds[2].command = 'P'; cmds[2].if_flag = 1; cmds[2].arg1 = oKey; cmds[2].arg2 = 1; cmds[2].arg3 = oBag;

  open_zedit(dz1, 3000, cmds, 3);
  OLC_ZONE(dz1)->age = 1;

  feed_zedit(dz1, "q");
  feed_zedit(dz1, "y");
  TEST_ASSERT_NULL(dz1->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)oKey, zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_INT((int)oBag, zone_table[1].cmd[2].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);

  /* Same sequence with E(bag, valid wear slot) supplying the container. */
  cmds[1].command = 'E';
  cmds[1].arg3 = 0;

  open_zedit(dz2, 3000, cmds, 3);
  OLC_ZONE(dz2)->age = 1;

  feed_zedit(dz2, "q");
  feed_zedit(dz2, "y");
  TEST_ASSERT_NULL(dz2->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)oKey, zone_table[1].cmd[2].arg1);
  TEST_ASSERT_EQUAL_INT((int)oBag, zone_table[1].cmd[2].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 35. Saving zedit drops P when an intervening R removed the only loaded container */
static void test_zedit_save_drops_p_after_explicit_r_removes_container(void)
{
  struct descriptor_data *dz = make_builder("RemoveContainerZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds[3];

  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'O'; cmds[0].arg1 = oChest; cmds[0].arg2 = 1; cmds[0].arg3 = r3000;
  cmds[1].command = 'R'; cmds[1].arg1 = r3000;  cmds[1].arg2 = oChest;
  cmds[2].command = 'P'; cmds[2].if_flag = 0;   cmds[2].arg1 = oKey; cmds[2].arg2 = 1; cmds[2].arg3 = oChest;

  open_zedit(dz, 3000, cmds, 3);
  OLC_ZONE(dz)->age = 1;

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 36. Saving zedit drops P targeting a nested container whose outer container was removed by R */
static void test_zedit_save_drops_nested_p_when_r_removes_outer_container(void)
{
  struct descriptor_data *dz = make_builder("NestedRemoveZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds[4];

  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'O'; cmds[0].arg1 = oChest; cmds[0].arg2 = 1; cmds[0].arg3 = r3000;
  cmds[1].command = 'P'; cmds[1].if_flag = 1;   cmds[1].arg1 = oBag; cmds[1].arg2 = 1; cmds[1].arg3 = oChest;
  cmds[2].command = 'R'; cmds[2].arg1 = r3000;  cmds[2].arg2 = oChest;
  cmds[3].command = 'P'; cmds[3].if_flag = 0;   cmds[3].arg1 = oKey; cmds[3].arg2 = 1; cmds[3].arg3 = oBag;

  open_zedit(dz, 3000, cmds, 4);
  OLC_ZONE(dz)->age = 1;

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 37. Saving zedit drops P when the only container load has max count 0 */
static void test_zedit_save_drops_p_after_zero_cap_container_load(void)
{
  struct descriptor_data *dz = make_builder("ZeroCapContainerZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum mOwner = real_mobile(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds[3];

  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'M'; cmds[0].arg1 = mOwner; cmds[0].arg2 = 1; cmds[0].arg3 = r3000;
  cmds[1].command = 'G'; cmds[1].if_flag = 1;   cmds[1].arg1 = oBag; cmds[1].arg2 = 0;
  cmds[2].command = 'P'; cmds[2].if_flag = 0;   cmds[2].arg1 = oKey; cmds[2].arg2 = 1; cmds[2].arg3 = oBag;

  open_zedit(dz, 3000, cmds, 3);
  OLC_ZONE(dz)->age = 1;

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 38. Saving zedit keeps P when R cannot reach a carried container or is skipped by if_flag */
static void test_zedit_save_keeps_p_when_r_cannot_remove_carried_or_skipped_container(void)
{
  struct descriptor_data *dz1 = make_builder("CarriedRZedit");
  struct descriptor_data *dz2 = make_builder("SkippedRZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum mOwner = real_mobile(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds1[4];
  struct reset_com cmds2[4];

  /* M -> G(bag) -> R(bag) -> P(key->bag): R only touches floor objects. */
  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'M'; cmds1[0].arg1 = mOwner; cmds1[0].arg2 = 1; cmds1[0].arg3 = r3000;
  cmds1[1].command = 'G'; cmds1[1].if_flag = 1;   cmds1[1].arg1 = oBag; cmds1[1].arg2 = 1;
  cmds1[2].command = 'R'; cmds1[2].arg1 = r3000;  cmds1[2].arg2 = oBag;
  cmds1[3].command = 'P'; cmds1[3].if_flag = 0;   cmds1[3].arg1 = oKey; cmds1[3].arg2 = 1; cmds1[3].arg3 = oBag;

  open_zedit(dz1, 3000, cmds1, 4);
  OLC_ZONE(dz1)->age = 1;
  feed_zedit(dz1, "q");
  feed_zedit(dz1, "y");
  TEST_ASSERT_NULL(dz1->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT((int)oBag, zone_table[1].cmd[3].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);

  /* O(chest) -> * -> R(chest, if_flag=1) -> P(key->chest): R is skipped after '*'. */
  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'O'; cmds2[0].arg1 = oChest; cmds2[0].arg2 = 1; cmds2[0].arg3 = r3000;
  cmds2[1].command = '*';
  cmds2[2].command = 'R'; cmds2[2].if_flag = 1;   cmds2[2].arg1 = r3000; cmds2[2].arg2 = oChest;
  cmds2[3].command = 'P'; cmds2[3].if_flag = 0;   cmds2[3].arg1 = oKey;  cmds2[3].arg2 = 1; cmds2[3].arg3 = oChest;

  open_zedit(dz2, 3000, cmds2, 4);
  OLC_ZONE(dz2)->age = 1;
  feed_zedit(dz2, "q");
  feed_zedit(dz2, "y");
  TEST_ASSERT_NULL(dz2->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('*', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[3].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);
}

/* 39. Saving zedit preserves P after an unrelated O sets objloaded (matching master/cross-room rule) */
static void test_zedit_save_keeps_p_after_r_when_unrelated_o_sets_objloaded(void)
{
  struct descriptor_data *dz = make_builder("RemovedThenOtherOZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum oLamp = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds[4];

  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'O'; cmds[0].arg1 = oChest; cmds[0].arg2 = 1; cmds[0].arg3 = r3000;
  cmds[1].command = 'R'; cmds[1].arg1 = r3000;  cmds[1].arg2 = oChest;
  cmds[2].command = 'O'; cmds[2].arg1 = oLamp;  cmds[2].arg2 = 1; cmds[2].arg3 = r3000;
  cmds[3].command = 'P'; cmds[3].if_flag = 0;   cmds[3].arg1 = oKey; cmds[3].arg2 = 1; cmds[3].arg3 = oChest;

  open_zedit(dz, 3000, cmds, 4);
  OLC_ZONE(dz)->age = 1;

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[3].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);
}

/* 40. R removes the oldest floor copy (FIFO) while P targets the newest copy (LIFO) */
static void test_zedit_save_r_removes_oldest_floor_container_while_p_targets_newest(void)
{
  struct descriptor_data *dz1 = make_builder("OldestKilledZedit");
  struct descriptor_data *dz2 = make_builder("NewestSurvivesZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds1[5];
  struct reset_com cmds2[5];

  /* Bag is inside the oldest chest; R removes the oldest chest and its bag -> drop P. */
  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'O'; cmds1[0].arg1 = oChest; cmds1[0].arg2 = 2; cmds1[0].arg3 = r3000;
  cmds1[1].command = 'P'; cmds1[1].if_flag = 1;   cmds1[1].arg1 = oBag;   cmds1[1].arg2 = 1; cmds1[1].arg3 = oChest;
  cmds1[2].command = 'O'; cmds1[2].arg1 = oChest; cmds1[2].arg2 = 2; cmds1[2].arg3 = r3000;
  cmds1[3].command = 'R'; cmds1[3].arg1 = r3000;  cmds1[3].arg2 = oChest;
  cmds1[4].command = 'P'; cmds1[4].if_flag = 0;   cmds1[4].arg1 = oKey;   cmds1[4].arg2 = 1; cmds1[4].arg3 = oBag;

  open_zedit(dz1, 3000, cmds1, 5);
  OLC_ZONE(dz1)->age = 1;
  feed_zedit(dz1, "q");
  feed_zedit(dz1, "y");
  TEST_ASSERT_NULL(dz1->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);

  /* Bag is inside the newest chest; R removes the oldest chest, leaving bag alive -> keep P. */
  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'O'; cmds2[0].arg1 = oChest; cmds2[0].arg2 = 2; cmds2[0].arg3 = r3000;
  cmds2[1].command = 'O'; cmds2[1].arg1 = oChest; cmds2[1].arg2 = 2; cmds2[1].arg3 = r3000;
  cmds2[2].command = 'P'; cmds2[2].if_flag = 1;   cmds2[2].arg1 = oBag;   cmds2[2].arg2 = 1; cmds2[2].arg3 = oChest;
  cmds2[3].command = 'R'; cmds2[3].arg1 = r3000;  cmds2[3].arg2 = oChest;
  cmds2[4].command = 'P'; cmds2[4].if_flag = 0;   cmds2[4].arg1 = oKey;   cmds2[4].arg2 = 1; cmds2[4].arg3 = oBag;

  open_zedit(dz2, 3000, cmds2, 5);
  OLC_ZONE(dz2)->age = 1;
  feed_zedit(dz2, "q");
  feed_zedit(dz2, "y");
  TEST_ASSERT_NULL(dz2->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)oBag, zone_table[1].cmd[4].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);
}

/* 41. Duplicate loads that hit a positive cap do not add copies and set last_cmd = 0 */
static void test_zedit_save_respects_positive_load_cap_for_r_and_conditional_dependents(void)
{
  struct descriptor_data *dz1 = make_builder("CapDropZedit");
  struct descriptor_data *dz2 = make_builder("CapSkipRZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds1[4];
  struct reset_com cmds2[4];

  /* Second O(chest, max 1) fails cap; unconditional R removes the sole chest -> drop P. */
  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'O'; cmds1[0].arg1 = oChest; cmds1[0].arg2 = 1; cmds1[0].arg3 = r3000;
  cmds1[1].command = 'O'; cmds1[1].arg1 = oChest; cmds1[1].arg2 = 1; cmds1[1].arg3 = r3000;
  cmds1[2].command = 'R'; cmds1[2].if_flag = 0;   cmds1[2].arg1 = r3000; cmds1[2].arg2 = oChest;
  cmds1[3].command = 'P'; cmds1[3].if_flag = 0;   cmds1[3].arg1 = oKey;  cmds1[3].arg2 = 1; cmds1[3].arg3 = oChest;

  open_zedit(dz1, 3000, cmds1, 4);
  OLC_ZONE(dz1)->age = 1;
  feed_zedit(dz1, "q");
  feed_zedit(dz1, "y");
  TEST_ASSERT_NULL(dz1->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);

  /* Second O(chest, max 1) sets last_cmd = 0, skipping conditional R -> keep P. */
  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'O'; cmds2[0].arg1 = oChest; cmds2[0].arg2 = 1; cmds2[0].arg3 = r3000;
  cmds2[1].command = 'O'; cmds2[1].arg1 = oChest; cmds2[1].arg2 = 1; cmds2[1].arg3 = r3000;
  cmds2[2].command = 'R'; cmds2[2].if_flag = 1;   cmds2[2].arg1 = r3000; cmds2[2].arg2 = oChest;
  cmds2[3].command = 'P'; cmds2[3].if_flag = 0;   cmds2[3].arg1 = oKey;  cmds2[3].arg2 = 1; cmds2[3].arg3 = oChest;

  open_zedit(dz2, 3000, cmds2, 4);
  OLC_ZONE(dz2)->age = 1;
  feed_zedit(dz2, "q");
  feed_zedit(dz2, "y");
  TEST_ASSERT_NULL(dz2->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[3].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);
}

/* 42. Unconditional T/V with no active target leave last_cmd == 0 so conditional R is skipped */
static void test_zedit_save_preserves_last_cmd_across_targetless_tv(void)
{
  struct descriptor_data *dz1 = make_builder("TargetlessTZedit");
  struct descriptor_data *dz2 = make_builder("TargetlessVZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum mGuard = real_mobile(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds1[6];
  struct reset_com cmds2[6];

  /* O(chest,1) -> M(guard) -> O(chest,1)[capped] -> T(OBJ) -> R(chest,if=1) -> P(key->chest) */
  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'O'; cmds1[0].arg1 = oChest; cmds1[0].arg2 = 1; cmds1[0].arg3 = r3000;
  cmds1[1].command = 'M'; cmds1[1].arg1 = mGuard; cmds1[1].arg2 = 1; cmds1[1].arg3 = r3000;
  cmds1[2].command = 'O'; cmds1[2].arg1 = oChest; cmds1[2].arg2 = 1; cmds1[2].arg3 = r3000;
  cmds1[3].command = 'T'; cmds1[3].if_flag = 0;   cmds1[3].arg1 = OBJ_TRIGGER; cmds1[3].arg2 = 0; cmds1[3].arg3 = r3000;
  cmds1[4].command = 'R'; cmds1[4].if_flag = 1;   cmds1[4].arg1 = r3000; cmds1[4].arg2 = oChest;
  cmds1[5].command = 'P'; cmds1[5].if_flag = 0;   cmds1[5].arg1 = oKey; cmds1[5].arg2 = 2; cmds1[5].arg3 = oChest;

  open_zedit(dz1, 3000, cmds1, 6);
  OLC_ZONE(dz1)->age = 1;
  feed_zedit(dz1, "q");
  feed_zedit(dz1, "y");
  TEST_ASSERT_NULL(dz1->olc);

  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[5].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[5].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[6].command);

  /* Same sequence with V(OBJ_TRIGGER) instead of T(OBJ_TRIGGER). */
  memcpy(cmds2, cmds1, sizeof(cmds2));
  cmds2[3].command = 'V';
  cmds2[3].sarg1 = "flag";
  cmds2[3].sarg2 = "1";

  open_zedit(dz2, 3000, cmds2, 6);
  OLC_ZONE(dz2)->age = 1;
  feed_zedit(dz2, "q");
  feed_zedit(dz2, "y");
  TEST_ASSERT_NULL(dz2->olc);

  TEST_ASSERT_EQUAL_CHAR('V', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[5].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[5].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[6].command);
}

/* 43. G/E with no loaded mob and E with invalid wear slot clear last_cmd via ZONE_ERROR */
static void test_zedit_save_clears_last_cmd_on_ge_zone_errors(void)
{
  struct descriptor_data *dz1 = make_builder("NoMobGZedit");
  struct descriptor_data *dz2 = make_builder("NoMobEZedit");
  struct descriptor_data *dz3 = make_builder("BadWearEZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum mGuard = real_mobile(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds1[5];
  struct reset_com cmds2[5];
  struct reset_com cmds3[5];

  /* M(guard,0) -> O(chest,1) -> G(bag,if=0) -> R(chest,if=1) -> P(key->chest) */
  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'M'; cmds1[0].arg1 = mGuard; cmds1[0].arg2 = 0; cmds1[0].arg3 = r3000;
  cmds1[1].command = 'O'; cmds1[1].arg1 = oChest; cmds1[1].arg2 = 1; cmds1[1].arg3 = r3000;
  cmds1[2].command = 'G'; cmds1[2].if_flag = 0;   cmds1[2].arg1 = oBag;  cmds1[2].arg2 = 1;
  cmds1[3].command = 'R'; cmds1[3].if_flag = 1;   cmds1[3].arg1 = r3000; cmds1[3].arg2 = oChest;
  cmds1[4].command = 'P'; cmds1[4].if_flag = 0;   cmds1[4].arg1 = oKey;  cmds1[4].arg2 = 1; cmds1[4].arg3 = oChest;

  open_zedit(dz1, 3000, cmds1, 5);
  OLC_ZONE(dz1)->age = 1;
  feed_zedit(dz1, "q");
  feed_zedit(dz1, "y");
  TEST_ASSERT_NULL(dz1->olc);

  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[4].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);

  /* Same with E(bag, valid wear) when no mob loaded. */
  memcpy(cmds2, cmds1, sizeof(cmds2));
  cmds2[2].command = 'E';
  cmds2[2].arg3 = 0;

  open_zedit(dz2, 3000, cmds2, 5);
  OLC_ZONE(dz2)->age = 1;
  feed_zedit(dz2, "q");
  feed_zedit(dz2, "y");
  TEST_ASSERT_NULL(dz2->olc);

  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[4].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);

  /* M(guard,1) -> O(chest,1) -> E(bag, invalid wear) -> R(chest,if=1) -> P(key->chest) */
  memcpy(cmds3, cmds2, sizeof(cmds3));
  cmds3[0].arg2 = 1;
  cmds3[2].arg3 = NUM_WEARS;

  open_zedit(dz3, 3000, cmds3, 5);
  OLC_ZONE(dz3)->age = 1;
  feed_zedit(dz3, "q");
  feed_zedit(dz3, "y");
  TEST_ASSERT_NULL(dz3->olc);

  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[4].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);
}

/* 44. Nested P chain after R -> O stays preserved via objloaded (matching master) */
static void test_zedit_save_keeps_nested_p_chain_after_r_when_o_sets_objloaded(void)
{
  struct descriptor_data *dz = make_builder("KeepChainAfterROZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds[5];

  /* O(chest) -> R(chest) -> O(key)[sets objloaded] -> P(bag->chest) -> P(key->bag, if=1) */
  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'O'; cmds[0].arg1 = oChest; cmds[0].arg2 = 1; cmds[0].arg3 = r3000;
  cmds[1].command = 'R'; cmds[1].arg1 = r3000;  cmds[1].arg2 = oChest;
  cmds[2].command = 'O'; cmds[2].arg1 = oKey;   cmds[2].arg2 = 2; cmds[2].arg3 = r3000;
  cmds[3].command = 'P'; cmds[3].if_flag = 0;   cmds[3].arg1 = oBag; cmds[3].arg2 = 1; cmds[3].arg3 = oChest;
  cmds[4].command = 'P'; cmds[4].if_flag = 1;   cmds[4].arg1 = oKey; cmds[4].arg2 = 2; cmds[4].arg3 = oBag;

  open_zedit(dz, 3000, cmds, 5);
  OLC_ZONE(dz)->age = 1;
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)oBag, zone_table[1].cmd[4].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);
}

/* 45. Unresolved P (parent == -1) leaves last_cmd indeterminate for conditional R while keeping chained P */
static void test_zedit_save_unresolved_p_leaves_conditional_r_indeterminate(void)
{
  struct descriptor_data *dz1 = make_builder("UnresolvedPRZedit");
  struct descriptor_data *dz2 = make_builder("ChainedCrossRoomPZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds1[4];
  struct reset_com cmds2[3];

  /* O(chest) -> P(bag->oKey)[unresolved] -> R(chest, if=1) -> P(oKey->chest):
   * R(if=1) is skipped at runtime if oKey is missing, so P(oKey->chest) must be kept. */
  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'O'; cmds1[0].arg1 = oChest; cmds1[0].arg2 = 1; cmds1[0].arg3 = r3000;
  cmds1[1].command = 'P'; cmds1[1].if_flag = 0;   cmds1[1].arg1 = oBag; cmds1[1].arg2 = 1; cmds1[1].arg3 = oKey;
  cmds1[2].command = 'R'; cmds1[2].if_flag = 1;   cmds1[2].arg1 = r3000; cmds1[2].arg2 = oChest;
  cmds1[3].command = 'P'; cmds1[3].if_flag = 0;   cmds1[3].arg1 = oKey; cmds1[3].arg2 = 2; cmds1[3].arg3 = oChest;

  open_zedit(dz1, 3000, cmds1, 4);
  OLC_ZONE(dz1)->age = 1;
  feed_zedit(dz1, "q");
  feed_zedit(dz1, "y");
  TEST_ASSERT_NULL(dz1->olc);

  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[3].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);

  /* O(chest) -> P(bag->oKey)[cross-room] -> P(chest->bag, if=1): chained P still preserved. */
  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'O'; cmds2[0].arg1 = oChest; cmds2[0].arg2 = 1; cmds2[0].arg3 = r3000;
  cmds2[1].command = 'P'; cmds2[1].if_flag = 0;   cmds2[1].arg1 = oBag;   cmds2[1].arg2 = 1; cmds2[1].arg3 = oKey;
  cmds2[2].command = 'P'; cmds2[2].if_flag = 1;   cmds2[2].arg1 = oChest; cmds2[2].arg2 = 2; cmds2[2].arg3 = oBag;

  open_zedit(dz2, 3000, cmds2, 3);
  OLC_ZONE(dz2)->age = 1;
  feed_zedit(dz2, "q");
  feed_zedit(dz2, "y");
  TEST_ASSERT_NULL(dz2->olc);

  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)oBag, zone_table[1].cmd[2].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 46. Conditional M under MAYBE leaves tmob indeterminate so T(MOB) cannot trigger conditional R */
static void test_zedit_save_uncertain_mob_does_not_upgrade_tmob_for_conditional_r(void)
{
  struct descriptor_data *dz = make_builder("UncertainTmobZedit");
  room_rnum r3000 = real_room(3000);
  mob_rnum mGuard = real_mobile(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds[6];

  /* O(chest) -> P(key->bag)[unresolved] -> M(guard,if=1) -> T(MOB) -> R(chest,if=1) -> P(key->chest) */
  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'O'; cmds[0].arg1 = oChest; cmds[0].arg2 = 1; cmds[0].arg3 = r3000;
  cmds[1].command = 'P'; cmds[1].if_flag = 0;   cmds[1].arg1 = oKey; cmds[1].arg2 = 1; cmds[1].arg3 = oBag;
  cmds[2].command = 'M'; cmds[2].if_flag = 1;   cmds[2].arg1 = mGuard; cmds[2].arg2 = 1; cmds[2].arg3 = r3000;
  cmds[3].command = 'T'; cmds[3].if_flag = 0;   cmds[3].arg1 = MOB_TRIGGER; cmds[3].arg2 = 0; cmds[3].arg3 = r3000;
  cmds[4].command = 'R'; cmds[4].if_flag = 1;   cmds[4].arg1 = r3000; cmds[4].arg2 = oChest;
  cmds[5].command = 'P'; cmds[5].if_flag = 0;   cmds[5].arg1 = oKey; cmds[5].arg2 = 2; cmds[5].arg3 = oChest;

  open_zedit(dz, 3000, cmds, 6);
  OLC_ZONE(dz)->age = 1;
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[5].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[5].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[6].command);
}

/* 47. Conditional O under MAYBE stays uncertain so a later P targeting it cannot trigger conditional R */
static void test_zedit_save_uncertain_container_keeps_dependent_p_and_r_indeterminate(void)
{
  struct descriptor_data *dz = make_builder("UncertainObjZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds[6];

  /* O(chest) -> P(bag->oKey)[unresolved] -> O(oKey,if=1)[uncertain] -> P(bag->oKey)[uncertain]
   * -> R(chest,if=1)[skipped] -> P(oKey->chest)[kept] */
  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'O'; cmds[0].arg1 = oChest; cmds[0].arg2 = 1; cmds[0].arg3 = r3000;
  cmds[1].command = 'P'; cmds[1].if_flag = 0;   cmds[1].arg1 = oBag; cmds[1].arg2 = 1; cmds[1].arg3 = oKey;
  cmds[2].command = 'O'; cmds[2].if_flag = 1;   cmds[2].arg1 = oKey; cmds[2].arg2 = 2; cmds[2].arg3 = r3000;
  cmds[3].command = 'P'; cmds[3].if_flag = 0;   cmds[3].arg1 = oBag; cmds[3].arg2 = 2; cmds[3].arg3 = oKey;
  cmds[4].command = 'R'; cmds[4].if_flag = 1;   cmds[4].arg1 = r3000; cmds[4].arg2 = oChest;
  cmds[5].command = 'P'; cmds[5].if_flag = 0;   cmds[5].arg1 = oKey; cmds[5].arg2 = 3; cmds[5].arg3 = oChest;

  open_zedit(dz, 3000, cmds, 6);
  OLC_ZONE(dz)->age = 1;
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[5].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[5].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[6].command);
}

/* 48. Uncertain newer container does not bind P's parent to a removable chest when an older copy exists */
static void test_zedit_save_ambiguous_parent_survives_outer_r(void)
{
  struct descriptor_data *dz = make_builder("AmbiguousParentZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds[7];

  /* O(bag,2) -> O(chest,1) -> P(key->key)[unresolved] -> P(bag->chest,if=1)[uncertain]
   * -> P(key->bag)[ambiguous parent] -> R(chest) -> P(chest->key)[kept] */
  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'O'; cmds[0].arg1 = oBag;   cmds[0].arg2 = 2; cmds[0].arg3 = r3000;
  cmds[1].command = 'O'; cmds[1].arg1 = oChest; cmds[1].arg2 = 1; cmds[1].arg3 = r3000;
  cmds[2].command = 'P'; cmds[2].if_flag = 0;   cmds[2].arg1 = oKey;   cmds[2].arg2 = 1; cmds[2].arg3 = oKey;
  cmds[3].command = 'P'; cmds[3].if_flag = 1;   cmds[3].arg1 = oBag;   cmds[3].arg2 = 2; cmds[3].arg3 = oChest;
  cmds[4].command = 'P'; cmds[4].if_flag = 0;   cmds[4].arg1 = oKey;   cmds[4].arg2 = 2; cmds[4].arg3 = oBag;
  cmds[5].command = 'R'; cmds[5].if_flag = 0;   cmds[5].arg1 = r3000;  cmds[5].arg2 = oChest;
  cmds[6].command = 'P'; cmds[6].if_flag = 0;   cmds[6].arg1 = oChest; cmds[6].arg2 = 2; cmds[6].arg3 = oKey;

  open_zedit(dz, 3000, cmds, 7);
  OLC_ZONE(dz)->age = 1;
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[6].command);
  TEST_ASSERT_EQUAL_INT((int)oKey, zone_table[1].cmd[6].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[7].command);
}

/* 49. Keeping P after R -> O preserves the conditional barrier before a following R(if=1) */
static void test_zedit_save_keeps_p_barrier_before_conditional_r(void)
{
  struct descriptor_data *dz = make_builder("BarrierRZedit");
  room_rnum r3000 = real_room(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oKey = real_object(3002);
  struct reset_com cmds[5];

  /* O(chest) -> R(chest) -> O(bag) -> P(key->chest) -> R(bag,if=1):
   * Dropping P(key->chest) would let R(bag,if=1) fire after O(bag) and remove bag. */
  memset(cmds, 0, sizeof(cmds));
  cmds[0].command = 'O'; cmds[0].arg1 = oChest; cmds[0].arg2 = 1; cmds[0].arg3 = r3000;
  cmds[1].command = 'R'; cmds[1].arg1 = r3000;  cmds[1].arg2 = oChest;
  cmds[2].command = 'O'; cmds[2].arg1 = oBag;   cmds[2].arg2 = 1; cmds[2].arg3 = r3000;
  cmds[3].command = 'P'; cmds[3].if_flag = 0;   cmds[3].arg1 = oKey; cmds[3].arg2 = 1; cmds[3].arg3 = oChest;
  cmds[4].command = 'R'; cmds[4].if_flag = 1;   cmds[4].arg1 = r3000; cmds[4].arg2 = oBag;

  open_zedit(dz, 3000, cmds, 5);
  OLC_ZONE(dz)->age = 1;
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT((int)oChest, zone_table[1].cmd[3].arg3);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);
}

/* 50. Header-only zedit save leaves zone commands and cross-room triggers untouched */
static void test_zedit_header_only_save_leaves_zone_commands_untouched(void)
{
  struct descriptor_data *dz = make_builder("RenameZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum o0 = real_object(3000);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'T'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = MOB_TRIGGER; zone_table[1].cmd[1].arg2 = 0; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].arg1 = o0; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rY;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dz, 3001);
  feed_zedit(dz, "z");
  feed_zedit(dz, "Header Only Zone");
  TEST_ASSERT_EQUAL_INT(1, OLC_ZONE(dz)->number);
  TEST_ASSERT_EQUAL_INT(0, OLC_ZONE(dz)->age);
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_STRING("Header Only Zone", zone_table[1].name);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 51. zedit room grouping keeps mob G/E in mob's room across intervening other-room O */
static void test_zedit_room_grouping_keeps_mob_gear_across_intervening_room_o(void)
{
  struct descriptor_data *dy = make_builder("RoomYZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum mLeonna = real_mobile(3000);
  obj_rnum oGround = real_object(3000);
  obj_rnum oGear = real_object(3001);

  /* Stock zone 292 pattern: M in rX, O in rY, E for M in rX. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = mLeonna; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oGround; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'E'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oGear; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = WEAR_BODY;
  zone_table[1].cmd[3].command = 'S';

  /* Room Y's draft must only contain O(ground), NOT Leonna's E(gear). */
  open_zedit_from_live(dy, 3001);
  TEST_ASSERT_EQUAL_INT(1, count_commands(OLC_ZONE(dy)->cmd));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(dy)->cmd[0].command);

  /* Saving room Y preserves M(Leonna) and E(gear) in room X in original order. */
  OLC_ZONE(dy)->age = 1;
  feed_zedit(dy, "q");
  feed_zedit(dy, "y");
  TEST_ASSERT_NULL(dy->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 52. Stable cmd_id reconciles nested P and cross-room OBJ_TRIGGER in open drafts on delete */
static void test_cmd_id_reconciles_nested_p_and_cross_room_obj_trigger_on_delete(void)
{
  struct descriptor_data *del = make_builder("ObjDeleter");
  struct descriptor_data *dy = make_builder("RoomYZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oCoin = real_object(3002);

  /* O(bag in X), O(chest in Y), P(bag -> chest, if_flag=0), P(coin -> bag, if_flag=1), T(OBJ, arg3=rX). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 6);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oBag;   zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'P'; zone_table[1].cmd[2].if_flag = 0; zone_table[1].cmd[2].arg1 = oBag;  zone_table[1].cmd[2].arg2 = 2; zone_table[1].cmd[2].arg3 = oChest;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = oCoin; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oBag;
  zone_table[1].cmd[4].command = 'T'; zone_table[1].cmd[4].if_flag = 1; zone_table[1].cmd[4].arg1 = OBJ_TRIGGER; zone_table[1].cmd[4].arg2 = 0; zone_table[1].cmd[4].arg3 = rX;
  zone_table[1].cmd[5].command = 'S';

  open_zedit_from_live(dy, 3001);
  TEST_ASSERT_EQUAL_INT(4, count_commands(OLC_ZONE(dy)->cmd));
  OLC_ZONE(dy)->age = 1;

  /* Delete chest (3001): live cascade disables all 4 dependent rows in Y's draft via cmd_id. */
  open_oedit(del, 3001);
  feed_oedit(del, "x");
  feed_oedit(del, "y");

  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dy)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dy)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dy)->cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dy)->cmd[3].command);

  feed_zedit(dy, "q");
  feed_zedit(dy, "y");
  TEST_ASSERT_NULL(dy->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 53. Deleting an object whose cascade removes T does not duplicate a following G on save */
static void test_delete_obj_cascade_removing_t_does_not_duplicate_following_g(void)
{
  struct descriptor_data *del = make_builder("ObjDeleter");
  struct descriptor_data *dx = make_builder("RoomXZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oDoomed = real_object(3000);
  obj_rnum oSword = real_object(3001);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0;      zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oDoomed; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'T'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = OBJ_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = rX;
  zone_table[1].cmd[3].command = 'G'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = oSword; zone_table[1].cmd[3].arg2 = 1;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(dx, 3000);
  OLC_ZONE(dx)->age = 1;

  open_oedit(del, 3000);
  feed_oedit(del, "x");
  feed_oedit(del, "y");

  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);

  /* Exactly one M and one G(sword), never duplicated. */
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 54. Deleting a room referenced by a cross-room T in an open zedit draft disables T */
static void test_redit_delete_disables_cross_room_trigger_in_open_zedit_draft(void)
{
  struct descriptor_data *del = make_builder("RoomDeleter");
  struct descriptor_data *dx = make_builder("RoomXZedit");
  room_rnum rX = real_room(3000);
  room_rnum rTop = real_room(3002);
  obj_rnum o0 = real_object(3000);

  TEST_ASSERT_EQUAL_UINT16(top_of_world, rTop);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = o0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'T'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = OBJ_TRIGGER; zone_table[1].cmd[1].arg2 = 0; zone_table[1].cmd[1].arg3 = rTop;
  zone_table[1].cmd[2].command = 'S';

  open_zedit_from_live(dx, 3000);
  TEST_ASSERT_EQUAL_INT(2, count_commands(OLC_ZONE(dx)->cmd));
  OLC_ZONE(dx)->age = 1;

  /* Delete top room 3002 while room 3000's draft holds T(OBJ_TRIGGER, arg3=rTop). */
  open_redit(del, 3002);
  feed_redit(del, "x");
  out_buf[0] = '\0'; out_len = 0;
  feed_redit(del, "y");

  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dx)->cmd[1].command);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Room 3002 has been deleted; 1 reset command"));

  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);

  /* T is dropped on save rather than leaving an out-of-bounds arg3 == top_of_world + 1. */
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 55. oedit and medit deletions still notify open zedit drafts opened from live */
static void test_oedit_and_medit_delete_still_notify_open_zedit_draft_from_live(void)
{
  struct descriptor_data *del_obj = make_builder("ObjDeleter");
  struct descriptor_data *del_mob = make_builder("MobDeleter");
  struct descriptor_data *dz = make_builder("RoomZedit");
  room_rnum rX = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum o0 = real_object(3000);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = o0; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rX;
  zone_table[1].cmd[2].command = 'S';

  open_zedit_from_live(dz, 3000);

  open_oedit(del_obj, 3000);
  feed_oedit(del_obj, "x");
  out_buf[0] = '\0'; out_len = 0;
  feed_oedit(del_obj, "y");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Object 3000 has been deleted; 1 reset command"));

  open_medit(del_mob, 3000);
  feed_medit(del_mob, "x");
  out_buf[0] = '\0'; out_len = 0;
  feed_medit(del_mob, "y");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Mobile 3000 has been deleted; 1 reset command"));

  feed_zedit(dz, "q");
  TEST_ASSERT_NULL(dz->olc);
}

/* 56. Repointing a mob row detaches dependent cmd_ids from the old mob's delete cascade */
static void test_zedit_repointing_mob_detaches_dependent_cmd_ids_from_old_mob_cascade(void)
{
  struct descriptor_data *del = make_builder("MobDeleter");
  struct descriptor_data *dz = make_builder("RoomZedit");
  room_rnum rX = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oGear = real_object(3001);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0;    zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'E'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = oGear; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = WEAR_BODY;
  zone_table[1].cmd[2].command = 'S';

  open_zedit_from_live(dz, 3000);

  /* Repoint row 0 from mob 3000 to mob 3001. */
  feed_zedit(dz, "e");
  feed_zedit(dz, "0");
  feed_zedit(dz, "m");
  feed_zedit(dz, "3001");
  feed_zedit(dz, "1");

  /* Delete mob 3000: its live cascade must NOT wipe E(3001) now attached to M(3001). */
  open_medit(del, 3000);
  feed_medit(del, "x");
  feed_medit(del, "y");

  TEST_ASSERT_EQUAL_CHAR('E', OLC_ZONE(dz)->cmd[1].command);

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3001), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 57. Room grouping resolves P from named container P.arg3 rather than intervening G */
static void test_zedit_room_grouping_resolves_p_from_named_container_not_intervening_g(void)
{
  struct descriptor_data *dx = make_builder("RoomXZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oChest = real_object(3000);
  obj_rnum oGear = real_object(3001);
  obj_rnum oCoin = real_object(3002);

  /* M(X) -> O(chest, Y) -> G(gear, X) -> P(coin into chest, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0;     zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'G'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oGear; zone_table[1].cmd[2].arg2 = 1;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = oCoin; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oChest;
  zone_table[1].cmd[4].command = 'S';

  /* Room X must only load M and G, NOT P(coin into chest) owned by Y. */
  open_zedit_from_live(dx, 3000);
  TEST_ASSERT_EQUAL_INT(2, count_commands(OLC_ZONE(dx)->cmd));
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dx)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('G', OLC_ZONE(dx)->cmd[1].command);

  /* Edit M via feed_zedit and save: O(chest, Y) and P(coin -> chest) remain intact. */
  feed_zedit(dx, "e");
  feed_zedit(dx, "0");
  feed_zedit(dx, "m");
  feed_zedit(dx, "3000");
  feed_zedit(dx, "2");
  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);
}

/* 58. Saving by snapshotted orig_cmd_ids preserves P when another room's load is deleted */
static void test_zedit_save_by_orig_cmd_ids_preserves_unconditional_p_after_other_room_delete(void)
{
  struct descriptor_data *del = make_builder("MobDeleter");
  struct descriptor_data *dx = make_builder("RoomXZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum mGuard = real_mobile(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oOtherContainer = real_object(3001);
  obj_rnum oCoin = real_object(3002);

  /* O(bag, X) -> M(guard, Y) -> P(coin -> external container, if=0) classified under Y. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oBag;   zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = mGuard; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'P'; zone_table[1].cmd[2].if_flag = 0; zone_table[1].cmd[2].arg1 = oCoin; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = oOtherContainer;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dx, 3000);
  TEST_ASSERT_EQUAL_INT(1, count_commands(OLC_ZONE(dx)->cmd));

  /* Edit O(bag) cap in room X. */
  feed_zedit(dx, "e");
  feed_zedit(dx, "0");
  feed_zedit(dx, "o");
  feed_zedit(dx, "3000");
  feed_zedit(dx, "2");

  /* Delete M(guard) in room Y; live table is now O(bag), P(coin -> other). */
  open_medit(del, 3000);
  feed_medit(del, "x");
  feed_medit(del, "y");

  /* Saving X removes only X's orig_cmd_ids, preserving P. */
  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT(2, zone_table[1].cmd[0].arg2);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 59. Deleting a row inside zedit removes its live row via orig_cmd_ids without pointer-pair UB */
static void test_zedit_delete_row_in_draft_removes_live_row_by_orig_cmd_id_no_ub(void)
{
  struct descriptor_data *dz = make_builder("RoomZedit");
  room_rnum rX = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum o0 = real_object(3000);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = o0; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rX;
  zone_table[1].cmd[2].command = 'S';

  open_zedit_from_live(dz, 3000);
  feed_zedit(dz, "d");
  feed_zedit(dz, "0");
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 60. Room grouping resolves P to the surviving container room after R removes another copy */
static void test_zedit_room_grouping_uses_surviving_container_after_r(void)
{
  struct descriptor_data *db = make_builder("RoomBZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  obj_rnum oChest = real_object(3000);
  obj_rnum oOther = real_object(3001);
  obj_rnum oCoin = real_object(3002);

  /* O(chest, A) -> O(chest, B) -> R(B, chest) -> O(other, A) -> P(coin -> chest). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 6);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oChest; zone_table[1].cmd[0].arg2 = 2; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 2; zone_table[1].cmd[1].arg3 = rB;
  zone_table[1].cmd[2].command = 'R'; zone_table[1].cmd[2].arg1 = rB;     zone_table[1].cmd[2].arg2 = oChest;
  zone_table[1].cmd[3].command = 'O'; zone_table[1].cmd[3].arg1 = oOther; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = rA;
  zone_table[1].cmd[4].command = 'P'; zone_table[1].cmd[4].if_flag = 0; zone_table[1].cmd[4].arg1 = oCoin; zone_table[1].cmd[4].arg2 = 1; zone_table[1].cmd[4].arg3 = oChest;
  zone_table[1].cmd[5].command = 'S';

  /* Room B must only load O(chest, B) and R(B, chest); P belongs to surviving chest in A. */
  open_zedit_from_live(db, 3001);
  TEST_ASSERT_EQUAL_INT(2, count_commands(OLC_ZONE(db)->cmd));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(db)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('R', OLC_ZONE(db)->cmd[1].command);

  /* Edit B's chest cap and save: P(coin -> chest) must remain intact in zone_table. */
  feed_zedit(db, "e");
  feed_zedit(db, "0");
  feed_zedit(db, "o");
  feed_zedit(db, "3000");
  feed_zedit(db, "3");
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NULL(db->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);
}

/* 61. zedit save preserves mobloaded across D and R so unconditional G/E survives */
static void test_zedit_save_keeps_unconditional_g_after_d_and_r(void)
{
  struct descriptor_data *da = make_builder("RoomAZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oB = real_object(3000);
  obj_rnum oSword = real_object(3001);

  /* M(A) -> D(A) -> O(B) -> G(sword, if=0). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'D'; zone_table[1].cmd[1].arg1 = rA; zone_table[1].cmd[1].arg2 = NORTH; zone_table[1].cmd[1].arg3 = 1;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].arg1 = oB; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rB;
  zone_table[1].cmd[3].command = 'G'; zone_table[1].cmd[3].if_flag = 0; zone_table[1].cmd[3].arg1 = oSword; zone_table[1].cmd[3].arg2 = 1;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(da, 3000);
  TEST_ASSERT_EQUAL_INT(3, count_commands(OLC_ZONE(da)->cmd));

  /* Edit M's cap and save: G must survive across D. */
  feed_zedit(da, "e");
  feed_zedit(da, "0");
  feed_zedit(da, "m");
  feed_zedit(da, "3000");
  feed_zedit(da, "2");
  feed_zedit(da, "q");
  feed_zedit(da, "y");
  TEST_ASSERT_NULL(da->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('D', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);
}

/* 62. Inserting a new M above existing E detaches E from the old mob's delete cascade */
static void test_zedit_inserting_mob_above_existing_gear_detaches_old_mob_cascade(void)
{
  struct descriptor_data *del = make_builder("MobDeleter");
  struct descriptor_data *dz = make_builder("RoomZedit");
  room_rnum rA = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oGear = real_object(3001);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0;    zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'E'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = oGear; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = WEAR_BODY;
  zone_table[1].cmd[2].command = 'S';

  open_zedit_from_live(dz, 3000);

  /* Insert a new M(3001) at row 1, directly above E(3001). */
  feed_zedit(dz, "n");
  feed_zedit(dz, "1");
  feed_zedit(dz, "m");
  feed_zedit(dz, "n");
  feed_zedit(dz, "3001");
  feed_zedit(dz, "1");

  /* Delete mob 3000: row 0 is disabled, but E(3001) now under M(3001) must survive. */
  open_medit(del, 3000);
  feed_medit(del, "x");
  feed_medit(del, "y");

  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('E', OLC_ZONE(dz)->cmd[2].command);

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3001), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 63. Saving an edited room keeps surviving rows in place so cross-room if_flag predecessors stay intact */
static void test_zedit_save_preserves_cross_room_order_and_if_flag_predecessor(void)
{
  struct descriptor_data *da = make_builder("RoomAZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oZero = real_object(3000);
  obj_rnum oGear = real_object(3001);

  /* M(A, cap=1) -> O(B, cap=0) -> E(if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0;    zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oZero; zone_table[1].cmd[1].arg2 = 0; zone_table[1].cmd[1].arg3 = rB;
  zone_table[1].cmd[2].command = 'E'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oGear; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = WEAR_BODY;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(da, 3000);
  feed_zedit(da, "e");
  feed_zedit(da, "0");
  feed_zedit(da, "m");
  feed_zedit(da, "3000");
  feed_zedit(da, "2");
  feed_zedit(da, "q");
  feed_zedit(da, "y");
  TEST_ASSERT_NULL(da->olc);

  /* Order stays M(cap=2), O(cap=0), E(if=1) so E keeps its original predecessor O. */
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT(2, zone_table[1].cmd[0].arg2);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT(0, zone_table[1].cmd[1].arg2);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 64. R removing an outer container also removes its nested P contents from room grouping */
static void test_zedit_room_grouping_cascades_r_removal_to_nested_p_contents(void)
{
  struct descriptor_data *db = make_builder("RoomBZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  obj_rnum oChest = real_object(3000);
  obj_rnum oCrate = real_object(3001);
  obj_rnum oCoin = real_object(3002);

  /* O(chest, A) -> O(crate, B) -> P(chest -> crate) -> R(B, crate) -> P(coin -> chest). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 6);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oChest; zone_table[1].cmd[0].arg2 = 2; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oCrate; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rB;
  zone_table[1].cmd[2].command = 'P'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oChest; zone_table[1].cmd[2].arg2 = 2; zone_table[1].cmd[2].arg3 = oCrate;
  zone_table[1].cmd[3].command = 'R'; zone_table[1].cmd[3].arg1 = rB; zone_table[1].cmd[3].arg2 = oCrate;
  zone_table[1].cmd[4].command = 'P'; zone_table[1].cmd[4].if_flag = 0; zone_table[1].cmd[4].arg1 = oCoin; zone_table[1].cmd[4].arg2 = 1; zone_table[1].cmd[4].arg3 = oChest;
  zone_table[1].cmd[5].command = 'S';

  /* Room B must only load O(crate), P(chest->crate), R(crate); P(coin->chest) belongs to A. */
  open_zedit_from_live(db, 3001);
  TEST_ASSERT_EQUAL_INT(3, count_commands(OLC_ZONE(db)->cmd));

  feed_zedit(db, "e");
  feed_zedit(db, "0");
  feed_zedit(db, "o");
  feed_zedit(db, "3001");
  feed_zedit(db, "2");
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NULL(db->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('R', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);
}

/* 65. Inserting O(bag) before P(coin -> bag) detaches P from the old mob's delete cascade */
static void test_zedit_inserted_object_load_detaches_following_p_from_old_mob_cascade(void)
{
  struct descriptor_data *del = make_builder("MobDeleter");
  struct descriptor_data *dz = make_builder("RoomZedit");
  room_rnum rA = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oCoin = real_object(3001);

  /* M(3000) -> G(bag, if=1) -> P(coin -> bag, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0;    zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'G'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = oBag;  zone_table[1].cmd[1].arg2 = 2;
  zone_table[1].cmd[2].command = 'P'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oCoin; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = oBag;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dz, 3000);

  /* Insert an unconditional O(bag) at row 2, right before P(coin -> bag). */
  feed_zedit(dz, "n");
  feed_zedit(dz, "2");
  feed_zedit(dz, "o");
  feed_zedit(dz, "n");
  feed_zedit(dz, "3000");
  feed_zedit(dz, "2");

  /* Delete mob 3000: M and G are disabled, but P(coin -> bag) under O(bag) must survive. */
  open_medit(del, 3000);
  feed_medit(del, "x");
  feed_medit(del, "y");

  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(dz)->cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', OLC_ZONE(dz)->cmd[3].command);

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 66. Zero-cap container loads are excluded from room grouping so P stays with the surviving container */
static void test_zedit_room_grouping_ignores_zero_cap_container_load(void)
{
  struct descriptor_data *db = make_builder("RoomBZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  obj_rnum oChest = real_object(3000);
  obj_rnum oCoin = real_object(3001);

  /* O(chest, A, cap=1) -> O(chest, B, cap=0) -> D(B) -> D(A) -> P(coin -> chest). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 6);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oChest; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 0; zone_table[1].cmd[1].arg3 = rB;
  zone_table[1].cmd[2].command = 'D'; zone_table[1].cmd[2].arg1 = rB; zone_table[1].cmd[2].arg2 = NORTH; zone_table[1].cmd[2].arg3 = 1;
  zone_table[1].cmd[3].command = 'D'; zone_table[1].cmd[3].arg1 = rA; zone_table[1].cmd[3].arg2 = NORTH; zone_table[1].cmd[3].arg3 = 1;
  zone_table[1].cmd[4].command = 'P'; zone_table[1].cmd[4].if_flag = 0; zone_table[1].cmd[4].arg1 = oCoin; zone_table[1].cmd[4].arg2 = 1; zone_table[1].cmd[4].arg3 = oChest;
  zone_table[1].cmd[5].command = 'S';

  /* Room B must only load O(chest, cap=0) and D(B); P belongs to A's cap=1 chest. */
  open_zedit_from_live(db, 3001);
  TEST_ASSERT_EQUAL_INT(2, count_commands(OLC_ZONE(db)->cmd));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(db)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('D', OLC_ZONE(db)->cmd[1].command);

  /* Edit B's door state and save: P(coin -> chest) must remain intact. */
  feed_zedit(db, "e");
  feed_zedit(db, "1");
  feed_zedit(db, "d");
  feed_zedit(db, "n");
  feed_zedit(db, "0");
  feed_zedit(db, "2");
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NULL(db->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('D', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT(2, zone_table[1].cmd[2].arg3);
  TEST_ASSERT_EQUAL_CHAR('D', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);
}

/* 67. Cap-exhausted container load in another room does not shadow earlier surviving container */
static void test_zedit_room_grouping_ignores_cap_exhausted_container_load(void)
{
  struct descriptor_data *db = make_builder("RoomBZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  obj_rnum oChest = real_object(3000);
  obj_rnum oCoin = real_object(3001);

  /* O(chest, A, cap=1) -> O(chest, B, cap=1) -> D(B) -> D(A) -> P(coin -> chest). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 6);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oChest; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rB;
  zone_table[1].cmd[2].command = 'D'; zone_table[1].cmd[2].arg1 = rB; zone_table[1].cmd[2].arg2 = NORTH; zone_table[1].cmd[2].arg3 = 1;
  zone_table[1].cmd[3].command = 'D'; zone_table[1].cmd[3].arg1 = rA; zone_table[1].cmd[3].arg2 = NORTH; zone_table[1].cmd[3].arg3 = 1;
  zone_table[1].cmd[4].command = 'P'; zone_table[1].cmd[4].if_flag = 0; zone_table[1].cmd[4].arg1 = oCoin; zone_table[1].cmd[4].arg2 = 1; zone_table[1].cmd[4].arg3 = oChest;
  zone_table[1].cmd[5].command = 'S';

  /* Room B's O(chest, cap=1) can never load after A's cap=1 chest; P belongs to A. */
  open_zedit_from_live(db, 3001);
  TEST_ASSERT_EQUAL_INT(2, count_commands(OLC_ZONE(db)->cmd));

  /* Delete B's never-loading chest and save: P(coin -> chest) must survive. */
  feed_zedit(db, "d");
  feed_zedit(db, "0");
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NULL(db->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('D', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('D', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);
}

/* 68. Inserting an unconditional row skips past a foreign conditional chain so its predecessor is preserved */
static void test_zedit_unconditional_insert_skips_foreign_conditional_chain(void)
{
  struct descriptor_data *dx = make_builder("RoomXZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oY = real_object(3001);

  /* M(X) -> O(Y, if=1). Insert unconditional O(X, 3002) at row 1 of X's draft. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = oY; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'S';

  open_zedit_from_live(dx, 3000);
  feed_zedit(dx, "n");
  feed_zedit(dx, "1");
  feed_zedit(dx, "o");
  feed_zedit(dx, "n");
  feed_zedit(dx, "3002");
  feed_zedit(dx, "1");
  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);

  /* O(Y, if=1) must remain directly after M(X), with the new unconditional O(X) after it. */
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)rY, zone_table[1].cmd[1].arg3);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)rX, zone_table[1].cmd[2].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 69. Cap-only edit preserves dependent cmd_ids so deleting chest still disables nested P */
static void test_zedit_cap_only_edit_preserves_dependent_cmd_ids_on_delete(void)
{
  struct descriptor_data *del = make_builder("ObjDeleter");
  struct descriptor_data *dz = make_builder("RoomZedit");
  room_rnum rX = real_room(3000);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oCoin = real_object(3002);

  /* O(bag) -> O(chest, cap=1) -> P(bag -> chest, if=1) -> P(coin -> bag, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oBag;   zone_table[1].cmd[0].arg2 = 2; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rX;
  zone_table[1].cmd[2].command = 'P'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oBag;  zone_table[1].cmd[2].arg2 = 2; zone_table[1].cmd[2].arg3 = oChest;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = oCoin; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oBag;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(dz, 3000);
  TEST_ASSERT_EQUAL_INT(4, count_commands(OLC_ZONE(dz)->cmd));

  /* Cap-only edit on row 1: O(chest) cap 1 -> 2. */
  feed_zedit(dz, "e");
  feed_zedit(dz, "1");
  feed_zedit(dz, "o");
  feed_zedit(dz, "n");
  feed_zedit(dz, "3001");
  feed_zedit(dz, "2");

  /* Delete chest (3001) live: all three dependent rows must be disabled via cmd_id. */
  open_oedit(del, 3001);
  feed_oedit(del, "x");
  feed_oedit(del, "y");

  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(dz)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz)->cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz)->cmd[3].command);

  /* Saving must NOT resurrect P(coin -> bag) onto the surviving O(bag). */
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 70. Removing nested P inside R-removed container does not undercount surviving container */
static void test_zedit_room_grouping_nested_p_removal_keeps_surviving_container_count(void)
{
  struct descriptor_data *dc = make_builder("RoomCZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  room_rnum rC = real_room(3002);
  obj_rnum oChest = real_object(3000);
  obj_rnum oCrate = real_object(3001);
  obj_rnum oCoin = real_object(3002);

  /* O(chest, A, cap=2) -> O(crate, B, cap=1) -> P(chest -> crate, cap=2) ->
   * R(B, crate) -> O(chest, C, cap=1) -> P(coin -> chest). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 7);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oChest; zone_table[1].cmd[0].arg2 = 2; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oCrate; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rB;
  zone_table[1].cmd[2].command = 'P'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oChest; zone_table[1].cmd[2].arg2 = 2; zone_table[1].cmd[2].arg3 = oCrate;
  zone_table[1].cmd[3].command = 'R'; zone_table[1].cmd[3].arg1 = rB; zone_table[1].cmd[3].arg2 = oCrate;
  zone_table[1].cmd[4].command = 'O'; zone_table[1].cmd[4].arg1 = oChest; zone_table[1].cmd[4].arg2 = 1; zone_table[1].cmd[4].arg3 = rC;
  zone_table[1].cmd[5].command = 'P'; zone_table[1].cmd[5].if_flag = 0; zone_table[1].cmd[5].arg1 = oCoin; zone_table[1].cmd[5].arg2 = 1; zone_table[1].cmd[5].arg3 = oChest;
  zone_table[1].cmd[6].command = 'S';

  /* A's chest survives so C's cap=1 chest cannot load; P(coin -> chest) belongs to A. */
  open_zedit_from_live(dc, 3002);
  TEST_ASSERT_EQUAL_INT(1, count_commands(OLC_ZONE(dc)->cmd));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(dc)->cmd[0].command);

  /* Delete C's cap-exhausted O and save: P(coin -> chest) must survive. */
  feed_zedit(dc, "d");
  feed_zedit(dc, "0");
  feed_zedit(dc, "q");
  feed_zedit(dc, "y");
  TEST_ASSERT_NULL(dc->olc);

  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);
}

/* 71. Guaranteed cap failure preserves previous tobj owner for unconditional T without stealing conditional T */
static void test_zedit_room_grouping_cap_failure_preserves_load_owner_for_uncond_tv(void)
{
  struct descriptor_data *da = make_builder("RoomAZedit");
  struct descriptor_data *db = make_builder("RoomBZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  obj_rnum oChest = real_object(3000);
  obj_rnum oKey = real_object(3001);

  /* O(chest, A, cap=1) -> O(key, B, cap=0) -> T(OBJ, if=1, arg3=B) -> T(OBJ, if=0, arg3=B). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oChest; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oKey;   zone_table[1].cmd[1].arg2 = 0; zone_table[1].cmd[1].arg3 = rB;
  zone_table[1].cmd[2].command = 'T'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = OBJ_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = rB;
  zone_table[1].cmd[3].command = 'T'; zone_table[1].cmd[3].if_flag = 0; zone_table[1].cmd[3].arg1 = OBJ_TRIGGER; zone_table[1].cmd[3].arg2 = 0; zone_table[1].cmd[3].arg3 = rB;
  zone_table[1].cmd[4].command = 'S';

  /* Unconditional T attaches to A's chest; skipped conditional T stays in B. */
  open_zedit_from_live(da, 3000);
  TEST_ASSERT_EQUAL_INT(2, count_commands(OLC_ZONE(da)->cmd));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(da)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('T', OLC_ZONE(da)->cmd[1].command);
  TEST_ASSERT_FALSE(OLC_ZONE(da)->cmd[1].if_flag);
  feed_zedit(da, "q");

  open_zedit_from_live(db, 3001);
  TEST_ASSERT_EQUAL_INT(2, count_commands(OLC_ZONE(db)->cmd));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(db)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('T', OLC_ZONE(db)->cmd[1].command);
  TEST_ASSERT_TRUE(OLC_ZONE(db)->cmd[1].if_flag);

  /* Deleting B's zero-cap O drops B's skipped conditional T, but preserves A's unconditional T. */
  feed_zedit(db, "d");
  feed_zedit(db, "0");
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NULL(db->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[1].command);
  TEST_ASSERT_FALSE(zone_table[1].cmd[1].if_flag);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 72. Definite G/E and P loads update global container counts so cap-exhausted O cannot steal P */
static void test_zedit_room_grouping_counts_definite_ge_and_p_loads(void)
{
  struct descriptor_data *db = make_builder("RoomBZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oChest = real_object(3000);
  obj_rnum oCrate = real_object(3001);
  obj_rnum oCoin = real_object(3002);

  /* Part A: M(A, cap=1) -> G(chest, cap=1, if=1) -> O(chest, B, cap=1) -> P(coin -> chest). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0;     zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'G'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 1;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].arg1 = oChest; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rB;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 0; zone_table[1].cmd[3].arg1 = oCoin; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oChest;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(db, 3001);
  TEST_ASSERT_EQUAL_INT(1, count_commands(OLC_ZONE(db)->cmd));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(db)->cmd[0].command);

  feed_zedit(db, "d");
  feed_zedit(db, "0");
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NULL(db->olc);

  TEST_ASSERT_EQUAL_CHAR('P', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);

  /* Part B: O(crate, A, cap=1) -> P(chest -> crate, cap=1, if=1) -> O(chest, B, cap=1) -> P(coin -> chest). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oCrate; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'P'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = oCrate;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].arg1 = oChest; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rB;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 0; zone_table[1].cmd[3].arg1 = oCoin; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oChest;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(db, 3001);
  TEST_ASSERT_EQUAL_INT(1, count_commands(OLC_ZONE(db)->cmd));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(db)->cmd[0].command);
  feed_zedit(db, "q");
}

/* 73. Conditional R skipped after failed predecessor does not remove surviving container */
static void test_zedit_room_grouping_skips_conditional_r_after_failed_predecessor(void)
{
  struct descriptor_data *da = make_builder("RoomAZedit");
  struct descriptor_data *db = make_builder("RoomBZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  obj_rnum oChest = real_object(3000);
  obj_rnum oCoin = real_object(3001);

  /* O(chest, A, cap=2) -> O(chest, B, cap=2) -> '*' -> R(B, chest, if=1) -> P(coin -> chest, if=0). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 6);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oChest; zone_table[1].cmd[0].arg2 = 2; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 2; zone_table[1].cmd[1].arg3 = rB;
  zone_table[1].cmd[2].command = '*';
  zone_table[1].cmd[3].command = 'R'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = rB; zone_table[1].cmd[3].arg2 = oChest;
  zone_table[1].cmd[4].command = 'P'; zone_table[1].cmd[4].if_flag = 0; zone_table[1].cmd[4].arg1 = oCoin; zone_table[1].cmd[4].arg2 = 1; zone_table[1].cmd[4].arg3 = oChest;
  zone_table[1].cmd[5].command = 'S';

  /* R is skipped after '*', so B's chest survives and P(coin -> chest) belongs to B, not A. */
  open_zedit_from_live(da, 3000);
  TEST_ASSERT_EQUAL_INT(1, count_commands(OLC_ZONE(da)->cmd));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(da)->cmd[0].command);
  feed_zedit(da, "q");

  open_zedit_from_live(db, 3001);
  TEST_ASSERT_EQUAL_INT(4, count_commands(OLC_ZONE(db)->cmd));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(db)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(db)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('R', OLC_ZONE(db)->cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('P', OLC_ZONE(db)->cmd[3].command);
  feed_zedit(db, "q");
}

/* 74. Converting E to T/V initializes arg3 immediately so deleting room at old wear slot does not cancel edit */
static void test_zedit_converting_e_to_t_ignores_unrelated_room_delete_at_old_wear_slot(void)
{
  struct descriptor_data *del = make_builder("RoomDeleter");
  struct descriptor_data *dz = make_builder("RoomZedit");
  room_rnum rX = real_room(3000);
  room_rnum rTop = real_room(3002);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);

  /* Ensure room 3002's rnum matches a wear slot integer stored in E.arg3. */
  TEST_ASSERT_EQUAL_UINT16(3, rTop);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = o0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'E'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = o1; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = (int)rTop;
  zone_table[1].cmd[2].command = 'S';

  open_zedit_from_live(dz, 3000);

  /* Convert row 1 from E to T and pause at ZEDIT_ARG1 (before ZEDIT_ARG2). */
  feed_zedit(dz, "e");
  feed_zedit(dz, "1");
  feed_zedit(dz, "t");
  TEST_ASSERT_EQUAL_INT(ZEDIT_ARG1, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_INT((int)rX, OLC_ZONE(dz)->cmd[1].arg3);

  /* Delete room 3002 (rnum == 3, matching old E.arg3): must NOT disable the new T or exit its editor. */
  open_redit(del, 3002);
  feed_redit(del, "x");
  feed_redit(del, "y");

  TEST_ASSERT_EQUAL_INT(ZEDIT_ARG1, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_CHAR('T', OLC_ZONE(dz)->cmd[1].command);

  /* Finish entering T (OBJ_TRIGGER, trig 3000) and save. */
  feed_zedit(dz, "1");
  feed_zedit(dz, "3000");
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3000), zone_table[1].cmd[1].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 75. Draft load deletion reconciles dependent cmd_ids without detaching O's P(* -> chest) chains */
static void test_zedit_draft_delete_detaches_reparented_dependents_safely(void)
{
  struct descriptor_data *del_mob = make_builder("MobDeleter");
  struct descriptor_data *del_obj = make_builder("ObjDeleter");
  struct descriptor_data *dz = make_builder("RoomZedit");
  room_rnum rX = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);
  obj_rnum oBag = real_object(3000);
  obj_rnum oChest = real_object(3001);
  obj_rnum oCoin = real_object(3002);

  /* Part A: M(3000) -> M(3001) -> E(gear). Delete M(3001) in draft, then delete mob 3001 live. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = m1; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rX;
  zone_table[1].cmd[2].command = 'E'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oBag; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = WEAR_BODY;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dz, 3000);
  feed_zedit(dz, "d");
  feed_zedit(dz, "1");

  /* Live delete of mob 3001 must NOT disable E(gear), which now belongs to M(3000). */
  open_medit(del_mob, 3001);
  feed_medit(del_mob, "x");
  feed_medit(del_mob, "y");

  TEST_ASSERT_EQUAL_CHAR('E', OLC_ZONE(dz)->cmd[1].command);

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);

  /* Part B: O(bag) -> O(chest) -> P(bag -> chest) -> P(coin -> bag). Deleting ONLY O(chest)
   * in draft must NOT detach P(coin -> bag) from chest's live delete cascade. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oBag;   zone_table[1].cmd[0].arg2 = 2; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oChest; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rX;
  zone_table[1].cmd[2].command = 'P'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oBag;  zone_table[1].cmd[2].arg2 = 2; zone_table[1].cmd[2].arg3 = oChest;
  zone_table[1].cmd[3].command = 'P'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = oCoin; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = oBag;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(dz, 3000);
  feed_zedit(dz, "d");
  feed_zedit(dz, "1");

  open_oedit(del_obj, 3001);
  feed_oedit(del_obj, "x");
  feed_oedit(del_obj, "y");

  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz)->cmd[2].command);

  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);

  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[1].command);
}

/* 76. Conflicting conditional insert before foreign if_flag chain refuses save atomically and keeps draft open */
static void test_zedit_conditional_insert_before_foreign_chain_refuses_save_and_keeps_draft(void)
{
  struct descriptor_data *dx = make_builder("RoomXZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum oY = real_object(3001);

  /* M(X) -> O(Y, if=1). Insert conditional O(X, 3002, cap=0, if=1) at row 1. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = oY; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'S';

  open_zedit_from_live(dx, 3000);
  /* Also edit zone name to verify refusal is atomic (headers untouched too). */
  feed_zedit(dx, "z");
  feed_zedit(dx, "Renamed Zone");
  feed_zedit(dx, "n");
  feed_zedit(dx, "1");
  feed_zedit(dx, "o");
  feed_zedit(dx, "y");
  feed_zedit(dx, "3002");
  feed_zedit(dx, "0");

  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dx, "q");
  feed_zedit(dx, "y");

  /* Save must be refused, draft kept open at main menu, live table & header untouched. */
  TEST_ASSERT_NOT_NULL(dx->olc);
  TEST_ASSERT_EQUAL_INT(ZEDIT_MAIN_MENU, OLC_MODE(dx));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3001"));
  TEST_ASSERT_EQUAL_STRING("Test Zone", zone_table[1].name);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)rY, zone_table[1].cmd[1].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);

  /* Builder fixes row 1 to unconditional (if=0) and retries save: now succeeds. */
  feed_zedit(dx, "e");
  feed_zedit(dx, "1");
  feed_zedit(dx, "o");
  feed_zedit(dx, "n");
  feed_zedit(dx, "3002");
  feed_zedit(dx, "1");
  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);

  TEST_ASSERT_EQUAL_STRING("Renamed Zone", zone_table[1].name);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)rY, zone_table[1].cmd[1].arg3);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)rX, zone_table[1].cmd[2].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
}

/* 77. Zone-65 layout refuses conditional G before foreign O(if=1) while allowing conditional T */
static void test_zedit_zone65_refuses_conditional_g_before_foreign_o_but_allows_t(void)
{
  struct descriptor_data *dx = make_builder("RoomXZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum mKeeper = real_mobile(3000);
  obj_rnum oKey = real_object(3000);
  obj_rnum oTreasure = real_object(3001);

  /* M(keeper, X) -> E(key, if=1) -> O(treasure, Y, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = mKeeper; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'E'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = oKey; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = WEAR_HOLD;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = oTreasure; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rY;
  zone_table[1].cmd[3].command = 'S';

  /* Conditional G after E(key) conflicts with O(treasure, Y, if=1). */
  open_zedit_from_live(dx, 3000);
  feed_zedit(dx, "n");
  feed_zedit(dx, "2");
  feed_zedit(dx, "g");
  feed_zedit(dx, "y");
  feed_zedit(dx, "3002");
  feed_zedit(dx, "1");

  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NOT_NULL(dx->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3001"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "earlier"));
  TEST_ASSERT_NULL(strstr(out_buf, "unconditional"));
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);

  /* Repositioning G earlier (row 1, before E(key)) saves cleanly. */
  feed_zedit(dx, "d");
  feed_zedit(dx, "2");
  feed_zedit(dx, "n");
  feed_zedit(dx, "1");
  feed_zedit(dx, "g");
  feed_zedit(dx, "y");
  feed_zedit(dx, "3002");
  feed_zedit(dx, "1");
  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);

  /* Control: conditional T(OBJ) after E(key) preserves last_cmd and must still save. */
  open_zedit_from_live(dx, 3000);
  feed_zedit(dx, "n");
  feed_zedit(dx, "3");
  feed_zedit(dx, "t");
  feed_zedit(dx, "1");
  feed_zedit(dx, "3000");
  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);

  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);
}

/* 78. Zone-292 M-before-foreign-E and Zone-264 unconditional-G-past-foreign-M both refuse save */
static void test_zedit_refuses_foreign_mob_register_conflicts_zone292_and_zone264(void)
{
  struct descriptor_data *dx = make_builder("RoomXZedit");
  struct descriptor_data *dy = make_builder("RoomYZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);
  obj_rnum o2 = real_object(3002);

  /* Part A (Zone 292): M(Leonna, X) -> O(Y, if=1) -> O(Y, if=1) -> E(gear, X, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = o0; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = o1; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rY;
  zone_table[1].cmd[3].command = 'E'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = o2; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = WEAR_BODY;
  zone_table[1].cmd[4].command = 'S';

  /* Inserting conditional M at row 2 of Y (directly before Leonna's E) is refused. */
  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "n");
  feed_zedit(dy, "2");
  feed_zedit(dy, "m");
  feed_zedit(dy, "y");
  feed_zedit(dy, "3001");
  feed_zedit(dy, "1");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q");
  feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);

  /* Inserting unconditional M at row 1 of Y (between Y's two O's, still before Leonna's E) is also refused. */
  feed_zedit(dy, "d");
  feed_zedit(dy, "2");
  feed_zedit(dy, "n");
  feed_zedit(dy, "1");
  feed_zedit(dy, "m");
  feed_zedit(dy, "n");
  feed_zedit(dy, "3001");
  feed_zedit(dy, "1");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q");
  feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);
  feed_zedit(dy, "q");
  feed_zedit(dy, "n");
  TEST_ASSERT_NULL(dy->olc);

  /* Part B (Zone 264): M(Firshee, X) -> E(amulet, if=1) -> M(Wailer, Y, if=1) -> E(ring, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'E'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = o0; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = WEAR_NECK_1;
  zone_table[1].cmd[2].command = 'M'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = m1; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rY;
  zone_table[1].cmd[3].command = 'E'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = o1; zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = WEAR_FINGER_R;
  zone_table[1].cmd[4].command = 'S';

  /* Unconditional G added to Firshee must NOT advance past foreign M(Wailer, if=1) onto Wailer. */
  open_zedit_from_live(dx, 3000);
  feed_zedit(dx, "n");
  feed_zedit(dx, "2");
  feed_zedit(dx, "g");
  feed_zedit(dx, "n");
  feed_zedit(dx, "3002");
  feed_zedit(dx, "1");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dx, "q");
  feed_zedit(dx, "y");
  TEST_ASSERT_NOT_NULL(dx->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3001"));
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);
  feed_zedit(dx, "q");
  feed_zedit(dx, "n");
  TEST_ASSERT_NULL(dx->olc);
}

/* 79. In-place edits and deletions refuse cross-room conflicts atomically */
static void test_zedit_in_place_edit_and_delete_refuse_cross_room_conflicts(void)
{
  struct descriptor_data *dy = make_builder("RoomYZedit");
  room_rnum rX = real_room(3000);
  room_rnum rY = real_room(3001);
  room_rnum rZ = real_room(3002);
  mob_rnum m0 = real_mobile(3000);
  mob_rnum m1 = real_mobile(3001);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);
  obj_rnum o2 = real_object(3002);

  /* Part A (Zone 292): M(Leonna, X) -> O(o0, Y, if=1) -> E(gear, X, if=1).
   * Editing Y's O in place into M(m1, Y) must NOT steal Leonna's E. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = o0; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'E'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = o2; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = WEAR_BODY;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "e");
  feed_zedit(dy, "0");
  feed_zedit(dy, "m");
  feed_zedit(dy, "3001");
  feed_zedit(dy, "1");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q");
  feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[2].command);
  feed_zedit(dy, "q");
  feed_zedit(dy, "n");
  TEST_ASSERT_NULL(dy->olc);

  /* Part B: In-place T(WLD, Y) -> O(Y) before foreign O(X, if=1) is refused,
   * lowering cap 1 -> 0 before foreign O(X, if=1) is refused, and raising
   * cap 1 -> 2 on the same O is allowed. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'T'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = WLD_TRIGGER; zone_table[1].cmd[1].arg2 = 0; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = o1; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rX;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "e");
  feed_zedit(dy, "0");
  feed_zedit(dy, "o");
  feed_zedit(dy, "3000");
  feed_zedit(dy, "1");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q");
  feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_EQUAL_CHAR('T', zone_table[1].cmd[1].command);
  feed_zedit(dy, "q");
  feed_zedit(dy, "n");
  TEST_ASSERT_NULL(dy->olc);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].if_flag = 0; zone_table[1].cmd[1].arg1 = o0; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = o1; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rX;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "e");
  feed_zedit(dy, "0");
  feed_zedit(dy, "o");
  feed_zedit(dy, "3000");
  feed_zedit(dy, "0");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q");
  feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_EQUAL_INT(1, zone_table[1].cmd[1].arg2);

  /* Raising cap 1 -> 2 on the same O saves cleanly. */
  feed_zedit(dy, "e");
  feed_zedit(dy, "0");
  feed_zedit(dy, "o");
  feed_zedit(dy, "3000");
  feed_zedit(dy, "2");
  feed_zedit(dy, "q");
  feed_zedit(dy, "y");
  TEST_ASSERT_NULL(dy->olc);
  TEST_ASSERT_EQUAL_INT(2, zone_table[1].cmd[1].arg2);

  /* Part C: Deleting unconditional root M(Y, if=0) directly before foreign
   * O(X, if=1) (both at index 0 and after D(Z)) must be refused. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'D'; zone_table[1].cmd[0].arg1 = rZ; zone_table[1].cmd[0].arg2 = NORTH; zone_table[1].cmd[0].arg3 = 1;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].if_flag = 0; zone_table[1].cmd[1].arg1 = m1; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = o1; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rX;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "d");
  feed_zedit(dy, "0");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q");
  feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[1].command);
  feed_zedit(dy, "q");
  feed_zedit(dy, "n");
  TEST_ASSERT_NULL(dy->olc);
}

/* 80. Upstream interleaved foreign rows cannot hijack a draft's own registers */
static void test_zedit_upstream_foreign_interleaving_refuses_hijacked_draft_save(void)
{
  struct descriptor_data *db = make_builder("RoomBZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  mob_rnum mA = real_mobile(3000);
  mob_rnum mB = real_mobile(3001);
  obj_rnum oA = real_object(3000);
  obj_rnum oB = real_object(3001);
  obj_rnum oGear = real_object(3002);

  /* Part A: M(mobB, B) -> M(mobA, A) -> O(objB, B). Inserting E(gearB) at
   * row 2 of B would equip onto mobA in room A and must be refused. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = mB; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rB;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].arg1 = mA; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rA;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].arg1 = oB; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rB;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(db, 3001);
  feed_zedit(db, "n");
  feed_zedit(db, "2");
  feed_zedit(db, "e");
  feed_zedit(db, "y");
  feed_zedit(db, "3002");
  feed_zedit(db, "1");
  feed_zedit(db, "5");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NOT_NULL(db->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
  feed_zedit(db, "q");
  feed_zedit(db, "n");
  TEST_ASSERT_NULL(db->olc);

  /* Part B: O(objB, B) -> O(objA, A) -> WLD T(B). Inserting T(OBJ_TRIGGER) at
   * row 2 of B would attach to objA in room A and must be refused. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oB; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rB;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = oA; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rA;
  zone_table[1].cmd[2].command = 'T'; zone_table[1].cmd[2].arg1 = WLD_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = rB;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(db, 3001);
  feed_zedit(db, "n");
  feed_zedit(db, "2");
  feed_zedit(db, "t");
  feed_zedit(db, "1");
  feed_zedit(db, "3000");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NOT_NULL(db->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
  feed_zedit(db, "q");
  feed_zedit(db, "n");
  TEST_ASSERT_NULL(db->olc);

  /* Part C: O(objB, B) -> D(A) -> WLD T(B). Foreign D clears tobj, so
   * inserting T(OBJ_TRIGGER) at row 2 of B has no target and must be refused. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = oB; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rB;
  zone_table[1].cmd[1].command = 'D'; zone_table[1].cmd[1].arg1 = rA; zone_table[1].cmd[1].arg2 = NORTH; zone_table[1].cmd[1].arg3 = 1;
  zone_table[1].cmd[2].command = 'T'; zone_table[1].cmd[2].arg1 = WLD_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = rB;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(db, 3001);
  feed_zedit(db, "n");
  feed_zedit(db, "2");
  feed_zedit(db, "t");
  feed_zedit(db, "1");
  feed_zedit(db, "3000");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NOT_NULL(db->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
  feed_zedit(db, "q");
  feed_zedit(db, "n");
  TEST_ASSERT_NULL(db->olc);

  /* Part D: M(mobA, A) -> O(objB, B, if=1). Inserting M(mobB, B, if=0) at
   * row 0 and E(gearB, if=1) at row 2 puts M(mobB) before M(mobA), hijacking
   * E(gearB) onto mobA — must be refused. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = mA; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = oB; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rB;
  zone_table[1].cmd[2].command = 'S';

  open_zedit_from_live(db, 3001);
  feed_zedit(db, "n");
  feed_zedit(db, "0");
  feed_zedit(db, "m");
  feed_zedit(db, "3001");
  feed_zedit(db, "1");
  feed_zedit(db, "n");
  feed_zedit(db, "2");
  feed_zedit(db, "e");
  feed_zedit(db, "y");
  feed_zedit(db, "3002");
  feed_zedit(db, "1");
  feed_zedit(db, "5");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NOT_NULL(db->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
  feed_zedit(db, "q");
  feed_zedit(db, "n");
  TEST_ASSERT_NULL(db->olc);
  (void)oGear;
}

/* 81. last_live_pos < 0 anchor search skips dead orig_cmd_id to next live slot */
static void test_zedit_insert_before_dead_orig_cmd_id_anchors_to_next_surviving_row(void)
{
  struct descriptor_data *db = make_builder("RoomBZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  mob_rnum mA = real_mobile(3000);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);

  /* Live: 0: M(mA, A), 1: O(o0, B), 2: O(o1, B). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = mA; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rA;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = o0; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rB;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].arg1 = o1; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rB;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(db, 3001);
  /* Repoint draft row 0 to o2 (detaches cmd_id while keeping orig_cmd_id). */
  feed_zedit(db, "e");
  feed_zedit(db, "0");
  feed_zedit(db, "o");
  feed_zedit(db, "3002");
  feed_zedit(db, "1");

  /* Concurrently remove live row 1 (o0) so draft row 0's orig_cmd_id is dead,
   * while draft row 1 (o1) still survives live at index 1. */
  delete_live_zone_command(1, 1);

  /* Insert a new D(B) at row 0 of B's draft and save: must anchor before
   * surviving O(o1, B) (after M(mA, A)), NOT scatter to index 0 before M(mA, A). */
  feed_zedit(db, "n");
  feed_zedit(db, "0");
  feed_zedit(db, "d");
  feed_zedit(db, "0");
  feed_zedit(db, "1");
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NULL(db->olc);

  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)rA, zone_table[1].cmd[0].arg3);
  TEST_ASSERT_EQUAL_CHAR('D', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)rB, zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)rB, zone_table[1].cmd[2].arg3);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_INT((int)rB, zone_table[1].cmd[3].arg3);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);
}

/* 82. Changing command type in ZEDIT_COMMAND_TYPE clears stale non-room args */
static void test_zedit_type_change_clears_stale_args_against_mid_edit_deletes(void)
{
  struct descriptor_data *dz = make_builder("RoomZedit");
  struct descriptor_data *del_obj = make_builder("ObjDeleter");
  room_rnum rX = real_room(3000);
  mob_rnum m0 = real_mobile(3000);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);

  /* Part A: O(o0, cap=1) -> T clears arg2 to NOTHING (not stale 1), and
   * brand-new N -> T also sets arg2 to NOTHING. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].arg1 = o0; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rX;
  zone_table[1].cmd[2].command = 'E'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = o1; zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = 2;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dz, 3000);
  feed_zedit(dz, "e");
  feed_zedit(dz, "1");
  feed_zedit(dz, "t");
  TEST_ASSERT_EQUAL_INT(ZEDIT_ARG1, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_INT((int)NOTHING, OLC_ZONE(dz)->cmd[1].arg2);
  TEST_ASSERT_EQUAL_INT((int)rX, OLC_ZONE(dz)->cmd[1].arg3);
  /* Complete T cleanly so we can test other conversions on the same draft. */
  feed_zedit(dz, "2");
  feed_zedit(dz, "3000");

  /* Part B: E(o1, cap=1, wear=2) -> P clears stale arg3 (old wear 2 == o2 rnum),
   * so deleting object 3002 (rnum 2) mid-edit does NOT disable the new P. */
  feed_zedit(dz, "e");
  feed_zedit(dz, "2");
  feed_zedit(dz, "p");
  TEST_ASSERT_EQUAL_INT(ZEDIT_IF_FLAG, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_INT(-1, OLC_ZONE(dz)->cmd[2].arg1);
  TEST_ASSERT_EQUAL_INT(-1, OLC_ZONE(dz)->cmd[2].arg3);

  open_oedit(del_obj, 3002);
  feed_oedit(del_obj, "x");
  feed_oedit(del_obj, "y");
  TEST_ASSERT_EQUAL_INT(ZEDIT_IF_FLAG, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_CHAR('P', OLC_ZONE(dz)->cmd[2].command);

  /* Finish P (o0 into o1) cleanly. */
  feed_zedit(dz, "n");
  feed_zedit(dz, "3000");
  feed_zedit(dz, "1");
  feed_zedit(dz, "3001");

  /* Part C: P -> R at row 2 clears stale arg2 and sets arg1 = rX immediately,
   * so deleting object 3001 (rnum 1 == old arg2) while at ZEDIT_IF_FLAG does
   * NOT disable the new R. */
  feed_zedit(dz, "e");
  feed_zedit(dz, "2");
  feed_zedit(dz, "r");
  TEST_ASSERT_EQUAL_INT(ZEDIT_IF_FLAG, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_INT((int)rX, OLC_ZONE(dz)->cmd[2].arg1);
  TEST_ASSERT_EQUAL_INT(-1, OLC_ZONE(dz)->cmd[2].arg2);

  open_oedit(del_obj, 3001);
  feed_oedit(del_obj, "x");
  feed_oedit(del_obj, "y");
  TEST_ASSERT_EQUAL_INT(ZEDIT_IF_FLAG, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_CHAR('R', OLC_ZONE(dz)->cmd[2].command);

  /* Finish R cleanly and close draft (leaving object 3000 in obj_proto). */
  feed_zedit(dz, "n");
  feed_zedit(dz, "3000");
  feed_zedit(dz, "q");
  feed_zedit(dz, "n");
  TEST_ASSERT_NULL(dz->olc);
}

/* 82b. Converting M(m0=0) to O clears stale arg1 before mid-edit obj 0 delete */
static void test_zedit_m_to_o_type_change_clears_stale_arg1(void)
{
  struct descriptor_data *dz = make_builder("RoomZedit");
  struct descriptor_data *del_obj = make_builder("ObjDeleter");
  room_rnum rX = real_room(3000);
  mob_rnum m0 = real_mobile(3000);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 2);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = m0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'S';

  open_zedit_from_live(dz, 3000);
  feed_zedit(dz, "e");
  feed_zedit(dz, "0");
  feed_zedit(dz, "o");
  TEST_ASSERT_EQUAL_INT(ZEDIT_ARG1, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_INT(-1, OLC_ZONE(dz)->cmd[0].arg1);
  TEST_ASSERT_EQUAL_INT((int)rX, OLC_ZONE(dz)->cmd[0].arg3);

  /* Deleting object 3000 (rnum 0 == old M.arg1) must NOT disable the new O. */
  open_oedit(del_obj, 3000);
  feed_oedit(del_obj, "x");
  feed_oedit(del_obj, "y");
  TEST_ASSERT_EQUAL_INT(ZEDIT_ARG1, OLC_MODE(dz));
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(dz)->cmd[0].command);

  /* Finish O with surviving object 3001 and save cleanly. */
  feed_zedit(dz, "3001");
  feed_zedit(dz, "1");
  feed_zedit(dz, "q");
  feed_zedit(dz, "y");
  TEST_ASSERT_NULL(dz->olc);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[0].arg1);
}

/* 83. Checks #2 and #3 do not treat conditional/fallible rows as unconditional barriers */
static void test_zedit_refuses_conflicts_across_conditional_and_fallible_barriers(void)
{
  struct descriptor_data *db = make_builder("RoomBZedit");
  room_rnum rA = real_room(3000);
  room_rnum rB = real_room(3001);
  mob_rnum mA = real_mobile(3000);
  mob_rnum mB = real_mobile(3001);
  obj_rnum o0 = real_object(3000);
  obj_rnum o1 = real_object(3001);

  /* Part A: O(B) -> M(mA, A, if=1) -> G(o1, A, if=0). Inserting M(mB, B) before
   * conditional/cap-fallible M(mA, A) can still reach unconditional G(o1, A). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = o0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rB;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = mA; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rA;
  zone_table[1].cmd[2].command = 'G'; zone_table[1].cmd[2].if_flag = 0; zone_table[1].cmd[2].arg1 = o1; zone_table[1].cmd[2].arg2 = 1;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(db, 3001);
  feed_zedit(db, "n");
  feed_zedit(db, "1");
  feed_zedit(db, "m");
  feed_zedit(db, "n");
  feed_zedit(db, "3001");
  feed_zedit(db, "1");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NOT_NULL(db->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
  feed_zedit(db, "q");
  feed_zedit(db, "n");
  TEST_ASSERT_NULL(db->olc);

  /* Control A: normal zone O(B) -> M(mA, A, if=0) -> G(o1, A, if=1). Because
   * G is conditional on M(mA), inserting M(mB, B) before M(mA) is safe. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = o0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rB;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].if_flag = 0; zone_table[1].cmd[1].arg1 = mA; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rA;
  zone_table[1].cmd[2].command = 'G'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = o1; zone_table[1].cmd[2].arg2 = 1;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(db, 3001);
  feed_zedit(db, "n");
  feed_zedit(db, "1");
  feed_zedit(db, "m");
  feed_zedit(db, "n");
  feed_zedit(db, "3001");
  feed_zedit(db, "1");
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NULL(db->olc);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)rB, zone_table[1].cmd[1].arg3);

  /* Part B: O(B) -> D(A, if=1) -> T(OBJ, A, if=0). Inserting M(mB, B) clears
   * tobj even on cap failure (last_cmd=0), skipping conditional D(A, if=1) and
   * affecting unconditional T(OBJ, A, if=0) — must be refused. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = o0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rB;
  zone_table[1].cmd[1].command = 'D'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = rA; zone_table[1].cmd[1].arg2 = NORTH; zone_table[1].cmd[1].arg3 = 1;
  zone_table[1].cmd[2].command = 'T'; zone_table[1].cmd[2].if_flag = 0; zone_table[1].cmd[2].arg1 = OBJ_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = rA;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(db, 3001);
  feed_zedit(db, "n");
  feed_zedit(db, "1");
  feed_zedit(db, "m");
  feed_zedit(db, "n");
  feed_zedit(db, "3001");
  feed_zedit(db, "1");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NOT_NULL(db->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
  feed_zedit(db, "q");
  feed_zedit(db, "n");
  TEST_ASSERT_NULL(db->olc);

  /* Control B: unconditional D(A, if=0) reliably clears tmob/tobj before
   * T(OBJ, A, if=0), so inserting M(mB, B) succeeds. */
  zone_table[1].cmd[1].if_flag = 0;
  open_zedit_from_live(db, 3001);
  feed_zedit(db, "n");
  feed_zedit(db, "1");
  feed_zedit(db, "m");
  feed_zedit(db, "n");
  feed_zedit(db, "3001");
  feed_zedit(db, "1");
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NULL(db->olc);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)rB, zone_table[1].cmd[1].arg3);

  /* Part C: O(B) -> M(mA, A, if=0) -> T(MOB, A, if=0). On warm reset when mA
   * hits cap, M(mB, B) would leak into unconditional T(MOB, A, if=0) — refused. */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = o0; zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rB;
  zone_table[1].cmd[1].command = 'M'; zone_table[1].cmd[1].if_flag = 0; zone_table[1].cmd[1].arg1 = mA; zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rA;
  zone_table[1].cmd[2].command = 'T'; zone_table[1].cmd[2].if_flag = 0; zone_table[1].cmd[2].arg1 = MOB_TRIGGER; zone_table[1].cmd[2].arg2 = 0; zone_table[1].cmd[2].arg3 = rA;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(db, 3001);
  feed_zedit(db, "n");
  feed_zedit(db, "1");
  feed_zedit(db, "m");
  feed_zedit(db, "n");
  feed_zedit(db, "3001");
  feed_zedit(db, "1");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(db, "q");
  feed_zedit(db, "y");
  TEST_ASSERT_NOT_NULL(db->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[3].command);
  feed_zedit(db, "q");
  feed_zedit(db, "n");
  TEST_ASSERT_NULL(db->olc);
}

/* 84. Empty-table NOWHERE sentinels in genzon.c do not loop or access out of bounds */
static void test_genzon_empty_world_and_zone_table_nowhere_guards(void)
{
  zone_rnum saved_top_zone = top_of_zone_table;
  room_rnum saved_top_world = top_of_world;
  struct zone_data draft;
  struct zone_room_group_state st;
  struct reset_com wld_t;

  memset(&draft, 0, sizeof(draft));
  CREATE(draft.cmd, struct reset_com, 2);
  draft.cmd[0].command = 'D';
  draft.cmd[1].command = 'S';

  top_of_zone_table = NOWHERE;
  delete_live_zone_command(0, 0);
  delete_zone_command(&draft, 0);
  top_of_zone_table = saved_top_zone;

  TEST_ASSERT_EQUAL_CHAR('S', draft.cmd[0].command);
  free(draft.cmd);

  memset(&wld_t, 0, sizeof(wld_t));
  wld_t.command = 'T';
  wld_t.arg1 = WLD_TRIGGER;
  wld_t.arg2 = 0;
  wld_t.arg3 = 0;

  zone_room_group_init(&st);
  top_of_world = NOWHERE;
  zone_room_group_step(&st, &wld_t);
  top_of_world = saved_top_world;
  TEST_ASSERT_EQUAL_INT(ZRG_NO, st.last_cmd);
  zone_room_group_free(&st);
}

/* Zone 292 shape: M(Leonna, X) -> O(cloak, Y, if=1) -> O(dreamblade, Y, if=1)
 * -> E(jerkin, X, if=1).  Leonna's E only runs when her M loaded. */
static void load_zone292_leonna_chain(void)
{
  room_rnum rX = real_room(3000), rY = real_room(3001);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = real_mobile(3000); zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = real_object(3000); zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = real_object(3002); zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rY;
  zone_table[1].cmd[3].command = 'E'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = real_object(3001); zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = WEAR_BODY;
  zone_table[1].cmd[4].command = 'S';
}

/* 86. Editing draft row 0 keeps its live if_flag (Zone 292), while turning row 1
 * unconditional inside the chain refuses with an edit-specific hint. */
static void test_zedit_row0_edit_keeps_live_if_flag_zone292(void)
{
  struct descriptor_data *dy = make_builder("RoomYZedit");

  load_zone292_leonna_chain();
  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "e"); feed_zedit(dy, "0"); feed_zedit(dy, "o");
  feed_zedit(dy, "3000"); feed_zedit(dy, "2");
  feed_zedit(dy, "q"); feed_zedit(dy, "y");
  TEST_ASSERT_NULL(dy->olc);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT(2, zone_table[1].cmd[1].arg2);
  TEST_ASSERT_EQUAL_INT(1, zone_table[1].cmd[1].if_flag);

  /* Turning row 1 (dreamblade) from if=1 to if=0 before Leonna's E is refused
   * with edit-specific advice (not insert advice). */
  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "e"); feed_zedit(dy, "1"); feed_zedit(dy, "o");
  feed_zedit(dy, "n"); feed_zedit(dy, "3002"); feed_zedit(dy, "1");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q"); feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "keep its type, target, and if-flag"));
  TEST_ASSERT_NULL(strstr(out_buf, "Try inserting"));
  TEST_ASSERT_EQUAL_INT(1, zone_table[1].cmd[2].if_flag);
  feed_zedit(dy, "q"); feed_zedit(dy, "n");
  TEST_ASSERT_NULL(dy->olc);
}

/* 87. Unconditional insert is refused inside another room's if_flag chain even
 * through an own if_flag == 1 row, suggesting if-flag 'y'; appending after the
 * chain (or making it conditional) saves cleanly. */
static void test_zedit_uncond_insert_refused_inside_foreign_chain_through_own_row(void)
{
  struct descriptor_data *dy = make_builder("RoomYZedit");

  load_zone292_leonna_chain();
  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "n"); feed_zedit(dy, "1"); feed_zedit(dy, "o");
  feed_zedit(dy, "n"); feed_zedit(dy, "3000"); feed_zedit(dy, "5");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q"); feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "if-flag 'y'"));
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[4].command);

  feed_zedit(dy, "d"); feed_zedit(dy, "1");
  feed_zedit(dy, "n"); feed_zedit(dy, "2"); feed_zedit(dy, "o");
  feed_zedit(dy, "n"); feed_zedit(dy, "3000"); feed_zedit(dy, "5");
  feed_zedit(dy, "q"); feed_zedit(dy, "y");
  TEST_ASSERT_NULL(dy->olc);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[4].command);
  TEST_ASSERT_EQUAL_INT(0, zone_table[1].cmd[4].if_flag);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[5].command);
}

/* 88. Zones 61/257 shape: two sides of one door chained across rooms.
 * Changing only Y's door state saves and keeps the live if_flag. */
static void test_zedit_row0_door_state_edit_keeps_if_flag(void)
{
  struct descriptor_data *dy = make_builder("RoomYZedit");
  room_rnum rX = real_room(3000), rY = real_room(3001), rZ = real_room(3002);

  /* M(X) -> D(Y, north, if=1) -> D(Z, south, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = real_mobile(3000); zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'D'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = rY; zone_table[1].cmd[1].arg2 = NORTH; zone_table[1].cmd[1].arg3 = 1;
  zone_table[1].cmd[2].command = 'D'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = rZ; zone_table[1].cmd[2].arg2 = SOUTH; zone_table[1].cmd[2].arg3 = 1;
  zone_table[1].cmd[3].command = 'S';

  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "e"); feed_zedit(dy, "0"); feed_zedit(dy, "d");
  feed_zedit(dy, "0"); feed_zedit(dy, "2");
  feed_zedit(dy, "q"); feed_zedit(dy, "y");
  TEST_ASSERT_NULL(dy->olc);
  TEST_ASSERT_EQUAL_INT(2, zone_table[1].cmd[1].arg3);
  TEST_ASSERT_EQUAL_INT(1, zone_table[1].cmd[1].if_flag);
}

/* 89. Changing only an E command's wear slot before a foreign if_flag == 1 row saves cleanly */
static void test_zedit_e_wear_slot_edit_allowed_before_foreign_conditional(void)
{
  struct descriptor_data *dx = make_builder("RoomXZedit");
  room_rnum rX = real_room(3000), rY = real_room(3001);
  char slotbuf[16];

  /* Zone 65 shape: M(X) -> E(key, X, WEAR_HOLD, if=1) -> O(treasure, Y, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 4);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = real_mobile(3000); zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'E'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = real_object(3000); zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = WEAR_HOLD;
  zone_table[1].cmd[2].command = 'O'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = real_object(3001); zone_table[1].cmd[2].arg2 = 1; zone_table[1].cmd[2].arg3 = rY;
  zone_table[1].cmd[3].command = 'S';

  snprintf(slotbuf, sizeof(slotbuf), "%d", WEAR_WIELD + 1);
  open_zedit_from_live(dx, 3000);
  feed_zedit(dx, "e"); feed_zedit(dx, "1"); feed_zedit(dx, "e");
  feed_zedit(dx, "y"); feed_zedit(dx, "3000"); feed_zedit(dx, "1");
  feed_zedit(dx, slotbuf);
  feed_zedit(dx, "q"); feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);
  TEST_ASSERT_EQUAL_CHAR('E', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT(WEAR_WIELD, zone_table[1].cmd[1].arg3);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[2].command);
}

/* 90. Deleting an unconditional root through an own if_flag == 1 row before a
 * foreign if_flag == 1 row is refused with a delete-specific hint */
static void test_zedit_delete_uncond_root_through_own_conditional_refused(void)
{
  struct descriptor_data *dy = make_builder("RoomYZedit");
  room_rnum rX = real_room(3000), rY = real_room(3001), rZ = real_room(3002);

  /* D(Z, if=0) -> O(Y, if=0) -> D(Y, if=1) -> D(X, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'D'; zone_table[1].cmd[0].if_flag = 0; zone_table[1].cmd[0].arg1 = rZ; zone_table[1].cmd[0].arg2 = NORTH; zone_table[1].cmd[0].arg3 = 1;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].if_flag = 0; zone_table[1].cmd[1].arg1 = real_object(3000); zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'D'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = rY; zone_table[1].cmd[2].arg2 = NORTH; zone_table[1].cmd[2].arg3 = 1;
  zone_table[1].cmd[3].command = 'D'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = rX; zone_table[1].cmd[3].arg2 = SOUTH; zone_table[1].cmd[3].arg3 = 2;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "d"); feed_zedit(dy, "0");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q"); feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "Cannot save"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "before deleting it"));
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[1].command);
  feed_zedit(dy, "q"); feed_zedit(dy, "n");
  TEST_ASSERT_NULL(dy->olc);
}

/* 91. Draft row 0 that kept if_flag == 1 from live clears if_flag to 0 if its
 * live slot was concurrently deleted before save, so it does not land dead at row 0 */
static void test_zedit_row0_dead_live_slot_clears_if_flag_on_save(void)
{
  struct descriptor_data *dy = make_builder("RoomYZedit");
  room_rnum rX = real_room(3000), rY = real_room(3001);

  /* Live: 0: M(X), 1: O(o0, Y, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 3);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = real_mobile(3000); zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'O'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = real_object(3000); zone_table[1].cmd[1].arg2 = 1; zone_table[1].cmd[1].arg3 = rY;
  zone_table[1].cmd[2].command = 'S';

  open_zedit_from_live(dy, 3001);
  /* Repoint row 0 from o0 to o1 (detaches cmd_id while keeping orig_cmd_id and if_flag=1). */
  feed_zedit(dy, "e"); feed_zedit(dy, "0"); feed_zedit(dy, "o");
  feed_zedit(dy, "3001"); feed_zedit(dy, "1");
  TEST_ASSERT_EQUAL_INT(1, OLC_ZONE(dy)->cmd[0].if_flag);

  /* Concurrently delete live row 1 (o0) so row 0's live slot is gone before save. */
  delete_live_zone_command(1, 1);

  feed_zedit(dy, "q"); feed_zedit(dy, "y");
  TEST_ASSERT_NULL(dy->olc);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[0].arg1);
  TEST_ASSERT_EQUAL_INT(0, zone_table[1].cmd[0].if_flag);
  TEST_ASSERT_EQUAL_CHAR('M', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('S', zone_table[1].cmd[2].command);
}

/* 92. Zone 269 shape (room 26966 after its feather): O(Y, if=0) -> D(Z, if=1)
 * -> D(Y, if=1) -> D(W, if=1).  An unconditional insert after the O skips Z's
 * door, stops before Y's own door and is refused for W's.  The hint must not
 * suggest if-flag 'y': unadvanced, the conditional row lands before Z's door
 * and is refused too. */
static void test_zedit_uncond_chain_hint_only_when_conditional_would_save(void)
{
  struct descriptor_data *dy = make_builder("RoomYZedit");
  room_rnum rW = real_room(3000), rY = real_room(3001), rZ = real_room(3002);

  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'O'; zone_table[1].cmd[0].arg1 = real_object(3000); zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rY;
  zone_table[1].cmd[1].command = 'D'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = rZ; zone_table[1].cmd[1].arg2 = SOUTH; zone_table[1].cmd[1].arg3 = 1;
  zone_table[1].cmd[2].command = 'D'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = rY; zone_table[1].cmd[2].arg2 = NORTH; zone_table[1].cmd[2].arg3 = 1;
  zone_table[1].cmd[3].command = 'D'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = rW; zone_table[1].cmd[3].arg2 = EAST; zone_table[1].cmd[3].arg3 = 2;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(dy, 3001);
  feed_zedit(dy, "n"); feed_zedit(dy, "1"); feed_zedit(dy, "o");
  feed_zedit(dy, "n"); feed_zedit(dy, "3001"); feed_zedit(dy, "5");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q"); feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3000"));
  TEST_ASSERT_NULL(strstr(out_buf, "if-flag 'y'"));

  /* The conditional version is refused for Z's door. */
  feed_zedit(dy, "d"); feed_zedit(dy, "1");
  feed_zedit(dy, "n"); feed_zedit(dy, "1"); feed_zedit(dy, "o");
  feed_zedit(dy, "y"); feed_zedit(dy, "3001"); feed_zedit(dy, "5");
  out_buf[0] = '\0'; out_len = 0;
  feed_zedit(dy, "q"); feed_zedit(dy, "y");
  TEST_ASSERT_NOT_NULL(dy->olc);
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "room 3002"));
  feed_zedit(dy, "q"); feed_zedit(dy, "n");
  TEST_ASSERT_NULL(dy->olc);
}

/* 93. Repointing a conditional G deeper in a run that ends in another room's
 * conditional row saves, matching deleting and re-adding the conditional G. */
static void test_zedit_conditional_edit_deep_in_foreign_chain_saves(void)
{
  struct descriptor_data *dx = make_builder("RoomXZedit");
  room_rnum rX = real_room(3000), rY = real_room(3001);

  /* M(X) -> G(o0, if=1) -> D(X, if=1) -> O(o2, Y, if=1). */
  free(zone_table[1].cmd);
  CREATE(zone_table[1].cmd, struct reset_com, 5);
  zone_table[1].cmd[0].command = 'M'; zone_table[1].cmd[0].arg1 = real_mobile(3000); zone_table[1].cmd[0].arg2 = 1; zone_table[1].cmd[0].arg3 = rX;
  zone_table[1].cmd[1].command = 'G'; zone_table[1].cmd[1].if_flag = 1; zone_table[1].cmd[1].arg1 = real_object(3000); zone_table[1].cmd[1].arg2 = 1;
  zone_table[1].cmd[2].command = 'D'; zone_table[1].cmd[2].if_flag = 1; zone_table[1].cmd[2].arg1 = rX; zone_table[1].cmd[2].arg2 = NORTH; zone_table[1].cmd[2].arg3 = 1;
  zone_table[1].cmd[3].command = 'O'; zone_table[1].cmd[3].if_flag = 1; zone_table[1].cmd[3].arg1 = real_object(3002); zone_table[1].cmd[3].arg2 = 1; zone_table[1].cmd[3].arg3 = rY;
  zone_table[1].cmd[4].command = 'S';

  open_zedit_from_live(dx, 3000);
  feed_zedit(dx, "e"); feed_zedit(dx, "1"); feed_zedit(dx, "g");
  feed_zedit(dx, "y"); feed_zedit(dx, "3001"); feed_zedit(dx, "1");
  feed_zedit(dx, "q"); feed_zedit(dx, "y");
  TEST_ASSERT_NULL(dx->olc);
  TEST_ASSERT_EQUAL_CHAR('G', zone_table[1].cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3001), zone_table[1].cmd[1].arg1);
  TEST_ASSERT_EQUAL_INT(1, zone_table[1].cmd[1].if_flag);
  TEST_ASSERT_EQUAL_CHAR('O', zone_table[1].cmd[3].command);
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
  RUN_TEST(test_zedit_save_keeps_p_targeting_surviving_named_container);
  RUN_TEST(test_redit_delete_updates_open_sedit_rooms_and_save_preserves_zero);
  RUN_TEST(test_zedit_save_preserves_tv_across_room_trigger);
  RUN_TEST(test_zedit_rejected_s_does_not_skip_object_delete_renumbering);
  RUN_TEST(test_zedit_header_only_save_preserves_untagged_disabled_star);
  RUN_TEST(test_delete_room_updates_diagonal_exits_when_diagonals_disabled);
  RUN_TEST(test_zedit_save_drops_orphaned_tv_for_deleted_mob_and_obj);
  RUN_TEST(test_live_zone_table_cleans_dependent_cmds_on_mob_and_obj_delete);
  RUN_TEST(test_medit_delete_cleans_ge_across_intervening_ground_objects);
  RUN_TEST(test_oedit_delete_cleans_obj_tv_across_room_trigger);
  RUN_TEST(test_zone_v_cmd_sarg_ownership_no_leak_or_uaf);
  RUN_TEST(test_medit_delete_removes_conditional_p_for_removed_mob_bag);
  RUN_TEST(test_zedit_disabled_g_stale_index_does_not_drop_shifted_container_p);
  RUN_TEST(test_oedit_delete_outer_container_removes_nested_conditional_p);
  RUN_TEST(test_zedit_save_preserves_unconditional_tv_after_boot_disabled_star);
  RUN_TEST(test_delete_zero_cap_load_removes_conditional_dependents);
  RUN_TEST(test_redit_exit_key_validates_input_and_preserves_on_blank);
  RUN_TEST(test_zedit_save_keeps_p_for_mob_carried_container);
  RUN_TEST(test_zedit_save_drops_p_after_explicit_r_removes_container);
  RUN_TEST(test_zedit_save_drops_nested_p_when_r_removes_outer_container);
  RUN_TEST(test_zedit_save_drops_p_after_zero_cap_container_load);
  RUN_TEST(test_zedit_save_keeps_p_when_r_cannot_remove_carried_or_skipped_container);
  RUN_TEST(test_zedit_save_keeps_p_after_r_when_unrelated_o_sets_objloaded);
  RUN_TEST(test_zedit_save_r_removes_oldest_floor_container_while_p_targets_newest);
  RUN_TEST(test_zedit_save_respects_positive_load_cap_for_r_and_conditional_dependents);
  RUN_TEST(test_zedit_save_preserves_last_cmd_across_targetless_tv);
  RUN_TEST(test_zedit_save_clears_last_cmd_on_ge_zone_errors);
  RUN_TEST(test_zedit_save_keeps_nested_p_chain_after_r_when_o_sets_objloaded);
  RUN_TEST(test_zedit_save_unresolved_p_leaves_conditional_r_indeterminate);
  RUN_TEST(test_zedit_save_uncertain_mob_does_not_upgrade_tmob_for_conditional_r);
  RUN_TEST(test_zedit_save_uncertain_container_keeps_dependent_p_and_r_indeterminate);
  RUN_TEST(test_zedit_save_ambiguous_parent_survives_outer_r);
  RUN_TEST(test_zedit_save_keeps_p_barrier_before_conditional_r);
  RUN_TEST(test_zedit_header_only_save_leaves_zone_commands_untouched);
  RUN_TEST(test_zedit_room_grouping_keeps_mob_gear_across_intervening_room_o);
  RUN_TEST(test_cmd_id_reconciles_nested_p_and_cross_room_obj_trigger_on_delete);
  RUN_TEST(test_delete_obj_cascade_removing_t_does_not_duplicate_following_g);
  RUN_TEST(test_redit_delete_disables_cross_room_trigger_in_open_zedit_draft);
  RUN_TEST(test_oedit_and_medit_delete_still_notify_open_zedit_draft_from_live);
  RUN_TEST(test_zedit_repointing_mob_detaches_dependent_cmd_ids_from_old_mob_cascade);
  RUN_TEST(test_zedit_room_grouping_resolves_p_from_named_container_not_intervening_g);
  RUN_TEST(test_zedit_save_by_orig_cmd_ids_preserves_unconditional_p_after_other_room_delete);
  RUN_TEST(test_zedit_delete_row_in_draft_removes_live_row_by_orig_cmd_id_no_ub);
  RUN_TEST(test_zedit_room_grouping_uses_surviving_container_after_r);
  RUN_TEST(test_zedit_save_keeps_unconditional_g_after_d_and_r);
  RUN_TEST(test_zedit_inserting_mob_above_existing_gear_detaches_old_mob_cascade);
  RUN_TEST(test_zedit_save_preserves_cross_room_order_and_if_flag_predecessor);
  RUN_TEST(test_zedit_room_grouping_cascades_r_removal_to_nested_p_contents);
  RUN_TEST(test_zedit_inserted_object_load_detaches_following_p_from_old_mob_cascade);
  RUN_TEST(test_zedit_room_grouping_ignores_zero_cap_container_load);
  RUN_TEST(test_zedit_room_grouping_ignores_cap_exhausted_container_load);
  RUN_TEST(test_zedit_unconditional_insert_skips_foreign_conditional_chain);
  RUN_TEST(test_zedit_cap_only_edit_preserves_dependent_cmd_ids_on_delete);
  RUN_TEST(test_zedit_room_grouping_nested_p_removal_keeps_surviving_container_count);
  RUN_TEST(test_zedit_room_grouping_cap_failure_preserves_load_owner_for_uncond_tv);
  RUN_TEST(test_zedit_room_grouping_counts_definite_ge_and_p_loads);
  RUN_TEST(test_zedit_room_grouping_skips_conditional_r_after_failed_predecessor);
  RUN_TEST(test_zedit_converting_e_to_t_ignores_unrelated_room_delete_at_old_wear_slot);
  RUN_TEST(test_zedit_draft_delete_detaches_reparented_dependents_safely);
  RUN_TEST(test_zedit_conditional_insert_before_foreign_chain_refuses_save_and_keeps_draft);
  RUN_TEST(test_zedit_zone65_refuses_conditional_g_before_foreign_o_but_allows_t);
  RUN_TEST(test_zedit_refuses_foreign_mob_register_conflicts_zone292_and_zone264);
  RUN_TEST(test_zedit_in_place_edit_and_delete_refuse_cross_room_conflicts);
  RUN_TEST(test_zedit_upstream_foreign_interleaving_refuses_hijacked_draft_save);
  RUN_TEST(test_zedit_insert_before_dead_orig_cmd_id_anchors_to_next_surviving_row);
  RUN_TEST(test_zedit_type_change_clears_stale_args_against_mid_edit_deletes);
  RUN_TEST(test_zedit_m_to_o_type_change_clears_stale_arg1);
  RUN_TEST(test_zedit_refuses_conflicts_across_conditional_and_fallible_barriers);
  RUN_TEST(test_genzon_empty_world_and_zone_table_nowhere_guards);
  RUN_TEST(test_zedit_row0_edit_keeps_live_if_flag_zone292);
  RUN_TEST(test_zedit_uncond_insert_refused_inside_foreign_chain_through_own_row);
  RUN_TEST(test_zedit_row0_door_state_edit_keeps_if_flag);
  RUN_TEST(test_zedit_e_wear_slot_edit_allowed_before_foreign_conditional);
  RUN_TEST(test_zedit_delete_uncond_root_through_own_conditional_refused);
  RUN_TEST(test_zedit_row0_dead_live_slot_clears_if_flag_on_save);
  RUN_TEST(test_zedit_uncond_chain_hint_only_when_conditional_would_save);
  RUN_TEST(test_zedit_conditional_edit_deep_in_foreign_chain_saves);
  return UNITY_END();
}
