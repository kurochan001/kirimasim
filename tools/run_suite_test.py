#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Runs one test-suite file through kirimasim and checks the result.

The test's metadata header (sv-tests style, inside the first /* ... */
comment) decides what is expected:

* With :should_fail_because:, kirimasim must reject the design with exit
  code 2 at the intended place: stderr must contain "<file name>:<value of
  :expected_error:>", and a line of it that says "error" (or the ": fatal: "
  line of an elaboration-time $fatal) must match
  :expected_stderr_regex: (each that the header has), so that the test fails
  if the error comes from some unrelated place. `kirimasim parse` runs
  first; when it accepts the design, the design is compiled and run as
  well, so that errors kirimasim finds itself after slang count too, and an
  "unsupported" error there makes the test a skip as below.
* Otherwise `kirimasim parse` must succeed (exit code 0). Then, for a test
  whose :type: includes "simulation", the design is run and its standard
  output is compared with :expected_stdout:, the exit code with
  :expected_exit: when the test gives it ("nonzero" for any code above 0;
  without it only an internal error or a crash fails the test), with
  :expected_stderr:, kirimasim's own warning and error lines with the given
  file, and with :expected_stderr_regex:, its standard error with the
  regular expression (TEST_SUITE.md). A design that
  uses a construct kirimasim does not support yet (exit code 2 with an
  "unsupported" error, CLI.md 5) is reported as skipped, not as passed,
  when tests/suite/skips.txt lists it; otherwise it fails. With :timeout:,
  kirimasim must finish within that many seconds, or the test fails (CTest
  stops any test after 300 seconds, CMakePresets.json). A run that writes
  more than 16 MiB to standard output or standard error is stopped, and the
  test fails (tools/bounded_run.py). A listed test
  that runs and passes fails too, until it is taken off the list. The list
  covers the tests under its own directory; any other test (the own test
  suite's, which tools/p1_population.py counts) is skipped as before. A
  test can name the C or C++ sources of its DPI or VPI libraries with
  :dpi_c: and :vpi_c:. The runner builds these in its temporary directory.
  VPI registrations are available during elaboration, DPI libraries at run time.
* Both runs are made in an empty temporary directory made for the test,
  with the test's file given by its absolute path, so that files the
  design writes do not meet those of other tests (TEST_SUITE.md).
* :top_module: is passed to both runs as --top=<name>, one for each name.
  :files: gives its sources (.sv, .v) before the test's file, in the order
  written, and the directories of its other files as +incdir+<dir>, to
  both. :args: is given after the test's file, to the run only. :incdirs:
  gives its directories, relative to the test, as +incdir+<dir> after those
  of :files:, and :defines: gives -D<item>, to both, before the test's file.
  :compilation_unit: single gives --single-unit to both, before the test's
  file (use model a) of 3.12.1, CLI.md 2.1). :negative_timing: enabled
  gives --negative-timing-checks=on (31.9, CLI.md 2.2) to the run only,
  before the test's file, and to the SIR dump of --sir-roundtrip.
* --diagnostic-profile=slang-main selects the exact upstream diagnostic for
  the registered $random seed rejection without editing its source or
  header. Other tests and the default pinned profile use their headers.

