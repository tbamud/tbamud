/**************************************************************************
*  File: zedit.c                                           Part of tbaMUD *
*  Usage: Oasis OLC - Zones and commands.                                 *
*                                                                         *
* Copyright 1996 Harvey Gilpin. 1997-2001 George Greer.                   *
**************************************************************************/

#include "conf.h"
#include "sysdep.h"
#include "structs.h"
#include "utils.h"
#include "comm.h"
#include "interpreter.h"
#include "db.h"
#include "constants.h"
#include "genolc.h"
#include "genzon.h"
#include "oasis.h"
#include "dg_scripts.h"

/* Nasty internal macros to clean up the code. */
#define MYCMD		(OLC_ZONE(d)->cmd[subcmd])
#define OLC_CMD(d)	(OLC_ZONE(d)->cmd[OLC_VAL(d)])
#define MAX_DUPLICATES 100

/* local functions */
static int start_change_command(struct descriptor_data *d, int pos);
static void zedit_new_zone(struct char_data *ch, zone_vnum vzone_num, room_vnum bottom, room_vnum top);
static bool zedit_save_internally(struct descriptor_data *d);
static int zedit_save_to_disk(int zone_num);
static void zedit_disp_menu(struct descriptor_data *d);
static void zedit_disp_comtype(struct descriptor_data *d);
static void zedit_disp_arg1(struct descriptor_data *d);
static void zedit_disp_arg2(struct descriptor_data *d);
static void zedit_disp_arg3(struct descriptor_data *d);

ACMD(do_oasis_zedit)
{
  int number = NOWHERE, save = 0, real_num;
  struct descriptor_data *d;
  char *stop;
  char sbot[MAX_STRING_LENGTH];
  char buf1[MAX_STRING_LENGTH];
  char buf2[MAX_STRING_LENGTH];
  room_vnum bottom, top;

  /* No building as a mob or while being forced. */
  if (IS_NPC(ch) || !ch->desc || STATE(ch->desc) != CON_PLAYING)
    return;

  /* Parse any arguments. */
  stop = one_argument(two_arguments(argument, buf1, buf2), sbot);

  /* If no argument was given, use the zone the builder is standing in. */
  if (!*buf1)
    number = GET_ROOM_VNUM(IN_ROOM(ch));
  else if (!isdigit(*buf1)) {
    if (str_cmp("save", buf1) == 0) {
      save = TRUE;

      if (is_number(buf2))
        number = atoidx(buf2);
      else if (GET_OLC_ZONE(ch) > 0) {
        zone_rnum zlok;

        if ((zlok = real_zone(GET_OLC_ZONE(ch))) == NOWHERE)
          number = NOWHERE;
        else
          /* The lookup below resolves this as a zone NUMBER, so that is what
           * the builder's assigned zone has to become here.  Handing it
           * genolc_zone_bottom()'s vnum made every argument-less save fail
           * with "Sorry, there is no zone for that number!". */
          number = zone_table[zlok].number;
      }

      if (number == NOWHERE) {
        send_to_char(ch, "Save which zone?\r\n");
        return;
      }
    } else if (GET_LEVEL(ch) >= LVL_IMPL) {
      if (str_cmp("new", buf1) || !stop || !*stop)
        send_to_char(ch, "Format: zedit new <zone number> <bottom-room> "
           "<upper-room>\r\n");
      else {
        if (atoi(stop) < 0 || atoi(sbot) < 0) {
          send_to_char(ch, "Zones cannot contain negative vnums.\r\n");
          return;
        }
        number = atoidx(buf2);
        if (number < 0)
          number = NOWHERE;
        bottom = atoidx(sbot);
        top = atoidx(stop);

        /* Setup the new zone (displays the menu to the builder). */
        zedit_new_zone(ch, number, bottom, top);
      }

      /* Done now, exit the function. */
      return;

    } else {
      send_to_char(ch, "Yikes!  Stop that, someone will get hurt!\r\n");
      return;
    }
  }

  /* If a numeric argument was given, retrieve it. */
  if (number == NOWHERE)
    number = atoidx(buf1);

  /* Check that nobody is currently editing this zone. */
  for (d = descriptor_list; d; d = d->next) {
    if (STATE(d) == CON_ZEDIT) {
      if (d->olc && OLC_NUM(d) == number) {
        send_to_char(ch, "That zone is currently being edited by %s.\r\n",
          PERS(d->character, ch));
        return;
      }
    }
  }

  /* Store the builder's descriptor in d. */
  d = ch->desc;

  /* Give the builder's descriptor an OLC structure. */
  if (d->olc) {
    mudlog(BRF, LVL_IMMORT, TRUE, "SYSERR: do_oasis_zedit: Player already "
      "had olc structure.");
    free(d->olc);
  }

  CREATE(d->olc, struct oasis_olc_data, 1);

  /* Find the zone. */
  OLC_ZNUM(d) = save ? real_zone(number) : real_zone_by_thing(number);
  if (OLC_ZNUM(d) == NOWHERE) {
    send_to_char(ch, "Sorry, there is no zone for that number!\r\n");

    /* Free the descriptor's OLC structure. */
    free(d->olc);
    d->olc = NULL;
    return;
  }

  /* Everyone but IMPLs can only edit zones they have been assigned. */
  if (!can_edit_zone(ch, OLC_ZNUM(d))) {
    send_cannot_edit(ch, zone_table[OLC_ZNUM(d)].number);
    /* Free the OLC structure. */
    free(d->olc);
    d->olc = NULL;
    return;
  }

  /* If we need to save, then save the zone. */
  if (save) {
    send_to_char(ch, "Saving all zone information for zone %d.\r\n",
      zone_table[OLC_ZNUM(d)].number);

    /* Save the zone information to the zone file. */
    if (save_zone(OLC_ZNUM(d)))
      mudlog(CMP, MAX(LVL_BUILDER, GET_INVIS_LEV(ch)), TRUE,
        "OLC: %s saves zone information for zone %d.", GET_NAME(ch),
        zone_table[OLC_ZNUM(d)].number);
    else {
      send_to_char(ch, "Unable to save zone information for zone %d. The "
        "changes are still in memory.\r\n", zone_table[OLC_ZNUM(d)].number);
      mudlog(BRF, MAX(LVL_BUILDER, GET_INVIS_LEV(ch)), TRUE,
        "SYSERR: OLC: %s failed to save zone information for zone %d.",
        GET_NAME(ch), zone_table[OLC_ZNUM(d)].number);
    }

    /* Free the descriptor's OLC structure. */
    free(d->olc);
    d->olc = NULL;
    return;
  }

  OLC_NUM(d) = number;

  if ((real_num = real_room(number)) == NOWHERE) {
    write_to_output(d, "That room does not exist.\r\n");

    /* Free the descriptor's OLC structure. */
    free(d->olc);
    d->olc = NULL;
    return;
  }

  zedit_setup(d, real_num);
  STATE(d) = CON_ZEDIT;

  act("$n starts using OLC.", TRUE, d->character, 0, 0, TO_ROOM);
  SET_BIT_AR(PLR_FLAGS(ch), PLR_WRITING);

  mudlog(CMP, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE, "OLC: %s starts editing zone %d allowed zone %d",
    GET_NAME(ch), zone_table[OLC_ZNUM(d)].number, GET_OLC_ZONE(ch));
}

/* Propagate live zone_table deletions (including mobile/object cascade
 * removals) into every open zedit draft for the same zone by matching the
 * stable cmd_id assigned when the draft was created. */
static void zedit_disable_draft_cmd_by_id(zone_rnum znum, unsigned long cmd_id)
{
  struct descriptor_data *dsc;
  int cmd_no;

  if (cmd_id == 0)
    return;

  for (dsc = descriptor_list; dsc; dsc = dsc->next) {
    int editing;

    if (!dsc->olc || STATE(dsc) != CON_ZEDIT ||
        OLC_ZNUM(dsc) != znum || !OLC_ZONE(dsc) || !OLC_ZONE(dsc)->cmd)
      continue;

    editing = zedit_is_editing_command(OLC_MODE(dsc));
    for (cmd_no = 0; OLC_ZONE(dsc)->cmd[cmd_no].command != 'S'; cmd_no++) {
      struct reset_com *cmd = &OLC_ZONE(dsc)->cmd[cmd_no];
      if (cmd->cmd_id == cmd_id && cmd->command != '*') {
        int on_cmd = (editing && cmd_no == OLC_VAL(dsc));
        zedit_disable_command(cmd);
        OLC(dsc)->zedit_hook_disabled++;
        if (on_cmd) {
          OLC_MODE(dsc) = ZEDIT_MAIN_MENU;
          write_to_output(dsc, "\r\nThat command was removed by a concurrent "
                               "deletion, so you are back at the zone menu "
                               "-- press return for it.\r\n");
        }
      }
    }
  }
}

/* Detach cmd_id from draft dependents of cmds[pos] before cmds[pos] is edited
 * or filled in as a newly inserted load row, so a subsequent delete cascade
 * for an old live load cannot wipe rows that now belong to the builder's
 * edited or inserted load. */
static void zedit_detach_mob_dependents(struct reset_com *cmds, int pos)
{
  int scan = pos + 1;
  int tmob_owner = TRUE;
  int tobj_owner = FALSE;
  int *del_containers = NULL, num_del = 0, cap_del = 0;

  for (; cmds[scan].command != 'S'; scan++) {
    char next_cmd = cmds[scan].command;

    if (next_cmd == 'M') {
      break;
    } else if (next_cmd == 'G' || next_cmd == 'E') {
      zone_rnum_list_add(&del_containers, &num_del, &cap_del, cmds[scan].arg1);
      cmds[scan].cmd_id = 0;
      tmob_owner = FALSE;
      tobj_owner = TRUE;
    } else if (next_cmd == 'P' && cmds[scan].if_flag &&
               zone_rnum_list_contains(del_containers, num_del,
                                       cmds[scan].arg3)) {
      zone_rnum_list_add(&del_containers, &num_del, &cap_del, cmds[scan].arg1);
      cmds[scan].cmd_id = 0;
      tmob_owner = FALSE;
      tobj_owner = TRUE;
    } else if ((next_cmd == 'T' || next_cmd == 'V') &&
               ((cmds[scan].arg1 == MOB_TRIGGER && tmob_owner) ||
                (cmds[scan].arg1 == OBJ_TRIGGER && tobj_owner))) {
      cmds[scan].cmd_id = 0;
    } else if (next_cmd == 'O' || next_cmd == 'P' ||
               next_cmd == 'D' || next_cmd == 'R') {
      tmob_owner = FALSE;
      tobj_owner = FALSE;
      num_del = 0;
    }
  }
  free(del_containers);
}

static void zedit_detach_obj_dependents(struct reset_com *cmds, int pos,
                                        int track_container, int container_rnum)
{
  int scan = pos + 1;
  int *del_containers = NULL, num_del = 0, cap_del = 0;

  if (track_container)
    zone_rnum_list_add(&del_containers, &num_del, &cap_del, container_rnum);

  for (; cmds[scan].command != 'S'; scan++) {
    char next_cmd = cmds[scan].command;

    if (next_cmd == 'T' || next_cmd == 'V') {
      if (cmds[scan].arg1 == OBJ_TRIGGER)
        cmds[scan].cmd_id = 0;
    } else if (next_cmd == 'P' && cmds[scan].if_flag &&
               zone_rnum_list_contains(del_containers, num_del,
                                       cmds[scan].arg3)) {
      zone_rnum_list_add(&del_containers, &num_del, &cap_del, cmds[scan].arg1);
      cmds[scan].cmd_id = 0;
    } else if (next_cmd == '*') {
      continue;
    } else {
      break;
    }
  }
  free(del_containers);
}

/* Detach cmd_id from dependents when a row's command type changes (including
 * newly inserted 'N' rows becoming a load).  For an existing 'O' row, detach
 * only immediate OBJ_TRIGGER T/V rather than P(* -> old_obj) chains, because
 * those P rows still name old_obj in arg3 and must stay reconciled if old_obj
 * is deleted live. */
static void zedit_detach_on_type_change(struct descriptor_data *d, char new_cmd)
{
  struct reset_com *cmds = OLC_ZONE(d)->cmd;
  int pos = OLC_VAL(d);
  char old_cmd = OLC(d)->zedit_edit_cmd;
  int had_id = (OLC(d)->zedit_edit_id != 0);

  if (had_id) {
    if (old_cmd == 'M') {
      zedit_detach_mob_dependents(cmds, pos);
    } else if (old_cmd == 'G' || old_cmd == 'E' || old_cmd == 'P') {
      obj_rnum old_obj = real_object(OLC(d)->zedit_edit_arg1_vnum);
      zedit_detach_obj_dependents(cmds, pos, old_obj != NOTHING, old_obj);
    } else if (old_cmd == 'O') {
      zedit_detach_obj_dependents(cmds, pos, FALSE, NOTHING);
    }
  }

  if (new_cmd == 'M' && !(had_id && old_cmd == 'M'))
    zedit_detach_mob_dependents(cmds, pos);
  else if ((new_cmd == 'O' || new_cmd == 'G' ||
            new_cmd == 'E' || new_cmd == 'P') &&
           !(had_id && (old_cmd == 'O' || old_cmd == 'G' ||
                        old_cmd == 'E' || old_cmd == 'P')))
    zedit_detach_obj_dependents(cmds, pos, FALSE, NOTHING);
}

/* Detach cmd_id from draft dependents whose owner changes when cmds[pos] is
 * deleted in ZEDIT_DELETE_ENTRY.  For 'O', detach only immediate OBJ_TRIGGER
 * T/V so following P(* -> old_obj) chains stay reconciled if old_obj is later
 * deleted live. */
static void zedit_detach_deleted_row_dependents(struct reset_com *cmds, int pos)
{
  char old_cmd = cmds[pos].command;

  if (old_cmd == 'M')
    zedit_detach_mob_dependents(cmds, pos);
  else if (old_cmd == 'G' || old_cmd == 'E' || old_cmd == 'P')
    zedit_detach_obj_dependents(cmds, pos, TRUE, cmds[pos].arg1);
  else if (old_cmd == 'O')
    zedit_detach_obj_dependents(cmds, pos, FALSE, NOTHING);
}

static int zedit_cmd_id_claimed_by_other_draft(struct descriptor_data *self,
                                               zone_rnum znum,
                                               unsigned long cmd_id)
{
  struct descriptor_data *dsc;
  int i;

  if (cmd_id == 0)
    return FALSE;

  for (dsc = descriptor_list; dsc; dsc = dsc->next) {
    if (dsc == self || !dsc->olc || STATE(dsc) != CON_ZEDIT ||
        OLC_ZNUM(dsc) != znum || !OLC(dsc)->zedit_orig_ids)
      continue;
    for (i = 0; i < OLC(dsc)->zedit_num_orig_ids; i++) {
      if (OLC(dsc)->zedit_orig_ids[i] == cmd_id)
        return TRUE;
    }
  }
  return FALSE;
}

