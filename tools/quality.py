#!/usr/bin/env python3
"""Rephrase's code checks, the same on Windows and Linux.

    python tools/quality.py format         rewrite the C++ sources in the agreed style
    python tools/quality.py format-check   report the files that differ from it, write nothing
    python tools/quality.py deps           check the includes against the module boundaries
    python tools/quality.py lint [DIR]     run clang-tidy on the sources of a unit build (through WSL on Windows)
    python tools/quality.py test           run the host tests (through WSL on Windows)
    python tools/quality.py check          format-check, deps, lint and test

clang-format must be LLVM_VERSION. QUALITY_CLANG_FORMAT names the executable, and another version there fails.
Without it, every clang-format-18 and clang-format on PATH is tried until one has that version. A missing tool or
no matching version fails with the paths and versions found. clang-tidy is found the same way, with
QUALITY_CLANG_TIDY. lint reads the compile database of a unit build, build/unit-armel-local by default: build
first with scripts/build-unit.sh. The sources are the tracked C and C++ files under src/ and tests/.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import posixpath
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
# System headers of the OS. Only the OS layer and the platform include them.
OS_HEADER = re.compile(r"^(?:(?:unistd|fcntl|dlfcn|pthread|poll|termios|sched|signal|dirent|ifaddrs|netdb)\.h"
                       r"|(?:sys|alsa|linux|arpa|netinet|net|sound)/)")
OS_LAYERS = ("src/base/os/", "src/platform/")
# OS headers outside the OS layer that are still to move behind base/os: (file, header)
OS_KNOWN = {
    ("src/app/FileWriter.cpp", "unistd.h"),
    ("src/app/SystemMeter.cpp", "dirent.h"),
    ("src/app/SystemMeter.cpp", "unistd.h"),
    ("src/link/Nfs.cpp", "poll.h"),
}
INCLUDE = re.compile(r'^\s*#\s*include\s*(["<])([^">]+)[">]', re.MULTILINE)


class Failure(Exception):
    pass


def tracked_sources() -> list[str]:
    out = subprocess.run(["git", "ls-files", "--", *SOURCE_DIRS], cwd=ROOT, check=True, capture_output=True,
                         text=True).stdout
    return [f for f in out.splitlines() if f.endswith(SOURCE_SUFFIXES)]


def tool_version(tool: str) -> str:
    """The version line of an LLVM tool, or why it does not run."""
    try:
        out = subprocess.run([tool, "--version"], check=True, capture_output=True, text=True).stdout
    except (OSError, subprocess.CalledProcessError) as e:
        return f"does not run: {e}"
    return " ".join(out.split())


def is_pinned(version: str) -> bool:
    return re.search(rf"\bversion {re.escape(LLVM_VERSION)}\b", version) is not None


def on_path(names: list[str]) -> list[str]:
    """The executables with one of these names on PATH, folder by folder, and the names in order in each."""
    suffixes = os.environ.get("PATHEXT", ".EXE").lower().split(os.pathsep) if os.name == "nt" else [""]
    found = []
    for folder in filter(None, os.environ.get("PATH", "").split(os.pathsep)):
        for name in names:
            for suffix in suffixes:
                tool = os.path.join(folder, name + suffix)
                if os.path.isfile(tool) and os.access(tool, os.X_OK) and tool not in found:
                    found.append(tool)
    return found


def llvm_tool(name: str, variable: str) -> str:
    chosen = os.environ.get(variable)
    if chosen:
        version = tool_version(chosen)
        if not is_pinned(version):
            raise Failure(f"{chosen} is '{version}', not {name} {LLVM_VERSION}: fix {variable}")
        return chosen
    tried = []
    for tool in on_path([f"{name}-18", name]):
        version = tool_version(tool)
        if is_pinned(version):
            return tool
        tried.append(f"{tool} is '{version}'")
    seen = ". ".join(tried) if tried else "none on PATH"
    raise Failure(f"{name} {LLVM_VERSION} not found ({seen}): set {variable} to its executable")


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
    print(f"format{'-check' if check_only else ''}: {len(files)} files, {tool} {LLVM_VERSION}")


def module_of(path: str) -> str | None:
    parts = Path(path).parts
    return parts[1] if len(parts) > 2 and parts[0] == "src" else None


def project_header(path: str, header: str, quoted: bool) -> str:
    """The header as a normal path under src/. A quoted one that is next to the including file is taken from
    there, as the compiler does. Any other is taken from the include folders."""
    if quoted:
        beside = posixpath.normpath(posixpath.join(posixpath.dirname(path), header))
        if (ROOT / beside).is_file():
            return beside[len("src/"):] if beside.startswith("src/") else beside
    return posixpath.normpath(header)


def include_problems(path: str, text: str) -> list[str]:
    """The includes of one source under src/ that cross a boundary."""
    module = module_of(path)
    if module is None:
        return []
    if module not in ALLOWED:
        return [f"{path}: module '{module}' has no boundary rule in tools/quality.py"]
    problems = []
    for m in INCLUDE.finditer(text):
        header = project_header(path, m.group(2), m.group(1) == '"')
        line = text.count("\n", 0, m.start()) + 1
        target = header.split("/", 1)[0] if "/" in header else None
        if target in ALLOWED and target != module and target not in ALLOWED[module]:
            problems.append(f"{path}:{line}: {module} may not include {header}")
        for who, forbidden, why in FORBIDDEN:
            if module == who and header == forbidden:
                problems.append(f"{path}:{line}: {header}, {why}")
        if OS_HEADER.match(header) and not path.startswith(OS_LAYERS) and (path, header) not in OS_KNOWN:
            problems.append(f"{path}:{line}: {header} belongs behind base/os or in the platform")
    return problems


def run_deps() -> None:
    problems = []
    for path in tracked_sources():
        if module_of(path) is not None:
            problems += include_problems(path, (ROOT / path).read_text(encoding="utf-8", errors="replace"))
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

    def tidy(path: str) -> subprocess.CompletedProcess:
        return subprocess.run([tool, "-p", str(ROOT / build_dir), "--quiet", path], cwd=ROOT, capture_output=True,
                              text=True)

    root = str(ROOT) + "/"
    findings: set[str] = set()
    broken = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        for path, r in zip(files, pool.map(tidy, files)):
            findings.update(line for line in r.stdout.splitlines() if re.search(r": (warning|error): ", line))
            if r.returncode != 0:
                errors = [line for line in r.stderr.splitlines() if line.strip()][-5:]
                broken.append(f"{path.replace(root, '')}: clang-tidy exited {r.returncode}\n  " +
                              "\n  ".join(errors or ["(no message)"]))
    for line in sorted(findings):
        print(line.replace(root, ""), file=sys.stderr)
    for b in broken:
        print(b, file=sys.stderr)
    if findings or broken:
        raise Failure(f"clang-tidy: {len(findings)} finding(s), {len(broken)} failed run(s) in {len(files)} files")
    print(f"lint: {len(files)} files, {tool} {LLVM_VERSION}")


def run_tests() -> None:
    script = "sh scripts/host-tests.sh && python3 tools/quality_test.py"
    if os.name == "nt":
        cmd = in_wsl(script)
    else:
        cmd = ["sh", "-c", script]
    if subprocess.run(cmd, cwd=ROOT).returncode != 0:
        raise Failure("host tests failed")
    print("test: host tests and tool tests passed")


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