Standard output is compared line by line without empty lines (lines of
only white space included), as the test-suite repository does
(TEST_SUITE.md). For :nondeterministic: yes, the .expected file holds
the allowed outputs separated by lines of "---"; any one of them passes,
unless <name>.choice holds the one kirimasim chose among them.
"""

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import bounded_run
from suite_header import read_header
from suite_skips import SKIPS, read_skips, skip_name

EXIT_INPUT_ERROR = 2
EXIT_INTERNAL_ERROR = 3
SKIP = 77  # CTest's SKIP_RETURN_CODE for this test
NOT_PASSED = ()  # header items not given to kirimasim yet: none


def diagnostic_metadata(test: Path, meta: dict[str, str], profile: str) -> dict[str, str]:
    """Keep the pinned oracle; adapt only the registered upstream rejection."""
    seed_test = Path(__file__).resolve().parent.parent / "tests/suite/proc/random_seed_not_a_variable.sv"
    if profile != "slang-main" or test.resolve() != seed_test:
        return meta
    pinned = "18:15: error: the seed of $random is to be a variable (20.14.1)"
    if meta.get("expected_error") != pinned or "should_fail_because" not in meta:
        raise ValueError("the registered $random seed oracle changed; review the slang-main profile")
    # slang 359e6dc19df6943154f906aa0cfba576300df63c, PR #2076:
    # https://github.com/MikePopoloski/slang/pull/2076
    # 20.14.1 still requires rejecting the constant seed. Upstream now
    # diagnoses its nonassignable argument before kirimasim's lowering.
    return {**meta, "expected_error": "18:23: error: expression is not assignable"}


def normalize(text: str) -> list[str]:
    return [line for line in text.splitlines() if line.strip()]


def expected_outputs(test: Path, meta: dict[str, str]) -> list[list[str]] | None:
    value = meta.get("expected_stdout")
    if value is None:
        return None
    if value.startswith("@"):
        text = (test.parent / value[1:]).read_text(encoding="utf-8")
    else:
        text = value + "\n"
    choice = test.with_suffix(".choice")
    if meta.get("nondeterministic") == "yes":
        # An empty candidate, as from a stray --- at the end, would pass a
        # run that prints nothing.
        parts = [normalize(part) for part in re.split(r"(?m)^---\s*$", text)]
        if any(not part for part in parts):
            raise ValueError(f"{value[1:]} has an empty allowed output (a stray ---?)")
        if not choice.exists():
            return parts
        chosen = normalize(choice.read_text(encoding="utf-8"))
        if chosen not in parts:
            raise ValueError(f"{choice.name} is not one of the allowed outputs")
        return [chosen]
    if choice.exists():
        raise ValueError(f"{choice.name} goes with :nondeterministic: yes")
    return [normalize(text)]


def message_lines(stderr: str, test: Path) -> list[str]:
    """kirimasim's message lines that :expected_stderr: compares (TEST_SUITE.md):
    warning and error lines, "kirimasim: <kind>:" or "<file>:<line>...: <kind>:",
    and the fatal and info lines of $fatal and $info, which start with a
    source position (SYSTEM_TASKS.md 10.1); not kirimasim's own info lines
    (the version line changes with every commit). Paths are cut to start at
    the test's file name. Lines of other programs (an allocator's warning)
    are left out."""
    out = []
    for line in stderr.splitlines():
        m = re.match(r"^(.*?): (warning|error|fatal|info): ", line)
        if not m:
            continue
        where = m.group(1)
        at_source = re.search(r":\d+(:\d+)?$", where) is not None
        if not at_source and (where != "kirimasim" or m.group(2) in ("fatal", "info")):
            continue
        i = line.find(test.name)
        out.append(line[i:] if 0 <= i < len(where) else line)
    return out


def expected_stderr(test: Path, meta: dict[str, str]) -> list[str] | None:
    value = meta.get("expected_stderr")
    if value is None:
        return None
    if value.startswith("@"):
        return normalize((test.parent / value[1:]).read_text(encoding="utf-8"))
    return [value]


def other_files(test: Path, meta: dict[str, str]) -> list[str]:
    """The arguments that the header gives before the test's file: the
    directories of the files the design includes, as +incdir+<dir>, the
    macros, --single-unit for :compilation_unit: single, and the sources
    (.sv, .v) of :files: in the order written."""
    sources, incdirs = [], []
    for name in meta.get("files", "").split():
        path = (test.parent / name).resolve()
        if path.suffix in (".sv", ".v"):
            sources.append(str(path))
        elif f"+incdir+{path.parent}" not in incdirs:
            incdirs.append(f"+incdir+{path.parent}")
    # :incdirs: after the directories of :files:, and :defines: as -D, which
    # keeps a value whole (CLI.md 2.1); TEST_SUITE.md, "Header items passed".
    for name in meta.get("incdirs", "").split():
        option = f"+incdir+{(test.parent / name).resolve()}"
        if option not in incdirs:
            incdirs.append(option)
    defines = [f"-D{item}" for item in meta.get("defines", "").split()]
    # Use model a) of 3.12.1, one compilation unit for all the files (CLI.md
    # 2.1); without the item, kirimasim's default.
    unit = ["--single-unit"] if meta.get("compilation_unit") == "single" else []
    return incdirs + defines + unit + sources


def running_options(meta: dict[str, str]) -> list[str]:
    """The options of the run that the header gives: --negative-timing-checks=on
    for :negative_timing: enabled, the negative limits of 31.9 (CLI.md 2.2);
    without the item, kirimasim's default, which uses them as 0."""
    return ["--negative-timing-checks=on"] if meta.get("negative_timing") == "enabled" else []


