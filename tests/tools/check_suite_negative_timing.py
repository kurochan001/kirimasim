#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""run_suite_test.py gives --negative-timing-checks=on for :negative_timing: enabled (TEST_SUITE.md, "Header
items passed"): to the run only, before the test's file, and not to the parse; nothing without the item; and
any other value is a header problem, with kirimasim not run."""
import subprocess
import sys
import tempfile
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent.parent / "tools"
HEADER = (":name: t\n:description: d\n:tags: t\n:type: simulation\n:lrm: 1800-2023 31.9\n"
          ":oracle: spec\n:spec_check: ai\n:fourstate: no\n:nondeterministic: no\n:expected_stdout: ok\n")
OPTION = "--negative-timing-checks=on"


def judge(case: Path, item: str):
    """Runs the judge on a test with the extra header line item, against a
    kirimasim that records its arguments; returns the result and the calls."""
    test = case / "t.sv"
    test.write_text(f"/*\n{HEADER}{item}*/\nmodule top;\nendmodule\n", encoding="utf-8")
    log = case / "calls.txt"
    log.unlink(missing_ok=True)
    fake = case / "fake"
    fake.write_text(f"#!{sys.executable}\nimport sys\nwith open({str(log)!r}, 'a') as f:\n"
                    "    f.write(repr(sys.argv[1:]) + '\\n')\nif sys.argv[1] != 'parse':\n    print('ok')\n",
                    encoding="utf-8")
    fake.chmod(0o755)
    run = subprocess.run([sys.executable, str(TOOLS / "run_suite_test.py"), "--kirimasim", str(fake), str(test)],
                         capture_output=True, text=True, stdin=subprocess.DEVNULL)
    calls = [eval(line) for line in log.read_text().splitlines()] if log.exists() else []
    return run, calls, str(test.resolve())


def main() -> int:
    failures = []
    with tempfile.TemporaryDirectory() as directory:
        case = Path(directory)
        run, calls, test = judge(case, ":negative_timing: enabled\n")
        if run.returncode != 0:
            failures.append(f"enabled: the test does not pass: {run.stdout}{run.stderr}")
        if len(calls) != 2 or calls[0][0] != "parse":
            failures.append(f"enabled: not one parse and one run: {calls}")
        else:
            if OPTION in calls[0]:
                failures.append(f"enabled: the parse is given {OPTION}: {calls[0]}")
            if calls[1].count(OPTION) != 1:
                failures.append(f"enabled: the run is not given {OPTION} once: {calls[1]}")
            elif calls[1].index(OPTION) > calls[1].index(test):
                failures.append(f"enabled: {OPTION} comes after the test's file: {calls[1]}")
        run, calls, _ = judge(case, "")
        if run.returncode != 0 or len(calls) != 2:
            failures.append(f"none: the test does not pass: {run.stdout}{run.stderr}")
        if any(OPTION in call for call in calls):
            failures.append(f"none: {OPTION} given without the item: {calls}")
        run, calls, _ = judge(case, ":negative_timing: disabled\n")
        if run.returncode == 0 or ":negative_timing:" not in run.stdout + run.stderr:
            failures.append(f"disabled: not reported as a header problem: {run.stdout}{run.stderr}")
        if calls:
            failures.append(f"disabled: kirimasim was run: {calls}")
    for failure in failures:
        print("FAIL: " + failure, file=sys.stderr)
    if failures:
        return 1
    print("suite negative timing: the option for enabled, to the run only; nothing without it; other values rejected")
    return 0


if __name__ == "__main__":
    sys.exit(main())
