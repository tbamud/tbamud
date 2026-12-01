/**************************************************************************
*  File: genmob.c                                          Part of tbaMUD *
*  Usage: Generic OLC Library - Mobiles.                                  *
*                                                                         *
*  Copyright 1996 by Harvey Gilpin, 1997-2001 by George Greer.            *
**************************************************************************/

#include "conf.h"
#include "sysdep.h"
#include "structs.h"
#include "utils.h"
#include "db.h"
#include "shop.h"
#include "handler.h"
#include "genolc.h"
#include "genmob.h"
#include "genzon.h"
#include "dg_olc.h"
#include "spells.h"

/* local functions */
static void extract_mobile_all(mob_vnum vnum);

int add_mobile(struct char_data *mob, mob_vnum vnum)
{
  int rnum, i, found = FALSE, shop, cmd_no;
  zone_rnum zone;
  struct char_data *live_mob;

  if ((rnum = real_mobile(vnum)) != NOBODY) {
    /* Set the target rnum before copying so check_mobile_strings() indexes
     * the updated prototype and mob_proto[rnum].nr stays aligned with rnum. */
    GET_MOB_RNUM(mob) = rnum;
    /* Copy over the mobile and free() the old strings. */
    copy_mobile(&mob_proto[rnum], mob);

    /* Now re-point all existing mobile strings to here. */
    for (live_mob = character_list; live_mob; live_mob = live_mob->next)
      if (rnum == live_mob->nr)
        update_mobile_strings(live_mob, &mob_proto[rnum]);

    add_to_save_list(zone_table[real_zone_by_thing(vnum)].number, SL_MOB);
    log("GenOLC: add_mobile: Updated existing mobile #%d.", vnum);
    return rnum;
  }

  RECREATE(mob_proto, struct char_data, top_of_mobt + 2);
  RECREATE(mob_index, struct index_data, top_of_mobt + 2);
  top_of_mobt++;

  for (i = top_of_mobt; i > 0; i--) {
    if (vnum > mob_index[i - 1].vnum) {
      mob_proto[i] = *mob;
      mob_proto[i].nr = i;
      copy_mobile_strings(mob_proto + i, mob);
      mob_index[i].vnum = vnum;
      mob_index[i].number = 0;
      mob_index[i].func = 0;
      found = i;
      break;
    }
    mob_index[i] = mob_index[i - 1];
    mob_proto[i] = mob_proto[i - 1];
    mob_proto[i].nr++;
  }
  if (!found) {
    mob_proto[0] = *mob;
    mob_proto[0].nr = 0;
    copy_mobile_strings(&mob_proto[0], mob);
    mob_index[0].vnum = vnum;
    mob_index[0].number = 0;
    mob_index[0].func = 0;
  }

  log("GenOLC: add_mobile: Added mobile %d at index #%d.", vnum, found);

  /* Update live mobile rnums. */
  for (live_mob = character_list; live_mob; live_mob = live_mob->next)
    GET_MOB_RNUM(live_mob) += (GET_MOB_RNUM(live_mob) != NOTHING && GET_MOB_RNUM(live_mob) >= found);

  /* Update zone table. */
  for (zone = 0; zone <= top_of_zone_table; zone++)
    for (cmd_no = 0; ZCMD(zone, cmd_no).command != 'S'; cmd_no++)
      if (ZCMD(zone, cmd_no).command == 'M')
	ZCMD(zone, cmd_no).arg1 += (ZCMD(zone, cmd_no).arg1 >= found);

  /* Update shop keepers. */
  if (shop_index)
    for (shop = 0; shop <= top_shop; shop++)
      SHOP_KEEPER(shop) += (SHOP_KEEPER(shop) != NOTHING && SHOP_KEEPER(shop) >= found);

  add_to_save_list(zone_table[real_zone_by_thing(vnum)].number, SL_MOB);
  return found;
}

int copy_mobile(struct char_data *to, struct char_data *from)
{
  free_mobile_strings(to);
  *to = *from;
  check_mobile_strings(from);
  copy_mobile_strings(to, from);
  return TRUE;
}

