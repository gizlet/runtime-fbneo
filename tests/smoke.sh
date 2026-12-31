#!/bin/sh
# Runs inside the Bazel build VM (libkrun on Apple Silicon macOS, Linux
# namespaces on ARM64 Linux):
#   1. Unpacks runtime.sqfs and asserts zero duplicate system libraries & zero absolute symlinks
#   2. Assembles a Runtime 1 fixture from pinned forky (20261208T000000Z) .debs
#   3. Verifies dynamic linking of RetroArch, fbneo_libretro.so, and mame2003_plus_libretro.so
#   4. Verifies dlopen + retro_get_system_info for both cores via Runtime 1 loader under QEMU Cortex-A35
#   5. Verifies bin/launch CLI, .zip/.7z pass-through, shared BIOS isolation & symlink protection,
#      vertical auto-rotation config, arcade controller mapping, PipeWire env/mount, SIGTERM cleanup,
#      real RetroArch core load, and unprivileged UID 20001 + NoNewPrivs=1 execution
set -eu

sqfs=$1
launch_bin=$2
dlopen_probe=$3
alsa_probe=$4
alsa_pw_stub=$5

work=$(mktemp -d "${TEST_TMPDIR:-/tmp}/fbneo-smoke.XXXXXX")
noatime_mnt=""
created_pw_dir=0
cleanup() {
    if [ "$created_pw_dir" -eq 1 ]; then
        rm -rf /run/pipewire 2>/dev/null || true
    fi
    if [ -n "$noatime_mnt" ]; then
        umount "$noatime_mnt" 2>/dev/null || true
    fi
    rm -rf "$work"
}
trap cleanup EXIT

step() { printf '==> %s\n' "$*"; }
fail() { printf 'FAIL: %s\n' "$*" >&2; exit 1; }

step "Unpack runtime.sqfs and assert zero duplicate system libraries"
rootfs=$work/rootfs
unsquashfs -q -no-xattrs -d "$rootfs" "$sqfs"

[ -d "$rootfs/lib" ] && [ ! -L "$rootfs/lib" ] || fail "/lib must be a real directory"
[ -x "$rootfs/bin/launch" ] || fail "missing bin/launch in runtime.sqfs"
readelf -h "$rootfs/bin/launch" | grep -q 'Machine:.*AArch64' || fail "bin/launch not AArch64"
if readelf -l "$rootfs/bin/launch" | grep -q 'INTERP'; then
    fail "bin/launch must be static"
fi

forbidden=$(find "$rootfs" \( \( -type f -o -type l \) \( \
    -name 'libfreetype.so*' -o -name 'libpng16.so*' -o \
    -name 'libc.so*' -o -name 'ld-linux-aarch64.so*' -o \
    -name 'libm.so*' -o -name 'libmvec.so*' -o -name 'libpthread.so*' -o \
    -name 'libdl.so*' -o -name 'librt.so*' -o -name 'libresolv.so*' -o \
    -name 'libutil.so*' -o -name 'libanl.so*' -o -name 'libBrokenLocale.so*' -o \
    -name 'libnss_*.so*' -o -name 'libnsl*.so*' -o -name 'libthread_db*.so*' -o \
    -name 'libstdc++*' -o -name 'libgcc_s*' -o \
    -name 'libEGL*' -o -name 'libGLES*' -o -name 'libGLX*' -o \
    -name 'libOpenGL*' -o -name 'libGLdispatch*' -o -name 'libglvnd*' -o \
    -name 'libgbm*' -o -name 'libdrm*' -o -name 'libgallium*' -o \
    -name 'libglapi*' -o -name 'libLLVM*' -o \
    -name 'libasound*' -o -name 'libpipewire*' -o -name 'libspa*' -o \
    -name 'libSDL2*' -o -name 'libSDL3*' -o -name 'libSDL*' -o \
    -name 'libudev*' -o -name 'libz.so*' -o -name 'libzstd*' -o -name 'libFLAC*' \
\) \) -o -type d -name 'dri' -o -type d -name 'gconv' -o -type d -name 'alsa-lib' \
    -o -type d -name 'pipewire-0.3' -o -type d -name 'spa-0.2' -o -path '*/share/alsa')
[ -z "$forbidden" ] || fail "forbidden duplicate system libraries in runtime.sqfs: $forbidden"

absolute=$(find "$rootfs" -type l -lname '/*')
[ -z "$absolute" ] || fail "absolute symlinks in runtime.sqfs: $absolute"

for req_doc in \
    usr/share/doc/retroarch/copyright \
    usr/share/doc/retroarch/COPYING \
    usr/share/doc/retroarch-assets/copyright \
    usr/share/doc/libretro-fbneo/copyright \
    usr/share/doc/libretro-mame2003-plus/copyright \
    usr/share/doc/runtime-fbneo/copyright; do
    [ -s "$rootfs/$req_doc" ] || fail "missing copyright/license file $req_doc"
done

for font_bin in \
    bitmap10x10_eng.bin bitmap10x10_chn.bin bitmap10x10_jpn.bin \
    bitmap10x10_kor.bin bitmap10x10_rus.bin bitmap6x10_eng.bin bitmap6x10_lse.bin; do
    f="$rootfs/usr/share/libretro/assets/rgui/font/$font_bin"
    [ -s "$f" ] || fail "missing RGUI bitmap font $font_bin"
    magic=$(head -c 6 "$f")
    [ "$magic" = "#RZIPv" ] || fail "unexpected RGUI font header in $font_bin: $magic"
done
for font_txt in bitmap10x10_chn.txt bitmap10x10_jpn.txt bitmap10x10_kor.txt; do
    [ -s "$rootfs/usr/share/libretro/assets/rgui/font/$font_txt" ] || fail "missing RGUI font notice $font_txt"
