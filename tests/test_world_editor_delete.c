/* Regression coverage for world editor (redit, oedit, medit) delete targeting,
 * OLC_EXISTED preservation across W) Copy and concurrent dig, empty-table
 * production lookups in db.c when deleting the last mobile/object prototype,
 * PRF_CLS refusal message visibility, and OLC_SCRIPT cleanup on delete. */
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

/* Globals defined in comm.c / boards.c / fight.c / spell_parser.c */
FILE *logfile = NULL;
struct descriptor_data *descriptor_list = NULL;
struct board_info_type board_info[NUM_OF_BOARDS];
struct attack_hit_type attack_hit_text[] = {
  { "hit", "hits" },
  { "sting", "stings" }
};
struct spell_info_type spell_info[TOP_SPELL_DEFINE + 1];

/* Output capture for write_to_output() */
static char out_buf[16384];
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

/* Assert msg appears AFTER clear_screen()'s ESC[H ESC[J and BEFORE prompt. */
static void assert_visible_after_cls(const char *msg)
{
  const char *cls = strstr(out_buf, "\x1b[H\x1b[J");
  const char *found;
  const char *prompt;

  TEST_ASSERT_NOT_NULL_MESSAGE(cls, out_buf);
  found = strstr(cls + 6, msg);
  TEST_ASSERT_NOT_NULL_MESSAGE(found, out_buf);
  prompt = strstr(found, "Enter choice : ");
  TEST_ASSERT_NOT_NULL_MESSAGE(prompt, out_buf);
}

/* Minimal stubs for linked OLC / db modules */
size_t send_to_char(struct char_data *ch, const char *messg, ...)
{ (void)ch; (void)messg; return 0; }
char *act(const char *str, int hide_invisible, struct char_data *ch,
          struct obj_data *obj, void *vict_obj, int type)
{ (void)str; (void)hide_invisible; (void)ch;
  (void)obj; (void)vict_obj; (void)type; return NULL; }
void send_editor_help(struct descriptor_data *d) { (void)d; }
void smash_tilde(char *str) { (void)str; }
void parse_at(char *str) { (void)str; }
void string_write(struct descriptor_data *d, char **writeto, size_t len, long mailto, void *data)
{ (void)d; (void)writeto; (void)len; (void)mailto; (void)data; }
void dg_script_menu(struct descriptor_data *d) { (void)d; }
int dg_script_edit_parse(struct descriptor_data *d, char *arg) { (void)d; (void)arg; return 0; }
void assign_triggers(void *i, int type) { (void)i; (void)type; }
void script_save_to_disk(FILE *fp, void *item, int type) { (void)fp; (void)item; (void)type; }
trig_rnum real_trigger(trig_vnum vnum) { (void)vnum; return NOTHING; }
int save_triggers(zone_rnum zone_num) { (void)zone_num; return TRUE; }
int save_shops(zone_rnum zone_num) { (void)zone_num; return TRUE; }
int save_quests(zone_rnum zone_num) { (void)zone_num; return TRUE; }
int save_config(zone_rnum nowhere) { (void)nowhere; return TRUE; }
void free_shop(struct shop_data *shop) { free(shop); }
void free_quest(struct aq_data *quest) { free(quest); }
void free_action(struct social_messg *mess) { free(mess); }
void free_olc_ibt(struct ibt_data *ibt) { free(ibt); }
void free_message_list(struct message_list *mlist) { free(mlist); }
void page_string(struct descriptor_data *d, char *str, int keep_internal)
{ (void)d; (void)str; (void)keep_internal; }
void parse_tab(char *str) { (void)str; }
void affect_remove(struct char_data *ch, struct affected_type *af) { (void)ch; (void)af; }
void extract_char(struct char_data *ch) { (void)ch; }
void char_from_room(struct char_data *ch) { (void)ch; }
void char_to_room(struct char_data *ch, room_rnum room) { (void)ch; (void)room; }
void obj_from_room(struct obj_data *object) { (void)object; }
void obj_to_room(struct obj_data *object, room_rnum room) { (void)object; (void)room; }
void obj_from_obj(struct obj_data *obj) { (void)obj; }
void obj_to_obj(struct obj_data *obj, struct obj_data *obj_to) { (void)obj; (void)obj_to; }
void obj_to_char(struct obj_data *object, struct char_data *ch) { (void)object; (void)ch; }
void extract_obj(struct obj_data *obj) { (void)obj; }
void event_cancel(struct event *event) { (void)event; }
int is_name(const char *str, const char *namelist) { (void)str; (void)namelist; return FALSE; }
bool can_see_char(struct char_data *ch, struct char_data *vict) { (void)ch; (void)vict; return TRUE; }

