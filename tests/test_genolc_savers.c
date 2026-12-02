/* Exercise the real savers, save list and file installation in an isolated
 * directory. Only world lookup, logging and trigger/tab output are stubbed;
 * these fixtures contain neither triggers nor tabs. */
#include "unity.h"
#include "conf.h"
#include "sysdep.h"
#include "structs.h"
#include "utils.h"
#include "db.h"
#include "genolc.h"
#include "genmob.h"
#include "genobj.h"
#include "genwld.h"
#include "dg_olc.h"
#include "../src/genolc.c"
#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
#include <direct.h>
#include <windows.h>
#define test_mkdir(path) _mkdir(path)
#define test_chdir(path) _chdir(path)
#define test_rmdir(path) _rmdir(path)
#define test_getcwd(buf, size) _getcwd(buf, size)
#else
#include <sys/stat.h>
#define test_mkdir(path) mkdir(path, 0700)
#define test_chdir(path) chdir(path)
#define test_rmdir(path) rmdir(path)
#define test_getcwd(buf, size) getcwd(buf, size)
#endif

static struct zone_data zone;
struct zone_data *zone_table = &zone;
zone_rnum top_of_zone_table = 0;
static struct room_data rooms[3];
struct room_data *world = rooms;
static struct obj_data objects[2];
struct obj_data *obj_proto = objects;
obj_rnum top_of_objt = 1;
static struct char_data mobiles[2];
struct char_data *mob_proto = mobiles;
static struct index_data object_index[2], mobile_index[2];
struct index_data *obj_index = object_index, *mob_index = mobile_index;
struct index_data **trig_index = NULL;
struct config_data config_info;

room_rnum real_room(room_vnum vnum)
{
    if (vnum >= 3000 && vnum <= 3001) return vnum - 3000;
    if (vnum == 4000) return 2;
    return NOWHERE;
}
obj_rnum real_object(obj_vnum vnum) { return vnum >= 3000 && vnum <= 3001 ? vnum - 3000 : NOTHING; }
mob_rnum real_mobile(mob_vnum vnum) { return vnum >= 3000 && vnum <= 3001 ? vnum - 3000 : NOBODY; }
trig_rnum real_trigger(trig_vnum vnum) { (void)vnum; return NOTHING; }
zone_rnum real_zone(zone_vnum vnum) { return vnum == 30 ? 0 : NOWHERE; }
void basic_mud_log(const char *format, ...) { (void)format; }
void mudlog(int type, int level, int file, const char *format, ...)
{ (void)type; (void)level; (void)file; (void)format; }
void script_save_to_disk(FILE *fp, void *item, int type)
{ (void)fp; (void)item; (void)type; }
char *convert_from_tabs(char *text) { return text; }
void parse_tab(char *str) { (void)str; }

static char large[MAX_STRING_LENGTH / 2 + 1];
static char original[4096], result[4096];
static const char *paths[] = { "world/wld/30.wld", "world/obj/30.obj", "world/mob/30.mob" };
static const char *scratch[] = { "world/wld/30.new", "world/obj/30.new", "world/mob/30.new" };
static int (*savers[])(zone_rnum) = { save_rooms, save_objects, save_mobiles };
static const int types[] = { SL_WLD, SL_OBJ, SL_MOB };

void setUp(void)
{
    int i;
    memset(&zone, 0, sizeof(zone));
    zone.number = 30;
    zone.bot = 3000;
    zone.top = 3001;
    memset(rooms, 0, sizeof(rooms));
    memset(objects, 0, sizeof(objects));
    memset(mobiles, 0, sizeof(mobiles));
    memset(&config_info, 0, sizeof(config_info));
    memset(large, 'x', sizeof(large) - 1);
    large[sizeof(large) - 1] = '\0';
    for (i = 0; i < 2; ++i) {
        rooms[i].number = 3000 + i;
        rooms[i].name = "original";
        rooms[i].description = "description\n";
        objects[i].item_number = i;
        object_index[i].vnum = 3000 + i;
        objects[i].name = "original";
        objects[i].short_description = "an object";
        objects[i].description = "An object is here.";
        mobiles[i].nr = i;
        mobile_index[i].vnum = 3000 + i;
        GET_ALIAS(&mobiles[i]) = "original";
        GET_SDESC(&mobiles[i]) = "a mobile";
        GET_LDESC(&mobiles[i]) = "A mobile is here.\n";
        GET_DDESC(&mobiles[i]) = "description\n";
    }
}

