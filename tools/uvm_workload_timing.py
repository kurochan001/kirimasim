#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Times a UVM workload on kirimasim by stage (P7 W1, approved 2026-12-12;
docs/notes/p7-uvm-timing-tool-proposal.md).

A manifest under bench/uvm/ names the workload, its pinned commit, the UVM
library and its pinned commit, the commands, and each test with its expected
outcome. The person running the tool clones both at those commits; the tool
fetches nothing, and stops with exit code 2 when `git rev-parse HEAD` of a
clone differs from the manifest.

The conditions, each one process run from the manifest's run directory:
  parse          kirimasim parse: slang alone
  lower          --dump-sir=0 to a file: slang, lowering, the verifier and the
                 island tables
  source/<test>  the whole run from source, with +UVM_TESTNAME=<test>
  save           --dump-sir=1 to a file
  saved/<test>   --load-sir=<file> with +UVM_TESTNAME=<test>
A build that refuses to save the design (exit code 2) has no saved
conditions; the record says so.

Each condition first runs once untimed; the run from source of each test
also takes --stats=json there. Then --runs iterations follow, the order of
the conditions reversed on alternate iterations. With --compare, every
condition runs with both builds, and which goes first alternates. Every run
of a test passes --result=<file>, and its exit code, its end time
(CLI.md 2.8), the UVM report summary and the manifest's lines are checked
before its time is counted; a run that differs is kept in the record and
left out of the medians. A series in which the one-minute load passed half
the logical CPUs before or after a sample is labelled exploratory
(PERFORMANCE.md 5.3).

Writes results.json and summary.md to --out and prints the summary. The
paths of the clones, the output and the temporary files are written as
<workload>, <uvm>, <out> and <tmp>; no host name or user name is written.
The exit code is 0 when every check passed, 1 when an outcome differed or a
run failed, and 2 for a wrong pin or wrong arguments.

  tools/uvm_workload_timing.py --manifest bench/uvm/spi_avip.json \\
      --workload <spi_avip clone> --uvm <uvm-core clone> \\
      --kirimasim build/release/src/driver/kirimasim --out <dir>
  ... --compare <second kirimasim>        # before and after in one series
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import statistics
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bench import machine, text_of  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
TIMEOUT = 1800
REPORT = re.compile(r"^(UVM_INFO|UVM_WARNING|UVM_ERROR|UVM_FATAL) :\s*(\d+)\s*$", re.M)
# How much of a failing run's standard error the record keeps.
TAIL = 2000


class UsageError(Exception):
    """Wrong arguments, a wrong manifest or a wrong pin: exit code 2."""


def load_average() -> float:
    return os.getloadavg()[0]


def peak_mib(maxrss: int, system: str) -> float:
    """ru_maxrss is in KiB on Linux and in bytes on macOS."""
    return maxrss / (1 << 20) if system == "Darwin" else maxrss / (1 << 10)


def sha256_of(path: Path) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def git_head(path: Path) -> str | None:
    try:
        p = subprocess.run(["git", "-C", str(path), "rev-parse", "HEAD"],
                           capture_output=True, text=True, timeout=60, check=False)
    except OSError:
        return None
    return p.stdout.strip() if p.returncode == 0 else None


def load_manifest(path: Path) -> dict:
    try:
        manifest = json.loads(path.read_text())
    except (OSError, ValueError) as e:
        raise UsageError(f"cannot read the manifest {path}: {e}") from e
    for key in ("name", "workload", "uvm", "run_directory", "sources",
                "elaboration_options", "run_options", "base_test", "tests"):
        if key not in manifest:
            raise UsageError(f"the manifest has no '{key}'")
    for side in ("workload", "uvm"):
        if not re.fullmatch(r"[0-9a-f]{40}", manifest[side].get("commit", "")):
            raise UsageError(f"the manifest's {side} needs a full 40-digit commit")
    if manifest["base_test"] not in manifest["tests"]:
        raise UsageError("the base test is not among the manifest's tests")
    for test, spec in manifest["tests"].items():
        for key in ("exit_code", "end"):
            if key not in spec:
                raise UsageError(f"the manifest's test {test} has no '{key}'")
    return manifest


