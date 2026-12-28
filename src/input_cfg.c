#define _POSIX_C_SOURCE 200809L

#include "input_cfg.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

const char GIZLET_DEFAULT_INPUT_SH[] =
    "GIZLET_INPUT_VERSION=1\n"
    "GIZLET_INPUT_FROM_FILE=0\n"
    "GIZLET_SWAP_AB_RESOLVED=0\n"
    "GIZLET_GAMEPAD_UP=dpad_up\n"
    "GIZLET_GAMEPAD_DOWN=dpad_down\n"
    "GIZLET_GAMEPAD_LEFT=dpad_left\n"
    "GIZLET_GAMEPAD_RIGHT=dpad_right\n"
    "GIZLET_GAMEPAD_A=east\n"
    "GIZLET_GAMEPAD_B=south\n"
    "GIZLET_GAMEPAD_X=north\n"
    "GIZLET_GAMEPAD_Y=west\n"
    "GIZLET_GAMEPAD_L1=left_shoulder\n"
    "GIZLET_GAMEPAD_R1=right_shoulder\n"
    "GIZLET_GAMEPAD_L2=left_trigger\n"
    "GIZLET_GAMEPAD_R2=right_trigger\n"
    "GIZLET_GAMEPAD_SELECT=back\n"
    "GIZLET_GAMEPAD_START=start\n"
    "GIZLET_GAMEPAD_L3=left_stick\n"
    "GIZLET_GAMEPAD_R3=right_stick\n"
    "GIZLET_KEYBOARD_UP=ArrowUp,KeyW\n"
    "GIZLET_KEYBOARD_DOWN=ArrowDown,KeyS\n"
    "GIZLET_KEYBOARD_LEFT=ArrowLeft,KeyA\n"
    "GIZLET_KEYBOARD_RIGHT=ArrowRight,KeyD\n"
    "GIZLET_KEYBOARD_A=Space,Enter,KeyK\n"
    "GIZLET_KEYBOARD_B=Backspace,KeyJ\n"
    "GIZLET_KEYBOARD_X=KeyI\n"
    "GIZLET_KEYBOARD_Y=KeyU\n"
    "GIZLET_KEYBOARD_L1=KeyQ\n"
    "GIZLET_KEYBOARD_R1=KeyE\n"
    "GIZLET_KEYBOARD_L2=KeyZ\n"
    "GIZLET_KEYBOARD_R2=KeyC\n"
    "GIZLET_KEYBOARD_SELECT=KeyO\n"
    "GIZLET_KEYBOARD_START=KeyP\n"
    "GIZLET_KEYBOARD_L3=\n"
    "GIZLET_KEYBOARD_R3=\n"
    "GIZLET_KEYBOARD_LEFT_STICK_UP=\n"
    "GIZLET_KEYBOARD_LEFT_STICK_DOWN=\n"
    "GIZLET_KEYBOARD_LEFT_STICK_LEFT=\n"
    "GIZLET_KEYBOARD_LEFT_STICK_RIGHT=\n"
    "GIZLET_KEYBOARD_RIGHT_STICK_UP=KeyR\n"
    "GIZLET_KEYBOARD_RIGHT_STICK_DOWN=KeyF\n"
    "GIZLET_KEYBOARD_RIGHT_STICK_LEFT=\n"
    "GIZLET_KEYBOARD_RIGHT_STICK_RIGHT=\n"
    "GIZLET_DEADZONE_LEFT=0.2\n"
    "GIZLET_DEADZONE_RIGHT=0.18\n";

typedef struct {
    const char *pos;
    const char *btn;
} PosBtn;

/* Note: guide (Fn / btn 10) is intentionally excluded and reserved for Gizlet OS. */
static const PosBtn POS_BTNS[] = {
    {"south", "0"},
    {"east", "1"},
    {"north", "2"},
    {"west", "3"},
    {"left_shoulder", "4"},
    {"right_shoulder", "5"},
    {"left_trigger", "6"},
    {"right_trigger", "7"},
    {"back", "8"},
    {"start", "9"},
    {"left_stick", "11"},
    {"right_stick", "12"},
    {"dpad_up", "13"},
    {"dpad_down", "14"},
    {"dpad_left", "15"},
    {"dpad_right", "16"},
};

typedef struct {
    const char *w3c;
    const char *ra;
} KeyEntry;

static const KeyEntry KEY_MAP[] = {
    {"ArrowUp", "up"},
    {"ArrowDown", "down"},
    {"ArrowLeft", "left"},
    {"ArrowRight", "right"},
    {"Enter", "enter"},
    {"Space", "space"},
    {"Escape", "escape"},
    {"Backspace", "backspace"},
    {"Tab", "tab"},
    {"Minus", "minus"},
    {"Equal", "equals"},
    {"BracketLeft", "leftbracket"},
    {"BracketRight", "rightbracket"},
    {"Backslash", "backslash"},
    {"Semicolon", "semicolon"},
    {"Quote", "quote"},
    {"Backquote", "backquote"},
    {"Comma", "comma"},
    {"Period", "period"},
    {"Slash", "slash"},
    {"ShiftLeft", "shift"},
    {"ShiftRight", "rshift"},
    {"ControlLeft", "ctrl"},
    {"ControlRight", "rctrl"},
    {"AltLeft", "alt"},
    {"AltRight", "ralt"},
    {"MetaLeft", "lmeta"},
    {"MetaRight", "rmeta"},
};

#define MAX_KV 128

typedef struct {
    char *key;
    char *val;
} KvPair;

typedef struct {
    KvPair items[MAX_KV];
    size_t count;
} KvStore;

