/* Exercise inventory save failure recovery and retry across crash, rent, cryo,
 * and idle saves against an isolated plrobjs/ directory. */
#include "conf.h"
#include "sysdep.h"
#include "unity.h"
#include "structs.h"
#include "utils.h"
#include "comm.h"
#include "handler.h"
#include "db.h"
#include "interpreter.h"
#include "spells.h"
#include "act.h"
#include "class.h"
#include "config.h"
#include "modify.h"
#include "genolc.h"

#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
#include <direct.h>
#include <windows.h>
#define test_mkdir(path) _mkdir(path)
#define test_chdir(path) _chdir(path)
#define test_rmdir(path) _rmdir(path)
#define test_getcwd(buf, size) _getcwd(buf, size)
#else
#include <sys/stat.h>
#include <unistd.h>
#define test_mkdir(path) mkdir(path, 0700)
#define test_chdir(path) chdir(path)
#define test_rmdir(path) rmdir(path)
#define test_getcwd(buf, size) getcwd(buf, size)
#endif

static int fail_install = FALSE;
static int install_calls = 0;

static int test_install_file(const char *scratch, const char *dest)
{
  install_calls++;
  if (fail_install) {
    errno = EACCES;
    return FALSE;
  }
  return genolc_install_file(scratch, dest);
}

/* Reach static Crash_cryosave() and allow deterministic install-failure
 * injection while delegating normal installs to real genolc_install_file(). */
#define genolc_install_file test_install_file
#include "objsave.c"
#undef genolc_install_file

#define ALICE_SAVE_DIR  LIB_PLROBJS "A-E"
#define ALICE_SAVE_FILE ALICE_SAVE_DIR SLASH "alice." SUF_OBJS
#define ALICE_SAVE_TMP  ALICE_SAVE_FILE ".tmp"

/* Callbacks referenced by genolc.c's save_types[] table (retained under ASan). */
int save_mobiles(zone_rnum rznum) { (void)rznum; return FALSE; }
int save_objects(zone_rnum vznum) { (void)vznum; return FALSE; }
int save_shops(zone_rnum zone_num) { (void)zone_num; return FALSE; }
int save_rooms(zone_rnum rnum) { (void)rnum; return FALSE; }
int save_zone(zone_rnum zone_num) { (void)zone_num; return FALSE; }
int save_config(IDXTYPE nowhere) { (void)nowhere; return FALSE; }
int save_quests(zone_rnum zone_num) { (void)zone_num; return FALSE; }
int save_triggers(zone_rnum zrnum) { (void)zrnum; return FALSE; }

#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
/* MinGW's PE/COFF linker validates references in discarded sections before
 * --gc-sections drops them; provide stubs for unreached objsave.c/genolc.c
 * symbols so test_objsave links cleanly on native Windows. */
#include "archive.h"
#include "constants.h"
#include "dg_scripts.h"
#include "genmob.h"
#include "quest.h"
#include "shop.h"
#include "genshp.h"

struct command_info *complete_cmd_info = NULL;
int top_of_p_table = -1;
const char *dirs[] = { NULL };
struct index_data **trig_index = NULL;
struct char_data *mob_proto = NULL;
struct shop_data *shop_index = NULL;
struct aq_data *aquest_table = NULL;
struct zone_data *zone_table = NULL;
zone_rnum top_of_zone_table = 0;