void tearDown(void)
{
    int i;
    free_save_list();
    save_list = NULL;
    for (i = 0; i < 3; ++i) {
        remove(paths[i]);
        remove(scratch[i]);
    }
    remove("world/export/30.wld");
    remove("world/export/30.zon");
    remove("world/export/30.info");
}

static void read_file(const char *path, char *buffer, size_t capacity)
{
    FILE *fp = fopen(path, "rb");
    size_t length;
    TEST_ASSERT_NOT_NULL(fp);
    length = fread(buffer, 1, capacity - 1, fp);
    /* Catch unexpected growth instead of silently comparing a prefix. */
    int extra = fgetc(fp);
    int error = ferror(fp);
    fclose(fp);
    TEST_ASSERT_EQUAL_INT(EOF, extra);
    TEST_ASSERT_EQUAL_INT(0, error);
    buffer[length] = '\0';
}

static void exercise_save(int kind, int debug)
{
    FILE *fp;
    CONFIG_DEBUG_MODE = debug;
    TEST_ASSERT_TRUE(savers[kind](0));
    read_file(paths[kind], original, sizeof(original));
    TEST_ASSERT_NOT_NULL(strstr(original, "#3000"));
    TEST_ASSERT_NOT_NULL(strstr(original, "#3001"));

    /* A valid edited record precedes the oversized record, so failure must
     * discard a partially written zone and retain the builder's pending edit.
     * Every individual string remains below the loader's per-string limit. */
    rooms[0].name = objects[0].name = GET_ALIAS(&mobiles[0]) = "edited";
    rooms[1].name = rooms[1].description = large;
    objects[1].name = objects[1].description = large;
    GET_ALIAS(&mobiles[1]) = GET_DDESC(&mobiles[1]) = large;
    TEST_ASSERT_TRUE(add_to_save_list(30, types[kind]));
    TEST_ASSERT_FALSE(savers[kind](0));
    read_file(paths[kind], result, sizeof(result));
    TEST_ASSERT_EQUAL_STRING(original, result);
    TEST_ASSERT_TRUE(in_save_list(30, types[kind]));
    fp = fopen(scratch[kind], "rb");
    if (fp) fclose(fp);
    TEST_ASSERT_EQUAL_INT(debug, fp != NULL);
    if (debug) {
        read_file(scratch[kind], result, sizeof(result));
        TEST_ASSERT_NOT_NULL(strstr(result, "edited"));
        TEST_ASSERT_NULL(strstr(result, "#3001"));
    }

    /* Repair and retry: the edit must finally reach disk, both records must
     * survive, and only this successful save may clear the pending entry. */
    rooms[1].name = objects[1].name = GET_ALIAS(&mobiles[1]) = "repaired";
    rooms[1].description = objects[1].description = GET_DDESC(&mobiles[1]) = "description\n";
    TEST_ASSERT_TRUE(savers[kind](0));
    TEST_ASSERT_FALSE(in_save_list(30, types[kind]));
    read_file(paths[kind], result, sizeof(result));
    TEST_ASSERT_NOT_NULL(strstr(result, "#3000"));
    TEST_ASSERT_NOT_NULL(strstr(result, "#3001"));
    TEST_ASSERT_NOT_NULL(strstr(result, "edited"));
    TEST_ASSERT_NOT_NULL(strstr(result, "repaired"));
    TEST_ASSERT_NOT_NULL(strstr(result, kind == 2 ? "$" : "$~"));
    fp = fopen(scratch[kind], "rb");
    if (fp) fclose(fp);
    TEST_ASSERT_NULL(fp);
}

static void test_rooms_oversize(void) { exercise_save(0, 0); }
static void test_objects_oversize(void) { exercise_save(1, 0); }
static void test_mobiles_oversize(void) { exercise_save(2, 0); }
static void test_rooms_debug_scratch(void) { exercise_save(0, 1); }
static void test_objects_debug_scratch(void) { exercise_save(1, 1); }
static void test_mobiles_debug_scratch(void) { exercise_save(2, 1); }