/* Minimal interpreter.c argument helpers (avoids dragging cmd_info under ASan) */
void skip_spaces(char **string)
{
  while (**string && isspace((unsigned char)**string))
    (*string)++;
}

int is_number(const char *str)
{
  if (!str || !*str)
    return 0;
  if (*str == '-')
    str++;
  if (!*str)
    return 0;
  while (*str) {
    if (!isdigit((unsigned char)*str))
      return 0;
    str++;
  }
  return 1;
}

char *one_argument(char *argument, char *first_arg)
{
  skip_spaces(&argument);
  while (*argument && !isspace((unsigned char)*argument))
    *first_arg++ = (char)tolower((unsigned char)*argument++);
  *first_arg = '\0';
  skip_spaces(&argument);
  return argument;
}

char *two_arguments(char *argument, char *first_arg, char *second_arg)
{
  return one_argument(one_argument(argument, first_arg), second_arg);
}

int search_block(char *arg, const char **list, int exact)
{
  int i;
  size_t l;
  if (!arg || !*arg)
    return -1;
  l = strlen(arg);
  for (i = 0; *list[i] != '\n'; i++) {
    if (exact ? !str_cmp(arg, list[i]) : !strn_cmp(arg, list[i], l))
      return i;
  }
  return -1;
}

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
  IN_ROOM(ch) = real_room(3000);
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
    /* Free any detached OLC_SCRIPT before cleanup_olc() */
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
  char arg[32];
  snprintf(arg, sizeof(arg), "%d", vnum);
  do_oasis_redit(d->character, arg, 0, 0);
  TEST_ASSERT_EQUAL_INT(CON_REDIT, STATE(d));
  TEST_ASSERT_NOT_NULL(d->olc);
}

static void open_oedit(struct descriptor_data *d, obj_vnum vnum)
{
  char arg[32];
  snprintf(arg, sizeof(arg), "%d", vnum);
  do_oasis_oedit(d->character, arg, 0, 0);
  TEST_ASSERT_EQUAL_INT(CON_OEDIT, STATE(d));
  TEST_ASSERT_NOT_NULL(d->olc);
}

