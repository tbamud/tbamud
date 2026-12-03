/* Regression tests for detaching a trigger while it is executing in
 * script_driver_default() or while dg_triggers.c is walking TRIGGERS(). */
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
#include "fight.h"
#include "quest.h"
#include "oasis.h"
#include "genzon.h"
#include "dg_scripts.h"
#include "dg_event.h"

/* Globals shared with test_stubs.c / dg_scripts.c */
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

/* Test fixtures and recorded commands */
static struct room_data test_rooms[2];
static struct char_data test_mob;
static struct char_data test_actor;
static struct char_data test_helper_mob;
static struct obj_data test_obj;
static struct char_data test_mob_protos[2];
static struct index_data test_mob_index[2];
static int lookup_inited = 0;

static char recorded_cmds[16][MAX_INPUT_LENGTH];
static int recorded_cmd_count = 0;
static int wait_events_created = 0;
static int wait_events_cancelled = 0;
static int mag_alter_objs_calls = 0;

/* Nested detach, child-load, and leave_otrigger callback hooks */
static struct char_data *nested_target = NULL;
static struct trig_data *nested_inner_trig = NULL;
static int nested_child_load_rnum = NOTHING;
static int nested_mob_load_rnum = NOTHING;
static struct obj_data *leave_purge_target = NULL;
static struct obj_data *leave_move_target = NULL;
static struct obj_data *leave_pickup_target = NULL;
static struct obj_data *leave_attach_target = NULL;
static int leave_attach_rnum = NOTHING;
static struct room_data *relocated_world = NULL;
static int relocated_room_rnum = 0;

static struct trig_data *attach_trig_to_mob(struct char_data *ch, int rnum);
static struct trig_data *attach_trig_to_obj(struct obj_data *obj, int rnum);

static void unlink_obj_from_room(struct obj_data *obj)
{
  struct obj_data **pp;

  if (IN_ROOM(obj) == NOWHERE || !world)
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

static struct obj_data *alloc_heap_obj_raw(const char *short_descr, const char *name)
{
  struct obj_data *obj = calloc(1, sizeof(*obj));

  obj->item_number = NOTHING;
  obj->in_room = NOWHERE;
  obj->worn_on = NOWHERE;
  obj->short_description = (char *)short_descr;
  obj->name = (char *)name;
  obj->next = object_list;
  object_list = obj;
  place_obj_in_room(obj, 0);
  return obj;
}

static struct obj_data *alloc_heap_obj(const char *short_descr, const char *name)
{
  struct obj_data *obj = alloc_heap_obj_raw(short_descr, name);

  (void)obj_script_id(obj);
  return obj;
}

/* Lightweight string helpers normally in interpreter.c */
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
  char *temp;

  temp = any_one_arg(string, arg1);
  skip_spaces(&temp);
  if (arg2 != temp)
    memmove(arg2, temp, strlen(temp) + 1);
}

/* Lightweight variable helpers normally in dg_variables.c */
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
  char *src = line;
  char *dst = buf;
  char *end = buf + MAX_INPUT_LENGTH - 1;

  while (*src && dst < end) {
    if (*src == '%') {
      char *close = strchr(src + 1, '%');
      if (close) {
        size_t len = (size_t)(close - (src + 1));
        char token[MAX_INPUT_LENGTH];
        char repl[MAX_INPUT_LENGTH];

        if (len >= sizeof(token))
          len = sizeof(token) - 1;
        memcpy(token, src + 1, len);
        token[len] = '\0';
        repl[0] = '\0';

        if (!str_cmp(token, "self.id")) {
          long id = 0;
          if (type == MOB_TRIGGER)
            id = char_script_id((struct char_data *)go);
          else if (type == OBJ_TRIGGER)
            id = obj_script_id((struct obj_data *)go);
          else if (type == WLD_TRIGGER)
            id = room_script_id((struct room_data *)go);
          snprintf(repl, sizeof(repl), "%ld", id);
        } else {
          struct trig_var_data *vd = NULL;
          if (trig) {
            for (vd = GET_TRIG_VARS(trig); vd; vd = vd->next)
              if (!str_cmp(vd->name, token))
                break;
          }
          if (!vd && sc) {
            for (vd = sc->global_vars; vd; vd = vd->next)
              if (!str_cmp(vd->name, token) &&
                  (vd->context == 0 || vd->context == sc->context))
                break;
          }
          if (vd && vd->value)
            snprintf(repl, sizeof(repl), "%s", vd->value);
        }

        len = strlen(repl);
        if (dst + len > end)
          len = (size_t)(end - dst);
        memcpy(dst, repl, len);
        dst += len;
        src = close + 1;
        continue;
      }
    }
    *dst++ = *src++;
  }
  *dst = '\0';
}

/* Minimal overrides for external symbols reached from dg_scripts.c / dg_triggers.c */
int script_command_interpreter(struct char_data *ch, char *argument)
{
  (void)ch;
  (void)argument;
  return 0;
}

void command_interpreter(struct char_data *ch, char *argument)
{
  (void)ch;
  if (recorded_cmd_count < 16) {
    snprintf(recorded_cmds[recorded_cmd_count], MAX_INPUT_LENGTH, "%s", argument);
    recorded_cmd_count++;
  }
  if (!strcmp(argument, "trigger_nested_detach") && nested_target && nested_inner_trig) {
    struct char_data *helper = &test_helper_mob;
    script_driver(&helper, nested_inner_trig, MOB_TRIGGER, TRIG_NEW);
  } else if (!strcmp(argument, "move_trigger_entry") && ch) {
    entry_mtrigger(ch);
  } else if (!strcmp(argument, "move_trigger_entry_and_enter") && ch) {
    /* Mirrors do_simple_move(): entry_mtrigger() followed by enter_wtrigger(). */
    if (entry_mtrigger(ch))
      enter_wtrigger(&test_rooms[0], ch, 0);
  } else if (!strcmp(argument, "load_self_purging_mob") &&
             nested_mob_load_rnum != NOTHING) {
    if (SCRIPT(&test_helper_mob))
      extract_script(&test_helper_mob, MOB_TRIGGER);
    REMOVE_BIT_AR(MOB_FLAGS(&test_helper_mob), MOB_NOTDEADYET);
    attach_trig_to_mob(&test_helper_mob, nested_mob_load_rnum);
    load_mtrigger(&test_helper_mob);
  } else if (!strcmp(argument, "simulate_mpurge_self") && ch) {
    dg_owner_purged = 1;
    SET_BIT_AR(MOB_FLAGS(ch), MOB_NOTDEADYET);
  } else if (!strcmp(argument, "simulate_player_quit") && ch) {
    SET_BIT_AR(PLR_FLAGS(ch), PLR_NOTDEADYET);
  }
}