void zedit_setup(struct descriptor_data *d, int room_num)
{
  struct zone_data *zone;
  struct zone_room_group_state st;
  int subcmd = 0, count = 0, cap_orig = 0, i;

  genzon_on_live_cmd_deleted = zedit_disable_draft_cmd_by_id;

  /* Allocate one scratch zone structure. */
  CREATE(zone, struct zone_data, 1);

  /* Copy all the zone header information over. */
  zone->name = strdup(zone_table[OLC_ZNUM(d)].name);
  if (zone_table[OLC_ZNUM(d)].builders)
    zone->builders = strdup(zone_table[OLC_ZNUM(d)].builders);
  zone->lifespan = zone_table[OLC_ZNUM(d)].lifespan;
  zone->bot = zone_table[OLC_ZNUM(d)].bot;
  zone->top = zone_table[OLC_ZNUM(d)].top;
  zone->reset_mode = zone_table[OLC_ZNUM(d)].reset_mode;
  /* The remaining fields are used as a 'has been modified' flag */
  zone->number = 0;	/* Header information has changed.	*/
  zone->age = 0;	/* The commands have changed.		*/

  for (i=0; i<ZN_ARRAY_MAX; i++)
    zone->zone_flags[(i)] = zone_table[OLC_ZNUM(d)].zone_flags[(i)];

  zone->min_level = zone_table[OLC_ZNUM(d)].min_level;
  zone->max_level = zone_table[OLC_ZNUM(d)].max_level;

  /* Start the reset command list with a terminator. */
  CREATE(zone->cmd, struct reset_com, 1);
  zone->cmd[0].command = 'S';

  free(OLC(d)->zedit_orig_ids);
  OLC(d)->zedit_orig_ids = NULL;
  OLC(d)->zedit_num_orig_ids = 0;
  OLC(d)->zedit_has_orig_ids = TRUE;
  OLC(d)->zedit_hook_disabled = 0;

  /* Add all entries in zone_table that relate to this room, using the shared
   * room-ownership classifier and ensuring every live command carries a
   * stable cmd_id so concurrent delete cascades reconcile the draft and
   * saving removes the exact live rows originally loaded. */
  zone_room_group_init(&st);
  while (ZCMD(OLC_ZNUM(d), subcmd).command != 'S') {
    room_rnum owner = zone_room_group_step(&st, &ZCMD(OLC_ZNUM(d), subcmd));

    if (owner == (room_rnum)room_num &&
        !zedit_cmd_id_claimed_by_other_draft(d, OLC_ZNUM(d),
                                             ZCMD(OLC_ZNUM(d), subcmd).cmd_id)) {
      struct reset_com entry;

      if (ZCMD(OLC_ZNUM(d), subcmd).cmd_id == 0)
        ZCMD(OLC_ZNUM(d), subcmd).cmd_id = genzon_next_cmd_id();
      entry = ZCMD(OLC_ZNUM(d), subcmd);
      entry.orig_cmd = '\0';
      entry.orig_cmd_id = entry.cmd_id;
      add_cmd_to_list(&(zone->cmd), &entry, count);
      if (OLC(d)->zedit_num_orig_ids >= cap_orig) {
        cap_orig = cap_orig ? cap_orig * 2 : 16;
        RECREATE(OLC(d)->zedit_orig_ids, unsigned long, cap_orig);
      }
      OLC(d)->zedit_orig_ids[OLC(d)->zedit_num_orig_ids++] = entry.cmd_id;
      count++;
    }
    subcmd++;
  }
  zone_room_group_free(&st);

  OLC_ZONE(d) = zone;
  /*
   * Display main menu.
   */
  zedit_disp_menu(d);
}

/* Create a new zone. */
static void zedit_new_zone(struct char_data *ch, zone_vnum vzone_num, room_vnum bottom, room_vnum top)
{
  int result;
  const char *error;
  struct descriptor_data *dsc;

  if ((result = create_new_zone(vzone_num, bottom, top, &error)) == NOWHERE) {
    write_to_output(ch->desc, "%s", error);
    return;
  }

  for (dsc = descriptor_list; dsc; dsc = dsc->next) {
    switch (STATE(dsc)) {
      case CON_REDIT:
        OLC_ROOM(dsc)->zone += (OLC_ZNUM(dsc) >= result);
        /* Fall through. */
      case CON_ZEDIT:
      case CON_MEDIT:
      case CON_SEDIT:
      case CON_OEDIT:
      case CON_TRIGEDIT:
      case CON_QEDIT:
        OLC_ZNUM(dsc) += (OLC_ZNUM(dsc) >= result);
        break;
      default:
        break;
    }
  }

  mudlog(BRF, MAX(LVL_BUILDER, GET_INVIS_LEV(ch)), TRUE, "OLC: %s creates new zone #%d", GET_NAME(ch), vzone_num);

  /* create_new_zone() has written the zone's seven files and indexed them
   * before this runs, so what fails here is a rewrite of the .zon it just
   * wrote.  Whether that first copy is good is not something this can say:
   * create_new_zone() does not check its own writes, and its index
   * installs answer nothing. */
  if (zedit_save_to_disk(result))
    write_to_output(ch->desc, "Zone created successfully.\r\n");
  else
    write_to_output(ch->desc, "Zone created. The zone file could not be "
                              "written; see the syslog.\r\n");
}

enum zedit_replay_state {
  ZEDIT_STATE_NO = 0,
  ZEDIT_STATE_YES,
  ZEDIT_STATE_MAYBE
};

struct zedit_loaded_obj {
  int rnum;
  int parent;
  bool on_floor;
  bool alive;
  bool uncertain;
};

struct zedit_loaded_mob {
  int rnum;
  bool uncertain;
};

static enum zedit_replay_state
zedit_state_set(enum zedit_replay_state cur, enum zedit_replay_state val)
{
  if (cur == ZEDIT_STATE_YES || val == ZEDIT_STATE_YES)
    return ZEDIT_STATE_YES;
  return (cur == ZEDIT_STATE_MAYBE || val == ZEDIT_STATE_MAYBE)
           ? ZEDIT_STATE_MAYBE : ZEDIT_STATE_NO;
}

static enum zedit_replay_state
zedit_state_clear(enum zedit_replay_state cur, bool maybe_cond)
{
  if (!maybe_cond || cur == ZEDIT_STATE_NO)
    return ZEDIT_STATE_NO;
  return ZEDIT_STATE_MAYBE;
}

static void zedit_count_live_objs(const struct zedit_loaded_obj *objs,
                                  int num_objs, int rnum,
                                  int *min_live, int *max_live)
{
  int i;

  *min_live = 0;
  *max_live = 0;
  for (i = 0; i < num_objs; i++) {
    if (objs[i].alive && objs[i].rnum == rnum) {
      (*max_live)++;
      if (!objs[i].uncertain)
        (*min_live)++;
    }
  }
}

static void zedit_record_obj(struct zedit_loaded_obj *objs, int *num_objs,
                             int rnum, int parent, bool on_floor,
                             bool uncertain)
{
  objs[*num_objs].rnum = rnum;
  objs[*num_objs].parent = parent;
  objs[*num_objs].on_floor = on_floor;
  objs[*num_objs].alive = TRUE;
  objs[*num_objs].uncertain = uncertain;
  (*num_objs)++;
}

/* Inspect the first count saved commands in cmds (which hold exactly this
 * room's already-saved commands, because remove_room_zone_commands() strips
 * the room first and zedit_save_internally() re-inserts at pos++ from 0)
 * and report whether obj_rnum is currently loaded in this room.
 *
 * This replay models a cold-boot (empty-world) pass of this room's commands:
 * it only adds preservation on top of zedit_save_internally()'s objloaded
 * rule and never vetoes a P that objloaded already accepts (since
 * get_obj_num() searches the entire world and containers may exist in other
 * rooms).  When a preceding P targets a container not definitely loaded in
 * this room, uncertainty propagates through last_cmd, has_mob, tmob, tobj,
 * and dependent loads so a conditional R gated on indeterminate state never
 * conclusively removes a floor container. */
static bool
zedit_room_loads_object(const struct reset_com *cmds, int count, int obj_rnum)
{
  struct zedit_loaded_obj *objs;
  struct zedit_loaded_mob *mobs;
  int i, j, k, num_objs = 0, num_mobs = 0;
  enum zedit_replay_state last_cmd = ZEDIT_STATE_NO;
  enum zedit_replay_state has_mob = ZEDIT_STATE_NO;
  enum zedit_replay_state tmob = ZEDIT_STATE_NO;
  enum zedit_replay_state tobj = ZEDIT_STATE_NO;

  if (obj_rnum == NOTHING || count <= 0)
    return FALSE;

  CREATE(objs, struct zedit_loaded_obj, count);
  CREATE(mobs, struct zedit_loaded_mob, count);

  for (i = 0; i < count; i++) {
    bool maybe_cond = FALSE;
    enum zedit_replay_state next_ok;

    if (cmds[i].if_flag) {
      if (last_cmd == ZEDIT_STATE_NO)
        continue;
      if (last_cmd == ZEDIT_STATE_MAYBE)
        maybe_cond = TRUE;
    }
    next_ok = maybe_cond ? ZEDIT_STATE_MAYBE : ZEDIT_STATE_YES;

    switch (cmds[i].command) {
    case '*':
      last_cmd = ZEDIT_STATE_NO;
      break;
    case 'M':
      {
        int min_mobs = 0, max_mobs = 0;
        for (j = 0; j < num_mobs; j++) {
          if (mobs[j].rnum == cmds[i].arg1) {
            max_mobs++;
            if (!mobs[j].uncertain)
              min_mobs++;
          }
        }
        if (min_mobs < cmds[i].arg2) {
          bool uncertain = maybe_cond || (max_mobs >= cmds[i].arg2);
          enum zedit_replay_state res = uncertain ? ZEDIT_STATE_MAYBE : ZEDIT_STATE_YES;
          mobs[num_mobs].rnum = cmds[i].arg1;
          mobs[num_mobs].uncertain = uncertain;
          num_mobs++;
          has_mob = zedit_state_set(has_mob, res);
          tmob = zedit_state_set(tmob, res);
          last_cmd = res;
        } else {
          last_cmd = ZEDIT_STATE_NO;
        }
        tobj = zedit_state_clear(tobj, maybe_cond);
      }
      break;
    case 'O':
      {
        int min_objs, max_objs;
        zedit_count_live_objs(objs, num_objs, cmds[i].arg1, &min_objs, &max_objs);
        if (min_objs < cmds[i].arg2) {
          bool uncertain = maybe_cond || (max_objs >= cmds[i].arg2);
          enum zedit_replay_state res = uncertain ? ZEDIT_STATE_MAYBE : ZEDIT_STATE_YES;
          zedit_record_obj(objs, &num_objs, cmds[i].arg1, -1, TRUE, uncertain);
          tobj = zedit_state_set(tobj, res);
          last_cmd = res;
        } else {
          last_cmd = ZEDIT_STATE_NO;
        }
        tmob = zedit_state_clear(tmob, maybe_cond);
      }
      break;
    case 'G':
      if (has_mob == ZEDIT_STATE_NO) {
        last_cmd = ZEDIT_STATE_NO;
        break;
      }
      {
        int min_objs, max_objs;
        zedit_count_live_objs(objs, num_objs, cmds[i].arg1, &min_objs, &max_objs);
        if (min_objs < cmds[i].arg2) {
          bool uncertain = maybe_cond || (has_mob == ZEDIT_STATE_MAYBE) ||
                           (max_objs >= cmds[i].arg2);
          enum zedit_replay_state res = uncertain ? ZEDIT_STATE_MAYBE : ZEDIT_STATE_YES;
          zedit_record_obj(objs, &num_objs, cmds[i].arg1, -1, FALSE, uncertain);
          tobj = zedit_state_set(tobj, res);
          last_cmd = res;
        } else {
          last_cmd = ZEDIT_STATE_NO;
        }
        tmob = zedit_state_clear(tmob, maybe_cond || has_mob == ZEDIT_STATE_MAYBE);
      }
      break;
    case 'E':
      if (has_mob == ZEDIT_STATE_NO) {
        last_cmd = ZEDIT_STATE_NO;
        break;
      }
      {
        int min_objs, max_objs;
        zedit_count_live_objs(objs, num_objs, cmds[i].arg1, &min_objs, &max_objs);
        if (min_objs < cmds[i].arg2) {
          if (cmds[i].arg3 >= 0 && cmds[i].arg3 < NUM_WEARS) {
            bool uncertain = maybe_cond || (has_mob == ZEDIT_STATE_MAYBE) ||
                             (max_objs >= cmds[i].arg2);
            enum zedit_replay_state res = uncertain ? ZEDIT_STATE_MAYBE : ZEDIT_STATE_YES;
            zedit_record_obj(objs, &num_objs, cmds[i].arg1, -1, FALSE, uncertain);
            tobj = zedit_state_set(tobj, res);
            last_cmd = res;
          } else {
            last_cmd = ZEDIT_STATE_NO;
          }
        } else {
          last_cmd = ZEDIT_STATE_NO;
        }
        tmob = zedit_state_clear(tmob, maybe_cond || has_mob == ZEDIT_STATE_MAYBE);
      }
      break;
    case 'P':
      {
        int min_objs, max_objs;
        zedit_count_live_objs(objs, num_objs, cmds[i].arg1, &min_objs, &max_objs);
        if (min_objs < cmds[i].arg2) {
          int parent = -1;
          bool has_definite_parent = FALSE;
          bool parent_ambiguous = FALSE;
          bool uncertain;
          enum zedit_replay_state res;
          /* read_object() prepends to object_list, so get_obj_num() finds the
           * newest matching container.  If that newest match is uncertain,
           * leave parent as -1 so R on an outer container cannot falsely
           * cascade-kill an object that may land in an older definite copy. */
          for (j = num_objs - 1; j >= 0; j--) {
            if (objs[j].alive && objs[j].rnum == cmds[i].arg3) {
              if (!objs[j].uncertain) {
                if (!parent_ambiguous)
                  parent = j;
                has_definite_parent = TRUE;
                break;
              }
              parent_ambiguous = TRUE;
            }
          }
          /* If no definite container was loaded in this room, the target may
           * exist in another room (succeeds) or be absent (ZONE_ERROR).  Keep
           * the object recorded as uncertain so chained P commands still work
           * while last_cmd stays ZEDIT_STATE_MAYBE.  In reset_zone(), a
           * missing target breaks out before tmob = NULL. */
          uncertain = maybe_cond || !has_definite_parent || (max_objs >= cmds[i].arg2);
          res = uncertain ? ZEDIT_STATE_MAYBE : ZEDIT_STATE_YES;
          zedit_record_obj(objs, &num_objs, cmds[i].arg1, parent, FALSE, uncertain);
          tobj = zedit_state_set(tobj, res);
          last_cmd = res;
          tmob = zedit_state_clear(tmob, maybe_cond || !has_definite_parent);
        } else {
          last_cmd = ZEDIT_STATE_NO;
          tmob = zedit_state_clear(tmob, maybe_cond);
        }
      }
      break;
    case 'R':
      /* obj_to_room() appends to world[room].contents, so R removes the
       * oldest matching floor load in this room, and extract_obj()
       * recursively extracts any objects nested inside it.  When R is
       * gated on an indeterminate last_cmd (or its oldest matching floor
       * load is itself uncertain), skip removal rather than risking a false
       * ZEDIT_OBJ_REMOVED drop. */
      if (!maybe_cond) {
        for (j = 0; j < num_objs; j++) {
          if (objs[j].alive && objs[j].on_floor && objs[j].rnum == cmds[i].arg2) {
            if (!objs[j].uncertain) {
              objs[j].alive = FALSE;
              for (k = j + 1; k < num_objs; k++) {
                if (objs[k].alive && objs[k].parent >= 0 && !objs[objs[k].parent].alive)
                  objs[k].alive = FALSE;
              }
            }
            break;
          }
        }
      }
      tmob = zedit_state_clear(tmob, maybe_cond);
      tobj = zedit_state_clear(tobj, maybe_cond);
      last_cmd = next_ok;
      break;
    case 'D':
      tmob = zedit_state_clear(tmob, maybe_cond);
      tobj = zedit_state_clear(tobj, maybe_cond);
      last_cmd = next_ok;
      break;
    case 'T':
    case 'V':
      /* Match reset_zone(): T/V only set last_cmd = 1 when their target exists
       * (tmob/tobj for mob/obj triggers, or a valid room for WLD_TRIGGER);
       * otherwise last_cmd is left unchanged. */
      if (cmds[i].arg1 == MOB_TRIGGER) {
        if (tmob == ZEDIT_STATE_YES)
          last_cmd = next_ok;
        else if (tmob == ZEDIT_STATE_MAYBE && last_cmd == ZEDIT_STATE_NO)
          last_cmd = ZEDIT_STATE_MAYBE;
      } else if (cmds[i].arg1 == OBJ_TRIGGER) {
        if (tobj == ZEDIT_STATE_YES)
          last_cmd = next_ok;
        else if (tobj == ZEDIT_STATE_MAYBE && last_cmd == ZEDIT_STATE_NO)
          last_cmd = ZEDIT_STATE_MAYBE;
      } else if (cmds[i].arg1 == WLD_TRIGGER) {
        if (cmds[i].arg3 != NOWHERE && cmds[i].arg3 <= top_of_world)
          last_cmd = next_ok;
        else
          last_cmd = ZEDIT_STATE_NO;
      }
      break;
    default:
      last_cmd = ZEDIT_STATE_NO;
      break;
    }
  }

  for (i = 0; i < num_objs; i++) {
    if (objs[i].alive && objs[i].rnum == obj_rnum) {
      free(mobs);
      free(objs);
      return TRUE;
    }
  }

  free(mobs);
  free(objs);
  return FALSE;
}