static void open_medit(struct descriptor_data *d, mob_vnum vnum)
{
  char arg[32];
  snprintf(arg, sizeof(arg), "%d", vnum);
  do_oasis_medit(d->character, arg, 0, 0);
  TEST_ASSERT_EQUAL_INT(CON_MEDIT, STATE(d));
  TEST_ASSERT_NOT_NULL(d->olc);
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

  if (obj_proto && top_of_objt != NOTHING) {
    for (i = 0; i <= (int)top_of_objt; i++) {
      free_object_strings(&obj_proto[i]);
      free_proto_script(&obj_proto[i], OBJ_TRIGGER);
    }
  }
  free(obj_proto);
  obj_proto = NULL;
  free(obj_index);
  obj_index = NULL;

  if (mob_proto && top_of_mobt != NOBODY) {
    for (i = 0; i <= (int)top_of_mobt; i++) {
      free_mobile_strings(&mob_proto[i]);
      free_proto_script(&mob_proto[i], MOB_TRIGGER);
    }
  }
  free(mob_proto);
  mob_proto = NULL;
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
  TEST_ASSERT_TRUE(OLC_EXISTED(d));

  feed_redit(d, "w");
  feed_redit(d, "3002"); /* copies room 3002 (which also has a trigger) */
  TEST_ASSERT_TRUE(OLC_EXISTED(d));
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
  TEST_ASSERT_TRUE(OLC_EXISTED(d));

  feed_oedit(d, "w");
  feed_oedit(d, "3002"); /* copies object 3002 (which also has a trigger) */
  TEST_ASSERT_TRUE(OLC_EXISTED(d));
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
  TEST_ASSERT_TRUE(OLC_EXISTED(d));

  feed_medit(d, "w");
  feed_medit(d, "3002"); /* rnum == top_of_mobt, also has a trigger */
  TEST_ASSERT_TRUE(OLC_EXISTED(d));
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

/* 5. Unsaved records refuse X) Delete up front (even after W) Copy) and keep
 *    the refusal message visible after clear_screen() when PRF_CLS is on. */
static void test_unsaved_records_refuse_delete_upfront_with_cls(void)
{
  struct descriptor_data *dr = make_builder("RoomBuilder");
  struct descriptor_data *do_ = make_builder("ObjBuilder");
  struct descriptor_data *dm = make_builder("MobBuilder");

  SET_BIT_AR(PRF_FLAGS(dr->character), PRF_CLS);
  SET_BIT_AR(PRF_FLAGS(do_->character), PRF_CLS);
  SET_BIT_AR(PRF_FLAGS(dm->character), PRF_CLS);

  open_redit(dr, 3099);
  TEST_ASSERT_FALSE(OLC_EXISTED(dr));
  feed_redit(dr, "w");
  feed_redit(dr, "3001");
  TEST_ASSERT_FALSE(OLC_EXISTED(dr));
  clear_output();
  feed_redit(dr, "x");
  assert_visible_after_cls("That room has never been saved -- quit without saving instead.");
  TEST_ASSERT_NOT_NULL(dr->olc);
  TEST_ASSERT_EQUAL_INT(REDIT_MAIN_MENU, OLC_MODE(dr));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, real_room(3001));

  open_oedit(do_, 3099);
  TEST_ASSERT_FALSE(OLC_EXISTED(do_));
  feed_oedit(do_, "w");
  feed_oedit(do_, "3001");
  TEST_ASSERT_FALSE(OLC_EXISTED(do_));
  clear_output();
  feed_oedit(do_, "x");
  assert_visible_after_cls("That object has never been saved -- quit without saving instead.");
  TEST_ASSERT_NOT_NULL(do_->olc);
  TEST_ASSERT_EQUAL_INT(OEDIT_MAIN_MENU, OLC_MODE(do_));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOTHING, real_object(3001));

  open_medit(dm, 3099);
  TEST_ASSERT_FALSE(OLC_EXISTED(dm));
  feed_medit(dm, "w");
  feed_medit(dm, "3001");
  TEST_ASSERT_FALSE(OLC_EXISTED(dm));
  clear_output();
  feed_medit(dm, "x");
  assert_visible_after_cls("That mobile has never been saved -- quit without saving instead.");
  TEST_ASSERT_NOT_NULL(dm->olc);
  TEST_ASSERT_EQUAL_INT(MEDIT_MAIN_MENU, OLC_MODE(dm));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOBODY, real_mobile(3001));
}

/* 6. Two-builder race: an unsaved redit session (even after W) Copy) cannot
 *    delete a room that another builder subsequently created via dig. */
