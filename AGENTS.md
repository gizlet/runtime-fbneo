# runtime-fbneo

`io.gizlet.runtime-fbneo`: Schema 3 shared RetroArch 1.22.2 + FinalBurn Neo & MAME 2003-Plus arcade runtime for Gizlet OS (`fbneo`, `neogeo`, `mame`).

## Layout

| Path | Role |
| --- | --- |
| `gizlet.toml` | Schema 3 `kind = "runtime"` metadata (`runtime = 1`, `entry = "bin/launch"`, `rootfs = "runtime.sqfs"`) |
| `MODULE.bazel` | Pins `@gizlet_os`, `@fbneo_src`, `@mame2003_plus_src`, and Debian `forky` (`20261208T000000Z`) |
| `src/` | Static C11 ARM64 container launcher (`cli.c`, `bios.c`, `input_cfg.c`, `container.c`, `main.c`) and unit tests (`test_runner.c`) |
| `config/` | `gizlet.cfg` (enforced drivers, vertical auto-rotation, isolated paths), `defaults.cfg`, `core-options.cfg` |
| `runtime/` | Bazel `krun_action` rules, Debian/upstream/RGUI-font locks (`upstream.json`, `rgui_fonts.{bzl,lock.json}`, `*_packages.lock.json`, `sources.lock.json`), and build scripts (`build_retroarch.sh`, `build_fbneo.sh`, `build_mame2003_plus.sh`, `build_launcher.sh`, `build_runtime.sh`) |
| `tests/` | `dlopen_probe.c`, VM smoke suite (`smoke.sh`), and ARM64 Linux host `.gzl` smoke suite (`host_smoke.sh`) |
| `scripts/` | `dev.sh`, `ci.sh`, `manifest.py`, `notice.py`, `pack.py`, `sources.py` |

## Commands

- Build: `./scripts/dev.sh build`
- Test: `./scripts/dev.sh test` (runs `sh -n`, `bazel test //src:runner_unit_test //tests:smoke_test`)
- Package: `./scripts/dev.sh package` (builds `dist/io.gizlet.runtime-fbneo-<version>-aarch64-unknown-linux-gnu-lite.gzl`, `NOTICE.md`, and `-source.tar`)
- Host smoke (ARM64 Linux): `./scripts/dev.sh smoke`
- CI entry: `./scripts/ci.sh`

## Invariants

- Reuse Runtime 1 (`libc6`, `ld-linux-aarch64.so.1`, `libstdc++6`, `libgcc_s`, Mesa/EGL/GLES/GBM/DRM/LLVM, ALSA, PipeWire, SDL2, `libudev1`, `zlib1g`, `libzstd1`, `libflac14`, `libfreetype6`, `libpng16-16t64`, `gconv`); never duplicate them or embed absolute symlinks in `runtime.sqfs`.
- Pass `.zip`/`.7z` arcade romsets intact without unpacking; default extension inference routes `.zip`/`.7z` to `fbneo_libretro.so`, switchable via `--core mame2003_plus`.
- Keep `system_directory = "/save/system"` and stage read-only BIOS symlinks from `/run/content/bios/` and `/run/content/` only when absent in `/save/system`, using `O_NOFOLLOW`/`AT_SYMLINK_NOFOLLOW` to block symlink traversal; validate `--entry` stays within `--dir` via `realpath`.
- Keep arcade input defaults consistent with `gizlet input resolve --sh`: `Fn` (`guide`) unbound for Gizlet OS, `Select` as Coin (no hotkey hijacking), `L2` for Quick Menu, `R2` for momentary Hold Fast Forward (`input_hold_fast_forward`, never sticky toggle).
- Enable RetroArch networking (LAN-only Netplay + local UDP network command interface + `READ_CORE_RAM`) without TLS; enforce `netplay_public_announce = "false"`, `netplay_nat_traversal = "false"`, `netplay_use_mitm_server = "false"`, and `cheevos_enable = "false"` in `config/gizlet.cfg`, leaving `netplay_ip_port` / `netplay_check_frames` user-tunable and `menu_show_advanced_settings = "true"` in `config/defaults.cfg`.
- Run unprivileged (UID 20001+, `NoNewPrivs=1`, no `/dev/uinput`), isolate writable state in `GIZLET_SAVE_DIR`, bind `/run/pipewire` read-only with PipeWire env vars, and reap all child processes on `SIGTERM`/`SIGINT`.
- Ship pinned `libretro/retroarch-assets` `rgui/font/` bitmap fonts under `/usr/share/libretro/assets/rgui/font/` (`assets_directory = "/usr/share/libretro/assets"`), sync `GIZLET_LANG` to RetroArch `user_language`, and point `video_font_path` at Runtime 1's `GizletSans-Regular.ttf` when present for CJK OSD notifications.
- Never commit copyrighted ROMs, BIOS files, or credentials. Ship `NOTICE.md` and `dist/sources/*-source.tar` containing upstream core tarballs, pinned RGUI font assets, and all Debian sources.