static int zedit_cmd_is_in_saved(unsigned long cmd_id,
                                 const struct reset_com *saved,
                                 int start_k, int num_saved)
{
  int k;

  if (cmd_id == 0)
    return FALSE;

  for (k = start_k; k < num_saved; k++) {
    if (saved[k].orig_cmd_id == cmd_id)
      return TRUE;
  }
  return FALSE;
}

/* Return TRUE if advancing an unconditional insert past foreign row f would
 * change which mob, trigger target, or container entry binds to at reset. */
static bool zedit_uncond_insert_blocked_by_foreign(const struct reset_com *entry,
                                                   const struct reset_com *f)
{
  switch (entry->command) {
  case 'G':
  case 'E':
    return (f->command == 'M');
  case 'P':
    if ((f->command == 'O' || f->command == 'G' ||
         f->command == 'E' || f->command == 'P') &&
        f->arg1 == entry->arg3)
      return TRUE;
    if (f->command == 'R' && f->arg2 == entry->arg3)
      return TRUE;
    return FALSE;
  case 'T':
  case 'V':
    if ((entry->arg1 == MOB_TRIGGER || entry->arg1 == OBJ_TRIGGER) &&
        (f->command == 'M' || f->command == 'O' || f->command == 'G' ||
         f->command == 'E' || f->command == 'P' || f->command == 'D' ||
         f->command == 'R'))
      return TRUE;
    return FALSE;
  default:
    return FALSE;
  }
}

/* Return TRUE if placing entry directly before a foreign if_flag == 1 row
 * could alter that foreign row's last_cmd outcome.  Validated conditional
 * T/V/D/R keep last_cmd == 1 whenever they execute and are skipped when
 * last_cmd == 0; unconditional rows and fallible loads (M/O/G/E/P) can alter
 * last_cmd. */
static bool zedit_insert_changes_last_cmd(const struct reset_com *entry)
{
  if (!entry->if_flag)
    return TRUE;
  if (entry->command == 'T' || entry->command == 'V' ||
      entry->command == 'D' || entry->command == 'R')
    return FALSE;
  return TRUE;
}

/* Trace whether inserting or creating an 'M' command immediately before
 * cmds[start_idx] can leave its mob register live at any downstream foreign
 * G/E command (including across conditional or cap-fallible M barriers).
 * Returns the first conflicting foreign index, or -1 if safe. */
static int zedit_find_mob_register_conflict(const struct reset_com *cmds,
                                            const unsigned char *is_foreign,
                                            int start_idx)
{
  bool mob_last1 = TRUE, mob_last0 = FALSE;
  int j;

  for (j = start_idx; cmds[j].command != 'S' && (mob_last1 || mob_last0); j++) {
    char c = cmds[j].command;
    bool runs = cmds[j].if_flag ? mob_last1 : (mob_last1 || mob_last0);

    if (is_foreign[j] && (c == 'G' || c == 'E') && runs)
      return j;

    if (c == 'M') {
      /* On success M overwrites mob; on cap failure or skip mob is preserved
       * and last_cmd is 0. */
      mob_last0 = mob_last1 || mob_last0;
      mob_last1 = FALSE;
    } else if (c == '*') {
      mob_last0 = mob_last1 || mob_last0;
      mob_last1 = FALSE;
    } else if (c == 'O' || c == 'G' || c == 'E' || c == 'P') {
      bool next1 = FALSE, next0 = FALSE;
      if (cmds[j].if_flag && mob_last0)
        next0 = TRUE;
      if (runs) {
        bool wear_ok = (c != 'E' ||
                        (cmds[j].arg3 >= 0 && cmds[j].arg3 < NUM_WEARS));
        if (cmds[j].arg2 > 0 && wear_ok)
          next1 = TRUE;
        next0 = TRUE;
      }
      mob_last1 = next1;
      mob_last0 = next0;
    } else if (c == 'D' || c == 'R') {
      if (!cmds[j].if_flag) {
        mob_last1 = mob_last1 || mob_last0;
        mob_last0 = FALSE;
      }
    } else if (c == 'T' || c == 'V') {
      if (!cmds[j].if_flag) {
        mob_last1 = mob_last1 || mob_last0;
        if (cmds[j].arg1 == WLD_TRIGGER)
          mob_last0 = FALSE;
      }
    }
  }
  return -1;
}

/* Compute the initial (tmob_1, tmob_0, tobj_1, tobj_0) register perturbations
 * produced by executing entry in reset_zone(). */
static void zedit_entry_trig_perturb(const struct reset_com *entry,
                                     bool *tmob_1, bool *tmob_0,
                                     bool *tobj_1, bool *tobj_0)
{
  char c = entry->command;

  *tmob_1 = *tmob_0 = *tobj_1 = *tobj_0 = FALSE;
  if (c == 'M') {
    *tmob_1 = (entry->arg2 > 0);
    *tobj_1 = (entry->arg2 > 0);
    *tobj_0 = TRUE;
  } else if (c == 'O' || c == 'G' || c == 'E' || c == 'P') {
    *tmob_1 = (entry->arg2 > 0);
    *tmob_0 = TRUE;
    *tobj_1 = (entry->arg2 > 0);
  } else if (c == 'D' || c == 'R') {
    *tmob_1 = TRUE;
    *tobj_1 = TRUE;
  }
}

/* Trace whether perturbing tmob/tobj immediately before cmds[start_idx] can
 * reach any downstream foreign MOB_TRIGGER/OBJ_TRIGGER T/V command (treating
 * only unconditional barriers as guaranteed clears).  Returns the first
 * conflicting foreign index, or -1 if safe. */
static int zedit_find_trig_register_conflict(const struct reset_com *cmds,
                                             const unsigned char *is_foreign,
                                             int start_idx,
                                             bool tmob_1, bool tmob_0,
                                             bool tobj_1, bool tobj_0)
{
  int j;

  for (j = start_idx;
       cmds[j].command != 'S' && (tmob_1 || tmob_0 || tobj_1 || tobj_0);
       j++) {
    char c = cmds[j].command;
    bool tmob_runs = cmds[j].if_flag ? tmob_1 : (tmob_1 || tmob_0);
    bool tobj_runs = cmds[j].if_flag ? tobj_1 : (tobj_1 || tobj_0);

    if (c == 'T' || c == 'V') {
      if (is_foreign[j] &&
          ((cmds[j].arg1 == MOB_TRIGGER && tmob_runs) ||
           (cmds[j].arg1 == OBJ_TRIGGER && tobj_runs)))
        return j;
      if (!cmds[j].if_flag) {
        tmob_1 = tmob_runs;
        tobj_1 = tobj_runs;
        if (cmds[j].arg1 == WLD_TRIGGER) {
          tmob_0 = FALSE;
          tobj_0 = FALSE;
        }
      }
    } else if (c == '*') {
      tmob_0 = tmob_1 || tmob_0;
      tmob_1 = FALSE;
      tobj_0 = tobj_1 || tobj_0;
      tobj_1 = FALSE;
    } else if (c == 'M') {
      tmob_0 = tmob_1 || tmob_0;
      tmob_1 = FALSE;
      tobj_1 = FALSE;
      if (!cmds[j].if_flag)
        tobj_0 = FALSE;
    } else if (c == 'O' || c == 'G' || c == 'E' || c == 'P') {
      tmob_1 = FALSE;
      if (c == 'O' && !cmds[j].if_flag)
        tmob_0 = FALSE;
      tobj_0 = tobj_1 || tobj_0;
      tobj_1 = FALSE;
    } else if (c == 'D' || c == 'R') {
      tmob_1 = FALSE;
      tobj_1 = FALSE;
      if (!cmds[j].if_flag) {
        tmob_0 = FALSE;
        tobj_0 = FALSE;
      }
    } else {
      break;
    }
  }
  return -1;
}

/* First foreign row in the contiguous if_flag == 1 run starting at
 * cmds[start], or -1.  Each row of that run executes only if the row before
 * start and every earlier row of the run succeeded.  An unconditional row
 * placed before start (or an edit altering gating before the run) can affect
 * every row in the run, so whole_run walks all of them; otherwise only
 * cmds[start] is checked. */
static int zedit_first_foreign_in_chain(const struct reset_com *cmds,
                                        const unsigned char *is_foreign,
                                        int start, bool whole_run)
{
  int i;

  for (i = start; cmds[i].command != 'S' && cmds[i].if_flag; i++) {
    if (is_foreign[i])
      return i;
    if (!whole_run)
      break;
  }
  return -1;
}

/* Choose an insertion index in cmds[] for saved[k] (when it has no surviving
 * live slot), checking that placement neither splits a foreign if_flag chain
 * nor clobbers mob/tmob/tobj state read by a later foreign command.
 * Returns the target index (>= 0), or -1 on conflict with *out_conflict_idx
 * set to the conflicting foreign row index in cmds[]. */
static int zedit_resolve_insert_pos(const struct reset_com *cmds,
                                    const unsigned char *is_foreign,
                                    const struct reset_com *saved,
                                    int num_saved, int k, int last_live_pos,
                                    int *out_conflict_idx,
                                    bool *out_uncond_chain)
{
  const struct reset_com *entry = &saved[k];
  int ins_pos = last_live_pos + 1;
  int base_pos;
  int conflict;

  if (out_conflict_idx)
    *out_conflict_idx = -1;
  if (out_uncond_chain)
    *out_uncond_chain = FALSE;

  /* If inserting before any previous draft row, prefer the slot right
   * before the next surviving draft row (when it is unconditional) rather
   * than scattering the row to index 0 of the zone.  Keep scanning past
   * rows whose orig_cmd_id was concurrently deleted from live cmds[]. */
  if (last_live_pos < 0) {
    int next_k;
    for (next_k = k + 1; next_k < num_saved; next_k++) {
      if (saved[next_k].orig_cmd_id != 0) {
        int live_idx, found = FALSE;
        for (live_idx = 0; cmds[live_idx].command != 'S'; live_idx++) {
          if (cmds[live_idx].cmd_id == saved[next_k].orig_cmd_id) {
            found = TRUE;
            if (!cmds[live_idx].if_flag)
              ins_pos = live_idx;
            break;
          }
        }
        if (found)
          break;
      }
    }
  }

  /* An unconditional new row must not split a foreign conditional chain
   * hanging off the previous live command; advance past consecutive foreign
   * if_flag == 1 rows unless doing so would clobber entry's own registers. */
  base_pos = ins_pos;
  if (!entry->if_flag) {
    while (cmds[ins_pos].command != 'S' &&
           cmds[ins_pos].if_flag &&
           is_foreign[ins_pos]) {
      if (zedit_uncond_insert_blocked_by_foreign(entry, &cmds[ins_pos]))
        break;
      ins_pos++;
    }
  }

  /* 1. last_cmd conflict: entry cannot land before a foreign if_flag == 1 row
   *    if entry can change last_cmd.  An unconditional insert can flip
   *    last_cmd from 0 to 1, letting any later foreign row in the contiguous
   *    if_flag == 1 run execute without its anchor, so walk the whole run. */
  if (zedit_insert_changes_last_cmd(entry) &&
      (conflict = zedit_first_foreign_in_chain(cmds, is_foreign, ins_pos,
                                               !entry->if_flag)) >= 0) {
    if (out_conflict_idx)
      *out_conflict_idx = conflict;
    if (out_uncond_chain && !entry->if_flag && conflict > ins_pos &&
        ins_pos == base_pos && entry->command != 'M') {
      bool tmob_1, tmob_0, tobj_1, tobj_0;
      zedit_entry_trig_perturb(entry, &tmob_1, &tmob_0, &tobj_1, &tobj_0);
      if (zedit_find_trig_register_conflict(cmds, is_foreign, ins_pos,
                                            tmob_1, tmob_0,
                                            tobj_1, tobj_0) < 0)
        *out_uncond_chain = TRUE;
    }
    return -1;
  }

  /* 2. mob register conflict: inserting M cannot land before any foreign G/E
   *    that can execute while M's mob register is still live. */
  if (entry->command == 'M' && entry->arg2 > 0) {
    conflict = zedit_find_mob_register_conflict(cmds, is_foreign, ins_pos);
    if (conflict >= 0) {
      if (out_conflict_idx)
        *out_conflict_idx = conflict;
      return -1;
    }
  }

  /* 3. tmob/tobj trigger-target conflict: M/O/G/E/P/D/R overwrite or clear
   *    tmob and tobj, so they cannot land before a foreign MOB/OBJ T/V that
   *    can execute with those perturbed registers. */
  if (entry->command == 'M' || entry->command == 'O' ||
      entry->command == 'G' || entry->command == 'E' ||
      entry->command == 'P' || entry->command == 'D' ||
      entry->command == 'R') {
    bool tmob_1, tmob_0, tobj_1, tobj_0;
    zedit_entry_trig_perturb(entry, &tmob_1, &tmob_0, &tobj_1, &tobj_0);
    conflict = zedit_find_trig_register_conflict(cmds, is_foreign, ins_pos,
                                                 tmob_1, tmob_0,
                                                 tobj_1, tobj_0);
    if (conflict >= 0) {
      if (out_conflict_idx)
        *out_conflict_idx = conflict;
      return -1;
    }
  }

  return ins_pos;
}

