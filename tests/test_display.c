/* Regression tests for do_display() in act.other.c. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "unity.h"

#include "conf.h"
#include "sysdep.h"
#include "structs.h"
#include "utils.h"
#include "comm.h"
#include "interpreter.h"
#include "db.h"
#include "act.h"

/* interpreter.c is not linked (avoiding cmd_info[] pulling unrelated do_*
 * handlers in). */
void skip_spaces(char **string)
{
  for (; **string && **string != '\t' && isspace((unsigned char)**string); (*string)++)
    ;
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

static const char *const USAGE_MSG =
    "Usage: prompt { { H | M | V } | all | auto | none }\r\n";
static char ok_msg[] = "Okay.\r\n";

static struct char_data player;
static struct player_special_data player_specials;

void setUp(void)
{
  memset(&player, 0, sizeof(player));
  memset(&player_specials, 0, sizeof(player_specials));
  player.player_specials = &player_specials;
  CONFIG_OK = ok_msg;
  shown[0] = '\0';
}

void tearDown(void)
{
}

static void run_display(struct char_data *ch, const char *arg)
{
  char buf[MAX_INPUT_LENGTH];

  shown[0] = '\0';
  snprintf(buf, sizeof(buf), "%s", arg);
  do_display(ch, buf, 0, 0);
}

static void assert_prompt_flags(struct char_data *ch, bool hp, bool mana, bool move)
{
  TEST_ASSERT_EQUAL(hp, PRF_FLAGGED(ch, PRF_DISPHP) != 0);
  TEST_ASSERT_EQUAL(mana, PRF_FLAGGED(ch, PRF_DISPMANA) != 0);
  TEST_ASSERT_EQUAL(move, PRF_FLAGGED(ch, PRF_DISPMOVE) != 0);
}

static void test_typo_preserves_existing_prompt_flags(void)
{
  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPHP);
  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPMOVE);
  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPAUTO);

  run_display(&player, "foo");
  TEST_ASSERT_EQUAL_STRING(USAGE_MSG, shown);
  assert_prompt_flags(&player, TRUE, FALSE, TRUE);
  TEST_ASSERT_TRUE(PRF_FLAGGED(&player, PRF_DISPAUTO));

  run_display(&player, "aut");
  TEST_ASSERT_EQUAL_STRING(USAGE_MSG, shown);
  assert_prompt_flags(&player, TRUE, FALSE, TRUE);
  TEST_ASSERT_TRUE(PRF_FLAGGED(&player, PRF_DISPAUTO));
}

static void test_partial_valid_prefix_with_typo_preserves_flags(void)
{
  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPMANA);

  /* 'h' is valid but 'x' is not: HP must not be set and Mana must stay set. */
  run_display(&player, "hx");
  TEST_ASSERT_EQUAL_STRING(USAGE_MSG, shown);
  assert_prompt_flags(&player, FALSE, TRUE, FALSE);

  run_display(&player, "hmvx");
  TEST_ASSERT_EQUAL_STRING(USAGE_MSG, shown);
  assert_prompt_flags(&player, FALSE, TRUE, FALSE);
}

static void test_spaces_in_or_after_argument_preserve_flags(void)
{
  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPHP);
  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPMANA);

  run_display(&player, "h m");
  TEST_ASSERT_EQUAL_STRING(USAGE_MSG, shown);
  assert_prompt_flags(&player, TRUE, TRUE, FALSE);

  run_display(&player, "hmv ");
  TEST_ASSERT_EQUAL_STRING(USAGE_MSG, shown);
  assert_prompt_flags(&player, TRUE, TRUE, FALSE);

  run_display(&player, "all ");
  TEST_ASSERT_EQUAL_STRING(USAGE_MSG, shown);
  assert_prompt_flags(&player, TRUE, TRUE, FALSE);
}

static void test_empty_and_whitespace_only_preserve_flags(void)
{
  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPMOVE);

  run_display(&player, "");
  TEST_ASSERT_EQUAL_STRING(USAGE_MSG, shown);
  assert_prompt_flags(&player, FALSE, FALSE, TRUE);

  run_display(&player, "   ");
  TEST_ASSERT_EQUAL_STRING(USAGE_MSG, shown);
  assert_prompt_flags(&player, FALSE, FALSE, TRUE);
}

static void test_valid_flag_combinations_replace_prompt_settings(void)
{
  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPHP);
  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPMANA);
  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPMOVE);

  run_display(&player, "h");
  TEST_ASSERT_EQUAL_STRING(ok_msg, shown);
  assert_prompt_flags(&player, TRUE, FALSE, FALSE);

  run_display(&player, "  Mv");
  TEST_ASSERT_EQUAL_STRING(ok_msg, shown);
  assert_prompt_flags(&player, FALSE, TRUE, TRUE);

  run_display(&player, "HhhV");
  TEST_ASSERT_EQUAL_STRING(ok_msg, shown);
  assert_prompt_flags(&player, TRUE, FALSE, TRUE);

  run_display(&player, "vmh");
  TEST_ASSERT_EQUAL_STRING(ok_msg, shown);
  assert_prompt_flags(&player, TRUE, TRUE, TRUE);
}

static void test_keywords_on_all_off_none_and_auto(void)
{
  run_display(&player, "all");
  TEST_ASSERT_EQUAL_STRING(ok_msg, shown);
  assert_prompt_flags(&player, TRUE, TRUE, TRUE);

  run_display(&player, "none");
  TEST_ASSERT_EQUAL_STRING(ok_msg, shown);
  assert_prompt_flags(&player, FALSE, FALSE, FALSE);

  run_display(&player, "ON");
  TEST_ASSERT_EQUAL_STRING(ok_msg, shown);
  assert_prompt_flags(&player, TRUE, TRUE, TRUE);

  run_display(&player, "OFF");
  TEST_ASSERT_EQUAL_STRING(ok_msg, shown);
  assert_prompt_flags(&player, FALSE, FALSE, FALSE);

  SET_BIT_AR(PRF_FLAGS(&player), PRF_DISPHP);
  run_display(&player, "auto");
  TEST_ASSERT_EQUAL_STRING("Auto prompt enabled.\r\n", shown);
  TEST_ASSERT_TRUE(PRF_FLAGGED(&player, PRF_DISPAUTO));
  assert_prompt_flags(&player, TRUE, FALSE, FALSE);

  run_display(&player, "AUTO");
  TEST_ASSERT_EQUAL_STRING("Auto prompt disabled.\r\n", shown);
  TEST_ASSERT_FALSE(PRF_FLAGGED(&player, PRF_DISPAUTO));
  assert_prompt_flags(&player, TRUE, FALSE, FALSE);
}

static void test_npc_rejected(void)
{
  struct char_data mob;

  memset(&mob, 0, sizeof(mob));
  mob.player_specials = &dummy_mob;
  SET_BIT_AR(MOB_FLAGS(&mob), MOB_ISNPC);

  run_display(&mob, "hmv");
  TEST_ASSERT_EQUAL_STRING("Monsters don't need displays.  Go away.\r\n", shown);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_typo_preserves_existing_prompt_flags);
  RUN_TEST(test_partial_valid_prefix_with_typo_preserves_flags);
  RUN_TEST(test_spaces_in_or_after_argument_preserve_flags);
  RUN_TEST(test_empty_and_whitespace_only_preserve_flags);
  RUN_TEST(test_valid_flag_combinations_replace_prompt_settings);
  RUN_TEST(test_keywords_on_all_off_none_and_auto);
  RUN_TEST(test_npc_rejected);
  return UNITY_END();
}
