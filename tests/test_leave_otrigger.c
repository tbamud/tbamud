/* Regression tests for leave_otrigger() walking room->contents when a leave
 * trigger purges, moves, or attaches triggers to other objects in the room. */
#include <ctype.h>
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
#include "handler.h"
#include "db.h"
#include "act.h"
#include "constants.h"
#include "spells.h"
#include "oasis.h"
#include "genzon.h"
#include "dg_scripts.h"
#include "dg_event.h"

extern struct room_data *world;
extern room_rnum top_of_world;
extern struct char_data *character_list;
extern struct obj_data *object_list;
extern struct index_data *mob_index;
extern struct index_data *obj_index;
extern struct obj_data *obj_proto;
extern struct config_data config_info;
extern FILE *logfile;

struct index_data **trig_index = NULL;
int top_of_trigt = 0;
struct trig_data *trigger_list = NULL;
struct char_data *mob_proto = NULL;
struct zone_data *zone_table = NULL;
int dg_owner_purged = 0;
long max_mob_id = MOB_ID_BASE;
long max_obj_id = OBJ_ID_BASE;
const char *dirs[] = { "north", "east", "south", "west", "up", "down", "\n" };
int rev_dir[] = { 2, 3, 0, 1, 5, 4 };
const char *cmd_door[] = { "open", "close", "unlock", "lock", "pick", "\n" };
const char *trig_types[] = { "\n" };
const char *otrig_types[] = { "\n" };
const char *wtrig_types[] = { "\n" };
struct time_info_data time_info;

static struct room_data test_rooms[2];
static struct char_data test_actor;
static int lookup_inited = 0;

static char recorded_cmds[16][MAX_INPUT_LENGTH];
static int recorded_cmd_count = 0;

/* Script-action targets configured per test */
static struct obj_data *action_purge_target = NULL;
static struct obj_data *action_move_target = NULL;
static struct obj_data *action_pickup_target = NULL;
static struct obj_data *action_attach_target = NULL;
static int action_attach_rnum = NOTHING;

static struct trig_data *attach_trig_to_obj(struct obj_data *obj, int rnum);

static void unlink_obj_from_room(struct obj_data *obj)
{
  struct obj_data **pp;

  if (IN_ROOM(obj) == NOWHERE)
    return;

  for (pp = &world[IN_ROOM(obj)].contents; *pp; pp = &(*pp)->next_content) {
    if (*pp == obj) {
      *pp = obj->next_content;
      break;
    }
  }
  obj->next_content = NULL;
  IN_ROOM(obj) = NOWHERE;
}

static void place_obj_in_room(struct obj_data *obj, room_rnum rnum)
{
  unlink_obj_from_room(obj);
  obj->next_content = world[rnum].contents;
  world[rnum].contents = obj;
  IN_ROOM(obj) = rnum;
}

static struct obj_data *alloc_room_obj(room_rnum rnum, const char *name)
{
  struct obj_data *obj = calloc(1, sizeof(*obj));

  TEST_ASSERT_NOT_NULL(obj);
  obj->item_number = NOTHING;
  obj->in_room = NOWHERE;
  obj->worn_on = NOWHERE;
  obj->name = (char *)name;
  obj->short_description = (char *)name;
  obj->next = object_list;
  object_list = obj;
  place_obj_in_room(obj, rnum);
  return obj;
}

static void destroy_room_obj(struct obj_data *obj)
{
  struct obj_data **pp;

  if (!obj)
    return;

  unlink_obj_from_room(obj);
  if (SCRIPT(obj))
    extract_script(obj, OBJ_TRIGGER);
  if (obj->script_id)
    remove_from_lookup_table(obj->script_id);

  for (pp = &object_list; *pp; pp = &(*pp)->next) {
    if (*pp == obj) {
      *pp = obj->next;
      break;
    }
  }
  free(obj);
}

/* Lightweight helpers normally supplied by interpreter.c / dg_variables.c */
void skip_spaces(char **string)
{
  for (; **string && **string != '\t' && isspace((unsigned char)**string); (*string)++)
    ;
}