static bool zedit_state_has_obj(const struct zone_room_group_state *st,
                                int obj_rnum)
{
  int i;

  for (i = st->num_obj_rooms - 1; i >= 0; i--) {
    if (st->obj_rooms[i].alive && st->obj_rooms[i].obj_rnum == obj_rnum)
      return TRUE;
  }
  return FALSE;
}

static bool zedit_cmd_semantics_changed(const struct reset_com *a,
                                        const struct reset_com *b)
{
  return a->command != b->command ||
         a->if_flag != b->if_flag ||
         a->arg1 != b->arg1 ||
         a->arg2 != b->arg2 ||
         a->arg3 != b->arg3;
}

struct zedit_row_snapshot {
  room_rnum owner;
  enum zone_room_group_tri last_cmd;
  enum zone_room_group_tri has_mob;
  enum zone_room_group_tri tmob_state;
  enum zone_room_group_tri tobj_state;
  room_rnum mob_room;
  room_rnum tmob_room;
  room_rnum tobj_room;
  bool p_has_container;
};

static void zedit_capture_entering_state(const struct zone_room_group_state *st,
                                         const struct reset_com *cmd,
                                         struct zedit_row_snapshot *snap)
{
  snap->owner = NOWHERE;
  snap->last_cmd = st->last_cmd;
  snap->has_mob = st->has_mob;
  snap->tmob_state = st->tmob_state;
  snap->tobj_state = st->tobj_state;
  snap->mob_room = st->mob_room;
  snap->tmob_room = st->tmob_room;
  snap->tobj_room = st->tobj_room;
  snap->p_has_container = (cmd->command == 'P')
                            ? zedit_state_has_obj(st, cmd->arg3) : FALSE;
}

static void zedit_report_room_conflict(struct descriptor_data *d,
                                       const char *action, char my_cmd,
                                       int draft_row, room_rnum croom,
                                       char ccmd, int if_flag,
                                       bool uncond_chain)
{
  bool has_room = (croom != NOWHERE && top_of_world != NOWHERE &&
                   croom <= top_of_world);

  if (draft_row >= 0) {
    if (has_room)
      write_to_output(d,
        "\r\nCannot save: %s '%c' at command %d conflicts with room %d's '%c' command.\r\n",
        action, my_cmd, draft_row, world[croom].number, ccmd);
    else
      write_to_output(d,
        "\r\nCannot save: %s '%c' at command %d conflicts with another room's '%c' command.\r\n",
        action, my_cmd, draft_row, ccmd);
  } else {
    if (has_room)
      write_to_output(d,
        "\r\nCannot save: %s '%c' conflicts with room %d's '%c' command.\r\n",
        action, my_cmd, world[croom].number, ccmd);
    else
      write_to_output(d,
        "\r\nCannot save: %s '%c' conflicts with another room's '%c' command.\r\n",
        action, my_cmd, ccmd);
  }

  if (strcmp(action, "editing") == 0) {
    if (has_room)
      write_to_output(d,
        "Room %d's command depends on this row; keep its type, target, and if-flag, or insert a new command elsewhere.\r\n",
        world[croom].number);
    else
      write_to_output(d,
        "Another room's command depends on this row; keep its type, target, and if-flag, or insert a new command elsewhere.\r\n");
  } else if (strcmp(action, "deleting") == 0) {
    if (has_room)
      write_to_output(d,
        "Room %d's conditional command depends on this row; adjust that room first before deleting it.\r\n",
        world[croom].number);
    else
      write_to_output(d,
        "Another room's conditional command depends on this row; adjust that room first before deleting it.\r\n");
  } else if (my_cmd == 'G' || my_cmd == 'E') {
    write_to_output(d, "Try inserting it earlier in this room's command list.\r\n");
  } else if (if_flag) {
    write_to_output(d, "Try making it unconditional (if-flag 'n') or inserting it at another position.\r\n");
  } else if (uncond_chain) {
    write_to_output(d, "Try making it conditional (if-flag 'y') or inserting it at another position.\r\n");
  } else {
    write_to_output(d, "Try inserting it at another position.\r\n");
  }
}

/* Pre-flight dry-run of in-place application on a shallow copy of the live
 * command list so any cross-room dependency conflict aborts the save atomically
 * before zone_table[znum].cmd is mutated, keeping the builder's draft open.
 *
 * Checks both direct warm-reset hazards (inserts, in-place edits, and deleted
 * unconditional predecessors) and a full post-apply zone_room_group_step()
 * pass verifying that surviving foreign rows keep their pre-save ownership and
 * register/last_cmd states and that draft rows are not hijacked by upstream
 * interleaved foreign commands. */
static bool zedit_check_in_place_conflicts(struct descriptor_data *d,
                                           zone_rnum znum,
                                           const unsigned long *orig_ids,
                                           int num_orig_ids,
                                           const struct reset_com *saved,
                                           const int *saved_draft_idx,
                                           int num_saved)
{
  room_rnum my_room = real_room(OLC_NUM(d));
  int live_count = count_commands(zone_table[znum].cmd);
  int sim_cap = live_count + num_saved + 2;
  struct reset_com *sim;
  struct reset_com *sim_orig_cmd;
  struct zedit_row_snapshot *sim_pre;
  struct zedit_row_snapshot *draft_snaps = NULL;
  unsigned char *sim_foreign;
  unsigned char *sim_edited;
  unsigned char *sim_inserted;
  int *sim_saved_idx;
  struct zone_room_group_state st;
  int sim_len = 0, i, k, p, last_live_pos = -1;
  bool ok = TRUE;
  bool deleted_uncond_before = FALSE;
  char deleted_uncond_cmd = '?';
  char first_deleted_cmd = '?';

  CREATE(sim, struct reset_com, sim_cap);
  CREATE(sim_orig_cmd, struct reset_com, sim_cap);
  CREATE(sim_pre, struct zedit_row_snapshot, sim_cap);
  CREATE(sim_foreign, unsigned char, sim_cap);
  CREATE(sim_edited, unsigned char, sim_cap);
  CREATE(sim_inserted, unsigned char, sim_cap);
  CREATE(sim_saved_idx, int, sim_cap);
  if (num_saved > 0)
    CREATE(draft_snaps, struct zedit_row_snapshot, num_saved);

  /* 1. Classify live rows and snapshot each surviving row's pre-save state. */
  zone_room_group_init(&st);
  for (i = 0; zone_table[znum].cmd[i].command != 'S'; i++) {
    const struct reset_com *lcmd = &zone_table[znum].cmd[i];
    struct zedit_row_snapshot pre;
    int removed = FALSE;

    zedit_capture_entering_state(&st, lcmd, &pre);
    pre.owner = zone_room_group_step(&st, lcmd);

    if (lcmd->cmd_id != 0 && num_orig_ids > 0) {
      int oi;
      for (oi = 0; oi < num_orig_ids; oi++) {
        if (orig_ids[oi] == lcmd->cmd_id) {
          if (!zedit_cmd_is_in_saved(lcmd->cmd_id, saved, 0, num_saved))
            removed = TRUE;
          break;
        }
      }
    }
    if (removed) {
      if (first_deleted_cmd == '?')
        first_deleted_cmd = lcmd->command;
      if (!lcmd->if_flag) {
        deleted_uncond_before = TRUE;
        deleted_uncond_cmd = lcmd->command;
      }
      continue;
    }

    sim[sim_len] = *lcmd;
    sim_orig_cmd[sim_len] = *lcmd;
    sim_pre[sim_len] = pre;
    sim_foreign[sim_len] = !zedit_cmd_is_in_saved(lcmd->cmd_id, saved, 0, num_saved);
    sim_edited[sim_len] = FALSE;
    sim_inserted[sim_len] = FALSE;
    sim_saved_idx[sim_len] = -1;

    /* Deleting an unconditional root before a contiguous if_flag == 1 run
     * containing a surviving foreign row re-parents that foreign row onto an
     * unrelated prior command even if both happen to succeed on a cold boot. */
    if (deleted_uncond_before && sim_foreign[sim_len] && lcmd->if_flag) {
      zedit_report_room_conflict(d, "deleting", deleted_uncond_cmd, -1,
                                 pre.owner, lcmd->command, 0, FALSE);
      ok = FALSE;
      break;
    }
    if (!lcmd->if_flag)
      deleted_uncond_before = FALSE;
    sim_len++;
  }
  zone_room_group_free(&st);
  sim[sim_len].command = 'S';
  sim_foreign[sim_len] = FALSE;
  sim_edited[sim_len] = FALSE;
  sim_inserted[sim_len] = FALSE;
  sim_saved_idx[sim_len] = -1;
  sim_pre[sim_len].owner = NOWHERE;

  /* 2. Apply in-place edits and resolve/splice newly inserted rows. */
  for (k = 0; ok && k < num_saved; k++) {
    struct reset_com entry = saved[k];
    unsigned long slot_id = entry.orig_cmd_id;
    int placed = FALSE;

    if (slot_id != 0) {
      int live_idx;
      for (live_idx = last_live_pos + 1; sim[live_idx].command != 'S'; live_idx++) {
        if (sim[live_idx].cmd_id == slot_id) {
          sim_edited[live_idx] =
              zedit_cmd_semantics_changed(&sim_orig_cmd[live_idx], &entry);
          sim[live_idx] = entry;
          sim[live_idx].cmd_id = slot_id;
          sim_foreign[live_idx] = FALSE;
          sim_saved_idx[live_idx] = k;
          last_live_pos = live_idx;
          placed = TRUE;
          break;
        }
      }
    }

    if (!placed) {
      int conflict_idx = -1;
      bool uncond_chain = FALSE;
      int ins_pos = zedit_resolve_insert_pos(sim, sim_foreign, saved, num_saved,
                                             k, last_live_pos, &conflict_idx,
                                             &uncond_chain);
      if (ins_pos < 0) {
        char ccmd = (conflict_idx >= 0) ? sim[conflict_idx].command : '?';
        room_rnum croom = (conflict_idx >= 0) ? sim_pre[conflict_idx].owner : NOWHERE;
        int draft_row = saved_draft_idx ? saved_draft_idx[k] : k;

        zedit_report_room_conflict(d, "inserting", entry.command, draft_row,
                                   croom, ccmd, entry.if_flag, uncond_chain);
        ok = FALSE;
        break;
      }

      /* Splice entry into sim[] so subsequent inserts see the updated layout. */
      memmove(&sim[ins_pos + 1], &sim[ins_pos],
              (size_t)(sim_len - ins_pos + 1) * sizeof(*sim));
      memmove(&sim_orig_cmd[ins_pos + 1], &sim_orig_cmd[ins_pos],
              (size_t)(sim_len - ins_pos + 1) * sizeof(*sim_orig_cmd));
      memmove(&sim_pre[ins_pos + 1], &sim_pre[ins_pos],
              (size_t)(sim_len - ins_pos + 1) * sizeof(*sim_pre));
      memmove(&sim_foreign[ins_pos + 1], &sim_foreign[ins_pos],
              (size_t)(sim_len - ins_pos + 1) * sizeof(*sim_foreign));
      memmove(&sim_edited[ins_pos + 1], &sim_edited[ins_pos],
              (size_t)(sim_len - ins_pos + 1) * sizeof(*sim_edited));
      memmove(&sim_inserted[ins_pos + 1], &sim_inserted[ins_pos],
              (size_t)(sim_len - ins_pos + 1) * sizeof(*sim_inserted));
      memmove(&sim_saved_idx[ins_pos + 1], &sim_saved_idx[ins_pos],
              (size_t)(sim_len - ins_pos + 1) * sizeof(*sim_saved_idx));
      sim[ins_pos] = entry;
      sim[ins_pos].cmd_id = 0;
      memset(&sim_orig_cmd[ins_pos], 0, sizeof(sim_orig_cmd[ins_pos]));
      memset(&sim_pre[ins_pos], 0, sizeof(sim_pre[ins_pos]));
      sim_pre[ins_pos].owner = my_room;
      sim_foreign[ins_pos] = FALSE;
      sim_edited[ins_pos] = FALSE;
      sim_inserted[ins_pos] = TRUE;
      sim_saved_idx[ins_pos] = k;
      sim_len++;
      last_live_pos = ins_pos;
    }
  }

  /* 3. Check warm-reset hazards introduced by in-place edits in sim[]. */
  for (p = 0; ok && p < sim_len; p++) {
    const struct reset_com *entry = &sim[p];
    const struct reset_com *orig = &sim_orig_cmd[p];
    bool is_load = (entry->command == 'M' || entry->command == 'O' ||
                    entry->command == 'G' || entry->command == 'E' ||
                    entry->command == 'P');
    int draft_row;

    if (!sim_edited[p])
      continue;
    draft_row = (sim_saved_idx[p] >= 0 && saved_draft_idx)
                  ? saved_draft_idx[sim_saved_idx[p]] : sim_saved_idx[p];

    /* Changing type, if_flag, or (for loads) target entity or zero/non-zero cap
     * before a foreign if_flag == 1 row alters its warm-reset gating.  Walk the
     * whole contiguous if_flag == 1 run whenever the row is unconditional before
     * or after the edit (1->0 can let later rows run without their anchor; 0->0
     * and 0->1 match Phase 1's unconditional-root check), while keeping 1->1
     * edits one-row deep to match deleting and re-inserting a conditional row.
     * For 'E', changing only the wear slot (arg3) does not affect last_cmd
     * because zedit validates 0..NUM_WEARS-1 and reset_zone() always succeeds
     * for any valid slot. */
    {
      int f = zedit_first_foreign_in_chain(sim, sim_foreign, p + 1,
                                           !orig->if_flag || !entry->if_flag);
      if (f >= 0) {
        bool cap_zero_changed = is_load && ((orig->arg2 <= 0) != (entry->arg2 <= 0));
        bool target_changed = is_load &&
                              ((entry->arg1 != orig->arg1) ||
                               (entry->command == 'P' && entry->arg3 != orig->arg3));
        if (entry->command != orig->command ||
            entry->if_flag != orig->if_flag ||
            target_changed || cap_zero_changed) {
          zedit_report_room_conflict(d, "editing", entry->command, draft_row,
                                     sim_pre[f].owner, sim[f].command,
                                     entry->if_flag, FALSE);
          ok = FALSE;
          break;
        }
      }
    }

    /* Turning a non-M, zero-cap M, or conditional M into an active/unconditional
     * loadable M cannot clobber a downstream foreign G/E. */
    if (entry->command == 'M' && entry->arg2 > 0 &&
        (orig->command != 'M' || orig->arg2 <= 0 ||
         (orig->if_flag && !entry->if_flag))) {
      int conflict = zedit_find_mob_register_conflict(sim, sim_foreign, p + 1);
      if (conflict >= 0) {
        zedit_report_room_conflict(d, "editing", entry->command, draft_row,
                                   sim_pre[conflict].owner, sim[conflict].command,
                                   entry->if_flag, FALSE);
        ok = FALSE;
        break;
      }
    }

    /* Turning a row into (or enabling) an M/O/G/E/P/D/R that newly perturbs
     * tmob/tobj cannot clobber a downstream foreign MOB/OBJ T/V. */
    if ((is_load || entry->command == 'D' || entry->command == 'R') &&
        (entry->command != orig->command ||
         (is_load && orig->arg2 <= 0 && entry->arg2 > 0) ||
         (orig->if_flag && !entry->if_flag))) {
      bool tmob_1, tmob_0, tobj_1, tobj_0;
      int conflict;
      zedit_entry_trig_perturb(entry, &tmob_1, &tmob_0, &tobj_1, &tobj_0);
      conflict = zedit_find_trig_register_conflict(sim, sim_foreign, p + 1,
                                                   tmob_1, tmob_0,
                                                   tobj_1, tobj_0);
      if (conflict >= 0) {
        zedit_report_room_conflict(d, "editing", entry->command, draft_row,
                                   sim_pre[conflict].owner, sim[conflict].command,
                                   entry->if_flag, FALSE);
        ok = FALSE;
        break;
      }
    }
  }

  /* 4. Replay the room's draft in isolation so we can distinguish genuine
   *    cross-room interference from pre-existing single-room quirks. */
  if (ok && num_saved > 0) {
    zone_room_group_init(&st);
    for (k = 0; k < num_saved; k++) {
      zedit_capture_entering_state(&st, &saved[k], &draft_snaps[k]);
      draft_snaps[k].owner = zone_room_group_step(&st, &saved[k]);
    }
    zone_room_group_free(&st);
  }

  /* 5. Replay the entire post-save sim[] with zone_room_group_step():
   *    - Every surviving foreign row must keep its pre-save room ownership,
   *      if_flag gate, and required register/container state.
   *    - Every draft row must not be hijacked or cleared by upstream
   *      interleaved foreign commands. */
  if (ok) {
    room_rnum last_foreign_room = NOWHERE;

    zone_room_group_init(&st);
    for (p = 0; p < sim_len; p++) {
      const struct reset_com *cmd = &sim[p];
      struct zedit_row_snapshot post;

      zedit_capture_entering_state(&st, cmd, &post);
      post.owner = zone_room_group_step(&st, cmd);

      if (sim_foreign[p]) {
        const struct zedit_row_snapshot *pre = &sim_pre[p];
        bool broken = FALSE;

        if (post.owner != pre->owner)
          broken = TRUE;
        else if (cmd->if_flag && post.last_cmd != pre->last_cmd)
          broken = TRUE;
        else if ((cmd->command == 'G' || cmd->command == 'E') &&
                 (post.has_mob != pre->has_mob ||
                  post.mob_room != pre->mob_room))
          broken = TRUE;
        else if ((cmd->command == 'T' || cmd->command == 'V') &&
                 cmd->arg1 == MOB_TRIGGER &&
                 (post.tmob_state != pre->tmob_state ||
                  post.tmob_room != pre->tmob_room))
          broken = TRUE;
        else if ((cmd->command == 'T' || cmd->command == 'V') &&
                 cmd->arg1 == OBJ_TRIGGER &&
                 (post.tobj_state != pre->tobj_state ||
                  post.tobj_room != pre->tobj_room))
          broken = TRUE;
        else if (cmd->command == 'P' &&
                 pre->p_has_container && !post.p_has_container)
          broken = TRUE;

        if (broken) {
          /* Attribute the conflict to the nearest modified/inserted draft row
           * before p, or to a deleted row if none preceded p. */
          int culprit = -1;
          int scan;
          for (scan = p - 1; scan >= 0; scan--) {
            if (sim_edited[scan] || sim_inserted[scan]) {
              culprit = scan;
              break;
            }
          }
          if (culprit >= 0) {
            int dr = (sim_saved_idx[culprit] >= 0 && saved_draft_idx)
                       ? saved_draft_idx[sim_saved_idx[culprit]]
                       : sim_saved_idx[culprit];
            zedit_report_room_conflict(d,
              sim_inserted[culprit] ? "inserting" : "editing",
              sim[culprit].command, dr, pre->owner, cmd->command,
              sim[culprit].if_flag, FALSE);
          } else {
            zedit_report_room_conflict(d, "deleting", first_deleted_cmd, -1,
                                       pre->owner, cmd->command, 0, FALSE);
          }
          ok = FALSE;
          break;
        }
        if (pre->owner != NOWHERE)
          last_foreign_room = pre->owner;
      } else {
        int sk = sim_saved_idx[p];
        const struct zedit_row_snapshot *ds =
            (sk >= 0 && draft_snaps) ? &draft_snaps[sk] : NULL;
        bool modified = sim_inserted[p] || sim_edited[p];
        bool hijacked = FALSE;
        room_rnum bad_room = NOWHERE;

        if (cmd->command == 'G' || cmd->command == 'E') {
          if (post.owner != my_room) {
            hijacked = TRUE;
            bad_room = post.owner;
          } else if (modified && ds && ds->has_mob != ZRG_NO &&
                     (post.has_mob == ZRG_NO || post.mob_room != my_room)) {
            hijacked = TRUE;
            bad_room = (post.mob_room != NOWHERE && post.mob_room != my_room)
                         ? post.mob_room : last_foreign_room;
          } else if (modified && (!cmd->if_flag || post.last_cmd != ZRG_NO) &&
                     post.mob_room != NOWHERE && post.mob_room != my_room) {
            hijacked = TRUE;
            bad_room = post.mob_room;
          }
        } else if ((cmd->command == 'T' || cmd->command == 'V') &&
                   cmd->arg1 == MOB_TRIGGER) {
          if (post.owner != my_room) {
            hijacked = TRUE;
            bad_room = post.owner;
          } else if (modified && ds && ds->tmob_state != ZRG_NO &&
                     (post.tmob_state == ZRG_NO || post.tmob_room != my_room)) {
            hijacked = TRUE;
            bad_room = (post.tmob_room != NOWHERE && post.tmob_room != my_room)
                         ? post.tmob_room : last_foreign_room;
          }
        } else if ((cmd->command == 'T' || cmd->command == 'V') &&
                   cmd->arg1 == OBJ_TRIGGER) {
          if (post.owner != my_room) {
            hijacked = TRUE;
            bad_room = post.owner;
          } else if (modified && ds && ds->tobj_state != ZRG_NO &&
                     (post.tobj_state == ZRG_NO || post.tobj_room != my_room)) {
            hijacked = TRUE;
            bad_room = (post.tobj_room != NOWHERE && post.tobj_room != my_room)
                         ? post.tobj_room : last_foreign_room;
          }
        } else if (cmd->command == 'P') {
          if (ds && ds->p_has_container &&
              (post.owner != my_room || (modified && !post.p_has_container))) {
            hijacked = TRUE;
            bad_room = (post.owner != NOWHERE && post.owner != my_room)
                         ? post.owner : last_foreign_room;
          }
        }

        if (!hijacked && modified && cmd->if_flag && ds &&
            ds->last_cmd == ZRG_YES && post.last_cmd == ZRG_NO) {
          hijacked = TRUE;
          bad_room = last_foreign_room;
        }

        if (hijacked) {
          int draft_row = (sk >= 0 && saved_draft_idx) ? saved_draft_idx[sk] : sk;
          if (bad_room != NOWHERE && top_of_world != NOWHERE &&
              bad_room <= top_of_world)
            write_to_output(d,
              "\r\nCannot save: command %d ('%c') conflicts with room %d's commands in this zone.\r\n",
              draft_row, cmd->command, world[bad_room].number);
          else
            write_to_output(d,
              "\r\nCannot save: command %d ('%c') conflicts with another room's commands in this zone.\r\n",
              draft_row, cmd->command);
          if (cmd->command == 'G' || cmd->command == 'E')
            write_to_output(d, "Try inserting it earlier in this room's command list.\r\n");
          else
            write_to_output(d, "Try moving or adjusting this room's commands.\r\n");
          ok = FALSE;
          break;
        }
      }
    }
    zone_room_group_free(&st);
  }

  free(draft_snaps);
  free(sim_saved_idx);
  free(sim_inserted);
  free(sim_edited);
  free(sim_foreign);
  free(sim_pre);
  free(sim_orig_cmd);
  free(sim);
  return ok;
}

