/**************************************************************************
*  File: genzon.c                                          Part of tbaMUD *
*  Usage: Generic OLC Library - Zones.                                    *
*                                                                         *
*  Copyright 1996 by Harvey Gilpin, 1997-2001 by George Greer.            *
**************************************************************************/

#include "conf.h"
#include "sysdep.h"
#include "structs.h"
#include "utils.h"
#include "db.h"
#include "genolc.h"
#include "genzon.h"
#include "dg_scripts.h"

/* local functions */
static void remove_cmd_from_list(struct reset_com **list, int pos);

static unsigned long next_zone_cmd_id = 0;
void (*genzon_on_live_cmd_deleted)(zone_rnum znum, unsigned long cmd_id) = NULL;

unsigned long genzon_next_cmd_id(void)
{
  if (++next_zone_cmd_id == 0)
    next_zone_cmd_id = 1;
  return next_zone_cmd_id;
}

void zone_room_group_init(struct zone_room_group_state *st)
{
  st->cmd_room = NOWHERE;
  st->mob_room = NOWHERE;
  st->tmob_room = NOWHERE;
  st->tobj_room = NOWHERE;
  st->last_mob_cmd_room = NOWHERE;
  st->last_tmob_cmd_room = NOWHERE;
  st->last_tobj_cmd_room = NOWHERE;
  st->last_cmd = ZRG_NO;
  st->has_mob = ZRG_NO;
  st->tmob_state = ZRG_NO;
  st->tobj_state = ZRG_NO;
  st->obj_rooms = NULL;
  st->num_obj_rooms = 0;
  st->cap_obj_rooms = 0;
  st->mobs = NULL;
  st->num_mobs = 0;
  st->cap_mobs = 0;
}

void zone_room_group_free(struct zone_room_group_state *st)
{
  free(st->obj_rooms);
  st->obj_rooms = NULL;
  st->num_obj_rooms = 0;
  st->cap_obj_rooms = 0;
  free(st->mobs);
  st->mobs = NULL;
  st->num_mobs = 0;
  st->cap_mobs = 0;
}

static enum zone_room_group_tri
zrg_state_set(enum zone_room_group_tri cur, enum zone_room_group_tri val)
{
  if (cur == ZRG_YES || val == ZRG_YES)
    return ZRG_YES;
  return (cur == ZRG_MAYBE || val == ZRG_MAYBE) ? ZRG_MAYBE : ZRG_NO;
}

static enum zone_room_group_tri
zrg_state_clear(enum zone_room_group_tri cur, bool maybe_cond)
{
  if (!maybe_cond || cur == ZRG_NO)
    return ZRG_NO;
  return ZRG_MAYBE;
}

static void zone_room_group_count_objs(const struct zone_room_group_state *st,
                                       int obj_rnum,
                                       int *min_live, int *max_live)
{
  int i;

  *min_live = 0;
  *max_live = 0;
  for (i = 0; i < st->num_obj_rooms; i++) {
    if (st->obj_rooms[i].alive && st->obj_rooms[i].obj_rnum == obj_rnum) {
      (*max_live)++;
      if (!st->obj_rooms[i].uncertain)
        (*min_live)++;
    }
  }
}

static void zone_room_group_count_mobs(const struct zone_room_group_state *st,
                                       int mob_rnum,
                                       int *min_live, int *max_live)
{
  int i;

  *min_live = 0;
  *max_live = 0;
  for (i = 0; i < st->num_mobs; i++) {
    if (st->mobs[i].mob_rnum == mob_rnum) {
      (*max_live)++;
      if (!st->mobs[i].uncertain)
        (*min_live)++;
    }
  }
}

static void zone_room_group_record_mob(struct zone_room_group_state *st,
                                       int mob_rnum, bool uncertain)
{
  if (st->num_mobs >= st->cap_mobs) {
    int new_cap = st->cap_mobs ? st->cap_mobs * 2 : 16;
    RECREATE(st->mobs, struct zone_room_group_mob, new_cap);
    st->cap_mobs = new_cap;
  }
  st->mobs[st->num_mobs].mob_rnum = mob_rnum;
  st->mobs[st->num_mobs].uncertain = uncertain;
  st->num_mobs++;
}

static int zone_room_group_record_obj(struct zone_room_group_state *st,
                                      int obj_rnum, room_rnum room,
                                      int parent, bool on_floor,
                                      bool uncertain)
{
  int idx;

  if (st->num_obj_rooms >= st->cap_obj_rooms) {
    int new_cap = st->cap_obj_rooms ? st->cap_obj_rooms * 2 : 16;
    RECREATE(st->obj_rooms, struct zone_room_group_obj, new_cap);
    st->cap_obj_rooms = new_cap;
  }
  idx = st->num_obj_rooms++;
  st->obj_rooms[idx].obj_rnum = obj_rnum;
  st->obj_rooms[idx].room = room;
  st->obj_rooms[idx].parent = parent;
  st->obj_rooms[idx].on_floor = on_floor;
  st->obj_rooms[idx].alive = TRUE;
  st->obj_rooms[idx].uncertain = uncertain;
  return idx;
}

static void zone_room_group_remove_floor_obj(struct zone_room_group_state *st,
                                             int obj_rnum, room_rnum room,
                                             bool maybe_cond)
{
  int i, j;

  if (room == NOWHERE)
    return;

  /* Remove the oldest surviving floor instance in room, matching reset_zone()'s
   * get_obj_in_list_num(arg2, world[arg1].contents), and cascade removal to
   * any nested P contents inside it (mirroring extract_obj()).  When R itself
   * is gated on an uncertain predecessor or hits an uncertain floor instance,
   * keep surviving instances alive (so P doesn't drift off a container that
   * may still exist) while marking the first affected definite candidate and
   * its nested children uncertain so min_live stays a sound lower bound. */
  for (i = 0; i < st->num_obj_rooms; i++) {
    if (st->obj_rooms[i].alive &&
        st->obj_rooms[i].on_floor &&
        st->obj_rooms[i].obj_rnum == obj_rnum &&
        st->obj_rooms[i].room == room) {
      if (!maybe_cond && !st->obj_rooms[i].uncertain) {
        st->obj_rooms[i].alive = FALSE;
        for (j = i + 1; j < st->num_obj_rooms; j++) {
          if (st->obj_rooms[j].alive &&
              st->obj_rooms[j].parent >= 0 &&
              !st->obj_rooms[st->obj_rooms[j].parent].alive)
            st->obj_rooms[j].alive = FALSE;
        }
        return;
      }

      /* Uncertain removal: degrade the first definite matching floor instance
       * (if any) and its nested children to uncertain rather than marking dead. */
      for (; i < st->num_obj_rooms; i++) {
        if (st->obj_rooms[i].alive &&
            st->obj_rooms[i].on_floor &&
            st->obj_rooms[i].obj_rnum == obj_rnum &&
            st->obj_rooms[i].room == room &&
            !st->obj_rooms[i].uncertain) {
          st->obj_rooms[i].uncertain = TRUE;
          for (j = i + 1; j < st->num_obj_rooms; j++) {
            if (st->obj_rooms[j].alive &&
                st->obj_rooms[j].parent >= 0 &&
                st->obj_rooms[st->obj_rooms[j].parent].uncertain)
              st->obj_rooms[j].uncertain = TRUE;
          }
          return;
        }
      }
      return;
    }
  }
}