done
grep -Fxq 'assets_directory = "/usr/share/libretro/assets"' "$rootfs/usr/share/gizlet-fbneo/gizlet.cfg" || \
    fail "gizlet.cfg missing assets_directory"
for cfg_line in \
    'netplay_public_announce = "false"' \
    'netplay_nat_traversal = "false"' \
    'netplay_use_mitm_server = "false"' \
    'cheevos_enable = "false"'; do
    grep -Fxq "$cfg_line" "$rootfs/usr/share/gizlet-fbneo/gizlet.cfg" || \
        fail "gizlet.cfg missing $cfg_line"
done
grep -Fxq 'menu_show_advanced_settings = "true"' "$rootfs/usr/share/gizlet-fbneo/defaults.cfg" || \
    fail "defaults.cfg missing menu_show_advanced_settings = true"

step "Assemble Runtime 1 fixture and extract qemu-aarch64 from forky debs"
rt1_unpack=$work/rt1_unpack
rt1=$work/rt1
qemu_unpack=$work/qemu
mkdir -p "$rt1_unpack" "$rt1/lib" "$rt1/share" "$qemu_unpack"

for deb in $(find /in -name '*.deb' | sort); do
    case "${deb##*/}" in
        qemu-user.deb|qemu-user_*.deb)
            dpkg-deb -x "$deb" "$qemu_unpack"
            ;;
        *)
            dpkg-deb -x "$deb" "$rt1_unpack"
            ;;
    esac
done

for d in "$rt1_unpack/usr/lib/aarch64-linux-gnu" "$rt1_unpack/lib/aarch64-linux-gnu"; do
    [ -d "$d" ] && cp -a "$d/." "$rt1/lib/"
done
if [ ! -e "$rt1/lib/ld-linux-aarch64.so.1" ]; then
    for cand in "$rt1_unpack/lib/ld-linux-aarch64.so.1" "$rt1_unpack/usr/lib/ld-linux-aarch64.so.1" "$rt1/lib/ld-linux-aarch64.so.1"; do
        [ -e "$cand" ] && cp -a "$cand" "$rt1/lib/ld-linux-aarch64.so.1" && break
    done
fi
[ -f "$rt1/lib/ld-linux-aarch64.so.1" ] || fail "Runtime 1 fixture lacks ld-linux-aarch64.so.1"
[ -d "$rt1_unpack/usr/share/alsa" ] && cp -a "$rt1_unpack/usr/share/alsa" "$rt1/share/alsa"
mkdir -p "$rt1/lib/alsa-lib" "$rt1/share/alsa"
cp "$alsa_pw_stub" "$rt1/lib/alsa-lib/libasound_module_pcm_pipewire.so"
chmod 0644 "$rt1/lib/alsa-lib/libasound_module_pcm_pipewire.so"
cat >> "$rt1/share/alsa/alsa.conf" <<'EOF'

pcm.gizlet_pw_probe {
    type pipewire
}
EOF
chmod 0755 "$work"
chmod -R a+rX "$rt1" "$rootfs"

qemu_bin="$qemu_unpack/usr/bin/qemu-aarch64"
[ -x "$qemu_bin" ] || fail "missing qemu-aarch64 from qemu-user deb"
cpu="$qemu_bin -cpu cortex-a35"

step "Verify dynamic linking of RetroArch, FBNeo, and MAME 2003-Plus against Runtime 1"
lib_path="$rt1/lib:$rootfs/usr/lib/aarch64-linux-gnu"
ld_so="$rt1/lib/ld-linux-aarch64.so.1"
cores_dir="$rootfs/usr/lib/aarch64-linux-gnu/libretro"

for elf in "$rootfs/usr/bin/retroarch" \
           "$cores_dir/fbneo_libretro.so" \
           "$cores_dir/mame2003_plus_libretro.so"; do
    [ -e "$elf" ] || fail "missing ELF $elf"
    out=$("$ld_so" --library-path "$lib_path" --list "$elf" 2>&1) || {
        echo "$out" >&2
        fail "ld.so --list failed for $elf"
    }
    if printf '%s\n' "$out" | grep -q 'not found'; then
        echo "$out" >&2
        fail "unresolved library in $elf"
    fi
done

ra_ldd=$("$ld_so" --library-path "$lib_path" --list "$rootfs/usr/bin/retroarch")
for shared_rt1 in libc.so.6 libm.so.6 libasound.so.2 libdrm.so.2 libgbm.so.1 libEGL.so.1 libGLESv2.so.2 libudev.so.1 libfreetype.so.6 libpng16.so.16; do
    printf '%s\n' "$ra_ldd" | grep -Fq "$shared_rt1 => $rt1/lib/" || {
        echo "$ra_ldd" >&2
        fail "RetroArch did not resolve $shared_rt1 from Runtime 1 ($rt1/lib)"
    }
done

for core in fbneo_libretro mame2003_plus_libretro; do
    info="$rootfs/usr/share/libretro/info/${core}.info"
    [ -f "$info" ] || fail "missing core info $info"
done

step "Verify dlopen + retro_get_system_info for both cores via Runtime 1 loader (QEMU Cortex-A35)"
fbneo_info=$($cpu "$ld_so" --library-path "$lib_path" "$dlopen_probe" "$cores_dir/fbneo_libretro.so") || fail "dlopen_probe failed on fbneo_libretro.so"
printf '%s\n' "$fbneo_info"
printf '%s\n' "$fbneo_info" | grep -Fxq 'API_VERSION=1' || fail "fbneo API_VERSION != 1"
printf '%s\n' "$fbneo_info" | grep -Fq 'FinalBurn Neo' || fail "fbneo LIBRARY_NAME mismatch"
printf '%s\n' "$fbneo_info" | grep -Fq 'zip' || fail "fbneo missing zip extension"
printf '%s\n' "$fbneo_info" | grep -Fq '7z' || fail "fbneo missing 7z extension"