/* Apply validated room commands back into live zone_table[znum].cmd while
 * preserving the original live positions of surviving/edited rows (via
 * orig_cmd_id) so cross-room dependencies are not silently altered. */
static void zedit_apply_saved_commands_in_place(zone_rnum znum,
                                                const unsigned long *orig_ids,
                                                int num_orig_ids,
                                                const struct reset_com *saved,
                                                int num_saved)
{
  unsigned long *remove_ids = NULL;
  int num_remove = 0, i, k, last_live_pos = -1;

  if (num_orig_ids > 0) {
    CREATE(remove_ids, unsigned long, num_orig_ids);
    for (i = 0; i < num_orig_ids; i++) {
      if (!zedit_cmd_is_in_saved(orig_ids[i], saved, 0, num_saved))
        remove_ids[num_remove++] = orig_ids[i];
    }
    if (num_remove > 0)
      remove_zone_commands_by_ids(znum, remove_ids, num_remove);
    free(remove_ids);
  }

  for (k = 0; k < num_saved; k++) {
    struct reset_com entry = saved[k];
    unsigned long slot_id = entry.orig_cmd_id;
    int placed = FALSE;

    entry.orig_cmd = '\0';
    entry.orig_cmd_id = 0;
    entry.cmd_id = genzon_next_cmd_id();

    if (slot_id != 0) {
      int live_idx;
      for (live_idx = last_live_pos + 1;
           zone_table[znum].cmd[live_idx].command != 'S'; live_idx++) {
        if (zone_table[znum].cmd[live_idx].cmd_id == slot_id) {
          free(zone_table[znum].cmd[live_idx].sarg1);
          free(zone_table[znum].cmd[live_idx].sarg2);
          zone_table[znum].cmd[live_idx] = entry;
          zone_table[znum].cmd[live_idx].sarg1 =
              entry.sarg1 ? strdup(entry.sarg1) : NULL;
          zone_table[znum].cmd[live_idx].sarg2 =
              entry.sarg2 ? strdup(entry.sarg2) : NULL;
          last_live_pos = live_idx;
          placed = TRUE;
          break;
        }
      }
    }

    if (!placed) {
      int live_len = count_commands(zone_table[znum].cmd);
      unsigned char *is_foreign;
      int ins_pos;

      CREATE(is_foreign, unsigned char, live_len + 1);
      for (i = 0; i < live_len; i++) {
        is_foreign[i] = (i > last_live_pos) &&
                        !zedit_cmd_is_in_saved(zone_table[znum].cmd[i].cmd_id,
                                               saved, k + 1, num_saved);
      }
      is_foreign[live_len] = FALSE;

      ins_pos = zedit_resolve_insert_pos(zone_table[znum].cmd, is_foreign,
                                         saved, num_saved, k, last_live_pos,
                                         NULL, NULL);
      free(is_foreign);
      if (ins_pos < 0)
        ins_pos = last_live_pos + 1;

      add_cmd_to_list(&(zone_table[znum].cmd), &entry, ins_pos);
      last_live_pos = ins_pos;
    }
  }
}

/* Save all the information in the player's temporary buffer back into
 * the current zone table.  Returns FALSE if a cross-room dependency conflict
 * prevented applying the draft (leaving live zone_table untouched and the
 * draft open for the builder to adjust). */