/* Classify which room owns cmd while mirroring reset_zone()'s last_cmd,
 * mob/tmob/tobj registers, global load counts, and surviving container
 * instances (including nested R removals) so G/E, P (resolved via P.arg3's
 * latest surviving load room when known), and MOB/OBJ T/V stay grouped with
 * their owning load rather than drifting onto whatever room preceded them. */
room_rnum zone_room_group_step(struct zone_room_group_state *st,
                               const struct reset_com *cmd)
{
  room_rnum owner;
  bool maybe_cond;
  enum zone_room_group_tri next_ok;

  /* Mirror reset_zone(): a command gated on a definitely failed predecessor is
   * skipped without mutating registers or world counts. */
  if (cmd->if_flag && st->last_cmd == ZRG_NO) {
    switch (cmd->command) {
    case 'M':
      st->cmd_room = (room_rnum)cmd->arg3;
      st->last_mob_cmd_room = st->cmd_room;
      st->last_tmob_cmd_room = st->cmd_room;
      st->last_tobj_cmd_room = NOWHERE;
      return st->cmd_room;
    case 'O':
      st->cmd_room = (room_rnum)cmd->arg3;
      st->last_tmob_cmd_room = NOWHERE;
      st->last_tobj_cmd_room = st->cmd_room;
      return st->cmd_room;
    case 'G':
    case 'E':
      if (st->last_mob_cmd_room != NOWHERE)
        owner = st->last_mob_cmd_room;
      else if (st->mob_room != NOWHERE)
        owner = st->mob_room;
      else
        owner = st->cmd_room;
      st->last_tmob_cmd_room = NOWHERE;
      st->last_tobj_cmd_room = owner;
      return owner;
    case 'P':
      owner = (st->last_tobj_cmd_room != NOWHERE)
                ? st->last_tobj_cmd_room
                : st->cmd_room;
      st->last_tmob_cmd_room = NOWHERE;
      st->last_tobj_cmd_room = owner;
      return owner;
    case 'T':
    case 'V':
      if (cmd->arg1 == MOB_TRIGGER && st->last_tmob_cmd_room != NOWHERE)
        return st->last_tmob_cmd_room;
      if (cmd->arg1 == OBJ_TRIGGER && st->last_tobj_cmd_room != NOWHERE)
        return st->last_tobj_cmd_room;
      st->cmd_room = (room_rnum)cmd->arg3;
      return st->cmd_room;
    case 'D':
    case 'R':
      st->cmd_room = (room_rnum)cmd->arg1;
      st->last_tmob_cmd_room = NOWHERE;
      st->last_tobj_cmd_room = NOWHERE;
      return st->cmd_room;
    default:
      return st->cmd_room;
    }
  }

  maybe_cond = (cmd->if_flag && st->last_cmd == ZRG_MAYBE);
  next_ok = maybe_cond ? ZRG_MAYBE : ZRG_YES;

  switch (cmd->command) {
  case '*':
    st->last_cmd = ZRG_NO;
    return st->cmd_room;
  case 'M':
    {
      int min_mobs, max_mobs;

      st->cmd_room = (room_rnum)cmd->arg3;
      st->last_mob_cmd_room = st->cmd_room;
      st->last_tmob_cmd_room = st->cmd_room;
      st->last_tobj_cmd_room = NOWHERE;

      zone_room_group_count_mobs(st, cmd->arg1, &min_mobs, &max_mobs);
      if (min_mobs < cmd->arg2) {
        bool uncertain = maybe_cond || (max_mobs >= cmd->arg2);
        enum zone_room_group_tri res = uncertain ? ZRG_MAYBE : ZRG_YES;

        zone_room_group_record_mob(st, cmd->arg1, uncertain);
        st->mob_room = st->cmd_room;
        st->tmob_room = st->cmd_room;
        st->has_mob = zrg_state_set(st->has_mob, res);
        st->tmob_state = zrg_state_set(st->tmob_state, res);
        st->last_cmd = res;
      } else {
        /* Cap failure preserves mob/tmob in reset_zone() and sets last_cmd = 0. */
        st->last_cmd = ZRG_NO;
      }

      if (!maybe_cond) {
        st->tobj_room = NOWHERE;
        st->tobj_state = ZRG_NO;
      } else {
        st->tobj_state = zrg_state_clear(st->tobj_state, TRUE);
      }
      return st->cmd_room;
    }
  case 'O':
    {
      int min_objs, max_objs;

      st->cmd_room = (room_rnum)cmd->arg3;
      st->last_tmob_cmd_room = NOWHERE;
      st->last_tobj_cmd_room = st->cmd_room;

      zone_room_group_count_objs(st, cmd->arg1, &min_objs, &max_objs);
      if (min_objs < cmd->arg2) {
        bool uncertain = maybe_cond || (max_objs >= cmd->arg2);
        enum zone_room_group_tri res = uncertain ? ZRG_MAYBE : ZRG_YES;

        zone_room_group_record_obj(st, cmd->arg1, st->cmd_room, -1,
                                   st->cmd_room != NOWHERE, uncertain);
        st->tobj_room = st->cmd_room;
        st->tobj_state = zrg_state_set(st->tobj_state, res);
        st->last_cmd = res;
      } else {
        /* Cap failure preserves tobj in reset_zone() and sets last_cmd = 0. */
        st->last_cmd = ZRG_NO;
      }

      if (!maybe_cond) {
        st->tmob_room = NOWHERE;
        st->tmob_state = ZRG_NO;
      } else {
        st->tmob_state = zrg_state_clear(st->tmob_state, TRUE);
      }
      return st->cmd_room;
    }
  case 'G':
  case 'E':
    {
      int min_objs, max_objs;
      bool wear_ok;
      bool clear_maybe;

      owner = (st->mob_room != NOWHERE) ? st->mob_room : st->cmd_room;
      if (st->has_mob == ZRG_NO) {
        st->last_cmd = ZRG_NO;
        return owner;
      }

      st->last_tmob_cmd_room = NOWHERE;
      st->last_tobj_cmd_room = owner;
      wear_ok = (cmd->command == 'G' ||
                 (cmd->arg3 >= 0 && cmd->arg3 < NUM_WEARS));

      zone_room_group_count_objs(st, cmd->arg1, &min_objs, &max_objs);
      if (min_objs < cmd->arg2 && wear_ok) {
        bool uncertain = maybe_cond || (st->has_mob == ZRG_MAYBE) ||
                         (max_objs >= cmd->arg2);
        enum zone_room_group_tri res = uncertain ? ZRG_MAYBE : ZRG_YES;

        zone_room_group_record_obj(st, cmd->arg1, owner, -1, FALSE, uncertain);
        st->tobj_room = owner;
        st->tobj_state = zrg_state_set(st->tobj_state, res);
        st->last_cmd = res;
      } else {
        st->last_cmd = ZRG_NO;
      }

      clear_maybe = maybe_cond || (st->has_mob == ZRG_MAYBE);
      if (!clear_maybe) {
        st->tmob_room = NOWHERE;
        st->tmob_state = ZRG_NO;
      } else {
        st->tmob_state = zrg_state_clear(st->tmob_state, TRUE);
      }
      return owner;
    }
  case 'P':
    {
      int j, newest_idx = -1, cascade_parent = -1;
      bool has_definite_parent = FALSE, parent_ambiguous = FALSE;
      int min_objs, max_objs;

      /* reset_zone()'s P resolves arg3 via get_obj_num(), which finds the most
       * recently loaded surviving instance.  If that newest match is uncertain,
       * keep cascade_parent as -1 so R on an outer container cannot falsely
       * cascade-kill an object that may land in an older definite copy. */
      for (j = st->num_obj_rooms - 1; j >= 0; j--) {
        if (st->obj_rooms[j].alive && st->obj_rooms[j].obj_rnum == cmd->arg3) {
          if (newest_idx < 0)
            newest_idx = j;
          if (!st->obj_rooms[j].uncertain) {
            if (!parent_ambiguous)
              cascade_parent = j;
            has_definite_parent = TRUE;
            break;
          }
          parent_ambiguous = TRUE;
        }
      }

      if (newest_idx >= 0 && st->obj_rooms[newest_idx].room != NOWHERE)
        owner = st->obj_rooms[newest_idx].room;
      else
        owner = (cmd->if_flag && st->tobj_room != NOWHERE)
                  ? st->tobj_room
                  : st->cmd_room;

      st->last_tmob_cmd_room = NOWHERE;
      st->last_tobj_cmd_room = owner;

      zone_room_group_count_objs(st, cmd->arg1, &min_objs, &max_objs);
      if (min_objs < cmd->arg2) {
        bool uncertain = maybe_cond || !has_definite_parent ||
                         (max_objs >= cmd->arg2);
        enum zone_room_group_tri res = uncertain ? ZRG_MAYBE : ZRG_YES;
        bool clear_maybe = maybe_cond || !has_definite_parent;

        zone_room_group_record_obj(st, cmd->arg1, owner, cascade_parent, FALSE,
                                   uncertain);
        st->tobj_room = owner;
        st->tobj_state = zrg_state_set(st->tobj_state, res);
        st->last_cmd = res;
        if (!clear_maybe) {
          st->tmob_room = NOWHERE;
          st->tmob_state = ZRG_NO;
        } else {
          st->tmob_state = zrg_state_clear(st->tmob_state, TRUE);
        }
      } else {
        st->last_cmd = ZRG_NO;
        if (!maybe_cond) {
          st->tmob_room = NOWHERE;
          st->tmob_state = ZRG_NO;
        } else {
          st->tmob_state = zrg_state_clear(st->tmob_state, TRUE);
        }
      }
      return owner;
    }
  case 'T':
  case 'V':
    if (cmd->arg1 == MOB_TRIGGER) {
      if (st->tmob_state == ZRG_YES)
        st->last_cmd = next_ok;
      else if (st->tmob_state == ZRG_MAYBE && st->last_cmd == ZRG_NO)
        st->last_cmd = ZRG_MAYBE;
      if (st->tmob_room != NOWHERE)
        return st->tmob_room;
    } else if (cmd->arg1 == OBJ_TRIGGER) {
      if (st->tobj_state == ZRG_YES)
        st->last_cmd = next_ok;
      else if (st->tobj_state == ZRG_MAYBE && st->last_cmd == ZRG_NO)
        st->last_cmd = ZRG_MAYBE;
      if (st->tobj_room != NOWHERE)
        return st->tobj_room;
    } else if (cmd->arg1 == WLD_TRIGGER) {
      if ((room_rnum)cmd->arg3 != NOWHERE && top_of_world != NOWHERE &&
          (room_rnum)cmd->arg3 <= top_of_world)
        st->last_cmd = next_ok;
      else
        st->last_cmd = ZRG_NO;
    }
    st->cmd_room = (room_rnum)cmd->arg3;
    return st->cmd_room;
  case 'D':
    st->cmd_room = (room_rnum)cmd->arg1;
    st->last_tmob_cmd_room = NOWHERE;
    st->last_tobj_cmd_room = NOWHERE;
    if (!maybe_cond) {
      st->tmob_room = NOWHERE;
      st->tmob_state = ZRG_NO;
      st->tobj_room = NOWHERE;
      st->tobj_state = ZRG_NO;
    } else {
      st->tmob_state = zrg_state_clear(st->tmob_state, TRUE);
      st->tobj_state = zrg_state_clear(st->tobj_state, TRUE);
    }
    st->last_cmd = next_ok;
    return st->cmd_room;
  case 'R':
    st->cmd_room = (room_rnum)cmd->arg1;
    st->last_tmob_cmd_room = NOWHERE;
    st->last_tobj_cmd_room = NOWHERE;
    zone_room_group_remove_floor_obj(st, cmd->arg2, st->cmd_room, maybe_cond);
    if (!maybe_cond) {
      st->tmob_room = NOWHERE;
      st->tmob_state = ZRG_NO;
      st->tobj_room = NOWHERE;
      st->tobj_state = ZRG_NO;
    } else {
      st->tmob_state = zrg_state_clear(st->tmob_state, TRUE);
      st->tobj_state = zrg_state_clear(st->tobj_state, TRUE);
    }
    st->last_cmd = next_ok;
    return st->cmd_room;
  default:
    st->last_cmd = ZRG_NO;
    return st->cmd_room;
  }
}