def check_pins(manifest: dict, workload: Path, uvm: Path) -> None:
    for side, path in (("workload", workload), ("uvm", uvm)):
        head = git_head(path)
        if head != manifest[side]["commit"]:
            found = head or "no git commit"
            raise UsageError(f"the {side} clone is at {found}, "
                             f"not at the manifest's {manifest[side]['commit']}")


def run(args: list[str], cwd: Path, stdout_path: Path, timeout: float) -> dict:
    """Runs one process; its time, CPU time and peak RSS come from wait4."""
    with open(stdout_path, "wb") as out, tempfile.TemporaryFile() as err:
        start = time.perf_counter()
        p = subprocess.Popen(args, cwd=cwd, stdout=out, stderr=err)
        stopped = threading.Event()

        def stop() -> None:
            stopped.set()
            p.kill()

        timer = threading.Timer(timeout, stop)
        timer.start()
        _, status, usage = os.wait4(p.pid, 0)
        seconds = time.perf_counter() - start
        timer.cancel()
        p.returncode = 0  # reaped by wait4 above
        err.seek(0)
        messages = err.read().decode(errors="replace")
    code = os.WEXITSTATUS(status) if os.WIFEXITED(status) else 128 + os.WTERMSIG(status)
    return {"s": seconds, "cpu_s": usage.ru_utime + usage.ru_stime,
            "peak_mib": peak_mib(usage.ru_maxrss, platform.system()),
            "exit_code": code, "timed_out": stopped.is_set(), "stderr": messages}


def report_counts(stdout: str) -> dict:
    """The last UVM report summary of the run's standard output."""
    counts: dict[str, int] = {}
    for severity, count in REPORT.findall(stdout):
        counts[severity] = int(count)
    return counts


def check_outcome(spec: dict, stdout: str, result: dict | None, code: int) -> list[str]:
    """What differs between a run of a test and the manifest's outcome."""
    wrong = []
    if code != spec["exit_code"]:
        wrong.append(f"exit code {code}, expected {spec['exit_code']}")
    if result is None:
        wrong.append("no result file")
    else:
        end = (result.get("end") or {}).get("time") or {}
        if end.get("text") != spec["end"]:
            wrong.append(f"ended at {end.get('text')}, expected {spec['end']}")
    counts = report_counts(stdout)
    for severity, expected in spec.get("report", {}).items():
        if counts.get(severity) != expected:
            wrong.append(f"{severity} {counts.get(severity)}, expected {expected}")
    lines = stdout.splitlines()
    for line in spec.get("lines", []):
        found = sum(1 for text in lines if line["contains"] in text)
        if found != line["count"]:
            wrong.append(f"{found} lines with '{line['contains']}', expected {line['count']}")
    return wrong


