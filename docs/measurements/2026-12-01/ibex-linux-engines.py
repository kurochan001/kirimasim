#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Ibex/CoreMark on x86-64 Linux: kirimasim, Icarus Verilog, Verilator and Lyra in one session.

Lyra builds and runs only on x86-64 Linux, so it cannot join the macOS
comparison of the README. This session times every engine on one Linux host
instead, with the inputs of the P3 exit run (tb.sv, ram.hex and the 37 files of
verilog/), whose SHA-256 must match the record of 2026-11-29.

Arms: Icarus (vvp, four-state); kirimasim VM and native, four-state and
two-state; Verilator, one thread (two-state); Lyra with its default options
and with -O3 (and, with --lyra-cpp, its C++ backend). Lyra has no option that
makes the whole design two-state: a type is two-state or four-state as the
standard declares it, and Ibex's RTL is declared four-state. Each
--lyra-option=OPT is added to every Lyra form, and the record names them.

Every build is timed once and reported apart. Each arm then runs once untimed
and checked, and then once in each of --blocks rounds, the order rotated and
reversed every other round. A round starts only while the one-minute load is
below half the logical CPUs (PERFORMANCE.md 5.3). Every timed run must print
the five recorded CRCs and end at cycle 433,198. A run still going after 30
minutes is stopped. An arm that fails to build or to give that output, in the
untimed run or in a round, is recorded with its stage and the end of its
messages, and the others go on. The record is rewritten after every run, so a
session that stops early keeps what it measured.

  ibex-linux-engines.py --inputs DIR --work DIR --kirimasim K --iverilog I \\
      --verilator V --lyra L --lyra-commit SHA [--sir FILE] [--lyra-cpp] \\
      [--lyra-option=OPT ...]

Writes DIR/ibex-linux-engines.json and prints a summary in Markdown.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import signal
import subprocess
import sys
import threading
import time
from datetime import datetime
from statistics import median

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
from coremark_profile import CRCS, FIRMWARE_SHA256, check_output, digest  # noqa: E402

RECORD = ROOT / "docs/measurements/2026-11-29/ibex-icarus14-vm-native.json"
CYCLES, LIMIT = 433198, 443198
TIMEOUT = 1800


def sources(inputs):
    return [str(inputs / "tb.sv"), *sorted(str(p) for p in (inputs / "verilog").glob("*.v"))]


def check_inputs(inputs):
    recorded = json.loads(RECORD.read_text())["input_sha256"]
    names = ["tb.sv", "ram.hex", *(f"verilog/{p.name}" for p in sorted((inputs / "verilog").glob("*.v")))]
    expected = {k: v for k, v in recorded.items() if k != "core.sir"}
    if sorted(names) != sorted(expected):
        raise SystemExit(f"the inputs are not the 39 files of {RECORD.name}")
    for name in names:
        if digest(inputs / name) != expected[name]:
            raise SystemExit(f"{name} differs from the record of 2026-11-29")
    assert expected["ram.hex"] == FIRMWARE_SHA256
    return expected


def first_line(argv):
    try:
        done = subprocess.run(argv, capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.TimeoutExpired) as error:
        return f"not available ({error})"
    text = (done.stdout or done.stderr).strip().splitlines()
    return text[0] if text else "no output"


def host():
    cpu = re.search(r"^model name\s*: (.*)$", Path("/proc/cpuinfo").read_text(), re.M)
    mem = re.search(r"^MemTotal:\s*(\d+) kB$", Path("/proc/meminfo").read_text(), re.M)
    osr = re.search(r'^PRETTY_NAME="(.*)"$', Path("/etc/os-release").read_text(), re.M)
    return dict(cpu=cpu[1] if cpu else None, logical_cpus=os.cpu_count(),
                memory_bytes=int(mem[1]) * 1024 if mem else None, os=osr[1] if osr else None,
                kernel=platform.release(), wsl="microsoft" in platform.release().lower(),
                libc=" ".join(platform.libc_ver()), arch=platform.machine())


def step(argv, cwd, stem, env=None):
    """Run a build step once; return its seconds, or raise with its messages."""
    started = time.perf_counter()
    done = subprocess.run(argv, cwd=cwd, capture_output=True, text=True, env=env, timeout=7200)
    seconds = time.perf_counter() - started
    (cwd / f"{stem}.log").write_text(done.stdout + done.stderr)
    if done.returncode != 0:
        tail = "\n".join((done.stdout + done.stderr).strip().splitlines()[-40:])
        raise RuntimeError(f"{stem} exited {done.returncode}\n{tail}")
    return seconds