/* real zone of room/mobile/object/shop given */
zone_rnum real_zone_by_thing(room_vnum vznum)
{
  zone_rnum bot, top, mid;
  int low, high;

  bot = 0;
  top = top_of_zone_table;

  if (genolc_zone_bottom(bot) > vznum || zone_table[top].top < vznum)
    return (NOWHERE);

  /* perform binary search on zone-table */
  while (bot <= top) {
    mid = (bot + top) / 2;

    /* Upper/lower bounds of the zone. */
    low = genolc_zone_bottom(mid);
    high = zone_table[mid].top;

    if (low <= vznum && vznum <= high)
      return mid;
    if (low > vznum)
      top = mid - 1;
    else
      bot = mid + 1;
  }
  return (NOWHERE);
}

zone_rnum create_new_zone(zone_vnum vzone_num, room_vnum bottom, room_vnum top, const char **error)
{
  FILE *fp;
  struct zone_data *zone;
  int i, max_zone;
  zone_rnum rznum;
  char buf[MAX_STRING_LENGTH];

#if CIRCLE_UNSIGNED_INDEX
  max_zone = 655;
  if (vzone_num == NOWHERE) {
#else
  max_zone = 327;
  if (vzone_num < 0) {
#endif
    *error = "You can't make negative zones.\r\n";
    return NOWHERE;
   } else if (vzone_num > max_zone) {
#if CIRCLE_UNSIGNED_INDEX
    *error = "New zone cannot be higher than 655.\r\n";
#else
    *error = "New zone cannot be higher than 327.\r\n";
#endif
    return NOWHERE;
  } else if (bottom > top) {
    *error = "Bottom room cannot be greater than top room.\r\n";
    return NOWHERE;
  } else if (bottom <= 0) {
    *error = "Bottom room cannot be less then 0.\r\n";
    return NOWHERE;
  } else if (top >= IDXTYPE_MAX) {
    *error = "Top greater than IDXTYPE_MAX. (Commonly 65535)\r\n";
    return NOWHERE;
  }

  for (i = 0; i <= top_of_zone_table; i++)
    if (zone_table[i].number == vzone_num) {
      *error = "That virtual zone already exists.\r\n";
      return NOWHERE;
     }

  /* Create the zone file. */
  snprintf(buf, sizeof(buf), "%s%d.zon", ZON_PREFIX, vzone_num);
  if (!(fp = fopen(buf, "w"))) {
    mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Can't write new zone file.");
    *error = "Could not write zone file.\r\n";
    return NOWHERE;
  }
  fprintf(fp, "#%d\nNone~\nNew Zone~\n%d %d 30 2\nS\n$\n", vzone_num, bottom, top);
  fclose(fp);

  /* Create the room file. */
  snprintf(buf, sizeof(buf), "%s%d.wld", WLD_PREFIX, vzone_num);
  if (!(fp = fopen(buf, "w"))) {
    mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Can't write new world file.");
    *error = "Could not write world file.\r\n";
    return NOWHERE;
  }
  fprintf(fp, "#%d\nThe Beginning~\nNot much here.\n~\n%d 0 0\nS\n$\n", bottom, vzone_num);
  fclose(fp);

  /* Create the mobile file. */
  snprintf(buf, sizeof(buf), "%s%d.mob", MOB_PREFIX, vzone_num);
  if (!(fp = fopen(buf, "w"))) {
    mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Can't write new mob file.");
    *error = "Could not write mobile file.\r\n";
    return NOWHERE;
  }
  fprintf(fp, "$\n");
  fclose(fp);

  /* Create the object file. */
  snprintf(buf, sizeof(buf), "%s%d.obj", OBJ_PREFIX, vzone_num);
  if (!(fp = fopen(buf, "w"))) {
    mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Can't write new obj file.");
    *error = "Could not write object file.\r\n";
    return NOWHERE;
  }
  fprintf(fp, "$\n");
  fclose(fp);

  /* Create the shop file. */
  snprintf(buf, sizeof(buf), "%s%d.shp", SHP_PREFIX, vzone_num);
  if (!(fp = fopen(buf, "w"))) {
    mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Can't write new shop file.");
    *error = "Could not write shop file.\r\n";
    return NOWHERE;
  }
  fprintf(fp, "$~\n");
  fclose(fp);

  /* Create the quests file */
  snprintf(buf, sizeof(buf), "%s%d.qst", QST_PREFIX, vzone_num);
  if (!(fp = fopen(buf, "w"))) {
    mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Can't write new quest file");
    *error = "Could not write quest file.\r\n";
    return NOWHERE;
  }
  fprintf(fp, "$~\n");
  fclose(fp);

  /* Create the trigger file. */
  snprintf(buf, sizeof(buf), "%s%d.trg", TRG_PREFIX, vzone_num);
  if (!(fp = fopen(buf, "w"))) {
    mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Can't write new trigger file");
    *error = "Could not write trigger file.\r\n";
    return NOWHERE;
  }
  fprintf(fp, "$~\n");
  fclose(fp);

  /* Update index files. */
  create_world_index(vzone_num, "qst");
  create_world_index(vzone_num, "zon");
  create_world_index(vzone_num, "wld");
  create_world_index(vzone_num, "mob");
  create_world_index(vzone_num, "obj");
  create_world_index(vzone_num, "shp");
  create_world_index(vzone_num, "trg");

  /* Make a new zone in memory. This was the source of all the zedit new
   * crashes. It was happily overwriting the stack.  This new loop by Andrew
   * Helm fixes that problem and is more understandable at the same time.
   *
   * The variable is 'top_of_zone_table_table + 2' because we need record 0
   * through top_of_zone (top_of_zone_table + 1 items) and a new one which
   * makes it top_of_zone_table + 2 elements large. */
  RECREATE(zone_table, struct zone_data, top_of_zone_table + 2);
  zone_table[top_of_zone_table + 1].number = 32000;

  if (vzone_num > zone_table[top_of_zone_table].number)
    rznum = top_of_zone_table + 1;
  else {
    int j, room;
    for (i = top_of_zone_table + 1; i > 0 && vzone_num < zone_table[i - 1].number; i--) {
      zone_table[i] = zone_table[i - 1];
      for (j = zone_table[i].bot; j <= zone_table[i].top; j++)
        if ((room = real_room(j)) != NOWHERE)
          world[room].zone++;
    }
rznum = i;
  }
  zone = &zone_table[rznum];

  /* Ok, insert the new zone here. */
  zone->name = strdup("New Zone");
  zone->number = vzone_num;
  zone->builders = strdup("None");
  zone->bot = bottom;
  zone->top = top;
  zone->lifespan = 30;
  zone->age = 0;
  zone->reset_mode = 2;
  zone->min_level = -1;
  zone->max_level = -1;

  for (i=0; i<ZN_ARRAY_MAX; i++)  zone->zone_flags[i] = 0;

  /* No zone commands, just terminate it with an 'S' */
  CREATE(zone->cmd, struct reset_com, 1);
  zone->cmd[0].command = 'S';

  top_of_zone_table++;

  add_to_save_list(zone->number, SL_ZON);
  return rznum;
}

void create_world_index(int znum, const char *type)
{
  FILE *newfile, *oldfile;
  char new_name[32], old_name[32], *prefix;
  int num, found = FALSE;
  char buf[MAX_STRING_LENGTH];
  char buf1[MAX_STRING_LENGTH];

  switch (*type) {
  case 'z':
    prefix = ZON_PREFIX;
    break;
  case 'w':
    prefix = WLD_PREFIX;
    break;
  case 'o':
    prefix = OBJ_PREFIX;
    break;
  case 'm':
    prefix = MOB_PREFIX;
    break;
  case 's':
    prefix = SHP_PREFIX;
    break;
  case 't':
    prefix = TRG_PREFIX;
    break;
  case 'q':
    prefix = QST_PREFIX;
    break;
  default:
    /* Caller messed up. */
    return;
  }

  snprintf(old_name, sizeof(old_name), "%sindex", prefix);
  snprintf(new_name, sizeof(new_name), "%snewindex", prefix);

  if (!(oldfile = fopen(old_name, "r"))) {
    mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Failed to open %s: %s",
           old_name, strerror(errno));
    return;
  } else if (!(newfile = fopen(new_name, "w"))) {
    mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Failed to open %s: %s",
           new_name, strerror(errno));
    fclose(oldfile);
    return;
  }

  /* Index contents must be in order: search through the old file for the right
   * place, insert the new file, then copy the rest over. */
  snprintf(buf1, sizeof(buf1), "%d.%s", znum, type);
  while (get_line(oldfile, buf, sizeof(buf))) {
    if (*buf == '$') {
      /* The following used to add a blank line, thanks to Brian Taylor for the fix. */
      fprintf(newfile, "%s", (!found ? strncat(buf1, "\n$\n", sizeof(buf1) - strlen(buf1) - 1) : "$\n"));
      break;
    } else if (!found) {
      sscanf(buf, "%d", &num);
      if (num > znum) {
	found = TRUE;
	fprintf(newfile, "%s\n", buf1);
      } else if (num == znum) {
        /* index file already had an entry for this zone. */
        fclose(oldfile);
        fclose(newfile);
        remove(new_name);
        return;
      }
    }
    fprintf(newfile, "%s\n", buf);
  }

  fclose(oldfile);

  /* The index names the zone files that will be booted, and the "$" that
   * ends it is the last thing written here, so a truncated one stops the
   * MUD coming back up at all: index_boot exits on the first index file
   * it reaches the end of without one. */
  if (fflush(newfile) == EOF || ferror(newfile)) {
    mudlog(BRF, LVL_IMPL, TRUE,
           "SYSERR: OLC: Error writing %s: %s",
           new_name, strerror(errno));
    fclose(newfile);
    if (!CONFIG_DEBUG_MODE)
      remove(new_name);
    return;
  }
  if (fclose(newfile) == EOF) {
    mudlog(BRF, LVL_IMPL, TRUE,
           "SYSERR: OLC: Error closing %s: %s",
           new_name, strerror(errno));
    if (!CONFIG_DEBUG_MODE)
      remove(new_name);
    return;
  }

  if (!genolc_install_file(new_name, old_name)) {
    mudlog(BRF, LVL_IMPL, TRUE,
           "SYSERR: OLC: Could not put %s in place: %s",
           old_name, strerror(errno));
  }
}