bitvector_t asciiflag_conv(char *flag) { (void)flag; return 0; }
obj_rnum real_object(obj_vnum vnum) { (void)vnum; return NOTHING; }
void tag_argument(char *argument, char *tag) { (void)argument; (void)tag; }
char *fread_string(FILE *fl, const char *error) { (void)fl; (void)error; return NULL; }
int invalid_align(struct char_data *ch, struct obj_data *obj) { (void)ch; (void)obj; return 0; }
int find_command(const char *command) { (void)command; return -1; }
void smash_tilde(char *str) { (void)str; }
int write_mobile_espec(mob_vnum mvnum, struct char_data *mob, FILE *fd)
{ (void)mvnum; (void)mob; (void)fd; return FALSE; }
zone_rnum real_zone(zone_vnum vnum) { (void)vnum; return NOWHERE; }
qst_rnum real_quest(qst_vnum vnum) { (void)vnum; return NOTHING; }
void skip_spaces(char **string) { (void)string; }
int archive_mkdir(const char *path) { (void)path; return 0; }
int is_number(const char *str) { (void)str; return 0; }
shop_rnum real_shop(shop_vnum vnum) { (void)vnum; return NOWHERE; }
mob_rnum real_mobile(mob_vnum vnum) { (void)vnum; return NOBODY; }
void check_mobile_strings(struct char_data *mob) { (void)mob; }
trig_rnum real_trigger(trig_vnum vnum) { (void)vnum; return NOTHING; }
void buf_init(struct byte_buf *b) { (void)b; }
void buf_free(struct byte_buf *b) { (void)b; }
void archive_tar(struct byte_buf *out, const struct archive_member *members,
                 int count, time_t mtime)
{ (void)out; (void)members; (void)count; (void)mtime; }
void archive_gzip(struct byte_buf *out, const unsigned char *data, size_t len,
                  time_t mtime)
{ (void)out; (void)data; (void)len; (void)mtime; }
void archive_zip(struct byte_buf *out, const struct archive_member *members,
                 int count, time_t when)
{ (void)out; (void)members; (void)count; (void)when; }
#endif

static struct index_data test_obj_index[4];
static char alice_name[] = "Alice";

struct obj_data *create_obj(void)
{
  struct obj_data *obj;

  CREATE(obj, struct obj_data, 1);
  obj->item_number = NOTHING;
  return obj;
}

struct obj_data *read_object(obj_vnum nr, int type)
{
  struct obj_data *obj = create_obj();

  (void)type;
  obj->item_number = (nr == 100) ? 0 : 1;
  return obj;
}

static void free_test_obj(struct obj_data *obj)
{
  if (!obj)
    return;
  if (obj->name)
    free(obj->name);
  if (obj->short_description)
    free(obj->short_description);
  if (obj->description)
    free(obj->description);
  if (obj->action_description)
    free(obj->action_description);
  free(obj);
}

void obj_to_char(struct obj_data *object, struct char_data *ch)
{
  object->next_content = ch->carrying;
  ch->carrying = object;
  object->carried_by = ch;
  object->in_obj = NULL;
  object->worn_by = NULL;
  object->worn_on = -1;
}

void obj_from_char(struct obj_data *object)
{
  struct obj_data *temp;
  struct char_data *ch = object->carried_by;

  if (!ch)
    return;
  REMOVE_FROM_LIST(object, ch->carrying, next_content);
  object->carried_by = NULL;
  object->next_content = NULL;
}

void obj_to_obj(struct obj_data *obj, struct obj_data *obj_to)
{
  obj->next_content = obj_to->contains;
  obj_to->contains = obj;
  obj->in_obj = obj_to;
  obj->carried_by = NULL;
  obj->worn_by = NULL;
  obj->worn_on = -1;
}

void obj_from_obj(struct obj_data *obj)
{
  struct obj_data *temp;
  struct obj_data *obj_from = obj->in_obj;

  if (!obj_from)
    return;
  REMOVE_FROM_LIST(obj, obj_from->contains, next_content);
  obj->in_obj = NULL;
  obj->next_content = NULL;
}

void equip_char(struct char_data *ch, struct obj_data *obj, int pos)
{
  GET_EQ(ch, pos) = obj;
  obj->worn_by = ch;
  obj->worn_on = pos;
  obj->carried_by = NULL;
  obj->in_obj = NULL;
}

struct obj_data *unequip_char(struct char_data *ch, int pos)
{
  struct obj_data *obj = GET_EQ(ch, pos);

  GET_EQ(ch, pos) = NULL;
  if (obj) {
    obj->worn_by = NULL;
    obj->worn_on = -1;
  }
  return obj;
}

