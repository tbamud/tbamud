/**
* @file genzon.h
* Generic OLC Library - Zones.
* 
* Part of the core tbaMUD source code distribution, which is a derivative
* of, and continuation of, CircleMUD.
* 
* This source code, which was not part of the CircleMUD legacy code,
* is attributed to:
* Copyright 1996 by Harvey Gilpin, 1997-2001 by George Greer.                                                    
*/
#ifndef _GENZON_H_
#define _GENZON_H_

enum zone_room_group_tri {
  ZRG_NO = 0,
  ZRG_YES,
  ZRG_MAYBE
};

struct zone_room_group_obj {
  int obj_rnum;
  room_rnum room;
  int parent;
  bool on_floor;
  bool alive;
  bool uncertain;
};

struct zone_room_group_mob {
  int mob_rnum;
  bool uncertain;
};

struct zone_room_group_state {
  room_rnum cmd_room;
  room_rnum mob_room;
  room_rnum tmob_room;
  room_rnum tobj_room;
  room_rnum last_mob_cmd_room;
  room_rnum last_tmob_cmd_room;
  room_rnum last_tobj_cmd_room;
  enum zone_room_group_tri last_cmd;
  enum zone_room_group_tri has_mob;
  enum zone_room_group_tri tmob_state;
  enum zone_room_group_tri tobj_state;
  struct zone_room_group_obj *obj_rooms;
  int num_obj_rooms;
  int cap_obj_rooms;
  struct zone_room_group_mob *mobs;
  int num_mobs;
  int cap_mobs;
};

void zone_room_group_init(struct zone_room_group_state *st);
void zone_room_group_free(struct zone_room_group_state *st);
room_rnum zone_room_group_step(struct zone_room_group_state *st,
                               const struct reset_com *cmd);
unsigned long genzon_next_cmd_id(void);
extern void (*genzon_on_live_cmd_deleted)(zone_rnum znum, unsigned long cmd_id);

zone_rnum create_new_zone(zone_vnum vzone_num, room_vnum bottom, room_vnum top, const char **error);
void remove_room_zone_commands(zone_rnum zone, room_rnum room_num);
void remove_zone_commands_by_ids(zone_rnum zone, const unsigned long *ids, int count);
int save_zone(zone_rnum zone_num);
int count_commands(struct reset_com *list);
void add_cmd_to_list(struct reset_com **list, struct reset_com *newcmd, int pos);
int new_command(struct zone_data *zone, int pos);
void delete_zone_command(struct zone_data *zone, int pos);
void delete_live_zone_command(zone_rnum znum, int pos);
int zone_rnum_list_contains(const int *list, int count, int rnum);
void zone_rnum_list_add(int **list, int *count, int *cap, int rnum);
zone_rnum real_zone_by_thing(room_vnum vznum);
void create_world_index(int znum, const char *type);
int remove_world_index(int znum, const char *type);

#endif /* _GENZON_H_ */