char *any_one_arg(char *argument, char *first_arg)
{
  skip_spaces(&argument);
  while (*argument && !isspace((unsigned char)*argument)) {
    *(first_arg++) = LOWER(*argument);
    argument++;
  }
  *first_arg = '\0';
  return argument;
}

char *one_argument(char *argument, char *first_arg)
{
  return any_one_arg(argument, first_arg);
}

char *two_arguments(char *argument, char *first_arg, char *second_arg)
{
  return one_argument(one_argument(argument, first_arg), second_arg);
}

void half_chop(char *string, char *arg1, char *arg2)
{
  char *temp = any_one_arg(string, arg1);

  skip_spaces(&temp);
  if (arg2 != temp)
    memmove(arg2, temp, strlen(temp) + 1);
}

void add_var(struct trig_var_data **var_list, const char *name, const char *value, long id)
{
  struct trig_var_data *vd;

  for (vd = *var_list; vd; vd = vd->next) {
    if (!str_cmp(vd->name, name) && (vd->context == id || vd->context == 0)) {
      free(vd->value);
      vd->value = strdup(value ? value : "");
      return;
    }
  }

  CREATE(vd, struct trig_var_data, 1);
  vd->name = strdup(name);
  vd->value = strdup(value ? value : "");
  vd->context = id;
  vd->next = *var_list;
  *var_list = vd;
}

void var_subst(void *go, struct script_data *sc, trig_data *trig,
               int type, char *line, char *buf)
{
  (void)go; (void)sc; (void)trig; (void)type;
  snprintf(buf, MAX_INPUT_LENGTH, "%s", line);
}

int script_command_interpreter(struct char_data *ch, char *argument)
{
  (void)ch; (void)argument;
  return 0;
}

void command_interpreter(struct char_data *ch, char *argument)
{
  (void)ch; (void)argument;
}

void obj_command_interpreter(struct obj_data *obj, char *argument)
{
  if (recorded_cmd_count < 16) {
    snprintf(recorded_cmds[recorded_cmd_count], MAX_INPUT_LENGTH, "%s", argument);
    recorded_cmd_count++;
  }

  if (!strcmp(argument, "purge_next") && action_purge_target) {
    struct obj_data *victim = action_purge_target;
    action_purge_target = NULL;
    destroy_room_obj(victim);
  } else if (!strcmp(argument, "purge_self") && obj) {
    dg_owner_purged = 1;
    destroy_room_obj(obj);
  } else if (!strcmp(argument, "move_and_pickup")) {
    if (action_move_target) {
      place_obj_in_room(action_move_target, 1);
      action_move_target = NULL;
    }
    if (action_pickup_target) {
      unlink_obj_from_room(action_pickup_target);
      action_pickup_target = NULL;
    }
  } else if (!strcmp(argument, "attach_other") &&
             action_attach_target && action_attach_rnum != NOTHING) {
    attach_trig_to_obj(action_attach_target, action_attach_rnum);
    action_attach_target = NULL;
  }
}

void wld_command_interpreter(struct room_data *room, char *argument)
{
  (void)room; (void)argument;
}

void do_dg_cast(void *go, struct script_data *sc, trig_data *trig, int type, char *cmd)
{ (void)go; (void)sc; (void)trig; (void)type; (void)cmd; }

void do_dg_affect(void *go, struct script_data *sc, trig_data *trig, int type, char *cmd)
{ (void)go; (void)sc; (void)trig; (void)type; (void)cmd; }

struct event *event_create(EVENTFUNC(*func), void *event_obj, long when)
{
  (void)func; (void)event_obj; (void)when;
  return NULL;
}