/* Rewrite one index file without znum's line. `complain` is FALSE for
 * index.mini, which a world is not obliged to have at all. */
static int strip_index_entry(const char *prefix, const char *index_name,
                             int znum, int complain)
{
  FILE *newfile, *oldfile;
  char new_name[48], old_name[48];
  int num, found = FALSE;
  char buf[MAX_STRING_LENGTH];

  snprintf(old_name, sizeof(old_name), "%s/%s", prefix, index_name);
  snprintf(new_name, sizeof(new_name), "%s/new%s", prefix, index_name);

  if (!(oldfile = fopen(old_name, "r"))) {
    /* index.mini is optional, so its absence is not a failure. Anything
     * other than absence -- unreadable, or an I/O error -- is, for either. */
    if (complain || errno != ENOENT) {
      mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Failed to open %s: %s.",
             old_name, strerror(errno));
      return FALSE;
    }
    return TRUE;
  } else if (!(newfile = fopen(new_name, "w"))) {
    mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Failed to open %s.", new_name);
    fclose(oldfile);
    return FALSE;
  }

  while (get_line(oldfile, buf, sizeof(buf))) {
    if (*buf == '$') {
      fprintf(newfile, "$\n");
      break;
    }
    if (!found && sscanf(buf, "%d", &num) == 1 && num == znum) {
      found = TRUE;   /* the line being removed; do not copy it */
      continue;
    }
    fprintf(newfile, "%s\n", buf);
  }

  fclose(newfile);
  fclose(oldfile);

  /* Only disturb the real index if there was something to take out of it. */
  if (found) {
    /* rename() replaces the old index in one step where it can, so the
     * file is never absent. Where it will not replace one that exists --
     * Windows -- the old one has to go first, and that is the one case that
     * can leave no index at all; the rewritten copy is then still in
     * new_name, and the log says so. */
    if (rename(new_name, old_name) != 0) {
      remove(old_name);
      if (rename(new_name, old_name) != 0) {
        mudlog(BRF, LVL_IMPL, TRUE, "SYSERR: OLC: Failed to install %s: %s. "
               "The rewritten index is in %s.", old_name, strerror(errno),
               new_name);
        return FALSE;
      }
    }
  } else
    remove(new_name);

  return TRUE;
}