def fixture_library(args, kind, value, work, cache, timeout):
    """Compile one foreign fixture and keep it alive for every mode of this test."""
    if not value.startswith("@") or not value[1:]:
        raise ValueError(f":{kind}: needs @<file>")
    source = (args.test.parent / value[1:]).resolve()
    if not source.is_file():
        raise ValueError(f":{kind}: fixture not found: {source}")
    if source in cache:
        return cache[source]
    if source.suffix == ".c":
        compiler, standard = args.fixture_cc, "-std=c11"
    elif source.suffix in (".C", ".cc", ".cpp", ".cxx"):
        compiler, standard = args.fixture_cxx, "-std=c++20"
    else:
        raise ValueError(f":{kind}: unsupported C or C++ source extension: {source.name}")
    darwin = sys.platform == "darwin"
    output = Path(work) / (f"fixture-{len(cache)}" + (".dylib" if darwin else ".so"))
    flags = ["-bundle", "-undefined", "dynamic_lookup"] if darwin else ["-shared"]
    include = Path(__file__).resolve().parents[1] / "src/kernel/include"
    command = [compiler, standard, "-fPIC", *flags, "-I", str(include), str(source), "-o", str(output)]
    try:
        result = bounded_run.run(command, cwd=work, timeout=timeout)
    except OSError as error:
        raise ValueError(f":{kind}: cannot run {compiler}: {error}") from error
    if result.returncode:
        raise ValueError(f":{kind}: cannot compile {source.name} (exit {result.returncode})\n"
                         f"{result.stdout}{result.stderr}")
    cache[source] = output
    return output