class Series:
    def __init__(self, opts: argparse.Namespace, manifest: dict, tmp: Path) -> None:
        self.opts, self.manifest, self.tmp = opts, manifest, tmp
        self.cwd = opts.workload / manifest["run_directory"]
        if not self.cwd.is_dir():
            raise UsageError(f"the run directory {manifest['run_directory']} is missing")
        tests = opts.only or list(manifest["tests"])
        for test in tests:
            if test not in manifest["tests"]:
                raise UsageError(f"the manifest has no test {test}")
        self.tests = tests
        self.builds = {"A": opts.kirimasim}
        if opts.compare:
            self.builds["B"] = opts.compare
        self.refused: dict[str, str] = {}
        self.samples: list[dict] = []
        self.commands: dict[str, list[str]] = {}
        self.stats: dict[str, dict] = {}
        self.outputs: dict[str, set[str]] = {}

    def sources(self) -> list[str]:
        uvm = self.opts.uvm / "src"
        return (["+incdir+" + str(uvm)] + ["-D" + d for d in self.manifest["uvm"]["defines"]]
                + [str(uvm / "uvm_pkg.sv")] + self.manifest["sources"])

    def conditions(self) -> list[tuple[str, str | None]]:
        return ([("parse", None), ("lower", None)] + [("source", t) for t in self.tests]
                + [("save", None)] + [("saved", t) for t in self.tests])

    def command(self, build: str, cond: str, test: str | None,
                stats: bool) -> tuple[list[str], Path]:
        exe = str(self.builds[build])
        elab = self.manifest["elaboration_options"]
        work = self.tmp / build
        if cond == "parse":
            return [exe, "parse"] + elab + self.sources(), work / "parse.out"
        if cond == "lower":
            return [exe] + elab + self.sources() + ["--dump-sir=0"], work / "lower.sir"
        if cond == "save":
            return [exe] + elab + self.sources() + ["--dump-sir=1"], work / "design.sir"
        tail = self.manifest["run_options"] + ["+UVM_TESTNAME=" + test,
                                               "--result=" + str(work / "result.json")]
        if stats:
            tail.append("--stats=json")
        if cond == "source":
            return [exe] + elab + self.sources() + tail, work / "run.out"
        return [exe, "--load-sir=" + str(work / "design.sir")] + tail, work / "run.out"

    def scrub(self, text: str) -> str:
        for path, name in ((self.tmp, "<tmp>"), (self.opts.workload, "<workload>"),
                           (self.opts.uvm, "<uvm>"), (self.opts.out, "<out>"),
                           (ROOT, "<kirimasim>"), (Path.home(), "<home>")):
            text = text.replace(str(path), name)
        return text

    def sample(self, build: str, cond: str, test: str | None, iteration: int) -> None:
        if cond == "saved" and build in self.refused:
            return
        warmup = iteration == 0
        args, out = self.command(build, cond, test, stats=warmup and cond == "source")
        key = f"{build}:{cond}" + (f"/{test}" if test else "")
        if not warmup:
            self.commands.setdefault(key, [f"<kirimasim {build}>"]
                                     + [self.scrub(a) for a in args[1:]])
        result_file = self.tmp / build / "result.json"
        result_file.unlink(missing_ok=True)
        before = load_average()
        r = run(args, self.cwd, out, self.opts.timeout)
        after = load_average()
        s = {"build": build, "condition": cond, "test": test, "iteration": iteration,
             "s": round(r["s"], 4), "cpu_s": round(r["cpu_s"], 4),
             "peak_mib": round(r["peak_mib"], 1), "exit_code": r["exit_code"],
             "load_before": round(before, 2), "load_after": round(after, 2)}
        wrong = []
        if r["timed_out"]:
            wrong.append(f"stopped after {self.opts.timeout} s")
        elif test is not None:
            stdout = out.read_text(errors="replace")
            try:
                result = json.loads(result_file.read_text())
            except (OSError, ValueError):
                result = None
            wrong += check_outcome(self.manifest["tests"][test], stdout, result,
                                   r["exit_code"])
            if warmup:
                last = [x for x in stdout.splitlines() if x.startswith("{")]
                if cond == "source" and last:
                    try:
                        self.stats[f"{build}:{test}"] = json.loads(last[-1])
                    except ValueError:
                        pass
            else:
                digest = hashlib.sha256(stdout.encode()).hexdigest()
                self.outputs.setdefault(key, set()).add(digest)
        elif cond == "save" and r["exit_code"] == 2:
            self.refused[build] = self.scrub(r["stderr"].strip().splitlines()[-1]
                                             if r["stderr"].strip() else "exit code 2")
            s["refused"] = True
        elif r["exit_code"] != 0:
            wrong.append(f"exit code {r['exit_code']}")
        if cond == "save" and r["exit_code"] == 0:
            s["sir_bytes"] = out.stat().st_size
            s["sir_sha256"] = sha256_of(out)
        if wrong:
            s["wrong"] = wrong
            s["stderr_tail"] = self.scrub(r["stderr"][-TAIL:])
        s["warmup"] = warmup
        self.samples.append(s)
        tag = "warm-up" if warmup else f"run {iteration}"
        status = "; ".join(wrong) if wrong else ("refused" if s.get("refused") else "ok")
        print(f"{tag:8} {build} {key.split(':', 1)[1]:32} {r['s']:8.3f} s  {status}",
              flush=True)

    def measure(self) -> None:
        for build in self.builds:
            (self.tmp / build).mkdir(parents=True, exist_ok=True)
        conds = self.conditions()
        for cond, test in conds:
            for build in self.builds:
                self.sample(build, cond, test, 0)
        builds = list(self.builds)
        for i in range(1, self.opts.runs + 1):
            order = conds if i % 2 else conds[::-1]
            for pos, (cond, test) in enumerate(order):
                first = builds if (i + pos) % 2 else builds[::-1]
                for build in first:
                    self.sample(build, cond, test, i)


