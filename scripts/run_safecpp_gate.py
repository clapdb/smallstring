#!/usr/bin/env python3
"""Mandatory safecpp static-analysis gate for smallstring.

Runs two mandatory static gates over all unit and regression translation units
recorded in a Clang compile_commands.json:

1. Lifetime & definite-initialization gate via `safecpp check --checks cfg,init`.
2. Integer arithmetic / overflow / sign / address / cast-style gate via `safecpp_plugin.so`:
   - safecpp-integer-arithmetic
   - safecpp-overflow-result
   - safecpp-mixed-sign-compare
   - safecpp-address-addition
   - safecpp-u64-to-i64
   - safecpp-explicit-cast-style

Any finding in smallstring's `include/` directory (or any compilation/plugin
failure) fails the gate with a non-zero exit code.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys

ARITHMETIC_PLUGINS = (
    "safecpp-integer-arithmetic",
    "safecpp-overflow-result",
    "safecpp-mixed-sign-compare",
    "safecpp-address-addition",
    "safecpp-u64-to-i64",
    "safecpp-explicit-cast-style",
)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Run mandatory safecpp gates on smallstring.")
    parser.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parent.parent)
    parser.add_argument("--build-dir", type=Path, required=True, help="CMake build dir with compile_commands.json")
    parser.add_argument("--safecpp-dir", type=Path, required=True, help="Path to rutlang-ai/safecpp checkout")
    parser.add_argument("--plugin", type=Path, required=True, help="Path to built safecpp_plugin.so")
    parser.add_argument("--clang", default="clang++", help="Clang++ executable matching the plugin")
    parser.add_argument("-j", "--jobs", type=int, default=min(os.cpu_count() or 1, 8))
    return parser.parse_args()


def target_sources(repo_root: Path) -> list[Path]:
    unit_files = sorted((repo_root / "unit").glob("*.cpp"))
    reg_file = repo_root / "regression" / "string_test.cc"
    sources = [*unit_files]
    if reg_file.exists():
        sources.append(reg_file)
    if not sources:
        raise RuntimeError(f"No test sources found under {repo_root}")
    return sources


def load_compile_entries(build_dir: Path, wanted: set[Path]) -> list[tuple[Path, Path, list[str]]]:
    db_path = build_dir / "compile_commands.json"
    if not db_path.exists():
        raise RuntimeError(f"Missing compile_commands.json at {db_path}")
    raw = json.loads(db_path.read_text(encoding="utf-8"))
    by_file: dict[Path, tuple[Path, list[str]]] = {}
    for entry in raw:
        src = Path(entry["file"]).resolve()
        if src not in wanted:
            continue
        cwd = Path(entry["directory"]).resolve()
        if "arguments" in entry:
            argv = list(entry["arguments"])
        else:
            argv = shlex.split(entry["command"])
        by_file[src] = (cwd, argv)
    missing = sorted(wanted - set(by_file))
    if missing:
        raise RuntimeError(f"Missing compile_commands.json entries for: {[str(p) for p in missing]}")
    return [(src, by_file[src][0], by_file[src][1]) for src in sorted(wanted)]


def build_syntax_cmd(clang: str, plugin: Path, safecpp_include: Path, argv: list[str]) -> list[str]:
    flags: list[str] = []
    i = 1
    while i < len(argv):
        tok = argv[i]
        if tok in ("-o", "-MF", "-MT", "-MQ"):
            i += 2
            continue
        if tok in ("-c", "-MD", "-MMD", "-Werror"):
            i += 1
            continue
        if tok.startswith("-Werror="):
            i += 1
            continue
        if tok == "-I" and i + 1 < len(argv):
            if Path(argv[i + 1]).resolve() == safecpp_include:
                flags.extend(["-isystem", str(safecpp_include)])
            else:
                flags.extend(["-I", argv[i + 1]])
            i += 2
            continue
        if tok.startswith("-I") and Path(tok[2:]).resolve() == safecpp_include:
            # Treat safecpp's own headers as system headers so we only audit smallstring.
            flags.extend(["-isystem", str(safecpp_include)])
            i += 1
            continue
        flags.append(tok)
        i += 1

    cmd = [clang, "-fsyntax-only", *flags, "-Xclang", "-load", "-Xclang", str(plugin)]
    for plugin_name in ARITHMETIC_PLUGINS:
        cmd.extend(["-Xclang", "-add-plugin", "-Xclang", plugin_name])
    return cmd


def run_lifetime_gate(args: argparse.Namespace, sources: list[Path]) -> int:
    safecpp_cli = args.safecpp_dir / "scripts" / "safecpp"
    cmd = [
        str(safecpp_cli),
        "check",
        "--checks",
        "cfg,init",
        "--plugin",
        str(args.plugin),
        "--clang",
        args.clang,
        "-j",
        str(args.jobs),
        "-p",
        str(args.build_dir),
        *[str(p) for p in sources],
    ]
    print(f"[safecpp-gate] Running lifetime + init check on {len(sources)} TUs...", flush=True)
    proc = subprocess.run(cmd, check=False)
    return proc.returncode


def run_arithmetic_gate(args: argparse.Namespace, sources: list[Path]) -> int:
    include_prefix = str((args.repo_root / "include").resolve()) + os.sep
    safecpp_include = (args.safecpp_dir / "include").resolve()
    entries = load_compile_entries(args.build_dir.resolve(), {p.resolve() for p in sources})

    print(
        f"[safecpp-gate] Running static analysis plugins ({', '.join(ARITHMETIC_PLUGINS)}) "
        f"on {len(entries)} TUs...",
        flush=True,
    )

    def check_one(item: tuple[Path, Path, list[str]]) -> tuple[Path, int, list[str], list[str]]:
        src, cwd, argv = item
        cmd = build_syntax_cmd(args.clang, args.plugin.resolve(), safecpp_include, argv)
        proc = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, check=False)
        findings: list[str] = []
        errors: list[str] = []
        for line in proc.stderr.splitlines():
            if include_prefix in line and ("warning:" in line or "error:" in line):
                findings.append(line)
            elif ": error:" in line or "error: unable to load plugin" in line:
                errors.append(line)
        return src, proc.returncode, findings, errors

    all_findings: set[str] = set()
    all_errors: list[str] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for src, rc, findings, errors in pool.map(check_one, entries):
            all_findings.update(findings)
            if rc != 0 or errors:
                all_errors.append(f"{src}: exit={rc}")
                all_errors.extend(errors)

    if all_errors:
        print("[safecpp-gate] Compilation/plugin errors:", file=sys.stderr)
        for line in all_errors[:40]:
            print(f"  {line}", file=sys.stderr)
        return 1

    if all_findings:
        print(
            f"[safecpp-gate] FAILED: {len(all_findings)} static plugin finding(s) in include/:",
            file=sys.stderr,
        )
        for line in sorted(all_findings):
            print(f"  {line}", file=sys.stderr)
        return 1

    print(
        f"[safecpp-gate] PASS: {len(entries)} TUs checked, 0 header findings "
        f"[{', '.join(ARITHMETIC_PLUGINS)}]",
        flush=True,
    )
    return 0


def main() -> int:
    args = parse_args()
    sources = target_sources(args.repo_root.resolve())
    rc1 = run_lifetime_gate(args, sources)
    rc2 = run_arithmetic_gate(args, sources)
    return 0 if (rc1 == 0 and rc2 == 0) else 1


if __name__ == "__main__":
    raise SystemExit(main())