static void kv_free(KvStore *store) {
    for (size_t i = 0; i < store->count; i++) {
        free(store->items[i].key);
        free(store->items[i].val);
    }
    store->count = 0;
}

static const char *kv_get(const KvStore *store, const char *key) {
    for (size_t i = 0; i < store->count; i++) {
        if (strcmp(store->items[i].key, key) == 0) {
            return store->items[i].val;
        }
    }
    return "";
}

static int kv_set(KvStore *store, const char *key, const char *val) {
    for (size_t i = 0; i < store->count; i++) {
        if (strcmp(store->items[i].key, key) == 0) {
            char *copy = strdup(val);
            if (!copy) return -1;
            free(store->items[i].val);
            store->items[i].val = copy;
            return 0;
        }
    }
    if (store->count >= MAX_KV) return -1;
    char *kcopy = strdup(key);
    char *vcopy = strdup(val);
    if (!kcopy || !vcopy) {
        free(kcopy);
        free(vcopy);
        return -1;
    }
    store->items[store->count].key = kcopy;
    store->items[store->count].val = vcopy;
    store->count++;
    return 0;
}

static bool valid_gizlet_key(const char *k) {
    if (strncmp(k, "GIZLET_", 7) != 0 || !k[7]) return false;
    for (const char *p = k + 7; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

static bool valid_deadzone(const char *s) {
    if (!s || !s[0]) return false;
    bool seen_digit = false;
    bool seen_dot = false;
    for (const char *p = s; *p; p++) {
        if (*p >= '0' && *p <= '9') {
            seen_digit = true;
        } else if (*p == '.' && !seen_dot && seen_digit && p[1] >= '0' && p[1] <= '9') {
            seen_dot = true;
        } else {
            return false;
        }
    }
    if (!seen_digit) return false;
    char *end = NULL;
    double v = strtod(s, &end);
    return end && *end == '\0' && v >= 0.0 && v <= 0.9;
}

static const char *pos_to_btn_in(const PosBtn *table, size_t n, const char *tok, size_t len) {
    for (size_t i = 0; i < n; i++) {
        if (strlen(table[i].pos) == len && strncmp(tok, table[i].pos, len) == 0) {
            return table[i].btn;
        }
    }
    return NULL;
}

static const char *first_btn_in(const PosBtn *table, size_t n, const char *list) {
    if (!list || !list[0]) return "";
    const char *cur = list;
    while (*cur) {
        const char *comma = strchr(cur, ',');
        size_t len = comma ? (size_t)(comma - cur) : strlen(cur);
        const char *btn = pos_to_btn_in(table, n, cur, len);
        if (btn) return btn;
        if (!comma) break;
        cur = comma + 1;
    }
    return "";
}

static bool w3c_to_ra(const char *code, size_t len, char out[32]) {
    for (size_t i = 0; i < sizeof(KEY_MAP) / sizeof(KEY_MAP[0]); i++) {
        if (strlen(KEY_MAP[i].w3c) == len && strncmp(code, KEY_MAP[i].w3c, len) == 0) {
            snprintf(out, 32, "%s", KEY_MAP[i].ra);
            return true;
        }
    }
    if (len == 4 && strncmp(code, "Key", 3) == 0 && code[3] >= 'A' && code[3] <= 'Z') {
        out[0] = (char)tolower((unsigned char)code[3]);
        out[1] = '\0';
        return true;
    }
    if (len == 6 && strncmp(code, "Digit", 5) == 0 && code[5] >= '0' && code[5] <= '9') {
        snprintf(out, 32, "num%c", code[5]);
        return true;
    }
    if ((len == 2 || len == 3) && code[0] == 'F') {
        if (len == 2 && code[1] >= '1' && code[1] <= '9') {
            snprintf(out, 32, "f%c", code[1]);
            return true;
        }
        if (len == 3 && code[1] == '1' && code[2] >= '0' && code[2] <= '2') {
            snprintf(out, 32, "f1%c", code[2]);
            return true;
        }
    }
    return false;
}

static void first_key(const char *list, char out[32]) {
    if (!list || !list[0]) {
        snprintf(out, 32, "nul");
        return;
    }
    const char *cur = list;
    while (*cur) {
        const char *comma = strchr(cur, ',');
        size_t len = comma ? (size_t)(comma - cur) : strlen(cur);
        if (w3c_to_ra(cur, len, out)) return;
        if (!comma) break;
        cur = comma + 1;
    }
    snprintf(out, 32, "nul");
}

static int mkdir_p_mode(const char *path, mode_t mode) {
    char buf[4096];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(buf)) return -1;
    memcpy(buf, path, len + 1);
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(buf, mode) != 0 && errno != EEXIST) return -1;
            *p = '/';
        }
    }
    if (mkdir(buf, mode) != 0 && errno != EEXIST) return -1;
    return 0;
}

static char *find_gizlet_cli(void) {
    const char *env_cli = getenv("GIZLET_CLI");
    if (env_cli && env_cli[0]) {
        return strdup(env_cli);
    }
    if (access("/usr/bin/gizlet", X_OK) == 0) {
        return strdup("/usr/bin/gizlet");
    }
    const char *path_env = getenv("PATH");
    if (!path_env) return NULL;
    char *copy = strdup(path_env);
    if (!copy) return NULL;
    char *saveptr = NULL;
    for (char *dir = strtok_r(copy, ":", &saveptr); dir; dir = strtok_r(NULL, ":", &saveptr)) {
        if (!dir[0]) continue;
        size_t needed = strlen(dir) + strlen("/gizlet") + 1;
        char *cand = malloc(needed);
        if (!cand) {
            free(copy);
            return NULL;
        }
        snprintf(cand, needed, "%s/gizlet", dir);
        if (access(cand, X_OK) == 0) {
            free(copy);
            return cand;
        }
        free(cand);
    }
    free(copy);
    return NULL;
}