/* Take a zone back out of the world index files: the inverse of
 * create_world_index. The files themselves are left for the caller. */
int remove_world_index(int znum, const char *type)
{
  char *prefix;

  switch (*type) {
  case 'z':
    prefix = ZON_PREFIX;
    break;
  case 'w':
    prefix = WLD_PREFIX;
    break;
  case 'o':
    prefix = OBJ_PREFIX;
    break;
  case 'm':
    prefix = MOB_PREFIX;
    break;
  case 's':
    prefix = SHP_PREFIX;
    break;
  case 't':
    prefix = TRG_PREFIX;
    break;
  case 'q':
    prefix = QST_PREFIX;
    break;
  default:
    /* Caller messed up. */
    return FALSE;
  }

  /* Both indexes, index.mini first, and stop if that half fails. A zone still
   * named in index.mini after its file has gone stops a -m boot dead, because
   * index_boot exits on a listed file it cannot open; but a zone merely absent
   * from index.mini is only not loaded in mini mode, which is harmless. Doing
   * the harmless one first and returning on failure is what keeps the
   * boot-critical index untouched when the pair cannot be completed. */
  if (!strip_index_entry(prefix, MINDEX_FILE, znum, FALSE))
    return FALSE;

  return strip_index_entry(prefix, INDEX_FILE, znum, TRUE);
}