static void extract_mobile_all(mob_vnum vnum)
{
  struct char_data *next, *ch;
  int i;

  for (ch = character_list; ch; ch = next) {
    next = ch->next;
    if (GET_MOB_VNUM(ch) == vnum) {
			if ((i = GET_MOB_RNUM(ch)) != NOBODY) {
	    if (ch->player.name && ch->player.name != mob_proto[i].player.name)
          free(ch->player.name);
				ch->player.name = NULL;
				
        if (ch->player.title && ch->player.title != mob_proto[i].player.title)
          free(ch->player.title);
				ch->player.title = NULL;
				
        if (ch->player.short_descr && ch->player.short_descr != mob_proto[i].player.short_descr)
          free(ch->player.short_descr);
				ch->player.short_descr = NULL;
				
        if (ch->player.long_descr && ch->player.long_descr != mob_proto[i].player.long_descr)
          free(ch->player.long_descr);
				ch->player.long_descr = NULL;
				
        if (ch->player.description && ch->player.description != mob_proto[i].player.description)
          free(ch->player.description);
				ch->player.description = NULL;
    
        /* free script proto list if it's not the prototype */
        if (ch->proto_script && ch->proto_script != mob_proto[i].proto_script)
          free_proto_script(ch, MOB_TRIGGER);			
				ch->proto_script = NULL;
			}
      extract_char(ch);
		}
  }
}

static int del_obj_list_contains(const int *objs, int count, int rnum)
{
  int i;

  for (i = 0; i < count; i++)
    if (objs[i] == rnum)
      return TRUE;
  return FALSE;
}

static void del_obj_list_add(int **objs, int *count, int *cap, int rnum)
{
  if (del_obj_list_contains(*objs, *count, rnum))
    return;
  if (*count >= *cap) {
    *cap = (*cap == 0) ? 8 : (*cap * 2);
    RECREATE(*objs, int, *cap);
  }
  (*objs)[(*count)++] = rnum;
}