int resolve_gizlet_input_sh(char **out_buf, char *err, size_t err_cap) {
    *out_buf = NULL;
    char *cli = find_gizlet_cli();
    if (!cli) {
        *out_buf = strdup(GIZLET_DEFAULT_INPUT_SH);
        if (!*out_buf) {
            snprintf(err, err_cap, "out of memory");
            return -1;
        }
        return 0;
    }

    int pipefd[2];
    if (pipe(pipefd) != 0) {
        snprintf(err, err_cap, "pipe failed: %s", strerror(errno));
        free(cli);
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        snprintf(err, err_cap, "fork failed: %s", strerror(errno));
        close(pipefd[0]);
        close(pipefd[1]);
        free(cli);
        return -1;
    }
    if (pid == 0) {
        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0) _exit(127);
        close(pipefd[1]);
        execl(cli, cli, "input", "resolve", "--sh", (char *)NULL);
        _exit(127);
    }
    close(pipefd[1]);

    size_t cap = 4096;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf) {
        close(pipefd[0]);
        waitpid(pid, NULL, 0);
        free(cli);
        snprintf(err, err_cap, "out of memory");
        return -1;
    }
    for (;;) {
        if (len + 1024 > cap) {
            if (cap >= 256 * 1024) {
                free(buf);
                close(pipefd[0]);
                waitpid(pid, NULL, 0);
                free(cli);
                snprintf(err, err_cap, "gizlet input resolve --sh output exceeded 256 KiB");
                return -1;
            }
            cap *= 2;
            char *next = realloc(buf, cap);
            if (!next) {
                free(buf);
                close(pipefd[0]);
                waitpid(pid, NULL, 0);
                free(cli);
                snprintf(err, err_cap, "out of memory");
                return -1;
            }
            buf = next;
        }
        ssize_t n = read(pipefd[0], buf + len, cap - len - 1);
        if (n < 0) {
            if (errno == EINTR) continue;
            free(buf);
            close(pipefd[0]);
            waitpid(pid, NULL, 0);
            free(cli);
            snprintf(err, err_cap, "read from gizlet CLI failed: %s", strerror(errno));
            return -1;
        }
        if (n == 0) break;
        len += (size_t)n;
    }
    close(pipefd[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        snprintf(err, err_cap, "%s input resolve --sh failed (exit %d)", cli, code);
        free(buf);
        free(cli);
        return -1;
    }
    free(cli);
    buf[len] = '\0';
    *out_buf = buf;
    return 0;
}

static int parse_sh_payload(const char *sh_text, KvStore *store, char *err, size_t err_cap) {
    memset(store, 0, sizeof(*store));
    const char *p = sh_text;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        while (len > 0 && p[len - 1] == '\r') len--;
        if (len > 0) {
            char *line = malloc(len + 1);
            if (!line) {
                kv_free(store);
                snprintf(err, err_cap, "out of memory");
                return -1;
            }
            memcpy(line, p, len);
            line[len] = '\0';
            char *eq = strchr(line, '=');
            if (!eq || eq == line) {
                free(line);
                kv_free(store);
                snprintf(err, err_cap, "input-config: malformed line from gizlet input resolve");
                return -1;
            }
            *eq = '\0';
            const char *key = line;
            const char *val = eq + 1;
            if (!valid_gizlet_key(key)) {
                snprintf(err, err_cap, "input-config: unexpected key from gizlet input resolve: %s", key);
                free(line);
                kv_free(store);
                return -1;
            }
            if (kv_set(store, key, val) != 0) {
                free(line);
                kv_free(store);
                snprintf(err, err_cap, "input-config: failed storing key");
                return -1;
            }
            free(line);
        }
        if (!nl) break;
        p = nl + 1;
    }
    return 0;
}

/* ---------- kernel gamepad detection (non-R36S handhelds) ---------- */

/*
 * RetroArch's udev joypad autoconfig matches the kernel device name and/or
 * the USB VID/PID (task_autodetect.c: +20 for a name match, +30 for VID/PID).
 * Historically this runtime only generated an autoconfig for the R36S gamepad
 * identity, so on other handhelds RetroArch reported "<name> (vid/pid) not
 * configured" and the pad stayed completely unmapped. Two identities matter:
 *
 *   1. "Microsoft X-Box 360 pad" (vendor 1118 / product 654): the virtual pad
 *      Gizlet OS's gizlet-inputd exposes inside every app (SDL_GAMECONTROLLERCONFIG
 *      is derived from the same canonical Xbox 360 layout). Newer Launcher
 *      releases ship it on every handheld, so it is always written.
 *   2. "Anbernic RG353 Joypad" (vendor 18507 / product 4352): the physical pad
 *      on RG353V/RG353V-era base systems without gizlet-inputd. Its evdev
 *      key/axis layout is identical to r36s_Gamepad (BTN_SOUTH..BTN_THUMBR plus
 *      BTN_TRIGGER_HAPPY1-4 for the D-pad; ABS_X/Y/RX/RY), so it reuses that
 *      table. It is detected from /proc/bus/input/devices; unknown pads fall
 *      back to the same table so they are at least playable.
 *
 * The historical r36s_Gamepad.cfg is still written for compatibility.
 */

/* BTN_SOUTH / BTN_GAMEPAD, bit 0x130 = 304: only real gamepads set it. */
#define GAMEPAD_KEY_BIT 304u

