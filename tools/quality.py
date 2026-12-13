#!/usr/bin/env python3
"""Rephrase's code checks, the same on Windows and Linux.

    python tools/quality.py format         rewrite the C++ sources in the agreed style
    python tools/quality.py format-check   report the files that differ from it, write nothing
    python tools/quality.py deps           check the includes against the module boundaries
    python tools/quality.py lint [DIR]     run clang-tidy on the sources of a unit build (through WSL on Windows)
    python tools/quality.py test           run the host tests (through WSL on Windows)
    python tools/quality.py check          format-check, deps, lint and test

clang-format must be LLVM_VERSION. The tool is taken from QUALITY_CLANG_FORMAT (the executable) when set, else
from PATH as clang-format-18, then clang-format. A missing tool or another version fails with the path and version
found. clang-tidy is taken the same way, from QUALITY_CLANG_TIDY, then clang-tidy-18 and clang-tidy. lint reads the
compile database of a unit build, build/unit-armel-local by default: build first with scripts/build-unit.sh. The
sources are the tracked C and C++ files under src/ and tests/.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

LLVM_VERSION = "18.1.8"
ROOT = Path(__file__).resolve().parent.parent
SOURCE_DIRS = ("src", "tests")
SOURCE_SUFFIXES = (".c", ".cc", ".cpp", ".h", ".hpp")

# The modules under src/ and the modules each may include. A module always includes itself.
ALLOWED = {
    "base": set(),
    "hal": {"base"},
    "engine": {"base", "hal"},
    "midi": {"base", "hal"},
    "link": {"base"},
    "surface": {"hal"},
    "gui": {"base", "hal"},
    "app": {"base", "hal", "engine", "midi", "link", "surface", "gui"},
    "platform": {"base", "hal"},
}
# Single headers a module may not include though their module is allowed: (module, header, why)
FORBIDDEN = [
    ("gui", "hal/Audio.h", "the GUI does not call the codecs"),
]
INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.MULTILINE)


class Failure(Exception):
    pass


def tracked_sources() -> list[str]:
    out = subprocess.run(["git", "ls-files", "--", *SOURCE_DIRS], cwd=ROOT, check=True, capture_output=True,
                         text=True).stdout
    return [f for f in out.splitlines() if f.endswith(SOURCE_SUFFIXES)]


def llvm_tool(name: str, variable: str) -> str:
    chosen = os.environ.get(variable)
    candidates = [chosen] if chosen else [shutil.which(f"{name}-18"), shutil.which(name)]
    found = [c for c in candidates if c]
    if not found:
        raise Failure(f"{name} {LLVM_VERSION} not found: set {variable} to its executable")
    tool = found[0]
    try:
        version = subprocess.run([tool, "--version"], check=True, capture_output=True, text=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError) as e:
        raise Failure(f"{tool} does not run: {e}") from e
    if not re.search(rf"\bversion {re.escape(LLVM_VERSION)}\b", version):
        raise Failure(f"{tool} is '{' '.join(version.split())}', not {name} {LLVM_VERSION}: set {variable}")
    return tool


def clang_format() -> str:
    return llvm_tool("clang-format", "QUALITY_CLANG_FORMAT")


def in_wsl(command: str) -> list[str]:
    """The command line that runs command in WSL, from the repository's root. QUALITY_CLANG_TIDY goes along."""
    if not shutil.which("wsl"):
        raise Failure("this check needs WSL on Windows")
    os.environ["WSLENV"] = ":".join(filter(None, [os.environ.get("WSLENV"), "QUALITY_CLANG_TIDY"]))
    return ["wsl", "-e", "sh", "-c", f'cd "$(wslpath -a \'{ROOT.as_posix()}\')" && {command}']


def batches(files: list[str], size: int = 40):
    for i in range(0, len(files), size):
        yield files[i:i + size]