void event_cancel(struct event *event) { (void)event; }
long event_time(struct event *event) { (void)event; return 0; }
int valid_dg_target(struct char_data *ch, int bitvector) { (void)ch; (void)bitvector; return TRUE; }
int can_see_char(struct char_data *ch, struct char_data *vict) { (void)ch; (void)vict; return TRUE; }
int isname(const char *str, const char *namelist) { return str && namelist && !str_cmp(str, namelist); }
int is_number(const char *str) { (void)str; return 0; }
int get_number(char **name) { (void)name; return 1; }
room_rnum obj_room(struct obj_data *obj) { return obj ? obj->in_room : NOWHERE; }
int is_empty(zone_rnum zone_nr) { (void)zone_nr; return 0; }
struct obj_data **protect_obj_walk(struct obj_data **next) { (void)next; return NULL; }
int can_edit_zone(struct char_data *ch, zone_rnum rnum) { (void)ch; (void)rnum; return TRUE; }
zone_rnum real_zone_by_thing(room_vnum vznum) { (void)vznum; return NOWHERE; }
room_rnum find_target_room(struct char_data *ch, char *rawroomstr) { (void)ch; (void)rawroomstr; return NOWHERE; }
const char *skill_name(int num) { (void)num; return "test"; }
struct char_data *get_char_room_vis(struct char_data *ch, char *name, int *number)
{ (void)ch; (void)name; (void)number; return NULL; }
struct char_data *get_char_vis(struct char_data *ch, char *name, int *number, int where)
{ (void)ch; (void)name; (void)number; (void)where; return NULL; }
struct obj_data *get_obj_vis(struct char_data *ch, char *name, int *num)
{ (void)ch; (void)name; (void)num; return NULL; }
struct obj_data *get_obj_in_list_vis(struct char_data *ch, char *name, int *number,
                                     struct obj_data *list)
{ (void)ch; (void)name; (void)number; (void)list; return NULL; }
struct obj_data *get_obj_in_equip_vis(struct char_data *ch, char *arg, int *number,
                                      struct obj_data *equipment[])
{ (void)ch; (void)arg; (void)number; (void)equipment; return NULL; }

room_rnum real_room(room_vnum vnum)
{
  room_rnum r;
  for (r = 0; r <= top_of_world; r++)
    if (world[r].number == vnum)
      return r;
  return NOWHERE;
}

/* Trigger prototype helpers */
static struct cmdlist_element *build_cmdlist(const char *const *lines, int count)
{
  struct cmdlist_element *head = NULL, *tail = NULL;
  int i;

  for (i = 0; i < count; i++) {
    struct cmdlist_element *el = calloc(1, sizeof(*el));
    el->cmd = strdup(lines[i]);
    if (!head)
      head = tail = el;
    else {
      tail->next = el;
      tail = el;
    }
  }
  return head;
}

static void free_cmdlist(struct cmdlist_element *cl)
{
  while (cl) {
    struct cmdlist_element *next = cl->next;
    free(cl->cmd);
    free(cl);
    cl = next;
  }
}

static int register_trig_proto(trig_vnum vnum, const char *name,
                               const char *const *lines, int line_count)
{
  int rnum = top_of_trigt;
  struct index_data *idx = calloc(1, sizeof(*idx));
  struct trig_data *proto = calloc(1, sizeof(*proto));

  trig_index = realloc(trig_index, (size_t)(top_of_trigt + 1) * sizeof(*trig_index));
  idx->vnum = vnum;
  idx->number = 0;
  idx->proto = proto;

  proto->nr = rnum;
  proto->attach_type = OBJ_TRIGGER;
  proto->name = strdup(name);
  proto->trigger_type = OTRIG_LEAVE;
  proto->narg = 100;
  proto->cmdlist = build_cmdlist(lines, line_count);

  trig_index[rnum] = idx;
  top_of_trigt++;
  return rnum;
}

static struct trig_data *instantiate_trig(int rnum)
{
  struct trig_data *proto = trig_index[rnum]->proto;
  struct trig_data *t = calloc(1, sizeof(*t));

  t->nr = proto->nr;
  t->attach_type = proto->attach_type;
  t->name = strdup(proto->name);
  t->trigger_type = proto->trigger_type;
  t->cmdlist = proto->cmdlist;
  t->narg = proto->narg;
  trig_index[rnum]->number++;
  return t;
}

struct trig_data *read_trigger(int nr)
{
  if (nr < 0 || nr >= top_of_trigt || !trig_index[nr])
    return NULL;
  return instantiate_trig(nr);
}

static struct trig_data *attach_trig_to_obj(struct obj_data *obj, int rnum)
{
  struct trig_data *t = instantiate_trig(rnum);
  if (!SCRIPT(obj))
    CREATE(SCRIPT(obj), struct script_data, 1);
  add_trigger(SCRIPT(obj), t, -1);
  return t;
}

