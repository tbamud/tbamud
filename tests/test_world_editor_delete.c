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
int save_shops(zone_rnum zone_num) { (void)zone_num; return TRUE; }
int save_quests(zone_rnum zone_num) { (void)zone_num; return TRUE; }
int save_config(zone_rnum nowhere) { (void)nowhere; return TRUE; }
void free_shop(struct shop_data *shop)
{
  if (!shop)
    return;
  free(shop->producing);
  free(shop->in_room);
  free(shop->type);
  free(shop);
}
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

  /* Two zones: zone 0 (vnums 0-99) and zone 30 (vnums 3000-3099) */
  top_of_zone_table = 1;
  CREATE(zone_table, struct zone_data, 2);
  zone_table[0].number = 0;
  zone_table[0].bot = 0;
  zone_table[0].top = 99;
  CREATE(zone_table[0].cmd, struct reset_com, 1);
  zone_table[0].cmd[0].command = 'S';

  zone_table[1].number = 30;
  zone_table[1].bot = 3000;
  zone_table[1].top = 3099;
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
    for (i = 0; i <= (int)top_of_zone_table; i++)
      free(zone_table[i].cmd);
    free(zone_table);
    zone_table = NULL;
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
  CREATE(OLC_SHOP(d)->producing, obj_vnum, nprod + 1);
  for (i = 0; i < nprod; i++)
    S_PRODUCT(OLC_SHOP(d), i) = products[i];
  S_PRODUCT(OLC_SHOP(d), nprod) = NOTHING;
  OLC_MODE(d) = SEDIT_MAIN_MENU;
  STATE(d) = CON_SEDIT;
}

static void open_zedit(struct descriptor_data *d, room_vnum vnum,
                       const struct reset_com *cmds, int ncmds)
{
  int i;
  CREATE(d->olc, struct oasis_olc_data, 1);
  OLC_ZNUM(d) = real_zone_by_thing(vnum);
  OLC_NUM(d) = vnum;
  CREATE(OLC_ZONE(d), struct zone_data, 1);
  CREATE(OLC_ZONE(d)->cmd, struct reset_com, ncmds + 1);
  for (i = 0; i < ncmds; i++)
    OLC_ZONE(d)->cmd[i] = cmds[i];
  OLC_ZONE(d)->cmd[ncmds].command = 'S';
  OLC_MODE(d) = ZEDIT_MAIN_MENU;
  STATE(d) = CON_ZEDIT;
}