def check_failure(args, meta, proc) -> int:
    expected_error = meta.get("expected_error")
    regex = meta.get("expected_stderr_regex")
    ok = True
    if proc.returncode != EXIT_INPUT_ERROR:
        print(f"FAIL: expected exit code {EXIT_INPUT_ERROR}, got {proc.returncode}",
              file=sys.stderr)
        ok = False
    if expected_error is not None:
        needle = f"{args.test.name}:{expected_error}"
        if needle not in proc.stderr:
            print(f"FAIL: stderr does not contain {needle!r}", file=sys.stderr)
            ok = False
    # An error line, or the fatal line of an elaboration-time $fatal
    # (SYSTEM_TASKS.md 10.1).
    if regex is not None and not any(re.search(regex, line) and
                                     ("error" in line.lower() or ": fatal: " in line)
                                     for line in proc.stderr.splitlines()):
        print(f"FAIL: no error line of stderr matches {regex!r}", file=sys.stderr)
        ok = False
    if not ok:
        print("--- stderr ---", file=sys.stderr)
        print(proc.stderr, file=sys.stderr)
        return 1
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kirimasim", required=True, help="path to the kirimasim executable")
    ap.add_argument("test", type=Path, help="test-suite .sv file")
    execution = ap.add_mutually_exclusive_group()
    execution.add_argument("--sir-roundtrip", action="store_true",
                           help="simulate from verified format-1 text after checking canonical bytes")
    execution.add_argument("--execution-cache", type=Path,
                           help="compare VM, VM without islands and native using this cache")
    ap.add_argument("--execution-compiler", default="c++",
                    help="C++ compiler for the native comparison (default: c++)")
    ap.add_argument("--fixture-cc", default="cc", help="C11 compiler for C fixtures")
    ap.add_argument("--fixture-cxx", default="c++", help="C++20 compiler for C++ fixtures")
    ap.add_argument("--no-dpi-calls", action="store_true",
                    help="the executable was built without DPI call support")
    ap.add_argument("--skips", type=Path, default=SKIPS,
                    help="the list of allowed skips (default: tests/suite/skips.txt)")
    ap.add_argument("--exit-unwritten", choices=("unjudged", "zero"), default="unjudged",
                    help="the exit code of a run whose test gives no :expected_exit:: not "
                         "compared (the test suite repository), or 0 (this repository's suite)")
    ap.add_argument("--diagnostic-profile", choices=("pinned", "slang-main"), default="pinned",
                    help="frontend diagnostic expectations (default: pinned)")
    args = ap.parse_args()
    # tools/check_suite_files.py checks the list itself.
    skips, _ = read_skips(args.skips)
    name = skip_name(args.test, args.skips)
    covered = name is not None
    listed = name in skips

    args.external = skip_name(args.test) is None
    meta, problems = read_header(args.test, external=args.external)
    if problems:
        for p in problems:
            print(f"FAIL: header: {p}", file=sys.stderr)
        return 1
    for key in NOT_PASSED:
        if key in meta:
            print(f"FAIL: header: :{key}: is not passed to kirimasim yet", file=sys.stderr)
            return 1
    if ("should_fail_because" in meta and "expected_error" not in meta
            and "expected_stderr_regex" not in meta):
        print("FAIL: :should_fail_because: needs :expected_error: or :expected_stderr_regex:",
              file=sys.stderr)
        return 1
    try:
        meta = diagnostic_metadata(args.test, meta, args.diagnostic_profile)
    except ValueError as e:
        print(f"FAIL: diagnostic profile: {e}", file=sys.stderr)
        return 1
    timeout = int(meta["timeout"]) if "timeout" in meta else None
    try:
        with tempfile.TemporaryDirectory(prefix="kirimasim-test-") as work:
            return judge(args, meta, listed, covered, timeout, work)
    except (OSError, ValueError) as e:
        print(f"FAIL: {e}", file=sys.stderr)
        return 1
    except subprocess.TimeoutExpired:
        print(f"FAIL: kirimasim did not finish within {timeout} s (:timeout:)", file=sys.stderr)
        return 1
    except bounded_run.OutputLimit as e:
        print(f"FAIL: {e}", file=sys.stderr)
        return 1


def unsupported(args, listed: bool, covered: bool, why: str, stderr: str = "") -> int:
    """A test that kirimasim cannot run yet: a skip when the list of allowed
    skips names it or does not cover it, a failure otherwise."""
    if listed or not covered:
        print(f"SKIP: {why}", file=sys.stderr)
        print(stderr, file=sys.stderr)
        return SKIP
    print(f"FAIL: {why}, and {args.skips.name} does not list it as a skip", file=sys.stderr)
    print(stderr, file=sys.stderr)
    return 1


def comparison_stderr(stderr: str) -> str:
    # The driver echoes the invocation in its version banner. Preserve its
    # version and seed while comparing the diagnostics and end reason verbatim.
    return re.sub(r"^(kirimasim: info: kirimasim [^\n]*? seed=[0-9]+) args:[^\n]*$",
                  r"\1", stderr, count=1, flags=re.MULTILINE)


