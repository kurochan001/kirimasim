#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""tools/uvm_workload_timing.py against a stand-in for kirimasim: the pin
check, the outcome checks, the order of conditions and builds, a refused
save, the exploratory label, the scrubbing of paths and the unit of the
peak RSS (P7 W1)."""

import importlib.util
import io
import json
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("uvm_workload_timing",
                                              ROOT / "tools/uvm_workload_timing.py")
timing = importlib.util.module_from_spec(spec)
spec.loader.exec_module(timing)

# The stand-in: a run prints a UVM report summary and scoreboard lines, and
# writes the result file; its configuration says what to get wrong.
STANDIN = r'''
import json, sys
config = json.load(open(CONFIG))
args = sys.argv[1:]
with open(config["log"], "a") as log:
    log.write(json.dumps([config["name"]] + args) + "\n")
if args == ["--version"]:
    print("kirimasim 0.0.0 (commit " + config["name"] + "), built with a stand-in")
    sys.exit(0)
if args[0] == "parse":
    sys.exit(0)
if "--dump-sir=0" in args:
    print("design text")
    sys.exit(0)
if "--dump-sir=1" in args:
    if config["refuse_save"]:
        print("kirimasim: error: design cannot be represented in SIR format 1", file=sys.stderr)
        sys.exit(2)
    print("saved design")
    sys.exit(0)
test = next(a.split("=", 1)[1] for a in args if a.startswith("+UVM_TESTNAME="))
result = next(a.split("=", 1)[1] for a in args if a.startswith("--result="))
passed = {"Base": 0, "Fd8": 5}[test]
errors = config["errors"].get(test, 1 if test == "Base" else 0)
print("[Board] passed:%d" % passed)
print("UVM_WARNING :    2")
print("UVM_ERROR :    %d" % errors)
print("UVM_FATAL :    0")
if "--stats=json" in args:
    print(json.dumps({"sched": {"time_slots": 7}}))
end = {"Base": "100 ns", "Fd8": "2210 ns"}[test]
json.dump({"end": {"reason": "finish", "time": {"text": end}}}, open(result, "w"))
'''


def git_repo(path: Path) -> str:
    path.mkdir(parents=True)
    (path / "README").write_text("stand-in\n")
    # No maintenance left running, which would write while the directory is removed.
    run = lambda *a: subprocess.run(["git", "-c", "maintenance.auto=false", "-C", str(path)] + list(a),
                                    check=True, capture_output=True, text=True)
    run("init", "-q")
    run("add", "README")
    run("-c", "user.name=test", "-c", "user.email=stand-in",
        "commit", "-q", "-m", "stand-in")
    return run("rev-parse", "HEAD").stdout.strip()


class Fixture:
    def __init__(self, root: Path) -> None:
        self.root = root
        self.log = root / "log.jsonl"
        self.workload, self.uvm = root / "workload dir", root / "uvm dir"
        commit = git_repo(self.workload)
        uvm_commit = git_repo(self.uvm)
        (self.workload / "sim").mkdir()
        (self.uvm / "src").mkdir()
        self.manifest = root / "standin.json"
        self.write_manifest(commit, uvm_commit)
        self.out = root / "out"

    def write_manifest(self, commit: str, uvm_commit: str) -> None:
        tests = {"Base": {"exit_code": 0, "end": "100 ns", "transfers": 0,
                          "report": {"UVM_ERROR": 1, "UVM_FATAL": 0},
                          "lines": [{"contains": "passed:0", "count": 1}]},
                 "Fd8": {"exit_code": 0, "end": "2210 ns", "transfers": 5,
                         "report": {"UVM_WARNING": 2, "UVM_ERROR": 0, "UVM_FATAL": 0},
                         "lines": [{"contains": "passed:5", "count": 1}]}}
        self.manifest.write_text(json.dumps({
            "name": "standin",
            "workload": {"repository": "stand-in", "commit": commit, "licence": "none"},
            "uvm": {"repository": "stand-in", "tag": "0", "commit": uvm_commit,
                    "defines": ["UVM_NO_DPI"]},
            "run_directory": "sim", "sources": ["-f", "list.f"],
            "elaboration_options": ["--compat=vcs"], "run_options": ["--seed=0"],
            "base_test": "Base", "tests": tests}))

    def standin(self, name: str, refuse_save: bool, errors: dict | None = None) -> Path:
        config = self.root / (name + ".json")
        config.write_text(json.dumps({"name": name, "log": str(self.log),
                                      "refuse_save": refuse_save, "errors": errors or {}}))
        exe = self.root / name
        exe.write_text("#!" + sys.executable + "\nCONFIG = " + repr(str(config)) + STANDIN)
        exe.chmod(0o755)
        return exe

    def main(self, *args: str) -> int:
        with redirect_stdout(io.StringIO()):
            return timing.main(["--manifest", str(self.manifest), "--workload",
                                str(self.workload), "--uvm", str(self.uvm),
                                "--out", str(self.out)] + list(args))

    def record(self) -> dict:
        return json.loads((self.out / "results.json").read_text())

    def calls(self) -> list[list[str]]:
        return [json.loads(x) for x in self.log.read_text().splitlines()]


def condition(call: list[str]) -> str:
    args = call[1:]
    if args[0] == "parse":
        return "parse"
    if "--dump-sir=0" in args:
        return "lower"
    if "--dump-sir=1" in args:
        return "save"
    test = next(a.split("=", 1)[1] for a in args if a.startswith("+UVM_TESTNAME="))
    return ("saved/" if any(a.startswith("--load-sir=") for a in args) else "source/") + test


class TimingTests(unittest.TestCase):
    def setUp(self) -> None:
        self.dir = tempfile.TemporaryDirectory()
        self.fx = Fixture(Path(self.dir.name).resolve())
        self.load = timing.load_average
        timing.load_average = lambda: 0.0

    def tearDown(self) -> None:
        timing.load_average = self.load
        self.dir.cleanup()

    def test_compare_alternates_conditions_and_builds(self) -> None:
        a = self.fx.standin("A", refuse_save=True)
        b = self.fx.standin("B", refuse_save=False)
        self.assertEqual(self.fx.main("--kirimasim", str(a), "--compare", str(b),
                                      "--runs", "2"), 0)
        calls = [c for c in self.fx.calls() if c[1:] != ["--version"]]
        # The untimed pass: every condition, A first; A has no saved runs.
        conds = ["parse", "lower", "source/Base", "source/Fd8", "save",
                 "saved/Base", "saved/Fd8"]
        warm = [["A", "B"] if c[:5] != "saved" else ["B"] for c in conds]
        n = sum(len(w) for w in warm)
        self.assertEqual([(c[0], condition(c)) for c in calls[:n]],
                         [(b_, c) for c, w in zip(conds, warm) for b_ in w])
        self.assertTrue(all("--stats=json" in c for c in calls[:n]
                            if condition(c).startswith("source/")))
        # Run 1 goes forward and run 2 backward; the first build alternates.
        timed = [(c[0], condition(c)) for c in calls[n:]]
        run1, run2 = timed[:n], timed[n:]
        self.assertEqual([c for b_, c in run1][::2][:2], ["parse", "lower"])
        self.assertEqual([c for b_, c in run2][0], "saved/Fd8")
        self.assertEqual([b_ for b_, c in run1[:4]], ["A", "B", "B", "A"])
        self.assertFalse(any("--stats=json" in c for c in calls[n:]))
        rec = self.fx.record()
        self.assertIn("A", rec["save_refused"])
        self.assertNotIn("A:saved/Base", rec["medians"])
        self.assertEqual(rec["medians"]["B:saved/Fd8"]["runs"], 2)
        self.assertEqual(rec["per_transfer"]["A"]["basis"], "source")
        self.assertEqual(rec["per_transfer"]["B"]["basis"], "saved")
        self.assertIn("Fd8", rec["per_transfer"]["B"]["tests"])
        self.assertIn("source/Fd8", rec["ratios"])
        self.assertEqual(rec["stats"]["A:Fd8"], {"sched": {"time_slots": 7}})
        self.assertFalse(rec["exploratory"])
        self.assertEqual(rec["failures"], [])
        text = (self.fx.out / "results.json").read_text()
        for path in (self.fx.root, self.fx.workload, self.fx.uvm):
            self.assertNotIn(str(path), text)
        self.assertEqual(rec["commands"]["A:parse"][0], "<kirimasim A>")
        self.assertIn("<uvm>/src/uvm_pkg.sv", rec["commands"]["A:parse"])

    def test_a_wrong_outcome_is_left_out_and_fails(self) -> None:
        a = self.fx.standin("A", refuse_save=True, errors={"Fd8": 1})
        self.assertEqual(self.fx.main("--kirimasim", str(a), "--runs", "2"), 1)
        rec = self.fx.record()
        self.assertNotIn("A:source/Fd8", rec["medians"])
        self.assertEqual(rec["medians"]["A:source/Base"]["runs"], 2)
        wrong = [f for f in rec["failures"] if f["test"] == "Fd8"]
        self.assertEqual(len(wrong), 3)  # the untimed run and both timed runs
        self.assertIn("UVM_ERROR 1, expected 0", wrong[0]["wrong"])

    def test_a_clone_at_another_commit_stops(self) -> None:
        a = self.fx.standin("A", refuse_save=True)
        self.fx.write_manifest("0" * 40, "1" * 40)
        self.assertEqual(self.fx.main("--kirimasim", str(a)), 2)
        self.assertFalse(self.fx.log.exists())
        self.assertFalse((self.fx.out / "results.json").exists())

    def test_load_above_half_the_cpus_is_exploratory(self) -> None:
        a = self.fx.standin("A", refuse_save=True)
        timing.load_average = lambda: 10_000.0
        self.assertEqual(self.fx.main("--kirimasim", str(a), "--runs", "1",
                                      "--only", "Base"), 0)
        self.assertTrue(self.fx.record()["exploratory"])

    def test_peak_rss_unit(self) -> None:
        self.assertEqual(timing.peak_mib(2048, "Linux"), 2.0)
        self.assertEqual(timing.peak_mib(3 << 20, "Darwin"), 3.0)

    def test_outcome_checks(self) -> None:
        spec = {"exit_code": 0, "end": "5 ns", "report": {"UVM_ERROR": 0},
                "lines": [{"contains": "ok", "count": 2}]}
        out = "ok\nUVM_ERROR :    3\nUVM_ERROR :    0\nok\n"
        good = {"end": {"time": {"text": "5 ns"}}}
        self.assertEqual(timing.check_outcome(spec, out, good, 0), [])
        self.assertEqual(len(timing.check_outcome(spec, out, None, 1)), 2)
        self.assertEqual(timing.check_outcome(spec, "ok\n", good, 0),
                         ["UVM_ERROR None, expected 0", "1 lines with 'ok', expected 2"])


if __name__ == "__main__":
    unittest.main()