def medians(samples: list[dict]) -> dict:
    groups: dict[str, list[dict]] = {}
    for s in samples:
        if s["warmup"] or "wrong" in s or s.get("refused"):
            continue
        key = f"{s['build']}:{s['condition']}" + (f"/{s['test']}" if s["test"] else "")
        groups.setdefault(key, []).append(s)
    out = {}
    for key, group in groups.items():
        times = [s["s"] for s in group]
        out[key] = {"runs": len(group), "median_s": round(statistics.median(times), 4),
                    "min_s": min(times), "max_s": max(times),
                    "median_cpu_s": round(statistics.median(s["cpu_s"] for s in group), 4),
                    "median_peak_mib": round(statistics.median(s["peak_mib"] for s in group), 1)}
    return out


def per_transfer(series: Series, med: dict) -> dict:
    """(median(T(test)) - median(T(base))) / transfers, from the saved
    conditions when the build saved the design, from source otherwise."""
    out = {}
    base = series.manifest["base_test"]
    for build in series.builds:
        basis = "source" if build in series.refused else "saved"
        base_t = med.get(f"{build}:{basis}/{base}")
        rows = {}
        for test in series.tests:
            n = series.manifest["tests"][test].get("transfers", 0)
            t = med.get(f"{build}:{basis}/{test}")
            if n and base_t and t:
                rows[test] = {"transfers": n,
                              "ms": round(1000 * (t["median_s"] - base_t["median_s"]) / n, 2)}
        out[build] = {"basis": basis, "base_test": base, "tests": rows}
    return out


def ratios(med: dict) -> dict:
    out = {}
    for key, a in med.items():
        if key.startswith("A:") and "B:" + key[2:] in med:
            out[key[2:]] = round(med["B:" + key[2:]]["median_s"] / a["median_s"], 4)
    return out