mame_info=$($cpu "$ld_so" --library-path "$lib_path" "$dlopen_probe" "$cores_dir/mame2003_plus_libretro.so") || fail "dlopen_probe failed on mame2003_plus_libretro.so"
printf '%s\n' "$mame_info"
printf '%s\n' "$mame_info" | grep -Fxq 'API_VERSION=1' || fail "mame2003_plus API_VERSION != 1"
printf '%s\n' "$mame_info" | grep -Fq 'MAME 2003-Plus' || fail "mame2003_plus LIBRARY_NAME mismatch"
printf '%s\n' "$mame_info" | grep -Fq 'zip' || fail "mame2003_plus missing zip extension"

step "Verify bin/launch CLI and RetroArch features under QEMU Cortex-A35"
$cpu "$launch_bin" --version | grep -q 'io\.gizlet\.runtime-fbneo' || fail "launch --version failed under QEMU"
$cpu "$launch_bin" --help 2>&1 | grep -q 'usage: launch run' || fail "launch --help failed under QEMU"
if $cpu "$launch_bin" run --dir=/tmp --entry=../escape.zip --save=/tmp 2>/dev/null; then
    fail "launch accepted traversal --entry"
fi
if $cpu "$launch_bin" run --dir=/tmp --entry=game.zip --save=/tmp -- --core unknown_core 2>/dev/null; then
    fail "launch accepted unknown --core"
fi

ra_run="$cpu $ld_so --library-path $lib_path $rootfs/usr/bin/retroarch"
$ra_run --version 2>&1 | grep -q '1\.22\.2' || { $ra_run --version; fail "unexpected retroarch version"; }
$ra_run --features > "$work/features.txt" 2>&1
for feature in KMS EGL OpenGLES UDEV ALSA FreeType Netplay; do
    grep -Eq "^[[:space:]]*$feature[[:space:]]+-.*: yes$" "$work/features.txt" || {
        cat "$work/features.txt" >&2
        fail "RetroArch lacks $feature"
    }
done
grep -Eq '^[[:space:]]*Network Command[[:space:]]+-.*: yes$' "$work/features.txt" || {
    cat "$work/features.txt" >&2
    fail "RetroArch lacks Network Command"
}
if grep -Eq '^[[:space:]]*SSL[[:space:]]+-.*: yes$' "$work/features.txt"; then
    cat "$work/features.txt" >&2
    fail "RetroArch unexpectedly enabled SSL"
fi
grep -aFq 'READ_CORE_RAM' "$rootfs/usr/bin/retroarch" || \
    fail "RetroArch lacks READ_CORE_RAM"

step "Verify container launch, .zip/.7z pass-through, shared BIOS staging, vertical rotation, and arcade controls"
content=$work/content
save=$work/save
mock_bin=$work/mock-bin
mkdir -p "$content/bios" "$content/roms" "$save/system" "$mock_bin"

# Create empty synthetic .zip/.7z placeholders (no copyrighted ROMs or BIOS).
python3 - "$content/roms/arcade_test.zip" "$content/roms/cps_test.7z" "$content/bios/neogeo.zip" "$content/pgm.zip" "$save/system/user_bios.zip" "$content/bios/user_bios.zip" <<'PY'
import sys, zipfile
for p in (sys.argv[1], sys.argv[3], sys.argv[4], sys.argv[6]):
    with zipfile.ZipFile(p, "w") as zf:
        zf.writestr("placeholder.txt", b"dummy")
with open(sys.argv[2], "wb") as f:
    f.write(b"7z\xbc\xaf\x27\x1cplaceholder")
with open(sys.argv[5], "wb") as f:
    f.write(b"user-owned-bios")
PY

# Plant hostile symlinks inside content to verify traversal protection, plus an
# in-dir absolute symlink to verify canonical entry translation.
ln -s /etc/passwd "$content/bios/evil_escape.zip"
ln -s /etc/passwd "$content/roms/escape_entry.zip"
ln -s "$content/roms/arcade_test.zip" "$content/roms/in_dir_abs_link.zip"
chmod -R a+rX,a-w "$content"
chmod 0755 "$mock_bin"

# Host-side check: symlinked --entry escaping --dir must be rejected before container start.
if GIZLET_RUNTIME_1="$rt1" GIZLET_RUNNER_ROOT="$rootfs" \
    "$launch_bin" run --dir="$content" --entry="roms/escape_entry.zip" --save="$save" 2>"$work/escape.err"; then
    fail "launch allowed symlinked --entry escaping --dir"
fi
grep -q 'escapes content directory' "$work/escape.err" || {
    cat "$work/escape.err" >&2
    fail "unexpected error for escaped --entry"
}

cat > "$mock_bin/gizlet" <<'EOF'
#!/bin/sh
if [ "$*" = "input resolve --sh" ]; then
    cat <<'SH'