#define MAX_DETECTED_GAMEPADS 4

typedef struct {
    char name[128];    /* kernel input device name */
    char vendor[16];   /* decimal vendor id string */
    char product[16];  /* decimal product id string */
    char stem[96];     /* sanitized autoconfig file stem */
} GamepadIdentity;

/*
 * Returns true when `bit` is set in an input bitmap such as
 * "B: KEY=f00000000 0 0 0 7fdb000000000000 0 0 0 0". The kernel prints one
 * whitespace-separated hex field per unsigned long (64 bits on aarch64) with
 * leading zeros suppressed, so field i covers bits [64*i, 64*i+64). Token
 * widths therefore vary; a 16-digit token is one field, not two 32-bit words.
 */
static bool hex_bitmap_bit_set(const char *caps, unsigned bit) {
    char buf[2048];
    snprintf(buf, sizeof(buf), "%s", caps);
    const unsigned bits_per_field = 64u;
    unsigned field = 0;
    for (char *tok = strtok(buf, " \t\r\n"); tok != NULL; tok = strtok(NULL, " \t\r\n"), field++) {
        const unsigned base = field * bits_per_field;
        if (bit < base) return false;
        if (bit >= base + bits_per_field) continue;
        const size_t len = strlen(tok);
        if (len == 0 || len > 16) return false;
        /* nibble index inside this field, counted from the least significant */
        const size_t nibble = (bit - base) / 4u;
        if (nibble >= len) return false;
        const unsigned shift = (bit - base) % 4u;
        const char c = tok[len - 1 - nibble];
        int v;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
        else return false;
        return ((v >> shift) & 1) != 0;
    }
    return false;
}

static void sanitize_stem(const char *name, char *out, size_t cap) {
    size_t n = 0;
    for (const char *p = name; *p != '\0' && n + 1 < cap; p++) {
        unsigned char c = (unsigned char)*p;
        out[n++] = isalnum(c) ? (char)c : '_';
    }
    out[n] = '\0';
    if (out[0] == '\0') snprintf(out, cap, "gamepad");
}

/*
 * Button numbering used by RetroArch's udev joypad driver
 * (input/drivers_joypad/udev_joypad.c): evdev key codes are scanned in the
 * fixed order KEY_UP..KEY_DOWN, BTN_MISC..KEY_MAX, then the remaining ranges,
 * and every key the device reports gets the next consecutive index. The index
 * therefore depends on *which* keys a pad exposes, not on the code itself.
 *
 * r36s/RG353 physical pads report BTN_SOUTH..BTN_THUMBR (13 keys) plus
 * BTN_TRIGGER_HAPPY1-4 for the D-pad, so south=0 ... start=9, mode=10,
 * L3=11, R3=12, dpad=13..16. That is the table below (and POS_BTNS).
 *
 * gizlet-inputd's virtual "Microsoft X-Box 360 pad" reports only
 * BTN_SOUTH/EAST/NORTH/WEST, BTN_TL/TR (L1/R1), BTN_SELECT, BTN_START,
 * BTN_THUMBL/THUMBR (L3/R3) and no BTN_MODE: 11 keys, so south=0, east=1,
 * north=2, west=3, L1=4, R1=5, select=6, start=7, L3=9, R3=10. Index 8 is
 * never produced (nothing between start and L3 is reported); the system Fn
 * key lives on the physical pad and is consumed by Gizlet OS, so it is not
 * bound here either. L2/R2 are analog ABS_Z/ABS_RZ axes, not keys.
 */
typedef struct {
    const PosBtn *btns;         /* position -> RetroArch button index */
    size_t nbtns;
    const char *(*dpad)(const char *pos); /* "h0up" etc. for hat pads, NULL for button dpads */
    int right_stick_x;          /* ABS index of right stick X, or -1 */
    int right_stick_y;
    int l2_axis;                /* ABS index of analog L2, or -1 (button L2) */
    int r2_axis;
} PadLayout;

/*
 * X-Box 360 pad axes, as enumerated by udev_joypad.c (ascending ABS code,
 * skipping ABS_HAT0X..ABS_HAT3Y): ABS_X=0, ABS_Y=1, ABS_Z(LT)=2, ABS_RX=3,
 * ABS_RY=4, ABS_RZ(RT)=5. The D-pad is ABS_HAT0X/Y -> h0up/h0down/h0left/h0right.
 */
static const PosBtn XBOX360_BTNS[] = {
    {"south", "0"},
    {"east", "1"},
    {"north", "2"},
    {"west", "3"},
    {"left_shoulder", "4"},
    {"right_shoulder", "5"},
    {"back", "6"},
    {"start", "7"},
    {"left_stick", "9"},
    {"right_stick", "10"},
};

static const char *xbox360_dpad(const char *pos) {
    if (strcmp(pos, "dpad_up") == 0) return "h0up";
    if (strcmp(pos, "dpad_down") == 0) return "h0down";
    if (strcmp(pos, "dpad_left") == 0) return "h0left";
    if (strcmp(pos, "dpad_right") == 0) return "h0right";
    return NULL;
}

static const PadLayout LAYOUT_R36S = {
    POS_BTNS, sizeof(POS_BTNS) / sizeof(POS_BTNS[0]),
    NULL,          /* D-pad is BTN_TRIGGER_HAPPY -> ordinary buttons 13..16 */
    2, 3,          /* right stick on ABS_RX/ABS_RY = indices 2/3 */
    -1, -1,        /* L2/R2 are digital buttons (BTN_TL2/BTN_TR2 = 6/7) */
};