static bool zedit_save_internally(struct descriptor_data *d)
{
  int	mobloaded = FALSE,
	objloaded = FALSE,
	tmob_valid = FALSE,
	tobj_valid = FALSE,
	subcmd, pos, i;
  int *del_containers = NULL, num_del = 0, cap_del = 0;
  room_rnum room_num = real_room(OLC_NUM(d));

  if (room_num == NOWHERE) {
    log("SYSERR: zedit_save_internally: OLC_NUM(d) room %d not found.", OLC_NUM(d));
    return TRUE;
  }

  /* Only rewrite room commands when the builder actually modified commands;
   * header-only saves leave zone_table[znum].cmd untouched.  Validate the
   * room's commands into a local buffer first so zedit_room_loads_object()
   * replays only this room's accepted commands, then pre-flight check and
   * apply them in place by orig_cmd_id (or via remove_room_zone_commands()
   * for legacy drafts). */
  if (OLC_ZONE(d)->age) {
    struct reset_com *saved_cmds = NULL;
    int *saved_draft_idx = NULL;
    int cap_saved = 0;

    /* Collect validated entries from the player's descriptor list. */
    for (subcmd = 0, pos = 0; MYCMD.command != 'S'; subcmd++) {
      /* Since Circle does not keep track of what rooms the 'G', 'E', and
       * 'P' commands are exitted in, but OasisOLC groups zone commands
       * by rooms, this creates interesting problems when builders use these
       * commands without loading a mob or object first.  This fix prevents such
       * commands from being saved and 'wandering' through the zone command
       * list looking for mobs/objects to latch onto.
       * C.Raehl 4/27/99 */
      switch (MYCMD.command) {
        /* Possible fail cases. */
        case 'G':
        case 'E':
          if (mobloaded) {
            tmob_valid = FALSE;
            tobj_valid = TRUE;
            num_del = 0;
            break;
          }
          write_to_output(d, "Equip/Give command not saved since no mob was loaded first.\r\n");
          zone_rnum_list_add(&del_containers, &num_del, &cap_del, MYCMD.arg1);
          tmob_valid = FALSE;
          tobj_valid = FALSE;
          continue;
        case 'P':
          if (MYCMD.if_flag &&
              zone_rnum_list_contains(del_containers, num_del, MYCMD.arg3)) {
            write_to_output(d, "Put command not saved since its container load was removed.\r\n");
            zone_rnum_list_add(&del_containers, &num_del, &cap_del, MYCMD.arg1);
            tmob_valid = FALSE;
            tobj_valid = FALSE;
            continue;
          }
          if (objloaded ||
              zedit_room_loads_object(saved_cmds, pos, MYCMD.arg3)) {
            tmob_valid = FALSE;
            tobj_valid = TRUE;
            num_del = 0;
            break;
          }
          write_to_output(d, "Put command not saved since another object was not loaded first.\r\n");
          zone_rnum_list_add(&del_containers, &num_del, &cap_del, MYCMD.arg1);
          tmob_valid = FALSE;
          tobj_valid = FALSE;
          continue;
        case 'T':
        case 'V':
          /* Mobile- and object-targeted T/V attach to reset_zone()'s tmob/tobj.
           * If the load that supplied that target was deleted, drop the T/V so
           * it cannot silently move onto an earlier mobile or object.
           * Room-targeted T/V (WLD_TRIGGER) leave reset_zone()'s mob, tmob, and
           * tobj untouched, so preserve loader/target state across them. */
          if (MYCMD.arg1 == MOB_TRIGGER) {
            if (!tmob_valid) {
              write_to_output(d, "Mobile trigger/variable command not saved since no mob was loaded first.\r\n");
              continue;
            }
          } else if (MYCMD.arg1 == OBJ_TRIGGER) {
            if (!tobj_valid) {
              write_to_output(d, "Object trigger/variable command not saved since no object was loaded first.\r\n");
              continue;
            }
          }
          break;
        /* Pass cases. */
        case 'M':
          mobloaded = TRUE;
          tmob_valid = TRUE;
          tobj_valid = FALSE;
          num_del = 0;
          break;
        case 'O':
          objloaded = TRUE;
          tmob_valid = FALSE;
          tobj_valid = TRUE;
          num_del = 0;
          break;
        case '*':
          /* Editor-created placeholders (tagged with orig_cmd by
           * zedit_disable_command()) stay in OLC_ZONE(d)->cmd so OLC_VAL never
           * shifts, but drop them here instead of writing '*' back into
           * zone_table: reset_zone() sets last_cmd = 0 on '*', which would skip
           * every subsequent if_flag command until reboot.  Existing untagged
           * '*' entries (e.g. boot-disabled commands) are preserved, matching
           * master; in reset_zone(), '*' clears last_cmd but leaves tmob/tobj
           * intact for unconditional T/V commands.
           *
           * Do NOT push a disabled row's arg1 into del_containers: if the row
           * was disabled by object deletion, its arg1 is a stale pre-shift rnum
           * that could collide with a surviving container that shifted into that
           * slot. */
          if (!MYCMD.orig_cmd) {
            mobloaded = objloaded = FALSE;
            num_del = 0;
            break;
          }
          if (MYCMD.orig_cmd == 'G' || MYCMD.orig_cmd == 'E' ||
              MYCMD.orig_cmd == 'P' || MYCMD.orig_cmd == 'O') {
            tmob_valid = FALSE;
            tobj_valid = FALSE;
          } else if (MYCMD.orig_cmd == 'M') {
            mobloaded = FALSE;
            tmob_valid = FALSE;
            tobj_valid = FALSE;
            num_del = 0;
          } else if (MYCMD.orig_cmd == 'T' || MYCMD.orig_cmd == 'V') {
            /* Removing a T/V leaves the preceding active mob/object intact. */
          } else {
            mobloaded = objloaded = FALSE;
            tmob_valid = tobj_valid = FALSE;
            num_del = 0;
          }
          continue;
        case 'D':
        case 'R':
          /* In reset_zone(), D and R clear tmob/tobj but preserve mob, so
           * keep mobloaded intact for subsequent G/E commands. */
          objloaded = FALSE;
          tmob_valid = tobj_valid = FALSE;
          num_del = 0;
          break;
        default:
          mobloaded = objloaded = FALSE;
          tmob_valid = tobj_valid = FALSE;
          num_del = 0;
          break;
      }
      if (pos >= cap_saved) {
        cap_saved = cap_saved ? cap_saved * 2 : 16;
        RECREATE(saved_cmds, struct reset_com, cap_saved);
        RECREATE(saved_draft_idx, int, cap_saved);
      }
      saved_cmds[pos] = MYCMD;
      saved_draft_idx[pos] = subcmd;
      pos++;
    }

    if (OLC(d)->zedit_has_orig_ids) {
      /* If draft row 0 preserved if_flag == 1 from its live slot, verify that
       * live slot still exists before save; if concurrently deleted, row 0
       * will be inserted rather than overwritten in place and must become
       * unconditional so it cannot be stranded dead at zone index 0. */
      if (pos > 0 && saved_cmds[0].if_flag) {
        bool slot_alive = FALSE;
        if (saved_cmds[0].orig_cmd_id != 0) {
          int li;
          for (li = 0; zone_table[OLC_ZNUM(d)].cmd[li].command != 'S'; li++) {
            if (zone_table[OLC_ZNUM(d)].cmd[li].cmd_id == saved_cmds[0].orig_cmd_id) {
              slot_alive = TRUE;
              break;
            }
          }
        }
        if (!slot_alive)
          saved_cmds[0].if_flag = 0;
      }

      if (!zedit_check_in_place_conflicts(d, OLC_ZNUM(d),
                                          OLC(d)->zedit_orig_ids,
                                          OLC(d)->zedit_num_orig_ids,
                                          saved_cmds, saved_draft_idx, pos)) {
        free(saved_draft_idx);
        free(saved_cmds);
        free(del_containers);
        return FALSE;
      }
      zedit_apply_saved_commands_in_place(OLC_ZNUM(d), OLC(d)->zedit_orig_ids,
                                          OLC(d)->zedit_num_orig_ids,
                                          saved_cmds, pos);
    } else {
      remove_room_zone_commands(OLC_ZNUM(d), room_num);
      for (i = 0; i < pos; i++) {
        struct reset_com saved = saved_cmds[i];
        saved.orig_cmd = '\0';
        saved.orig_cmd_id = 0;
        saved.cmd_id = genzon_next_cmd_id();
        add_cmd_to_list(&(zone_table[OLC_ZNUM(d)].cmd), &saved, i);
      }
    }

    free(saved_draft_idx);
    free(saved_cmds);
    free(del_containers);
  }

  /* Finally, if zone headers have been changed, copy over */
  if (OLC_ZONE(d)->number) {
    free(zone_table[OLC_ZNUM(d)].name);
    free(zone_table[OLC_ZNUM(d)].builders);

    zone_table[OLC_ZNUM(d)].name = strdup(OLC_ZONE(d)->name);
    zone_table[OLC_ZNUM(d)].builders = strdup(OLC_ZONE(d)->builders);
    zone_table[OLC_ZNUM(d)].bot = OLC_ZONE(d)->bot;
    zone_table[OLC_ZNUM(d)].top = OLC_ZONE(d)->top;
    zone_table[OLC_ZNUM(d)].reset_mode = OLC_ZONE(d)->reset_mode;
    zone_table[OLC_ZNUM(d)].lifespan = OLC_ZONE(d)->lifespan;
    zone_table[OLC_ZNUM(d)].min_level = OLC_ZONE(d)->min_level;
    zone_table[OLC_ZNUM(d)].max_level = OLC_ZONE(d)->max_level;
    for (i=0; i<ZN_ARRAY_MAX; i++)
      zone_table[OLC_ZNUM(d)].zone_flags[(i)] = OLC_ZONE(d)->zone_flags[(i)];
  }
  add_to_save_list(zone_table[OLC_ZNUM(d)].number, SL_ZON);
  return TRUE;
}

static int zedit_save_to_disk(int zone)
{
  return save_zone(zone);
}

/* Error check user input and then setup change */
static int start_change_command(struct descriptor_data *d, int pos)
{
  struct reset_com *cmd;

  if (pos < 0 || pos >= count_commands(OLC_ZONE(d)->cmd))
    return 0;

  /* Ok, let's get editing.  Snapshot the row's pre-edit type and target vnums
   * (immune to concurrent rnum shifts) so cap-only edits preserve cmd_ids on
   * this row and its dependents while owner-changing edits detach them. */
  OLC_VAL(d) = pos;
  cmd = &OLC_ZONE(d)->cmd[pos];
  OLC(d)->zedit_edit_cmd = cmd->command;
  OLC(d)->zedit_edit_if_flag = cmd->if_flag;
  OLC(d)->zedit_edit_id = cmd->cmd_id;
  OLC(d)->zedit_edit_arg1_vnum = NOTHING;
  OLC(d)->zedit_edit_arg3_vnum = NOTHING;
  if (cmd->command == 'M' && cmd->arg1 >= 0 && cmd->arg1 <= (int)top_of_mobt)
    OLC(d)->zedit_edit_arg1_vnum = mob_index[cmd->arg1].vnum;
  else if ((cmd->command == 'O' || cmd->command == 'G' ||
            cmd->command == 'E' || cmd->command == 'P') &&
           cmd->arg1 >= 0 && cmd->arg1 <= (int)top_of_objt) {
    OLC(d)->zedit_edit_arg1_vnum = obj_index[cmd->arg1].vnum;
    if (cmd->command == 'P' && cmd->arg3 >= 0 && cmd->arg3 <= (int)top_of_objt)
      OLC(d)->zedit_edit_arg3_vnum = obj_index[cmd->arg3].vnum;
  }
  return 1;
}

/*------------------------------------------------------------------*/
static void zedit_disp_flag_menu(struct descriptor_data *d)
{
  char bits[MAX_STRING_LENGTH];

  clear_screen(d);
  column_list(d->character, 0, zone_bits, NUM_ZONE_FLAGS, TRUE);

  sprintbitarray(OLC_ZONE(d)->zone_flags, zone_bits, ZN_ARRAY_MAX, bits);
  write_to_output(d, "\r\nZone flags: \tc%s\tn\r\n"
         "Enter Zone flags, 0 to quit : ", bits);
  OLC_MODE(d) = ZEDIT_ZONE_FLAGS;
}

/*------------------------------------------------------------------*/
static bool zedit_get_levels(struct descriptor_data *d, char *buf)
{
  /* Create a string for the recommended levels for this zone. */
  if ((OLC_ZONE(d)->min_level == -1) && (OLC_ZONE(d)->max_level == -1)) {
    sprintf(buf, "<Not Set!>");
    return FALSE;
  }

  if (OLC_ZONE(d)->min_level == -1) {
    sprintf(buf, "Up to level %d", OLC_ZONE(d)->max_level);
    return TRUE;
  }

  if (OLC_ZONE(d)->max_level == -1) {
    sprintf(buf, "Above level %d", OLC_ZONE(d)->min_level);
    return TRUE;
  }

  sprintf(buf, "Levels %d to %d", OLC_ZONE(d)->min_level, OLC_ZONE(d)->max_level);
  return TRUE;
}

/*------------------------------------------------------------------*/
/* Menu functions */
/* the main menu */
static void zedit_disp_menu(struct descriptor_data *d)
{
  int subcmd = 0, counter = 0;
  char buf1[MAX_STRING_LENGTH], lev_string[50];
  bool levels_set = FALSE;

  get_char_colors(d->character);
  clear_screen(d);

  sprintbitarray(OLC_ZONE(d)->zone_flags, zone_bits, ZN_ARRAY_MAX, buf1);
  levels_set = zedit_get_levels(d, lev_string);

  /* Menu header */
  send_to_char(d->character,
	  "Room number: %s%d%s Room zone: %s%d\r\n"
	  "%s1%s) Builders       : %s%s\r\n"
	  "%sZ%s) Zone name      : %s%s\r\n"
	  "%sL%s) Lifespan       : %s%d minutes\r\n"
	  "%sB%s) Bottom of zone : %s%d\r\n"
	  "%sT%s) Top of zone    : %s%d\r\n"
	  "%sR%s) Reset Mode     : %s%s\r\n"
	  "%sF%s) Zone Flags     : %s%s\r\n"
	  "%sM%s) Level Range    : %s%s%s\r\n"
	  "[Command list]\r\n",

	  cyn, OLC_NUM(d), nrm,
	  cyn, zone_table[OLC_ZNUM(d)].number,
	  grn, nrm, yel, OLC_ZONE(d)->builders ? OLC_ZONE(d)->builders : "None.",
	  grn, nrm, yel, OLC_ZONE(d)->name ? OLC_ZONE(d)->name : "<NONE!>",
	  grn, nrm, yel, OLC_ZONE(d)->lifespan,
	  grn, nrm, yel, OLC_ZONE(d)->bot,
	  grn, nrm, yel, OLC_ZONE(d)->top,
	  grn, nrm, yel,
	  OLC_ZONE(d)->reset_mode ? ((OLC_ZONE(d)->reset_mode == 1) ? "Reset when no players are in zone." : "Normal reset.") : "Never reset",
	  grn, nrm, cyn, buf1,
	  grn, nrm, levels_set ? cyn : yel, lev_string,
	  nrm
	  );

  /* Print the commands for this room into display buffer. */
  while (MYCMD.command != 'S') {
    /* Translate what the command means. */
    write_to_output(d, "%s%d - %s", nrm, counter++, yel);
    switch (MYCMD.command) {
    case 'M':
      write_to_output(d, "%sLoad %s [%s%d%s], Max : %d",
              MYCMD.if_flag ? " then " : "",
              mob_proto[MYCMD.arg1].player.short_descr, cyn,
              mob_index[MYCMD.arg1].vnum, yel, MYCMD.arg2
              );
      break;
    case 'G':
      write_to_output(d, "%sGive it %s [%s%d%s], Max : %d",
	      MYCMD.if_flag ? " then " : "",
	      obj_proto[MYCMD.arg1].short_description,
	      cyn, obj_index[MYCMD.arg1].vnum, yel,
	      MYCMD.arg2
	      );
      break;
    case 'O':
      write_to_output(d, "%sLoad %s [%s%d%s], Max : %d",
	      MYCMD.if_flag ? " then " : "",
	      obj_proto[MYCMD.arg1].short_description,
	      cyn, obj_index[MYCMD.arg1].vnum, yel,
	      MYCMD.arg2
	      );
      break;
    case 'E':
      write_to_output(d, "%sEquip with %s [%s%d%s], %s, Max : %d",
	      MYCMD.if_flag ? " then " : "",
	      obj_proto[MYCMD.arg1].short_description,
	      cyn, obj_index[MYCMD.arg1].vnum, yel,
	      equipment_types[MYCMD.arg3],
	      MYCMD.arg2
	      );
      break;
    case 'P':
      write_to_output(d, "%sPut %s [%s%d%s] in %s [%s%d%s], Max : %d",
	      MYCMD.if_flag ? " then " : "",
	      obj_proto[MYCMD.arg1].short_description,
	      cyn, obj_index[MYCMD.arg1].vnum, yel,
	      obj_proto[MYCMD.arg3].short_description,
	      cyn, obj_index[MYCMD.arg3].vnum, yel,
	      MYCMD.arg2
	      );
      break;
    case 'R':
      write_to_output(d, "%sRemove %s [%s%d%s] from room.",
	      MYCMD.if_flag ? " then " : "",
	      obj_proto[MYCMD.arg2].short_description,
	      cyn, obj_index[MYCMD.arg2].vnum, yel
	      );
      break;
    case 'D':
      write_to_output(d, "%sSet door %s as %s.",
	      MYCMD.if_flag ? " then " : "",
	      dirs[MYCMD.arg2],
	      MYCMD.arg3 ? ((MYCMD.arg3 == 1) ? "closed" : "locked") : "open"
	      );
      break;
    case 'T':
      write_to_output(d, "%sAttach trigger %s%s%s [%s%d%s] to %s",
        MYCMD.if_flag ? " then " : "",
        cyn, trig_index[MYCMD.arg2]->proto->name, yel,
        cyn, trig_index[MYCMD.arg2]->vnum, yel,
        ((MYCMD.arg1 == MOB_TRIGGER) ? "mobile" :
          ((MYCMD.arg1 == OBJ_TRIGGER) ? "object" :
            ((MYCMD.arg1 == WLD_TRIGGER)? "room" : "????"))));
      break;
    case 'V':
      write_to_output(d, "%sAssign global %s:%d to %s = %s",
        MYCMD.if_flag ? " then " : "",
        MYCMD.sarg1, MYCMD.arg2,
        ((MYCMD.arg1 == MOB_TRIGGER) ? "mobile" :
          ((MYCMD.arg1 == OBJ_TRIGGER) ? "object" :
            ((MYCMD.arg1 == WLD_TRIGGER)? "room" : "????"))),
        MYCMD.sarg2);
      break;
    default:
      write_to_output(d, "<Unknown Command>");
      break;
    }
    write_to_output(d, "\r\n");
    subcmd++;
  }
  /* Finish off menu */
   write_to_output(d,
	  "%s%d - <END OF LIST>\r\n"
	  "%sN%s) Insert new command.\r\n"
	  "%sE%s) Edit a command.\r\n"
	  "%sD%s) Delete a command.\r\n"
	  "%sQ%s) Quit\r\nEnter your choice : ",
	  nrm, counter, grn, nrm, grn, nrm, grn, nrm, grn, nrm
	  );

  OLC_MODE(d) = ZEDIT_MAIN_MENU;
}