static void test_save_rooms_preserves_diagonal_exits_when_diagonals_disabled(void)
{
    struct room_direction_data ne_exit, sw_exit;

    memset(&ne_exit, 0, sizeof(ne_exit));
    ne_exit.general_description = "A diagonal path.\r\n";
    ne_exit.keyword = "gate";
    ne_exit.exit_info = EX_ISDOOR;
    ne_exit.key = 3005;
    ne_exit.to_room = 1;
    rooms[0].dir_option[NORTHEAST] = &ne_exit;

    memset(&sw_exit, 0, sizeof(sw_exit));
    sw_exit.general_description = "A hidden passage.\r\n";
    sw_exit.keyword = "arch";
    sw_exit.exit_info = 0;
    sw_exit.key = NOTHING;
    sw_exit.to_room = 1;
    rooms[0].dir_option[SOUTHWEST] = &sw_exit;

    /* Save once with diagonals enabled, then again with diagonals disabled. */
    CONFIG_DIAGONAL_DIRS = YES;
    TEST_ASSERT_TRUE(save_rooms(0));
    read_file(paths[0], original, sizeof(original));

    CONFIG_DIAGONAL_DIRS = NO;
    TEST_ASSERT_TRUE(save_rooms(0));
    read_file(paths[0], result, sizeof(result));
    TEST_ASSERT_EQUAL_STRING(original, result);

    /* Normalize text-mode CRLF on Windows before matching multi-line blocks. */
    strip_cr(result);
    TEST_ASSERT_NOT_NULL(strstr(result, "D7\nA diagonal path.\n~\ngate~\n1 3005 3001\n"));
    TEST_ASSERT_NOT_NULL(strstr(result, "D9\nA hidden passage.\n~\narch~\n0 -1 3001\n"));

    rooms[0].dir_option[NORTHEAST] = NULL;
    rooms[0].dir_option[SOUTHWEST] = NULL;
}

static void test_export_zone_preserves_diagonal_door_and_reset_when_diagonals_disabled(void)
{
    struct room_direction_data ne_exit, sw_exit;
    struct reset_com cmds[2];
    struct export_fmt fmt;

    zone.name = "Test Zone";
    zone.builders = "Tester";
    zone.lifespan = 30;
    zone.reset_mode = 2;
    memset(cmds, 0, sizeof(cmds));
    cmds[0].command = 'D';
    cmds[0].arg1 = 0;
    cmds[0].arg2 = NORTHEAST;
    cmds[0].arg3 = 2;
    cmds[1].command = 'S';
    zone.cmd = cmds;

    rooms[2].number = 4000;
    rooms[2].zone = 1;
    rooms[2].name = "Foreign";
    rooms[2].description = "Elsewhere.\n";

    memset(&ne_exit, 0, sizeof(ne_exit));
    ne_exit.general_description = "A diagonal path.\r\n";
    ne_exit.keyword = "gate";
    ne_exit.exit_info = EX_ISDOOR;
    ne_exit.key = 3001;
    ne_exit.to_room = 1;
    rooms[0].dir_option[NORTHEAST] = &ne_exit;

    memset(&sw_exit, 0, sizeof(sw_exit));
    sw_exit.general_description = "A foreign tunnel.\r\n";
    sw_exit.keyword = "portal";
    sw_exit.exit_info = EX_ISDOOR;
    sw_exit.key = 4005;
    sw_exit.to_room = 2;
    rooms[0].dir_option[SOUTHWEST] = &sw_exit;

    fmt.bot = zone.bot;
    fmt.top = zone.top;
    fmt.target = 30;
    fmt.stem = "30";
    fmt.as_zip = 0;

    CONFIG_DIAGONAL_DIRS = NO;
    zz_reset();
    TEST_ASSERT_TRUE(export_save_zone(0, &fmt));
    TEST_ASSERT_TRUE(export_save_rooms(0, &fmt));
    TEST_ASSERT_TRUE(export_info_file(0, &fmt));

    read_file("world/export/30.zon", result, sizeof(result));
    strip_cr(result);
    TEST_ASSERT_NOT_NULL(strstr(result, "D 0 3000 7 2"));

    read_file("world/export/30.wld", result, sizeof(result));
    strip_cr(result);
    TEST_ASSERT_NOT_NULL(strstr(result, "D7\nA diagonal path.\n~\ngate~\n1 3001 3001\n"));
    TEST_ASSERT_NOT_NULL(strstr(result, "D9\nA foreign tunnel.\n~\nportal~\n1 ZZ05 ZZ00\n"));

    read_file("world/export/30.info", result, sizeof(result));
    strip_cr(result);
    TEST_ASSERT_NOT_NULL(strstr(result, "Room 3000 : Exit to the southwest"));
    TEST_ASSERT_NOT_NULL(strstr(result, "Room 3000 : southwest door, key was object 4005"));

    rooms[0].dir_option[NORTHEAST] = NULL;
    rooms[0].dir_option[SOUTHWEST] = NULL;
    zone.cmd = NULL;
}