GIZLET_INPUT_VERSION=1
GIZLET_INPUT_FROM_FILE=0
GIZLET_SWAP_AB_RESOLVED=1
GIZLET_GAMEPAD_A=south
GIZLET_GAMEPAD_B=east
GIZLET_GAMEPAD_X=north
GIZLET_GAMEPAD_Y=west
GIZLET_GAMEPAD_L1=left_shoulder
GIZLET_GAMEPAD_R1=right_shoulder
GIZLET_GAMEPAD_L2=left_trigger
GIZLET_GAMEPAD_R2=right_trigger
GIZLET_GAMEPAD_SELECT=back
GIZLET_GAMEPAD_START=start
GIZLET_GAMEPAD_L3=left_stick
GIZLET_GAMEPAD_R3=right_stick
GIZLET_GAMEPAD_UP=dpad_up
GIZLET_GAMEPAD_DOWN=dpad_down
GIZLET_GAMEPAD_LEFT=dpad_left
GIZLET_GAMEPAD_RIGHT=dpad_right
GIZLET_KEYBOARD_UP=ArrowUp
GIZLET_KEYBOARD_DOWN=ArrowDown
GIZLET_KEYBOARD_LEFT=ArrowLeft
GIZLET_KEYBOARD_RIGHT=ArrowRight
GIZLET_KEYBOARD_A=Space
GIZLET_KEYBOARD_B=Backspace
GIZLET_KEYBOARD_X=KeyI
GIZLET_KEYBOARD_Y=KeyU
GIZLET_KEYBOARD_L1=KeyQ
GIZLET_KEYBOARD_R1=KeyE
GIZLET_KEYBOARD_L2=KeyZ
GIZLET_KEYBOARD_R2=KeyC
GIZLET_KEYBOARD_SELECT=KeyO
GIZLET_KEYBOARD_START=KeyP
GIZLET_DEADZONE_LEFT=0.25
GIZLET_DEADZONE_RIGHT=0.18
SH
    exit 0
fi
exit 2
EOF
chmod 0755 "$mock_bin/gizlet"

# Probe container state (argv, BIOS staging, rotation/input configs, PipeWire).
probe_root=$work/probe_root
cp -a "$rootfs" "$probe_root"
mkdir -p "$probe_root/bin" "$probe_root/usr/bin"
cp -L /bin/busybox "$probe_root/bin/busybox"
chmod 0755 "$probe_root/bin/busybox"
ln -sf busybox "$probe_root/bin/sh"
ln -sf busybox "$probe_root/bin/sleep"
ln -sf busybox "$probe_root/bin/touch"
ln -sf busybox "$probe_root/bin/cat"
ln -sf busybox "$probe_root/bin/readlink"

cat > "$probe_root/usr/bin/retroarch" <<'EOF'
#!/bin/sh
set -eu
{
    printf 'ARGV=%s\n' "$*"
    [ -L /save/system/neogeo.zip ] && printf 'BIOS_NEOGEO=%s\n' "$(/bin/readlink /save/system/neogeo.zip)"
    [ -L /save/system/pgm.zip ] && printf 'BIOS_PGM=%s\n' "$(/bin/readlink /save/system/pgm.zip)"
    [ -e /save/system/evil_escape.zip ] || [ -L /save/system/evil_escape.zip ] && printf 'BIOS_EVIL=1\n' || printf 'BIOS_EVIL=0\n'
    [ -f /save/system/user_bios.zip ] && [ ! -L /save/system/user_bios.zip ] && printf 'BIOS_USER=%s\n' "$(/bin/cat /save/system/user_bios.zip)"
    /bin/cat /proc/self/status > /save/captured_status.txt
    if ( : > /run/content/should_fail ) 2>/dev/null; then
        printf 'CONTENT_WRITABLE=1\n'
    else
        printf 'CONTENT_WRITABLE=0\n'
    fi
    /bin/cat /run/retroarch/launch.cfg > /save/captured_launch.cfg
    /bin/cat "/run/retroarch/autoconfig/Microsoft X-Box 360 pad.cfg" > /save/captured_autoconfig.cfg
    /bin/cat /usr/share/gizlet-fbneo/gizlet.cfg > /save/captured_gizlet.cfg
} > /save/probe_out.txt
EOF
chmod 0755 "$probe_root/usr/bin/retroarch"
chmod -R a+rX "$probe_root"

mkdir -p "$rt1/share/fonts"
printf 'placeholder-ttf\n' > "$rt1/share/fonts/GizletSans-Regular.ttf"
chmod 0644 "$rt1/share/fonts/GizletSans-Regular.ttf"

PATH="$mock_bin:$PATH" \
    GIZLET_RUNTIME_1="$rt1" \
    GIZLET_RUNNER_ROOT="$probe_root" \
    GIZLET_LANG="zh-CN" \
    "$launch_bin" run \
        --dir="$content" \
        --entry="roms/cps_test.7z" \
        --save="$save"

rm -rf "$rt1/share/fonts"

grep -Fq '/usr/lib/aarch64-linux-gnu/libretro/fbneo_libretro.so /run/content/roms/cps_test.7z' "$save/probe_out.txt" || {
    cat "$save/probe_out.txt" >&2
    fail "default .7z did not route intact to fbneo_libretro.so"
}
grep -Fxq 'BIOS_NEOGEO=/run/content/bios/neogeo.zip' "$save/probe_out.txt" || fail "missing /save/system/neogeo.zip symlink"
grep -Fxq 'BIOS_PGM=/run/content/pgm.zip' "$save/probe_out.txt" || fail "missing /save/system/pgm.zip symlink"
grep -Fxq 'BIOS_EVIL=0' "$save/probe_out.txt" || fail "hostile symlink evil_escape.zip was staged into /save/system"
grep -Fxq 'BIOS_USER=user-owned-bios' "$save/probe_out.txt" || fail "user_bios.zip in /save/system was overwritten"
grep -Fxq 'CONTENT_WRITABLE=0' "$save/probe_out.txt" || fail "/run/content unexpectedly writable"

