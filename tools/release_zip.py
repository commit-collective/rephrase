#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Packs the unit build as the two ZIPs people put on their stick, in out/:

    <name>-<version>-with-bootloader.zip      for a new stick, or one with an older start menu
    <name>-<version>-without-bootloader.zip   for a stick that has its start menu

    release_zip.py                        after scripts/build-unit.sh
    release_zip.py --tag v0.1.0           the same, but fails when the version is not the tag's
    release_zip.py --bootloader FILE      with that copy of the bootloader instead of a download

    package.txt                   what this is, and each file's size and SHA-256
    autoexec.bin                  the SP-16 bootloader, in the first ZIP only
    apps/<name>/<name>            the program
    apps/<name>/LICENSES.txt      its licences

The format is the one DriftMix describes in its docs/release-zip.md. A start menu that knows it installs the ZIP from the
stick's folder `updates`. Unpacked at the root of a stick, the first ZIP starts by itself. For any other menu, the folder
in `apps` is copied by hand. There is no app.ini on purpose: with one, a menu may give the program another data folder,
and the sessions would seem to be gone.
"""

import argparse
import re
import sys
import urllib.request
import zipfile
from hashlib import sha256
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
LICENCES = (
    ("Rephrase", "LICENSE"),
    ("Space Grotesk", "resources/fonts/SPACEGROTESK-LICENSE.txt"),
    ("JetBrains Mono", "resources/fonts/JETBRAINSMONO-LICENSE.txt"),
    ("dr_libs", "third_party/dr_libs/LICENSE"),
)

# The bootloader as its project released it, never changed here: `launcher=` tells a stick's menu which of two is newer.
BOOTLOADER_RELEASE = "https://github.com/PimpMySP16/sp16-bootloader/releases/download/v5/"
BOOTLOADER_SHA256 = "914b525bd5b77ae63faccf4f78ffcea28e5b23943f37e5edd8e247c731831d49"
BOOTLOADER_LAUNCHER = "driftos 5"  # LAUNCHER and LAUNCHER_VERSION in its src/boot.h
BOOTLOADER_LICENCE = f"""SP-16 bootloader
================

autoexec.bin is the SP-16 bootloader, unchanged from its release. It is free software under the GNU Affero General Public
License, version 3, whose text is above under Rephrase. It has parts of EMBER16's launcher (AGPL-3.0), of the freesp16
boot menu (GPL-3.0-or-later) and of DriftOS (AGPL-3.0-only), letters drawn from Inter (SIL Open Font License 1.1) and
zlib.

Its source, with the licences of its parts: {BOOTLOADER_RELEASE}sp16-bootloader-5-source.tar.gz
"""


def identity(cmake: str) -> dict[str, str]:
    """The app's NAME, DISPLAY_NAME and VERSION, from the text of CMakeLists.txt."""
    found = dict(re.findall(r'^set\(APP_(\w+) "([^"]*)"\)', cmake, re.M))
    missing = {"NAME", "DISPLAY_NAME", "VERSION"} - found.keys()
    if missing:
        sys.exit("CMakeLists.txt has no APP_" + ", APP_".join(sorted(missing)))
    return found


def licences(repo: Path) -> bytes:
    parts = []
    for title, path in LICENCES:
        text = (repo / path).read_text(encoding="utf-8").strip()
        parts.append(f"{title}\n{'=' * len(title)}\n\n{text}\n")
    return "\n\n".join(parts).encode()


def bootloader(local: str | None) -> bytes:
    """The pinned release's autoexec.bin, from `local` or downloaded."""
    if local:
        data = Path(local).read_bytes()
    else:
        with urllib.request.urlopen(BOOTLOADER_RELEASE + "autoexec.bin", timeout=60) as answer:
            data = answer.read()
    if sha256(data).hexdigest() != BOOTLOADER_SHA256:
        sys.exit("the bootloader is not the pinned release: its SHA-256 differs")
    return data


def package_list(app: dict[str, str], files: dict[str, bytes]) -> bytes:
    lines = [
        f"# {app['DISPLAY_NAME']} {app['VERSION']} for the DJS-1000 and the TORAIZ SP-16",
        "type=app",
        f"id={app['NAME']}",
        f"name={app['DISPLAY_NAME']}",
        f"version={app['VERSION']}",
    ]
    if "autoexec.bin" in files:
        lines.append(f"launcher={BOOTLOADER_LAUNCHER}")
    lines += [f"file {sha256(data).hexdigest()} {len(data)} {path}" for path, data in sorted(files.items())]
    return "\n".join([*lines, "end", ""]).encode()


def contents(app: dict[str, str], program: bytes, licence_text: bytes, menu: bytes | None = None) -> dict[str, bytes]:
    """Every file of the ZIP by its path, the list first. With `menu`, the bootloader and its licence too."""
    folder = f"apps/{app['NAME']}/"
    files = {folder + app["NAME"]: program, folder + "LICENSES.txt": licence_text}
    if menu is not None:
        files["autoexec.bin"] = menu
        files[folder + "LICENSES.txt"] += b"\n\n" + BOOTLOADER_LICENCE.encode()
    return {"package.txt": package_list(app, files), **files}


def write_zip(path: Path, files: dict[str, bytes]) -> None:
    """The same files always make the same ZIP: the entries carry no time of their own."""
    with zipfile.ZipFile(path, "w") as archive:
        for name, data in files.items():
            entry = zipfile.ZipInfo(name)
            entry.create_system = 3  # Unix, for the file modes
            entry.external_attr = (0o644 if name.endswith(".txt") else 0o755) << 16
            entry.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(entry, data)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--tag")
    parser.add_argument("--bootloader", metavar="FILE")
    options = parser.parse_args()
    app = identity((REPO / "CMakeLists.txt").read_text(encoding="utf-8"))
    if options.tag and options.tag != "v" + app["VERSION"]:
        sys.exit(f"the tag is {options.tag}, but APP_VERSION is {app['VERSION']}")
    program = (REPO / "out" / app["NAME"]).read_bytes()
    if app["VERSION"].encode() + b"\0" not in program:
        sys.exit(f"out/{app['NAME']} is not a build of {app['VERSION']}: run scripts/build-unit.sh")
    for kind, menu in (("with", bootloader(options.bootloader)), ("without", None)):
        out = Path("out") / f"{app['NAME']}-{app['VERSION']}-{kind}-bootloader.zip"
        write_zip(REPO / out, contents(app, program, licences(REPO), menu))
        print(out.as_posix())


if __name__ == "__main__":
    main()
