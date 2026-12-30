#!/usr/bin/env python3
"""Writes NOTICE.md for io.gizlet.runtime-fbneo from sources.lock.json, upstream.json, rgui_fonts.lock.json, and runtime docs.

Usage: notice.py SOURCES_LOCK UPSTREAM_JSON RGUI_FONTS_LOCK DOC_DIR VERSION OUTPUT_MD
"""

import json
from pathlib import Path
import re
import sys


def licenses(doc_dir: Path, package: str) -> str:
    copyright_file = doc_dir / package / "copyright"
    if not copyright_file.is_file():
        return ""
    found = []
    text = copyright_file.read_text(encoding="utf-8", errors="replace")
    for match in re.finditer(r"^License:\s*(\S.*)$", text, re.M):
        name = match.group(1).strip()
        if name not in found:
            found.append(name)
    return ", ".join(found[:6])


def main() -> None:
    if len(sys.argv) != 7:
        sys.exit(f"usage: {sys.argv[0]} SOURCES_LOCK UPSTREAM_JSON RGUI_FONTS_LOCK DOC_DIR VERSION OUTPUT_MD")

    sources_lock_path, upstream_path, rgui_fonts_path, doc_dir, version, output = (
        Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]),
        Path(sys.argv[4]), sys.argv[5], Path(sys.argv[6]),
    )
    lock = json.loads(sources_lock_path.read_text(encoding="utf-8"))
    upstream = json.loads(upstream_path.read_text(encoding="utf-8"))["upstream"]
    rgui_fonts = json.loads(rgui_fonts_path.read_text(encoding="utf-8"))
    snapshot = lock["snapshot"]
    sources = lock["sources"]
    release = f"https://github.com/gizlet/runtime-fbneo/releases/tag/v{version}"

    installed = sorted(p.name for p in doc_dir.iterdir() if p.is_dir()) if doc_dir.is_dir() else []
    upstream_by_name = {u["name"]: u for u in upstream}

    lines = [
        f"# FBNeo & MAME Arcade Runtime {version} for Gizlet OS: notices",
        "",
        "This Schema 3 `kind = \"runtime\"` package contains RetroArch 1.22.2 (built from pinned",
        "Debian `forky` source), the open-source `libretro/FBNeo` and `libretro/mame2003-plus-libretro`",
        "arcade cores built from pinned upstream GitHub commits, and non-Runtime-1 Debian packages",
        f"from https://snapshot.debian.org/archive/debian/{snapshot}/.",
        "It reuses Gizlet OS Runtime 1 (`libc6`, `libstdc++6`, `libgcc_s`, Mesa/EGL/GLES/GBM/DRM,",
        "ALSA, PipeWire, `libudev1`, `zlib1g`, `libzstd1`, `libflac14`, `libfreetype6`, `libpng16-16t64`)",
        "and contains no copyrighted ROMs, BIOS/firmware files, or game artwork.",
        "",
        "RetroArch is free software under the GNU General Public License, version 3 or later.",
        "FinalBurn Neo (`fbneo_libretro.so`) is distributed under the FBNeo Non-Commercial / MAME",
        "license (verbatim text in `/usr/share/doc/libretro-fbneo/copyright`).",
        "MAME 2003-Plus (`mame2003_plus_libretro.so`) is distributed under the MAME 0.78 Non-Commercial",
        "license (verbatim text in `/usr/share/doc/libretro-mame2003-plus/copyright`).",
        "The full copyright and license text of every included component is stored inside `runtime.sqfs`",
        "under `/usr/share/doc/<package>/copyright`.",
        "The Gizlet `bin/launch` runner and packaging scripts are licensed under the MIT License.",
        "",
        "## Upstream libretro cores",
        "",
        "| Core | Repository | Pinned commit | License |",
        "| --- | --- | --- | --- |",
    ]
    for u in upstream:
        lines.append(f"| {u['display_name']} | {u['repo']} | `{u['commit']}` | {u['license']} |")
    lines.append(
        f"| RetroArch RGUI bitmap fonts (`{rgui_fonts['name']}` {rgui_fonts['version']}) "
        f"| {rgui_fonts['repo']} | `{rgui_fonts['commit']}` | {rgui_fonts['license']} |"
    )

    lines += [
        "",
        "## Corresponding source",
        "",
        f"The complete corresponding source is attached to {release} as",
        f"`io.gizlet.runtime-fbneo-{version}-source.tar`: both pinned upstream core tarballs",
        "(`fbneo-*.tar.gz` and `mame2003-plus-*.tar.gz`), the pinned `retroarch-assets`",
        "RGUI bitmap fonts and notices, every Debian source package listed below",
        "(including `retroarch`, `libretro-core-info`, runtime libraries, and `glibc` for static",
        "`bin/launch`), together with this repository's packaging scripts, C runner sources, and",
        "Bazel/Debian lockfiles.",
        "",
        "| Debian source package | Version |",
        "| --- | --- |",
    ]
    for src in sources:
        lines.append(f"| {src['name']} | {src['version']} |")

    lines += [
        "",
        "## Installed packages and their licenses",
        "",
        "| Package | Licenses (from its copyright file) |",
        "| --- | --- |",
    ]
    for pkg in installed:
        if pkg in upstream_by_name:
            lic = upstream_by_name[pkg]["license"]
        elif pkg == "runtime-fbneo":
            lic = "MIT"
        else:
            lic = licenses(doc_dir, pkg) or "see its copyright file"
        lines.append(f"| {pkg} | {lic} |")

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