# Verify host-root privilege drop (UID/GID 65534 + zero caps + NoNewPrivs=1).
grep -Eq '^NoNewPrivs:[[:space:]]*1$' "$save/captured_status.txt" || {
    cat "$save/captured_status.txt" >&2
    fail "child lacks NoNewPrivs=1"
}
for cap_field in CapInh CapPrm CapEff CapBnd CapAmb; do
    grep -Eq "^${cap_field}:[[:space:]]*0000000000000000\$" "$save/captured_status.txt" || {
        cat "$save/captured_status.txt" >&2
        fail "child has non-zero ${cap_field}"
    }
done
uid_map_line=$(tr -s ' \t' ' ' < /proc/self/uid_map | sed 's/^ //;s/ $//')
if [ "$(id -u)" -eq 0 ] && [ "$uid_map_line" = "0 0 4294967295" ]; then
    grep -Eq '^Uid:[[:space:]]*65534[[:space:]]+65534[[:space:]]+65534[[:space:]]+65534$' "$save/captured_status.txt" || {
        cat "$save/captured_status.txt" >&2
        fail "host-root launch did not drop to UID 65534"
    }
    grep -Eq '^Gid:[[:space:]]*65534[[:space:]]+65534[[:space:]]+65534[[:space:]]+65534$' "$save/captured_status.txt" || {
        cat "$save/captured_status.txt" >&2
        fail "host-root launch did not drop to GID 65534"
    }
    echo "Host-root privilege drop ok: UID/GID 65534, zero caps, NoNewPrivs=1"
fi

# Verify vertical arcade auto-rotation & arcade controls.
grep -Fxq 'video_allow_rotate = "true"' "$save/captured_gizlet.cfg" || fail "missing video_allow_rotate = true"
grep -Fxq 'video_rotation = "0"' "$save/captured_gizlet.cfg" || fail "missing video_rotation = 0"
grep -Fxq 'assets_directory = "/usr/share/libretro/assets"' "$save/captured_gizlet.cfg" || fail "missing assets_directory in gizlet.cfg"
grep -Fxq 'netplay_public_announce = "false"' "$save/captured_gizlet.cfg" || fail "missing netplay_public_announce = false"
grep -Fxq 'netplay_nat_traversal = "false"' "$save/captured_gizlet.cfg" || fail "missing netplay_nat_traversal = false"
grep -Fxq 'netplay_use_mitm_server = "false"' "$save/captured_gizlet.cfg" || fail "missing netplay_use_mitm_server = false"
grep -Fxq 'cheevos_enable = "false"' "$save/captured_gizlet.cfg" || fail "missing cheevos_enable = false"
grep -Fxq 'user_language = "12"' "$save/captured_launch.cfg" || fail "expected user_language = 12 for GIZLET_LANG=zh-CN"
grep -Fxq 'video_font_path = "/data/device/runtime/1/share/fonts/GizletSans-Regular.ttf"' "$save/captured_launch.cfg" || fail "expected video_font_path for Runtime 1 GizletSans"
grep -Fxq 'fbneo-vertical-mode = "disabled"' "$save/retroarch-core-options.cfg" || fail "missing fbneo-vertical-mode default"
grep -Fxq 'mame2003-plus_tate_mode = "disabled"' "$save/retroarch-core-options.cfg" || fail "missing mame2003-plus_tate_mode default"
grep -Fxq 'input_enable_hotkey = "nul"' "$save/captured_launch.cfg" || fail "expected input_enable_hotkey = nul for arcade"
grep -Fxq 'input_pause_toggle = "nul"' "$save/captured_launch.cfg" || fail "expected input_pause_toggle = nul (no collision with KeyP Start)"
grep -Fxq 'input_menu_toggle = "z"' "$save/captured_launch.cfg" || fail "expected L2 keyboard menu toggle"
grep -Fxq 'input_hold_fast_forward = "c"' "$save/captured_launch.cfg" || fail "expected R2 keyboard hold fast forward"
grep -Fxq 'input_toggle_fast_forward = "nul"' "$save/captured_launch.cfg" || fail "expected input_toggle_fast_forward = nul"
grep -Fxq 'input_select_btn = "6"' "$save/captured_autoconfig.cfg" || fail "expected Select = Coin btn 6"
grep -Fxq 'input_menu_toggle_axis = "+2"' "$save/captured_autoconfig.cfg" || fail "expected L2 = Menu axis +2"
grep -Fxq 'input_hold_fast_forward_axis = "+5"' "$save/captured_autoconfig.cfg" || fail "expected R2 = Hold Fast Forward axis +5"
if grep -q '^input_toggle_fast_forward' "$save/captured_autoconfig.cfg"; then
    fail "unexpected input_toggle_fast_forward in arcade autoconfig"
fi
if grep -q '^input_enable_hotkey_btn' "$save/captured_autoconfig.cfg"; then
    fail "unexpected input_enable_hotkey_btn in arcade autoconfig"
fi

# Verify --core mame2003_plus routes .zip intact to mame2003_plus_libretro.so,
# and in-dir absolute symlink entry resolves to canonical container path.
PATH="$mock_bin:$PATH" \
    GIZLET_RUNTIME_1="$rt1" \
    GIZLET_RUNNER_ROOT="$probe_root" \
    "$launch_bin" run \
        --dir="$content" \
        --entry="roms/in_dir_abs_link.zip" \
        --save="$save" \
        -- --core mame2003_plus
grep -Fq '/usr/lib/aarch64-linux-gnu/libretro/mame2003_plus_libretro.so /run/content/roms/arcade_test.zip' "$save/probe_out.txt" || {
    cat "$save/probe_out.txt" >&2
    fail "--core mame2003_plus did not route canonicalized .zip to mame2003_plus_libretro.so"
}