static void destroy_heap_obj(struct obj_data *obj)
{
  struct obj_data **pp;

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

void obj_command_interpreter(struct obj_data *obj, char *argument)
{
  if (recorded_cmd_count < 16) {
    snprintf(recorded_cmds[recorded_cmd_count], MAX_INPUT_LENGTH, "%s", argument);
    recorded_cmd_count++;
  }
  if (!strcmp(argument, "simulate_opurge_self") && obj) {
    dg_owner_purged = 1;
    destroy_heap_obj(obj);
  } else if (!strcmp(argument, "consume_owner_no_flag") && obj) {
    /* Removes and frees the object without setting dg_owner_purged, matching
     * a nested command that extracts the owner indirectly. */
    destroy_heap_obj(obj);
  } else if (!strcmp(argument, "load_self_purging_child") &&
             nested_child_load_rnum != NOTHING) {
    /* Mirrors oload triggering load_otrigger() on a new object that purges
     * itself and leaves dg_owner_purged set if the driver does not isolate
     * owner survival by UID. */
    struct obj_data *child = alloc_heap_obj("a transient child", "child");
    attach_trig_to_obj(child, nested_child_load_rnum);
    load_otrigger(child);
  } else if (!strcmp(argument, "purge_other_obj") && leave_purge_target) {
    struct obj_data *victim = leave_purge_target;
    leave_purge_target = NULL;
    destroy_heap_obj(victim);
  } else if (!strcmp(argument, "move_and_pickup_objs")) {
    if (leave_move_target) {
      place_obj_in_room(leave_move_target, 1);
      leave_move_target = NULL;
    }
    if (leave_pickup_target) {
      unlink_obj_from_room(leave_pickup_target);
      leave_pickup_target = NULL;
    }
  } else if (!strcmp(argument, "attach_other_obj") &&
             leave_attach_target && leave_attach_rnum != NOTHING) {
    attach_trig_to_obj(leave_attach_target, leave_attach_rnum);
    leave_attach_target = NULL;
  } else if (!strcmp(argument, "relocate_world") && relocated_world) {
    struct obj_data *o;
    relocated_world[relocated_room_rnum] = world[0];
    world[0].contents = NULL;
    for (o = relocated_world[relocated_room_rnum].contents; o; o = o->next_content)
      IN_ROOM(o) = relocated_room_rnum;
    world = relocated_world;
    top_of_world = relocated_room_rnum;
    relocated_world = NULL;
  }
}

void wld_command_interpreter(struct room_data *room, char *argument)
{
  (void)room;
  if (recorded_cmd_count < 16) {
    snprintf(recorded_cmds[recorded_cmd_count], MAX_INPUT_LENGTH, "%s", argument);
    recorded_cmd_count++;
  }
  if (!strcmp(argument, "load_self_purging_child") &&
      nested_child_load_rnum != NOTHING) {
    struct obj_data *child = alloc_heap_obj("a transient room child", "child");
    attach_trig_to_obj(child, nested_child_load_rnum);
    load_otrigger(child);
  }
}

void do_dg_cast(void *go, struct script_data *sc, trig_data *trig, int type, char *cmd)
{
  (void)sc; (void)trig;
  if (type == OBJ_TRIGGER && go && cmd && strstr(cmd, "consume_owner"))
    destroy_heap_obj((struct obj_data *)go);
  else if (type == MOB_TRIGGER && go && cmd && strstr(cmd, "purge_mob_owner")) {
    SET_BIT_AR(MOB_FLAGS((struct char_data *)go), MOB_NOTDEADYET);
    dg_owner_purged = 0;
  } else if (type == MOB_TRIGGER && go && cmd && strstr(cmd, "kill_player_owner")) {
    SET_BIT_AR(PLR_FLAGS((struct char_data *)go), PLR_NOTDEADYET);
  }
}

void do_dg_affect(void *go, struct script_data *sc, trig_data *trig, int type, char *cmd)
{
  (void)go; (void)sc; (void)trig; (void)type; (void)cmd;
}

struct event *event_create(EVENTFUNC(*func), void *event_obj, long when)
{
  struct event *ev = calloc(1, sizeof(*ev));
  (void)when;
  ev->func = func;
  ev->event_obj = event_obj;
  wait_events_created++;
  return ev;
}

void event_cancel(struct event *event)
{
  if (!event)
    return;
  wait_events_cancelled++;
  if (event->event_obj)
    free(event->event_obj);
  free(event);
}

int valid_dg_target(struct char_data *ch, int bitvector)
{
  (void)ch; (void)bitvector;
  return TRUE;
}

int can_see_char(struct char_data *ch, struct char_data *vict)
{
  (void)ch; (void)vict;
  return TRUE;
}

int isname(const char *str, const char *namelist)
{
  return str && namelist && !str_cmp(str, namelist);
}

room_rnum real_room(room_vnum vnum)
{
  room_rnum r;
  for (r = 0; r <= top_of_world; r++) {
    if (world[r].number == vnum)
      return r;
  }
  return NOWHERE;
}

int is_number(const char *str)
{
  if (!str || !*str)
    return 0;
  if (*str == '+' || *str == '-')
    str++;
  if (!*str)
    return 0;
  for (; *str; str++)
    if (!isdigit((unsigned char)*str))
      return 0;
  return 1;
}

int get_number(char **name)
{
  (void)name;
  return 1;
}

room_rnum obj_room(struct obj_data *obj)
{
  return obj ? obj->in_room : NOWHERE;
}

struct char_data *get_char_room_vis(struct char_data *ch, char *name, int *number)
{
  (void)ch; (void)name; (void)number;
  return NULL;
}

struct obj_data *get_obj_in_list_vis(struct char_data *ch, char *name, int *number,
                                     struct obj_data *list)
{
  (void)ch; (void)name; (void)number; (void)list;
  return NULL;
}

/* Additional stubs for spell_parser.c and toolchains without PE section GC
 * (such as native Windows MinGW). */
void begin_rescue_action(void) {}
void end_rescue_action(void) {}

int mag_damage(int level, struct char_data *ch, struct char_data *victim,
               int spellnum, int savetype)
{
  (void)level; (void)ch; (void)victim; (void)spellnum; (void)savetype;
  return 0;
}

void mag_affects(int level, struct char_data *ch, struct char_data *victim,
                 int spellnum, int savetype)
{ (void)level; (void)ch; (void)victim; (void)spellnum; (void)savetype; }

void mag_unaffects(int level, struct char_data *ch, struct char_data *victim,
                   int spellnum, int type)
{ (void)level; (void)ch; (void)victim; (void)spellnum; (void)type; }

void mag_points(int level, struct char_data *ch, struct char_data *victim,
                int spellnum, int savetype)
{ (void)level; (void)ch; (void)victim; (void)spellnum; (void)savetype; }

void mag_alter_objs(int level, struct char_data *ch, struct obj_data *obj,
                    int spellnum, int type)
{
  (void)level; (void)ch; (void)obj; (void)spellnum; (void)type;
  mag_alter_objs_calls++;
}

void mag_groups(int level, struct char_data *ch, int spellnum, int savetype)
{ (void)level; (void)ch; (void)spellnum; (void)savetype; }

void mag_masses(int level, struct char_data *ch, int spellnum, int savetype)
{ (void)level; (void)ch; (void)spellnum; (void)savetype; }

void mag_areas(int level, struct char_data *ch, int spellnum, int savetype)
{ (void)level; (void)ch; (void)spellnum; (void)savetype; }

void mag_summons(int level, struct char_data *ch, struct obj_data *obj,
                 int spellnum, int savetype)
{ (void)level; (void)ch; (void)obj; (void)spellnum; (void)savetype; }

void mag_creations(int level, struct char_data *ch, int spellnum)
{ (void)level; (void)ch; (void)spellnum; }

void mag_rooms(int level, struct char_data *ch, int spellnum)
{ (void)level; (void)ch; (void)spellnum; }

ASPELL(spell_charm) { (void)level; (void)ch; (void)victim; (void)obj; }
ASPELL(spell_create_water) { (void)level; (void)ch; (void)victim; (void)obj; }
ASPELL(spell_detect_poison) { (void)level; (void)ch; (void)victim; (void)obj; }
ASPELL(spell_enchant_weapon) { (void)level; (void)ch; (void)victim; (void)obj; }
ASPELL(spell_identify) { (void)level; (void)ch; (void)victim; (void)obj; }
ASPELL(spell_locate_object) { (void)level; (void)ch; (void)victim; (void)obj; }
ASPELL(spell_recall) { (void)level; (void)ch; (void)victim; (void)obj; }
ASPELL(spell_summon) { (void)level; (void)ch; (void)victim; (void)obj; }
ASPELL(spell_teleport) { (void)level; (void)ch; (void)victim; (void)obj; }

void perform_act(const char *orig, struct char_data *ch, struct obj_data *obj,
                 void *vict_obj, struct char_data *to)
{ (void)orig; (void)ch; (void)obj; (void)vict_obj; (void)to; }

int is_empty(zone_rnum zone_nr) { (void)zone_nr; return 0; }

struct obj_data **protect_obj_walk(struct obj_data **next)
{ (void)next; return NULL; }

long event_time(struct event *event) { (void)event; return 0; }

int can_edit_zone(struct char_data *ch, zone_rnum rnum)
{ (void)ch; (void)rnum; return TRUE; }

zone_rnum real_zone_by_thing(room_vnum vznum) { (void)vznum; return NOWHERE; }

room_rnum find_target_room(struct char_data *ch, char *rawroomstr)
{ (void)ch; (void)rawroomstr; return NOWHERE; }

struct char_data *get_char_vis(struct char_data *ch, char *name, int *number, int where)
{ (void)ch; (void)name; (void)number; (void)where; return NULL; }

struct obj_data *get_obj_vis(struct char_data *ch, char *name, int *num)
{ (void)ch; (void)name; (void)num; return NULL; }

struct obj_data *get_obj_in_equip_vis(struct char_data *ch, char *arg, int *number,
                                      struct obj_data *equipment[])
{ (void)ch; (void)arg; (void)number; (void)equipment; return NULL; }

int generic_find(char *arg, bitvector_t bitvector, struct char_data *ch,
                 struct char_data **tar_ch, struct obj_data **tar_obj)
{
  (void)arg; (void)bitvector; (void)ch;
  if (tar_ch) *tar_ch = NULL;
  if (tar_obj) *tar_obj = NULL;
  return 0;
}

void extract_obj(struct obj_data *obj)
{
  if (obj && obj != &test_obj)
    destroy_heap_obj(obj);
}

void hit(struct char_data *ch, struct char_data *victim, int type)
{ (void)ch; (void)victim; (void)type; }

int skill_message(int dam, struct char_data *ch, struct char_data *vict, int attacktype)
{ (void)dam; (void)ch; (void)vict; (void)attacktype; return 0; }

/* Prototype and trigger builders */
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

static int register_trig_proto(trig_vnum vnum, const char *name, byte attach_type,
                               long trig_type, int narg, const char *arglist,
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
  proto->attach_type = attach_type;
  proto->name = strdup(name);
  proto->trigger_type = trig_type;
  proto->narg = narg;
  proto->arglist = arglist ? strdup(arglist) : NULL;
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
  if (proto->arglist)
    t->arglist = strdup(proto->arglist);

  trig_index[rnum]->number++;
  return t;
}

struct trig_data *read_trigger(int nr)
{
  if (nr < 0 || nr >= top_of_trigt || !trig_index[nr])
    return NULL;
  return instantiate_trig(nr);
}

static struct trig_data *attach_trig_to_mob(struct char_data *ch, int rnum)
{
  struct trig_data *t = instantiate_trig(rnum);
  if (!SCRIPT(ch))
    CREATE(SCRIPT(ch), struct script_data, 1);
  add_trigger(SCRIPT(ch), t, -1);
  return t;
}

static struct trig_data *attach_trig_to_obj(struct obj_data *obj, int rnum)
{
  struct trig_data *t = instantiate_trig(rnum);
  if (!SCRIPT(obj))
    CREATE(SCRIPT(obj), struct script_data, 1);
  add_trigger(SCRIPT(obj), t, -1);
  return t;
}

static struct trig_data *attach_trig_to_room(struct room_data *room, int rnum)
{
  struct trig_data *t = instantiate_trig(rnum);
  if (!SCRIPT(room))
    CREATE(SCRIPT(room), struct script_data, 1);
  add_trigger(SCRIPT(room), t, -1);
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
  wait_events_created = 0;
  wait_events_cancelled = 0;
  mag_alter_objs_calls = 0;
  dg_owner_purged = 0;
  nested_target = NULL;
  nested_inner_trig = NULL;
  nested_child_load_rnum = NOTHING;
  nested_mob_load_rnum = NOTHING;
  leave_purge_target = NULL;
  leave_move_target = NULL;
  leave_pickup_target = NULL;
  leave_attach_target = NULL;
  leave_attach_rnum = NOTHING;
  relocated_world = NULL;
  relocated_room_rnum = 0;
  trigger_list = NULL;

  memset(&config_info, 0, sizeof(config_info));
  config_info.play.script_players = TRUE;

  memset(test_rooms, 0, sizeof(test_rooms));
  test_rooms[0].number = 8300;
  test_rooms[0].name = "Sea";
  world = test_rooms;
  top_of_world = 0;

  memset(test_mob_index, 0, sizeof(test_mob_index));
  test_mob_index[0].vnum = 8301;
  test_mob_index[1].vnum = 8302;
  mob_index = test_mob_index;
  mob_proto = test_mob_protos;

  memset(&test_mob, 0, sizeof(test_mob));
  test_mob.nr = 0;
  test_mob.in_room = 0;
  test_mob.player.short_descr = "a small fish";
  test_mob.player.name = "small fish";
  test_mob.char_specials.position = POS_STANDING;
  SET_BIT_AR(MOB_FLAGS(&test_mob), MOB_ISNPC);

  memset(&test_actor, 0, sizeof(test_actor));
  test_actor.nr = 0;
  test_actor.in_room = 0;
  test_actor.player.short_descr = "another small fish";
  test_actor.player.name = "small fish";
  test_actor.char_specials.position = POS_STANDING;
  SET_BIT_AR(MOB_FLAGS(&test_actor), MOB_ISNPC);

  memset(&test_helper_mob, 0, sizeof(test_helper_mob));
  test_helper_mob.nr = 1;
  test_helper_mob.in_room = 0;
  test_helper_mob.player.short_descr = "a large fish";
  test_helper_mob.player.name = "large fish";
  test_helper_mob.char_specials.position = POS_STANDING;
  SET_BIT_AR(MOB_FLAGS(&test_helper_mob), MOB_ISNPC);

  test_mob.next = &test_actor;
  test_actor.next = &test_helper_mob;
  test_helper_mob.next = NULL;
  character_list = &test_mob;

  test_mob.next_in_room = &test_actor;
  test_actor.next_in_room = NULL;
  test_rooms[0].people = &test_mob;

  memset(&test_obj, 0, sizeof(test_obj));
  test_obj.item_number = NOTHING;
  test_obj.in_room = 0;
  test_obj.worn_on = NOWHERE;
  test_obj.short_description = "a test object";
  test_obj.name = "test object";
  test_obj.next = NULL;
  object_list = &test_obj;
  test_rooms[0].contents = &test_obj;

  /* Register script IDs in dg_scripts.c's real lookup table */
  (void)char_script_id(&test_mob);
  (void)char_script_id(&test_actor);
  (void)char_script_id(&test_helper_mob);
  (void)obj_script_id(&test_obj);
}

void tearDown(void)
{
  if (SCRIPT(&test_mob))
    extract_script(&test_mob, MOB_TRIGGER);
  if (SCRIPT(&test_actor))
    extract_script(&test_actor, MOB_TRIGGER);
  if (SCRIPT(&test_helper_mob))
    extract_script(&test_helper_mob, MOB_TRIGGER);
  if (SCRIPT(&test_obj))
    extract_script(&test_obj, OBJ_TRIGGER);
  {
    struct obj_data *obj = object_list;
    while (obj) {
      struct obj_data *next = obj->next;
      if (obj != &test_obj)
        destroy_heap_obj(obj);
      obj = next;
    }
  }
  if (SCRIPT(&test_rooms[0]))
    extract_script(&test_rooms[0], WLD_TRIGGER);
  while (SCRIPT_MEM(&test_mob)) {
    struct script_memory *mem = SCRIPT_MEM(&test_mob);
    SCRIPT_MEM(&test_mob) = mem->next;
    free(mem->cmd);
    free(mem);
  }
  TEST_ASSERT_NULL(trigger_list);
  if (test_mob.script_id)
    remove_from_lookup_table(test_mob.script_id);
  if (test_actor.script_id)
    remove_from_lookup_table(test_actor.script_id);
  if (test_helper_mob.script_id)
    remove_from_lookup_table(test_helper_mob.script_id);
  if (test_obj.script_id)
    remove_from_lookup_table(test_obj.script_id);
  reset_trig_index();
  character_list = NULL;
  object_list = NULL;
  world = NULL;
  logfile = NULL;
}

/* Reproduces Zone 83 trigger #8301 (Small Fish Schooling):
 * detach all %self.id% inside an if/end block. */
static void test_self_detach_all_inside_if_block(void)
{
  static const char *const lines[] = {
    "if 1",
    "  follow small",
    "  detach all %self.id%",
    "end"
  };
  struct char_data *ch = &test_mob;
  int rnum = register_trig_proto(8301, "Small Fish Schooling", MOB_TRIGGER,
                                 MTRIG_GREET_ALL, 100, NULL, lines, 4);
  struct trig_data *t = attach_trig_to_mob(ch, rnum);

  TEST_ASSERT_EQUAL_INT(1, script_driver(&ch, t, MOB_TRIGGER, TRIG_NEW));
  TEST_ASSERT_NULL(SCRIPT(ch));
  TEST_ASSERT_NULL(trigger_list);
  TEST_ASSERT_EQUAL_INT(0, trig_index[rnum]->number);
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("follow small", recorded_cmds[0]);
}

/* Triggers like #59 and #1388 run commands and `return 0` after detaching
 * themselves; both must execute cleanly before the trigger is freed. */
static void test_self_detach_preserves_following_commands_and_return(void)
{
  static const char *const lines[] = {
    "if 1",
    "  detach 59 %self.id%",
    "  say detached",
    "  return 0",
    "end"
  };
  struct char_data *ch = &test_mob;
  int rnum = register_trig_proto(59, "Self Detach Return", MOB_TRIGGER,
                                 MTRIG_GREET_ALL, 100, NULL, lines, 5);
  struct trig_data *t = attach_trig_to_mob(ch, rnum);

  TEST_ASSERT_EQUAL_INT(0, script_driver(&ch, t, MOB_TRIGGER, TRIG_NEW));
  TEST_ASSERT_NULL(SCRIPT(ch));
  TEST_ASSERT_NULL(trigger_list);
  TEST_ASSERT_EQUAL_INT(0, trig_index[rnum]->number);
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say detached", recorded_cmds[0]);
}

/* Detaching only the running trigger when another trigger remains attached
 * leaves SCRIPT(ch) non-NULL; the detached trigger must still be freed once
 * on exit without touching the sibling trigger. */
static void test_self_detach_single_trigger_keeps_sibling(void)
{
  static const char *const lines_self[] = {
    "detach 100 %self.id%",
    "return 0"
  };
  static const char *const lines_other[] = {
    "say sibling"
  };
  struct char_data *ch = &test_mob;
  int r_self = register_trig_proto(100, "Self", MOB_TRIGGER,
                                   MTRIG_COMMAND, 100, "test", lines_self, 2);
  int r_other = register_trig_proto(101, "Sibling", MOB_TRIGGER,
                                    MTRIG_COMMAND, 100, "test", lines_other, 1);
  struct trig_data *t_self = attach_trig_to_mob(ch, r_self);
  struct trig_data *t_other = attach_trig_to_mob(ch, r_other);

  TEST_ASSERT_EQUAL_INT(0, script_driver(&ch, t_self, MOB_TRIGGER, TRIG_NEW));
  TEST_ASSERT_NOT_NULL(SCRIPT(ch));
  TEST_ASSERT_EQUAL_PTR(t_other, TRIGGERS(SCRIPT(ch)));
  TEST_ASSERT_NULL(t_other->next);
  TEST_ASSERT_EQUAL_INT(0, trig_index[r_self]->number);
  TEST_ASSERT_EQUAL_INT(1, trig_index[r_other]->number);
}

/* After `detach all %self.id%` frees SCRIPT(ch), subsequent script commands
 * (`global`, `unset`, `context`, `attach`) must not dereference freed `sc`. */
static void test_self_detach_all_followed_by_sc_commands_and_reattach(void)
{
  static const char *const lines_main[] = {
    "set foo bar",
    "detach all %self.id%",
    "global foo",
    "unset foo",
    "context 5",
    "attach 201 %self.id%"
  };
  static const char *const lines_new[] = {
    "say reattached"
  };
  struct char_data *ch = &test_mob;
  int r_main = register_trig_proto(200, "DetachAndReattach", MOB_TRIGGER,
                                   MTRIG_GREET_ALL, 100, NULL, lines_main, 6);
  int r_new = register_trig_proto(201, "Replacement", MOB_TRIGGER,
                                  MTRIG_GREET_ALL, 100, NULL, lines_new, 1);
  struct trig_data *t = attach_trig_to_mob(ch, r_main);

  TEST_ASSERT_EQUAL_INT(1, script_driver(&ch, t, MOB_TRIGGER, TRIG_NEW));
  TEST_ASSERT_NOT_NULL(SCRIPT(ch));
  TEST_ASSERT_NOT_NULL(TRIGGERS(SCRIPT(ch)));
  TEST_ASSERT_EQUAL_INT(r_new, TRIGGERS(SCRIPT(ch))->nr);
  TEST_ASSERT_EQUAL_INT(0, trig_index[r_main]->number);
  TEST_ASSERT_EQUAL_INT(1, trig_index[r_new]->number);
}

/* A trigger that detaches itself and then hits `wait` must not enqueue a
 * wait event pointing at a detached trigger. */
static void test_self_detach_followed_by_wait_does_not_schedule_event(void)
{
  static const char *const lines[] = {
    "detach 300 %self.id%",
    "wait 5 s",
    "say never"
  };
  struct char_data *ch = &test_mob;
  int rnum = register_trig_proto(300, "DetachWait", MOB_TRIGGER,
                                 MTRIG_GREET_ALL, 100, NULL, lines, 3);
  struct trig_data *t = attach_trig_to_mob(ch, rnum);

  TEST_ASSERT_EQUAL_INT(1, script_driver(&ch, t, MOB_TRIGGER, TRIG_NEW));
  TEST_ASSERT_EQUAL_INT(0, wait_events_created);
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);
  TEST_ASSERT_NULL(SCRIPT(ch));
  TEST_ASSERT_NULL(trigger_list);
}

