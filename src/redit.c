/**************************************************************************
*  File: redit.c                                           Part of tbaMUD *
*  Usage: Oasis OLC - Rooms.                                              *
*                                                                         *
* By Levork. Copyright 1996 Harvey Gilpin. 1997-2001 George Greer.        *
**************************************************************************/

#include "conf.h"
#include "sysdep.h"
#include "structs.h"
#include "utils.h"
#include "comm.h"
#include "interpreter.h"
#include "db.h"
#include "boards.h"
#include "shop.h"
#include "genolc.h"
#include "genwld.h"
#include "genzon.h"
#include "genshp.h"
#include "oasis.h"
#include "improved-edit.h"
#include "dg_olc.h"
#include "constants.h"
#include "modify.h"

/* local functions */
static void redit_setup_new(struct descriptor_data *d);
static void redit_disp_extradesc_menu(struct descriptor_data *d);
static void redit_disp_exit_menu(struct descriptor_data *d);
static void redit_disp_exit_flag_menu(struct descriptor_data *d);
static void redit_disp_flag_menu(struct descriptor_data *d);
static void redit_disp_sector_menu(struct descriptor_data *d);
static void redit_disp_menu(struct descriptor_data *d);

/* Utils and exported functions. */
ACMD(do_oasis_redit)
{
  char buf1[MAX_STRING_LENGTH];
  char buf2[MAX_STRING_LENGTH];
  int number = NOWHERE, save = 0, real_num;
  struct descriptor_data *d;

  /* No building as a mob or while being forced. */
  if (IS_NPC(ch) || !ch->desc || STATE(ch->desc) != CON_PLAYING)
    return;

  /* Parse any arguments. */
  two_arguments(argument, buf1, buf2);

  if (!*buf1)
    number = GET_ROOM_VNUM(IN_ROOM(ch));
  else if (!isdigit(*buf1)) {
    if (str_cmp("save", buf1) != 0) {
      send_to_char(ch, "Yikes!  Stop that, someone will get hurt!\r\n");
      return;
    }

    save = TRUE;

    if (is_number(buf2))
      number = atoi(buf2);
    else if (GET_OLC_ZONE(ch) != NOWHERE) {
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
  }

  /* If a numeric argument was given (like a room number), get it. */
  if (number == NOWHERE)
    number = atoi(buf1);

  if (number < IDXTYPE_MIN || number > IDXTYPE_MAX) {
    send_to_char(ch, "That room VNUM can't exist.\r\n");
    return;
  }

  /* Check to make sure the room isn't already being edited. */
  for (d = descriptor_list; d; d = d->next) {
    if (STATE(d) == CON_REDIT) {
      if (d->olc && OLC_NUM(d) == number) {
        send_to_char(ch, "That room is currently being edited by %s.\r\n",
          PERS(d->character, ch));
        return;
      }
    }
  }

  /* Retrieve the player's descriptor. */
  d = ch->desc;

  /* Give the descriptor an OLC structure. */
  if (d->olc) {
    mudlog(BRF, LVL_IMMORT, TRUE, "SYSERR: do_oasis_redit: Player already had olc structure.");
    free(d->olc);
  }

  /* Create the OLC structure. */
  CREATE(d->olc, struct oasis_olc_data, 1);

  /* Find the zone. */
  OLC_ZNUM(d) = save ? real_zone(number) : real_zone_by_thing(number);
  if (OLC_ZNUM(d) == NOWHERE) {
    send_to_char(ch, "Sorry, there is no zone for that number!\r\n");
    free(d->olc);
    d->olc = NULL;
    return;
  }

  /* Make sure the builder is allowed to modify this zone. */
  if (!can_edit_zone(ch, OLC_ZNUM(d))) {
    send_cannot_edit(ch, zone_table[OLC_ZNUM(d)].number);
    /* Free the OLC structure. */
    free(d->olc);
    d->olc = NULL;
    return;
  }

  if (save) {
    send_to_char(ch, "Saving all rooms in zone %d.\r\n", zone_table[OLC_ZNUM(d)].number);

    /* Save the rooms. */
    if (save_rooms(OLC_ZNUM(d)))
      mudlog(CMP, MAX(LVL_BUILDER, GET_INVIS_LEV(ch)), TRUE, "OLC: %s saves room info for zone %d.", GET_NAME(ch), zone_table[OLC_ZNUM(d)].number);
    else {
      send_to_char(ch, "Unable to save all rooms in zone %d. The change is "
                       "still in memory.\r\n", zone_table[OLC_ZNUM(d)].number);
      mudlog(BRF, MAX(LVL_BUILDER, GET_INVIS_LEV(ch)), TRUE, "SYSERR: OLC: %s failed to save room info for zone %d.", GET_NAME(ch), zone_table[OLC_ZNUM(d)].number);
    }

    /* Free the olc data from the descriptor. */
    free(d->olc);
    d->olc = NULL;
    return;
  }

  OLC_NUM(d) = number;

  if ((real_num = real_room(number)) != NOWHERE)
    redit_setup_existing(d, real_num);
  else
    redit_setup_new(d);

  redit_disp_menu(d);
  STATE(d) = CON_REDIT;
  act("$n starts using OLC.", TRUE, d->character, 0, 0, TO_ROOM);
  SET_BIT_AR(PLR_FLAGS(ch), PLR_WRITING);

  mudlog(CMP, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE, "OLC: %s starts editing zone %d allowed zone %d",
    GET_NAME(ch), zone_table[OLC_ZNUM(d)].number, GET_OLC_ZONE(ch));
}

static void redit_setup_new(struct descriptor_data *d)
{
  CREATE(OLC_ROOM(d), struct room_data, 1);

  OLC_ROOM(d)->name = strdup("An unfinished room");
  OLC_ROOM(d)->description = strdup("You are in an unfinished room.\r\n");
  OLC_ROOM(d)->number = NOWHERE;
  OLC_ITEM_TYPE(d) = WLD_TRIGGER;
  OLC_ROOM(d)->proto_script = OLC_SCRIPT(d) = NULL;

  OLC_VAL(d) = 0;
}

void redit_setup_existing(struct descriptor_data *d, int real_num)
{
  struct room_data *room;
  int counter;

  /* The W) Copy menu item calls this again on a descriptor that already
   * holds a working copy, and what follows assigns over it.  Release it
   * first, the way cleanup_olc() does on the way out of the editor;
   * OLC_SCRIPT is a separate list that dg_olc_script_copy() below is about
   * to replace, so it goes too.  On the way in there is nothing here yet
   * and both tests are false. */
  if (OLC_ROOM(d))
    free_room(OLC_ROOM(d));
  while (OLC_SCRIPT(d)) {
    struct trig_proto_list *next_proto = OLC_SCRIPT(d)->next;
    free(OLC_SCRIPT(d));
    OLC_SCRIPT(d) = next_proto;
  }

  /* Build a copy of the room for editing. */
  CREATE(room, struct room_data, 1);

  *room = world[real_num];
  
  /* Make new room people list be empty.                          */ 
  /* Fixes bug where copying a room from within that room creates */ 
  /* an infinite loop when you next act() in the new room (goto?) */ 
  /* and you are your next_in_room          -- anderyu (10-05-22) */ 
  room->people = NULL; 

  /* Nullify the events structure. */
  room->events = NULL;

  /* Allocate space for all strings. */
  room->name = str_udup(world[real_num].name);
  room->description = str_udup(world[real_num].description);

  /* Exits - We allocate only if necessary. Copy all NUM_OF_DIRS slots so
   * diagonal exits do not remain aliased to world[real_num] when diagonals
   * are temporarily disabled via cedit. */
  for (counter = 0; counter < NUM_OF_DIRS; counter++) {
    if (world[real_num].dir_option[counter]) {
      CREATE(room->dir_option[counter], struct room_direction_data, 1);

      /* Copy the numbers over. */
      *room->dir_option[counter] = *world[real_num].dir_option[counter];
      /* Allocate the strings. */
      if (world[real_num].dir_option[counter]->general_description)
        room->dir_option[counter]->general_description = strdup(world[real_num].dir_option[counter]->general_description);
      if (world[real_num].dir_option[counter]->keyword)
        room->dir_option[counter]->keyword = strdup(world[real_num].dir_option[counter]->keyword);
    }
  }

  /* Extra descriptions, if necessary. */
  if (world[real_num].ex_description) {
    struct extra_descr_data *tdesc, *temp, *temp2;
    CREATE(temp, struct extra_descr_data, 1);

    room->ex_description = temp;
    for (tdesc = world[real_num].ex_description; tdesc; tdesc = tdesc->next) {
      temp->keyword = strdup(tdesc->keyword);
      temp->description = strdup(tdesc->description);
      if (tdesc->next) {
	CREATE(temp2, struct extra_descr_data, 1);
	temp->next = temp2;
	temp = temp2;
      } else
	temp->next = NULL;
    }
  }

  /* Attach copy of room to player's descriptor. */
  OLC_ROOM(d) = room;
  OLC_VAL(d) = 0;
  OLC_ITEM_TYPE(d) = WLD_TRIGGER;

  dg_olc_script_copy(d);
  room->proto_script = NULL;
  SCRIPT(room) = NULL;
}

/* redit records "the builder never filled this in" three different ways.
 * A field never visited is NULL.  One visited and left blank comes back
 * from str_udup() (genolc.c) as the literal string "undefined", because
 * that is what it substitutes for empty input.  The string editor can
 * leave an empty string.  All three mean the same thing to the exit
 * pruning below, and only the first of them is a null pointer. */
static int exit_field_unset(const char *text)
{
  return text == NULL || *text == '\0' || !strcmp(text, "undefined");
}

void redit_save_internally(struct descriptor_data *d)
{
  int j, room_num, new_room = FALSE;
  struct descriptor_data *dsc;

  /* Ask whether the vnum exists rather than reading a field the working
   * copy may have brought with it.  redit_setup_new() sets number to
   * NOWHERE, but redit_setup_existing() does *room = world[real_num],
   * which brings the source room's vnum along -- so redit on a fresh vnum
   * followed by W) Copy saved a genuinely new room with new_room false,
   * skipping the loop at the foot of this function that shifts every other
   * builder's zedit and redit rnums up past the insertion.  Their next save
   * wrote rnums one short.  oedit and medit ask real_object() and
   * real_mobile() the same way. */
  if (real_room(OLC_NUM(d)) == NOWHERE)
    new_room = TRUE;

  OLC_ROOM(d)->number = OLC_NUM(d); 
  /* FIXME: Why is this not set elsewhere? */
  OLC_ROOM(d)->zone = OLC_ZNUM(d);

  /* redit_disp_exit_menu() allocates an exit as soon as its menu is shown,
   * so that the submenu has something to edit.  Merely looking at a
   * direction therefore leaves a room_direction_data behind, and save_rooms()
   * writes every non-NULL exit -- browsing a room's exits and saving used to
   * bake "0 0 -1" into the world file.  Drop the ones the builder never
   * filled in.  An exit with a description, a keyword, a key or door flags is
   * kept even when it leads nowhere: that is the idiom for a direction you can
   * look at but not walk through, and a key is kept unless it is 0 or NOTHING,
   * the two "no key" values in world files.
   *
   * The fields are tested with exit_field_unset() rather than against NULL,
   * because opening the keyword prompt and pressing return does not leave a
   * null pointer -- str_udup() turns empty input into the string
   * "undefined", which is not a keyword anybody typed and not one the
   * builder wants written to the world file.  Testing NULL alone kept the
   * exit in the commonest way of creating a blank one. */
  for (j = 0; j < NUM_OF_DIRS; j++) {
    struct room_direction_data *exit = OLC_ROOM(d)->dir_option[j];

    if (exit && exit->to_room == NOWHERE && exit->exit_info == 0 &&
        (exit->key == NOTHING || exit->key == 0) &&
        exit_field_unset(exit->keyword) &&
        exit_field_unset(exit->general_description)) {
      /* Now that a dropped exit can carry strings, they go with it. */
      free(exit->keyword);
      free(exit->general_description);
      free(exit);
      OLC_ROOM(d)->dir_option[j] = NULL;
    }
  }

  if ((room_num = add_room(OLC_ROOM(d))) == NOWHERE) {
    write_to_output(d, "Something went wrong...\r\n");
    log("SYSERR: redit_save_internally: Something failed! (%d)", room_num);
    return;
  }

  /* Update triggers and free old proto list */
  if (world[room_num].proto_script &&
      world[room_num].proto_script != OLC_SCRIPT(d))
    free_proto_script(&world[room_num], WLD_TRIGGER);

  world[room_num].proto_script = OLC_SCRIPT(d);
  assign_triggers(&world[room_num], WLD_TRIGGER);

  /* add_room() keeps the room's script across a save so its variables
   * survive, and assign_triggers() has just put the builder's list on it.
   * If that list is empty and the room has no variables either, there is
   * nothing left to keep.  Every other path that takes a room's last
   * trigger away extracts the script behind it rather than leaving an
   * empty one standing; do the same here. */
  if (SCRIPT(&world[room_num]) && !TRIGGERS(SCRIPT(&world[room_num])) &&
      !SCRIPT(&world[room_num])->global_vars)
    extract_script(&world[room_num], WLD_TRIGGER);
  /* end trigger update */

  /* Don't adjust numbers on a room update. */
  if (!new_room)
    return;

  /* Idea contributed by C.Raehl 4/27/99 */
  for (dsc = descriptor_list; dsc; dsc = dsc->next) {
    if (dsc == d)
      continue;

    if (STATE(dsc) == CON_ZEDIT && OLC(dsc) && OLC_ZONE(dsc) && OLC_ZONE(dsc)->cmd) {
      struct reset_com *command;
      for (command = OLC_ZONE(dsc)->cmd; command->command != 'S'; command++)
        switch (command->command) {
          case 'O':
          case 'M':
          case 'T':
          case 'V':
            if (command->arg3 != NOWHERE && command->arg3 >= room_num)
              command->arg3++;
            break;
          case 'D':
          case 'R':
            if (command->arg1 != NOWHERE && command->arg1 >= room_num)
              command->arg1++;
            break;
          }
    } else if (STATE(dsc) == CON_REDIT && OLC(dsc) && OLC_ROOM(dsc)) {
      for (j = 0; j < NUM_OF_DIRS; j++) {
        struct room_direction_data *exit = OLC_ROOM(dsc)->dir_option[j];
        if (exit && exit->to_room != NOWHERE && exit->to_room >= room_num)
          exit->to_room++;
      }
    }
  }
}

int redit_save_to_disk(zone_vnum zone_num)
{
  return save_rooms(zone_num);	/* :) */
}

void free_room(struct room_data *room)
{
  /* Free the strings (Mythran). */
  free_room_strings(room);

  if (SCRIPT(room))
    extract_script(room, WLD_TRIGGER);
  free_proto_script(room, WLD_TRIGGER);

  /* Free the room. */
  free(room);	/* XXX ? */
}

/* Menu functions */
/* For extra descriptions. */
static void redit_disp_extradesc_menu(struct descriptor_data *d)
{
  struct extra_descr_data *extra_desc = OLC_DESC(d);

  /* This menu prints grn/nrm/yel directly, and those are file-scope
   * globals shared by every builder.  Without this call it renders with
   * whichever builder displayed a menu last: a builder with colour off
   * blanks it for everyone, and a builder with colour on hands raw escape
   * sequences to someone who turned colour off on purpose. */
  get_char_colors(d->character);
  clear_screen(d);
  write_to_output(d,
	  "%s1%s) Keywords: %s%s\r\n"
	  "%s2%s) Description:\r\n%s%s\r\n"
	  "%s3%s) Goto next description: ",

	  grn, nrm, yel, extra_desc->keyword ? extra_desc->keyword : "<NONE>",
	  grn, nrm, yel, extra_desc->description ? extra_desc->description : "<NONE>",
	  grn, nrm
	  );

  write_to_output(d, !extra_desc->next ? "Not Set.\r\n" : "Set.\r\n");
  write_to_output(d, "Enter choice (0 to quit) : ");
  OLC_MODE(d) = REDIT_EXTRADESC_MENU;
}

/* For exits. */
static void redit_disp_exit_menu(struct descriptor_data *d)
{
  char door_buf[24];
  /* if exit doesn't exist, alloc/create it */
  if (OLC_EXIT(d) == NULL) {
    CREATE(OLC_EXIT(d), struct room_direction_data, 1);
    OLC_EXIT(d)->to_room = NOWHERE;
  }
  
  /* Weird door handling! */
  if (IS_SET(OLC_EXIT(d)->exit_info, EX_ISDOOR)) {
    if (IS_SET(OLC_EXIT(d)->exit_info, EX_PICKPROOF) && IS_SET(OLC_EXIT(d)->exit_info, EX_HIDDEN))
      strncpy(door_buf, "Hidden Pickproof", sizeof(door_buf)-1);
    else if (IS_SET(OLC_EXIT(d)->exit_info, EX_PICKPROOF))
      strncpy(door_buf, "Pickproof", sizeof(door_buf)-1);
    else if (IS_SET(OLC_EXIT(d)->exit_info, EX_HIDDEN))
      strncpy(door_buf, "Is a Hidden Door", sizeof(door_buf)-1);
    else
      strncpy(door_buf, "Is a door", sizeof(door_buf)-1);
  } else
    strncpy(door_buf, "No door", sizeof(door_buf)-1);

  get_char_colors(d->character);
  clear_screen(d);
  write_to_output(d,
	  "%s1%s) Exit to     : %s%d\r\n"
	  "%s2%s) Description :-\r\n%s%s\r\n"
	  "%s3%s) Door name   : %s%s\r\n"
	  "%s4%s) Key         : %s%d\r\n"
	  "%s5%s) Door flags  : %s%s\r\n"
	  "%s6%s) Purge exit.\r\n"
	  "Enter choice, 0 to quit : ",

	  grn, nrm, cyn, OLC_EXIT(d)->to_room != NOWHERE ? world[OLC_EXIT(d)->to_room].number : -1,
	  grn, nrm, yel, OLC_EXIT(d)->general_description ? OLC_EXIT(d)->general_description : "<NONE>",
	  grn, nrm, yel, OLC_EXIT(d)->keyword ? OLC_EXIT(d)->keyword : "<NONE>",
	  grn, nrm, cyn, OLC_EXIT(d)->key != NOTHING ? OLC_EXIT(d)->key : -1,
	  grn, nrm, cyn, door_buf, grn, nrm
	  );

  OLC_MODE(d) = REDIT_EXIT_MENU;
}

/* For exit flags. */
static void redit_disp_exit_flag_menu(struct descriptor_data *d)
{
  get_char_colors(d->character);
  write_to_output(d, "%s0%s) No door\r\n"
	  "%s1%s) Closeable door\r\n"
      "%s2%s) Pickproof Door\r\n"
      "%s3%s) Hidden Door\r\n"
      "%s4%s) Hidden, Pickproof Door\r\n"
      "Enter choice : ", grn, nrm, grn, nrm, grn, nrm, grn, nrm, grn, nrm);
}

/* For room flags. */
static void redit_disp_flag_menu(struct descriptor_data *d)
{
  char bits[MAX_STRING_LENGTH];

  get_char_colors(d->character);
  clear_screen(d);
  column_list(d->character, 0, room_bits, NUM_ROOM_FLAGS, TRUE);

  sprintbitarray(OLC_ROOM(d)->room_flags, room_bits, RF_ARRAY_MAX, bits);
  write_to_output(d, "\r\nRoom flags: %s%s%s\r\n"
	  "Enter room flags, 0 to quit : ", cyn, bits, nrm);
  OLC_MODE(d) = REDIT_FLAGS;
}

/* For sector type. */
static void redit_disp_sector_menu(struct descriptor_data *d)
{
  clear_screen(d);
  column_list(d->character, 0, sector_types, NUM_ROOM_SECTORS, TRUE);
  write_to_output(d, "\r\nEnter sector type : ");
  OLC_MODE(d) = REDIT_SECTOR;
}

/* The main menu. */
static void redit_disp_menu(struct descriptor_data *d)
{
  char buf1[MAX_STRING_LENGTH];
  char buf2[MAX_STRING_LENGTH];
  struct room_data *room;

  get_char_colors(d->character);
  clear_screen(d);
  room = OLC_ROOM(d);

  sprintbitarray(room->room_flags, room_bits, RF_ARRAY_MAX, buf1);
  sprinttype(room->sector_type, sector_types, buf2, sizeof(buf2));
  write_to_output(d,
      "-- Room number : [%s%d%s] Room zone: [%s%d%s]\r\n"
      "%s1%s) Name        : %s%s\r\n"
      "%s2%s) Description :\r\n%s%s"
      "%s3%s) Room flags  : %s%s\r\n"
      "%s4%s) Sector type : %s%s\r\n",
      cyn, OLC_NUM(d), nrm,
      cyn, zone_table[OLC_ZNUM(d)].number, nrm,
      grn, nrm, yel, room->name,
      grn, nrm, yel, room->description,
      grn, nrm, cyn, buf1,
      grn, nrm, cyn, buf2);

  if (!CONFIG_DIAGONAL_DIRS)
  {
    write_to_output(d,
      "%s5%s) Exit north  : %s%d\r\n"
      "%s6%s) Exit east   : %s%d\r\n"
      "%s7%s) Exit south  : %s%d\r\n"
      "%s8%s) Exit west   : %s%d\r\n",
      grn, nrm, cyn,
      room->dir_option[NORTH] && room->dir_option[NORTH]->to_room != NOWHERE ?
      world[room->dir_option[NORTH]->to_room].number : -1,
      grn, nrm, cyn,
      room->dir_option[EAST] && room->dir_option[EAST]->to_room != NOWHERE ?
      world[room->dir_option[EAST]->to_room].number : -1,
      grn, nrm, cyn,
      room->dir_option[SOUTH] && room->dir_option[SOUTH]->to_room != NOWHERE ?
      world[room->dir_option[SOUTH]->to_room].number : -1,
      grn, nrm, cyn,
      room->dir_option[WEST] && room->dir_option[WEST]->to_room != NOWHERE ?
      world[room->dir_option[WEST]->to_room].number : -1);
  } else {
    write_to_output(d,
      "%s5%s) Exit north  : %s%-6d%s,  %sB%s) Exit northwest : %s%d\r\n"
      "%s6%s) Exit east   : %s%-6d%s,  %sC%s) Exit northeast : %s%d\r\n"
      "%s7%s) Exit south  : %s%-6d%s,  %sD%s) Exit southeast : %s%d\r\n"
      "%s8%s) Exit west   : %s%-6d%s,  %sE%s) Exit southwest : %s%d\r\n",
      grn, nrm, cyn,
      room->dir_option[NORTH] && room->dir_option[NORTH]->to_room != NOWHERE ?
      world[room->dir_option[NORTH]->to_room].number : -1, nrm,
      grn, nrm, cyn,
      room->dir_option[NORTHWEST] && room->dir_option[NORTHWEST]->to_room != NOWHERE ?
      world[room->dir_option[NORTHWEST]->to_room].number : -1,
      grn, nrm, cyn,
      room->dir_option[EAST] && room->dir_option[EAST]->to_room != NOWHERE ?
      world[room->dir_option[EAST]->to_room].number : -1, nrm,
      grn, nrm, cyn,
      room->dir_option[NORTHEAST] && room->dir_option[NORTHEAST]->to_room != NOWHERE ?
      world[room->dir_option[NORTHEAST]->to_room].number : -1,
      grn, nrm, cyn,
      room->dir_option[SOUTH] && room->dir_option[SOUTH]->to_room != NOWHERE ?
      world[room->dir_option[SOUTH]->to_room].number : -1, nrm,
      grn, nrm, cyn,
      room->dir_option[SOUTHEAST] && room->dir_option[SOUTHEAST]->to_room != NOWHERE ?
      world[room->dir_option[SOUTHEAST]->to_room].number : -1,
      grn, nrm, cyn,
      room->dir_option[WEST] && room->dir_option[WEST]->to_room != NOWHERE ?
      world[room->dir_option[WEST]->to_room].number : -1, nrm,
      grn, nrm, cyn,
      room->dir_option[SOUTHWEST] && room->dir_option[SOUTHWEST]->to_room != NOWHERE ?
      world[room->dir_option[SOUTHWEST]->to_room].number : -1
      );
  }
  write_to_output(d,
      "%s9%s) Exit up     : %s%d\r\n"
      "%sA%s) Exit down   : %s%d\r\n"
      "%sF%s) Extra descriptions menu\r\n"
      "%sS%s) Script      : %s%s\r\n"
       "%sW%s) Copy Room\r\n"
      "%sX%s) Delete Room\r\n"
      "%sQ%s) Quit\r\n"
      "Enter choice : ",
      grn, nrm, cyn,
      room->dir_option[UP] && room->dir_option[UP]->to_room != NOWHERE ?
      world[room->dir_option[UP]->to_room].number : -1,
      grn, nrm, cyn,
      room->dir_option[DOWN] && room->dir_option[DOWN]->to_room != NOWHERE ?
      world[room->dir_option[DOWN]->to_room].number : -1,
      grn, nrm,
          grn, nrm, cyn, OLC_SCRIPT(d) ? "Set." : "Not Set.",
          grn, nrm,
      grn, nrm,
      grn, nrm
      );

  OLC_MODE(d) = REDIT_MAIN_MENU;
}

/* Return another descriptor currently editing room vnum in zedit, if any.
 * Deleting a room underneath an open zedit session leaves OLC_NUM(dsc)
 * pointing at a missing room, causing zedit_save_internally() to bail before
 * copying unsaved zone headers and letting newly completed commands record
 * NOWHERE. */
static struct descriptor_data *redit_find_zedit_on_room(struct descriptor_data *d,
                                                        room_vnum vnum)
{
  struct descriptor_data *dsc;

  for (dsc = descriptor_list; dsc; dsc = dsc->next) {
    if (dsc != d && STATE(dsc) == CON_ZEDIT && dsc->olc &&
        OLC_NUM(dsc) == vnum)
      return dsc;
  }
  return NULL;
}

/* Update other open editors after delete_room(drnum) removes room dvnum and
 * shifts higher room rnums down by one: redit drafts clear exits to NOWHERE
 * and decrement higher targets across all NUM_OF_DIRS slots; sedit drafts
 * reset exact vnum matches in S_ROOMS to 0; zedit drafts only need higher
 * room rnums decremented because redit_find_zedit_on_room() prevents deleting
 * a room while any zedit session is open on it. */
static void redit_renumber_open_editors(struct descriptor_data *d,
                                        room_rnum drnum, room_vnum dvnum)
{
  struct descriptor_data *dsc;
  int j;

  for (dsc = descriptor_list; dsc; dsc = dsc->next) {
    if (dsc == d || !dsc->olc)
      continue;

    if (STATE(dsc) == CON_REDIT && OLC_ROOM(dsc)) {
      int cleared = 0;

      /* Walk all NUM_OF_DIRS slots so hidden diagonal exits stay valid when
       * CONFIG_DIAGONAL_DIRS is off, matching redit_save_internally(). */
      for (j = 0; j < NUM_OF_DIRS; j++) {
        struct room_direction_data *exit = OLC_ROOM(dsc)->dir_option[j];
        if (!exit || exit->to_room == NOWHERE)
          continue;
        if (exit->to_room == drnum) {
          exit->to_room = NOWHERE;
          cleared++;
        } else if (exit->to_room > drnum)
          exit->to_room--;
      }
      if (cleared)
        write_to_output(dsc, "\r\nRoom %d has been deleted; %d exit%s in the "
                             "room you are editing now lead%s nowhere.\r\n",
                        dvnum, cleared, cleared == 1 ? "" : "s",
                        cleared == 1 ? "s" : "");
    } else if (STATE(dsc) == CON_SEDIT && OLC_SHOP(dsc) && OLC_SHOP(dsc)->in_room) {
      int cleared = 0;

      /* S_ROOMS stores room vnums rather than rnums, so replace only exact
       * matches for the deleted room (matching delete_room() in genwld.c and
       * sedit_rooms_menu() in sedit.c) and leave higher vnums unchanged. */
      for (j = 0; S_ROOM(OLC_SHOP(dsc), j) != NOWHERE; j++) {
        if (S_ROOM(OLC_SHOP(dsc), j) == dvnum) {
          S_ROOM(OLC_SHOP(dsc), j) = 0;
          cleared++;
        }
      }
      if (cleared)
        write_to_output(dsc, "\r\nRoom %d has been deleted; %d room entr%s in "
                             "the shop you are editing %s been reset to room "
                             "0.\r\n", dvnum, cleared,
                        cleared == 1 ? "y" : "ies",
                        cleared == 1 ? "has" : "have");
    } else if (STATE(dsc) == CON_ZEDIT && OLC_ZONE(dsc) && OLC_ZONE(dsc)->cmd) {
      /* zedit_setup() loads commands owned by its room, which can include
       * cross-room MOB_TRIGGER/OBJ_TRIGGER T/V commands whose arg3 names
       * another room.  The X / REDIT_DELETE checks refuse to delete the room
       * zedit is open on, so M/O/D/R cannot name drnum, but a cross-room T/V
       * can; disable it to match delete_room()'s '*' cancellation so
       * save_zone() cannot index world[drnum] out of bounds. */
      int cmd_no, dead = 0, on_it = FALSE;
      int editing = zedit_is_editing_command(OLC_MODE(dsc));

      for (cmd_no = 0; OLC_ZONE(dsc)->cmd[cmd_no].command != 'S'; cmd_no++) {
        struct reset_com *cmd = &OLC_ZONE(dsc)->cmd[cmd_no];
        switch (cmd->command) {
        case 'M':
        case 'O':
          if (cmd->arg3 != (int)NOWHERE && cmd->arg3 > (int)drnum)
            cmd->arg3--;
          break;
        case 'T':
        case 'V':
          if (cmd->arg3 == (int)drnum) {
            zedit_disable_command(cmd);
            dead++;
            if (editing && cmd_no == OLC_VAL(dsc))
              on_it = TRUE;
          } else if (cmd->arg3 != (int)NOWHERE && cmd->arg3 > (int)drnum)
            cmd->arg3--;
          break;
        case 'D':
        case 'R':
          if (cmd->arg1 != (int)NOWHERE && cmd->arg1 > (int)drnum)
            cmd->arg1--;
          break;
        default:
          break;
        }
      }

      if (dead)
        write_to_output(dsc, "\r\nRoom %d has been deleted; %d reset "
                             "command%s in the zone you are editing no longer "
                             "%s anything.\r\n", dvnum, dead,
                        dead == 1 ? "" : "s", dead == 1 ? "does" : "do");
      if (on_it) {
        OLC_MODE(dsc) = ZEDIT_MAIN_MENU;
        write_to_output(dsc, "That was the command you were editing, so you "
                             "are back at the zone menu -- press return for "
                             "it.\r\n");
      }
    }
  }
}

/* The main loop*/
void redit_parse(struct descriptor_data *d, char *arg)
{
  int number;
  char *oldtext = NULL;

  switch (OLC_MODE(d)) {
  case REDIT_CONFIRM_SAVESTRING:
    switch (*arg) {
    case 'y':
    case 'Y':
      redit_save_internally(d);
      mudlog(CMP, MAX(LVL_BUILDER, GET_INVIS_LEV(d->character)), TRUE, "OLC: %s edits room %d.", GET_NAME(d->character), OLC_NUM(d));
      if (CONFIG_OLC_SAVE) {
        if (redit_save_to_disk(real_zone_by_thing(OLC_NUM(d))))
          write_to_output(d, "Room saved to disk.\r\n");
        else
          write_to_output(d, "Unable to save room %d to disk. The change is "
                             "still in memory.\r\n", OLC_NUM(d));
      } else
        write_to_output(d, "Room saved to memory.\r\n");
      /* Free everything. */
      cleanup_olc(d, CLEANUP_ALL);
      break;
    case 'n':
    case 'N':
      /* If not saving, we must free the script_proto list. We do so by 
       * assigning it to the edited room and letting free_room in 
       * cleanup_olc handle it. */
      OLC_ROOM(d)->proto_script = OLC_SCRIPT(d);
      cleanup_olc(d, CLEANUP_ALL);
      break;
    default:
      write_to_output(d, "Invalid choice!\r\nDo you wish to save your changes ? : ");
      break;
    }
    return;

  case REDIT_MAIN_MENU:
    switch (*arg) {
    case 'q':
    case 'Q':
      if (OLC_VAL(d)) { /* Something has been modified. */
        write_to_output(d, "Do you wish to save your changes? : ");
        OLC_MODE(d) = REDIT_CONFIRM_SAVESTRING;
      } else
        cleanup_olc(d, CLEANUP_ALL);
      return;
    case '1':
      write_to_output(d, "Enter room name:-\r\n] ");
      OLC_MODE(d) = REDIT_NAME;
      break;
    case '2':
      OLC_MODE(d) = REDIT_DESC;
      clear_screen(d);
      send_editor_help(d);
      write_to_output(d, "Enter room description:\r\n\r\n");

      if (OLC_ROOM(d)->description) {
	write_to_output(d, "%s", OLC_ROOM(d)->description);
	oldtext = strdup(OLC_ROOM(d)->description);
      }
      string_write(d, &OLC_ROOM(d)->description, MAX_ROOM_DESC, 0, oldtext);
      OLC_VAL(d) = 1;
      break;
    case '3':
      redit_disp_flag_menu(d);
      break;
    case '4':
      redit_disp_sector_menu(d);
      break;
    case '5':
      OLC_VAL(d) = NORTH;
      redit_disp_exit_menu(d);
      break;
    case '6':
      OLC_VAL(d) = EAST;
      redit_disp_exit_menu(d);
      break;
    case '7':
      OLC_VAL(d) = SOUTH;
      redit_disp_exit_menu(d);
      break;
    case '8':
      OLC_VAL(d) = WEST;
      redit_disp_exit_menu(d);
      break;
    case '9':
      OLC_VAL(d) = UP;
      redit_disp_exit_menu(d);
      break;
    case 'a':
    case 'A':
      OLC_VAL(d) = DOWN;
      redit_disp_exit_menu(d);
      break;
    case 'b':
    case 'B':
      if (!CONFIG_DIAGONAL_DIRS) {
        write_to_output(d, "Invalid choice!");
        redit_disp_menu(d);
      } else {
        OLC_VAL(d) = NORTHWEST;
        redit_disp_exit_menu(d);
      }
      break;
    case 'c':
    case 'C':
      if (!CONFIG_DIAGONAL_DIRS) {
        write_to_output(d, "Invalid choice!");
        redit_disp_menu(d);
      } else {
        OLC_VAL(d) = NORTHEAST;
        redit_disp_exit_menu(d);
      }
      break;
    case 'd':
    case 'D':
      if (!CONFIG_DIAGONAL_DIRS) {
        write_to_output(d, "Invalid choice!");
        redit_disp_menu(d);
      } else {
        OLC_VAL(d) = SOUTHEAST;
        redit_disp_exit_menu(d);
      }
      break;
    case 'e':
    case 'E':
      if (!CONFIG_DIAGONAL_DIRS) {
        write_to_output(d, "Invalid choice!");
        redit_disp_menu(d);
      } else {
        OLC_VAL(d) = SOUTHWEST;
        redit_disp_exit_menu(d);
      }
      break;
    case 'f':
    case 'F':
      /* If the extra description doesn't exist. */
      if (!OLC_ROOM(d)->ex_description)
	CREATE(OLC_ROOM(d)->ex_description, struct extra_descr_data, 1);
      OLC_DESC(d) = OLC_ROOM(d)->ex_description;
      redit_disp_extradesc_menu(d);
      break;
    case 'w':
    case 'W':
      write_to_output(d, "Copy what room? ");
      OLC_MODE(d) = REDIT_COPY;
      break;
    case 'x':
    case 'X': {
      struct descriptor_data *zed;

      if (real_room(OLC_NUM(d)) == NOWHERE) {
        write_to_output(d, "That room has never been saved -- quit without saving instead.\r\n");
        redit_disp_menu(d);
        return;
      }
      if ((zed = redit_find_zedit_on_room(d, OLC_NUM(d))) != NULL) {
        write_to_output(d, "Room %d is currently open in zedit by %s.\r\n",
                        OLC_NUM(d),
                        zed->character && d->character
                          ? PERS(zed->character, d->character) : "someone");
        redit_disp_menu(d);
        return;
      }
      /* Delete the room, prompt first. */
      write_to_output(d, "Are you sure you want to delete room %d? ", OLC_NUM(d));
      OLC_MODE(d) = REDIT_DELETE;
      break;
    }

    case 's':
    case 'S':
      OLC_SCRIPT_EDIT_MODE(d) = SCRIPT_MAIN_MENU;
      dg_script_menu(d);
      return;
    default:
      write_to_output(d, "Invalid choice!");
      redit_disp_menu(d);
      break;
    }
    return;


  case OLC_SCRIPT_EDIT:
    if (dg_script_edit_parse(d, arg)) return;
    break;

  case REDIT_NAME:
    if (!genolc_checkstring(d, arg))
      break;
    if (count_non_protocol_chars(arg) > MAX_ROOM_NAME / 2) {
      write_to_output(d, "Size limited to %d non-protocol characters.\r\n", MAX_ROOM_NAME / 2);
      break;
    }
    if (OLC_ROOM(d)->name)
      free(OLC_ROOM(d)->name);
    arg[MAX_ROOM_NAME - 1] = '\0';
    OLC_ROOM(d)->name = str_udup(arg);
    break;

  case REDIT_DESC:
    /* We will NEVER get here, we hope. */
    mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: Reached REDIT_DESC case in parse_redit().");
    write_to_output(d, "Oops, in REDIT_DESC.\r\n");
    break;

  case REDIT_FLAGS:
    number = atoi(arg);
    if (number < 0 || number > NUM_ROOM_FLAGS) {
      write_to_output(d, "That is not a valid choice!\r\n");
      redit_disp_flag_menu(d);
    } else if (number == 0)
      break;
    else {
      /* Toggle the bit. */
      TOGGLE_BIT_AR(OLC_ROOM(d)->room_flags, number - 1);
      redit_disp_flag_menu(d);
    }
    return;

  case REDIT_SECTOR:
    number = atoi(arg) - 1;
    if (number < 0 || number >= NUM_ROOM_SECTORS) {
      write_to_output(d, "Invalid choice!");
      redit_disp_sector_menu(d);
      return;
    }
    OLC_ROOM(d)->sector_type = number;
    break;

  case REDIT_EXIT_MENU:
    switch (*arg) {
    case '0':
      break;
    case '1':
      OLC_MODE(d) = REDIT_EXIT_NUMBER;
      write_to_output(d, "Exit to room number : ");
      return;
    case '2':
      OLC_MODE(d) = REDIT_EXIT_DESCRIPTION;
      send_editor_help(d);
      write_to_output(d, "Enter exit description:\r\n\r\n");
      if (OLC_EXIT(d)->general_description) {
	write_to_output(d, "%s", OLC_EXIT(d)->general_description);
	oldtext = strdup(OLC_EXIT(d)->general_description);
      }
      string_write(d, &OLC_EXIT(d)->general_description, MAX_EXIT_DESC, 0, oldtext);
      return;
    case '3':
      OLC_MODE(d) = REDIT_EXIT_KEYWORD;
      write_to_output(d, "Enter keywords : ");
      return;
    case '4':
      OLC_MODE(d) = REDIT_EXIT_KEY;
      write_to_output(d, "Enter key vnum (-1 for none, return to keep) : ");
      return;
    case '5':
      OLC_MODE(d) = REDIT_EXIT_DOORFLAGS;
      redit_disp_exit_flag_menu(d);
      return;
    case '6':
      /*
       * Delete an exit.
       */
      if (OLC_EXIT(d)->keyword)
	free(OLC_EXIT(d)->keyword);
      if (OLC_EXIT(d)->general_description)
	free(OLC_EXIT(d)->general_description);
      if (OLC_EXIT(d))
	free(OLC_EXIT(d));
      OLC_EXIT(d) = NULL;
      break;
    default:
      write_to_output(d, "Try again : ");
      return;
    }
    break;

  case REDIT_EXIT_NUMBER:
    if ((number = atoi(arg)) != -1)
      if ((number = real_room(number)) == NOWHERE) {
	write_to_output(d, "That room does not exist, try again : ");
	return;
      }
    OLC_EXIT(d)->to_room = number;
    redit_disp_exit_menu(d);
    return;

  case REDIT_EXIT_DESCRIPTION:
    /* We should NEVER get here, hopefully. */
    mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: Reached REDIT_EXIT_DESC case in parse_redit");
    write_to_output(d, "Oops, in REDIT_EXIT_DESCRIPTION.\r\n");
    break;

  case REDIT_EXIT_KEYWORD:
    if (OLC_EXIT(d)->keyword)
      free(OLC_EXIT(d)->keyword);
    OLC_EXIT(d)->keyword = str_udup(arg);
    redit_disp_exit_menu(d);
    return;

  case REDIT_EXIT_KEY: {
    const char *p = arg;
    char *endptr;
    long val;

    while (*p && isspace((unsigned char)*p))
      p++;
    if (!*p) {
      /* Pressing return leaves the existing key untouched. */
      redit_disp_exit_menu(d);
      return;
    }

    errno = 0;
    val = strtol(p, &endptr, 10);
    while (*endptr && isspace((unsigned char)*endptr))
      endptr++;
    if (endptr == p || *endptr != '\0' || errno == ERANGE ||
        val > (long)IDXTYPE_MAX || (val >= 0 && (obj_vnum)val == NOTHING)) {
      write_to_output(d, "Invalid key number, try again : ");
      return;
    }

    OLC_EXIT(d)->key = (val < 0) ? NOTHING : (obj_vnum)val;
    redit_disp_exit_menu(d);
    return;
  }

  case REDIT_EXIT_DOORFLAGS:
    number = atoi(arg);
    if (number < 0 || number > 4) {
      write_to_output(d, "That's not a valid choice!\r\n");
      redit_disp_exit_flag_menu(d);
    } else {
      /* Doors are a bit idiotic, don't you think? :) -- I agree. -gg */
      OLC_EXIT(d)->exit_info = (number == 0 ? 0 :
				(number == 1 ? EX_ISDOOR :
                (number == 2 ? EX_ISDOOR | EX_PICKPROOF :
                (number == 3 ? EX_ISDOOR | EX_HIDDEN :
                (number == 4 ? EX_ISDOOR | EX_PICKPROOF | EX_HIDDEN : 0)))));
      /* Jump back to the menu system. */
      redit_disp_exit_menu(d);
    }
    return;

  case REDIT_EXTRADESC_KEY:
    if (genolc_checkstring(d, arg)) {
      if (OLC_DESC(d)->keyword)
        free(OLC_DESC(d)->keyword);
      OLC_DESC(d)->keyword = str_udup(arg);
    }
    redit_disp_extradesc_menu(d);
    return;

  case REDIT_EXTRADESC_MENU:
    switch ((number = atoi(arg))) {
    case 0:
      /* If something got left out, delete the extra description when backing 
         out to the menu. */
      if (OLC_DESC(d)->keyword == NULL || OLC_DESC(d)->description == NULL) {
	struct extra_descr_data *temp;
	if (OLC_DESC(d)->keyword)
	  free(OLC_DESC(d)->keyword);
	if (OLC_DESC(d)->description)
	  free(OLC_DESC(d)->description);

	/* Clean up pointers. */
	REMOVE_FROM_LIST(OLC_DESC(d), OLC_ROOM(d)->ex_description, next);
	free(OLC_DESC(d));
      }
      break;
    case 1:
      OLC_MODE(d) = REDIT_EXTRADESC_KEY;
      write_to_output(d, "Enter keywords, separated by spaces : ");
      return;
    case 2:
      OLC_MODE(d) = REDIT_EXTRADESC_DESCRIPTION;
      send_editor_help(d);
      write_to_output(d, "Enter extra description:\r\n\r\n");
      if (OLC_DESC(d)->description) {
	write_to_output(d, "%s", OLC_DESC(d)->description);
	oldtext = strdup(OLC_DESC(d)->description);
      }
      string_write(d, &OLC_DESC(d)->description, MAX_MESSAGE_LENGTH, 0, oldtext);
      return;
    case 3:
      if (OLC_DESC(d)->keyword == NULL || OLC_DESC(d)->description == NULL) {
	write_to_output(d, "You can't edit the next extra description without completing this one.\r\n");
	redit_disp_extradesc_menu(d);
      } else {
	struct extra_descr_data *new_extra;

	if (OLC_DESC(d)->next)
	  OLC_DESC(d) = OLC_DESC(d)->next;
	else {
	  /* Make new extra description and attach at end. */
	  CREATE(new_extra, struct extra_descr_data, 1);
	  OLC_DESC(d)->next = new_extra;
	  OLC_DESC(d) = new_extra;
	}
	redit_disp_extradesc_menu(d);
      }
      return;
    }
    break;

  case REDIT_COPY:
    if ((number = real_room(atoi(arg))) != NOWHERE) {
      redit_setup_existing(d, number);
    } else
      write_to_output(d, "That room does not exist.\r\n");
    break;
  
  case REDIT_DELETE:
    if (*arg == 'y' || *arg == 'Y') {
      struct descriptor_data *zed = redit_find_zedit_on_room(d, OLC_NUM(d));
      room_rnum drnum = real_room(OLC_NUM(d));

      if (zed) {
        write_to_output(d, "Room %d is currently open in zedit by %s.\r\n",
                        OLC_NUM(d),
                        zed->character && d->character
                          ? PERS(zed->character, d->character) : "someone");
        redit_disp_menu(d);
        return;
      }

      if (drnum != NOWHERE && delete_room(drnum)) {
        redit_renumber_open_editors(d, drnum, OLC_NUM(d));
        write_to_output(d, "Room deleted.\r\n");
        /* Same toggle the save path honours.  save_all() writes the room
         * file and every zone file delete_room() just flagged -- and
         * whatever else is on the save list, which is why the answer
         * below is not about this delete alone. */
        if (CONFIG_OLC_SAVE && !save_all())
          write_to_output(d, "Not every world file that was waiting to be "
                             "saved could be written; see the syslog.\r\n");

        /* Free the editor's detached script list along with the working copy. */
        OLC_ROOM(d)->proto_script = OLC_SCRIPT(d);
        OLC_SCRIPT(d) = NULL;
        cleanup_olc(d, CLEANUP_ALL);
        return;
      }
      /* Nothing was deleted, so keep the session open rather than
       * discarding the builder's unsaved work. */
      write_to_output(d, "Couldn't delete the room!\r\n");
      redit_disp_menu(d);
      return;
    } else if (*arg == 'n' || *arg == 'N') {
      redit_disp_menu(d);
      OLC_MODE(d) = REDIT_MAIN_MENU;
      return;
    } else
      write_to_output(d, "Please answer 'Y' or 'N': ");

    return;

  default:
    /* We should never get here. */
    mudlog(BRF, LVL_BUILDER, TRUE, "SYSERR: Reached default case in parse_redit");
    break;
  }
  /* If we get this far, something has been changed. */
  OLC_VAL(d) = 1;
  redit_disp_menu(d);
}

void redit_string_cleanup(struct descriptor_data *d, int terminator)
{
  switch (OLC_MODE(d)) {
  case REDIT_DESC:
    redit_disp_menu(d);
    break;
  case REDIT_EXIT_DESCRIPTION:
    redit_disp_exit_menu(d);
    break;
  case REDIT_EXTRADESC_DESCRIPTION:
    redit_disp_extradesc_menu(d);
    break;
  }
}