/* Print the command type menu and setup response catch. */
static void zedit_disp_comtype(struct descriptor_data *d)
{
  get_char_colors(d->character);
  clear_screen(d);
  write_to_output(d,
	"\r\n"
	"%sM%s) Load Mobile to room             %sO%s) Load Object to room\r\n"
	"%sE%s) Equip mobile with object        %sG%s) Give an object to a mobile\r\n"
	"%sP%s) Put object in another object    %sD%s) Open/Close/Lock a Door\r\n"
	"%sR%s) Remove an object from the room\r\n"
        "%sT%s) Assign a trigger                %sV%s) Set a global variable\r\n"
	"\r\n"
	"What sort of command will this be? : ",
	grn, nrm, grn, nrm, grn, nrm, grn, nrm, grn, nrm,
	grn, nrm, grn, nrm, grn, nrm, grn, nrm
	);
  OLC_MODE(d) = ZEDIT_COMMAND_TYPE;
}

/* Print the appropriate message for the command type for arg1 and set
   up the input catch clause */
static void zedit_disp_arg1(struct descriptor_data *d)
{
  write_to_output(d, "\r\n");

  switch (OLC_CMD(d).command) {
  case 'M':
    write_to_output(d, "Input mob's vnum : ");
    OLC_MODE(d) = ZEDIT_ARG1;
    break;
  case 'O':
  case 'E':
  case 'P':
  case 'G':
    write_to_output(d, "Input object vnum : ");
    OLC_MODE(d) = ZEDIT_ARG1;
    break;
  case 'D':
  case 'R':
    /* Arg1 for these is the room number, skip to arg2 */
    OLC_CMD(d).arg1 = real_room(OLC_NUM(d));
    zedit_disp_arg2(d);
    break;
  case 'T':
  case 'V':
    write_to_output(d, "Input trigger type (0:mob, 1:obj, 2:room) :");
    OLC_MODE(d) = ZEDIT_ARG1;
    break;
  default:
    /* We should never get here. */
    cleanup_olc(d, CLEANUP_ALL);
    mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: OLC: zedit_disp_arg1(): Help!");
    write_to_output(d, "Oops...\r\n");
    return;
  }
}

/* Print the appropriate message for the command type for arg2 and set
   up the input catch clause. */
static void zedit_disp_arg2(struct descriptor_data *d)
{
  int i;

  write_to_output(d, "\r\n");

  switch (OLC_CMD(d).command) {
  case 'M':
  case 'O':
  case 'E':
  case 'P':
  case 'G':
    write_to_output(d, "Input the maximum number that can exist on the mud : ");
    break;
  case 'D':
    for (i = 0; *dirs[i] != '\n'; i++) {
      write_to_output(d, "%d) Exit %s.\r\n", i, dirs[i]);
    }
    write_to_output(d, "Enter exit number for door : ");
    break;
  case 'R':
    write_to_output(d, "Input object's vnum : ");
    break;
  case 'T':
    write_to_output(d, "Enter the trigger VNum : ");
    break;
  case 'V':
    write_to_output(d, "Global's context (0 for none) : ");
    break;
  default:
    /* We should never get here, but just in case.  */
    cleanup_olc(d, CLEANUP_ALL);
    mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: OLC: zedit_disp_arg2(): Help!");
    write_to_output(d, "Oops...\r\n");
    return;
  }
  OLC_MODE(d) = ZEDIT_ARG2;
}

/* Print the appropriate message for the command type for arg3 and set
   up the input catch clause. */
static void zedit_disp_arg3(struct descriptor_data *d)
{

  write_to_output(d, "\r\n");

  switch (OLC_CMD(d).command) {
  case 'E':
    column_list(d->character, 0, equipment_types, NUM_WEARS, TRUE);
    write_to_output(d, "Location to equip : ");
    break;
  case 'P':
    write_to_output(d, "Virtual number of the container : ");
    break;
  case 'D':
    write_to_output(d, 	"0)  Door open\r\n"
		"1)  Door closed\r\n"
		"2)  Door locked\r\n"
		"Enter state of the door : ");
    break;
  case 'V':
  case 'T':
  case 'M':
  case 'O':
  case 'R':
  case 'G':
  default:
    /* We should never get here, just in case. */
    cleanup_olc(d, CLEANUP_ALL);
    mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: OLC: zedit_disp_arg3(): Help!");
    write_to_output(d, "Oops...\r\n");
    return;
  }
  OLC_MODE(d) = ZEDIT_ARG3;
}

/*-------------------------------------------------------------------*/
/*
 * Print the recommended levels menu and setup response catch.
 */
static void zedit_disp_levels(struct descriptor_data *d)
{
  char lev_string[50];
  bool levels_set = FALSE;

  levels_set = zedit_get_levels(d, lev_string);

  clear_screen(d);
  write_to_output(d,
	"\r\n"
	"\ty1\tn) Set minimum level recommendation\r\n"
	"\ty2\tn) Set maximum level recommendation\r\n"
	"\ty3\tn) Clear level recommendations\r\n\r\n"
	"\ty0\tn) Quit to main menu\r\n"
        "\tgCurrent Setting: %s%s%s\r\n"
	"\r\n"
	"Enter choice (0 to quit): ", levels_set ? "\tc" : "\ty", lev_string, "\tn"
	);
  OLC_MODE(d) = ZEDIT_LEVELS;
}

