#ifndef GIZLET_FBNEO_INPUT_CFG_H
#define GIZLET_FBNEO_INPUT_CFG_H

#include <stdbool.h>
#include <stddef.h>

/* Default Gizlet v1 input payload matching gizlet/os/launcher/src/input_resolve.rs. */
extern const char GIZLET_DEFAULT_INPUT_SH[];

/*
 * Resolves `gizlet input resolve --sh` from the host CLI (checking GIZLET_CLI,
 * /usr/bin/gizlet, then PATH). If no gizlet CLI is installed (and GIZLET_CLI is
 * unset), falls back to GIZLET_DEFAULT_INPUT_SH. If a CLI exists and fails,
 * returns -1 with an error message.
 *
 * Caller frees *out_buf.
 */
int resolve_gizlet_input_sh(char **out_buf, char *err, size_t err_cap);

typedef struct {
    const char *browse_dir;
    const char *gizlet_lang;
    const char *osd_font_path;
} RetroArchLaunchOpts;

/*
 * Maps a Gizlet OS GIZLET_LANG locale tag (e.g. "zh-CN", "zh-TW", "en",
 * "ja", "ko", "ru") to RetroArch's `enum retro_language` integer ID.
 * Returns -1 when gizlet_lang is NULL or empty so callers omit user_language.
 */
int retroarch_lang_from_gizlet_env(const char *gizlet_lang);

/*
 * Parses `gizlet input resolve --sh` text and writes arcade-tuned configs:
 *   <out_dir>/launch.cfg
 *   <out_dir>/autoconfig/Microsoft X-Box 360 pad.cfg
 *
 * Arcade mapping:
 *   - Fn (guide) is never bound (reserved for Gizlet OS).
 *   - Select (back) is Coin (not hijacked as a hotkey modifier).
 *   - L2 toggles RetroArch Quick Menu; R2 toggles Fast Forward.
 *   - A/B/X/Y/L1/R1 map cleanly to 4-button Neo Geo and 6-button CPS games.
 *
 * Returns 0 on success, -1 on validation or I/O error.
 */
int write_retroarch_input_cfg(const char *sh_text, const char *out_dir,
                              const RetroArchLaunchOpts *opts,
                              char *err, size_t err_cap);

#endif