static const PadLayout LAYOUT_XBOX360 = {
    XBOX360_BTNS, sizeof(XBOX360_BTNS) / sizeof(XBOX360_BTNS[0]),
    xbox360_dpad,  /* D-pad is ABS_HAT0 -> h0up/h0down/h0left/h0right */
    3, 4,          /* right stick on ABS_RX/ABS_RY = indices 3/4 */
    2, 5,          /* L2/R2 analog: ABS_Z=2, ABS_RZ=5 */
};

/* First dpad position in `list` as a hat token ("h0up") via the layout, or "". */
static const char *first_hat(const PadLayout *layout, const char *list) {
    if (!layout->dpad || !list || !list[0]) return "";
    const char *cur = list;
    while (*cur) {
        const char *comma = strchr(cur, ',');
        size_t len = comma ? (size_t)(comma - cur) : strlen(cur);
        char tok[32];
        if (len < sizeof(tok)) {
            memcpy(tok, cur, len);
            tok[len] = '\0';
            const char *hat = layout->dpad(tok);
            if (hat) return hat;
        }
        if (!comma) break;
        cur = comma + 1;
    }
    return "";
}

/*
 * Collects every input device whose KEY bitmap includes BTN_SOUTH/BTN_GAMEPAD.
 * Returns 0 when /proc/bus/input/devices could be read (even if no gamepad
 * was found), -1 when it could not be opened.
 */
static int detect_gamepads(GamepadIdentity *pads, size_t cap, size_t *count) {
    *count = 0;
    FILE *f = fopen("/proc/bus/input/devices", "re");
    if (!f) return -1;

    char name[128] = "";
    char vendor[16] = "";
    char product[16] = "";
    char line[2048];
    while (fgets(line, sizeof(line), f) != NULL) {
        if (strncmp(line, "I:", 2) == 0) {
            const char *v = strstr(line, "Vendor=");
            const char *p = strstr(line, "Product=");
            if (v != NULL && p != NULL) {
                snprintf(vendor, sizeof(vendor), "%lu", strtoul(v + 7, NULL, 16));
                snprintf(product, sizeof(product), "%lu", strtoul(p + 8, NULL, 16));
            }
        } else if (strncmp(line, "N:", 2) == 0) {
            const char *start = strstr(line, "Name=\"");
            if (start != NULL) {
                start += 6;
                const char *end = strchr(start, '"');
                size_t n = end != NULL ? (size_t)(end - start) : strlen(start);
                if (n >= sizeof(name)) n = sizeof(name) - 1;
                memcpy(name, start, n);
                name[n] = '\0';
            }
        } else if (strncmp(line, "B: KEY=", 7) == 0) {
            /* The KEY bitmap ends an input entry: evaluate, then reset. */
            if (hex_bitmap_bit_set(line + 7, GAMEPAD_KEY_BIT) &&
                name[0] != '\0' && *count < cap) {
                bool dup = false;
                for (size_t i = 0; i < *count; i++) {
                    if (strcmp(pads[i].name, name) == 0) dup = true;
                }
                if (!dup) {
                    GamepadIdentity *pad = &pads[(*count)++];
                    snprintf(pad->name, sizeof(pad->name), "%s", name);
                    snprintf(pad->vendor, sizeof(pad->vendor), "%s", vendor);
                    snprintf(pad->product, sizeof(pad->product), "%s", product);
                    sanitize_stem(name, pad->stem, sizeof(pad->stem));
                }
            }
            name[0] = '\0';
            vendor[0] = '\0';
            product[0] = '\0';
        }
    }
    fclose(f);
    return 0;
}

/*
 * Writes one RetroArch udev autoconfig with the given device identity and the
 * shared arcade button mapping resolved from `store`, numbered per `layout`.
 */