void remove_room_zone_commands(zone_rnum zone, room_rnum room_num)
{
  int subcmd = 0;
  struct zone_room_group_state st;

  zone_room_group_init(&st);

  /* Delete all entries in zone_table that relate to this room so we can add
   * all the ones we have in their place. */
  while (zone_table[zone].cmd[subcmd].command != 'S') {
    room_rnum owner = zone_room_group_step(&st, &zone_table[zone].cmd[subcmd]);
    if (owner == room_num)
      remove_cmd_from_list(&zone_table[zone].cmd, subcmd);
    else
      subcmd++;
  }

  zone_room_group_free(&st);
}

void remove_zone_commands_by_ids(zone_rnum zone, const unsigned long *ids, int count)
{
  int subcmd = 0;

  if (!ids || count <= 0)
    return;

  while (zone_table[zone].cmd[subcmd].command != 'S') {
    unsigned long cid = zone_table[zone].cmd[subcmd].cmd_id;
    int matched = FALSE;

    if (cid != 0) {
      int i;
      for (i = 0; i < count; i++) {
        if (ids[i] == cid) {
          matched = TRUE;
          break;
        }
      }
    }

    if (matched)
      remove_cmd_from_list(&zone_table[zone].cmd, subcmd);
    else
      subcmd++;
  }
}

/* Save all the zone_table for this zone to disk.  This function now writes
 * simple comments in the form of (<name>) to each record.  A header for each
 * field is also there. */