static void reset_trig_index(void)
{
  int i;
  for (i = 0; i < top_of_trigt; i++) {
    free_cmdlist(trig_index[i]->proto->cmdlist);
    free_trigger(trig_index[i]->proto);
    free(trig_index[i]);
  }
  free(trig_index);
  trig_index = NULL;
  top_of_trigt = 0;
}

void setUp(void)
{
  logfile = stderr;
  if (!lookup_inited) {
    init_lookup_table();
    lookup_inited = 1;
  }

  recorded_cmd_count = 0;
  dg_owner_purged = 0;
  action_purge_target = NULL;
  action_move_target = NULL;
  action_pickup_target = NULL;
  action_attach_target = NULL;
  action_attach_rnum = NOTHING;
  trigger_list = NULL;
  object_list = NULL;

  memset(&config_info, 0, sizeof(config_info));
  memset(test_rooms, 0, sizeof(test_rooms));
  test_rooms[0].number = 3001;
  test_rooms[0].name = "Start Room";
  test_rooms[1].number = 3002;
  test_rooms[1].name = "Other Room";
  world = test_rooms;
  top_of_world = 1;

  memset(&test_actor, 0, sizeof(test_actor));
  test_actor.in_room = 0;
  test_actor.player.name = "actor";
  test_actor.player.short_descr = "an actor";
  character_list = &test_actor;
  (void)char_script_id(&test_actor);
}

void tearDown(void)
{
  while (object_list)
    destroy_room_obj(object_list);

  TEST_ASSERT_NULL(trigger_list);
  if (test_actor.script_id)
    remove_from_lookup_table(test_actor.script_id);

  reset_trig_index();
  character_list = NULL;
  world = NULL;
  logfile = NULL;
}

/* If the first room object's leave trigger purges and frees the next object in
 * room->contents, leave_otrigger() must skip the purged object without reading
 * freed memory and still run the surviving third object. */
