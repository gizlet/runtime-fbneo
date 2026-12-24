#!/bin/sh
set -eu

out_dlopen=$1
out_alsa=$2
out_stub=$3
sysroot=/tmp/forky
. /in/build_sysroot.sh
trap 'teardown_forky_sysroot "$sysroot"' EXIT
setup_forky_sysroot "$sysroot" /in/debs

chroot "$sysroot" /usr/bin/env -i \
    PATH=/usr/sbin:/usr/bin:/sbin:/bin \
    HOME=/tmp \
    LC_ALL=C \
    TZ=UTC \
    SOURCE_DATE_EPOCH="$SOURCE_DATE_EPOCH" \
    /bin/sh -eu -c '
        gcc -std=c11 -O2 -Wall -Wextra -Werror \
            -ffile-prefix-map=/in/src/= \
            /in/src/dlopen_probe.c -ldl -o /tmp/dlopen_probe
        readelf -h /tmp/dlopen_probe | grep -q "Machine:.*AArch64"

        gcc -std=c11 -O2 -Wall -Wextra -Werror \
            -ffile-prefix-map=/in/src/= \
            /in/src/alsa_probe.c -lasound -o /tmp/alsa_probe
        readelf -h /tmp/alsa_probe | grep -q "Machine:.*AArch64"

        gcc -std=c11 -O2 -DPIC -fPIC -shared -Wall -Wextra -Werror \
            -ffile-prefix-map=/in/src/= \
            /in/src/alsa_pipewire_stub.c -lasound -o /tmp/libasound_module_pcm_pipewire.so
        readelf -h /tmp/libasound_module_pcm_pipewire.so | grep -q "Machine:.*AArch64"
    '

mkdir -p "$(dirname "/out/$out_dlopen")"
install -m 0755 "$sysroot/tmp/dlopen_probe" "/out/$out_dlopen"
install -m 0755 "$sysroot/tmp/alsa_probe" "/out/$out_alsa"
install -m 0644 "$sysroot/tmp/libasound_module_pcm_pipewire.so" "/out/$out_stub"
