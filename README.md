# runtime-fbneo

`io.gizlet.runtime-fbneo`: Schema 3 shared arcade runtime (`kind = "runtime"`, `runtime = 1`) for Gizlet OS, built on RetroArch 1.22.2 (KMSDRM/EGL/GLES3/ALSA/udev) with two open-source arcade libretro cores:

- **FinalBurn Neo** (`fbneo_libretro.so`, pinned `libretro/FBNeo`) — Neo Geo, CPS1/2/3, Cave, PGM, Toaplan, and classic arcade hardware.
- **MAME 2003-Plus** (`mame2003_plus_libretro.so`, pinned `libretro/mame2003-plus-libretro`) — broad classic arcade romset compatibility.

Reuses Gizlet OS **Runtime 1** (`libc6`, `ld-linux-aarch64.so.1`, `libstdc++6`, `libgcc_s`, Mesa/EGL/GLES/GBM/DRM, ALSA, PipeWire, `libudev1`, `zlib1g`, `libzstd1`, `libflac14`, `libfreetype6`, `libpng16-16t64`) without duplicating system libraries in `runtime.sqfs`.

## Runner CLI

```sh
bin/launch run --dir=<dir> --entry=<relpath> --save=<save_dir> [-- [--core fbneo|mame2003_plus] [retroarch args...]]
bin/launch --version | --help
```

- **Core aliases**:
  - `fbneo`, `fbneo_libretro`, `neogeo`, `cps`, `cps1`, `cps2`, `cps3` → `fbneo_libretro.so`
  - `mame`, `mame2003`, `mame2003_plus`, `mame2003-plus`, `mame2003_plus_libretro` → `mame2003_plus_libretro.so`
- **Archive pass-through**: `.zip` and `.7z` arcade romsets are passed directly to RetroArch without extraction (defaulting to `fbneo` when `--core` is omitted; pass `--core mame2003_plus` to select MAME 2003-Plus).
- **Shared BIOS directory**: `system_directory` is isolated at `/save/system`. On launch, regular `.zip`/`.7z` BIOS archives placed in `<dir>/bios/` or `<dir>/` (such as user-supplied `neogeo.zip` or `pgm.zip`) are exposed into `/save/system` via read-only symlinks when no file with the same name already exists in `/save/system`. Symlinks inside `<dir>` are never followed or traversed. This repository ships **no copyrighted ROMs or BIOS files**.
- **Vertical arcade auto-rotation**: `config/gizlet.cfg` enables `video_allow_rotate = "true"` and `video_rotation = "0"`, and default core options (`fbneo-vertical-mode = "disabled"`, `mame2003-plus_tate_mode = "disabled"`) let vertical arcade games auto-rotate upright on landscape handheld screens (users can still switch to TATE mode in RetroArch's Quick Menu).
- **Arcade controls (`gizlet input resolve --sh`)**:
  - `Fn` (`guide`): reserved for Gizlet OS (never bound)
  - `Select`: Coin (`input_select_btn`, not hijacked as a hotkey modifier)
  - `L2`: RetroArch Quick Menu
  - `R2`: Fast Forward (hold)
  - `A / B / X / Y / L1 / R1`: 4-button Neo Geo & 6-button CPS action buttons
- **LAN-only Netplay & local command interface**: RetroArch is compiled with networking (`Netplay` + `Network Command` + `READ_CORE_RAM`) and without TLS. `config/gizlet.cfg` disables public lobby announcements, UPnP/NAT traversal, MitM relay, and RetroAchievements cloud login so devices connect directly over the local subnet or `gizlet-lan` (`defaults.cfg` sets `menu_show_advanced_settings = "true"`).

## Packaging a runner-based arcade app

```toml
platform = "fbneo" # or "neogeo" / "mame"

[[packages]]
target = "aarch64-unknown-linux-gnu"
tier = "lite"
runner = "github.com/gizlet/runtime-fbneo"
entry = "roms/game.zip"
args = ["--core", "fbneo"] # or ["--core", "mame2003_plus"]
```

## Build, test and package

All ARM64 Linux builds and smoke tests run reproducibly through Bazel (`@gizlet_os`, `debian_rootfs`, `krun_action`) against the pinned Debian `forky` (`20261208T000000Z`) snapshot matching `gizlet/os/runtime/packages.json`:

```sh
./scripts/dev.sh build    # Build RetroArch 1.22.2, FBNeo, MAME 2003-Plus, static bin/launch, runtime.sqfs
./scripts/dev.sh test     # Syntax checks + C unit tests + ARM64 VM smoke tests (QEMU Cortex-A35 + UID 20001)
./scripts/dev.sh package  # Produce dist/*.gzl, dist/sources/*-NOTICE.md, and dist/sources/*-source.tar
./scripts/dev.sh smoke    # Host ARM64 Linux verification on dist/*.gzl (root self-mount + UID 20001)
```

## License & corresponding source

- Gizlet `bin/launch` runner and packaging scripts: **MIT** (`LICENSE`).
- RetroArch 1.22.2: **GPL-3.0-or-later**.
- FinalBurn Neo (`libretro/FBNeo`): **FBNeo Non-Commercial / MAME License**.
- MAME 2003-Plus (`libretro/mame2003-plus-libretro`): **MAME 0.78 Non-Commercial License**.

Full license texts are embedded in `runtime.sqfs` under `/usr/share/doc/*/copyright`, summarized in `NOTICE.md`, and complete corresponding source (both pinned upstream tarballs, all Debian source packages, and this repository) is shipped in `dist/sources/io.gizlet.runtime-fbneo-<version>-source.tar`.
