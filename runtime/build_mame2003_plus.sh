#!/bin/sh
set -eu

out=$1
src_tar=$2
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
    SRC_TAR="$src_tar" \
    /bin/sh -eu -c '
        mkdir -p /tmp/src
        tar -xzf "$SRC_TAR" -C /tmp/src
        srcdir=$(echo /tmp/src/mame2003-plus-libretro-*)
        [ -f "$srcdir/Makefile" ] || { echo "missing mame2003-plus source dir" >&2; exit 1; }
        cd "$srcdir"

        jobs=$(nproc 2>/dev/null || echo 4)
        make -j"$jobs" \
            platform=unix \
            ARM=0 \
            CPU_ARCH=arm64 \
            GIT_VERSION=" b713018f" \
            PLATCFLAGS="-march=armv8-a -mtune=cortex-a35 -std=gnu17" > /tmp/make.log 2>&1 || {
                tail -80 /tmp/make.log >&2
                exit 1
            }

        [ -f mame2003_plus_libretro.so ] || { echo "missing mame2003_plus_libretro.so" >&2; exit 1; }
        strip --strip-unneeded mame2003_plus_libretro.so

        readelf -h mame2003_plus_libretro.so | grep -q "Machine:.*AArch64"
        for sym in retro_api_version retro_get_system_info retro_init retro_run retro_load_game; do
            nm -D --defined-only mame2003_plus_libretro.so | grep -Eq "[[:space:]]$sym\$" || {
                echo "mame2003_plus_libretro.so missing exported symbol $sym" >&2
                exit 1
            }
        done

        needed=$(readelf -dW mame2003_plus_libretro.so | sed -n "s/.*(NEEDED).*\[\(.*\)\]/\1/p")
        echo "mame2003_plus_libretro.so DT_NEEDED:"
        echo "$needed"
        for lib in $needed; do
            case "$lib" in
                libc.so.6|libm.so.6|libgcc_s.so.1|libz.so.1|libpthread.so.0|ld-linux-aarch64.so.1) ;;
                *) echo "unexpected DT_NEEDED $lib in mame2003_plus_libretro.so" >&2; exit 1 ;;
            esac
        done

        mkdir -p /tmp/stage/usr/lib/aarch64-linux-gnu/libretro /tmp/stage/usr/share/doc/libretro-mame2003-plus
        install -m 0644 mame2003_plus_libretro.so /tmp/stage/usr/lib/aarch64-linux-gnu/libretro/mame2003_plus_libretro.so
        install -m 0644 "$srcdir/LICENSE.md" /tmp/stage/usr/share/doc/libretro-mame2003-plus/copyright
    '

mkdir -p "$(dirname "/out/$out")"
tar --sort=name --owner=0 --group=0 --numeric-owner \
    --mtime="@$SOURCE_DATE_EPOCH" -I 'gzip -n' -cf "/out/$out" -C "$sysroot/tmp/stage" usr
