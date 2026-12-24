#include <dlfcn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

struct retro_system_info {
    const char *library_name;
    const char *library_version;
    const char *valid_extensions;
    bool need_fullpath;
    bool block_extract;
};

typedef unsigned (*retro_api_version_fn)(void);
typedef void (*retro_get_system_info_fn)(struct retro_system_info *info);

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <libretro_core.so>\n", argv[0]);
        return 2;
    }

    void *handle = dlopen(argv[1], RTLD_NOW);
    if (!handle) {
        fprintf(stderr, "dlopen(%s) failed: %s\n", argv[1], dlerror());
        return 1;
    }

    retro_api_version_fn api_ver = (retro_api_version_fn)dlsym(handle, "retro_api_version");
    retro_get_system_info_fn get_info = (retro_get_system_info_fn)dlsym(handle, "retro_get_system_info");
    if (!api_ver || !get_info) {
        fprintf(stderr, "missing retro_api_version or retro_get_system_info in %s\n", argv[1]);
        return 1;
    }

    unsigned ver = api_ver();
    struct retro_system_info info = {0};
    get_info(&info);

    printf("API_VERSION=%u\n", ver);
    printf("LIBRARY_NAME=%s\n", info.library_name ? info.library_name : "");
    printf("LIBRARY_VERSION=%s\n", info.library_version ? info.library_version : "");
    printf("VALID_EXTENSIONS=%s\n", info.valid_extensions ? info.valid_extensions : "");
    printf("NEED_FULLPATH=%d\n", info.need_fullpath ? 1 : 0);
    printf("BLOCK_EXTRACT=%d\n", info.block_extract ? 1 : 0);
    fflush(stdout);

    return (ver == 1 && info.library_name && info.library_name[0]) ? 0 : 1;
}