void extract_obj(struct obj_data *obj)
{
  if (!obj)
    return;
  if (obj->worn_by && obj->worn_on >= 0 && GET_EQ(obj->worn_by, obj->worn_on) == obj)
    unequip_char(obj->worn_by, obj->worn_on);
  else if (obj->carried_by)
    obj_from_char(obj);
  else if (obj->in_obj)
    obj_from_obj(obj);
  free_test_obj(obj);
}

static struct obj_data *make_obj(obj_rnum rnum, const char *name,
                                 const char *short_desc, int type,
                                 int rent, int norent)
{
  struct obj_data *obj = create_obj();

  obj->item_number = rnum;
  obj->name = strdup(name);
  obj->short_description = strdup(short_desc);
  GET_OBJ_TYPE(obj) = type;
  GET_OBJ_RENT(obj) = rent;
  GET_OBJ_WEIGHT(obj) = 2;
  if (norent)
    SET_BIT_AR(GET_OBJ_EXTRA(obj), ITEM_NORENT);
  return obj;
}

static void init_player(struct char_data *ch, struct player_special_data *ps,
                        int gold)
{
  memset(ch, 0, sizeof(*ch));
  memset(ps, 0, sizeof(*ps));
  ch->player_specials = ps;
  ch->player.name = alice_name;
  GET_GOLD(ch) = gold;
  GET_BANK_GOLD(ch) = 0;
}

static void free_player_objs(struct char_data *ch)
{
  int j;

  for (j = 0; j < NUM_WEARS; j++)
    if (GET_EQ(ch, j))
      Crash_extract_objs(GET_EQ(ch, j));
  Crash_extract_objs(ch->carrying);
}

static int file_exists(const char *path)
{
  FILE *fp = fopen(path, "rb");

  if (!fp)
    return FALSE;
  fclose(fp);
  return TRUE;
}

static void read_entire_file(const char *path, char *buffer, size_t capacity)
{
  FILE *fp = fopen(path, "rb");
  size_t length;
  int extra, err;

  TEST_ASSERT_NOT_NULL(fp);
  length = fread(buffer, 1, capacity - 1, fp);
  extra = fgetc(fp);
  err = ferror(fp);
  fclose(fp);
  TEST_ASSERT_EQUAL_INT(EOF, extra);
  TEST_ASSERT_EQUAL_INT(0, err);
  buffer[length] = '\0';
}

static void write_raw_file(const char *path, const char *contents)
{
  FILE *fp = fopen(path, "wb");

  TEST_ASSERT_NOT_NULL(fp);
  TEST_ASSERT_TRUE(fputs(contents, fp) >= 0);
  TEST_ASSERT_EQUAL_INT(0, fclose(fp));
}

static int char_carries(const struct char_data *ch, const struct obj_data *target)
{
  const struct obj_data *obj;

  for (obj = ch->carrying; obj; obj = obj->next_content)
    if (obj == target)
      return TRUE;
  return FALSE;
}

void setUp(void)
{
  logfile = stderr;
  fail_install = FALSE;
  install_calls = 0;

  memset(test_obj_index, 0, sizeof(test_obj_index));
  test_obj_index[0].vnum = 100;
  test_obj_index[1].vnum = 101;
  obj_index = test_obj_index;
  top_of_objt = 1;

  remove(ALICE_SAVE_FILE);
  remove(ALICE_SAVE_TMP);
}

void tearDown(void)
{
  remove(ALICE_SAVE_FILE);
  remove(ALICE_SAVE_TMP);
}

