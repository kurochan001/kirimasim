#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Records the profile that a release build is optimized with.

Runs an executable built with -DKIRIMASIM_PROFILE_GENERATE=ON and merges what
its runs recorded into one file for -DKIRIMASIM_PROFILE_USE=<file>
(docs/notes/release-pgo-proposal.md). The designs are those of bench/, on both
tiers, and every 40th simulation test of tests/suite, so that the recording
needs nothing outside the repository. A run that fails stops it: the profile
of a wrong run would steer the build toward the wrong code.

--check only compares the table below with bench/, which CTest does in every
build, so that a design added there without a count is found before a release.
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from suite_header import read_header

ROOT = Path(__file__).resolve().parent.parent
STEP = 40  # one simulation test in STEP of the suite
TIMEOUT = 300

# Iterations of each design on the VM; native code runs twice as many. Each
# run takes well under a second, and most of it is simulation.
COUNTS = {
    "casez_struct": 80_000,
    "comb_chain": 50_000,
    "dyn_queue": 65_000,
    "fork_join": 65_000,
    "func_call": 25_000,
    "gate_udp": 6_500,
    "mem_rw": 65_000,
    "nba_burst": 8_000,
    "nba_shift": 16_000,
    "proc_wait": 16_000,
    "string_fmt": 8_000,
    "wide_arith": 25_000,
}


def check_table() -> list[str]:
    """The differences between COUNTS and the designs of bench/."""
    designs = {p.stem for p in (ROOT / "bench").glob("*.sv")}
    return ([f"bench/{name}.sv has no count in COUNTS" for name in sorted(designs - set(COUNTS))]
            + [f"COUNTS names bench/{name}.sv, which is missing"
               for name in sorted(set(COUNTS) - designs)])


def suite_tests() -> list[Path]:
    """Every STEP-th file of the suite, without those that do not simulate."""
    chosen = []
    for path in sorted((ROOT / "tests" / "suite").rglob("*.sv"))[::STEP]:
        meta, _ = read_header(path, external=False)
        if "simulation" in meta.get("type", "").split() and "should_fail_because" not in meta:
            chosen.append(path)
    return chosen


def profile_tool() -> str:
    """llvm-profdata of the compiler in use; Xcode's is found by xcrun."""
    if sys.platform == "darwin":
        found = subprocess.run(["xcrun", "--find", "llvm-profdata"], capture_output=True, text=True)
        if found.returncode == 0:
            return found.stdout.strip()
    return shutil.which("llvm-profdata") or sys.exit("record_profile: llvm-profdata not found")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true",
                    help="only compare the table of designs with bench/")
    ap.add_argument("--kirimasim", type=Path,
                    help="the executable built with -DKIRIMASIM_PROFILE_GENERATE=ON")
    ap.add_argument("--output", type=Path, help="the profile to write")
    ap.add_argument("--llvm-profdata", help="the tool that merges the records")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 1)
    args = ap.parse_args()

    problems = check_table()
    for problem in problems:
        print(f"record_profile: {problem}", file=sys.stderr)
    if problems:
        return 1
    if args.check:
        print(f"record_profile: OK ({len(COUNTS)} designs)")
        return 0
    if args.kirimasim is None or args.output is None:
        ap.error("--kirimasim and --output are needed")
    exe = args.kirimasim.resolve()

    with tempfile.TemporaryDirectory(prefix="kirimasim-profile-") as temporary:
        work = Path(temporary)
        runs = []
        for name, count in COUNTS.items():
            design = ROOT / "bench" / f"{name}.sv"
            runs.append((f"{name} vm", [exe, "--tier=vm", design, f"+n={count}"]))
            runs.append((f"{name} native", [exe, "--tier=native", f"--cache-dir={work / 'cache'}",
                                            design, f"+n={2 * count}"]))
        tests = suite_tests()
        for test in tests:
            runs.append((str(test.relative_to(ROOT)),
                         [sys.executable, ROOT / "tools" / "run_suite_test.py",
                          "--exit-unwritten=zero", f"--kirimasim={exe}", test]))

        # %m: processes of one executable add to a pool of files, under a lock.
        environment = dict(os.environ, LLVM_PROFILE_FILE=str(work / "run-%8m.profraw"))

        def run(item):
            name, command = item
            try:
                done = subprocess.run(list(map(str, command)), cwd=work, env=environment,
                                      stdin=subprocess.DEVNULL, capture_output=True, text=True,
                                      errors="replace", timeout=TIMEOUT)
            except subprocess.TimeoutExpired:
                return f"{name}: no end within {TIMEOUT} s"
            if done.returncode != 0:
                return f"{name}: exit code {done.returncode}\n{done.stderr[-2000:]}"
            return None

        with ThreadPoolExecutor(args.jobs) as pool:
            failures = [f for f in pool.map(run, runs) if f]
        for failure in failures:
            print(f"record_profile: {failure}", file=sys.stderr)
        if failures:
            return 1
        records = sorted(work.glob("run-*.profraw"))
        if not records:
            print("record_profile: no record; was the executable built with "
                  "-DKIRIMASIM_PROFILE_GENERATE=ON?", file=sys.stderr)
            return 1
        args.output.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run([args.llvm_profdata or profile_tool(), "merge", "-o",
                        str(args.output), *map(str, records)], check=True)
    print(f"record_profile: {2 * len(COUNTS)} runs of bench/ and {len(tests)} tests "
          f"recorded in {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
