#!/usr/bin/env python3
"""Tests of tools/quality.py: tool discovery, lint failures and the include rules. Linux only, run by
'python tools/quality.py test'."""

from __future__ import annotations

import json
import os
import stat
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import quality  # noqa: E402


def fake_tool(folder: Path, name: str, version: str, body: str = "exit 0") -> str:
    """A shell script that prints an LLVM version for --version and runs body otherwise."""
    path = folder / name
    path.write_text(f'#!/bin/sh\nif [ "$1" = --version ]; then echo "LLVM version {version}"; exit 0; fi\n{body}\n')
    path.chmod(path.stat().st_mode | stat.S_IEXEC)
    return str(path)


@unittest.skipIf(os.name == "nt", "the fake tools are shell scripts")
class Discovery(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.folder = Path(self.dir.name)

    def tearDown(self):
        self.dir.cleanup()

    def test_skips_another_version_for_the_pinned_one(self):
        first, second = self.folder / "a", self.folder / "b"
        first.mkdir()
        second.mkdir()
        fake_tool(first, "clang-format-18", "18.1.3")
        pinned = fake_tool(second, "clang-format", quality.LLVM_VERSION)
        env = {"PATH": f"{first}{os.pathsep}{second}"}
        with mock.patch.dict(os.environ, env, clear=True):
            self.assertEqual(quality.llvm_tool("clang-format", "QUALITY_CLANG_FORMAT"), pinned)

    def test_a_wrong_override_fails(self):
        wrong = fake_tool(self.folder, "clang-format", "18.1.3")
        with mock.patch.dict(os.environ, {"QUALITY_CLANG_FORMAT": wrong, "PATH": ""}, clear=True):
            with self.assertRaisesRegex(quality.Failure, "18.1.3"):
                quality.llvm_tool("clang-format", "QUALITY_CLANG_FORMAT")

    def test_no_pinned_tool_fails(self):
        fake_tool(self.folder, "clang-format", "17.0.6")
        with mock.patch.dict(os.environ, {"PATH": str(self.folder)}, clear=True):
            with self.assertRaisesRegex(quality.Failure, "17.0.6"):
                quality.llvm_tool("clang-format", "QUALITY_CLANG_FORMAT")

    def test_a_failed_clang_tidy_run_fails_lint(self):
        tidy = fake_tool(self.folder, "clang-tidy", quality.LLVM_VERSION, "echo 'bad config' >&2\nexit 1")
        source = "src/engine/BeatGrid.cpp"
        (self.folder / "compile_commands.json").write_text(
            json.dumps([{"directory": str(quality.ROOT), "file": source, "command": "c++ -c " + source}]))
        with mock.patch.dict(os.environ, {"QUALITY_CLANG_TIDY": tidy}):
            with self.assertRaisesRegex(quality.Failure, "1 failed run"):
                quality.run_lint(str(self.folder))


class Includes(unittest.TestCase):
    def problems(self, path: str, include: str) -> list[str]:
        return quality.include_problems(path, f"#include {include}\n")

    def test_an_allowed_include_passes(self):
        self.assertEqual(self.problems("src/engine/Engine.cpp", '"hal/Audio.h"'), [])
        self.assertEqual(self.problems("src/engine/Engine.cpp", "<vector>"), [])

    def test_a_module_in_angle_brackets_is_checked(self):
        self.assertTrue(self.problems("src/engine/Engine.cpp", "<app/Home.h>"))

    def test_a_relative_path_is_resolved(self):
        self.assertTrue(self.problems("src/engine/Engine.cpp", '"../gui/theme/Theme.h"'))
        self.assertEqual(self.problems("src/engine/Engine.cpp", '"./Takes.h"'), [])

    def test_a_roundabout_path_is_normalized(self):
        self.assertTrue(self.problems("src/engine/Engine.cpp", "<./app/Home.h>"))
        self.assertTrue(self.problems("src/engine/Engine.cpp", '"base/../app/Home.h"'))
        self.assertTrue(self.problems("src/gui/render/SoftRasterizer.cpp", '"hal/./Audio.h"'))
        self.assertTrue(self.problems("src/engine/Engine.cpp", '"./app/Home.h"'))
        self.assertTrue(self.problems("src/engine/Engine.cpp", '"./unistd.h"'))

    def test_a_single_forbidden_header(self):
        self.assertTrue(self.problems("src/gui/render/SoftRasterizer.cpp", '"hal/Audio.h"'))

    def test_os_headers_stay_in_the_os_layer(self):
        self.assertTrue(self.problems("src/engine/Engine.cpp", "<unistd.h>"))
        self.assertTrue(self.problems("src/gui/Gui.cpp", "<sys/mman.h>"))
        self.assertTrue(self.problems("src/engine/Engine.cpp", '"unistd.h"'))
        self.assertTrue(self.problems("src/engine/Engine.cpp", '"sys/mman.h"'))
        self.assertEqual(self.problems("src/base/os/linux/File.cpp", "<unistd.h>"), [])
        self.assertEqual(self.problems("src/platform/imx6/io/PanelLink.cpp", "<sys/ioctl.h>"), [])
        self.assertEqual(self.problems("src/app/FileWriter.cpp", "<unistd.h>"), [])


if __name__ == "__main__":
    unittest.main(verbosity=1)