static void test_unsaved_redit_cannot_delete_room_dug_by_another_builder(void)
{
  struct descriptor_data *d_edit = make_builder("EditorA");
  struct descriptor_data *d_dig  = make_builder("DiggerB");
  char dig_arg[64];
  room_rnum origin_rnum, dug_rnum;

  SET_BIT_AR(PRF_FLAGS(d_edit->character), PRF_CLS);

  /* Builder A opens unused room 3050 and copies an existing room into it. */
  open_redit(d_edit, 3050);
  TEST_ASSERT_FALSE(OLC_EXISTED(d_edit));
  feed_redit(d_edit, "w");
  feed_redit(d_edit, "3002");
  TEST_ASSERT_FALSE(OLC_EXISTED(d_edit));

  /* Builder B stands in room 3000 and digs north to create room 3050. */
  IN_ROOM(d_dig->character) = real_room(3000);
  strlcpy(dig_arg, "north 3050 Builder B's Room", sizeof(dig_arg));
  do_dig(d_dig->character, dig_arg, 0, 0);

  origin_rnum = real_room(3000);
  dug_rnum = real_room(3050);
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, dug_rnum);
  TEST_ASSERT_NOT_NULL(W_EXIT(origin_rnum, NORTH));
  TEST_ASSERT_EQUAL_UINT16(dug_rnum, W_EXIT(origin_rnum, NORTH)->to_room);
  TEST_ASSERT_NOT_NULL(W_EXIT(dug_rnum, SOUTH));
  TEST_ASSERT_EQUAL_UINT16(origin_rnum, W_EXIT(dug_rnum, SOUTH)->to_room);

  /* Builder A presses X: refused because 3050 did not exist at open. */
  clear_output();
  feed_redit(d_edit, "x");
  assert_visible_after_cls("That room did not exist when you opened this editor; it will not be deleted.");
  TEST_ASSERT_NOT_NULL(d_edit->olc);
  TEST_ASSERT_EQUAL_INT(REDIT_MAIN_MENU, OLC_MODE(d_edit));

  /* Defense-in-depth: even confirming REDIT_DELETE refuses when !OLC_EXISTED. */
  OLC_MODE(d_edit) = REDIT_DELETE;
  clear_output();
  feed_redit(d_edit, "y");
  assert_visible_after_cls("Couldn't delete the room!");
  TEST_ASSERT_NOT_NULL(d_edit->olc);
  TEST_ASSERT_EQUAL_INT(REDIT_MAIN_MENU, OLC_MODE(d_edit));

  /* Builder B's room and both exits remain intact. */
  dug_rnum = real_room(3050);
  TEST_ASSERT_NOT_EQUAL_UINT16(NOWHERE, dug_rnum);
  TEST_ASSERT_EQUAL_STRING("Builder B's Room", world[dug_rnum].name);
  TEST_ASSERT_NOT_NULL(W_EXIT(real_room(3000), NORTH));
  TEST_ASSERT_EQUAL_UINT16(dug_rnum, W_EXIT(real_room(3000), NORTH)->to_room);
  TEST_ASSERT_NOT_NULL(W_EXIT(dug_rnum, SOUTH));
}

/* 7. Failed confirmation keeps editor open, shows refusal under PRF_CLS,
 *    and logs no SYSERR in medit. */
static void test_failed_delete_keeps_session_open_no_syserr_and_cls(void)
{
  char logbuf[4096];
  struct descriptor_data *dr = make_builder("RoomBuilder");
  struct descriptor_data *do_ = make_builder("ObjBuilder");
  struct descriptor_data *dm = make_builder("MobBuilder");

  SET_BIT_AR(PRF_FLAGS(dr->character), PRF_CLS);
  SET_BIT_AR(PRF_FLAGS(do_->character), PRF_CLS);
  SET_BIT_AR(PRF_FLAGS(dm->character), PRF_CLS);

  /* Room 0 (The Void): exists so X prompts, but delete_room(0) refuses. */
  open_redit(dr, 0);
  feed_redit(dr, "x");
  TEST_ASSERT_EQUAL_INT(REDIT_DELETE, OLC_MODE(dr));
  clear_output();
  feed_redit(dr, "y");
  assert_visible_after_cls("Couldn't delete the room!");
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
  assert_visible_after_cls("Couldn't delete the object!");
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
  assert_visible_after_cls("Couldn't delete the mobile!");
  TEST_ASSERT_NOT_NULL(dm->olc);
  TEST_ASSERT_EQUAL_INT(MEDIT_MAIN_MENU, OLC_MODE(dm));
  TEST_ASSERT_EQUAL_INT(CON_MEDIT, STATE(dm));

  read_log(logbuf, sizeof(logbuf));
  TEST_ASSERT_NULL_MESSAGE(strstr(logbuf, "SYSERR"), logbuf);
}