static void add_script_memory(struct char_data *ch, long actor_id, const char *cmd)
{
  struct script_memory *mem = calloc(1, sizeof(*mem));
  mem->id = actor_id;
  mem->cmd = cmd ? strdup(cmd) : NULL;
  mem->next = SCRIPT_MEM(ch);
  SCRIPT_MEM(ch) = mem;
}

/* greet_mtrigger() walks TRIGGERS(SCRIPT(ch)); if trigger 1 detaches all,
 * trigger 2 is freed immediately and the walk must stop without reading it.
 * Follow-up greet_memory_mtrigger() and entry_memory_mtrigger() must handle
 * cleared SCRIPT(ch) safely while still executing command-backed memories. */
static void test_greet_mtrigger_survives_detach_all(void)
{
  static const char *const lines1[] = {
    "say first",
    "detach all %self.id%"
  };
  static const char *const lines2[] = {
    "say second"
  };
  int r1 = register_trig_proto(400, "Greet1", MOB_TRIGGER,
                               MTRIG_GREET_ALL, 100, NULL, lines1, 2);
  int r2 = register_trig_proto(401, "Greet2", MOB_TRIGGER,
                               MTRIG_GREET_ALL, 100, NULL, lines2, 1);

  attach_trig_to_mob(&test_mob, r1);
  attach_trig_to_mob(&test_mob, r2);
  add_script_memory(&test_mob, char_script_id(&test_actor), NULL);

  TEST_ASSERT_EQUAL_INT(1, greet_mtrigger(&test_actor, 0));
  TEST_ASSERT_NULL(SCRIPT(&test_mob));
  TEST_ASSERT_NULL(trigger_list);
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say first", recorded_cmds[0]);

  /* Script-backed memory with cleared SCRIPT(ch) must not dereference NULL. */
  greet_memory_mtrigger(&test_actor);
  TEST_ASSERT_NULL(SCRIPT_MEM(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);

  /* Command-backed memory still runs even when SCRIPT(ch) is NULL. */
  add_script_memory(&test_mob, char_script_id(&test_actor), "say greet_mem");
  greet_memory_mtrigger(&test_actor);
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say greet_mem", recorded_cmds[1]);
  extract_script_mem(SCRIPT_MEM(&test_mob));
  SCRIPT_MEM(&test_mob) = NULL;

  /* Same for entry_memory_mtrigger(): NULL SCRIPT(ch) skips trigger scan and
   * deletes script-backed memory, while command-backed memory still runs. */
  add_script_memory(&test_mob, char_script_id(&test_actor), NULL);
  entry_memory_mtrigger(&test_mob);
  TEST_ASSERT_NULL(SCRIPT_MEM(&test_mob));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);

  add_script_memory(&test_mob, char_script_id(&test_actor), "say entry_mem");
  entry_memory_mtrigger(&test_mob);
  TEST_ASSERT_NULL(SCRIPT_MEM(&test_mob));
  TEST_ASSERT_EQUAL_INT(3, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say entry_mem", recorded_cmds[2]);
}

/* If trigger 1 detaches trigger 2 during greet_mtrigger(), the walk must
 * advance past freed trigger 2 and still run trigger 3. */
static void test_greet_mtrigger_skips_detached_successor(void)
{
  static const char *const lines1[] = {
    "say first",
    "detach 411 %self.id%"
  };
  static const char *const lines2[] = {
    "say second"
  };
  static const char *const lines3[] = {
    "say third"
  };
  int r1 = register_trig_proto(410, "Greet1", MOB_TRIGGER,
                               MTRIG_GREET_ALL, 100, NULL, lines1, 2);
  int r2 = register_trig_proto(411, "Greet2", MOB_TRIGGER,
                               MTRIG_GREET_ALL, 100, NULL, lines2, 1);
  int r3 = register_trig_proto(412, "Greet3", MOB_TRIGGER,
                               MTRIG_GREET_ALL, 100, NULL, lines3, 1);

  attach_trig_to_mob(&test_mob, r1);
  attach_trig_to_mob(&test_mob, r2);
  attach_trig_to_mob(&test_mob, r3);

  TEST_ASSERT_EQUAL_INT(1, greet_mtrigger(&test_actor, 0));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say first", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say third", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_INT(0, trig_index[r2]->number);
}

/* command_mtrigger() and cmd_otrig() continue walking TRIGGERS() when a
 * matching trigger returns 0; if that trigger detached itself, the walk
 * must still reach the next trigger without dereferencing the freed one. */
static void test_command_triggers_survive_self_detach_returning_zero(void)
{
  static const char *const lines_m1[] = {
    "say mob_first",
    "detach 500 %self.id%",
    "return 0"
  };
  static const char *const lines_m2[] = {
    "say mob_second",
    "return 1"
  };
  static const char *const lines_o1[] = {
    "say obj_first",
    "detach 502 %self.id%",
    "return 0"
  };
  static const char *const lines_o2[] = {
    "say obj_second",
    "return 1"
  };
  int rm1 = register_trig_proto(500, "MobCmd1", MOB_TRIGGER,
                                MTRIG_COMMAND, 100, "poke", lines_m1, 3);
  int rm2 = register_trig_proto(501, "MobCmd2", MOB_TRIGGER,
                                MTRIG_COMMAND, 100, "poke", lines_m2, 2);
  int ro1 = register_trig_proto(502, "ObjCmd1", OBJ_TRIGGER,
                                OTRIG_COMMAND, 7, "poke", lines_o1, 3);
  int ro2 = register_trig_proto(503, "ObjCmd2", OBJ_TRIGGER,
                                OTRIG_COMMAND, 7, "poke", lines_o2, 2);
  char cmd_buf[] = "poke";
  char arg_buf[] = "";

  attach_trig_to_mob(&test_mob, rm1);
  attach_trig_to_mob(&test_mob, rm2);
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say mob_first", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say mob_second", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_INT(0, trig_index[rm1]->number);
  TEST_ASSERT_EQUAL_INT(1, trig_index[rm2]->number);

  recorded_cmd_count = 0;
  attach_trig_to_obj(&test_obj, ro1);
  attach_trig_to_obj(&test_obj, ro2);
  TEST_ASSERT_EQUAL_INT(1, cmd_otrig(&test_obj, &test_actor, cmd_buf, arg_buf, 1));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say obj_first", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say obj_second", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_INT(0, trig_index[ro1]->number);
  TEST_ASSERT_EQUAL_INT(1, trig_index[ro2]->number);
}

/* Nested script execution detaching an outer executing trigger must defer
 * freeing the outer trigger until the outer script_driver_default() returns. */
static void test_nested_script_detaching_outer_trigger(void)
{
  char detach_cmd[64];
  const char *lines_inner[1];
  static const char *const lines_outer[] = {
    "if 1",
    "  trigger_nested_detach",
    "  say outer_after",
    "end"
  };
  struct char_data *outer_ch = &test_mob;
  int r_outer;
  int r_inner;
  struct trig_data *t_outer;
  struct trig_data *t_inner;

  snprintf(detach_cmd, sizeof(detach_cmd), "detach all %ld", char_script_id(outer_ch));
  lines_inner[0] = detach_cmd;

  r_outer = register_trig_proto(600, "Outer", MOB_TRIGGER,
                                MTRIG_GREET_ALL, 100, NULL, lines_outer, 4);
  r_inner = register_trig_proto(601, "Inner", MOB_TRIGGER,
                                MTRIG_GREET_ALL, 100, NULL, lines_inner, 1);
  t_outer = attach_trig_to_mob(outer_ch, r_outer);
  t_inner = attach_trig_to_mob(&test_helper_mob, r_inner);

  nested_target = outer_ch;
  nested_inner_trig = t_inner;

  TEST_ASSERT_EQUAL_INT(1, script_driver(&outer_ch, t_outer, MOB_TRIGGER, TRIG_NEW));
  TEST_ASSERT_NULL(SCRIPT(outer_ch));
  TEST_ASSERT_EQUAL_INT(0, trig_index[r_outer]->number);
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("trigger_nested_detach", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say outer_after", recorded_cmds[1]);
}

/* timer_otrigger() and leave_otrigger() survive a trigger detaching itself,
 * and an object trigger that purges its own object frees its deferred
 * trig_data on the dg_owner_purged early-return path without leaking. */
static void test_obj_timer_leave_and_owner_purged_paths(void)
{
  static const char *const lines_t1[] = {
    "say timer1",
    "detach 700 %self.id%"
  };
  static const char *const lines_t2[] = {
    "say timer2"
  };
  static const char *const lines_l1[] = {
    "say leave1",
    "detach 702 %self.id%"
  };
  static const char *const lines_l2[] = {
    "say leave2",
    "return 0"
  };
  static const char *const lines_purge[] = {
    "simulate_opurge_self",
    "say never_after_purge"
  };
  struct obj_data *obj;
  int rt1 = register_trig_proto(700, "Timer1", OBJ_TRIGGER,
                                OTRIG_TIMER, 100, NULL, lines_t1, 2);
  int rt2 = register_trig_proto(701, "Timer2", OBJ_TRIGGER,
                                OTRIG_TIMER, 100, NULL, lines_t2, 1);
  int rl1 = register_trig_proto(702, "Leave1", OBJ_TRIGGER,
                                OTRIG_LEAVE, 100, NULL, lines_l1, 2);
  int rl2 = register_trig_proto(703, "Leave2", OBJ_TRIGGER,
                                OTRIG_LEAVE, 100, NULL, lines_l2, 2);
  int rp  = register_trig_proto(704, "PurgeSelf", OBJ_TRIGGER,
                                OTRIG_TIMER, 100, NULL, lines_purge, 2);
  struct trig_data *tp;

  attach_trig_to_obj(&test_obj, rt1);
  attach_trig_to_obj(&test_obj, rt2);
  timer_otrigger(&test_obj);
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say timer1", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say timer2", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_INT(0, trig_index[rt1]->number);
  extract_script(&test_obj, OBJ_TRIGGER);

  recorded_cmd_count = 0;
  attach_trig_to_obj(&test_obj, rl1);
  attach_trig_to_obj(&test_obj, rl2);
  TEST_ASSERT_EQUAL_INT(0, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say leave1", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say leave2", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_INT(0, trig_index[rl1]->number);
  extract_script(&test_obj, OBJ_TRIGGER);

  recorded_cmd_count = 0;
  obj = alloc_heap_obj("a self-purged object", "purged object");
  tp = attach_trig_to_obj(obj, rp);
  TEST_ASSERT_EQUAL_INT(1, script_driver(&obj, tp, OBJ_TRIGGER, TRIG_NEW));
  TEST_ASSERT_NULL(obj);
  TEST_ASSERT_NULL(trigger_list);
  TEST_ASSERT_EQUAL_INT(0, trig_index[rp]->number);
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("simulate_opurge_self", recorded_cmds[0]);
}

/* If dg_cast or a nested command consumes and frees the object running an
 * OBJ_TRIGGER without setting dg_owner_purged, script_driver_default() must
 * detect that the object's UID is gone before refreshing sc, clear the
 * caller's pointer, and free the deferred trigger cleanly. */
static void test_obj_consumed_during_dg_cast_and_command_unwinds_cleanly(void)
{
  static const char *const lines_cast[] = {
    "dg_cast 'consume_owner' %self%",
    "say never_after_cast"
  };
  static const char *const lines_cmd[] = {
    "consume_owner_no_flag",
    "say never_after_cmd"
  };
  int rc = register_trig_proto(800, "CastConsume", OBJ_TRIGGER,
                               OTRIG_TIMER, 100, NULL, lines_cast, 2);
  int rk = register_trig_proto(801, "CmdConsume", OBJ_TRIGGER,
                               OTRIG_TIMER, 100, NULL, lines_cmd, 2);
  struct obj_data *heap_obj;
  struct trig_data *t;

  heap_obj = alloc_heap_obj("a cast-consumed object", "cast object");
  t = attach_trig_to_obj(heap_obj, rc);

  TEST_ASSERT_EQUAL_INT(1, script_driver(&heap_obj, t, OBJ_TRIGGER, TRIG_NEW));
  TEST_ASSERT_NULL(heap_obj);
  TEST_ASSERT_NULL(trigger_list);
  TEST_ASSERT_EQUAL_INT(0, trig_index[rc]->number);
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  heap_obj = alloc_heap_obj("a cmd-consumed object", "cmd object");
  t = attach_trig_to_obj(heap_obj, rk);

  TEST_ASSERT_EQUAL_INT(1, script_driver(&heap_obj, t, OBJ_TRIGGER, TRIG_NEW));
  TEST_ASSERT_NULL(heap_obj);
  TEST_ASSERT_NULL(trigger_list);
  TEST_ASSERT_EQUAL_INT(0, trig_index[rk]->number);
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("consume_owner_no_flag", recorded_cmds[0]);
}

/* When the last trigger in command_mtrigger(), cmd_otrig(), timer_otrigger(),
 * or leave_otrigger() attaches a new matching trigger to the same entity and
 * continues (returns 0 for command triggers), the walk must follow the live
 * successor so the newly attached trigger still runs in the same pass. */
static void test_attached_successor_runs_in_same_walk(void)
{
  static const char *const lines_mc1[] = {
    "attach 901 %self.id%",
    "return 0"
  };
  static const char *const lines_mc2[] = {
    "say mob_cmd_attached",
    "return 1"
  };
  static const char *const lines_mc_swap[] = {
    "attach 901 %self.id%",
    "detach 902 %self.id%",
    "return 0"
  };
  static const char *const lines_oc1[] = {
    "attach 904 %self.id%",
    "return 0"
  };
  static const char *const lines_oc2[] = {
    "say obj_cmd_attached",
    "return 1"
  };
  static const char *const lines_ot1[] = {
    "attach 906 %self.id%"
  };
  static const char *const lines_ot2[] = {
    "say obj_timer_attached"
  };
  static const char *const lines_ol1[] = {
    "attach 908 %self.id%"
  };
  static const char *const lines_ol2[] = {
    "say obj_leave_attached",
    "return 0"
  };
  int r_mc1 = register_trig_proto(900, "MC1", MOB_TRIGGER, MTRIG_COMMAND, 100, "act", lines_mc1, 2);
  int r_mc2 = register_trig_proto(901, "MC2", MOB_TRIGGER, MTRIG_COMMAND, 100, "act", lines_mc2, 2);
  int r_mc_swap = register_trig_proto(902, "MCSwap", MOB_TRIGGER, MTRIG_COMMAND, 100, "act", lines_mc_swap, 3);
  int r_oc1 = register_trig_proto(903, "OC1", OBJ_TRIGGER, OTRIG_COMMAND, 7, "act", lines_oc1, 2);
  int r_oc2 = register_trig_proto(904, "OC2", OBJ_TRIGGER, OTRIG_COMMAND, 7, "act", lines_oc2, 2);
  int r_ot1 = register_trig_proto(905, "OT1", OBJ_TRIGGER, OTRIG_TIMER, 100, NULL, lines_ot1, 1);
  int r_ot2 = register_trig_proto(906, "OT2", OBJ_TRIGGER, OTRIG_TIMER, 100, NULL, lines_ot2, 1);
  int r_ol1 = register_trig_proto(907, "OL1", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines_ol1, 1);
  int r_ol2 = register_trig_proto(908, "OL2", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines_ol2, 2);
  char cmd_buf[] = "act";
  char arg_buf[] = "";

  (void)r_mc2; (void)r_oc2; (void)r_ot2; (void)r_ol2;

  attach_trig_to_mob(&test_mob, r_mc1);
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say mob_cmd_attached", recorded_cmds[0]);
  extract_script(&test_mob, MOB_TRIGGER);

  /* Also works when the trigger attaches a successor and then detaches itself. */
  recorded_cmd_count = 0;
  attach_trig_to_mob(&test_mob, r_mc_swap);
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say mob_cmd_attached", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_INT(0, trig_index[r_mc_swap]->number);
  extract_script(&test_mob, MOB_TRIGGER);

  recorded_cmd_count = 0;
  attach_trig_to_obj(&test_obj, r_oc1);
  TEST_ASSERT_EQUAL_INT(1, cmd_otrig(&test_obj, &test_actor, cmd_buf, arg_buf, 1));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say obj_cmd_attached", recorded_cmds[0]);
  extract_script(&test_obj, OBJ_TRIGGER);

  recorded_cmd_count = 0;
  attach_trig_to_obj(&test_obj, r_ot1);
  timer_otrigger(&test_obj);
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say obj_timer_attached", recorded_cmds[0]);
  extract_script(&test_obj, OBJ_TRIGGER);

  recorded_cmd_count = 0;
  attach_trig_to_obj(&test_obj, r_ol1);
  TEST_ASSERT_EQUAL_INT(0, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say obj_leave_attached", recorded_cmds[0]);
  extract_script(&test_obj, OBJ_TRIGGER);
}

/* When an OTRIG_CAST trigger consumes/purges its owner object without an
 * explicit `return 0`, cast_otrigger() must return 0 so call_magic() /
 * apply_magic() skips the spell effect instead of dereferencing freed ovict. */
static void test_cast_otrigger_purging_owner_skips_spell_effect(void)
{
  static const char *const lines_keep[] = {
    "say cast_ok"
  };
  static const char *const lines_purge[] = {
    "dg_cast 'consume_owner' %self%",
    "say never_after_cast"
  };
  int r_keep = register_trig_proto(950, "CastKeep", OBJ_TRIGGER,
                                   OTRIG_CAST, 100, NULL, lines_keep, 1);
  int r_purge = register_trig_proto(951, "CastPurge", OBJ_TRIGGER,
                                    OTRIG_CAST, 100, NULL, lines_purge, 2);
  struct obj_data *heap_obj;

  spell_info[SPELL_ENCHANT_WEAPON].name = "enchant weapon";
  spell_info[SPELL_ENCHANT_WEAPON].routines = MAG_ALTER_OBJS;
  spell_info[SPELL_ENCHANT_WEAPON].violent = 0;

  /* Control: object survives the cast trigger -> spell effect runs. */
  heap_obj = alloc_heap_obj("a surviving wand", "wand");
  attach_trig_to_obj(heap_obj, r_keep);
  TEST_ASSERT_EQUAL_INT(1, call_magic(&test_actor, NULL, heap_obj,
                                      SPELL_ENCHANT_WEAPON, 10, CAST_SPELL));
  TEST_ASSERT_EQUAL_INT(1, mag_alter_objs_calls);
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say cast_ok", recorded_cmds[0]);
  destroy_heap_obj(heap_obj);

  /* Regression: cast trigger destroys its owner -> call_magic() returns 0 and
   * skips mag_alter_objs(). */
  recorded_cmd_count = 0;
  mag_alter_objs_calls = 0;
  heap_obj = alloc_heap_obj("a fragile wand", "wand");
  attach_trig_to_obj(heap_obj, r_purge);
  TEST_ASSERT_EQUAL_INT(0, call_magic(&test_actor, NULL, heap_obj,
                                      SPELL_ENCHANT_WEAPON, 10, CAST_SPELL));
  TEST_ASSERT_EQUAL_INT(0, mag_alter_objs_calls);
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);
  TEST_ASSERT_NULL(trigger_list);
  TEST_ASSERT_EQUAL_INT(0, trig_index[r_purge]->number);
}

/* A nested object load trigger purging its own newly loaded object must not
 * abort a still-live outer OBJ_TRIGGER or leave its depth nonzero. */
static void test_nested_child_opurge_does_not_abort_outer_obj_trigger(void)
{
  static const char *const lines_child[] = {
    "simulate_opurge_self",
    "say child_never"
  };
  static const char *const lines_outer[] = {
    "load_self_purging_child",
    "say outer_finished"
  };
  int r_child = register_trig_proto(960, "ChildSelfPurge", OBJ_TRIGGER,
                                    OTRIG_LOAD, 100, NULL, lines_child, 2);
  int r_outer = register_trig_proto(961, "OuterLoader", OBJ_TRIGGER,
                                    OTRIG_TIMER, 100, NULL, lines_outer, 2);
  struct trig_data *t_outer;

  nested_child_load_rnum = r_child;
  t_outer = attach_trig_to_obj(&test_obj, r_outer);

  /* First pass: child purges itself, outer trigger still finishes cleanly. */
  timer_otrigger(&test_obj);
  TEST_ASSERT_NOT_NULL(SCRIPT(&test_obj));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t_outer));
  TEST_ASSERT_EQUAL_INT(0, trig_index[r_child]->number);
  TEST_ASSERT_EQUAL_INT(1, trig_index[r_outer]->number);
  TEST_ASSERT_EQUAL_INT(3, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("load_self_purging_child", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("simulate_opurge_self", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_STRING("say outer_finished", recorded_cmds[2]);

  /* Second pass: outer trigger can fire again (depth was reset to 0). */
  recorded_cmd_count = 0;
  timer_otrigger(&test_obj);
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t_outer));
  TEST_ASSERT_EQUAL_INT(0, trig_index[r_child]->number);
  TEST_ASSERT_EQUAL_INT(3, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("load_self_purging_child", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("simulate_opurge_self", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_STRING("say outer_finished", recorded_cmds[2]);
}

/* When movement during a mob trigger fires a nested entry_mtrigger() on the
 * same mob and that nested trigger purges itself (setting dg_owner_purged),
 * the outer mob trigger must stop instead of running further commands. */
static void test_nested_entry_mpurge_stops_outer_mob_script(void)
{
  static const char *const lines_entry[] = {
    "simulate_mpurge_self",
    "say never_in_entry"
  };
  static const char *const lines_outer[] = {
    "move_trigger_entry",
    "say never_after_entry_purge"
  };
  struct char_data *ch = &test_mob;
  int r_entry = register_trig_proto(970, "EntryPurgeSelf", MOB_TRIGGER,
                                    MTRIG_ENTRY, 100, NULL, lines_entry, 2);
  int r_outer = register_trig_proto(971, "OuterMover", MOB_TRIGGER,
                                    MTRIG_GREET_ALL, 100, NULL, lines_outer, 2);
  struct trig_data *t_outer;

  t_outer = attach_trig_to_mob(ch, r_outer);
  attach_trig_to_mob(ch, r_entry);

  TEST_ASSERT_EQUAL_INT(1, script_driver(&ch, t_outer, MOB_TRIGGER, TRIG_NEW));
  TEST_ASSERT_TRUE(DEAD(ch));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("move_trigger_entry", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[1]);
}

/* When a nested load trigger purges a *different* mobile or a child object,
 * a surviving outer mob trigger or room trigger must still finish its
 * remaining commands, reset GET_TRIG_DEPTH to 0, and fire again cleanly. */
static void test_nested_other_mob_and_room_child_purge_do_not_abort_outer_script(void)
{
  static const char *const lines_child_mob[] = {
    "simulate_mpurge_self",
    "say child_mob_never"
  };
  static const char *const lines_outer_mob[] = {
    "load_self_purging_mob",
    "say mob_outer_finished"
  };
  static const char *const lines_child_obj[] = {
    "simulate_opurge_self",
    "say child_obj_never"
  };
  static const char *const lines_outer_room[] = {
    "load_self_purging_child",
    "say room_outer_finished"
  };
  int r_child_mob = register_trig_proto(980, "ChildMobPurge", MOB_TRIGGER,
                                        MTRIG_LOAD, 100, NULL, lines_child_mob, 2);
  int r_outer_mob = register_trig_proto(981, "OuterMobLoader", MOB_TRIGGER,
                                        MTRIG_GREET_ALL, 100, NULL, lines_outer_mob, 2);
  int r_child_obj = register_trig_proto(982, "ChildObjPurge", OBJ_TRIGGER,
                                        OTRIG_LOAD, 100, NULL, lines_child_obj, 2);
  int r_outer_room = register_trig_proto(983, "OuterRoomLoader", WLD_TRIGGER,
                                         WTRIG_ENTER, 100, NULL, lines_outer_room, 2);
  struct trig_data *t_outer_mob;
  struct trig_data *t_outer_room;

  nested_mob_load_rnum = r_child_mob;
  t_outer_mob = attach_trig_to_mob(&test_mob, r_outer_mob);

  /* Surviving mob: first pass finishes and resets depth; second pass fires again. */
  TEST_ASSERT_EQUAL_INT(1, greet_mtrigger(&test_actor, 0));
  TEST_ASSERT_FALSE(DEAD(&test_mob));
  TEST_ASSERT_TRUE(DEAD(&test_helper_mob));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t_outer_mob));
  TEST_ASSERT_EQUAL_INT(3, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("load_self_purging_mob", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_STRING("say mob_outer_finished", recorded_cmds[2]);

  recorded_cmd_count = 0;
  TEST_ASSERT_EQUAL_INT(1, greet_mtrigger(&test_actor, 0));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t_outer_mob));
  TEST_ASSERT_EQUAL_INT(3, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say mob_outer_finished", recorded_cmds[2]);

  /* Surviving room: child object self-purge must not abort the room trigger. */
  recorded_cmd_count = 0;
  nested_child_load_rnum = r_child_obj;
  t_outer_room = attach_trig_to_room(&test_rooms[0], r_outer_room);

  TEST_ASSERT_EQUAL_INT(1, enter_wtrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t_outer_room));
  TEST_ASSERT_EQUAL_INT(0, trig_index[r_child_obj]->number);
  TEST_ASSERT_EQUAL_INT(3, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("load_self_purging_child", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("simulate_opurge_self", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_STRING("say room_outer_finished", recorded_cmds[2]);

  recorded_cmd_count = 0;
  TEST_ASSERT_EQUAL_INT(1, enter_wtrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t_outer_room));
  TEST_ASSERT_EQUAL_INT(3, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say room_outer_finished", recorded_cmds[2]);
}

/* Even when enter_wtrigger() runs right after entry_mtrigger() (clearing the
 * shared dg_owner_purged flag), or when dg_cast purges the running mob, the
 * outer mob trigger must detect DEAD(ch) and skip its remaining commands. */
static void test_nested_entry_mpurge_followed_by_enter_wtrigger_and_mob_cast_stop_mob(void)
{
  static const char *const lines_entry[] = {
    "simulate_mpurge_self",
    "say never_in_entry"
  };
  static const char *const lines_wenter[] = {
    "say room_enter_cleared_flag"
  };
  static const char *const lines_outer_move[] = {
    "move_trigger_entry_and_enter",
    "say never_after_move_purge"
  };
  static const char *const lines_outer_cast[] = {
    "dg_cast 'purge_mob_owner' %self%",
    "say never_after_mob_cast"
  };
  struct char_data *ch = &test_mob;
  int r_entry = register_trig_proto(990, "EntryPurge2", MOB_TRIGGER,
                                    MTRIG_ENTRY, 100, NULL, lines_entry, 2);
  int r_wenter = register_trig_proto(991, "RoomEnter", WLD_TRIGGER,
                                     WTRIG_ENTER, 100, NULL, lines_wenter, 1);
  int r_outer_move = register_trig_proto(992, "OuterMove2", MOB_TRIGGER,
                                         MTRIG_GREET_ALL, 100, NULL, lines_outer_move, 2);
  int r_outer_cast = register_trig_proto(993, "OuterCast", MOB_TRIGGER,
                                         MTRIG_GREET_ALL, 100, NULL, lines_outer_cast, 2);
  struct trig_data *t_outer;

  t_outer = attach_trig_to_mob(ch, r_outer_move);
  attach_trig_to_mob(ch, r_entry);
  attach_trig_to_room(&test_rooms[0], r_wenter);

  TEST_ASSERT_EQUAL_INT(1, script_driver(&ch, t_outer, MOB_TRIGGER, TRIG_NEW));
  TEST_ASSERT_TRUE(DEAD(ch));
  TEST_ASSERT_EQUAL_INT(3, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("move_trigger_entry_and_enter", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_STRING("say room_enter_cleared_flag", recorded_cmds[2]);

  /* Also stop after dg_cast when the executing mob is marked DEAD(). */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  t_outer = attach_trig_to_mob(ch, r_outer_cast);

  TEST_ASSERT_EQUAL_INT(1, script_driver(&ch, t_outer, MOB_TRIGGER, TRIG_NEW));
  TEST_ASSERT_TRUE(DEAD(ch));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);
}

/* With CONFIG_SCRIPT_PLAYERS enabled, a connected player keeps SCRIPT(ch)
 * across menu re-entry after quitting or dying.  Stopping on DEAD(ch) after a
 * command or dg_cast must still run normal post-loop trigger cleanup so local
 * vars are freed, depth resets to 0, and future commands still dispatch it. */
static void test_player_trigger_resets_after_quit_or_cast_death(void)
{
  static const char *const lines_quit[] = {
    "set scratch_var hello",
    "simulate_player_quit",
    "say never_after_quit"
  };
  static const char *const lines_cast_die[] = {
    "set scratch_var hello",
    "dg_cast 'kill_player_owner' %self%",
    "say never_after_cast_death"
  };
  int r_quit = register_trig_proto(994, "PlayerQuit", MOB_TRIGGER,
                                   MTRIG_COMMAND, 100, "pquit", lines_quit, 3);
  int r_cast = register_trig_proto(995, "PlayerCastDie", MOB_TRIGGER,
                                   MTRIG_COMMAND, 100, "pcast", lines_cast_die, 3);
  struct trig_data *t;
  char cmd_quit[] = "pquit";
  char cmd_cast[] = "pcast";
  char arg_buf[] = "";

  /* Turn test_actor into a connected PC (not NPC) in room 0. */
  REMOVE_BIT_AR(MOB_FLAGS(&test_actor), MOB_ISNPC);

  /* Case 1: player quits during a command trigger, then re-enters the game. */
  t = attach_trig_to_mob(&test_actor, r_quit);
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_quit, arg_buf));
  TEST_ASSERT_TRUE(DEAD(&test_actor));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("simulate_player_quit", recorded_cmds[0]);

  /* Simulate menu re-entry (PLR_NOTDEADYET cleared, SCRIPT preserved). */
  REMOVE_BIT_AR(PLR_FLAGS(&test_actor), PLR_NOTDEADYET);
  recorded_cmd_count = 0;
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_quit, arg_buf));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("simulate_player_quit", recorded_cmds[0]);

  /* Case 2: player dies during dg_cast, then re-enters from menu. */
  extract_script(&test_actor, MOB_TRIGGER);
  REMOVE_BIT_AR(PLR_FLAGS(&test_actor), PLR_NOTDEADYET);
  recorded_cmd_count = 0;
  t = attach_trig_to_mob(&test_actor, r_cast);
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_cast, arg_buf));
  TEST_ASSERT_TRUE(DEAD(&test_actor));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  REMOVE_BIT_AR(PLR_FLAGS(&test_actor), PLR_NOTDEADYET);
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_cast, arg_buf));
  TEST_ASSERT_TRUE(DEAD(&test_actor));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);
}