def summary(record: dict) -> str:
    m = record["manifest"]
    lines = [f"# {m['name']}: UVM workload timing", "",
             f"{record['date']}. {record['runs']} timed runs of each condition after one "
             f"untimed run. Load limit {record['load_limit']}: "
             + ("exploratory, the load passed it." if record["exploratory"]
                else "not passed."), ""]
    for build, b in record["builds"].items():
        lines.append(f"- {build}: {b['version']}")
    lines += [f"- Machine: {record['machine'].get('cpu')}, {record['machine'].get('cores')} "
              f"logical CPUs, {record['machine'].get('memory_gib')} GiB, "
              f"{record['machine'].get('os')}",
              f"- Workload: {m['workload']['repository']} at {m['workload']['commit'][:8]}; "
              f"UVM {m['uvm']['tag']} at {m['uvm']['commit'][:8]}", ""]
    failures = record["failures"]
    lines += ["## Outcomes", "",
              "Every run ended as the manifest expects." if not failures
              else f"{len(failures)} runs differed from the manifest:", ""]
    for f in failures[:20]:
        lines.append(f"- {f['build']} {f['condition']}"
                     + (f"/{f['test']}" if f["test"] else "") + f" (run {f['iteration']}): "
                     + "; ".join(f["wrong"]))
    for build, message in record["save_refused"].items():
        lines.append(f"- {build} refused to save the design: {message}")
    for key, digests in record["stdout_sha256"].items():
        if len(digests) > 1:
            lines.append(f"- {key}: {len(digests)} different standard outputs")
    builds = list(record["builds"])
    head = "| Condition | " + " | ".join(f"{b} (s)" for b in builds)
    head += " | B/A |" if "B" in builds else " |"
    lines += ["", "## Times", "", "Median (range) and median peak RSS.", "", head,
              "|" + " --- |" * (len(builds) + 1 + ("B" in builds))]
    keys = []
    for key in record["medians"]:
        cond = key.split(":", 1)[1]
        if cond not in keys:
            keys.append(cond)
    for cond in keys:
        cells = []
        for b in builds:
            x = record["medians"].get(f"{b}:{cond}")
            cells.append("—" if x is None else
                         f"{x['median_s']:.3f} ({x['min_s']:.3f}–{x['max_s']:.3f}), "
                         f"{x['median_peak_mib']:.0f} MiB")
        row = f"| {cond} | " + " | ".join(cells) + " |"
        if "B" in builds:
            r = record["ratios"].get(cond)
            row += f" {r:.3f} |" if r is not None else " — |"
        lines.append(row)
    lines += ["", "## Time per transfer", ""]
    for build, t in record["per_transfer"].items():
        rows = ", ".join(f"{test} {x['ms']} ms ({x['transfers']} transfers)"
                         for test, x in t["tests"].items())
        lines.append(f"- {build}, from {t['basis']}, against {t['base_test']}: {rows or '—'}")
    return "\n".join(lines) + "\n"


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0],
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--manifest", required=True, type=Path, help="a manifest under bench/uvm/")
    ap.add_argument("--workload", required=True, type=Path, help="the workload's clone")
    ap.add_argument("--uvm", required=True, type=Path, help="the UVM library's clone")
    ap.add_argument("--kirimasim", required=True, type=Path, help="the build to time (A)")
    ap.add_argument("--compare", type=Path, help="a second build, timed in the same series (B)")
    ap.add_argument("--runs", type=int, default=5, help="timed runs of each condition")
    ap.add_argument("--only", nargs="+", help="names of the tests to run")
    ap.add_argument("--timeout", type=float, default=TIMEOUT, help="seconds a run may take")
    ap.add_argument("--out", required=True, type=Path, help="directory for the results")
    opts = ap.parse_args(argv)
    for name in ("workload", "uvm", "kirimasim", "compare", "out"):
        value = getattr(opts, name)
        if value is not None:
            setattr(opts, name, value.resolve())
    for name in ("kirimasim", "compare"):
        exe = getattr(opts, name)
        if exe is not None and not os.access(exe, os.X_OK):
            raise UsageError(f"{exe} is not an executable")
    if opts.runs < 1:
        raise UsageError("--runs needs at least 1")
    return opts


def main(argv: list[str] | None = None) -> int:
    try:
        opts = parse_args(argv)
        manifest = load_manifest(opts.manifest)
        check_pins(manifest, opts.workload, opts.uvm)
    except UsageError as e:
        print(f"uvm_workload_timing: {e}", file=sys.stderr)
        return 2
    opts.out.mkdir(parents=True, exist_ok=True)
    host = machine()  # its load average is the one before measuring
    with tempfile.TemporaryDirectory() as tmp:
        try:
            series = Series(opts, manifest, Path(tmp).resolve())
        except UsageError as e:
            print(f"uvm_workload_timing: {e}", file=sys.stderr)
            return 2
        series.measure()
    med = medians(series.samples)
    cores = os.cpu_count() or 1
    timed = [s for s in series.samples if not s["warmup"]]
    limit = cores / 2
    record = {
        "tool": "tools/uvm_workload_timing.py",
        "date": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
        "manifest": manifest,
        "manifest_sha256": sha256_of(opts.manifest),
        "machine": host,
        "builds": {b: {"version": text_of([str(exe), "--version"]),
                       "sha256": sha256_of(exe)} for b, exe in series.builds.items()},
        "tests": series.tests,
        "runs": opts.runs,
        "load_limit": limit,
        "exploratory": any(max(s["load_before"], s["load_after"]) > limit for s in timed),
        "commands": series.commands,
        "save_refused": series.refused,
        "failures": [s for s in series.samples if "wrong" in s],
        "stdout_sha256": {k: sorted(v) for k, v in series.outputs.items()},
        "medians": med,
        "per_transfer": per_transfer(series, med),
        "ratios": ratios(med),
        "stats": series.stats,
        "samples": series.samples,
    }
    (opts.out / "results.json").write_text(json.dumps(record, indent=1) + "\n")
    text = summary(record)
    (opts.out / "summary.md").write_text(text)
    print(text)
    return 1 if record["failures"] else 0


if __name__ == "__main__":
    sys.exit(main())