int save_zone(zone_rnum zone_num)
{
  int subcmd, arg1 = -1, arg2 = -1, arg3 = -1, flag_tot=0, i;
  char fname[128], oldname[128];
  const char *comment = NULL;
  FILE *zfile;
  char zbuf1[MAX_STRING_LENGTH], zbuf2[MAX_STRING_LENGTH];
  char zbuf3[MAX_STRING_LENGTH], zbuf4[MAX_STRING_LENGTH];

#if CIRCLE_UNSIGNED_INDEX
  if (zone_num == NOWHERE || zone_num > top_of_zone_table) {
#else
  if (zone_num < 0 || zone_num > top_of_zone_table) {
#endif
    log("SYSERR: GenOLC: save_zone: Invalid real zone number %d. (0-%d)", zone_num, top_of_zone_table);
    return FALSE;
  }

  snprintf(fname, sizeof(fname), "%s%d.new", ZON_PREFIX, zone_table[zone_num].number);
  if (!(zfile = fopen(fname, "w"))) {
    mudlog(BRF, LVL_BUILDER, TRUE,
           "SYSERR: OLC: save_zones: Can't write zone %d to %s: %s",
           zone_table[zone_num].number, fname, strerror(errno));
    return FALSE;
  }

  for (i=0; i<ZN_ARRAY_MAX; i++)
    flag_tot += zone_table[zone_num].zone_flags[(i)];

  /* If zone flags or levels aren't set, there is no reason to save them! */
  if (flag_tot == 0 && zone_table[zone_num].min_level == -1 && zone_table[zone_num].max_level == -1)
  {
    /* Print zone header to file. */
    fprintf(zfile, "#%d\n"
                   "%s~\n"
                   "%s~\n"
                   "%d %d %d %d\n",
           zone_table[zone_num].number,
          (zone_table[zone_num].builders && *zone_table[zone_num].builders)
                ? zone_table[zone_num].builders : "None.",
          (zone_table[zone_num].name && *zone_table[zone_num].name)
                ? convert_from_tabs(zone_table[zone_num].name) : "undefined",
          genolc_zone_bottom(zone_num),
          zone_table[zone_num].top,
          zone_table[zone_num].lifespan,
          zone_table[zone_num].reset_mode
          );
  } else {
    sprintascii(zbuf1, zone_table[zone_num].zone_flags[0]);
    sprintascii(zbuf2, zone_table[zone_num].zone_flags[1]);
    sprintascii(zbuf3, zone_table[zone_num].zone_flags[2]);
    sprintascii(zbuf4, zone_table[zone_num].zone_flags[3]);

    /* Print zone header to file. */
    fprintf(zfile, "#%d\n"
                   "%s~\n"
                   "%s~\n"
                   "%d %d %d %d %s %s %s %s %d %d\n",       /* New tbaMUD data line */
           zone_table[zone_num].number,
          (zone_table[zone_num].builders && *zone_table[zone_num].builders)
                ? zone_table[zone_num].builders : "None.",
          (zone_table[zone_num].name && *zone_table[zone_num].name)
                ? convert_from_tabs(zone_table[zone_num].name) : "undefined",
          genolc_zone_bottom(zone_num),
          zone_table[zone_num].top,
          zone_table[zone_num].lifespan,
          zone_table[zone_num].reset_mode,
          zbuf1, zbuf2, zbuf3, zbuf4,
          zone_table[zone_num].min_level,
          zone_table[zone_num].max_level
          );
  }

	/* Handy Quick Reference Chart for Zone Values.
	 *
	 * Field #1    Field #3   Field #4  Field #5
	 * -------------------------------------------------
	 * M (Mobile)  Mob-Vnum   Wld-Max   Room-Vnum
	 * O (Object)  Obj-Vnum   Wld-Max   Room-Vnum
	 * G (Give)    Obj-Vnum   Wld-Max   Unused
	 * E (Equip)   Obj-Vnum   Wld-Max   EQ-Position
	 * P (Put)     Obj-Vnum   Wld-Max   Target-Obj-Vnum
	 * D (Door)    Room-Vnum  Door-Dir  Door-State
	 * R (Remove)  Room-Vnum  Obj-Vnum  Unused
         * T (Trigger) Trig-type  Trig-Vnum Room-Vnum
         * V (var)     Trig-type  Context   Room-Vnum Varname Value
	 * ------------------------------------------------- */

  for (subcmd = 0; ZCMD(zone_num, subcmd).command != 'S'; subcmd++) {
    switch (ZCMD(zone_num, subcmd).command) {
    case 'M':
      arg1 = mob_index[ZCMD(zone_num, subcmd).arg1].vnum;
      arg2 = ZCMD(zone_num, subcmd).arg2;
      arg3 = world[ZCMD(zone_num, subcmd).arg3].number;
      comment = mob_proto[ZCMD(zone_num, subcmd).arg1].player.short_descr;
      break;
    case 'O':
      arg1 = obj_index[ZCMD(zone_num, subcmd).arg1].vnum;
      arg2 = ZCMD(zone_num, subcmd).arg2;
      arg3 = world[ZCMD(zone_num, subcmd).arg3].number;
      comment = obj_proto[ZCMD(zone_num, subcmd).arg1].short_description;
      break;
    case 'G':
      arg1 = obj_index[ZCMD(zone_num, subcmd).arg1].vnum;
      arg2 = ZCMD(zone_num, subcmd).arg2;
      arg3 = -1;
      comment = obj_proto[ZCMD(zone_num, subcmd).arg1].short_description;
      break;
    case 'E':
      arg1 = obj_index[ZCMD(zone_num, subcmd).arg1].vnum;
      arg2 = ZCMD(zone_num, subcmd).arg2;
      arg3 = ZCMD(zone_num, subcmd).arg3;
      comment = obj_proto[ZCMD(zone_num, subcmd).arg1].short_description;
      break;
    case 'P':
      arg1 = obj_index[ZCMD(zone_num, subcmd).arg1].vnum;
      arg2 = ZCMD(zone_num, subcmd).arg2;
      arg3 = obj_index[ZCMD(zone_num, subcmd).arg3].vnum;
      comment = obj_proto[ZCMD(zone_num, subcmd).arg1].short_description;
      break;
    case 'D':
      arg1 = world[ZCMD(zone_num, subcmd).arg1].number;
      arg2 = ZCMD(zone_num, subcmd).arg2;
      arg3 = ZCMD(zone_num, subcmd).arg3;
      comment = world[ZCMD(zone_num, subcmd).arg1].name;
      break;
    case 'R':
      arg1 = world[ZCMD(zone_num, subcmd).arg1].number;
      arg2 = obj_index[ZCMD(zone_num, subcmd).arg2].vnum;
      comment = obj_proto[ZCMD(zone_num, subcmd).arg2].short_description;
      arg3 = -1;
      break;
    case 'T':
      arg1 = ZCMD(zone_num, subcmd).arg1; /* trigger type */
      arg2 = trig_index[ZCMD(zone_num, subcmd).arg2]->vnum; /* trigger vnum */
      arg3 = world[ZCMD(zone_num, subcmd).arg3].number; /* room num */
      comment = GET_TRIG_NAME(trig_index[real_trigger(arg2)]->proto);
      break;
    case 'V':
      arg1 = ZCMD(zone_num, subcmd).arg1; /* trigger type */
      arg2 = ZCMD(zone_num, subcmd).arg2; /* context */
      arg3 = world[ZCMD(zone_num, subcmd).arg3].number;
      break;
    case '*':
      /* Invalid commands are replaced with '*' - Ignore them. */
      continue;
    default:
      mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: OLC: z_save_to_disk(): Unknown cmd '%c' - NOT saving", ZCMD(zone_num, subcmd).command);
      continue;
    }
    if (ZCMD(zone_num, subcmd).command != 'V')
      fprintf(zfile, "%c %d %d %d %d \t(%s)\n",
		ZCMD(zone_num, subcmd).command, ZCMD(zone_num, subcmd).if_flag, arg1, arg2, arg3, comment);
    else
      fprintf(zfile, "%c %d %d %d %d %s %s\n",
              ZCMD(zone_num, subcmd).command, ZCMD(zone_num, subcmd).if_flag, arg1, arg2, arg3,
              ZCMD(zone_num, subcmd).sarg1, ZCMD(zone_num, subcmd).sarg2);
  }
  fputs("S\n$\n", zfile);
  /* Verify the temporary file is complete before it replaces anything.
   * A failed write reports itself at the flush or the close, the records
   * before it having reached only the stream's buffer, so renaming
   * without looking would put a truncated zone file over a good one.
   * This is the shape save_quests() already uses. */
  if (fflush(zfile) == EOF || ferror(zfile)) {
    mudlog(BRF, LVL_BUILDER, TRUE,
           "SYSERR: Error writing zone file %s: %s",
           fname, strerror(errno));
    fclose(zfile);
    if (!CONFIG_DEBUG_MODE)
      remove(fname);
    return FALSE;
  }

  if (fclose(zfile) == EOF) {
    mudlog(BRF, LVL_BUILDER, TRUE,
           "SYSERR: Error closing zone file %s: %s",
           fname, strerror(errno));
    if (!CONFIG_DEBUG_MODE)
      remove(fname);
    return FALSE;
  }

  snprintf(oldname, sizeof(oldname), "%s%d.zon", ZON_PREFIX, zone_table[zone_num].number);

  if (!genolc_install_file(fname, oldname)) {
    mudlog(BRF, LVL_BUILDER, TRUE,
           "SYSERR: Could not put the zone file %s in place: %s",
           oldname, strerror(errno));
    return FALSE;
  }

  if (in_save_list(zone_table[zone_num].number, SL_ZON))
    remove_from_save_list(zone_table[zone_num].number, SL_ZON);
  return TRUE;
}

/* Some common code to count the number of comands in the list. */
int count_commands(struct reset_com *list)
{
  int count = 0;

  while (list[count].command != 'S')
    count++;

  return count;
}

/* Adds a new reset command into a list.  Takes a pointer to the list so that
 * it may play with the memory locations. */
void add_cmd_to_list(struct reset_com **list, struct reset_com *newcmd, int pos)
{
  int count, i, l;
  struct reset_com *newlist;

  /* Count number of commands (not including terminator). */
  count = count_commands(*list);

  /* Value is +2 for the terminator and new field to add. */
  CREATE(newlist, struct reset_com, count + 2);

  /* Even tighter loop to copy the old list and insert a new command.
   * Each list owns its own copies of sarg1/sarg2 so live zone_table entries
   * and open zedit drafts can be freed independently. */
  for (i = 0, l = 0; i <= count; i++) {
    if (i == pos) {
      newlist[i] = *newcmd;
      newlist[i].sarg1 = newcmd->sarg1 ? strdup(newcmd->sarg1) : NULL;
      newlist[i].sarg2 = newcmd->sarg2 ? strdup(newcmd->sarg2) : NULL;
    } else {
      newlist[i] = (*list)[l++];
    }
  }

  /* Add terminator, then insert new list. */
  newlist[count + 1].command = 'S';
  free(*list);
  *list = newlist;
}

/* Remove a reset command from a list. Takes a pointer to the list so that it
 * may play with the memory locations. */
static void remove_cmd_from_list(struct reset_com **list, int pos)
{
  int count, i, l;
  struct reset_com *newlist;

  /* Count number of commands (not including terminator). */
  count = count_commands(*list);

  /* Value is 'count' because we didn't include the terminator above but since
   * we're deleting one thing anyway we want one less. */
  CREATE(newlist, struct reset_com, count);

  /* Even tighter loop to copy old list and skip unwanted command. */
  for (i = 0, l = 0; i < count; i++) {
    if (i != pos) {
      newlist[l++] = (*list)[i];
    } else {
      free((*list)[i].sarg1);
      free((*list)[i].sarg2);
    }
  }
  /* Add the terminator, then insert the new list. */
  newlist[count - 1].command = 'S';
  free(*list);
  *list = newlist;
}

/* Error check user input and then add new (blank) command. */
int new_command(struct zone_data *zone, int pos)
{
  int subcmd = 0;
  struct reset_com new_com;

  /* Error check to ensure users hasn't given too large an index. */
  while (zone->cmd[subcmd].command != 'S')
    subcmd++;

  if (pos < 0 || pos > subcmd)
    return 0;

  /* Ok, let's add a new (blank) command. */
  memset(&new_com, 0, sizeof(new_com));
  new_com.command = 'N';
  add_cmd_to_list(&zone->cmd, &new_com, pos);
  return 1;
}

/* Delete a command from live zone_table[znum] and notify any open zedit drafts
 * that hold a matching cmd_id. */
void delete_live_zone_command(zone_rnum znum, int pos)
{
  struct zone_data *zone;
  int subcmd = 0;
  unsigned long removed_id;

  if (!zone_table || top_of_zone_table == NOWHERE ||
      znum == NOWHERE || znum > top_of_zone_table)
    return;

  zone = &zone_table[znum];
  while (zone->cmd[subcmd].command != 'S')
    subcmd++;

  if (pos < 0 || pos >= subcmd)
    return;

  removed_id = zone->cmd[pos].cmd_id;
  remove_cmd_from_list(&zone->cmd, pos);
  if (removed_id != 0 && genzon_on_live_cmd_deleted)
    genzon_on_live_cmd_deleted(znum, removed_id);
}

/* Error check user input and then remove command. */
void delete_zone_command(struct zone_data *zone, int pos)
{
  int subcmd = 0;

  if (!zone)
    return;

  /* Check membership by pointer equality rather than relational comparison so
   * deleting from a separately allocated zedit draft never invokes C UB. */
  if (zone_table && top_of_zone_table != NOWHERE) {
    zone_rnum znum;
    for (znum = 0; znum <= top_of_zone_table; znum++) {
      if (zone == &zone_table[znum]) {
        delete_live_zone_command(znum, pos);
        return;
      }
    }
  }

  /* Error check to ensure users hasn't given too large an index. */
  while (zone->cmd[subcmd].command != 'S')
    subcmd++;

  if (pos < 0 || pos >= subcmd)
    return;

  /* Ok, let's zap it. */
  remove_cmd_from_list(&zone->cmd, pos);
}

int zone_rnum_list_contains(const int *list, int count, int rnum)
{
  int i;

  for (i = 0; i < count; i++)
    if (list[i] == rnum)
      return TRUE;
  return FALSE;
}

void zone_rnum_list_add(int **list, int *count, int *cap, int rnum)
{
  if (zone_rnum_list_contains(*list, *count, rnum))
    return;
  if (*count >= *cap) {
    *cap = (*cap == 0) ? 8 : (*cap * 2);
    RECREATE(*list, int, *cap);
  }
  (*list)[(*count)++] = rnum;
}

