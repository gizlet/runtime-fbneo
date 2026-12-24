#define _POSIX_C_SOURCE 200809L
#include <alsa/asoundlib.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    const char *plugin_dir = getenv("ALSA_PLUGIN_DIR");
    const char *cfg_path = getenv("ALSA_CONFIG_PATH");
    printf("ALSA_CONFIG_PATH=%s\n", cfg_path ? cfg_path : "");
    printf("ALSA_PLUGIN_DIR=%s\n", plugin_dir ? plugin_dir : "");

    snd_pcm_t *pcm = NULL;
    int rc = snd_pcm_open(&pcm, "gizlet_pw_probe", SND_PCM_STREAM_PLAYBACK, 0);
    if (pcm) {
        snd_pcm_close(pcm);
    }
    printf("SND_PCM_OPEN_RC=%d\n", rc);
    return 0;
}