/* 10. Deleting a room updates other open redit exits and zedit commands */
static void test_redit_delete_updates_other_open_redit_and_zedit(void)
{
  struct descriptor_data *del = make_builder("Deleter");
  struct descriptor_data *dr = make_builder("OtherRedit");
  struct descriptor_data *dz1 = make_builder("OtherZedit");
  struct descriptor_data *dz2 = make_builder("MidEditZedit");
  room_rnum r3000 = real_room(3000);
  room_rnum r3002 = real_room(3002);
  struct reset_com cmds1[6];
  struct reset_com cmds2[1];

  /* Other redit: NORTH -> deleted (3000), EAST -> top_of_world (3002), SOUTH -> NOWHERE. */
  open_redit(dr, 3050);
  CREATE(OLC_ROOM(dr)->dir_option[NORTH], struct room_direction_data, 1);
  OLC_ROOM(dr)->dir_option[NORTH]->to_room = r3000;
  CREATE(OLC_ROOM(dr)->dir_option[EAST], struct room_direction_data, 1);
  OLC_ROOM(dr)->dir_option[EAST]->to_room = r3002;
  CREATE(OLC_ROOM(dr)->dir_option[SOUTH], struct room_direction_data, 1);
  OLC_ROOM(dr)->dir_option[SOUTH]->to_room = NOWHERE;

  memset(cmds1, 0, sizeof(cmds1));
  cmds1[0].command = 'M'; cmds1[0].arg3 = r3000;
  cmds1[1].command = 'O'; cmds1[1].arg3 = r3002;
  cmds1[2].command = 'D'; cmds1[2].arg1 = r3002; cmds1[2].arg2 = SOUTH;
  cmds1[3].command = 'R'; cmds1[3].arg1 = r3000;
  cmds1[4].command = 'T'; cmds1[4].arg3 = r3002;
  cmds1[5].command = 'V'; cmds1[5].arg3 = r3000;
  open_zedit(dz1, 3001, cmds1, 6);

  memset(cmds2, 0, sizeof(cmds2));
  cmds2[0].command = 'D'; cmds2[0].arg1 = r3000;
  open_zedit(dz2, 3000, cmds2, 1);
  OLC_MODE(dz2) = ZEDIT_ARG2;
  OLC_VAL(dz2) = 0;

  /* Delete room 3000 (rnum 1); room 3002 shifts from 3 to 2. */
  open_redit(del, 3000);
  feed_redit(del, "x");
  feed_redit(del, "y");
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, real_room(3000));
  TEST_ASSERT_EQUAL_UINT16(2, real_room(3002));

  /* Other redit's exits are updated and redrawing the menu is ASan-clean. */
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, OLC_ROOM(dr)->dir_option[NORTH]->to_room);
  TEST_ASSERT_EQUAL_UINT16(real_room(3002), OLC_ROOM(dr)->dir_option[EAST]->to_room);
  TEST_ASSERT_EQUAL_UINT16(NOWHERE, OLC_ROOM(dr)->dir_option[SOUTH]->to_room);
  clear_output();
  feed_redit(dr, "z");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "3002"));

  /* Open zedit commands referencing deleted room are disabled, higher ones shift. */
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz1)->cmd[0].command);
  TEST_ASSERT_EQUAL_CHAR('O', OLC_ZONE(dz1)->cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz1)->cmd[1].arg3);
  TEST_ASSERT_EQUAL_CHAR('D', OLC_ZONE(dz1)->cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz1)->cmd[2].arg1);
  TEST_ASSERT_EQUAL_INT(SOUTH, OLC_ZONE(dz1)->cmd[2].arg2);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz1)->cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('T', OLC_ZONE(dz1)->cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)real_room(3002), OLC_ZONE(dz1)->cmd[4].arg3);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz1)->cmd[5].command);

  /* Mid-edit zedit session on the cancelled command returns to main menu. */
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz2)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT(ZEDIT_MAIN_MENU, OLC_MODE(dz2));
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
  TEST_ASSERT_EQUAL_CHAR('G', OLC_ZONE(dz1)->cmd[1].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), OLC_ZONE(dz1)->cmd[1].arg1);
  TEST_ASSERT_EQUAL_CHAR('E', OLC_ZONE(dz1)->cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), OLC_ZONE(dz1)->cmd[2].arg1);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz1)->cmd[3].command);
  TEST_ASSERT_EQUAL_CHAR('P', OLC_ZONE(dz1)->cmd[4].command);
  TEST_ASSERT_EQUAL_INT((int)real_object(3002), OLC_ZONE(dz1)->cmd[4].arg1);
  TEST_ASSERT_EQUAL_INT((int)real_object(3000), OLC_ZONE(dz1)->cmd[4].arg3);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz1)->cmd[5].command);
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
  struct descriptor_data *dm2 = make_builder("CopiedMobEditor");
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
  /* dm2 opened an unsaved mobile and copied the mobile about to be deleted (3001). */
  open_medit(dm2, 3099);
  feed_medit(dm2, "w");
  feed_medit(dm2, "3001");
  TEST_ASSERT_EQUAL_UINT16(m1, GET_MOB_RNUM(OLC_MOB(dm2)));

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
  feed_medit(del, "x");
  feed_medit(del, "y");
  TEST_ASSERT_EQUAL_UINT16(NOBODY, real_mobile(3001));
  TEST_ASSERT_EQUAL_UINT16(1, real_mobile(3002));

  /* Other open medit sessions have updated rnums and quit cleanly under ASan. */
  TEST_ASSERT_EQUAL_UINT16(real_mobile(3002), GET_MOB_RNUM(OLC_MOB(dm1)));
  TEST_ASSERT_EQUAL_UINT16(NOBODY, GET_MOB_RNUM(OLC_MOB(dm2)));
  OLC_VAL(dm1) = 1;
  feed_medit(dm1, "q");
  feed_medit(dm1, "n");
  TEST_ASSERT_NULL(dm1->olc);
  feed_medit(dm2, "q");
  feed_medit(dm2, "n");
  TEST_ASSERT_NULL(dm2->olc);

  /* Open sedit keepers updated; NOBODY stays NOBODY. */
  TEST_ASSERT_EQUAL_UINT16(NOBODY, S_KEEPER(OLC_SHOP(ds1)));
  TEST_ASSERT_EQUAL_UINT16(real_mobile(3002), S_KEEPER(OLC_SHOP(ds2)));
  TEST_ASSERT_EQUAL_UINT16(NOBODY, S_KEEPER(OLC_SHOP(ds3)));

  /* Open zedit 'M' commands updated and mid-edit session pulled to main menu. */
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz1)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3000), OLC_ZONE(dz1)->cmd[0].arg1);
  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz1)->cmd[1].command);
  TEST_ASSERT_EQUAL_CHAR('M', OLC_ZONE(dz1)->cmd[2].command);
  TEST_ASSERT_EQUAL_INT((int)real_mobile(3002), OLC_ZONE(dz1)->cmd[2].arg1);

  TEST_ASSERT_EQUAL_CHAR('*', OLC_ZONE(dz2)->cmd[0].command);
  TEST_ASSERT_EQUAL_INT(ZEDIT_MAIN_MENU, OLC_MODE(dz2));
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
  return UNITY_END();
}