def run(argv, cwd, stem, cap):
    """Run a simulation once; return wall seconds and rusage, checking the output."""
    out, err = cwd / f"{stem}.stdout", cwd / f"{stem}.stderr"
    load_before = os.getloadavg()
    expired = threading.Event()

    def expire(pid):
        expired.set()
        os.killpg(pid, signal.SIGKILL)

    with out.open("w") as stdout, err.open("w") as stderr:
        started = time.perf_counter()
        proc = subprocess.Popen(argv, cwd=cwd, stdout=stdout, stderr=stderr, start_new_session=True)
        timer = threading.Timer(TIMEOUT, expire, (proc.pid,))
        timer.start()
        try:
            _, status, usage = os.wait4(proc.pid, 0)
        finally:
            timer.cancel()
        wall = time.perf_counter() - started
    proc.returncode = os.waitstatus_to_exitcode(status)
    text = out.read_text(errors="replace")
    if expired.is_set():
        raise RuntimeError(f"{stem} was stopped after {TIMEOUT} s")
    if proc.returncode != 0:
        raise RuntimeError(f"{stem} exited {proc.returncode}\n{err.read_text(errors='replace')[-2000:]}")
    check_output(text, CYCLES)
    return dict(wall_s=wall, user_s=usage.ru_utime, sys_s=usage.ru_stime,
                max_rss_kib=usage.ru_maxrss, load_before=load_before, load_after=os.getloadavg(),
                stdout_sha256=hashlib.sha256(out.read_bytes()).hexdigest())


