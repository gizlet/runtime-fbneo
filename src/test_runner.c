#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif

#include "bios.h"
#include "cli.h"
#include "input_cfg.h"

#undef NDEBUG
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    const char *key;
    const char *val;
} MockEnvItem;

typedef struct {
    const MockEnvItem *items;
    size_t count;
} MockEnv;

static const char *mock_lookup(const char *key, void *ctx) {
    const MockEnv *env = (const MockEnv *)ctx;
    for (size_t i = 0; i < env->count; i++) {
        if (strcmp(env->items[i].key, key) == 0) return env->items[i].val;
    }
    return NULL;
}

static char *read_entire_file(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f != NULL);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    assert(sz >= 0);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)sz + 1);
    assert(buf != NULL);
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

static void assert_line(const char *path, const char *expected) {
    char *content = read_entire_file(path);
    size_t elen = strlen(expected);
    const char *p = content;
    bool found = false;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len == elen && strncmp(p, expected, elen) == 0) {
            found = true;
            break;
        }
        if (!nl) break;
        p = nl + 1;
    }
    if (!found) {
        fprintf(stderr, "Missing expected line in %s: %s\n--- actual ---\n%s\n", path, expected, content);
        abort();
    }
    free(content);
}

static void assert_absent_prefix(const char *path, const char *prefix) {
    char *content = read_entire_file(path);
    size_t plen = strlen(prefix);
    const char *p = content;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len >= plen && strncmp(p, prefix, plen) == 0) {
            fprintf(stderr, "Unexpected prefix in %s: %s\n--- actual ---\n%s\n", path, prefix, content);
            abort();
        }
        if (!nl) break;
        p = nl + 1;
    }
    free(content);
}

static void fmt_check(char *dst, size_t cap, const char *a, const char *b) {
    int n = snprintf(dst, cap, "%s%s", a, b);
    assert(n >= 0 && (size_t)n < cap);
}

static void touch_text(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    assert(f != NULL);
    fputs(text, f);
    assert(fclose(f) == 0);
}

static void test_cli_and_core_mapping(void) {
    MockEnvItem items[] = {
        {"GIZLET_RUNTIME_1", "/data/device/runtime/1"},
    };
    MockEnv m = {items, 1};
    EnvConfig env = load_env_config(mock_lookup, &m);
    ParsedCommand cmd;
    char err[256];

    /* Explicit --core mame2003_plus with .zip romset. */
    const char *argv1[] = {
        "run", "--dir=/data/apps/arcade", "--entry=roms/dkong.zip",
        "--save=/data/saves/arcade", "--", "--core", "mame2003_plus", "--max-frames=120"
    };
    assert(parse_cli_args(8, argv1, &env, &cmd, err, sizeof(err)) == 0);
    assert(cmd.kind == CMD_RUN);
    assert(strcmp(cmd.run.dir, "/data/apps/arcade") == 0);
    assert(strcmp(cmd.run.entry, "roms/dkong.zip") == 0);
    assert(strcmp(cmd.run.save, "/data/saves/arcade") == 0);
    assert(strcmp(cmd.run.core_so, "/usr/lib/aarch64-linux-gnu/libretro/mame2003_plus_libretro.so") == 0);
    assert(cmd.run.pass_count == 1);
    assert(strcmp(cmd.run.pass_args[0], "--max-frames=120") == 0);

    /* All supported core aliases. */
    const char *cores[][2] = {
        {"fbneo", "/usr/lib/aarch64-linux-gnu/libretro/fbneo_libretro.so"},
        {"fbneo_libretro", "/usr/lib/aarch64-linux-gnu/libretro/fbneo_libretro.so"},
        {"neogeo", "/usr/lib/aarch64-linux-gnu/libretro/fbneo_libretro.so"},
        {"cps", "/usr/lib/aarch64-linux-gnu/libretro/fbneo_libretro.so"},
        {"mame", "/usr/lib/aarch64-linux-gnu/libretro/mame2003_plus_libretro.so"},
        {"mame2003_plus", "/usr/lib/aarch64-linux-gnu/libretro/mame2003_plus_libretro.so"},
        {"mame2003-plus", "/usr/lib/aarch64-linux-gnu/libretro/mame2003_plus_libretro.so"},
        {"mame2003_plus_libretro", "/usr/lib/aarch64-linux-gnu/libretro/mame2003_plus_libretro.so"},
    };
    for (size_t i = 0; i < sizeof(cores) / sizeof(cores[0]); i++) {
        const char *so = resolve_core_so(cores[i][0], "rom.zip", err, sizeof(err));
        assert(so != NULL && strcmp(so, cores[i][1]) == 0);
    }
    assert(resolve_core_so("../../evil.so", "rom.zip", err, sizeof(err)) == NULL);
    assert(resolve_core_so("nestopia", "rom.zip", err, sizeof(err)) == NULL);

    /* Default extension inference: .zip and .7z default to fbneo. */
    MockEnvItem fb_items[] = {
        {"GIZLET_PAYLOAD_ROOT", "/run/payload"},
        {"GIZLET_SAVE_DIR", "/data/saves/neogeo"},
    };
    MockEnv fb = {fb_items, 2};
    EnvConfig fb_env = load_env_config(mock_lookup, &fb);
    const char *argv_zip[] = {"run", "--entry", "mslug.zip"};
    assert(parse_cli_args(3, argv_zip, &fb_env, &cmd, err, sizeof(err)) == 0);
    assert(strcmp(cmd.run.dir, "/run/payload") == 0);
    assert(strcmp(cmd.run.save, "/data/saves/neogeo") == 0);
    assert(strcmp(cmd.run.core_so, "/usr/lib/aarch64-linux-gnu/libretro/fbneo_libretro.so") == 0);

    const char *argv_7z[] = {"run", "--entry", "roms/sfiii3.7z"};
    assert(parse_cli_args(3, argv_7z, &fb_env, &cmd, err, sizeof(err)) == 0);
    assert(strcmp(cmd.run.core_so, "/usr/lib/aarch64-linux-gnu/libretro/fbneo_libretro.so") == 0);

    /* Reject unsafe entry paths and missing args. */
    const char *bad_entries[] = {"", "/abs/rom.zip", "../escape.zip", "a/../b.zip", "./rom.zip", "a//b.zip", "a\\b.zip", "C:rom.zip"};
    for (size_t i = 0; i < sizeof(bad_entries) / sizeof(bad_entries[0]); i++) {
        assert(!validate_entry_relpath(bad_entries[i], err, sizeof(err)));
    }
    const char *bad_unknown[] = {"run", "--dir=/x", "--entry=a.zip", "--save=/s", "--bogus"};
    assert(parse_cli_args(5, bad_unknown, &env, &cmd, err, sizeof(err)) != 0);
}