static void add_test_script_memory_cmd(struct char_data *ch, long id, const char *cmd)
{
  struct script_memory *mem = calloc(1, sizeof(*mem));
  mem->id = id;
  if (cmd)
    mem->cmd = strdup(cmd);
  mem->next = SCRIPT_MEM(ch);
  SCRIPT_MEM(ch) = mem;
}

static void add_test_script_memory(struct char_data *ch, long id)
{
  add_test_script_memory_cmd(ch, id, NULL);
}

static void clear_test_script_memory(struct char_data *ch)
{
  while (SCRIPT_MEM(ch)) {
    struct script_memory *mem = SCRIPT_MEM(ch);
    SCRIPT_MEM(ch) = mem->next;
    free(mem->cmd);
    free(mem);
  }
}

/* Because extract_char() leaves an NPC in the room marked MOB_NOTDEADYET until
 * extract_pending_chars() at the end of the pulse, keeping GET_TRIG_DEPTH
 * non-zero for dead NPCs prevents a self-purged NPC's trigger from re-firing
 * on subsequent command, greet, speech, act, or memory dispatches in the same
 * pulse while still freeing its local variables. */
static void test_self_purged_npc_skips_subsequent_triggers(void)
{
  static const char *const lines_purge[] = {
    "say hello",
    "simulate_mpurge_self",
    "say never_after_purge"
  };
  int r_cmd = register_trig_proto(993, "NpcCmdPurge", MOB_TRIGGER,
                                  MTRIG_COMMAND, 100, "claim", lines_purge, 3);
  int r_greet = register_trig_proto(994, "NpcGreetPurge", MOB_TRIGGER,
                                    MTRIG_GREET_ALL, 100, NULL, lines_purge, 3);
  int r_speech = register_trig_proto(995, "NpcSpeechPurge", MOB_TRIGGER,
                                     MTRIG_SPEECH, 0, "hello", lines_purge, 3);
  int r_act = register_trig_proto(996, "NpcActPurge", MOB_TRIGGER,
                                  MTRIG_ACT, 0, "waves", lines_purge, 3);
  int r_mem = register_trig_proto(997, "NpcMemPurge", MOB_TRIGGER,
                                  MTRIG_MEMORY, 100, NULL, lines_purge, 3);
  struct trig_data *t;
  char cmd_buf[] = "claim";
  char arg_buf[] = "";
  char speech_buf[] = "hello";
  char act_buf[] = "Someone waves.\r\n";

  /* Command trigger: first player's command purges NPC; second falls through. */
  t = attach_trig_to_mob(&test_mob, r_cmd);
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, GET_TRIG_DEPTH(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say hello", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[1]);

  recorded_cmd_count = 0;
  TEST_ASSERT_EQUAL_INT(0, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* Greet trigger: second arrival in the same pulse does not re-fire. */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  t = attach_trig_to_mob(&test_mob, r_greet);
  TEST_ASSERT_EQUAL_INT(1, greet_mtrigger(&test_actor, 0));
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, GET_TRIG_DEPTH(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);

  recorded_cmd_count = 0;
  TEST_ASSERT_EQUAL_INT(1, greet_mtrigger(&test_actor, 0));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* Speech trigger: second speech event in the same pulse does not re-fire. */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  t = attach_trig_to_mob(&test_mob, r_speech);
  speech_mtrigger(&test_actor, speech_buf);
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, GET_TRIG_DEPTH(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);

  recorded_cmd_count = 0;
  speech_mtrigger(&test_actor, speech_buf);
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* Act trigger: second act event in the same pulse does not re-fire. */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  t = attach_trig_to_mob(&test_mob, r_act);
  act_mtrigger(&test_mob, act_buf, &test_actor, NULL, NULL, NULL, NULL);
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, GET_TRIG_DEPTH(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);

  recorded_cmd_count = 0;
  act_mtrigger(&test_mob, act_buf, &test_actor, NULL, NULL, NULL, NULL);
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* Greet memory trigger: second matching record in the same call skips trigger. */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  test_rooms[0].light = 1;
  recorded_cmd_count = 0;
  t = attach_trig_to_mob(&test_mob, r_mem);
  add_test_script_memory(&test_mob, char_script_id(&test_actor));
  add_test_script_memory(&test_mob, char_script_id(&test_actor));
  greet_memory_mtrigger(&test_actor);
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, GET_TRIG_DEPTH(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_NOT_NULL(SCRIPT_MEM(&test_mob));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say hello", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[1]);
  clear_test_script_memory(&test_mob);

  /* Entry memory trigger: second matching record in the same call skips trigger. */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  t = attach_trig_to_mob(&test_mob, r_mem);
  add_test_script_memory(&test_mob, char_script_id(&test_actor));
  add_test_script_memory(&test_mob, char_script_id(&test_actor));
  entry_memory_mtrigger(&test_mob);
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, GET_TRIG_DEPTH(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_NOT_NULL(SCRIPT_MEM(&test_mob));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("say hello", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[1]);
  clear_test_script_memory(&test_mob);
}

/* Once an NPC is marked DEAD(ch), neither sibling triggers (at depth 0) nor
 * stored script_memory commands may execute before end-of-pulse extraction. */
static void test_self_purged_npc_skips_sibling_triggers_and_memory_commands(void)
{
  static const char *const lines_purge[] = {
    "simulate_mpurge_self"
  };
  static const char *const lines_cmd_return0_purge[] = {
    "return 0",
    "simulate_mpurge_self"
  };
  static const char *const lines_sibling[] = {
    "say sibling_should_not_run"
  };
  int r_g1 = register_trig_proto(1001, "GreetPurgeFirst", MOB_TRIGGER,
                                 MTRIG_GREET_ALL, 100, NULL, lines_purge, 1);
  int r_g2 = register_trig_proto(1002, "GreetSibling", MOB_TRIGGER,
                                 MTRIG_GREET_ALL, 100, NULL, lines_sibling, 1);
  int r_c1 = register_trig_proto(1003, "CmdPurgeRet0", MOB_TRIGGER,
                                 MTRIG_COMMAND, 100, "poke", lines_cmd_return0_purge, 2);
  int r_c2 = register_trig_proto(1004, "CmdSibling", MOB_TRIGGER,
                                 MTRIG_COMMAND, 100, "poke", lines_sibling, 1);
  int r_s1 = register_trig_proto(1005, "SpeechPurge", MOB_TRIGGER,
                                 MTRIG_SPEECH, 0, "hi", lines_purge, 1);
  int r_s2 = register_trig_proto(1006, "SpeechSibling", MOB_TRIGGER,
                                 MTRIG_SPEECH, 0, "hi", lines_sibling, 1);
  int r_a1 = register_trig_proto(1007, "ActPurge", MOB_TRIGGER,
                                 MTRIG_ACT, 0, "nods", lines_purge, 1);
  int r_a2 = register_trig_proto(1008, "ActSibling", MOB_TRIGGER,
                                 MTRIG_ACT, 0, "nods", lines_sibling, 1);
  int r_m1 = register_trig_proto(1009, "MemPurge", MOB_TRIGGER,
                                 MTRIG_MEMORY, 100, NULL, lines_purge, 1);
  int r_m2 = register_trig_proto(1010, "MemSibling", MOB_TRIGGER,
                                 MTRIG_MEMORY, 100, NULL, lines_sibling, 1);
  char cmd_buf[] = "poke";
  char arg_buf[] = "";
  char speech_buf[] = "hi";
  char act_buf[] = "Someone nods.\r\n";

  test_rooms[0].light = 1;

  /* Two-handler greet: first purges NPC, sibling greet must not run. */
  attach_trig_to_mob(&test_mob, r_g1);
  attach_trig_to_mob(&test_mob, r_g2);
  TEST_ASSERT_EQUAL_INT(1, greet_mtrigger(&test_actor, 0));
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[0]);

  recorded_cmd_count = 0;
  TEST_ASSERT_EQUAL_INT(1, greet_mtrigger(&test_actor, 0));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* Two-handler command: first returns 0 and purges NPC; sibling must not claim. */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  attach_trig_to_mob(&test_mob, r_c1);
  attach_trig_to_mob(&test_mob, r_c2);
  TEST_ASSERT_EQUAL_INT(0, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[0]);

  recorded_cmd_count = 0;
  TEST_ASSERT_EQUAL_INT(0, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* Sibling speech trigger skipped on dead NPC. */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  attach_trig_to_mob(&test_mob, r_s1);
  attach_trig_to_mob(&test_mob, r_s2);
  speech_mtrigger(&test_actor, speech_buf);
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);

  recorded_cmd_count = 0;
  speech_mtrigger(&test_actor, speech_buf);
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* Sibling act trigger skipped on dead NPC. */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  attach_trig_to_mob(&test_mob, r_a1);
  attach_trig_to_mob(&test_mob, r_a2);
  act_mtrigger(&test_mob, act_buf, &test_actor, NULL, NULL, NULL, NULL);
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);

  recorded_cmd_count = 0;
  act_mtrigger(&test_mob, act_buf, &test_actor, NULL, NULL, NULL, NULL);
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* greet_memory: purging callback skips later stored mem->cmd and sibling trigger. */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  attach_trig_to_mob(&test_mob, r_m1);
  attach_trig_to_mob(&test_mob, r_m2);
  /* List is LIFO: push second record first so first record runs script and purges. */
  add_test_script_memory_cmd(&test_mob, char_script_id(&test_actor), "say mem_cmd_never");
  add_test_script_memory(&test_mob, char_script_id(&test_actor));
  greet_memory_mtrigger(&test_actor);
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[0]);
  /* Calling greet_memory_mtrigger again on the dead NPC also skips remaining mem->cmd. */
  recorded_cmd_count = 0;
  greet_memory_mtrigger(&test_actor);
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);
  clear_test_script_memory(&test_mob);

  /* greet_memory: two script memories with sibling MTRIG_MEMORY trigger. */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  attach_trig_to_mob(&test_mob, r_m1);
  attach_trig_to_mob(&test_mob, r_m2);
  add_test_script_memory(&test_mob, char_script_id(&test_actor));
  add_test_script_memory(&test_mob, char_script_id(&test_actor));
  greet_memory_mtrigger(&test_actor);
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[0]);
  clear_test_script_memory(&test_mob);

  /* entry_memory: purging callback skips later mem->cmd (same actor and second actor). */
  extract_script(&test_mob, MOB_TRIGGER);
  REMOVE_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  test_actor.next_in_room = &test_helper_mob;
  test_helper_mob.next_in_room = NULL;
  recorded_cmd_count = 0;
  attach_trig_to_mob(&test_mob, r_m1);
  attach_trig_to_mob(&test_mob, r_m2);
  add_test_script_memory_cmd(&test_mob, char_script_id(&test_helper_mob), "say helper_mem_never");
  add_test_script_memory_cmd(&test_mob, char_script_id(&test_actor), "say actor_mem_never");
  add_test_script_memory(&test_mob, char_script_id(&test_actor));
  entry_memory_mtrigger(&test_mob);
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[0]);
  /* Calling entry_memory_mtrigger again on the dead NPC also skips remaining records. */
  recorded_cmd_count = 0;
  entry_memory_mtrigger(&test_mob);
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);
  clear_test_script_memory(&test_mob);
}

