/* Regression tests for gain_exp_regardless() during Happy Hour so that
 * immortal advance/demote commands land on the exact requested level rather
 * than overshooting when HAPPY_EXP is active. */
#include <stdlib.h>
#include <string.h>

#include "unity.h"

#include "conf.h"
#include "sysdep.h"
#include "structs.h"
#include "utils.h"
#include "comm.h"
#include "class.h"
#include "db.h"
#include "fight.h"
#include "handler.h"
#include "dg_scripts.h"

/* Stubs for limits.c helpers outside gain_exp_regardless(), including
 * check_idling()/point_update() references resolved on toolchains without PE
 * section GC (such as native Windows MinGW). */
void reboot_wizlists(void)
{
}

int Crash_idlesave(struct char_data *ch)
{
  (void)ch;
  return 0;
}

int Crash_rentsave(struct char_data *ch, int cost)
{
  (void)ch;
  (void)cost;
  return 0;
}

int damage(struct char_data *ch, struct char_data *victim, int dam, int attacktype)
{
  (void)ch;
  (void)victim;
  (void)dam;
  (void)attacktype;
  return 0;
}

void update_pos(struct char_data *victim)
{
  (void)victim;
}

void update_char_objects(struct char_data *ch)
{
  (void)ch;
}

struct obj_data **protect_obj_walk(struct obj_data **next)
{
  return next;
}

void obj_from_obj(struct obj_data *obj)
{
  (void)obj;
}

void obj_to_obj(struct obj_data *obj, struct obj_data *obj_to)
{
  (void)obj;
  (void)obj_to;
}

void obj_to_room(struct obj_data *object, room_rnum room)
{
  (void)object;
  (void)room;
}

void extract_obj(struct obj_data *obj)
{
  (void)obj;
}

void timer_otrigger(obj_data *obj)
{
  (void)obj;
}

void game_info(const char *messg, ...)
{
  (void)messg;
}

static struct char_data pc;
static struct player_special_data pc_specials;
static char pc_name[] = "Testplayer";

void setUp(void)
{
  logfile = stderr;
  memset(&config_info, 0, sizeof(config_info));
  memset(&happy_data, 0, sizeof(happy_data));
  memset(&pc, 0, sizeof(pc));
  memset(&pc_specials, 0, sizeof(pc_specials));

  pc.player_specials = &pc_specials;
  pc.player.name = pc_name;
  GET_CLASS(&pc) = CLASS_WARRIOR;
  GET_CON(&pc) = 10;
  GET_WIS(&pc) = 10;
  GET_LEVEL(&pc) = 1;
  GET_EXP(&pc) = 1;
}

void tearDown(void)
{
  free(GET_TITLE(&pc));
  GET_TITLE(&pc) = NULL;
}

static void test_advance_to_target_level_does_not_overshoot_during_happy_hour(void)
{
  int target_exp = level_exp(CLASS_WARRIOR, 10);

  HAPPY_EXP = 100;
  HAPPY_TIME = 10;

  /* Same calculation used by do_advance() in src/act.wizard.c. */
  gain_exp_regardless(&pc, target_exp - GET_EXP(&pc));

  TEST_ASSERT_EQUAL_INT(10, GET_LEVEL(&pc));
  TEST_ASSERT_EQUAL_INT(target_exp, GET_EXP(&pc));
}

static void test_demote_does_not_overshoot_target_level_during_happy_hour(void)
{
  int target_exp = level_exp(CLASS_WARRIOR, 10);

  HAPPY_EXP = 100;
  HAPPY_TIME = 10;

  /* Match do_advance()'s demote path in src/act.wizard.c: do_start() resets
   * the victim to 1 XP, then do_advance() assigns the requested target level
   * before calling gain_exp_regardless(). At level 10 with +100% Happy Hour,
   * the old code awarded 1 + 2 * 499,999 = 999,999 XP and lifted the player
   * to level 11 instead of leaving them at level 10. */
  GET_LEVEL(&pc) = 10;
  GET_EXP(&pc) = 1;

  gain_exp_regardless(&pc, target_exp - GET_EXP(&pc));

  TEST_ASSERT_EQUAL_INT(10, GET_LEVEL(&pc));
  TEST_ASSERT_EQUAL_INT(target_exp, GET_EXP(&pc));
}

static void test_negative_gain_is_applied_exactly_and_clamped_at_zero(void)
{
  HAPPY_EXP = 100;
  HAPPY_TIME = 10;
  GET_EXP(&pc) = 500;

  gain_exp_regardless(&pc, -200);
  TEST_ASSERT_EQUAL_INT(300, GET_EXP(&pc));

  gain_exp_regardless(&pc, -1000);
  TEST_ASSERT_EQUAL_INT(0, GET_EXP(&pc));
}

int main(void)
{
  UNITY_BEGIN();

  RUN_TEST(test_advance_to_target_level_does_not_overshoot_during_happy_hour);
  RUN_TEST(test_demote_does_not_overshoot_target_level_during_happy_hour);
  RUN_TEST(test_negative_gain_is_applied_exactly_and_clamped_at_zero);

  return UNITY_END();
}