step "Verify real RetroArch loads fbneo_libretro.so and mame2003_plus_libretro.so inside container"
for core_alias in fbneo mame2003_plus; do
    csave="$work/real-${core_alias}"
    mkdir -p "$csave"
    cat > "$csave/headless.cfg" <<'EOF'
video_driver = "null"
audio_driver = "null"
input_driver = "null"
input_joypad_driver = "null"
EOF
    # Dummy empty .zip is not a valid commercial arcade romset, so RetroArch may
    # exit non-zero after loading the core; assert RetroArch cleanly loaded the
    # core via Runtime 1 and applied gizlet.cfg + launch.cfg + headless.cfg.
    PATH="$mock_bin:$PATH" \
        GIZLET_RUNTIME_1="$rt1" \
        GIZLET_RUNNER_ROOT="$rootfs" \
        GIZLET_APP_ID="io.test.${core_alias}" \
        GIZLET_LANG="zh-CN" \
        "$launch_bin" run \
            --dir="$content" \
            --entry="roms/arcade_test.zip" \
            --save="$csave" \
            -- --core "$core_alias" --max-frames=5 --verbose --appendconfig /save/headless.cfg \
            > "$work/real-${core_alias}.out" 2>&1 || true

    [ -f "$csave/logs/retroarch.log" ] || {
        cat "$work/real-${core_alias}.out" >&2
        fail "real RetroArch (${core_alias}) produced no retroarch.log"
    }
    grep -Fq 'Appending config: "/usr/share/gizlet-fbneo/gizlet.cfg"' "$csave/logs/retroarch.log" || {
        cat "$csave/logs/retroarch.log" >&2
        fail "real RetroArch (${core_alias}) did not load gizlet.cfg"
    }
    grep -Fq 'Appending config: "/run/retroarch/launch.cfg"' "$csave/logs/retroarch.log" || {
        cat "$csave/logs/retroarch.log" >&2
        fail "real RetroArch (${core_alias}) did not load launch.cfg"
    }
    ! grep -Fq 'Failed to append config' "$csave/logs/retroarch.log" || {
        cat "$csave/logs/retroarch.log" >&2
        fail "real RetroArch (${core_alias}) failed to append config"
    }
    ! grep -Eiq 'missing.*rgui|rgui.*missing|缺少.*rgui' "$csave/logs/retroarch.log" || {
        cat "$csave/logs/retroarch.log" >&2
        fail "real RetroArch (${core_alias}) reported missing RGUI fonts"
    }
    # fbneo runs through clean shutdown on the placeholder zip and persists
    # retroarch.cfg; mame2003_plus exits early on invalid romsets before save.
    if [ "$core_alias" = "fbneo" ]; then
        grep -Fxq 'assets_directory = "/usr/share/libretro/assets"' "$csave/retroarch.cfg" || {
            grep -E 'assets_directory|user_language' "$csave/retroarch.cfg" >&2 || true
            fail "real RetroArch (${core_alias}) did not persist assets_directory"
        }
        grep -Fxq 'user_language = "12"' "$csave/retroarch.cfg" || {
            grep -E 'assets_directory|user_language' "$csave/retroarch.cfg" >&2 || true
            fail "real RetroArch (${core_alias}) did not persist user_language = 12"
        }
    fi
    grep -Fq 'Loading dynamic libretro core from:' "$csave/logs/retroarch.log" || {
        cat "$csave/logs/retroarch.log" >&2
        fail "real RetroArch (${core_alias}) did not load libretro core"
    }
    if grep -Fq 'Failed to open libretro core' "$csave/logs/retroarch.log"; then
        cat "$csave/logs/retroarch.log" >&2
        fail "real RetroArch (${core_alias}) failed to dlopen core"
    fi
    echo "Real RetroArch container core load ok: ${core_alias}"
done

step "Verify SIGTERM forwarding and child cleanup in bin/launch"
cat > "$probe_root/usr/bin/retroarch" <<'EOF'
#!/bin/sh
/bin/sleep 67 &
/bin/touch /save/probe_ready
wait
EOF
chmod 0755 "$probe_root/usr/bin/retroarch"

probe_save=$work/probe_save
mkdir -p "$probe_save"
GIZLET_RUNTIME_1="$rt1" \
    GIZLET_RUNNER_ROOT="$probe_root" \
    "$launch_bin" run --dir="$content" --entry="roms/arcade_test.zip" --save="$probe_save" -- --core fbneo \
    > "$work/sig.log" 2>&1 &
lpid=$!

tries=0
while [ ! -f "$probe_save/probe_ready" ]; do
    kill -0 "$lpid" 2>/dev/null || { cat "$work/sig.log" >&2; fail "launch exited before probe_ready"; }
    [ "$tries" -lt 100 ] || fail "timed out waiting for probe_ready"
    sleep 0.1
    tries=$((tries + 1))
done

kill -TERM "$lpid"
status=0
wait "$lpid" || status=$?
[ "$status" -eq 143 ] || fail "expected exit 143 on SIGTERM, got $status"

sleep 0.1
for cmd in /proc/[0-9]*/cmdline; do
    [ -r "$cmd" ] || continue
    if tr '\0' ' ' < "$cmd" 2>/dev/null | grep -Fq '/bin/sleep 67'; then
        fail "orphan child /bin/sleep 67 survived SIGTERM cleanup"
    fi
done