static void test_failed_install_preserves_existing_dest(void)
{
    FILE *fp;

    fp = fopen("world/wld/30.wld", "wb");
    TEST_ASSERT_NOT_NULL(fp);
    fputs("preserved destination\n", fp);
    fclose(fp);

#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
    {
        HANDLE h;
        fp = fopen("world/wld/30.new", "wb");
        TEST_ASSERT_NOT_NULL(fp);
        fputs("locked scratch\n", fp);
        fclose(fp);

        h = CreateFileA("world/wld/30.new", GENERIC_READ,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        TEST_ASSERT_TRUE(h != INVALID_HANDLE_VALUE);
        TEST_ASSERT_FALSE(genolc_install_file("world/wld/30.new", "world/wld/30.wld"));
        CloseHandle(h);
        remove("world/wld/30.new");
    }
#else
    if (geteuid() != 0) {
        TEST_ASSERT_EQUAL_INT(0, test_mkdir("world/ro_src"));
        fp = fopen("world/ro_src/30.new", "wb");
        TEST_ASSERT_NOT_NULL(fp);
        fputs("locked scratch\n", fp);
        fclose(fp);
        TEST_ASSERT_EQUAL_INT(0, chmod("world/ro_src", 0500));
        TEST_ASSERT_FALSE(genolc_install_file("world/ro_src/30.new", "world/wld/30.wld"));
        TEST_ASSERT_EQUAL_INT(0, chmod("world/ro_src", 0700));
        TEST_ASSERT_EQUAL_INT(0, remove("world/ro_src/30.new"));
        TEST_ASSERT_EQUAL_INT(0, test_rmdir("world/ro_src"));
    }
#endif

    read_file("world/wld/30.wld", result, sizeof(result));
    TEST_ASSERT_EQUAL_STRING("preserved destination\n", result);
}

/* The savers pass sprintascii() int flag fields.  One with flag 31 set is
 * negative and sign-extends into bitvector_t; only its 32 letters count. */
static void test_sprintascii_writes_the_last_flag(void)
{
    char out[33];
    int field[1] = { 0 };

    sprintascii(out, 0x80000001UL);
    TEST_ASSERT_EQUAL_STRING("aF", out);
    SET_BIT_AR(field, 31);
    sprintascii(out, field[0]);
    TEST_ASSERT_EQUAL_STRING("F", out);
#if ULONG_MAX > 0xffffffffUL
    /* With a signed (1 << 31), sign-extension into a 64-bit bitvector_t
     * causes bit 32 to match bit 31 and spuriously emit 'F'. */
    sprintascii(out, (bitvector_t)1 << 32);
    TEST_ASSERT_EQUAL_STRING("0", out);
#endif
    sprintascii(out, 0);
    TEST_ASSERT_EQUAL_STRING("0", out);
}

int main(void)
{
    char cwd[4096], temp[4096];
    int status;
    if (!test_getcwd(cwd, sizeof(cwd))) return 1;
#if defined(CIRCLE_WINDOWS) || defined(_WIN32)
    {
        char root[MAX_PATH];
        if (!GetTempPathA(sizeof(root), root) ||
            !GetTempFileNameA(root, "olc", 0, temp)) return 1;
        if (!DeleteFileA(temp) || test_mkdir(temp)) return 1;
    }
#else
    strcpy(temp, "/tmp/tbamud-savers-XXXXXX");
    if (!mkdtemp(temp)) return 1;
#endif
    if (test_chdir(temp) || test_mkdir("world") ||
        test_mkdir("world/wld") || test_mkdir("world/obj") ||
        test_mkdir("world/mob") || test_mkdir("world/export")) return 1;
    UNITY_BEGIN();
    RUN_TEST(test_rooms_oversize);
    RUN_TEST(test_objects_oversize);
    RUN_TEST(test_mobiles_oversize);
    RUN_TEST(test_rooms_debug_scratch);
    RUN_TEST(test_objects_debug_scratch);
    RUN_TEST(test_mobiles_debug_scratch);
    RUN_TEST(test_save_rooms_preserves_diagonal_exits_when_diagonals_disabled);
    RUN_TEST(test_export_zone_preserves_diagonal_door_and_reset_when_diagonals_disabled);
    RUN_TEST(test_failed_install_preserves_existing_dest);
    RUN_TEST(test_sprintascii_writes_the_last_flag);
    status = UNITY_END();
    test_rmdir("world/wld");
    test_rmdir("world/obj");
    test_rmdir("world/mob");
    test_rmdir("world/export");
    test_rmdir("world");
    if (test_chdir(cwd) || test_rmdir(temp)) return 1;
    return status;
}