/* 8. Deleting the final mobile/object prototype empties the table cleanly, and
 *    production real_mobile()/real_object() handle empty tables when an open
 *    unsaved editor presses X. */
static void test_delete_last_mobile_and_object_with_open_unsaved_editor(void)
{
  struct descriptor_data *d_unsaved_mob = make_builder("UnsavedMob");
  struct descriptor_data *d_del_mob     = make_builder("DelMob");
  struct descriptor_data *d_unsaved_obj = make_builder("UnsavedObj");
  struct descriptor_data *d_del_obj     = make_builder("DelObj");

  /* Reduce both tables to a single prototype (vnum 3000 at rnum 0). */
  TEST_ASSERT_NOT_EQUAL_UINT16(NOBODY, delete_mobile(real_mobile(3002)));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOBODY, delete_mobile(real_mobile(3001)));
  TEST_ASSERT_EQUAL_UINT16(0, top_of_mobt);

  TEST_ASSERT_NOT_EQUAL_UINT16(NOTHING, delete_object(real_object(3002)));
  TEST_ASSERT_NOT_EQUAL_UINT16(NOTHING, delete_object(real_object(3001)));
  TEST_ASSERT_EQUAL_UINT16(0, top_of_objt);

  /* Open unsaved editors before the final prototypes are removed. */
  open_medit(d_unsaved_mob, 3099);
  open_oedit(d_unsaved_obj, 3099);

  /* Another builder deletes the final mobile via medit. */
  open_medit(d_del_mob, 3000);
  feed_medit(d_del_mob, "x");
  feed_medit(d_del_mob, "y");
  TEST_ASSERT_NULL(d_del_mob->olc);
  TEST_ASSERT_EQUAL_UINT16(NOBODY, top_of_mobt);
  TEST_ASSERT_NULL(mob_index);
  TEST_ASSERT_NULL(mob_proto);
  TEST_ASSERT_EQUAL_UINT16(NOBODY, real_mobile(3000));

  /* Pressing X in the open unsaved mobile editor invokes real_mobile() safely. */
  clear_output();
  feed_medit(d_unsaved_mob, "x");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "never been saved"));
  TEST_ASSERT_NOT_NULL(d_unsaved_mob->olc);
  TEST_ASSERT_EQUAL_INT(MEDIT_MAIN_MENU, OLC_MODE(d_unsaved_mob));

  /* Another builder deletes the final object via oedit. */
  open_oedit(d_del_obj, 3000);
  feed_oedit(d_del_obj, "x");
  feed_oedit(d_del_obj, "y");
  TEST_ASSERT_NULL(d_del_obj->olc);
  TEST_ASSERT_EQUAL_UINT16(NOTHING, top_of_objt);
  TEST_ASSERT_NULL(obj_index);
  TEST_ASSERT_NULL(obj_proto);
  TEST_ASSERT_EQUAL_UINT16(NOTHING, real_object(3000));

  /* Pressing X in the open unsaved object editor invokes real_object() safely. */
  clear_output();
  feed_oedit(d_unsaved_obj, "x");
  TEST_ASSERT_NOT_NULL(strstr(out_buf, "never been saved"));
  TEST_ASSERT_NOT_NULL(d_unsaved_obj->olc);
  TEST_ASSERT_EQUAL_INT(OEDIT_MAIN_MENU, OLC_MODE(d_unsaved_obj));
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_redit_delete_after_copy_targets_edited_room);
  RUN_TEST(test_oedit_delete_after_copy_targets_edited_object);
  RUN_TEST(test_oedit_delete_after_table_shift_targets_edited_object);
  RUN_TEST(test_medit_delete_after_copy_targets_edited_mobile);
  RUN_TEST(test_unsaved_records_refuse_delete_upfront_with_cls);
  RUN_TEST(test_unsaved_redit_cannot_delete_room_dug_by_another_builder);
  RUN_TEST(test_failed_delete_keeps_session_open_no_syserr_and_cls);
  RUN_TEST(test_delete_last_mobile_and_object_with_open_unsaved_editor);
  return UNITY_END();
}