step "Verify PipeWire/ALSA environment variables, ALSA plugin resolution, and optional /run/pipewire ro bind mount"
cat > "$probe_root/usr/bin/retroarch" <<'EOF'
#!/bin/sh
set -eu
{
    printf 'ALSA_CONFIG_DIR=%s\n' "${ALSA_CONFIG_DIR:-}"
    printf 'ALSA_CONFIG_PATH=%s\n' "${ALSA_CONFIG_PATH:-}"
    printf 'ALSA_PLUGIN_DIR=%s\n' "${ALSA_PLUGIN_DIR:-}"
    printf 'PIPEWIRE_RUNTIME_DIR=%s\n' "${PIPEWIRE_RUNTIME_DIR:-}"
    printf 'PIPEWIRE_CONFIG_DIR=%s\n' "${PIPEWIRE_CONFIG_DIR:-}"
    printf 'PIPEWIRE_MODULE_DIR=%s\n' "${PIPEWIRE_MODULE_DIR:-}"
    printf 'SPA_PLUGIN_DIR=%s\n' "${SPA_PLUGIN_DIR:-}"
    if [ -d /run/pipewire ]; then
        printf 'PW_DIR=1\n'
        [ -f /run/pipewire/probe-marker ] && printf 'PW_MARKER=1\n' || printf 'PW_MARKER=0\n'
        if ( : > /run/pipewire/write-test ) 2>/dev/null; then
            printf 'PW_WRITABLE=1\n'
        else
            printf 'PW_WRITABLE=0\n'
        fi
        while read -r _ _ _ _ mp opts _rest; do
            if [ "$mp" = "/run/pipewire" ]; then
                printf 'PW_OPTS=%s\n' "$opts"
            fi
        done < /proc/self/mountinfo
    else
        printf 'PW_DIR=0\n'
    fi
} > /save/pw_probe.txt
EOF
chmod 0755 "$probe_root/usr/bin/retroarch"

pw_save_absent=$work/pw_save_absent
mkdir -p "$pw_save_absent"
GIZLET_RUNTIME_1="$rt1" \
    GIZLET_RUNNER_ROOT="$probe_root" \
    "$launch_bin" run --dir="$content" --entry="roms/arcade_test.zip" --save="$pw_save_absent" -- --core fbneo
grep -Fxq 'ALSA_CONFIG_DIR=/data/device/runtime/1/share/alsa' "$pw_save_absent/pw_probe.txt" || fail "missing ALSA_CONFIG_DIR"
grep -Fxq 'ALSA_CONFIG_PATH=/data/device/runtime/1/share/alsa/alsa.conf' "$pw_save_absent/pw_probe.txt" || fail "missing ALSA_CONFIG_PATH"
grep -Fxq 'ALSA_PLUGIN_DIR=/data/device/runtime/1/lib/alsa-lib' "$pw_save_absent/pw_probe.txt" || fail "missing ALSA_PLUGIN_DIR"
grep -Fxq 'PIPEWIRE_RUNTIME_DIR=/run/pipewire' "$pw_save_absent/pw_probe.txt" || fail "missing PIPEWIRE_RUNTIME_DIR"
grep -Fxq 'PIPEWIRE_CONFIG_DIR=/data/device/runtime/1/share/pipewire' "$pw_save_absent/pw_probe.txt" || fail "missing PIPEWIRE_CONFIG_DIR"
grep -Fxq 'PIPEWIRE_MODULE_DIR=/data/device/runtime/1/lib/pipewire-0.3' "$pw_save_absent/pw_probe.txt" || fail "missing PIPEWIRE_MODULE_DIR"
grep -Fxq 'SPA_PLUGIN_DIR=/data/device/runtime/1/lib/spa-0.2' "$pw_save_absent/pw_probe.txt" || fail "missing SPA_PLUGIN_DIR"

# Verify libasound.so.2 inside the container loads PipeWire ALSA plugin from Runtime 1 via ALSA_PLUGIN_DIR.
alsa_probe_root=$work/alsa_probe_root
cp -a "$rootfs" "$alsa_probe_root"
cp "$alsa_probe" "$alsa_probe_root/usr/bin/retroarch"
chmod 0755 "$alsa_probe_root/usr/bin/retroarch"
chmod -R a+rX "$alsa_probe_root"
alsa_save=$work/alsa_save
mkdir -p "$alsa_save"
GIZLET_RUNTIME_1="$rt1" \
    GIZLET_RUNNER_ROOT="$alsa_probe_root" \
    "$launch_bin" run --dir="$content" --entry="roms/arcade_test.zip" --save="$alsa_save" -- --core fbneo \
    > "$work/alsa_probe.out" 2>&1 || {
        cat "$work/alsa_probe.out" >&2
        fail "alsa_probe inside container failed"
    }
[ -f "$alsa_save/alsa_plugin_opened.txt" ] || {
    cat "$work/alsa_probe.out" >&2
    fail "libasound did not load libasound_module_pcm_pipewire.so from Runtime 1 via ALSA_PLUGIN_DIR"
}
grep -Fxq 'ALSA_PIPEWIRE_PLUGIN_LOADED=1' "$alsa_save/alsa_plugin_opened.txt" || fail "unexpected alsa_plugin_opened.txt"
echo "ALSA Runtime 1 PipeWire plugin resolution ok"
if [ ! -e /run/pipewire ]; then
    grep -Fxq 'PW_DIR=0' "$pw_save_absent/pw_probe.txt" || fail "expected /run/pipewire absent when host lacks it"

    if mkdir -p /run/pipewire 2>/dev/null; then
        created_pw_dir=1
        printf 'ok\n' > /run/pipewire/probe-marker
        pw_save_present=$work/pw_save_present
        mkdir -p "$pw_save_present"
        GIZLET_RUNTIME_1="$rt1" \
            GIZLET_RUNNER_ROOT="$probe_root" \
            "$launch_bin" run --dir="$content" --entry="roms/arcade_test.zip" --save="$pw_save_present" -- --core fbneo
        grep -Fxq 'PW_DIR=1' "$pw_save_present/pw_probe.txt" || fail "expected /run/pipewire mounted when host has it"
        grep -Fxq 'PW_MARKER=1' "$pw_save_present/pw_probe.txt" || fail "host /run/pipewire marker missing in container"
        grep -Fxq 'PW_WRITABLE=0' "$pw_save_present/pw_probe.txt" || fail "/run/pipewire unexpectedly writable in container"
        pw_opts=$(awk -F= '$1 == "PW_OPTS" { print $2 }' "$pw_save_present/pw_probe.txt" | tail -n 1)
        for flag in ro nosuid nodev noexec; do
            case ",$pw_opts," in
                *",$flag,"*) ;;
                *) fail "/run/pipewire mount missing $flag (got: $pw_opts)" ;;
            esac
        done
        rm -rf /run/pipewire
        created_pw_dir=0
    fi
