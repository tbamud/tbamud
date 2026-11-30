/* Regression tests for gain_exp_regardless() during Happy Hour so that
 * immortal advance/demote commands land on the exact requested level rather
 * than overshooting when HAPPY_EXP is active. */
#include <string.h>

#include "unity.h"

#include "conf.h"
#include "sysdep.h"
#include "structs.h"
#include "utils.h"
#include "comm.h"
#include "class.h"
#include "db.h"

/* Stub reboot_wizlists() referenced by limits.c so we link without db.c. */
void reboot_wizlists(void)
{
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

static void test_demote_reset_and_relevel_does_not_overshoot_during_happy_hour(void)
{
  int target_exp = level_exp(CLASS_WARRIOR, 5);

  HAPPY_EXP = 100;
  HAPPY_TIME = 10;

  /* After do_start() resets a demoted player to level 1 / 0 exp, advancing
   * to the target level must not lift them past it. */
  GET_LEVEL(&pc) = 1;
  GET_EXP(&pc) = 0;

  gain_exp_regardless(&pc, target_exp - GET_EXP(&pc));

  TEST_ASSERT_EQUAL_INT(5, GET_LEVEL(&pc));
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
  RUN_TEST(test_demote_reset_and_relevel_does_not_overshoot_during_happy_hour);
  RUN_TEST(test_negative_gain_is_applied_exactly_and_clamped_at_zero);

  return UNITY_END();
}
