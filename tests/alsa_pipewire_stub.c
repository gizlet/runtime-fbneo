#define _POSIX_C_SOURCE 200809L
#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <errno.h>
#include <stdio.h>

/* Test stub matching libasound's external PCM plugin entry point for `type pipewire`. */
SND_PCM_PLUGIN_DEFINE_FUNC(pipewire) {
    (void)pcmp;
    (void)name;
    (void)root;
    (void)conf;
    (void)stream;
    (void)mode;

    FILE *f = fopen("/save/alsa_plugin_opened.txt", "w");
    if (f) {
        fputs("ALSA_PIPEWIRE_PLUGIN_LOADED=1\n", f);
        fclose(f);
    }
    return -ENODEV;
}

SND_PCM_PLUGIN_SYMBOL(pipewire);