def run_format(check_only: bool) -> None:
    tool = clang_format()
    files = tracked_sources()
    flags = ["--dry-run", "--Werror"] if check_only else ["-i"]
    failed = False
    for batch in batches(files):
        r = subprocess.run([tool, "--style=file", *flags, *batch], cwd=ROOT, capture_output=True, text=True)
        if r.returncode != 0:
            failed = True
            sys.stderr.write(r.stderr)
    if failed:
        raise Failure("formatting differs: run 'python tools/quality.py format'" if check_only else "clang-format failed")
    print(f"format{'-check' if check_only else ''}: {len(files)} files, {tool}")


def module_of(path: str) -> str | None:
    parts = Path(path).parts
    return parts[1] if len(parts) > 2 and parts[0] == "src" else None


def run_deps() -> None:
    problems = []
    for path in tracked_sources():
        module = module_of(path)
        if module is None:
            continue
        if module not in ALLOWED:
            problems.append(f"{path}: module '{module}' has no boundary rule in tools/quality.py")
            continue
        text = (ROOT / path).read_text(encoding="utf-8", errors="replace")
        for m in INCLUDE.finditer(text):
            header = m.group(1)
            line = text.count("\n", 0, m.start()) + 1
            target = header.split("/", 1)[0] if "/" in header else None
            if target in ALLOWED and target != module and target not in ALLOWED[module]:
                problems.append(f"{path}:{line}: {module} may not include {header}")
            for who, forbidden, why in FORBIDDEN:
                if module == who and header == forbidden:
                    problems.append(f"{path}:{line}: {header}, {why}")
    for p in problems:
        print(p, file=sys.stderr)
    if problems:
        raise Failure(f"{len(problems)} include(s) cross a module boundary")
    print("deps: the includes keep to the module boundaries")


def run_lint(build_dir: str) -> None:
    if os.name == "nt":
        if subprocess.run(in_wsl(f"python3 tools/quality.py lint '{build_dir}'"), cwd=ROOT).returncode != 0:
            raise Failure("lint failed")
        return
    tool = llvm_tool("clang-tidy", "QUALITY_CLANG_TIDY")
    database = ROOT / build_dir / "compile_commands.json"
    if not database.is_file():
        raise Failure(f"{database} not found: build first with scripts/build-unit.sh")
    tracked = {(ROOT / f).resolve() for f in tracked_sources()}
    files = sorted({str(Path(e["directory"], e["file"]).resolve()) for e in json.loads(database.read_text())
                    if Path(e["directory"], e["file"]).resolve() in tracked})
    if not files:
        raise Failure(f"{database} names none of the tracked sources")

    def tidy(path: str) -> str:
        r = subprocess.run([tool, "-p", str(ROOT / build_dir), "--quiet", path], cwd=ROOT, capture_output=True,
                           text=True)
        return r.stdout

    findings: set[str] = set()
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        for out in pool.map(tidy, files):
            findings.update(line for line in out.splitlines() if re.search(r": (warning|error): ", line))
    root = str(ROOT) + "/"
    for line in sorted(findings):
        print(line.replace(root, ""), file=sys.stderr)
    if findings:
        raise Failure(f"clang-tidy: {len(findings)} finding(s) in {len(files)} files")
    print(f"lint: {len(files)} files, {tool}")


def run_tests() -> None:
    script = "sh scripts/host-tests.sh"
    if os.name == "nt":
        cmd = in_wsl(script)
    else:
        cmd = ["sh", "-c", script]
    if subprocess.run(cmd, cwd=ROOT).returncode != 0:
        raise Failure("host tests failed")
    print("test: host tests passed")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=["format", "format-check", "deps", "lint", "test", "check"])
    parser.add_argument("build_dir", nargs="?", default="build/unit-armel-local",
                        help="lint: the unit build whose compile database to read")
    args = parser.parse_args()
    steps = {
        "format": [lambda: run_format(False)],
        "format-check": [lambda: run_format(True)],
        "deps": [run_deps],
        "lint": [lambda: run_lint(args.build_dir)],
        "test": [run_tests],
        "check": [lambda: run_format(True), run_deps, lambda: run_lint(args.build_dir), run_tests],
    }[args.command]
    failures = []
    for step in steps:
        try:
            step()
        except Failure as e:
            failures.append(str(e))
            print(f"FAILED: {e}", file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