def compare_executions(args, reference: subprocess.CompletedProcess, command: list[str],
                       timeout: int | None) -> bool:
    modes = (
        ("VM without islands", "--tier=vm", "--disable-pass=islands"),
        ("native", "--tier=native", "--enable-pass=islands",
         f"--cache-dir={args.execution_cache.resolve()}", f"--cxx={args.execution_compiler}"),
    )
    for mode, *flags in modes:
        with tempfile.TemporaryDirectory(prefix="kirimasim-test-") as mode_work:
            result = bounded_run.run([*command, *flags], cwd=mode_work, timeout=timeout)
        if result.returncode != reference.returncode:
            print(f"FAIL: {mode} exited {result.returncode}, VM exited {reference.returncode}",
                  file=sys.stderr)
        differences = []
        if result.stdout != reference.stdout:
            differences.append("stdout")
        if comparison_stderr(result.stderr) != comparison_stderr(reference.stderr):
            differences.append("stderr")
        for field in differences:
            print(f"FAIL: {mode} {field} differs from VM", file=sys.stderr)
            print(f"--- VM ---\n{getattr(reference, field)[:4096]}", file=sys.stderr)
            print(f"--- {mode} ---\n{getattr(result, field)[:4096]}", file=sys.stderr)
        if result.returncode != reference.returncode or differences:
            return False
    return True


def trace_lines(lines: list[str]) -> list[str]:
    """Decode the external stacktrace delimiters, preserving unrelated output."""
    labels = {"INITIAL": "initial", "RESUME": "resumed", "AFTER": "after",
              "RETURN": "returned", "TASK": "displayed", "CAPTURE": "capture emitted"}
    result = []
    active = None
    frames = []
    for line in lines:
        if active is None:
            key = line.removesuffix("_BEGIN")
            if key in labels and line.endswith("_BEGIN"):
                active = key
                frames = []
            else:
                result.append(line)
        elif line == f"{active}_END":
            if active == "CAPTURE":
                value = str(len(frames))
            else:
                if not frames or "." in frames[-1]:
                    raise ValueError("missing top-level stack frame")
                value = ",".join(frame.rsplit(".", 1)[-1] for frame in frames[:-1])
                value = value or "top level"
            result.append(f"{labels[active]}={value}")
            active = None
        else:
            match = re.fullmatch(r"(.+) \(.+:\d+(?::\d+)?\)", line)
            if not match:
                raise ValueError(f"unexpected stack frame: {line}")
            frames.append(match[1])
    if active is not None:
        raise ValueError("incomplete stack trace")
    return result


def external_refusal(meta, status, stderr):
    if status != EXIT_INPUT_ERROR:
        return False
    errors = [line for line in stderr.splitlines() if "error:" in line]
    return bool(errors) and all(
        re.search(r":\d+:\d+: error: unsupported:", line)
        or (meta.get("requires_vectored_select") == "yes"
            and "error: bit-selects and part-selects of vectored nets are disallowed" in line)
        for line in errors)


def check_wave(test: Path, work: Path, meta: dict[str, str]) -> None:
    if "fst_file" in meta:
        fst = work / meta["fst_file"]
        if not fst.is_file() or not fst.stat().st_size:
            raise ValueError("missing FST output")
    if "wave_expected" in meta:
        from suite_wave import waveform
        reference = meta["wave_expected"]
        if not reference.startswith("@"):
            raise ValueError(":wave_expected: needs an @file")
        expected = normalize((test.parent / reference[1:]).read_text(encoding="utf-8"))
        files = list(work.glob("*.vcd"))
        if len(files) != 1:
            raise ValueError("expected one VCD file")
        actual = waveform(files[0])
        if actual != expected:
            raise ValueError("waveform differs\n--- expected ---\n" + "\n".join(expected)
                             + "\n--- got ---\n" + "\n".join(actual))


