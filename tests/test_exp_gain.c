/* Regression tests for Happy Hour experience bonuses and caps across
 * apply_happy_hour_exp_bonus(), calculate_exp_gain(), gain_exp(),
 * solo_gain(), perform_group_gain(), group_gain(), and
 * generic_complete_quest(). */
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "unity.h"

/* Include fight.c directly to reach static solo_gain(), perform_group_gain(),
 * and group_gain(); section GC discards unrelated combat code. */
#include "fight.c"

/* db.c is not linked, so the quest table and fight_messages live here. */
struct aq_data *aquest_table = NULL;
qst_rnum total_quests = 0;
struct message_list fight_messages[MAX_MESSAGES];

/* class.c is not linked; keep level thresholds unreachable unless tested. */
int level_exp(int chclass, int level)
{
  (void)chclass;
  (void)level;
  return INT_MAX;
}

void advance_level(struct char_data *ch)
{
  (void)ch;
}

const char *title_male(int chclass, int level)
{
  (void)chclass;
  (void)level;
  return "";
}

const char *title_female(int chclass, int level)
{
  (void)chclass;
  (void)level;
  return "";
}

void reboot_wizlists(void)
{
}

/* Stub object helpers referenced by generic_complete_quest(). */
obj_rnum real_object(obj_vnum vnum)
{
  (void)vnum;
  return NOTHING;
}

struct obj_data *read_object(obj_vnum nr, int type)
{
  (void)nr;
  (void)type;
  return NULL;
}

void obj_to_char(struct obj_data *object, struct char_data *ch)
{
  (void)object;
  (void)ch;
}

static char shown[MAX_STRING_LENGTH];

size_t send_to_char(struct char_data *ch, const char *messg, ...)
{
  size_t len = strlen(shown);
  va_list args;

  (void)ch;
  va_start(args, messg);
  vsnprintf(shown + len, sizeof(shown) - len, messg, args);
  va_end(args);
  return strlen(shown) - len;
}

static struct char_data pc;
static struct player_special_data pc_specials;
static struct char_data npc;
static struct char_data victim;
static struct aq_data test_quest;

static void reset_char_pc(struct char_data *ch, struct player_special_data *specials,
                          int level, int exp)
{
  memset(ch, 0, sizeof(*ch));
  memset(specials, 0, sizeof(*specials));
  ch->player_specials = specials;
  GET_LEVEL(ch) = level;
  GET_EXP(ch) = exp;
  IN_ROOM(ch) = 0;
  GET_QUEST(ch) = NOTHING;
}

static void reset_char_npc(struct char_data *ch, int level, int exp)
{
  memset(ch, 0, sizeof(*ch));
  ch->player_specials = &dummy_mob;
  SET_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  GET_LEVEL(ch) = level;
  GET_EXP(ch) = exp;
  IN_ROOM(ch) = 0;
}

static void set_happy_hour(int exp_rate, int ticks_left)
{
  memset(&happy_data, 0, sizeof(happy_data));
  HAPPY_EXP = exp_rate;
  HAPPY_TIME = ticks_left;
}

void setUp(void)
{
  logfile = stderr;
  memset(&config_info, 0, sizeof(config_info));
  CONFIG_MAX_EXP_GAIN = 100000;
  CONFIG_MAX_EXP_LOSS = 500000;
  CONFIG_NO_MORT_TO_IMMORT = YES;

  set_happy_hour(0, 0);
  reset_char_pc(&pc, &pc_specials, 10, 0);
  reset_char_npc(&npc, 10, 0);
  reset_char_npc(&victim, 10, 3000);

  memset(&test_quest, 0, sizeof(test_quest));
  test_quest.vnum = 100;
  test_quest.done = "Quest done.";
  test_quest.obj_reward = NOTHING;
  test_quest.next_quest = NOTHING;
  aquest_table = &test_quest;
  total_quests = 1;

  shown[0] = '\0';
}

void tearDown(void)
{
  if (pc_specials.saved.completed_quests) {
    free(pc_specials.saved.completed_quests);
    pc_specials.saved.completed_quests = NULL;
  }
  aquest_table = NULL;
  total_quests = 0;
}

/* =========================================================
 * apply_happy_hour_exp_bonus / calculate_exp_gain
 * ========================================================= */

static void test_apply_happy_hour_exp_bonus_inactive(void)
{
  set_happy_hour(50, 0); /* time left is 0 -> inactive */
  TEST_ASSERT_EQUAL_INT(1000, apply_happy_hour_exp_bonus(1000));

  set_happy_hour(0, 10); /* rate is 0 -> inactive */
  TEST_ASSERT_EQUAL_INT(1000, apply_happy_hour_exp_bonus(1000));
}