static void test_input_cfg(void) {
    char tmp_tmpl[] = "/tmp/fbneo-input-test.XXXXXX";
    char *work = mkdtemp(tmp_tmpl);
    assert(work != NULL);

    char out1[256], out2[256], out3[256], err[256];
    fmt_check(out1, sizeof(out1), work, "/default");
    assert(write_retroarch_input_cfg(GIZLET_DEFAULT_INPUT_SH, out1, "/run/content", err, sizeof(err)) == 0);
    char l1[512], a1[512], x1[512];
    fmt_check(l1, sizeof(l1), out1, "/launch.cfg");
    fmt_check(a1, sizeof(a1), out1, "/autoconfig/r36s_Gamepad.cfg");
    fmt_check(x1, sizeof(x1), out1, "/autoconfig/Microsoft_X-Box_360_pad.cfg");
    assert_line(l1, "rgui_browser_directory = \"/run/content\"");
    assert_line(l1, "menu_swap_ok_cancel_buttons = \"false\"");
    assert_line(l1, "input_analog_deadzone = \"0.2\"");
    assert_line(l1, "input_player1_a = \"space\"");
    assert_line(l1, "input_player1_b = \"backspace\"");
    assert_line(l1, "input_player1_select = \"o\"");
    assert_line(l1, "input_player1_l2 = \"nul\"");
    assert_line(l1, "input_player1_r2 = \"nul\"");
    assert_line(l1, "input_enable_hotkey = \"nul\"");
    assert_line(l1, "input_menu_toggle = \"z\"");
    assert_line(l1, "input_toggle_fast_forward = \"c\"");
    assert_line(l1, "input_pause_toggle = \"nul\"");
    assert_line(l1, "input_toggle_slowmotion = \"nul\"");
    assert_line(l1, "input_hold_slowmotion = \"nul\"");
    assert_line(l1, "input_movie_record_toggle = \"nul\"");
    assert_line(l1, "input_cheat_toggle = \"nul\"");
    assert_line(l1, "input_netplay_game_watch = \"nul\"");
    assert_line(l1, "input_rewind = \"nul\"");
    assert_line(l1, "input_toggle_fullscreen = \"nul\"");
    assert_line(l1, "input_frame_advance = \"nul\"");
    assert_line(l1, "input_reset = \"nul\"");
    assert_line(l1, "input_exit_emulator = \"nul\"");
    assert_line(a1, "input_driver = \"udev\"");
    assert_line(a1, "input_device = \"r36s_Gamepad\"");
    assert_line(a1, "input_vendor_id = \"1\"");
    assert_line(a1, "input_product_id = \"4488\"");
    assert_line(a1, "input_b_btn = \"0\"");
    assert_line(a1, "input_a_btn = \"1\"");
    assert_line(a1, "input_select_btn = \"8\"");
    assert_line(a1, "input_menu_toggle_btn = \"6\"");
    assert_line(a1, "input_toggle_fast_forward_btn = \"7\"");
    assert_line(a1, "input_r_x_plus_axis = \"+2\"");
    assert_line(a1, "input_r_y_plus_axis = \"+3\"");
    assert_absent_prefix(a1, "input_enable_hotkey_btn");
    assert_absent_prefix(a1, "input_l2_btn");
    assert_absent_prefix(a1, "input_r2_btn");

    /*
     * gizlet-inputd's virtual "Microsoft X-Box 360 pad" (vendor 1118 / product
     * 654) uses Xbox 360 numbering: 11 keys reported -> south=0, east=1,
     * north=2, west=3, L1=4, R1=5, select=6, start=7, L3=9, R3=10 (index 8 is
     * never produced). D-pad is ABS_HAT0 -> h0up/...; right stick on 3/4;
     * L2/R2 are analog +2/+5 and must go to the "_axis" bind slot.
     */
    assert_line(x1, "input_driver = \"udev\"");
    assert_line(x1, "input_device = \"Microsoft X-Box 360 pad\"");
    assert_line(x1, "input_vendor_id = \"1118\"");
    assert_line(x1, "input_product_id = \"654\"");
    /* Default payload: A=east(1), B=south(0), X=north(2), Y=west(3). */
    assert_line(x1, "input_b_btn = \"0\"");
    assert_line(x1, "input_a_btn = \"1\"");
    assert_line(x1, "input_x_btn = \"2\"");
    assert_line(x1, "input_y_btn = \"3\"");
    assert_line(x1, "input_l_btn = \"4\"");
    assert_line(x1, "input_r_btn = \"5\"");
    assert_line(x1, "input_select_btn = \"6\"");
    assert_line(x1, "input_start_btn = \"7\"");
    assert_line(x1, "input_l3_btn = \"9\"");
    assert_line(x1, "input_r3_btn = \"10\"");
    assert_line(x1, "input_up_btn = \"h0up\"");
    assert_line(x1, "input_down_btn = \"h0down\"");
    assert_line(x1, "input_left_btn = \"h0left\"");
    assert_line(x1, "input_right_btn = \"h0right\"");
    assert_line(x1, "input_l_x_plus_axis = \"+0\"");
    assert_line(x1, "input_l_y_plus_axis = \"+1\"");
    assert_line(x1, "input_r_x_plus_axis = \"+3\"");
    assert_line(x1, "input_r_y_plus_axis = \"+4\"");
    assert_line(x1, "input_menu_toggle_axis = \"+2\"");
    assert_line(x1, "input_toggle_fast_forward_axis = \"+5\"");
    /* Index 8 is reserved: nothing on the virtual pad may bind to it. */
    assert_absent_prefix(x1, "input_menu_toggle_btn");
    assert_absent_prefix(x1, "input_toggle_fast_forward_btn");
    assert_absent_prefix(x1, "input_enable_hotkey_btn");
    assert_absent_prefix(x1, "input_l2_btn");
    assert_absent_prefix(x1, "input_r2_btn");
    assert_absent_prefix(x1, "input_l_x_plus_axis = \"+8\"");
    {
        /* No "_btn" on the virtual pad may be "8": the slot is reserved. */
        char *content = read_entire_file(x1);
        const char *p = content;
        while (*p) {
            const char *nl = strchr(p, '\n');
            size_t len = nl ? (size_t)(nl - p) : strlen(p);
            if (len > 5 && strncmp(p + len - 5, " = \"8\"", 5) == 0) {
                fprintf(stderr, "Reserved index 8 bound in %s:\n%s", x1, content);
                abort();
            }
            if (!nl) break;
            p = nl + 1;
        }
        free(content);
    }

    /* Swapped A/B flips menu_swap_ok_cancel_buttons without double-swapping autoconfig. */
    const char *swapped_sh =
        "GIZLET_INPUT_VERSION=1\n"
        "GIZLET_SWAP_AB_RESOLVED=1\n"
        "GIZLET_GAMEPAD_A=south\n"
        "GIZLET_GAMEPAD_B=east\n"
        "GIZLET_GAMEPAD_X=north\n"
        "GIZLET_GAMEPAD_Y=west\n"
        "GIZLET_GAMEPAD_SELECT=back\n"
        "GIZLET_GAMEPAD_L1=left_shoulder\n"
        "GIZLET_GAMEPAD_R1=right_shoulder\n"
        "GIZLET_GAMEPAD_L2=left_trigger\n"
        "GIZLET_GAMEPAD_R2=right_trigger\n"
        "GIZLET_KEYBOARD_A=Space\n"
        "GIZLET_KEYBOARD_B=Backspace\n"
        "GIZLET_KEYBOARD_SELECT=KeyO\n"
        "GIZLET_KEYBOARD_L2=KeyZ\n"
        "GIZLET_KEYBOARD_R2=KeyC\n"
        "GIZLET_DEADZONE_LEFT=0.25\n"
        "GIZLET_DEADZONE_RIGHT=0.18\n";
    fmt_check(out2, sizeof(out2), work, "/swapped");
    assert(write_retroarch_input_cfg(swapped_sh, out2, "/run/content", err, sizeof(err)) == 0);
    char l2[512], a2[512], x2[512];
    fmt_check(l2, sizeof(l2), out2, "/launch.cfg");
    fmt_check(a2, sizeof(a2), out2, "/autoconfig/r36s_Gamepad.cfg");
    fmt_check(x2, sizeof(x2), out2, "/autoconfig/Microsoft_X-Box_360_pad.cfg");
    assert_line(l2, "menu_swap_ok_cancel_buttons = \"true\"");
    assert_line(a2, "input_b_btn = \"0\"");
    assert_line(a2, "input_a_btn = \"1\"");
    /* Payload has A=south, B=east; swap flips them: A->east(1), B->south(0),
     * matching the r36s table since both layouts number south/east 0/1. */
    assert_line(x2, "input_a_btn = \"1\"");
    assert_line(x2, "input_b_btn = \"0\"");

    /* Fn (guide) must never be mapped even if present in input payload. */
    const char *guide_sh =
        "GIZLET_INPUT_VERSION=1\n"
        "GIZLET_SWAP_AB_RESOLVED=0\n"
        "GIZLET_GAMEPAD_L2=guide\n"
        "GIZLET_DEADZONE_LEFT=0.2\n"
        "GIZLET_DEADZONE_RIGHT=0.18\n";
    fmt_check(out3, sizeof(out3), work, "/guide");
    assert(write_retroarch_input_cfg(guide_sh, out3, "/run/content", err, sizeof(err)) == 0);
    char a3[512], x3[512];
    fmt_check(a3, sizeof(a3), out3, "/autoconfig/r36s_Gamepad.cfg");
    fmt_check(x3, sizeof(x3), out3, "/autoconfig/Microsoft_X-Box_360_pad.cfg");
    assert_absent_prefix(a3, "input_menu_toggle_btn");
    /* The virtual pad's L2 is a fixed analog axis, so guide never reaches it. */
    assert_line(x3, "input_menu_toggle_axis = \"+2\"");
    assert_absent_prefix(x3, "input_menu_toggle_btn");

    /* Validation errors must reject cleanly. */
    assert(write_retroarch_input_cfg("GIZLET_INPUT_VERSION=2\n", out3, "/run/content", err, sizeof(err)) != 0);
    assert(write_retroarch_input_cfg("GIZLET_INPUT_VERSION=1\nGIZLET_SWAP_AB_RESOLVED=0\nGIZLET_DEADZONE_LEFT=1.5\nGIZLET_DEADZONE_RIGHT=0.2\n", out3, "/run/content", err, sizeof(err)) != 0);
    assert(write_retroarch_input_cfg(GIZLET_DEFAULT_INPUT_SH, out3, "/bad\"dir", err, sizeof(err)) != 0);

    char rm_cmd[600];
    assert(snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf '%s'", work) < (int)sizeof(rm_cmd));
    assert(system(rm_cmd) == 0);
}

static void test_bios_staging(void) {
    char tmp_tmpl[] = "/tmp/fbneo-bios-test.XXXXXX";
    char *work = mkdtemp(tmp_tmpl);
    assert(work != NULL);

    char content[512], bios_dir[512], sys_dir[512], outside[512], p[600];
    fmt_check(content, sizeof(content), work, "/content");
    fmt_check(bios_dir, sizeof(bios_dir), content, "/bios");
    fmt_check(sys_dir, sizeof(sys_dir), work, "/system");
    fmt_check(outside, sizeof(outside), work, "/secret.zip");
    assert(mkdir(content, 0755) == 0);
    assert(mkdir(bios_dir, 0755) == 0);
    assert(mkdir(sys_dir, 0755) == 0);
    touch_text(outside, "secret");

    /* Populate content/bios and content/. */
    fmt_check(p, sizeof(p), bios_dir, "/neogeo.zip");
    touch_text(p, "bios-neogeo");
    fmt_check(p, sizeof(p), bios_dir, "/pgm.7z");
    touch_text(p, "bios-pgm");
    fmt_check(p, sizeof(p), bios_dir, "/evil.zip");
    assert(symlink(outside, p) == 0);

    fmt_check(p, sizeof(p), content, "/game.zip");
    touch_text(p, "rom-game");
    fmt_check(p, sizeof(p), content, "/skns.zip");
    touch_text(p, "root-skns");
    fmt_check(p, sizeof(p), content, "/neogeo.zip");
    touch_text(p, "root-neogeo-lower-prio");
    fmt_check(p, sizeof(p), content, "/escape.zip");
    assert(symlink(outside, p) == 0);

    /* Existing user BIOS in /save/system must NEVER be overwritten. */
    fmt_check(p, sizeof(p), sys_dir, "/user.zip");
    touch_text(p, "user-owned");
    fmt_check(p, sizeof(p), bios_dir, "/user.zip");
    touch_text(p, "content-user");

    /* Stale symlink pointing into content/ should be pruned. */
    char stale_target[600];
    fmt_check(stale_target, sizeof(stale_target), content, "/removed.zip");
    fmt_check(p, sizeof(p), sys_dir, "/removed.zip");
    assert(symlink(stale_target, p) == 0);

    assert(stage_arcade_bios(content, "game.zip", sys_dir) == 0);

    char target[PATH_MAX];
    struct stat st;

    /* bios/neogeo.zip takes priority over content/neogeo.zip. */
    fmt_check(p, sizeof(p), sys_dir, "/neogeo.zip");
    ssize_t n = readlink(p, target, sizeof(target) - 1);
    assert(n > 0);
    target[n] = '\0';
    char expected[600];
    fmt_check(expected, sizeof(expected), bios_dir, "/neogeo.zip");
    assert(strcmp(target, expected) == 0);

    /* bios/pgm.7z and content/skns.zip are linked. */
    fmt_check(p, sizeof(p), sys_dir, "/pgm.7z");
    assert(lstat(p, &st) == 0 && S_ISLNK(st.st_mode));
    fmt_check(p, sizeof(p), sys_dir, "/skns.zip");
    assert(lstat(p, &st) == 0 && S_ISLNK(st.st_mode));

    /* Entry ROM game.zip itself is not redundantly linked. */
    fmt_check(p, sizeof(p), sys_dir, "/game.zip");
    assert(lstat(p, &st) != 0);

    /* Symlinks inside content/ and content/bios/ are rejected. */
    fmt_check(p, sizeof(p), sys_dir, "/evil.zip");
    assert(lstat(p, &st) != 0);
    fmt_check(p, sizeof(p), sys_dir, "/escape.zip");
    assert(lstat(p, &st) != 0);

    /* Existing user file in system_dir is preserved. */
    fmt_check(p, sizeof(p), sys_dir, "/user.zip");
    assert(lstat(p, &st) == 0 && S_ISREG(st.st_mode));
    char *ucontent = read_entire_file(p);
    assert(strcmp(ucontent, "user-owned") == 0);
    free(ucontent);

    /* Stale symlink was pruned. */
    fmt_check(p, sizeof(p), sys_dir, "/removed.zip");
    assert(lstat(p, &st) != 0);

    /* Refuses symlinked system_dir. */
    char sym_sys[512];
    fmt_check(sym_sys, sizeof(sym_sys), work, "/sym_system");
    assert(symlink(sys_dir, sym_sys) == 0);
    assert(stage_arcade_bios(content, "game.zip", sym_sys) != 0);

    char rm_cmd[600];
    assert(snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf '%s'", work) < (int)sizeof(rm_cmd));
    assert(system(rm_cmd) == 0);
}

int main(void) {
    test_cli_and_core_mapping();
    test_input_cfg();
    test_bios_staging();
    puts("test_runner: all unit tests passed");
    return 0;
}