def judge(args, meta: dict[str, str], listed: bool, covered: bool, timeout: int | None,
          work: str) -> int:
    """Parses, and runs a simulation test in the directory work, and
    compares what it expects."""
    tops = [f"--top={name}" for name in meta.get("top_module", "").split()]
    test = str(args.test.resolve())
    runtime = meta.get("args", "").split()
    if args.external:
        if "expected_stdout_kirimasim" in meta:
            meta["expected_stdout"] = meta["expected_stdout_kirimasim"]
        elif "expected_stdout" not in meta and any(k.startswith("expected_stdout_") for k in meta):
            return unsupported(args, listed, covered, "only other simulators have expected output")
        for mode in ("single", "per-file"):
            flag = f"--compilation-unit={mode}"
            if flag in runtime:
                meta["compilation_unit"] = mode
                runtime.remove(flag)
        if "fst_file" in meta:
            runtime.append("--wave=" + meta["fst_file"])
    files = other_files(args.test, meta)
    # A path to kirimasim would be taken from work; a bare name is looked
    # up on PATH.
    exe = str(Path(args.kirimasim).resolve()) if "/" in args.kirimasim else args.kirimasim
    libraries = {}
    vpi_flags = []
    if "vpi_c" in meta:
        vpi = fixture_library(args, "vpi_c", meta["vpi_c"], work, libraries, timeout)
        vpi_flags = [f"--vpi={vpi}"]
    proc = bounded_run.run([exe, "parse", *vpi_flags, *tops, *files, test], cwd=work, timeout=timeout)
    if args.external and external_refusal(meta, proc.returncode, proc.stderr):
        return unsupported(args, listed, covered, "unsupported at parse", proc.stderr)
    if ("dpi_c" in meta and proc.returncode == 0 and
            ("simulation" in meta.get("type", "").split() or "should_fail_because" in meta)):
        if args.no_dpi_calls:
            return unsupported(args, listed, covered, "DPI call support is disabled in this build")
        library = fixture_library(args, "dpi_c", meta["dpi_c"], work, libraries, timeout)
        runtime = ["-sv_lib", str(library.with_suffix("")), *runtime]
    running = running_options(meta)
    command = [exe, *vpi_flags, *tops, *files, *running, test, *runtime]
    reference = [*command, "--tier=vm", "--enable-pass=islands"] if args.execution_cache else command

    if args.sir_roundtrip and ("should_fail_because" in meta or "simulation" not in
                               meta.get("type", "").split()):
        print("FAIL: SIR readback needs a design that is expected to simulate", file=sys.stderr)
        return 1
    if "should_fail_because" in meta:
        if proc.returncode == 0:
            # slang accepted it; kirimasim may still reject it.
            proc = bounded_run.run(reference, cwd=work, timeout=timeout)
            if args.execution_cache and not compare_executions(args, proc, command, timeout):
                return 1
            if proc.returncode == EXIT_INPUT_ERROR and "error: unsupported:" in proc.stderr:
                return unsupported(args, listed, covered,
                                   "uses a construct that is not supported yet", proc.stderr)
        return check_failure(args, meta, proc)
    if (args.external and proc.returncode == EXIT_INPUT_ERROR and
            "simulation" in meta.get("type", "").split() and
            ("expected_stderr_regex" in meta or "expected_stderr" in meta) and
            "error: unsupported:" not in proc.stderr):
        return judge_output(args, meta, listed, proc, work)
    if proc.returncode != 0:
        print(f"FAIL: parse: expected exit code 0, got {proc.returncode}", file=sys.stderr)
        print(proc.stderr, file=sys.stderr)
        return 1
    if "simulation" not in meta.get("type", "").split():
        return 0

    if args.sir_roundtrip:
        instrumentation = [arg for arg in runtime
                           if arg.startswith(("--cond-x=", "--init-values=", "--vpi="))]
        dumped = bounded_run.run([exe, "--dump-sir=1", *vpi_flags, *instrumentation, *running, *tops, *files,
                                  test],
                                 cwd=work, timeout=timeout, text=False)
        if dumped.returncode:
            diagnostic = dumped.stderr.decode(errors="replace")
            if dumped.returncode == EXIT_INPUT_ERROR and "error: unsupported:" in diagnostic:
                return unsupported(args, listed, covered, "cannot lower design to SIR", diagnostic)
            print(f"FAIL: SIR dump exited {dumped.returncode}: {diagnostic}", file=sys.stderr)
            return 1
        with tempfile.NamedTemporaryFile(dir=work, suffix=".sir") as saved:
            saved.write(dumped.stdout)
            saved.flush()
            load = f"--load-sir={saved.name}"
            printed = bounded_run.run([exe, load, "--dump-sir=1"], cwd=work,
                                      timeout=timeout, text=False)
            if printed.returncode or printed.stdout != dumped.stdout:
                print(f"FAIL: SIR readback differs or exited {printed.returncode}: "
                      f"{printed.stderr.decode(errors='replace')}", file=sys.stderr)
                return 1
            run = bounded_run.run([exe, load, *vpi_flags, *runtime], cwd=work, timeout=timeout)
        run.stderr = dumped.stderr.decode(errors="replace") + run.stderr
    else:
        run = bounded_run.run(reference, cwd=work, timeout=timeout)
        if args.execution_cache and not compare_executions(args, run, command, timeout):
            return 1
    if args.external and external_refusal(meta, run.returncode, run.stderr):
        return unsupported(args, listed, covered, "unsupported at execution", run.stderr)
    if not args.external and run.returncode == EXIT_INPUT_ERROR and "error: unsupported:" in run.stderr:
        return unsupported(args, listed, covered, "uses a construct that is not supported yet",
                           run.stderr)
    return judge_output(args, meta, listed, run, work)