fi

step "Verify unprivileged execution (UID 20001, NoNewPrivs=1, unwritable HOME, noatime mount)"
chmod 0755 "$work"
chmod -R a+rX "$rt1" "$rootfs" "$probe_root" "$content" "$mock_bin"
unpriv_launch=$work/launch-unpriv
cp "$launch_bin" "$unpriv_launch"
chmod 0755 "$unpriv_launch"
unpriv_save=$work/unpriv-save
mkdir -p "$unpriv_save"
cat > "$unpriv_save/headless.cfg" <<'EOF'
video_driver = "null"
audio_driver = "null"
input_driver = "null"
input_joypad_driver = "null"
EOF

noatime_dir=$work/noatime-content
mkdir -p "$noatime_dir"
if mount -t tmpfs -o mode=0755,noatime,nodiratime tmpfs "$noatime_dir" 2>/dev/null; then
    noatime_mnt=$noatime_dir
    mkdir -p "$noatime_dir/roms" "$noatime_dir/bios"
    cp "$content/roms/arcade_test.zip" "$noatime_dir/roms/arcade_test.zip"
    cp "$content/bios/neogeo.zip" "$noatime_dir/bios/neogeo.zip"
    chmod -R a+rX,a-w "$noatime_dir"
    unpriv_content=$noatime_dir
else
    unpriv_content=$content
fi

python3 - "$mock_bin:$PATH" "$rt1" "$rootfs" "$unpriv_launch" "$unpriv_content" "$unpriv_save" "$work/unpriv.log" <<'PY'
import ctypes, os, pathlib, subprocess, sys

path_env, rt1, rootfs, launch_bin, content_dir, save_dir, log_path = sys.argv[1:]
uid_map = pathlib.Path("/proc/self/uid_map").read_text(encoding="utf-8").split()
in_initial_userns = (os.geteuid() == 0 and uid_map == ["0", "0", "4294967295"])
drop_uid = 20001 if in_initial_userns else None

if drop_uid is not None:
    os.chown(save_dir, drop_uid, drop_uid)
    os.chmod(save_dir, 0o700)
    hcfg = os.path.join(save_dir, "headless.cfg")
    os.chown(hcfg, drop_uid, drop_uid)

libc = ctypes.CDLL("libc.so.6", use_errno=True)
PR_SET_NO_NEW_PRIVS = 38

def preexec():
    if drop_uid is not None:
        os.setgid(drop_uid)
        os.setuid(drop_uid)
    os.umask(0o007)
    if libc.prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0:
        err = ctypes.get_errno()
        raise OSError(err, os.strerror(err))

env = {
    "PATH": path_env,
    "HOME": "/nonexistent-host-home",
    "TMPDIR": "/nonexistent-host-tmpdir",
    "GIZLET_RUNTIME_1": rt1,
    "GIZLET_RUNNER_ROOT": rootfs,
    "GIZLET_APP_ID": "io.test.fbneo.unpriv",
}
with open(log_path, "wb") as lf:
    subprocess.run(
        [
            launch_bin, "run",
            f"--dir={content_dir}",
            "--entry=roms/arcade_test.zip",
            f"--save={save_dir}",
            "--", "--core", "fbneo", "--max-frames=5", "--verbose",
            "--appendconfig", "/save/headless.cfg",
        ],
        env=env,
        stdout=lf,
        stderr=subprocess.STDOUT,
        preexec_fn=preexec,
    )

ra_log = pathlib.Path(save_dir) / "logs" / "retroarch.log"
assert ra_log.is_file(), f"missing unprivileged retroarch.log:\n{pathlib.Path(log_path).read_text(errors='replace')}"
text = ra_log.read_text(errors="replace")
assert "Loading dynamic libretro core from:" in text, f"unprivileged run did not load fbneo core:\n{text}"
assert "Failed to open libretro core" not in text, f"unprivileged run failed to dlopen fbneo:\n{text}"
bios_link = pathlib.Path(save_dir) / "system" / "neogeo.zip"
assert bios_link.is_symlink(), "missing neogeo.zip BIOS symlink under UID 20001"
assert os.readlink(bios_link) == "/run/content/bios/neogeo.zip", os.readlink(bios_link)
if drop_uid is not None:
    assert os.stat(ra_log).st_uid == drop_uid, f"expected uid {drop_uid}, got {os.stat(ra_log).st_uid}"
mode = f"UID={drop_uid}" if drop_uid is not None else "userns-mapped"
print(f"unprivileged FBNeo smoke ok ({mode}, NoNewPrivs=1, unwritable HOME/TMPDIR)")
PY

echo "smoke.sh: all checks passed"
