#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif

#include "bios.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool is_safe_bios_filename(const char *name) {
    if (!name || !name[0] || name[0] == '.') return false;
    for (const char *p = name; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '/' || c == '\\' || c < 0x20 || c == 0x7f) return false;
    }
    return true;
}

static bool has_archive_ext(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    if (dot[1] && dot[2] && dot[3] && !dot[4]) {
        return tolower((unsigned char)dot[1]) == 'z' &&
               tolower((unsigned char)dot[2]) == 'i' &&
               tolower((unsigned char)dot[3]) == 'p';
    }
    if (dot[1] && dot[2] && !dot[3]) {
        return dot[1] == '7' && tolower((unsigned char)dot[2]) == 'z';
    }
    return false;
}

static void prune_stale_content_symlinks(int sys_fd, const char *content_prefix) {
    int dup_fd = dup(sys_fd);
    if (dup_fd < 0) return;
    DIR *d = fdopendir(dup_fd);
    if (!d) {
        close(dup_fd);
        return;
    }
    size_t prefix_len = strlen(content_prefix);
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        struct stat st;
        if (fstatat(sys_fd, de->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
        if (!S_ISLNK(st.st_mode)) continue;

        char target[PATH_MAX];
        ssize_t n = readlinkat(sys_fd, de->d_name, target, sizeof(target) - 1);
        if (n <= 0 || (size_t)n >= sizeof(target)) continue;
        target[n] = '\0';

        if (strncmp(target, content_prefix, prefix_len) != 0) continue;

        struct stat target_st;
        if (stat(target, &target_st) != 0 || !S_ISREG(target_st.st_mode)) {
            (void)unlinkat(sys_fd, de->d_name, 0);
        }
    }
    closedir(d);
}

static void link_dir_archives(int src_fd, const char *src_abs_path,
                              const char *skip_name, int sys_fd) {
    int dup_fd = dup(src_fd);
    if (dup_fd < 0) return;
    DIR *d = fdopendir(dup_fd);
    if (!d) {
        close(dup_fd);
        return;
    }
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!is_safe_bios_filename(de->d_name)) continue;
        if (!has_archive_ext(de->d_name)) continue;
        if (skip_name && strcmp(de->d_name, skip_name) == 0) continue;

        /* Strictly require a regular file; never follow symlinks inside content_dir. */
        struct stat src_st;
        if (fstatat(src_fd, de->d_name, &src_st, AT_SYMLINK_NOFOLLOW) != 0) continue;
        if (!S_ISREG(src_st.st_mode)) continue;

        /* Never overwrite an existing user file or previously staged BIOS in system_dir. */
        struct stat dst_st;
        if (fstatat(sys_fd, de->d_name, &dst_st, AT_SYMLINK_NOFOLLOW) == 0) continue;
        if (errno != ENOENT) continue;

        char target[PATH_MAX];
        int n = snprintf(target, sizeof(target), "%s/%s", src_abs_path, de->d_name);
        if (n < 0 || (size_t)n >= sizeof(target)) continue;

        (void)symlinkat(target, sys_fd, de->d_name);
    }
    closedir(d);
}

int stage_arcade_bios(const char *content_dir, const char *entry_relpath,
                      const char *system_dir) {
    if (!content_dir || content_dir[0] != '/' ||
        !system_dir || system_dir[0] != '/') {
        errno = EINVAL;
        return -1;
    }

    int sys_fd = open(system_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (sys_fd < 0) {
        return -1;
    }

    int content_fd = open(content_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (content_fd < 0) {
        int saved = errno;
        close(sys_fd);
        errno = saved;
        return -1;
    }

    char content_prefix[PATH_MAX];
    int pn = snprintf(content_prefix, sizeof(content_prefix), "%s/", content_dir);
    if (pn > 0 && (size_t)pn < sizeof(content_prefix)) {
        prune_stale_content_symlinks(sys_fd, content_prefix);
    }

    /* Priority 1: <content_dir>/bios/ archives (.zip and .7z; refuse symlinked bios dir). */
    int bios_fd = openat(content_fd, "bios", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (bios_fd >= 0) {
        char bios_abs[PATH_MAX];
        int bn = snprintf(bios_abs, sizeof(bios_abs), "%s/bios", content_dir);
        if (bn > 0 && (size_t)bn < sizeof(bios_abs)) {
            link_dir_archives(bios_fd, bios_abs, NULL, sys_fd);
        }
        close(bios_fd);
    }

    /* Priority 2: sibling .zip/.7z archives directly in <content_dir>/ (skip entry itself). */
    const char *skip_root_entry = NULL;
    if (entry_relpath && entry_relpath[0] && strchr(entry_relpath, '/') == NULL) {
        skip_root_entry = entry_relpath;
    }
    link_dir_archives(content_fd, content_dir, skip_root_entry, sys_fd);

    close(content_fd);
    close(sys_fd);
    return 0;
}
