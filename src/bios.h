#ifndef GIZLET_FBNEO_BIOS_H
#define GIZLET_FBNEO_BIOS_H

/*
 * Exposes read-only .zip/.7z BIOS archives found in <content_dir>/bios/ and
 * <content_dir>/ into <system_dir> via symlinks, without overwriting any
 * existing file in <system_dir> and without following symlinks in either
 * directory (preventing symlink traversal).
 *
 * Also cleans up stale symlinks in <system_dir> whose target starts with
 * "<content_dir>/" and no longer exists.
 *
 * Returns 0 on success, -1 on error (e.g. symlinked system_dir or content_dir).
 */
int stage_arcade_bios(const char *content_dir, const char *entry_relpath,
                      const char *system_dir);

#endif