static void test_apply_happy_hour_exp_bonus_active_exact_and_bounds(void)
{
  set_happy_hour(50, 10);
  TEST_ASSERT_EQUAL_INT(1500, apply_happy_hour_exp_bonus(1000));
  TEST_ASSERT_EQUAL_INT(0, apply_happy_hour_exp_bonus(0));
  /* Negative values must not have XP loss amplified. */
  TEST_ASSERT_EQUAL_INT(-200, apply_happy_hour_exp_bonus(-200));

  set_happy_hour(29, 10);
  TEST_ASSERT_EQUAL_INT(1290, apply_happy_hour_exp_bonus(1000));

  /* Clamps cleanly to INT_MAX instead of overflowing signed int. */
  set_happy_hour(1000, 10);
  TEST_ASSERT_EQUAL_INT(INT_MAX, apply_happy_hour_exp_bonus(INT_MAX));
  TEST_ASSERT_EQUAL_INT(INT_MAX, apply_happy_hour_exp_bonus(300000000));
}

static void test_calculate_exp_gain_pc_vs_npc(void)
{
  CONFIG_MAX_EXP_GAIN = 1200;
  set_happy_hour(50, 10);

  /* Mortal PC is boosted once and capped at CONFIG_MAX_EXP_GAIN. */
  TEST_ASSERT_EQUAL_INT(750, calculate_exp_gain(&pc, 500));
  TEST_ASSERT_EQUAL_INT(1200, calculate_exp_gain(&pc, 1000));

  /* NPC is boosted once without the PC max-gain cap. */
  TEST_ASSERT_EQUAL_INT(1500, calculate_exp_gain(&npc, 1000));

  /* Non-positive gain is returned unchanged. */
  TEST_ASSERT_EQUAL_INT(0, calculate_exp_gain(&pc, 0));
  TEST_ASSERT_EQUAL_INT(-50, calculate_exp_gain(&pc, -50));
}

static void test_calculate_exp_gain_ineligible_and_zero_cap(void)
{
  set_happy_hour(50, 10);

  /* Immortals and level-0 players are ineligible in gain_exp(). */
  GET_LEVEL(&pc) = LVL_IMMORT;
  TEST_ASSERT_EQUAL_INT(0, calculate_exp_gain(&pc, 600));

  GET_LEVEL(&pc) = 0;
  TEST_ASSERT_EQUAL_INT(0, calculate_exp_gain(&pc, 600));

  /* Zero or negative max_exp_gain caps positive mortal awards at 0. */
  GET_LEVEL(&pc) = 10;
  CONFIG_MAX_EXP_GAIN = 0;
  TEST_ASSERT_EQUAL_INT(0, calculate_exp_gain(&pc, 600));

  CONFIG_MAX_EXP_GAIN = -10;
  TEST_ASSERT_EQUAL_INT(0, calculate_exp_gain(&pc, 600));
}

/* =========================================================
 * gain_exp
 * ========================================================= */

static void test_gain_exp_applies_bonus_once_and_caps_pc(void)
{
  CONFIG_MAX_EXP_GAIN = 1200;
  set_happy_hour(50, 10);

  gain_exp(&pc, 600);
  TEST_ASSERT_EQUAL_INT(900, GET_EXP(&pc));

  gain_exp(&pc, 1000);
  TEST_ASSERT_EQUAL_INT(900 + 1200, GET_EXP(&pc));
}

/* =========================================================
 * Solo combat (solo_gain)
 * ========================================================= */