static void test_leave_otrigger_skips_purged_successor_and_runs_survivor(void)
{
  static const char *const lines1[] = { "purge_next" };
  static const char *const lines2[] = { "say purged_should_not_run" };
  static const char *const lines3[] = { "say survivor_ran" };
  int r1 = register_trig_proto(100, "Leave1", lines1, 1);
  int r2 = register_trig_proto(101, "Leave2", lines2, 1);
  int r3 = register_trig_proto(102, "Leave3", lines3, 1);
  struct obj_data *obj3 = alloc_room_obj(0, "obj3");
  struct obj_data *obj2 = alloc_room_obj(0, "obj2");
  struct obj_data *obj1 = alloc_room_obj(0, "obj1");

  /* room->contents order is obj1 -> obj2 -> obj3 */
  attach_trig_to_obj(obj1, r1);
  attach_trig_to_obj(obj2, r2);
  attach_trig_to_obj(obj3, r3);
  action_purge_target = obj2;

  TEST_ASSERT_EQUAL_INT(1, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("purge_next", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say survivor_ran", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_INT(0, trig_index[r2]->number);
}

/* Objects moved to another room or removed from the room (IN_ROOM == NOWHERE)
 * by an earlier leave trigger must not fire for the original room. */
static void test_leave_otrigger_skips_moved_and_picked_up_objects(void)
{
  static const char *const lines1[] = { "move_and_pickup" };
  static const char *const lines2[] = { "say moved_should_not_run" };
  static const char *const lines3[] = { "say picked_up_should_not_run" };
  int r1 = register_trig_proto(200, "Mover", lines1, 1);
  int r2 = register_trig_proto(201, "MovedObj", lines2, 1);
  int r3 = register_trig_proto(202, "PickedUpObj", lines3, 1);
  struct obj_data *obj3 = alloc_room_obj(0, "obj3");
  struct obj_data *obj2 = alloc_room_obj(0, "obj2");
  struct obj_data *obj1 = alloc_room_obj(0, "obj1");

  attach_trig_to_obj(obj1, r1);
  attach_trig_to_obj(obj2, r2);
  attach_trig_to_obj(obj3, r3);
  action_move_target = obj2;
  action_pickup_target = obj3;

  TEST_ASSERT_EQUAL_INT(1, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("move_and_pickup", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_INT(1, IN_ROOM(obj2));
  TEST_ASSERT_EQUAL_INT(NOWHERE, IN_ROOM(obj3));
}

/* A blocking return (0) from an earlier trigger is preserved even when it
 * purges the next object and a later object returns 1. */
static void test_leave_otrigger_preserves_blocking_return_across_purge(void)
{
  static const char *const lines1[] = { "purge_next", "return 0" };
  static const char *const lines2[] = { "say purged_should_not_run" };
  static const char *const lines3[] = { "say third_ran", "return 1" };
  int r1 = register_trig_proto(300, "BlockAndPurge", lines1, 2);
  int r2 = register_trig_proto(301, "Purged", lines2, 1);
  int r3 = register_trig_proto(302, "Third", lines3, 2);
  struct obj_data *obj3 = alloc_room_obj(0, "obj3");
  struct obj_data *obj2 = alloc_room_obj(0, "obj2");
  struct obj_data *obj1 = alloc_room_obj(0, "obj1");

  attach_trig_to_obj(obj1, r1);
  attach_trig_to_obj(obj2, r2);
  attach_trig_to_obj(obj3, r3);
  action_purge_target = obj2;

  TEST_ASSERT_EQUAL_INT(0, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("purge_next", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say third_ran", recorded_cmds[1]);
}

/* An object that purges itself breaks out of its trigger loop and still allows
 * the snapshot walk to run the next room object. */
static void test_leave_otrigger_handles_self_purge_and_continues(void)
{
  static const char *const lines1[] = { "purge_self", "say never_after_self_purge" };
  static const char *const lines2[] = { "say second_ran", "return 0" };
  int r1 = register_trig_proto(400, "SelfPurge", lines1, 2);
  int r2 = register_trig_proto(401, "Second", lines2, 2);
  struct obj_data *obj2 = alloc_room_obj(0, "obj2");
  struct obj_data *obj1 = alloc_room_obj(0, "obj1");

  attach_trig_to_obj(obj1, r1);
  attach_trig_to_obj(obj2, r2);

  TEST_ASSERT_EQUAL_INT(0, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("purge_self", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say second_ran", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_INT(0, trig_index[r1]->number);
}

/* Rooms with no OTRIG_LEAVE objects take the fast path without assigning
 * script IDs to mundane floor items. */
static void test_leave_otrigger_no_triggers_assigns_no_script_ids(void)
{
  struct obj_data *plain = alloc_room_obj(0, "plain rock");

  TEST_ASSERT_EQUAL_INT(0, plain->script_id);
  TEST_ASSERT_EQUAL_INT(1, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(0, plain->script_id);
}

/* An object already in room->contents that receives an OTRIG_LEAVE trigger
 * from an earlier leave script still gets a chance to run in the same pass. */
static void test_leave_otrigger_runs_newly_attached_trigger_on_existing_room_object(void)
{
  static const char *const lines1[] = { "attach_other" };
  static const char *const lines2[] = { "say attached_ran", "return 0" };
  int r1 = register_trig_proto(500, "Attacher", lines1, 1);
  int r2 = register_trig_proto(501, "Attached", lines2, 2);
  struct obj_data *obj2 = alloc_room_obj(0, "obj2");
  struct obj_data *obj1 = alloc_room_obj(0, "obj1");

  attach_trig_to_obj(obj1, r1);
  action_attach_target = obj2;
  action_attach_rnum = r2;

  TEST_ASSERT_EQUAL_INT(0, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("attach_other", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say attached_ran", recorded_cmds[1]);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_leave_otrigger_skips_purged_successor_and_runs_survivor);
  RUN_TEST(test_leave_otrigger_skips_moved_and_picked_up_objects);
  RUN_TEST(test_leave_otrigger_preserves_blocking_return_across_purge);
  RUN_TEST(test_leave_otrigger_handles_self_purge_and_continues);
  RUN_TEST(test_leave_otrigger_no_triggers_assigns_no_script_ids);
  RUN_TEST(test_leave_otrigger_runs_newly_attached_trigger_on_existing_room_object);
  return UNITY_END();
}