def judge_output(args, meta, listed, run, work):
    try:
        expected = expected_outputs(args.test, meta)
    except ValueError as e:
        print(f"FAIL: {e}", file=sys.stderr)
        return 1
    if expected is None:
        print("FAIL: a simulation test needs :expected_stdout:", file=sys.stderr)
        return 1
    problems = []
    got = normalize(run.stdout)
    if args.external:
        if got not in expected and "$stacktrace" in args.test.read_text(encoding="utf-8"):
            got = trace_lines(got)
        check_wave(args.test, Path(work), meta)
        # A status by itself is not a diagnostic. An explicit numeric
        # expectation still compares the requested status (TEST_SUITE).
        if ("expected_stderr_regex" not in meta and "expected_stderr" not in meta and
                re.search(r"(?m)^(?:kirimasim|.+:\d+:\d+): error:", run.stderr)):
            problems.append("unexpected error diagnostic")
        if "kirimasim: internal error:" in run.stderr:
            problems.append("internal error diagnostic")
    if got not in expected:
        problems.append("standard output differs\n--- expected ---\n" +
                        "\n".join(expected[0]) + "\n--- got ---\n" + "\n".join(got))
    want_exit = meta.get("expected_exit")
    if want_exit is None and args.exit_unwritten == "zero":
        # This repository's suite: a test that does not give the code
        # expects 0 (TEST_SUITE.md).
        want_exit = "0"
    if want_exit is None or (args.external and want_exit != str(EXIT_INTERNAL_ERROR)):
        # Judged only when the test gives it (TEST_SUITE.md); an internal
        # error or a crash fails the test all the same.
        if run.returncode == EXIT_INTERNAL_ERROR or run.returncode < 0 or run.returncode >= 126:
            problems.append(f"exit code {run.returncode}: an internal error or a crash")
    if want_exit is not None and not (
            run.returncode > 0 if want_exit == "nonzero" else run.returncode == int(want_exit)):
        problems.append(f"exit code {run.returncode}, expected {want_exit}")
    regex = meta.get("expected_stderr_regex")
    if regex is not None and not re.search(regex, run.stderr, re.MULTILINE):
        problems.append(f"no line of stderr matches {regex!r}")
    want_err = expected_stderr(args.test, meta)
    if want_err is not None:
        got_err = message_lines(run.stderr, args.test)
        if got_err != want_err:
            problems.append("warning and error lines differ\n--- expected ---\n" +
                            "\n".join(want_err) + "\n--- got ---\n" + "\n".join(got_err))
    if not problems:
        if listed:
            print(f"FAIL: runs and passes, but {args.skips.name} lists it as a skip; take it off "
                  "the list", file=sys.stderr)
            return 1
        return 0
    for p in problems:
        print("FAIL: " + p, file=sys.stderr)
    print("--- stderr ---\n" + run.stderr, file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