/* Verify every remaining mob trigger dispatcher skips DEAD characters while
 * normal death_mtrigger() on a still-living mob continues to fire. */
static void test_all_other_mob_triggers_skip_dead_characters(void)
{
  static const char *const lines_say[] = {
    "say fired"
  };
  static const char *const lines_ret0[] = {
    "return 0"
  };
  int r_rand = register_trig_proto(1011, "DeadRand", MOB_TRIGGER, MTRIG_RANDOM, 100, NULL, lines_say, 1);
  int r_bribe = register_trig_proto(1012, "DeadBribe", MOB_TRIGGER, MTRIG_BRIBE, 1, NULL, lines_say, 1);
  int r_entry = register_trig_proto(1013, "DeadEntry", MOB_TRIGGER, MTRIG_ENTRY, 100, NULL, lines_ret0, 1);
  int r_fight = register_trig_proto(1014, "DeadFight", MOB_TRIGGER, MTRIG_FIGHT, 100, NULL, lines_say, 1);
  int r_hitp = register_trig_proto(1015, "DeadHitP", MOB_TRIGGER, MTRIG_HITPRCNT, 100, NULL, lines_say, 1);
  int r_recv = register_trig_proto(1016, "DeadRecv", MOB_TRIGGER, MTRIG_RECEIVE, 100, NULL, lines_say, 1);
  int r_death = register_trig_proto(1017, "DeadDeath", MOB_TRIGGER, MTRIG_DEATH, 100, NULL, lines_ret0, 1);
  int r_load = register_trig_proto(1018, "DeadLoad", MOB_TRIGGER, MTRIG_LOAD, 100, NULL, lines_say, 1);
  int r_cast = register_trig_proto(1019, "DeadCast", MOB_TRIGGER, MTRIG_CAST, 100, NULL, lines_ret0, 1);
  int r_dam = register_trig_proto(1020, "DeadDam", MOB_TRIGGER, MTRIG_DAMAGE, 100, NULL, lines_ret0, 1);
  int r_leave = register_trig_proto(1021, "DeadLeave", MOB_TRIGGER, MTRIG_LEAVE, 100, NULL, lines_ret0, 1);
  int r_door = register_trig_proto(1022, "DeadDoor", MOB_TRIGGER, MTRIG_DOOR, 100, NULL, lines_ret0, 1);
  int r_time = register_trig_proto(1023, "DeadTime", MOB_TRIGGER, MTRIG_TIME, 12, NULL, lines_say, 1);

  test_rooms[0].light = 1;
  time_info.hours = 12;
  GET_MAX_HIT(&test_mob) = 100;
  GET_HIT(&test_mob) = 10;

  /* Living mob still fires death_mtrigger (finish_kill runs it before extract_char). */
  attach_trig_to_mob(&test_mob, r_death);
  TEST_ASSERT_EQUAL_INT(0, death_mtrigger(&test_mob, &test_actor));
  extract_script(&test_mob, MOB_TRIGGER);

  /* Attach all 13 trigger types to a DEAD mob and confirm none fire. */
  SET_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  attach_trig_to_mob(&test_mob, r_rand);
  attach_trig_to_mob(&test_mob, r_bribe);
  attach_trig_to_mob(&test_mob, r_entry);
  attach_trig_to_mob(&test_mob, r_fight);
  attach_trig_to_mob(&test_mob, r_hitp);
  attach_trig_to_mob(&test_mob, r_recv);
  attach_trig_to_mob(&test_mob, r_death);
  attach_trig_to_mob(&test_mob, r_load);
  attach_trig_to_mob(&test_mob, r_cast);
  attach_trig_to_mob(&test_mob, r_dam);
  attach_trig_to_mob(&test_mob, r_leave);
  attach_trig_to_mob(&test_mob, r_door);
  attach_trig_to_mob(&test_mob, r_time);

  recorded_cmd_count = 0;
  random_mtrigger(&test_mob);
  bribe_mtrigger(&test_mob, &test_actor, 50);
  TEST_ASSERT_EQUAL_INT(1, entry_mtrigger(&test_mob));
  FIGHTING(&test_mob) = &test_actor;
  fight_mtrigger(&test_mob);
  hitprcnt_mtrigger(&test_mob);
  FIGHTING(&test_mob) = NULL;
  TEST_ASSERT_EQUAL_INT(0, receive_mtrigger(&test_mob, &test_actor, &test_obj));
  TEST_ASSERT_EQUAL_INT(1, death_mtrigger(&test_mob, &test_actor));
  load_mtrigger(&test_mob);
  TEST_ASSERT_EQUAL_INT(1, cast_mtrigger(&test_actor, &test_mob, 1));
  TEST_ASSERT_EQUAL_INT(42, damage_mtrigger(&test_actor, &test_mob, 42, 0));
  TEST_ASSERT_EQUAL_INT(1, leave_mtrigger(&test_actor, 0));
  TEST_ASSERT_EQUAL_INT(1, door_mtrigger(&test_actor, 0, 0));
  time_mtrigger(&test_mob);
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);
}