def wait_for_quiet(limit_s=1800):
    started = time.time()
    while os.getloadavg()[0] >= os.cpu_count() / 2:
        if time.time() - started > limit_s:
            raise SystemExit("the one-minute load stayed at or above half the logical CPUs")
        time.sleep(15)
    return time.time() - started


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--inputs", type=Path, required=True, help="tb.sv, ram.hex and verilog/*.v")
    ap.add_argument("--work", type=Path, required=True)
    for name in ("kirimasim", "iverilog", "verilator", "lyra"):
        ap.add_argument(f"--{name}", required=True)
    ap.add_argument("--lyra-commit", required=True, help="the full commit of the Lyra build")
    ap.add_argument("--sir", type=Path, help="the saved SIR of the P3 exit run, if kept")
    ap.add_argument("--cxx", default="clang++", help="the compiler for kirimasim native")
    ap.add_argument("--lyra-cpp", action="store_true", help="also time Lyra's C++ backend")
    ap.add_argument("--lyra-option", action="append", default=[], metavar="OPT",
                    help="an option for every Lyra form, written --lyra-option=OPT")
    ap.add_argument("--blocks", type=int, default=6)
    args = ap.parse_args()

    inputs, work = args.inputs.resolve(), args.work.resolve()
    expected = check_inputs(inputs)
    work.mkdir(parents=True, exist_ok=True)
    firmware = inputs / "ram.hex"
    plus = lambda cap: [f"+image={firmware}", f"+cycles={cap}"]  # noqa: E731
    files = sources(inputs)
    record = dict(benchmark="Ibex/CoreMark", iterations=1, cycles=CYCLES, crcs=list(CRCS),
                  started=datetime.now().astimezone().isoformat(timespec="seconds"),
                  host=host(), input_sha256=expected, builds={}, failures={}, samples={}, warmup={})
    vvp = str(Path(shutil.which(args.iverilog) or args.iverilog).with_name("vvp"))
    record["versions"] = dict(
        kirimasim=first_line([args.kirimasim, "--version"]),
        iverilog=first_line([args.iverilog, "-V"]), vvp=first_line([vvp, "-V"]),
        verilator=first_line([args.verilator, "--version"]),
        lyra=f"commit {args.lyra_commit} (lyra has no --version)",
        cxx=first_line([args.cxx, "--version"]),
        # Lyra compiles and links a design with the first clang++, then c++,
        # on PATH. Verilator's model takes the compiler its configure chose,
        # which is not shown here.
        path_compilers={c: first_line([c, "--version"]) for c in ("clang++", "c++", "g++")})
    record["executables_sha256"] = {k: digest(Path(shutil.which(v) or v)) for k, v in
                                    (("kirimasim", args.kirimasim), ("iverilog", args.iverilog),
                                     ("vvp", vvp), ("verilator", args.verilator), ("lyra", args.lyra))}

    arms, builds = {}, record["builds"]

    def build(name, fn):
        try:
            builds[name] = fn()
        except (RuntimeError, OSError, subprocess.TimeoutExpired) as error:
            record["failures"][name] = dict(stage="build", message=str(error)[-4000:])

    # Icarus: compile once, then vvp.
    image = work / "icarus.vvp"
    build("icarus", lambda: step([args.iverilog, "-g2012", "-s", "top", "-o", str(image), *files], work, "icarus-build"))
    arms["icarus"] = (4, lambda cap: [vvp, str(image), *plus(cap)])

    # kirimasim: one saved SIR for every tier and state.
    sir = args.sir.resolve() if args.sir else work / "core.sir"
    if not args.sir:
        def dump():
            started = time.perf_counter()
            with sir.open("w") as out:
                done = subprocess.run([args.kirimasim, "--dump-sir=1", "--top=top", *files],
                                      cwd=work, stdout=out, stderr=subprocess.PIPE, text=True)
            if done.returncode != 0:
                raise RuntimeError(f"--dump-sir=1 exited {done.returncode}\n{done.stderr[-2000:]}")
            return time.perf_counter() - started
        build("kirimasim_sir", dump)
    if sir.exists():
        record["sir_sha256"] = digest(sir)
        record["sir_is_p3_exit"] = record["sir_sha256"] == json.loads(RECORD.read_text())["input_sha256"]["core.sir"]
    base = [args.kirimasim, f"--load-sir={sir}", "--max-scc-iter=65536"]
    native = ["--tier=native", f"--cxx={args.cxx}", f"--cache-dir={work / 'kirimasim-cache'}"]
    for state in (4, 2):
        arms[f"kirimasim_vm{state}"] = (state, lambda cap, s=state: [*base, f"--state={s}", *plus(cap)])
        arms[f"kirimasim_native{state}"] = (state, lambda cap, s=state: [*base, *native, f"--state={s}", *plus(cap)])

    # Verilator: one thread, as in the P3 exit run.
    vobj = work / "verilator-obj"
    build("verilator", lambda: step([args.verilator, "--binary", "--timing", "--threads", "1", "--top-module", "top",
                                     "-Wno-fatal", "-Mdir", str(vobj), *files], work, "verilator-build"))
    arms["verilator"] = (2, lambda cap: [str(vobj / "Vtop"), *plus(cap)])

    # Lyra: each variant built once, with nothing kept from an earlier build.
    variants = [("lyra", []), ("lyra_O3", ["-O3"])] + ([("lyra_cpp", ["--backend", "cpp"])] if args.lyra_cpp else [])
    variants = [(name, [*args.lyra_option, *options]) for name, options in variants]
    for name, options in variants:
        program = work / name
        env = dict(os.environ, XDG_CACHE_HOME=str(work / f"{name}-cache"))
        build(name, lambda p=program, o=options, e=env: step(
            [args.lyra, "build", "--top", "top", *o, "--rebuild", "-o", str(p), *files], work, f"{name}-build", e))
        arms[name] = (4, lambda cap, p=program: [str(p), *plus(cap)])
    record["lyra_options"] = {n: o for n, o in variants}

    # Untimed, checked runs: native caches are filled here, before any timing.
    for name in list(arms):
        if name in record["failures"] or (name.startswith("kirimasim") and "kirimasim_sir" in record["failures"]):
            arms.pop(name)
            continue
        try:
            record["warmup"][name] = run(arms[name][1](LIMIT), work, f"{name}-warmup", LIMIT)
        except (RuntimeError, ValueError, OSError) as error:
            record["failures"][name] = dict(stage="warmup run", message=str(error)[-4000:])
            arms.pop(name)
    record["commands"] = {n: [str(a) for a in f(LIMIT)] for n, (_, f) in arms.items()}

    # The record is rewritten after every run, so a session that stops early
    # keeps what it measured.
    out = work / "ibex-linux-engines.json"

    def save():
        partial = out.with_suffix(".tmp")
        partial.write_text(json.dumps(record, indent=1) + "\n")
        partial.replace(out)

    save()
    names = list(arms)
    for block in range(args.blocks):
        record.setdefault("quiet_wait_s", []).append(wait_for_quiet())
        order = names[block % len(names):] + names[:block % len(names)]
        for name in (order if block % 2 == 0 else order[::-1]):
            if name in record["failures"]:
                continue
            try:
                sample = run(arms[name][1](LIMIT), work, f"{name}-{block}", LIMIT)
            except (RuntimeError, ValueError, OSError) as error:
                record["failures"][name] = dict(stage=f"timed run {block}", message=str(error)[-4000:])
            else:
                record["samples"].setdefault(name, []).append(sample)
            save()

    # An arm that failed in a timed round has no median.
    names = [n for n in names if n not in record["failures"]]
    medians = {n: median(s["wall_s"] for s in record["samples"][n]) for n in names}
    record["medians_s"] = medians
    record["completed"] = datetime.now().astimezone().isoformat(timespec="seconds")
    save()

    icarus, verilator = medians.get("icarus"), medians.get("verilator")
    print("| Engine | States | Median wall time | Relative to Icarus | Share of Verilator speed |")
    print("| --- | ---: | ---: | ---: | ---: |")
    for n in names:
        rel = f"{icarus / medians[n]:.2f}×" if icarus else "-"
        share = f"{100 * verilator / medians[n]:.3f}%" if verilator else "-"
        print(f"| {n} | {arms[n][0]} | {medians[n]:.3f} s | {rel} | {share} |")
    for n, f in record["failures"].items():
        print(f"\n{n}: failed at {f['stage']}\n{f['message'][-600:]}")
    print(f"\nRecord: {out}")


if __name__ == "__main__":
    main()