static void test_crashsave_failed_install_preserves_old_save_and_retries(void)
{
  struct char_data alice;
  struct player_special_data ps;
  struct obj_data *old_sword, *new_shield;
  char before[4096], after[4096];

  init_player(&alice, &ps, 100);
  old_sword = make_obj(0, "old sword", "an old sword", ITEM_WEAPON, 10, FALSE);
  obj_to_char(old_sword, &alice);
  SET_BIT_AR(PLR_FLAGS(&alice), PLR_CRASH);

  TEST_ASSERT_TRUE(Crash_crashsave(&alice));
  TEST_ASSERT_EQUAL_INT(1, install_calls);
  TEST_ASSERT_FALSE(PLR_FLAGGED(&alice, PLR_CRASH));
  TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
  read_entire_file(ALICE_SAVE_FILE, before, sizeof(before));
  TEST_ASSERT_NOT_NULL(strstr(before, "Name: old sword"));

  /* Replace inventory and simulate a failed install; the old save must stay. */
  extract_obj(old_sword);
  new_shield = make_obj(1, "new shield", "a new shield", ITEM_ARMOR, 15, FALSE);
  obj_to_char(new_shield, &alice);
  SET_BIT_AR(PLR_FLAGS(&alice), PLR_CRASH);

  fail_install = TRUE;
  TEST_ASSERT_FALSE(Crash_crashsave(&alice));
  TEST_ASSERT_EQUAL_INT(2, install_calls);
  TEST_ASSERT_TRUE(PLR_FLAGGED(&alice, PLR_CRASH));
  TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
  read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
  TEST_ASSERT_EQUAL_STRING(before, after);

  /* Once the install error clears, a retry saves the new inventory. */
  fail_install = FALSE;
  TEST_ASSERT_TRUE(Crash_crashsave(&alice));
  TEST_ASSERT_EQUAL_INT(3, install_calls);
  TEST_ASSERT_FALSE(PLR_FLAGGED(&alice, PLR_CRASH));
  TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
  read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
  TEST_ASSERT_NOT_NULL(strstr(after, "Name: new shield"));
  TEST_ASSERT_NULL(strstr(after, "Name: old sword"));

  free_player_objs(&alice);
}