/* The event handler */
void zedit_parse(struct descriptor_data *d, char *arg)
{
  int pos, number;

  switch (OLC_MODE(d)) {
  case ZEDIT_CONFIRM_SAVESTRING:
    switch (*arg) {
    case 'y':
    case 'Y':
      /* Save the zone in memory, hiding invisible people. */
      if (!zedit_save_internally(d)) {
        OLC_MODE(d) = ZEDIT_MAIN_MENU;
        write_to_output(d, "Save cancelled -- press return for the zone menu.\r\n");
        break;
      }
      if (CONFIG_OLC_SAVE) {
        if (zedit_save_to_disk(OLC_ZNUM(d)))
          write_to_output(d, "Saving zone info to disk.\r\n");
        else
          write_to_output(d, "Unable to save zone info to disk. The change is "
                             "still in memory.\r\n");
      } else
        write_to_output(d, "Saving zone info in memory.\r\n");

      mudlog(CMP, MAX(LVL_BUILDER, GET_INVIS_LEV(d->character)), TRUE, "OLC: %s edits zone info for room %d.", GET_NAME(d->character), OLC_NUM(d));
      /* FALL THROUGH */
    case 'n':
    case 'N':
      cleanup_olc(d, CLEANUP_ALL);
      break;
    default:
      write_to_output(d, "Invalid choice!\r\n");
      write_to_output(d, "Do you wish to save your changes? : ");
      break;
    }
    break;
   /* End of ZEDIT_CONFIRM_SAVESTRING */

  case ZEDIT_MAIN_MENU:
    switch (*arg) {
    case 'q':
    case 'Q':
      if (OLC_ZONE(d)->age || OLC_ZONE(d)->number) {
	write_to_output(d, "Do you wish to save your changes? : ");
	OLC_MODE(d) = ZEDIT_CONFIRM_SAVESTRING;
      } else {
	write_to_output(d, "No changes made.\r\n");
	cleanup_olc(d, CLEANUP_ALL);
      }
      break;
    case 'n':
    case 'N':
      /* New entry. */
      if (OLC_ZONE(d)->cmd[0].command == 'S') {
        /* first command */
        if (new_command(OLC_ZONE(d), 0) && start_change_command(d, 0)) {
	  zedit_disp_comtype(d);
	  OLC_ZONE(d)->age = 1;
          break;
	}
      }
      write_to_output(d, "What number in the list should the new command be? : ");
      OLC_MODE(d) = ZEDIT_NEW_ENTRY;
      break;
    case 'e':
    case 'E':
      /* Change an entry. */
      write_to_output(d, "Which command do you wish to change? : ");
      OLC_MODE(d) = ZEDIT_CHANGE_ENTRY;
      break;
    case 'd':
    case 'D':
      /* Delete an entry. */
      write_to_output(d, "Which command do you wish to delete? : ");
      OLC_MODE(d) = ZEDIT_DELETE_ENTRY;
      break;
    case 'z':
    case 'Z':
      /* Edit zone name. */
      write_to_output(d, "Enter new zone name : ");
      OLC_MODE(d) = ZEDIT_ZONE_NAME;
      break;
    case '1':
      /* Edit zone builders. */
      write_to_output(d, "Enter new builders list : ");
      OLC_MODE(d) = ZEDIT_ZONE_BUILDERS;
      break;
    case 'b':
    case 'B':
      /* Edit bottom of zone. */
      if (GET_LEVEL(d->character) < LVL_IMPL)
	zedit_disp_menu(d);
      else {
	write_to_output(d, "Enter new bottom of zone : ");
	OLC_MODE(d) = ZEDIT_ZONE_BOT;
      }
      break;
    case 't':
    case 'T':
      /* Edit top of zone. */
      if (GET_LEVEL(d->character) < LVL_IMPL)
	zedit_disp_menu(d);
      else {
	write_to_output(d, "Enter new top of zone : ");
	OLC_MODE(d) = ZEDIT_ZONE_TOP;
      }
      break;
    case 'l':
    case 'L':
      /* Edit zone lifespan. */
      write_to_output(d, "Enter new zone lifespan : ");
      OLC_MODE(d) = ZEDIT_ZONE_LIFE;
      break;
    case 'r':
    case 'R':
      /* Edit zone reset mode. */
      write_to_output(d, "\r\n"
		"0) Never reset\r\n"
		"1) Reset only when no players in zone\r\n"
		"2) Normal reset\r\n"
		"Enter new zone reset type : ");
      OLC_MODE(d) = ZEDIT_ZONE_RESET;
      break;
    case 'f':
    case 'F':
      zedit_disp_flag_menu(d);
      break;
    case 'm':
    case 'M':
      /*** Edit zone level restrictions (sub-menu) ***/
      zedit_disp_levels(d);
      break;
    default:
      zedit_disp_menu(d);
      break;
    }
    break;
    /* End of ZEDIT_MAIN_MENU */

/*-------------------------------------------------------------------*/
  case ZEDIT_LEVELS:
    switch (*arg) {
    case '1': write_to_output(d, "Enter the min level for this zone (0-%d, -1 = none): ", (LVL_IMMORT-1));
              OLC_MODE(d) = ZEDIT_LEV_MIN;
              break;

    case '2': write_to_output(d, "Enter the max level for this zone (0-%d, -1 = none): ", (LVL_IMMORT-1));
              OLC_MODE(d) = ZEDIT_LEV_MAX;
              break;

    case '3': OLC_ZONE(d)->min_level = -1;
              OLC_ZONE(d)->max_level = -1;
              OLC_ZONE(d)->number = 1;
              zedit_disp_menu(d);
              break;

    case '0':
      zedit_disp_menu(d);
      break;

    default: write_to_output(d, "Invalid choice!\r\n");
             break;
    }
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_LEV_MIN:
    pos = atoi(arg);
    OLC_ZONE(d)->min_level = MIN(MAX(pos,-1), 100);
    OLC_ZONE(d)->number = 1;
    zedit_disp_levels(d);
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_LEV_MAX:
    pos = atoi(arg);
    OLC_ZONE(d)->max_level = MIN(MAX(pos,-1), 100);
    OLC_ZONE(d)->number = 1;
    zedit_disp_levels(d);
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_NEW_ENTRY:
    /* Get the line number and insert the new line. */
    pos = atoi(arg);
    if (isdigit(*arg) && new_command(OLC_ZONE(d), pos)) {
      if (start_change_command(d, pos)) {
	zedit_disp_comtype(d);
	OLC_ZONE(d)->age = 1;
      }
    } else
      zedit_disp_menu(d);
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_DELETE_ENTRY:
    /* Get the line number and delete the line. */
    pos = atoi(arg);
    if (isdigit(*arg) && pos >= 0 && pos < count_commands(OLC_ZONE(d)->cmd)) {
      zedit_detach_deleted_row_dependents(OLC_ZONE(d)->cmd, pos);
      delete_zone_command(OLC_ZONE(d), pos);
      OLC_ZONE(d)->age = 1;
    }
    zedit_disp_menu(d);
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_CHANGE_ENTRY:
    /* Parse the input for which line to edit, and goto next quiz. Abort edit,
       and return to main menu idea from Mark Garringer zizazat@hotmail.com */
    if (toupper(*arg) == 'A') {
      if (OLC_CMD(d).command == 'N') {
        OLC_CMD(d).command = '*';
        OLC_CMD(d).orig_cmd = '\0';
      }
      zedit_disp_menu(d);
      break;
    }

    pos = atoi(arg);
    if (isdigit(*arg) && start_change_command(d, pos)) {
      zedit_disp_comtype(d);
      OLC_ZONE(d)->age = 1;
    } else
      zedit_disp_menu(d);
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_COMMAND_TYPE:
    /* Parse the input for which type of command this is, and goto next quiz.
     * Validate the candidate before mutating the row so rejected input (such
     * as 'S', the list terminator) cannot truncate the draft and hide later
     * commands from concurrent deletion renumbering. */
    {
      char cmd = toupper(*arg);

      if (!cmd || (strchr("MOPEDGRTV", cmd) == NULL)) {
        write_to_output(d, "Invalid choice, try again : ");
      } else {
        if (cmd != OLC(d)->zedit_edit_cmd) {
          zedit_detach_on_type_change(d, cmd);
          OLC_CMD(d).cmd_id = 0;
          OLC(d)->zedit_edit_id = 0;
          /* Clear stale numeric arguments from the previous command type (or
           * newly inserted 'N' slot) before the builder sits at ZEDIT_IF_FLAG
           * or ZEDIT_ARG1..3, so concurrent mobile/object/trigger/room edits
           * cannot falsely match or shift unrelated rnums mid-edit.  Use -1
           * for mob/obj rnums (avoiding both delete and add-shift checks) and
           * NOTHING for T.arg2 (matching dg_olc.c's != NOTHING guard). */
          switch (cmd) {
          case 'M':
          case 'O':
            OLC_CMD(d).arg1 = -1;
            OLC_CMD(d).arg2 = 0;
            OLC_CMD(d).arg3 = real_room(OLC_NUM(d));
            break;
          case 'G':
          case 'E':
            OLC_CMD(d).arg1 = -1;
            OLC_CMD(d).arg2 = 0;
            OLC_CMD(d).arg3 = 0;
            break;
          case 'P':
            OLC_CMD(d).arg1 = -1;
            OLC_CMD(d).arg2 = 0;
            OLC_CMD(d).arg3 = -1;
            break;
          case 'D':
            OLC_CMD(d).arg1 = real_room(OLC_NUM(d));
            OLC_CMD(d).arg2 = 0;
            OLC_CMD(d).arg3 = 0;
            break;
          case 'R':
            OLC_CMD(d).arg1 = real_room(OLC_NUM(d));
            OLC_CMD(d).arg2 = -1;
            OLC_CMD(d).arg3 = 0;
            break;
          case 'T':
            OLC_CMD(d).arg1 = 0;
            OLC_CMD(d).arg2 = NOTHING;
            OLC_CMD(d).arg3 = real_room(OLC_NUM(d));
            break;
          case 'V':
            OLC_CMD(d).arg1 = 0;
            OLC_CMD(d).arg2 = 0;
            OLC_CMD(d).arg3 = real_room(OLC_NUM(d));
            break;
          default:
            break;
          }
        } else if (cmd == 'D' || cmd == 'R' || cmd == 'T' || cmd == 'V') {
          OLC_CMD(d).cmd_id = 0;
          OLC(d)->zedit_edit_id = 0;
        }
        OLC_CMD(d).command = cmd;
        OLC_CMD(d).orig_cmd = '\0';
        if (cmd == 'T' || cmd == 'V' || cmd == 'M' || cmd == 'O')
          OLC_CMD(d).arg3 = real_room(OLC_NUM(d));
        else if (cmd == 'D' || cmd == 'R')
          OLC_CMD(d).arg1 = real_room(OLC_NUM(d));
        free(OLC_CMD(d).sarg1);
        OLC_CMD(d).sarg1 = NULL;
        free(OLC_CMD(d).sarg2);
        OLC_CMD(d).sarg2 = NULL;
        if (OLC_VAL(d)) {	/* If there was a previous command. */
          if (OLC_CMD(d).command == 'T' || OLC_CMD(d).command == 'V') {
            OLC_CMD(d).if_flag = 1;
            zedit_disp_arg1(d);
          } else {
            write_to_output(d, "Is this command dependent on the success of the previous one? (y/n)\r\n");
            OLC_MODE(d) = ZEDIT_IF_FLAG;
          }
        } else {	/* Draft row 0. */
          /* A row loaded from live keeps its live slot on save, and that slot
           * can follow another room's command: preserve its if_flag. */
          if (!OLC_CMD(d).orig_cmd_id)
            OLC_CMD(d).if_flag = 0;
          zedit_disp_arg1(d);
        }
      }
    }
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_IF_FLAG:
    /* Parse the input for the if flag, and goto next quiz. */
    switch (*arg) {
    case 'y':
    case 'Y':
      OLC_CMD(d).if_flag = 1;
      break;
    case 'n':
    case 'N':
      OLC_CMD(d).if_flag = 0;
      break;
    default:
      write_to_output(d, "Try again : ");
      return;
    }
    if (OLC_CMD(d).command == 'P' &&
        OLC(d)->zedit_edit_cmd == 'P' &&
        OLC(d)->zedit_edit_if_flag && !OLC_CMD(d).if_flag) {
      obj_rnum old_obj = real_object(OLC(d)->zedit_edit_arg1_vnum);
      zedit_detach_obj_dependents(OLC_ZONE(d)->cmd, OLC_VAL(d),
                                  old_obj != NOTHING, old_obj);
      OLC_CMD(d).cmd_id = 0;
      OLC(d)->zedit_edit_id = 0;
    }
    zedit_disp_arg1(d);
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_ARG1:
    /* Parse the input for arg1, and goto next quiz. */
    if (!isdigit(*arg)) {
      write_to_output(d, "Must be a numeric value, try again : ");
      return;
    }
    switch (OLC_CMD(d).command) {
    case 'M':
      if ((pos = real_mobile(atoi(arg))) != NOBODY) {
	int same_owner = (OLC(d)->zedit_edit_cmd == 'M' &&
			  OLC(d)->zedit_edit_arg1_vnum == mob_index[pos].vnum);
	OLC_CMD(d).arg1 = pos;
	if (!same_owner) {
	  if (OLC(d)->zedit_edit_cmd == 'M')
	    zedit_detach_mob_dependents(OLC_ZONE(d)->cmd, OLC_VAL(d));
	  OLC_CMD(d).cmd_id = 0;
	  OLC(d)->zedit_edit_id = 0;
	}
	zedit_disp_arg2(d);
      } else
	write_to_output(d, "That mobile does not exist, try again : ");
      break;
    case 'O':
    case 'P':
    case 'E':
    case 'G':
      if ((pos = real_object(atoi(arg))) != NOTHING) {
	char cur_cmd = OLC_CMD(d).command;
	int same_owner = (OLC(d)->zedit_edit_cmd == cur_cmd &&
			  OLC(d)->zedit_edit_arg1_vnum == obj_index[pos].vnum);
	OLC_CMD(d).arg1 = pos;
	if (!same_owner) {
	  if (OLC(d)->zedit_edit_cmd == cur_cmd) {
	    if (cur_cmd == 'O') {
	      zedit_detach_obj_dependents(OLC_ZONE(d)->cmd, OLC_VAL(d),
					  FALSE, NOTHING);
	    } else {
	      obj_rnum old_obj = real_object(OLC(d)->zedit_edit_arg1_vnum);
	      zedit_detach_obj_dependents(OLC_ZONE(d)->cmd, OLC_VAL(d),
					  old_obj != NOTHING, old_obj);
	    }
	  }
	  zedit_detach_obj_dependents(OLC_ZONE(d)->cmd, OLC_VAL(d), TRUE, pos);
	  OLC_CMD(d).cmd_id = 0;
	  OLC(d)->zedit_edit_id = 0;
	}
	zedit_disp_arg2(d);
      } else
	write_to_output(d, "That object does not exist, try again : ");
      break;
    case 'T':
    case 'V':
      if (atoi(arg)<MOB_TRIGGER || atoi(arg)>WLD_TRIGGER)
        write_to_output(d, "Invalid input.");
      else {
       OLC_CMD(d).arg1 = atoi(arg);
        zedit_disp_arg2(d);
      }
      break;
    case 'D':
    case 'R':
    default:
      /* We should never get here. */
      cleanup_olc(d, CLEANUP_ALL);
      mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: OLC: zedit_parse(): case ARG1: Ack!");
      write_to_output(d, "Oops...\r\n");
      break;
    }
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_ARG2:
    /* Parse the input for arg2, and goto next quiz. */
    if (!isdigit(*arg)) {
      write_to_output(d, "Must be a numeric value, try again : ");
      return;
    }
    switch (OLC_CMD(d).command) {
    case 'M':
    case 'O':
      OLC_CMD(d).arg2 = MIN(MAX_DUPLICATES, atoi(arg));
      OLC_CMD(d).arg3 = real_room(OLC_NUM(d));
      zedit_disp_menu(d);
      break;
    case 'G':
      OLC_CMD(d).arg2 = MIN(MAX_DUPLICATES, atoi(arg));
      zedit_disp_menu(d);
      break;
    case 'P':
    case 'E':
      OLC_CMD(d).arg2 = MIN(MAX_DUPLICATES, atoi(arg));
      zedit_disp_arg3(d);
      break;
    case 'V':
      OLC_CMD(d).arg2 = atoi(arg); /* context */
      OLC_CMD(d).arg3 = real_room(OLC_NUM(d));
      write_to_output(d, "Enter the global name : ");
      OLC_MODE(d) = ZEDIT_SARG1;
      break;
    case 'T':
      if (real_trigger(atoi(arg)) != NOTHING) {
        OLC_CMD(d).arg2 = real_trigger(atoi(arg)); /* trigger */
        OLC_CMD(d).arg3 = real_room(OLC_NUM(d));
        zedit_disp_menu(d);
      } else
        write_to_output(d, "That trigger does not exist, try again : ");
      break;
    case 'D':
      pos = atoi(arg);
      /* Only offer active directions.  reset_zone() keeps existing diagonal D
       * commands while diagonals are off, but new ones shouldn't target an
       * inactive exit -- and with diagonals on, DIR_COUNT itself is one past
       * dir_option[] and past the end of dirs[]. */
      if (pos < 0 || pos >= DIR_COUNT)
	write_to_output(d, "Try again : ");
      else {
	OLC_CMD(d).arg2 = pos;
	zedit_disp_arg3(d);
      }
      break;
    case 'R':
      if ((pos = real_object(atoi(arg))) != NOTHING) {
	OLC_CMD(d).arg2 = pos;
	zedit_disp_menu(d);
      } else
	write_to_output(d, "That object does not exist, try again : ");
      break;
    default:
      /* We should never get here, but just in case. */
      cleanup_olc(d, CLEANUP_ALL);
      mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: OLC: zedit_parse(): case ARG2: Ack!");
      write_to_output(d, "Oops...\r\n");
      break;
    }
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_ARG3:
    /* Parse the input for arg3, and go back to main menu. */
    if (!isdigit(*arg)) {
      write_to_output(d, "Must be a numeric value, try again : ");
      return;
    }
    switch (OLC_CMD(d).command) {
    case 'E':
      pos = atoi(arg) - 1;
      /* Count number of wear positions. */
      if (pos < 0 || pos >= NUM_WEARS)
	write_to_output(d, "Try again : ");
      else {
	OLC_CMD(d).arg3 = pos;
	zedit_disp_menu(d);
      }
      break;
    case 'P':
      if ((pos = real_object(atoi(arg))) != NOTHING) {
	int same_container = (OLC(d)->zedit_edit_cmd == 'P' &&
			      OLC(d)->zedit_edit_arg3_vnum == obj_index[pos].vnum);
	OLC_CMD(d).arg3 = pos;
	if (!same_container && OLC(d)->zedit_edit_cmd == 'P') {
	  zedit_detach_obj_dependents(OLC_ZONE(d)->cmd, OLC_VAL(d),
				      TRUE, OLC_CMD(d).arg1);
	  OLC_CMD(d).cmd_id = 0;
	  OLC(d)->zedit_edit_id = 0;
	}
	zedit_disp_menu(d);
      } else
	write_to_output(d, "That object does not exist, try again : ");
      break;
    case 'D':
      pos = atoi(arg);
      if (pos < 0 || pos > 2)
	write_to_output(d, "Try again : ");
      else {
	OLC_CMD(d).arg3 = pos;
	zedit_disp_menu(d);
      }
      break;
    case 'M':
    case 'O':
    case 'G':
    case 'R':
    case 'T':
    case 'V':
    default:
      /* We should never get here, but just in case. */
      cleanup_olc(d, CLEANUP_ALL);
      mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: OLC: zedit_parse(): case ARG3: Ack!");
      write_to_output(d, "Oops...\r\n");
      break;
    }
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_SARG1:
    if (strlen(arg)) {
      free(OLC_CMD(d).sarg1);
      OLC_CMD(d).sarg1 = strdup(arg);
      OLC_MODE(d) = ZEDIT_SARG2;
      write_to_output(d, "Enter the global value : ");
    } else
      write_to_output(d, "Must have some name to assign : ");
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_SARG2:
    if (strlen(arg)) {
      free(OLC_CMD(d).sarg2);
      OLC_CMD(d).sarg2 = strdup(arg);
      zedit_disp_menu(d);
    } else
      write_to_output(d, "Must have some value to set it to :");
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_ZONE_NAME:
    /* Add new name and return to main menu. */
    if (genolc_checkstring(d, arg)) {
      if (OLC_ZONE(d)->name)
        free(OLC_ZONE(d)->name);
      else
        log("SYSERR: OLC: ZEDIT_ZONE_NAME: no name to free!");
      OLC_ZONE(d)->name = strdup(arg);
      OLC_ZONE(d)->number = 1;
    }
    zedit_disp_menu(d);
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_ZONE_BUILDERS:
    /* Add new builders list and return to main menu. */
    if (genolc_checkstring(d, arg)) {
      if (OLC_ZONE(d)->builders)
        free(OLC_ZONE(d)->builders);
      else
        log("SYSERR: OLC: ZEDIT_ZONE_BUILDERS: no builders list to free!");
      OLC_ZONE(d)->builders = strdup(arg);
      OLC_ZONE(d)->number = 1;
    }
    zedit_disp_menu(d);
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_ZONE_RESET:
    /* Parse and add new reset_mode and return to main menu. */
    pos = atoi(arg);
    if (!isdigit(*arg) || pos < 0 || pos > 2)
      write_to_output(d, "Try again (0-2) : ");
    else {
      OLC_ZONE(d)->reset_mode = pos;
      OLC_ZONE(d)->number = 1;
      zedit_disp_menu(d);
    }
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_ZONE_LIFE:
    /* Parse and add new lifespan and return to main menu. */
    pos = atoi(arg);
    if (!isdigit(*arg) || pos < 0 || pos > 240)
      write_to_output(d, "Try again (0-240) : ");
    else {
      OLC_ZONE(d)->lifespan = pos;
      OLC_ZONE(d)->number = 1;
      zedit_disp_menu(d);
    }
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_ZONE_FLAGS:
    number = atoi(arg);
    if (number < 0 || number > NUM_ZONE_FLAGS) {
      write_to_output(d, "That is not a valid choice!\r\n");
      zedit_disp_flag_menu(d);
    } else if (number == 0) {
      zedit_disp_menu(d);
      break;
      }
    else {
      /*
       * Toggle the bit.
       */
      TOGGLE_BIT_AR(OLC_ZONE(d)->zone_flags, number - 1);
      OLC_ZONE(d)->number = 1;
      zedit_disp_flag_menu(d);
    }
    return;

/*-------------------------------------------------------------------*/
  case ZEDIT_ZONE_BOT:
    /* Parse and add new bottom room in zone and return to main menu. */
    if (OLC_ZNUM(d) == 0)
      OLC_ZONE(d)->bot = LIMIT(atoi(arg), 0, OLC_ZONE(d)->top);
    else
      OLC_ZONE(d)->bot = LIMIT(atoi(arg), zone_table[OLC_ZNUM(d) - 1].top + 1, OLC_ZONE(d)->top);
    OLC_ZONE(d)->number = 1;
    zedit_disp_menu(d);
    break;

/*-------------------------------------------------------------------*/
  case ZEDIT_ZONE_TOP:
    /* Parse and add new top room in zone and return to main menu. */
    if (OLC_ZNUM(d) == top_of_zone_table)
      OLC_ZONE(d)->top = LIMIT(atoi(arg), genolc_zonep_bottom(OLC_ZONE(d)), 32000);
    else
      OLC_ZONE(d)->top = LIMIT(atoi(arg), genolc_zonep_bottom(OLC_ZONE(d)), genolc_zone_bottom(OLC_ZNUM(d) + 1) - 1);
    OLC_ZONE(d)->number = 1;
    zedit_disp_menu(d);
    break;

  default:
    /* We should never get here, but just in case... */
    cleanup_olc(d, CLEANUP_ALL);
    mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: OLC: zedit_parse(): Reached default case!");
    write_to_output(d, "Oops...\r\n");
    break;
  }
}