/* A queued wait event firing during event_process() before end-of-pulse
 * extraction must not resume a DEAD mob or player; for a retained player, it
 * must also reset locals and trigger depth for menu re-entry. */
static void test_wait_event_skips_dead_npc_and_resets_dead_player(void)
{
  static const char *const lines_wait[] = {
    "set marker waiting",
    "wait 1",
    "say resumed_after_wait"
  };
  int r_wait = register_trig_proto(1024, "WaitDeadTest", MOB_TRIGGER,
                                   MTRIG_COMMAND, 100, "pause", lines_wait, 3);
  struct trig_data *t;
  struct event *ev;
  char cmd_buf[] = "pause";
  char arg_buf[] = "";

  /* Case 1: NPC schedules a wait, is marked DEAD before event_process() runs. */
  t = attach_trig_to_mob(&test_mob, r_wait);
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  ev = GET_TRIG_WAIT(t);
  TEST_ASSERT_NOT_NULL(ev);
  TEST_ASSERT_NOT_NULL(ev->func);
  TEST_ASSERT_EQUAL_INT(1, GET_TRIG_DEPTH(t));

  SET_BIT_AR(MOB_FLAGS(&test_mob), MOB_NOTDEADYET);
  recorded_cmd_count = 0;
  ev->func(ev->event_obj);
  free(ev);
  TEST_ASSERT_NULL(GET_TRIG_WAIT(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(1, GET_TRIG_DEPTH(t));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* Case 2: Connected PC schedules a wait, is marked PLR_NOTDEADYET, then returns. */
  REMOVE_BIT_AR(MOB_FLAGS(&test_actor), MOB_ISNPC);
  REMOVE_BIT_AR(PLR_FLAGS(&test_actor), PLR_NOTDEADYET);
  t = attach_trig_to_mob(&test_actor, r_wait);
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  ev = GET_TRIG_WAIT(t);
  TEST_ASSERT_NOT_NULL(ev);
  TEST_ASSERT_EQUAL_INT(1, GET_TRIG_DEPTH(t));

  SET_BIT_AR(PLR_FLAGS(&test_actor), PLR_NOTDEADYET);
  recorded_cmd_count = 0;
  ev->func(ev->event_obj);
  free(ev);
  TEST_ASSERT_NULL(GET_TRIG_WAIT(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* After menu re-entry, the player trigger can fire again. */
  REMOVE_BIT_AR(PLR_FLAGS(&test_actor), PLR_NOTDEADYET);
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  TEST_ASSERT_NOT_NULL(GET_TRIG_WAIT(t));

  /* Case 3: Wait outlives the extraction pulse; extract_char_final() cancels it
   * via clear_script_waits() so it neither leaks/sticks at the menu nor resumes
   * stale state if the player re-enters before expiry. */
  {
    int cancels_before = wait_events_cancelled;
    clear_script_waits(SCRIPT(&test_actor));
    TEST_ASSERT_EQUAL_INT(cancels_before + 1, wait_events_cancelled);
  }
  TEST_ASSERT_NULL(GET_TRIG_WAIT(t));
  TEST_ASSERT_NULL(GET_TRIG_VARS(t));
  TEST_ASSERT_EQUAL_INT(0, GET_TRIG_DEPTH(t));

  recorded_cmd_count = 0;
  TEST_ASSERT_EQUAL_INT(1, command_mtrigger(&test_actor, cmd_buf, arg_buf));
  TEST_ASSERT_NOT_NULL(GET_TRIG_WAIT(t));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);
}

/* In a multi-item give, if the first item's receive trigger purges the
 * recipient, subsequent receive_mtrigger() calls must return 0 (rejecting the
 * transfer in perform_give()) without running sibling triggers. */
static void test_receive_mtrigger_rejects_second_item_after_self_purge(void)
{
  static const char *const lines_purge[] = {
    "simulate_mpurge_self"
  };
  static const char *const lines_sibling[] = {
    "say sibling_should_not_run"
  };
  int r_recv1 = register_trig_proto(1025, "RecvPurge", MOB_TRIGGER,
                                    MTRIG_RECEIVE, 100, NULL, lines_purge, 1);
  int r_recv2 = register_trig_proto(1026, "RecvSibling", MOB_TRIGGER,
                                    MTRIG_RECEIVE, 100, NULL, lines_sibling, 1);
  struct obj_data second_obj;

  memset(&second_obj, 0, sizeof(second_obj));
  second_obj.item_number = NOTHING;
  second_obj.in_room = NOWHERE;
  second_obj.carried_by = &test_actor;
  test_obj.carried_by = &test_actor;

  attach_trig_to_mob(&test_mob, r_recv1);
  attach_trig_to_mob(&test_mob, r_recv2);

  /* First item triggers purge and rejects transfer. */
  recorded_cmd_count = 0;
  TEST_ASSERT_EQUAL_INT(0, receive_mtrigger(&test_mob, &test_actor, &test_obj));
  TEST_ASSERT_TRUE(DEAD(&test_mob));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("simulate_mpurge_self", recorded_cmds[0]);

  /* Second item must also be rejected without firing the sibling trigger. */
  recorded_cmd_count = 0;
  TEST_ASSERT_EQUAL_INT(0, receive_mtrigger(&test_mob, &test_actor, &second_obj));
  TEST_ASSERT_EQUAL_INT(0, recorded_cmd_count);

  /* Even with no scripts attached, a DEAD recipient rejects item transfer. */
  extract_script(&test_mob, MOB_TRIGGER);
  TEST_ASSERT_EQUAL_INT(0, receive_mtrigger(&test_mob, &test_actor, &second_obj));

  if (second_obj.script_id)
    remove_from_lookup_table(second_obj.script_id);
}

/* If the first room object's leave trigger purges and frees the next object in
 * room->contents, leave_otrigger() must skip the purged object without reading
 * freed memory and still run the surviving third object. */
static void test_leave_otrigger_skips_purged_successor_and_runs_survivor(void)
{
  static const char *const lines1[] = { "purge_other_obj" };
  static const char *const lines2[] = { "say purged_should_not_run" };
  static const char *const lines3[] = { "say survivor_ran" };
  int r1 = register_trig_proto(9100, "Leave1", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines1, 1);
  int r2 = register_trig_proto(9101, "Leave2", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines2, 1);
  int r3 = register_trig_proto(9102, "Leave3", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines3, 1);
  struct obj_data *obj3 = alloc_heap_obj("obj3", "obj3");
  struct obj_data *obj2 = alloc_heap_obj("obj2", "obj2");
  struct obj_data *obj1 = alloc_heap_obj("obj1", "obj1");

  /* room->contents order is obj1 -> obj2 -> obj3 -> &test_obj */
  attach_trig_to_obj(obj1, r1);
  attach_trig_to_obj(obj2, r2);
  attach_trig_to_obj(obj3, r3);
  leave_purge_target = obj2;

  TEST_ASSERT_EQUAL_INT(1, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("purge_other_obj", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say survivor_ran", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_INT(0, trig_index[r2]->number);
}

/* Objects moved to another room or removed from the room (IN_ROOM == NOWHERE)
 * by an earlier leave trigger must not fire for the original room. */
static void test_leave_otrigger_skips_moved_and_picked_up_objects(void)
{
  static const char *const lines1[] = { "move_and_pickup_objs" };
  static const char *const lines2[] = { "say moved_should_not_run" };
  static const char *const lines3[] = { "say picked_up_should_not_run" };
  int r1 = register_trig_proto(9110, "Mover", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines1, 1);
  int r2 = register_trig_proto(9111, "MovedObj", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines2, 1);
  int r3 = register_trig_proto(9112, "PickedUpObj", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines3, 1);
  struct obj_data *obj3 = alloc_heap_obj("obj3", "obj3");
  struct obj_data *obj2 = alloc_heap_obj("obj2", "obj2");
  struct obj_data *obj1 = alloc_heap_obj("obj1", "obj1");

  test_rooms[1].number = 8301;
  test_rooms[1].name = "Other Room";
  top_of_world = 1;

  attach_trig_to_obj(obj1, r1);
  attach_trig_to_obj(obj2, r2);
  attach_trig_to_obj(obj3, r3);
  leave_move_target = obj2;
  leave_pickup_target = obj3;

  TEST_ASSERT_EQUAL_INT(1, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(1, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("move_and_pickup_objs", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_INT(1, IN_ROOM(obj2));
  TEST_ASSERT_EQUAL_INT(NOWHERE, IN_ROOM(obj3));
}

/* A blocking return (0) from an earlier trigger is preserved even when it
 * purges the next object and a later object returns 1. */
static void test_leave_otrigger_preserves_blocking_return_across_purge(void)
{
  static const char *const lines1[] = { "purge_other_obj", "return 0" };
  static const char *const lines2[] = { "say purged_should_not_run" };
  static const char *const lines3[] = { "say third_ran", "return 1" };
  int r1 = register_trig_proto(9120, "BlockAndPurge", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines1, 2);
  int r2 = register_trig_proto(9121, "Purged", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines2, 1);
  int r3 = register_trig_proto(9122, "Third", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines3, 2);
  struct obj_data *obj3 = alloc_heap_obj("obj3", "obj3");
  struct obj_data *obj2 = alloc_heap_obj("obj2", "obj2");
  struct obj_data *obj1 = alloc_heap_obj("obj1", "obj1");

  attach_trig_to_obj(obj1, r1);
  attach_trig_to_obj(obj2, r2);
  attach_trig_to_obj(obj3, r3);
  leave_purge_target = obj2;

  TEST_ASSERT_EQUAL_INT(0, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("purge_other_obj", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say third_ran", recorded_cmds[1]);
}

/* An object already in room->contents with no script_id yet that receives an
 * OTRIG_LEAVE trigger from an earlier leave script still gets a chance to run
 * in the same pass because the snapshot assigns its UID via obj_script_id(). */
static void test_leave_otrigger_runs_newly_attached_trigger_on_existing_room_object(void)
{
  static const char *const lines1[] = { "attach_other_obj" };
  static const char *const lines2[] = { "say attached_ran", "return 0" };
  int r1 = register_trig_proto(9130, "Attacher", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines1, 1);
  int r2 = register_trig_proto(9131, "Attached", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines2, 2);
  struct obj_data *obj2 = alloc_heap_obj_raw("obj2", "obj2");
  struct obj_data *obj1 = alloc_heap_obj_raw("obj1", "obj1");

  attach_trig_to_obj(obj1, r1);
  leave_attach_target = obj2;
  leave_attach_rnum = r2;

  TEST_ASSERT_EQUAL_INT(0, obj2->script_id);
  TEST_ASSERT_EQUAL_INT(0, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_NOT_EQUAL(0, obj2->script_id);
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("attach_other_obj", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say attached_ran", recorded_cmds[1]);
}

/* Rooms with no OTRIG_LEAVE objects take the fast path without assigning
 * script IDs to mundane floor items. */
static void test_leave_otrigger_no_triggers_assigns_no_script_ids(void)
{
  struct obj_data *plain = alloc_heap_obj_raw("a plain rock", "rock");

  TEST_ASSERT_EQUAL_INT(0, plain->script_id);
  TEST_ASSERT_EQUAL_INT(1, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(0, plain->script_id);
}

/* If a nested script relocates or reindexes world[], objects still in the
 * source room (same vnum) must still run their leave triggers and preserve a
 * blocking return (0). */
static void test_leave_otrigger_survives_world_relocation(void)
{
  static struct room_data new_world[2];
  static const char *const lines1[] = { "relocate_world" };
  static const char *const lines2[] = { "say veto_after_reloc", "return 0" };
  int r1 = register_trig_proto(9140, "Relocator", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines1, 1);
  int r2 = register_trig_proto(9141, "VetoObj", OBJ_TRIGGER, OTRIG_LEAVE, 100, NULL, lines2, 2);
  struct obj_data *obj2 = alloc_heap_obj("obj2", "obj2");
  struct obj_data *obj1 = alloc_heap_obj("obj1", "obj1");

  memset(new_world, 0, sizeof(new_world));
  new_world[0].number = 8299;
  new_world[0].name = "Inserted Room";

  attach_trig_to_obj(obj1, r1);
  attach_trig_to_obj(obj2, r2);
  relocated_world = new_world;
  relocated_room_rnum = 1;

  TEST_ASSERT_EQUAL_INT(0, leave_otrigger(&test_rooms[0], &test_actor, 0));
  TEST_ASSERT_EQUAL_INT(2, recorded_cmd_count);
  TEST_ASSERT_EQUAL_STRING("relocate_world", recorded_cmds[0]);
  TEST_ASSERT_EQUAL_STRING("say veto_after_reloc", recorded_cmds[1]);
  TEST_ASSERT_EQUAL_INT(1, IN_ROOM(obj2));
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_self_detach_all_inside_if_block);
  RUN_TEST(test_self_detach_preserves_following_commands_and_return);
  RUN_TEST(test_self_detach_single_trigger_keeps_sibling);
  RUN_TEST(test_self_detach_all_followed_by_sc_commands_and_reattach);
  RUN_TEST(test_self_detach_followed_by_wait_does_not_schedule_event);
  RUN_TEST(test_greet_mtrigger_survives_detach_all);
  RUN_TEST(test_greet_mtrigger_skips_detached_successor);
  RUN_TEST(test_command_triggers_survive_self_detach_returning_zero);
  RUN_TEST(test_nested_script_detaching_outer_trigger);
  RUN_TEST(test_obj_timer_leave_and_owner_purged_paths);
  RUN_TEST(test_obj_consumed_during_dg_cast_and_command_unwinds_cleanly);
  RUN_TEST(test_attached_successor_runs_in_same_walk);
  RUN_TEST(test_cast_otrigger_purging_owner_skips_spell_effect);
  RUN_TEST(test_nested_child_opurge_does_not_abort_outer_obj_trigger);
  RUN_TEST(test_nested_entry_mpurge_stops_outer_mob_script);
  RUN_TEST(test_nested_other_mob_and_room_child_purge_do_not_abort_outer_script);
  RUN_TEST(test_nested_entry_mpurge_followed_by_enter_wtrigger_and_mob_cast_stop_mob);
  RUN_TEST(test_player_trigger_resets_after_quit_or_cast_death);
  RUN_TEST(test_self_purged_npc_skips_subsequent_triggers);
  RUN_TEST(test_leave_otrigger_skips_purged_successor_and_runs_survivor);
  RUN_TEST(test_leave_otrigger_skips_moved_and_picked_up_objects);
  RUN_TEST(test_leave_otrigger_preserves_blocking_return_across_purge);
  RUN_TEST(test_leave_otrigger_runs_newly_attached_trigger_on_existing_room_object);
  RUN_TEST(test_leave_otrigger_no_triggers_assigns_no_script_ids);
  RUN_TEST(test_leave_otrigger_survives_world_relocation);
  RUN_TEST(test_self_purged_npc_skips_sibling_triggers_and_memory_commands);
  RUN_TEST(test_all_other_mob_triggers_skip_dead_characters);
  RUN_TEST(test_wait_event_skips_dead_npc_and_resets_dead_player);
  RUN_TEST(test_receive_mtrigger_rejects_second_item_after_self_purge);
  return UNITY_END();
}
