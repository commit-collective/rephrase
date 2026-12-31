#!/usr/bin/env python3
"""Tests of tools/release_zip.py: the list agrees with the files, and the same build makes the same ZIP."""

from __future__ import annotations

import sys
import tempfile
import unittest
import zipfile
from hashlib import sha256
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_zip  # noqa: E402

APP = {"NAME": "rephrase", "DISPLAY_NAME": "Rephrase", "VERSION": "1.2.3"}


class ReleaseZip(unittest.TestCase):
    def setUp(self):
        self.files = release_zip.contents(APP, b"a program", b"the licences")

    def test_lists_every_file(self):
        lines = self.files["package.txt"].decode().splitlines()
        self.assertEqual(lines[1:5], ["type=app", "id=rephrase", "name=Rephrase", "version=1.2.3"])
        self.assertEqual(lines[-1], "end")
        listed = {}
        for line in lines:
            if line.startswith("file "):
                _, digest, size, path = line.split(" ", 3)
                listed[path] = (digest, int(size))
        expected = {k: (sha256(v).hexdigest(), len(v)) for k, v in self.files.items() if k != "package.txt"}
        self.assertEqual(listed, expected)

    def test_brings_no_settings_of_the_menu(self):
        self.assertEqual(set(self.files), {"package.txt", "apps/rephrase/rephrase", "apps/rephrase/LICENSES.txt"})

    def test_bootloader_is_listed_with_its_licence(self):
        files = release_zip.contents(APP, b"a program", b"the licences", b"a menu")
        self.assertEqual(set(files) - set(self.files), {"autoexec.bin"})
        lines = files["package.txt"].decode().splitlines()
        self.assertIn("launcher=" + release_zip.BOOTLOADER_LAUNCHER, lines)
        self.assertIn(f"file {sha256(b'a menu').hexdigest()} 6 autoexec.bin", lines)
        self.assertIn(b"-source.tar.gz", files["apps/rephrase/LICENSES.txt"])
        self.assertNotIn(b"launcher=", self.files["package.txt"])

    def test_refuses_another_bootloader(self):
        with tempfile.TemporaryDirectory() as folder:
            other = Path(folder) / "autoexec.bin"
            other.write_bytes(b"another")
            with self.assertRaises(SystemExit):
                release_zip.bootloader(str(other))

    def test_same_build_same_zip(self):
        with tempfile.TemporaryDirectory() as folder:
            paths = [Path(folder) / name for name in ("a.zip", "b.zip")]
            for path in paths:
                release_zip.write_zip(path, self.files)
            self.assertEqual(paths[0].read_bytes(), paths[1].read_bytes())
            with zipfile.ZipFile(paths[0]) as archive:
                self.assertEqual({n: archive.read(n) for n in archive.namelist()}, self.files)

    def test_reads_this_repository(self):
        app = release_zip.identity((release_zip.REPO / "CMakeLists.txt").read_text(encoding="utf-8"))
        self.assertRegex(app["VERSION"], r"^\d+\.\d+\.\d+$")
        text = release_zip.licences(release_zip.REPO).decode()
        for title, _ in release_zip.LICENCES:
            self.assertIn(title + "\n===", text)


if __name__ == "__main__":
    unittest.main()