int delete_mobile(mob_rnum refpt)
{
  struct char_data *live_mob;
  int counter, cmd_no;
  mob_vnum vnum;
  zone_rnum zone;

#if CIRCLE_UNSIGNED_INDEX
  if (refpt == NOBODY || refpt > top_of_mobt) {
#else
  if (refpt < 0 || refpt > top_of_mobt) {
#endif
    log("SYSERR: GenOLC: delete_mobile: Invalid rnum %d.", refpt);
    return NOBODY;
  }

  vnum = mob_index[refpt].vnum;
  
  extract_mobile_all(vnum);
  /* The prototype is not in character_list, so extracting it only raises
   * extractions_pending for a character extract_pending_chars() can never
   * find -- one "SYSERR: Couldn't find 1 extractions as counted." per
   * deletion. */

  /* Nothing else will free these.  read_mobile() copies the whole struct, so
   * every live instance shares the prototype's string pointers, and both
   * free_char() and free_mobile() therefore refuse to free a string that
   * points at a prototype -- correctly, or the first mob to die would take
   * the prototype's name with it.  That leaves the prototype's own copy with
   * no owner, and the shift below overwrites the struct that holds it.
   *
   * Safe here and only here: extract_mobile_all() above walks every instance
   * of this vnum and NULLs its five string pointers and its proto_script
   * first, freeing whichever of them were not shared.  So by this line
   * nothing points at what is about to be freed.  This is the same set
   * destroy_db() frees for every prototype at shutdown. */
  free_mobile_strings(&mob_proto[refpt]);
  free_proto_script(&mob_proto[refpt], MOB_TRIGGER);

  for (counter = refpt; counter < top_of_mobt; counter++) {
    mob_index[counter] = mob_index[counter + 1];
    mob_proto[counter] = mob_proto[counter + 1];
    mob_proto[counter].nr--;
  }

  top_of_mobt--;
  RECREATE(mob_index, struct index_data, top_of_mobt + 1);
  RECREATE(mob_proto, struct char_data, top_of_mobt + 1);

  /* Update live mobile rnums.  A PC, and any mob with no prototype,
   * carries NOBODY (the unsigned index maximum); it must not be touched,
   * exactly as add_mobile() already avoids touching it. */
  for (live_mob = character_list; live_mob; live_mob = live_mob->next)
    GET_MOB_RNUM(live_mob) -= (GET_MOB_RNUM(live_mob) != NOBODY && GET_MOB_RNUM(live_mob) >= refpt);

  /* Update zone table.  A zone whose commands are removed or renumbered
   * here has to be written back out as well, or its .zon keeps loading a
   * mobile that no longer exists. */
  for (zone = 0; zone <= top_of_zone_table; zone++) {
    int zone_touched = FALSE;

    for (cmd_no = 0; ZCMD(zone, cmd_no).command != 'S'; cmd_no++)
      if (ZCMD(zone, cmd_no).command == 'M') {
        if (ZCMD(zone, cmd_no).arg1 == refpt) {
          int scan = cmd_no;
          int tmob_owner = TRUE;
          int tobj_owner = FALSE;
          int *del_containers = NULL, num_del = 0, cap_del = 0;

          delete_zone_command(&zone_table[zone], cmd_no);
          zone_touched = TRUE;

          /* Remove dependent G/E, conditional P targeting containers supplied
           * by those removed G/E loads, and mobile/item T/V commands while
           * their owner is still known; otherwise they slide behind whatever
           * earlier mobile or ground container precedes this slot.
           *
           * Mirror reset_zone()'s three registers: mob stays on the deleted
           * mobile across intervening O/P/D/R/T/V/'*' until the next M, so
           * keep scanning past surviving ground loads (e.g. stock zone 292)
           * to remove any G/E that still targeted this mobile.  tmob clears
           * on O/P/G/E/D/R; tobj belongs to us only right after a deleted
           * G/E or dependent P and clears on surviving O/P/D/R.  T/V and '*'
           * leave all three registers unchanged. */
          while (ZCMD(zone, scan).command != 'S') {
            char next_cmd = ZCMD(zone, scan).command;

            if (next_cmd == 'M') {
              break;
            } else if (next_cmd == 'G' || next_cmd == 'E') {
              del_obj_list_add(&del_containers, &num_del, &cap_del,
                               ZCMD(zone, scan).arg1);
              delete_zone_command(&zone_table[zone], scan);
              tmob_owner = FALSE;
              tobj_owner = TRUE;
            } else if (next_cmd == 'P' && ZCMD(zone, scan).if_flag &&
                       del_obj_list_contains(del_containers, num_del,
                                             ZCMD(zone, scan).arg3)) {
              del_obj_list_add(&del_containers, &num_del, &cap_del,
                               ZCMD(zone, scan).arg1);
              delete_zone_command(&zone_table[zone], scan);
              tmob_owner = FALSE;
              tobj_owner = TRUE;
            } else if ((next_cmd == 'T' || next_cmd == 'V') &&
                       ((ZCMD(zone, scan).arg1 == MOB_TRIGGER && tmob_owner) ||
                        (ZCMD(zone, scan).arg1 == OBJ_TRIGGER && tobj_owner))) {
              delete_zone_command(&zone_table[zone], scan);
            } else if (next_cmd == 'O' || next_cmd == 'P' ||
                       next_cmd == 'D' || next_cmd == 'R') {
              tmob_owner = FALSE;
              tobj_owner = FALSE;
              num_del = 0;
              scan++;
            } else {
              scan++;
            }
          }
          free(del_containers);

          /* Nothing between cmd_no and scan is an 'M', so resume at scan on
           * the next iteration of the outer loop. */
          cmd_no = scan - 1;
        } else if (ZCMD(zone, cmd_no).arg1 > refpt) {
          ZCMD(zone, cmd_no).arg1--;
          zone_touched = TRUE;
        }
      }

    if (zone_touched)
      add_to_save_list(zone_table[zone].number, SL_ZON);
  }

  /* Update shop keepers. */
  if (shop_index)
    for (counter = 0; counter <= top_shop; counter++)
      /* A keeperless shop stores NOBODY here, and shop.c compares against
       * that sentinel directly -- shop.c:1284 and shop.c:1358 both read
       * SHOP_KEEPER(...) == NOBODY.  Decrementing it turns the sentinel
       * into a real rnum, and the shop acquires a keeper it never had. */
      SHOP_KEEPER(counter) -= (SHOP_KEEPER(counter) != NOBODY && SHOP_KEEPER(counter) >= refpt);

  /* Flag rather than write: medit's delete branch decides whether this
   * goes to disk now, honouring CONFIG_OLC_SAVE like every other OLC
   * change.  With the toggle off it waits for a saveall, as it should. */
  {
    zone_rnum zrnum = real_zone_by_thing(vnum);

    if (zrnum != NOWHERE)
      add_to_save_list(zone_table[zrnum].number, SL_MOB);
  }

  return refpt;
}

int copy_mobile_strings(struct char_data *t, struct char_data *f)
{
  if (f->player.name)
    t->player.name = strdup(f->player.name);
  if (f->player.title)
    t->player.title = strdup(f->player.title);
  if (f->player.short_descr)
    t->player.short_descr = strdup(f->player.short_descr);
  if (f->player.long_descr)
    t->player.long_descr = strdup(f->player.long_descr);
  if (f->player.description)
    t->player.description = strdup(f->player.description);
  return TRUE;
}

int update_mobile_strings(struct char_data *t, struct char_data *f)
{
  if (f->player.name)
    t->player.name = f->player.name;
  if (f->player.title)
    t->player.title = f->player.title;
  if (f->player.short_descr)
    t->player.short_descr = f->player.short_descr;
  if (f->player.long_descr)
    t->player.long_descr = f->player.long_descr;
  if (f->player.description)
    t->player.description = f->player.description;
  return TRUE;
}

int free_mobile_strings(struct char_data *mob)
{
  if (mob->player.name)
    free(mob->player.name);
  if (mob->player.title)
    free(mob->player.title);
  if (mob->player.short_descr)
    free(mob->player.short_descr);
  if (mob->player.long_descr)
    free(mob->player.long_descr);
  if (mob->player.description)
    free(mob->player.description);
  return TRUE;
}

/* Free a mobile structure that has been edited. Take care of existing mobiles
 * and their mob_proto! */
int free_mobile(struct char_data *mob)
{
  mob_rnum i;

  if (mob == NULL)
    return FALSE;

  /* Non-prototyped mobile.  Also known as new mobiles. */
  if ((i = GET_MOB_RNUM(mob)) == NOBODY) {
    free_mobile_strings(mob);
    /* free script proto list */
    free_proto_script(mob, MOB_TRIGGER);
   } else {	/* Prototyped mobile. */
    if (mob->player.name && mob->player.name != mob_proto[i].player.name)
      free(mob->player.name);
    if (mob->player.title && mob->player.title != mob_proto[i].player.title)
      free(mob->player.title);
    if (mob->player.short_descr && mob->player.short_descr != mob_proto[i].player.short_descr)
      free(mob->player.short_descr);
    if (mob->player.long_descr && mob->player.long_descr != mob_proto[i].player.long_descr)
      free(mob->player.long_descr);
    if (mob->player.description && mob->player.description != mob_proto[i].player.description)
      free(mob->player.description);
    /* free script proto list if it's not the prototype */
    if (mob->proto_script && mob->proto_script != mob_proto[i].proto_script)
      free_proto_script(mob, MOB_TRIGGER);
  }
  while (mob->affected)
    affect_remove(mob, mob->affected);

  /* free any assigned scripts */
  if (SCRIPT(mob))
    extract_script(mob, MOB_TRIGGER);

  free(mob);
  return TRUE;
}

int save_mobiles(zone_rnum rznum)
{
  zone_vnum vznum;
  FILE *mobfd;
  room_vnum i;
  mob_rnum rmob;
  int written;
  char mobfname[64], usedfname[64];

#if CIRCLE_UNSIGNED_INDEX
  if (rznum == NOWHERE || rznum > top_of_zone_table) {
#else
  if (rznum < 0 || rznum > top_of_zone_table) {
#endif
    log("SYSERR: GenOLC: save_mobiles: Invalid real zone number %d. (0-%d)", rznum, top_of_zone_table);
    return FALSE;
  }

  vznum = zone_table[rznum].number;
  snprintf(mobfname, sizeof(mobfname), "%s%d.new", MOB_PREFIX, vznum);
  if ((mobfd = fopen(mobfname, "w")) == NULL) {
    mudlog(BRF, LVL_BUILDER, TRUE,
           "SYSERR: GenOLC: Cannot open the mobile file %s for writing: %s",
           mobfname, strerror(errno));
    return FALSE;
  }

  for (i = genolc_zone_bottom(rznum); i <= zone_table[rznum].top; i++) {
    if ((rmob = real_mobile(i)) == NOBODY)
      continue;
    check_mobile_strings(&mob_proto[rmob]);
    /* write_mobile_record() has named the mobile, its size and the zone.  A
     * record it could not write ends the save, leaving the mob file as it
     * was rather than renaming a copy without that mobile over it. */
    if (!write_mobile_record(i, &mob_proto[rmob], mobfd)) {
      fclose(mobfd);
      if (!CONFIG_DEBUG_MODE)
        remove(mobfname);
      return FALSE;
    }
  }
  fputs("$\n", mobfd);

  /* Verify the temporary file is complete before it replaces anything.
   * A failed write reports itself at the flush or the close, the records
   * before it having reached only the stream's buffer, so renaming
   * without looking would put a truncated mobile file over a good one.
   * This is the shape save_quests() already uses. */
  /* The byte count this function logs below.  It was taken and reported
   * whether or not the file had been written; the tests below now return
   * before it is used. */
  written = ftell(mobfd);
  if (fflush(mobfd) == EOF || ferror(mobfd)) {
    mudlog(BRF, LVL_BUILDER, TRUE,
           "SYSERR: Error writing mobile file %s: %s",
           mobfname, strerror(errno));
    fclose(mobfd);
    if (!CONFIG_DEBUG_MODE)
      remove(mobfname);
    return FALSE;
  }

  if (fclose(mobfd) == EOF) {
    mudlog(BRF, LVL_BUILDER, TRUE,
           "SYSERR: Error closing mobile file %s: %s",
           mobfname, strerror(errno));
    if (!CONFIG_DEBUG_MODE)
      remove(mobfname);
    return FALSE;
  }

  snprintf(usedfname, sizeof(usedfname), "%s%d.mob", MOB_PREFIX, vznum);
  if (!genolc_install_file(mobfname, usedfname)) {
    mudlog(BRF, LVL_BUILDER, TRUE,
           "SYSERR: Could not put the mobile file %s in place: %s",
           usedfname, strerror(errno));
    return FALSE;
  }

  if (in_save_list(vznum, SL_MOB))
    remove_from_save_list(vznum, SL_MOB);
  log("GenOLC: '%s' saved, %d bytes written.", usedfname, written);
  return written;
}

int write_mobile_espec(mob_vnum mvnum, struct char_data *mob, FILE *fd)
{
  if (GET_ATTACK(mob) != 0)
    fprintf(fd, "BareHandAttack: %d\n", GET_ATTACK(mob));
  if (GET_STR(mob) != 11)
    fprintf(fd, "Str: %d\n", GET_STR(mob));
  if (GET_ADD(mob) != 0)
    fprintf(fd, "StrAdd: %d\n", GET_ADD(mob));
  if (GET_DEX(mob) != 11)
    fprintf(fd, "Dex: %d\n", GET_DEX(mob));
  if (GET_INT(mob) != 11)
    fprintf(fd, "Int: %d\n", GET_INT(mob));
  if (GET_WIS(mob) != 11)
    fprintf(fd, "Wis: %d\n", GET_WIS(mob));
  if (GET_CON(mob) != 11)
    fprintf(fd, "Con: %d\n", GET_CON(mob));
  if (GET_CHA(mob) != 11)
    fprintf(fd, "Cha: %d\n", GET_CHA(mob));
  if (GET_SAVE(mob, SAVING_PARA) != 0)
    fprintf(fd, "SavingPara: %d\n", GET_SAVE(mob, SAVING_PARA));
  if (GET_SAVE(mob, SAVING_ROD) != 0)
    fprintf(fd, "SavingRod: %d\n", GET_SAVE(mob, SAVING_ROD));
  if (GET_SAVE(mob, SAVING_PETRI) != 0)
    fprintf(fd, "SavingPetri: %d\n", GET_SAVE(mob, SAVING_PETRI));
  if (GET_SAVE(mob, SAVING_BREATH) != 0)
    fprintf(fd, "SavingBreath: %d\n", GET_SAVE(mob, SAVING_BREATH));
  if (GET_SAVE(mob, SAVING_SPELL) != 0)
    fprintf(fd, "SavingSpell: %d\n", GET_SAVE(mob, SAVING_SPELL));
  fputs("E\n", fd);
  return TRUE;
}

int write_mobile_record(mob_vnum mvnum, struct char_data *mob, FILE *fd)
{
  char ldesc[MAX_STRING_LENGTH];
  char ddesc[MAX_STRING_LENGTH];
  char buf[MAX_STRING_LENGTH];

  ldesc[MAX_STRING_LENGTH - 1] = '\0';
  ddesc[MAX_STRING_LENGTH - 1] = '\0';
  strip_cr(strncpy(ldesc, GET_LDESC(mob), MAX_STRING_LENGTH - 1));
  strip_cr(strncpy(ddesc, GET_DDESC(mob), MAX_STRING_LENGTH - 1));

  int n = snprintf(buf, MAX_STRING_LENGTH, "#%d\n"
		"%s%c\n"
		"%s%c\n"
		"%s%c\n"
		"%s%c\n",
	mvnum,
	GET_ALIAS(mob), STRING_TERMINATOR,
	GET_SDESC(mob), STRING_TERMINATOR,
	ldesc, STRING_TERMINATOR,
	ddesc, STRING_TERMINATOR
  );

  /* A record that will not fit is the caller's to act on: it holds the file
   * this one would have gone into, and every mobile already written to it.
   * The message names the zone that goes unsaved with it, as the room and
   * object savers do, so the caller has nothing to add. */
  if (n < 0 || n >= MAX_STRING_LENGTH) {
    zone_rnum zrnum = real_zone_by_thing(mvnum);
    int zvnum = zrnum == NOWHERE ? -1 : (int) zone_table[zrnum].number;

    if (n < 0)
      mudlog(BRF, LVL_BUILDER, TRUE,
             "SYSERR: Could not format mobile #%d for saving; zone %d not saved.",
             mvnum, zvnum);
    else
      mudlog(BRF, LVL_BUILDER, TRUE,
             "SYSERR: Could not save mobile #%d due to size (%d >= maximum of %d); "
             "zone %d not saved.",
             mvnum, n, MAX_STRING_LENGTH, zvnum);
    return FALSE;
  }

  fprintf(fd, "%s", convert_from_tabs(buf));

  fprintf(fd, "%d %d %d %d %d %d %d %d %d E\n"
      "%d %d %d %dd%d+%d %dd%d+%d\n",
      MOB_FLAGS(mob)[0], MOB_FLAGS(mob)[1],
      MOB_FLAGS(mob)[2], MOB_FLAGS(mob)[3],
      AFF_FLAGS(mob)[0], AFF_FLAGS(mob)[1],
      AFF_FLAGS(mob)[2], AFF_FLAGS(mob)[3],
      GET_ALIGNMENT(mob),
      GET_LEVEL(mob), 20 - GET_HITROLL(mob), GET_AC(mob) / 10, GET_HIT(mob),
      GET_MANA(mob), GET_MOVE(mob), GET_NDD(mob), GET_SDD(mob),
      GET_DAMROLL(mob));

  fprintf(fd, 	"%d %d\n"
    "%d %d %d\n",
    GET_GOLD(mob), GET_EXP(mob),
    GET_POS(mob), GET_DEFAULT_POS(mob), GET_SEX(mob)
  );

  write_mobile_espec(mvnum, mob, fd);

  script_save_to_disk(fd, mob, MOB_TRIGGER);


#if CONFIG_GENOLC_MOBPROG
  if (write_mobile_mobprog(mvnum, mob, fd) < 0)
    log("SYSERR: GenOLC: Error writing MobProgs for mobile #%d.", mvnum);
#endif
  
  return TRUE;
}

void check_mobile_strings(struct char_data *mob)
{
  mob_vnum mvnum = mob_index[mob->nr].vnum;
  check_mobile_string(mvnum, &GET_LDESC(mob), "long description");
  check_mobile_string(mvnum, &GET_DDESC(mob), "detailed description");
  check_mobile_string(mvnum, &GET_ALIAS(mob), "alias list");
  check_mobile_string(mvnum, &GET_SDESC(mob), "short description");
}

void check_mobile_string(mob_vnum i, char **string, const char *desc)
{
  if (*string == NULL || **string == '\0') {
    char smbuf[128];
    sprintf(smbuf, "GenOLC: Mob #%d has an invalid %s.", i, desc);
    mudlog(BRF, LVL_GOD, TRUE, "%s", smbuf);
    if (*string)
      free(*string);
    *string = strdup("An undefined string.\n");
  }
}