static int write_gamepad_autoconfig(const char *path,
                                    const char *device_name,
                                    const char *display_name,
                                    const char *vendor_id,
                                    const char *product_id,
                                    const KvStore *store,
                                    bool swap_ab,
                                    const PadLayout *layout,
                                    char *err, size_t err_cap) {
    FILE *af = fopen(path, "w");
    if (!af) {
        snprintf(err, err_cap, "input-config: failed creating %s: %s", path, strerror(errno));
        return -1;
    }

    const PosBtn *bt = layout->btns;
    const size_t nbt = layout->nbtns;

    /*
     * When GIZLET_SWAP_AB_RESOLVED=1, menu_swap_ok_cancel_buttons = "true"
     * flips Menu OK/Cancel on RetroArch's UI layer. Swap A/B back in the
     * RetroPad autoconfig so menus do not double-swap and arcade face buttons
     * keep their expected positions.
     */
    const char *btn_a = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_A"));
    const char *btn_b = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_B"));
    if (swap_ab) {
        const char *tmp = btn_a;
        btn_a = btn_b;
        btn_b = tmp;
    }
    const char *btn_x = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_X"));
    const char *btn_y = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_Y"));
    const char *btn_l1 = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_L1"));
    const char *btn_r1 = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_R1"));
    /* On layouts with analog triggers L2/R2 are axes, never buttons. */
    const char *btn_l2 = layout->l2_axis < 0 ? first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_L2")) : "";
    const char *btn_r2 = layout->r2_axis < 0 ? first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_R2")) : "";
    const char *btn_select = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_SELECT"));
    const char *btn_start = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_START"));
    const char *btn_l3 = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_L3"));
    const char *btn_r3 = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_R3"));
    /* Hat D-pads are "h0up" etc.; button D-pads go through the table. */
    const char *btn_up, *btn_down, *btn_left, *btn_right;
    if (layout->dpad) {
        btn_up = first_hat(layout, kv_get(store, "GIZLET_GAMEPAD_UP"));
        btn_down = first_hat(layout, kv_get(store, "GIZLET_GAMEPAD_DOWN"));
        btn_left = first_hat(layout, kv_get(store, "GIZLET_GAMEPAD_LEFT"));
        btn_right = first_hat(layout, kv_get(store, "GIZLET_GAMEPAD_RIGHT"));
    } else {
        btn_up = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_UP"));
        btn_down = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_DOWN"));
        btn_left = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_LEFT"));
        btn_right = first_btn_in(bt, nbt, kv_get(store, "GIZLET_GAMEPAD_RIGHT"));
    }

    fprintf(af, "input_driver = \"udev\"\n");
    fprintf(af, "input_device = \"%s\"\n", device_name);
    fprintf(af, "input_device_display_name = \"%s\"\n", display_name);
    fprintf(af, "input_vendor_id = \"%s\"\n", vendor_id);
    fprintf(af, "input_product_id = \"%s\"\n", product_id);

    /*
     * Arcade gamepad layout:
     *   - Fn (guide) is reserved for Gizlet OS (never emitted).
     *   - Select is Coin (input_select_btn), not input_enable_hotkey_btn.
     *   - L2 is Quick Menu (input_menu_toggle_btn), R2 is Fast Forward
     *     (input_toggle_fast_forward_btn), omitted from input_l2/r2_btn so
     *     they do not double-trigger core actions.
     */
    const struct {
        const char *opt;
        const char *val;
    } PAD_BTNS[] = {
        {"input_b_btn", btn_b},
        {"input_a_btn", btn_a},
        {"input_x_btn", btn_x},
        {"input_y_btn", btn_y},
        {"input_l_btn", btn_l1},
        {"input_r_btn", btn_r1},
        {"input_select_btn", btn_select},
        {"input_start_btn", btn_start},
        {"input_l3_btn", btn_l3},
        {"input_r3_btn", btn_r3},
        {"input_up_btn", btn_up},
        {"input_down_btn", btn_down},
        {"input_left_btn", btn_left},
        {"input_right_btn", btn_right},
    };
    for (size_t i = 0; i < sizeof(PAD_BTNS) / sizeof(PAD_BTNS[0]); i++) {
        if (PAD_BTNS[i].val[0]) {
            fprintf(af, "%s = \"%s\"\n", PAD_BTNS[i].opt, PAD_BTNS[i].val);
        }
    }

    /* Left stick is ABS_X/ABS_Y = indices 0/1 on every supported pad. */
    fprintf(af, "input_l_x_plus_axis = \"+0\"\n");
    fprintf(af, "input_l_x_minus_axis = \"-0\"\n");
    fprintf(af, "input_l_y_plus_axis = \"+1\"\n");
    fprintf(af, "input_l_y_minus_axis = \"-1\"\n");
    if (layout->right_stick_x >= 0 && layout->right_stick_y >= 0) {
        fprintf(af, "input_r_x_plus_axis = \"+%d\"\n", layout->right_stick_x);
        fprintf(af, "input_r_x_minus_axis = \"-%d\"\n", layout->right_stick_x);
        fprintf(af, "input_r_y_plus_axis = \"+%d\"\n", layout->right_stick_y);
        fprintf(af, "input_r_y_minus_axis = \"-%d\"\n", layout->right_stick_y);
    }

    /*
     * L2 -> Quick Menu, R2 -> Fast Forward. RetroArch binds carry a button
     * and an axis slot (retro_keybind.joykey / joyaxis); autoconfig fills
     * them from the "_btn" and "_axis" keys respectively. Digital triggers
     * are button indices, analog triggers go to the "_axis" key as a
     * positive half-axis ("+2" / "+5" on the X-Box 360 layout).
     */
    if (layout->l2_axis >= 0) fprintf(af, "input_menu_toggle_axis = \"+%d\"\n", layout->l2_axis);
    else if (btn_l2[0]) fprintf(af, "input_menu_toggle_btn = \"%s\"\n", btn_l2);
    if (layout->r2_axis >= 0) fprintf(af, "input_toggle_fast_forward_axis = \"+%d\"\n", layout->r2_axis);
    else if (btn_r2[0]) fprintf(af, "input_toggle_fast_forward_btn = \"%s\"\n", btn_r2);

    if (ferror(af) || fclose(af) != 0) {
        snprintf(err, err_cap, "input-config: failed writing %s", path);
        return -1;
    }
    (void)chmod(path, 0600);
    return 0;
}