static void test_crashsave_real_install_failure_preserves_old_save_and_retries(void)
{
  struct char_data alice;
  struct player_special_data ps;
  struct obj_data *old_sword, *new_shield;
  char before[4096], after[4096];

  init_player(&alice, &ps, 100);
  old_sword = make_obj(0, "old sword", "an old sword", ITEM_WEAPON, 10, FALSE);
  obj_to_char(old_sword, &alice);
  SET_BIT_AR(PLR_FLAGS(&alice), PLR_CRASH);

  TEST_ASSERT_TRUE(Crash_crashsave(&alice));
  read_entire_file(ALICE_SAVE_FILE, before, sizeof(before));

  extract_obj(old_sword);
  new_shield = make_obj(1, "new shield", "a new shield", ITEM_ARMOR, 15, FALSE);
  obj_to_char(new_shield, &alice);
  SET_BIT_AR(PLR_FLAGS(&alice), PLR_CRASH);

#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
  {
    /* Hold ALICE_SAVE_TMP open without FILE_SHARE_DELETE (as an antivirus
     * scanner does) so writing to the scratch file succeeds while moving it
     * fails.  A naive remove(dest)+rename() fallback would erase the live
     * save; MoveFileExA(..., MOVEFILE_REPLACE_EXISTING) leaves it intact. */
    FILE *fp = fopen(ALICE_SAVE_TMP, "wb");
    HANDLE h;

    TEST_ASSERT_NOT_NULL(fp);
    TEST_ASSERT_EQUAL_INT(0, fclose(fp));
    h = CreateFileA(ALICE_SAVE_TMP, GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    TEST_ASSERT_TRUE(h != INVALID_HANDLE_VALUE);
    TEST_ASSERT_FALSE(Crash_crashsave(&alice));
    CloseHandle(h);
    remove(ALICE_SAVE_TMP);

    TEST_ASSERT_TRUE(PLR_FLAGGED(&alice, PLR_CRASH));
    read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
    TEST_ASSERT_EQUAL_STRING(before, after);
  }
#else
  {
    /* Keep the save directory writable and unlink the open scratch path before
     * objsave_commit_file(): finishing the stream succeeds, rename() fails
     * with ENOENT, and the old delete-and-retry fallback would still delete
     * ALICE_SAVE_FILE while genolc_install_file() leaves it intact.  This also
     * runs identically as root. */
    char tmp[MAX_INPUT_LENGTH + 8];
    FILE *fp = objsave_open_tmp(ALICE_SAVE_FILE, tmp, sizeof(tmp));

    TEST_ASSERT_NOT_NULL(fp);
    TEST_ASSERT_TRUE(objsave_write_rentcode(fp, RENT_CRASH, 0, &alice));
    TEST_ASSERT_TRUE(Crash_save(alice.carrying, fp, 0));
    Crash_restore_weight(alice.carrying);
    TEST_ASSERT_EQUAL_INT(0, unlink(tmp));

    TEST_ASSERT_FALSE(objsave_commit_file(fp, tmp, ALICE_SAVE_FILE));
    TEST_ASSERT_TRUE(PLR_FLAGGED(&alice, PLR_CRASH));
    TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
    read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
    TEST_ASSERT_EQUAL_STRING(before, after);
  }
#endif

  TEST_ASSERT_TRUE(Crash_crashsave(&alice));
  TEST_ASSERT_FALSE(PLR_FLAGGED(&alice, PLR_CRASH));
  TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
  read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
  TEST_ASSERT_NOT_NULL(strstr(after, "Name: new shield"));
  TEST_ASSERT_NULL(strstr(after, "Name: old sword"));

  free_player_objs(&alice);
}

static void test_rentsave_failed_install_preserves_old_save_norents_and_retries(void)
{
  struct char_data alice;
  struct player_special_data ps;
  struct obj_data *ring, *key, *worn_norent;
  char after[4096];
  const char *previous = "1 100 0 50 0 0\r\n#100\nName: previous sword\n\n$~\n";

  init_player(&alice, &ps, 250);
  ring = make_obj(0, "emerald ring", "an emerald ring", ITEM_WORN, 20, FALSE);
  key = make_obj(1, "brass key", "a brass key", ITEM_KEY, 0, FALSE);
  worn_norent = make_obj(1, "guild badge", "a guild badge", ITEM_WORN, 0, TRUE);
  obj_to_char(ring, &alice);
  obj_to_char(key, &alice);
  equip_char(&alice, worn_norent, WEAR_BODY);

  write_raw_file(ALICE_SAVE_FILE, previous);

  fail_install = TRUE;
  TEST_ASSERT_FALSE(Crash_rentsave(&alice, 20));
  TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
  read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
  TEST_ASSERT_EQUAL_STRING(previous, after);
  TEST_ASSERT_TRUE(char_carries(&alice, ring));
  TEST_ASSERT_TRUE(char_carries(&alice, key));
  TEST_ASSERT_EQUAL_PTR(worn_norent, GET_EQ(&alice, WEAR_BODY));

  fail_install = FALSE;
  TEST_ASSERT_TRUE(Crash_rentsave(&alice, 20));
  TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
  TEST_ASSERT_NULL(alice.carrying);
  TEST_ASSERT_NULL(GET_EQ(&alice, WEAR_BODY));
  read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
  TEST_ASSERT_NOT_NULL(strstr(after, "Name: emerald ring"));
  TEST_ASSERT_NULL(strstr(after, "Name: brass key"));
  TEST_ASSERT_NULL(strstr(after, "Name: guild badge"));
}

static void test_cryosave_failed_install_preserves_old_save_gold_and_retries(void)
{
  struct char_data alice;
  struct player_special_data ps;
  struct obj_data *wand, *charm;
  char after[4096];
  const char *previous = "1 100 0 50 0 0\r\n#100\nName: previous wand\n\n$~\n";

  init_player(&alice, &ps, 500);
  wand = make_obj(0, "sapphire wand", "a sapphire wand", ITEM_WAND, 30, FALSE);
  charm = make_obj(1, "cursed charm", "a cursed charm", ITEM_OTHER, 0, TRUE);
  obj_to_char(wand, &alice);
  obj_to_char(charm, &alice);

  write_raw_file(ALICE_SAVE_FILE, previous);

  fail_install = TRUE;
  TEST_ASSERT_FALSE(Crash_cryosave(&alice, 200));
  TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
  TEST_ASSERT_EQUAL_INT(500, GET_GOLD(&alice));
  TEST_ASSERT_FALSE(PLR_FLAGGED(&alice, PLR_CRYO));
  TEST_ASSERT_TRUE(char_carries(&alice, wand));
  TEST_ASSERT_TRUE(char_carries(&alice, charm));
  read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
  TEST_ASSERT_EQUAL_STRING(previous, after);

  fail_install = FALSE;
  TEST_ASSERT_TRUE(Crash_cryosave(&alice, 200));
  TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
  TEST_ASSERT_EQUAL_INT(300, GET_GOLD(&alice));
  TEST_ASSERT_TRUE(PLR_FLAGGED(&alice, PLR_CRYO));
  TEST_ASSERT_NULL(alice.carrying);
  read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
  TEST_ASSERT_NOT_NULL(strstr(after, "Name: sapphire wand"));
  TEST_ASSERT_NULL(strstr(after, "Name: cursed charm"));
}

static void test_idlesave_failed_install_preserves_old_save_and_retries(void)
{
  struct char_data alice;
  struct player_special_data ps;
  struct obj_data *cloak, *key;
  char after[4096];
  const char *previous = "1 100 0 50 0 0\r\n#100\nName: previous cloak\n\n$~\n";

  init_player(&alice, &ps, 1000);
  cloak = make_obj(0, "travel cloak", "a travel cloak", ITEM_ARMOR, 25, FALSE);
  key = make_obj(1, "inn key", "an inn key", ITEM_KEY, 0, FALSE);
  obj_to_char(cloak, &alice);
  obj_to_char(key, &alice);

  write_raw_file(ALICE_SAVE_FILE, previous);

  fail_install = TRUE;
  TEST_ASSERT_FALSE(Crash_idlesave(&alice));
  TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
  TEST_ASSERT_TRUE(char_carries(&alice, cloak));
  TEST_ASSERT_TRUE(char_carries(&alice, key));
  read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
  TEST_ASSERT_EQUAL_STRING(previous, after);

  fail_install = FALSE;
  TEST_ASSERT_TRUE(Crash_idlesave(&alice));
  TEST_ASSERT_FALSE(file_exists(ALICE_SAVE_TMP));
  TEST_ASSERT_NULL(alice.carrying);
  read_entire_file(ALICE_SAVE_FILE, after, sizeof(after));
  TEST_ASSERT_NOT_NULL(strstr(after, "Name: travel cloak"));
  TEST_ASSERT_NULL(strstr(after, "Name: inn key"));
}

int main(void)
{
  char cwd[4096], scratch[4096];
  int status;

  if (!test_getcwd(cwd, sizeof(cwd)))
    return 1;
#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
  {
    char root[MAX_PATH];
    if (!GetTempPathA(sizeof(root), root) ||
        !GetTempFileNameA(root, "obj", 0, scratch))
      return 1;
    if (!DeleteFileA(scratch) || test_mkdir(scratch))
      return 1;
  }
#else
  strcpy(scratch, "/tmp/tbamud-objsave-XXXXXX");
  if (!mkdtemp(scratch))
    return 1;
#endif
  if (test_chdir(scratch) || test_mkdir("plrobjs") || test_mkdir(ALICE_SAVE_DIR))
    return 1;

  UNITY_BEGIN();
  RUN_TEST(test_crashsave_failed_install_preserves_old_save_and_retries);
  RUN_TEST(test_crashsave_real_install_failure_preserves_old_save_and_retries);
  RUN_TEST(test_rentsave_failed_install_preserves_old_save_norents_and_retries);
  RUN_TEST(test_cryosave_failed_install_preserves_old_save_gold_and_retries);
  RUN_TEST(test_idlesave_failed_install_preserves_old_save_and_retries);
  status = UNITY_END();

  if (test_rmdir(ALICE_SAVE_DIR) || test_rmdir("plrobjs") ||
      test_chdir(cwd) || test_rmdir(scratch))
    return 1;
  return status;
}