static void test_solo_gain_pc_happy_hour_applied_once(void)
{
  /* victim exp 3000 -> base exp 1000; +50% Happy Hour -> 1500 once. */
  set_happy_hour(50, 10);
  solo_gain(&pc, &victim);

  TEST_ASSERT_EQUAL_INT(1500, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING("You receive 1500 experience points.\r\n", shown);
}

static void test_solo_gain_pc_capped_with_and_without_happy_hour(void)
{
  /* With Happy Hour: base 1000 -> +100% = 2000 -> capped at 1200. */
  CONFIG_MAX_EXP_GAIN = 1200;
  set_happy_hour(100, 10);
  solo_gain(&pc, &victim);

  TEST_ASSERT_EQUAL_INT(1200, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING("You receive 1200 experience points.\r\n", shown);

  /* Without Happy Hour: level-diff bonus pushes 1000 -> 2000 -> capped at 1200. */
  shown[0] = '\0';
  GET_EXP(&pc) = 0;
  GET_LEVEL(&victim) = GET_LEVEL(&pc) + 8;
  set_happy_hour(0, 0);
  solo_gain(&pc, &victim);

  TEST_ASSERT_EQUAL_INT(1200, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING("You receive 1200 experience points.\r\n", shown);
}

static void test_solo_gain_npc_happy_hour_applied_once_uncapped(void)
{
  CONFIG_MAX_EXP_GAIN = 1200;
  set_happy_hour(50, 10);
  solo_gain(&npc, &victim);

  TEST_ASSERT_EQUAL_INT(1500, GET_EXP(&npc));
  TEST_ASSERT_EQUAL_STRING("You receive 1500 experience points.\r\n", shown);
}

/* =========================================================
 * Group combat (perform_group_gain / group_gain)
 * ========================================================= */

static void test_perform_group_gain_pc_happy_hour_applied_once(void)
{
  set_happy_hour(50, 10);
  perform_group_gain(&pc, 600, &victim);

  TEST_ASSERT_EQUAL_INT(900, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING("You receive your share of experience -- 900 points.\r\n", shown);
}

static void test_perform_group_gain_pc_and_npc_capped(void)
{
  CONFIG_MAX_EXP_GAIN = 1000;
  set_happy_hour(50, 10);

  perform_group_gain(&pc, 800, &victim);
  TEST_ASSERT_EQUAL_INT(1000, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING("You receive your share of experience -- 1000 points.\r\n", shown);

  shown[0] = '\0';
  perform_group_gain(&npc, 800, &victim);
  TEST_ASSERT_EQUAL_INT(1000, GET_EXP(&npc));
  TEST_ASSERT_EQUAL_STRING("You receive your share of experience -- 1000 points.\r\n", shown);
}

static void test_group_gain_awards_each_member_once(void)
{
  struct char_data pc2;
  struct player_special_data pc2_specials;
  struct group_data grp;

  reset_char_pc(&pc2, &pc2_specials, 10, 0);
  memset(&grp, 0, sizeof(grp));
  grp.members = create_list();
  add_to_list(&pc, grp.members);
  add_to_list(&pc2, grp.members);
  pc.group = &grp;
  pc2.group = &grp;

  /* victim exp 3000 -> tot_gain = 1000 + 2 - 1 = 1001 -> base = 500 each.
   * +50% Happy Hour -> 750 each (not 1125). */
  set_happy_hour(50, 10);
  group_gain(&pc, &victim);

  TEST_ASSERT_EQUAL_INT(750, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_INT(750, GET_EXP(&pc2));
  TEST_ASSERT_EQUAL_STRING(
      "You receive your share of experience -- 750 points.\r\n"
      "You receive your share of experience -- 750 points.\r\n",
      shown);

  free_list(grp.members);
}

/* =========================================================
 * Quest completion (generic_complete_quest)
 * ========================================================= */

static void test_quest_reward_happy_hour_applied_once(void)
{
  test_quest.exp_reward = 600;
  GET_QUEST(&pc) = test_quest.vnum;
  GET_QUEST_COUNTER(&pc) = 1;
  set_happy_hour(50, 10);

  generic_complete_quest(&pc);

  TEST_ASSERT_EQUAL_INT(900, GET_EXP(&pc));
  TEST_ASSERT_NOT_NULL(strstr(shown, "You have been awarded 900 experience points for your service.\r\n"));
}

static void test_quest_reward_capped_during_and_outside_happy_hour(void)
{
  CONFIG_MAX_EXP_GAIN = 1000;

  /* During Happy Hour: 800 * 1.5 = 1200 -> capped at 1000. */
  test_quest.exp_reward = 800;
  GET_QUEST(&pc) = test_quest.vnum;
  GET_QUEST_COUNTER(&pc) = 1;
  set_happy_hour(50, 10);

  generic_complete_quest(&pc);
  TEST_ASSERT_EQUAL_INT(1000, GET_EXP(&pc));
  TEST_ASSERT_NOT_NULL(strstr(shown, "You have been awarded 1000 experience points for your service.\r\n"));

  /* Outside Happy Hour: 1500 -> capped at 1000, message must also report 1000. */
  shown[0] = '\0';
  GET_EXP(&pc) = 0;
  test_quest.exp_reward = 1500;
  GET_QUEST(&pc) = test_quest.vnum;
  GET_QUEST_COUNTER(&pc) = 1;
  set_happy_hour(0, 0);

  generic_complete_quest(&pc);
  TEST_ASSERT_EQUAL_INT(1000, GET_EXP(&pc));
  TEST_ASSERT_NOT_NULL(strstr(shown, "You have been awarded 1000 experience points for your service.\r\n"));
}

static void test_immortal_receives_no_exp_or_award_message(void)
{
  GET_LEVEL(&pc) = LVL_IMMORT;
  set_happy_hour(50, 10);

  perform_group_gain(&pc, 600, &victim);
  TEST_ASSERT_EQUAL_INT(0, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING("", shown);

  solo_gain(&pc, &victim);
  TEST_ASSERT_EQUAL_INT(0, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING("", shown);

  test_quest.exp_reward = 600;
  GET_QUEST(&pc) = test_quest.vnum;
  GET_QUEST_COUNTER(&pc) = 1;
  generic_complete_quest(&pc);
  TEST_ASSERT_EQUAL_INT(0, GET_EXP(&pc));
  TEST_ASSERT_NULL(strstr(shown, "experience"));
}

static void test_zero_max_exp_gain_suppresses_exp_messages_and_one_point_uses_singular(void)
{
  /* max_exp_gain = 0 credits 0 XP and must not emit the one-point message. */
  CONFIG_MAX_EXP_GAIN = 0;
  set_happy_hour(50, 10);

  solo_gain(&pc, &victim);
  TEST_ASSERT_EQUAL_INT(0, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING("", shown);

  perform_group_gain(&pc, 600, &victim);
  TEST_ASSERT_EQUAL_INT(0, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING("", shown);

  test_quest.exp_reward = 600;
  GET_QUEST(&pc) = test_quest.vnum;
  GET_QUEST_COUNTER(&pc) = 1;
  generic_complete_quest(&pc);
  TEST_ASSERT_EQUAL_INT(0, GET_EXP(&pc));
  TEST_ASSERT_NULL(strstr(shown, "experience"));

  /* Singular combat messages are preserved when award == 1. */
  shown[0] = '\0';
  CONFIG_MAX_EXP_GAIN = 1;
  set_happy_hour(0, 0);

  solo_gain(&pc, &victim);
  TEST_ASSERT_EQUAL_INT(1, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING("You receive one lousy experience point.\r\n", shown);

  shown[0] = '\0';
  perform_group_gain(&pc, 1, &victim);
  TEST_ASSERT_EQUAL_INT(2, GET_EXP(&pc));
  TEST_ASSERT_EQUAL_STRING(
      "You receive your share of experience -- one measly little point!\r\n",
      shown);
}

static void test_negative_quest_exp_is_ignored_during_and_outside_happy_hour(void)
{
  /* A malformed negative QST_EXP must not drain existing XP or report a
   * negative award, whether or not Happy Hour is active. */
  GET_EXP(&pc) = 40;
  test_quest.exp_reward = -100;
  GET_QUEST(&pc) = test_quest.vnum;
  GET_QUEST_COUNTER(&pc) = 1;
  set_happy_hour(50, 10);

  generic_complete_quest(&pc);
  TEST_ASSERT_EQUAL_INT(40, GET_EXP(&pc));
  TEST_ASSERT_NULL(strstr(shown, "experience"));

  shown[0] = '\0';
  GET_QUEST(&pc) = test_quest.vnum;
  GET_QUEST_COUNTER(&pc) = 1;
  set_happy_hour(0, 0);

  generic_complete_quest(&pc);
  TEST_ASSERT_EQUAL_INT(40, GET_EXP(&pc));
  TEST_ASSERT_NULL(strstr(shown, "experience"));
}

int main(void)
{
  UNITY_BEGIN();

  RUN_TEST(test_apply_happy_hour_exp_bonus_inactive);
  RUN_TEST(test_apply_happy_hour_exp_bonus_active_exact_and_bounds);
  RUN_TEST(test_calculate_exp_gain_pc_vs_npc);
  RUN_TEST(test_calculate_exp_gain_ineligible_and_zero_cap);
  RUN_TEST(test_gain_exp_applies_bonus_once_and_caps_pc);
  RUN_TEST(test_solo_gain_pc_happy_hour_applied_once);
  RUN_TEST(test_solo_gain_pc_capped_with_and_without_happy_hour);
  RUN_TEST(test_solo_gain_npc_happy_hour_applied_once_uncapped);
  RUN_TEST(test_perform_group_gain_pc_happy_hour_applied_once);
  RUN_TEST(test_perform_group_gain_pc_and_npc_capped);
  RUN_TEST(test_group_gain_awards_each_member_once);
  RUN_TEST(test_quest_reward_happy_hour_applied_once);
  RUN_TEST(test_quest_reward_capped_during_and_outside_happy_hour);
  RUN_TEST(test_immortal_receives_no_exp_or_award_message);
  RUN_TEST(test_zero_max_exp_gain_suppresses_exp_messages_and_one_point_uses_singular);
  RUN_TEST(test_negative_quest_exp_is_ignored_during_and_outside_happy_hour);

  return UNITY_END();
}