int write_retroarch_input_cfg(const char *sh_text, const char *out_dir,
                              const char *browse_dir, char *err, size_t err_cap) {
    if (!browse_dir || !browse_dir[0]) {
        snprintf(err, err_cap, "input-config: invalid browse directory");
        return -1;
    }
    for (const char *p = browse_dir; *p; p++) {
        if (*p == '"' || *p == '\r' || *p == '\n') {
            snprintf(err, err_cap, "input-config: invalid browse directory");
            return -1;
        }
    }

    KvStore store;
    if (parse_sh_payload(sh_text, &store, err, err_cap) != 0) {
        return -1;
    }

    const char *ver = kv_get(&store, "GIZLET_INPUT_VERSION");
    if (strcmp(ver, "1") != 0) {
        snprintf(err, err_cap, "input-config: unsupported GIZLET_INPUT_VERSION: %s", ver);
        kv_free(&store);
        return -1;
    }
    const char *swap_val = kv_get(&store, "GIZLET_SWAP_AB_RESOLVED");
    if (strcmp(swap_val, "0") != 0 && strcmp(swap_val, "1") != 0) {
        snprintf(err, err_cap, "input-config: invalid GIZLET_SWAP_AB_RESOLVED: %s", swap_val);
        kv_free(&store);
        return -1;
    }
    bool swap_ab = (swap_val[0] == '1');

    const char *dz_left = kv_get(&store, "GIZLET_DEADZONE_LEFT");
    if (!valid_deadzone(dz_left)) {
        snprintf(err, err_cap, "input-config: invalid GIZLET_DEADZONE_LEFT: %s", dz_left);
        kv_free(&store);
        return -1;
    }
    const char *dz_right = kv_get(&store, "GIZLET_DEADZONE_RIGHT");
    if (!valid_deadzone(dz_right)) {
        snprintf(err, err_cap, "input-config: invalid GIZLET_DEADZONE_RIGHT: %s", dz_right);
        kv_free(&store);
        return -1;
    }

    char autoconfig_dir[4096];
    char launch_path[4096];
    char autoconfig_path[4096];
    if (snprintf(autoconfig_dir, sizeof(autoconfig_dir), "%s/autoconfig", out_dir) >= (int)sizeof(autoconfig_dir) ||
        snprintf(launch_path, sizeof(launch_path), "%s/launch.cfg", out_dir) >= (int)sizeof(launch_path) ||
        snprintf(autoconfig_path, sizeof(autoconfig_path), "%s/autoconfig/r36s_Gamepad.cfg", out_dir) >= (int)sizeof(autoconfig_path)) {
        snprintf(err, err_cap, "input-config: output path too long");
        kv_free(&store);
        return -1;
    }
    if (mkdir_p_mode(autoconfig_dir, 0700) != 0) {
        snprintf(err, err_cap, "input-config: failed creating %s: %s", autoconfig_dir, strerror(errno));
        kv_free(&store);
        return -1;
    }
    (void)chmod(autoconfig_dir, 0700);

    FILE *lf = fopen(launch_path, "w");
    if (!lf) {
        snprintf(err, err_cap, "input-config: failed creating %s: %s", launch_path, strerror(errno));
        kv_free(&store);
        return -1;
    }

    fprintf(lf, "rgui_browser_directory = \"%s\"\n", browse_dir);
    fprintf(lf, "menu_swap_ok_cancel_buttons = \"%s\"\n", swap_ab ? "true" : "false");
    fprintf(lf, "input_analog_deadzone = \"%s\"\n", dz_left);

    /*
     * Arcade keyboard layout: Select is Coin (input_player1_select), L2 toggles
     * RetroArch Quick Menu, R2 toggles Fast Forward, and no hotkey modifier is
     * required so Coin never interferes with menu/fast-forward or 6-button play.
     */
    static const struct {
        const char *ra_opt;
        const char *gizlet_key;
    } KBD_FIELDS[] = {
        {"input_player1_up", "GIZLET_KEYBOARD_UP"},
        {"input_player1_down", "GIZLET_KEYBOARD_DOWN"},
        {"input_player1_left", "GIZLET_KEYBOARD_LEFT"},
        {"input_player1_right", "GIZLET_KEYBOARD_RIGHT"},
        {"input_player1_a", "GIZLET_KEYBOARD_A"},
        {"input_player1_b", "GIZLET_KEYBOARD_B"},
        {"input_player1_x", "GIZLET_KEYBOARD_X"},
        {"input_player1_y", "GIZLET_KEYBOARD_Y"},
        {"input_player1_l", "GIZLET_KEYBOARD_L1"},
        {"input_player1_r", "GIZLET_KEYBOARD_R1"},
        {"input_player1_select", "GIZLET_KEYBOARD_SELECT"},
        {"input_player1_start", "GIZLET_KEYBOARD_START"},
        {"input_player1_l3", "GIZLET_KEYBOARD_L3"},
        {"input_player1_r3", "GIZLET_KEYBOARD_R3"},
        {"input_player1_l_y_minus", "GIZLET_KEYBOARD_LEFT_STICK_UP"},
        {"input_player1_l_y_plus", "GIZLET_KEYBOARD_LEFT_STICK_DOWN"},
        {"input_player1_l_x_minus", "GIZLET_KEYBOARD_LEFT_STICK_LEFT"},
        {"input_player1_l_x_plus", "GIZLET_KEYBOARD_LEFT_STICK_RIGHT"},
        {"input_player1_r_y_minus", "GIZLET_KEYBOARD_RIGHT_STICK_UP"},
        {"input_player1_r_y_plus", "GIZLET_KEYBOARD_RIGHT_STICK_DOWN"},
        {"input_player1_r_x_minus", "GIZLET_KEYBOARD_RIGHT_STICK_LEFT"},
        {"input_player1_r_x_plus", "GIZLET_KEYBOARD_RIGHT_STICK_RIGHT"},
    };
    char kbuf[32];
    for (size_t i = 0; i < sizeof(KBD_FIELDS) / sizeof(KBD_FIELDS[0]); i++) {
        first_key(kv_get(&store, KBD_FIELDS[i].gizlet_key), kbuf);
        fprintf(lf, "%s = \"%s\"\n", KBD_FIELDS[i].ra_opt, kbuf);
    }

    char key_l2[32], key_r2[32];
    first_key(kv_get(&store, "GIZLET_KEYBOARD_L2"), key_l2);
    first_key(kv_get(&store, "GIZLET_KEYBOARD_R2"), key_r2);
    fprintf(lf, "input_player1_l2 = \"nul\"\n");
    fprintf(lf, "input_player1_r2 = \"nul\"\n");
    fprintf(lf, "input_enable_hotkey = \"nul\"\n");
    fprintf(lf, "input_menu_toggle = \"%s\"\n", key_l2);
    fprintf(lf, "input_toggle_fast_forward = \"%s\"\n", key_r2);
    /*
     * With input_enable_hotkey disabled so L2/R2 work directly without a
     * modifier, explicitly unbind RetroArch's default single-key hotkeys
     * (e.g. 'p' pause, 'e' slowmotion, 'o' record, 'i' netplay, 'u' cheat,
     * 'k' frame-advance, 'r' rewind, 'f' fullscreen) so they cannot collide
     * with arcade gameplay keys.
     */
    static const char *const UNBOUND_KBD_HOTKEYS[] = {
        "input_pause_toggle",
        "input_reset",
        "input_exit_emulator",
        "input_load_state",
        "input_save_state",
        "input_state_slot_increase",
        "input_state_slot_decrease",
        "input_rewind",
        "input_hold_fast_forward",
        "input_hold_slowmotion",
        "input_toggle_slowmotion",
        "input_frame_advance",
        "input_toggle_fullscreen",
        "input_screenshot",
        "input_audio_mute",
        "input_movie_record_toggle",
        "input_streaming_toggle",
        "input_shader_next",
        "input_shader_prev",
        "input_cheat_toggle",
        "input_cheat_index_plus",
        "input_cheat_index_minus",
        "input_netplay_game_watch",
        "input_netplay_host_toggle",
        "input_fps_toggle",
        "input_grab_mouse_toggle",
        "input_game_focus_toggle",
        "input_disk_eject_toggle",
        "input_disk_next",
        "input_disk_prev",
        "input_volume_up",
        "input_volume_down",
        "input_overlay_next",
        "input_ai_service",
    };
    for (size_t i = 0; i < sizeof(UNBOUND_KBD_HOTKEYS) / sizeof(UNBOUND_KBD_HOTKEYS[0]); i++) {
        fprintf(lf, "%s = \"nul\"\n", UNBOUND_KBD_HOTKEYS[i]);
    }

    if (ferror(lf) || fclose(lf) != 0) {
        snprintf(err, err_cap, "input-config: failed writing %s", launch_path);
        kv_free(&store);
        return -1;
    }
    (void)chmod(launch_path, 0600);

    if (write_gamepad_autoconfig(autoconfig_path, "r36s_Gamepad", "R36S",
                                 "1", "4488", &store, swap_ab, &LAYOUT_R36S,
                                 err, err_cap) != 0) {
        kv_free(&store);
        return -1;
    }

    /*
     * Gizlet OS's gizlet-inputd virtual pad. Newer Launcher releases expose
     * it inside every app on every handheld, so write it unconditionally
     * rather than relying on detection: detection would miss it when the pad
     * appears after this runs, and an extra profile is harmless otherwise.
     */
    char xbox_path[4096];
    if (snprintf(xbox_path, sizeof(xbox_path), "%s/autoconfig/Microsoft_X-Box_360_pad.cfg",
                 out_dir) >= (int)sizeof(xbox_path)) {
        snprintf(err, err_cap, "input-config: output path too long");
        kv_free(&store);
        return -1;
    }
    if (write_gamepad_autoconfig(xbox_path, "Microsoft X-Box 360 pad", "Gizlet Virtual Pad",
                                 "1118", "654", &store, swap_ab, &LAYOUT_XBOX360,
                                 err, err_cap) != 0) {
        kv_free(&store);
        return -1;
    }

    /*
     * Generate an autoconfig for every other gamepad the kernel exposes so
     * handhelds without gizlet-inputd (e.g. Anbernic RG353V, "Anbernic RG353
     * Joypad", vendor 18507 / product 4352) get a matching udev autoconfig
     * instead of RetroArch's "<name> (vid/pid) not configured" with dead
     * buttons. Known identities get their own layout; unknown ones fall back
     * to the R36S table so they are at least playable. Detection failure is
     * non-fatal: r36s_Gamepad.cfg and Microsoft_X-Box_360_pad.cfg are already
     * on disk.
     */
    GamepadIdentity pads[MAX_DETECTED_GAMEPADS];
    size_t n_pads = 0;
    if (detect_gamepads(pads, MAX_DETECTED_GAMEPADS, &n_pads) == 0) {
        for (size_t i = 0; i < n_pads; i++) {
            const PadLayout *layout = &LAYOUT_R36S;
            if (strcmp(pads[i].name, "r36s_Gamepad") == 0 &&
                strcmp(pads[i].vendor, "1") == 0 &&
                strcmp(pads[i].product, "4488") == 0) {
                continue; /* identical to the default autoconfig above */
            }
            if (strcmp(pads[i].name, "Microsoft X-Box 360 pad") == 0 &&
                strcmp(pads[i].vendor, "1118") == 0 &&
                strcmp(pads[i].product, "654") == 0) {
                continue; /* identical to the virtual pad autoconfig above */
            }
            char pad_path[4096];
            if (snprintf(pad_path, sizeof(pad_path), "%s/autoconfig/%s.cfg",
                         out_dir, pads[i].stem) >= (int)sizeof(pad_path)) {
                continue;
            }
            if (write_gamepad_autoconfig(pad_path, pads[i].name, pads[i].name,
                                         pads[i].vendor, pads[i].product,
                                         &store, swap_ab, layout, err, err_cap) != 0) {
                kv_free(&store);
                return -1;
            }
        }
    }

    kv_free(&store);
    return 0;
}
