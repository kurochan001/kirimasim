#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Checks that the judging tools fail when they should (TEST_SUITE.md,
negative controls): each case changes one thing in a copy of a test or of an
expectation and expects the tool to reject it, next to the unchanged copy,
which must pass.
"""

import argparse
import contextlib
import datetime
import importlib.util
import io
import json
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent.parent
TOOLS = ROOT / "tools"
failures = []


def expect(name: str, cmd: list[str], want_ok: bool, cwd: Path | None = None) -> None:
    p = subprocess.run(cmd, capture_output=True, text=True, check=False, cwd=cwd)
    if (p.returncode == 0) != want_ok:
        failures.append(f"{name}: exit code {p.returncode}, expected "
                        f"{'0' if want_ok else 'nonzero'}\n{p.stdout}{p.stderr}")


def expect_code(name: str, cmd: list[str], code: int) -> None:
    p = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if p.returncode != code:
        failures.append(f"{name}: exit code {p.returncode}, expected {code}\n{p.stdout}{p.stderr}")


def skips_test(kirimasim: str, tmp: Path) -> None:
    """run_suite_test.py with a list of allowed skips (TEST_SUITE.md, "What
    is judged now"): an unsupported test skips only when listed, and a
    listed test that passes fails."""
    run = [sys.executable, str(TOOLS / "run_suite_test.py"), "--kirimasim", kirimasim]
    # Clocking outputs now run. Keep an independently unsupported edge skew
    # fixture so these controls still test skip handling, with unchanged codes.
    unsupported_dir = tmp / "unsupported_clocking"
    unsupported_dir.mkdir()
    unsupported = unsupported_dir / "unsupported_clocking"
    unsupported.with_suffix(".sv").write_text(
        "/*\n:name: unsupported_clocking\n:description: unsupported edge clocking skew\n"
        ":tags: clocking\n:type: simulation\n:lrm: 1800-2023 14.4\n:oracle: spec\n:spec_check: ai\n"
        ":fourstate: no\n:nondeterministic: no\n:expected_stdout: unused\n*/\n"
        "module top; bit clk; int d; clocking cb @(posedge clk); input posedge d; "
        "endclocking endmodule\n", encoding="utf-8")
    for name, test, listed, code in [
        ("unsupported_listed", None, True, 77),
        ("unsupported_not_listed", None, False, 1),
        ("listed_but_passes", "values/unique_case_violation", True, 1),
        ("passes_not_listed", "values/unique_case_violation", False, 0),
    ]:
        d = tmp / ("skips_" + name)
        d.mkdir()
        src = unsupported if test is None else ROOT / "tests/suite" / test
        for f in src.parent.glob(src.name + ".*"):
            shutil.copy(f, d / f.name)
        skips = d / "skips.txt"
        skips.write_text(f"{src.name}  # a reason\n" if listed else "", encoding="utf-8")
        expect_code("run_suite_test skips " + name,
                    run + ["--skips", str(skips), str(d / (src.name + ".sv"))], code)
    # A test outside the list's directory is skipped as before.
    outside = tmp / "skips_unsupported_listed" / "skips.txt"
    expect_code("run_suite_test skips outside_the_list",
                run + ["--skips", str(tmp / "skips_passes_not_listed" / "skips.txt"),
                       str(outside.parent / "unsupported_clocking.sv")], 77)


def timeout_test(kirimasim: str, tmp: Path) -> None:
    """Check the runner's deadline independently of the simulator's throughput."""
    wrapper = tmp / "delayed-kirimasim"
    wrapper.write_text(
        f"#!{sys.executable}\nimport os, sys, time\n"
        f"exe = {str(Path(kirimasim).resolve())!r}\n"
        "if sys.argv[1] != 'parse':\n    time.sleep(2)\n"
        "os.execv(exe, [exe, *sys.argv[1:]])\n",
        encoding="utf-8",
    )
    wrapper.chmod(0o755)
    run = [sys.executable, str(TOOLS / "run_suite_test.py"), "--kirimasim", str(wrapper)]
    src = ROOT / "tests/suite/cont/assign_basics"
    for name, value, code, message in [
        ("too_short", "1", 1, "did not finish within 1 s (:timeout:)"),
        ("not_a_number", "soon", 1, ":timeout: is 'soon', not a number of seconds"),
        ("long_enough", "600", 0, ""),
    ]:
        d = tmp / ("timeout_" + name)
        d.mkdir()
        for f in src.parent.glob(src.name + ".*"):
            shutil.copy(f, d / f.name)
        f = d / (src.name + ".sv")
        text = f.read_text(encoding="utf-8")
        header = f":nondeterministic: no\n:timeout: {value}"
        f.write_text(text.replace(":nondeterministic: no", header, 1), encoding="utf-8")
        result = subprocess.run(run + [str(f)], capture_output=True, text=True, check=False)
        if result.returncode != code or message not in result.stderr:
            failures.append(f"run_suite_test timeout {name}: expected {code} and {message!r}, "
                            f"got {result.returncode}\n{result.stderr}")


def fake_kirimasim_test(tmp: Path) -> None:
    """run_suite_test.py on stand-ins for kirimasim (TEST_SUITE.md, "What
    is judged now"): one that writes without end is stopped past the limit
    of tools/bounded_run.py and the test fails, on either stream, in
    seconds; one that writes the expected output only when it runs in an
    empty directory and is given the test by an absolute path passes, and
    so does one that writes it only when its standard input is empty, next
    to one that writes the expected output, which passes."""
    test = tmp / "limit.sv"
    test.write_text("/*\n:name: limit\n:description: d\n:tags: t\n:type: simulation\n"
                    ":lrm: 1800-2023 21.2\n:oracle: spec\n:spec_check: ai\n:fourstate: no\n"
                    ":nondeterministic: no\n:expected_stdout: hello\n*/\nmodule top;\n"
                    "endmodule\n", encoding="utf-8")
    for name, body, code, message in [
        ("expected", "sys.stdout.write('hello\\n')", 0, ""),
        ("workdir", "sys.stdout.write('hello\\n' if not os.listdir('.') and "
                    "os.path.isabs(sys.argv[-1]) else 'not in an empty directory\\n')", 0, ""),
        ("empty_stdin", "sys.stdout.write('hello\\n' if sys.stdin.read() == '' else 'input\\n')",
         0, ""),
        ("stdout", "while True: sys.stdout.write('x' * 63 + '\\n')", 1,
         "wrote more than 16 MiB to standard output"),
        ("stderr", "while True: sys.stderr.write('x' * 63 + '\\n')", 1,
         "wrote more than 16 MiB to standard error"),
    ]:
        fake = tmp / f"fake_{name}"
        fake.write_text(f"#!{sys.executable}\nimport os, sys\nif sys.argv[1] != 'parse':\n"
                        f"    {body}\n", encoding="utf-8")
        fake.chmod(0o755)
        try:
            # Given standard input that is not empty, which the test must not see.
            p = subprocess.run([sys.executable, str(TOOLS / "run_suite_test.py"), "--kirimasim",
                                str(fake), str(test)], input="not empty\n", capture_output=True,
                               text=True, check=False, timeout=120)
        except subprocess.TimeoutExpired:
            failures.append(f"run_suite_test fake kirimasim {name}: did not end in 120 s")
            continue
        if p.returncode != code or message not in p.stderr:
            failures.append(f"run_suite_test fake kirimasim {name}: exit code {p.returncode}, "
                            f"expected {code} and {message!r}\n{p.stderr[-2000:]}")


def external_judge_test(tmp: Path) -> None:
    """External metadata, output and refusal rules of TEST_SUITE.md."""
    test = tmp / "external.sv"
    exe = tmp / "external-probe"
    header = ("/*\n:name: external\n:description: d\n:tags: t\n:type: simulation\n"
              ":lrm: 1800-2023 20.17.2\n:oracle: spec\n:spec_check: ai\n:fourstate: no\n"
              ":nondeterministic: no\n")
    output = ":expected_stdout: ok\n"
    selector = ":requires_vectored_select: yes\n"
    refusal = "x.sv:3:7: error: bit-selects and part-selects of vectored nets are disallowed"
    unsupported = "x.sv:3:7: error: unsupported: feature"
    wave = ":wave_expected: @view\n:wave_formats: vcd\n"
    (tmp / "view").write_text("timescale=1ns\nscope t\nvar wire 2 t.a\nvar wire 2 t.b\n"
                             "t=0 t.a=01 t.b=01\nt=2 t.a=zz t.b=zz\n")
    vcd = ("$timescale 1 ns $end\n$scope module t $end\n$var wire 2 ! a $end\n"
           "$var wire 2 ! b $end\n$upscope $end\n$enddefinitions $end\n"
           "#0\nb1 !\n#1\nb1 !\n#2\nbz !\n")
    trace = "RETURN_BEGIN\nt.outer (here.sv:1)\nt (here.sv:2)\nRETURN_END"
    for case, items, parse, run, want in [
        ("override", output + ":expected_stdout_kirimasim: own\n", "", "print('own')", 0),
        ("override mismatch", output + ":expected_stdout_kirimasim: own\n", "", "print('ok')", 1),
        ("fallback", output + ":expected_stdout_icarus: other\n", "", "print('ok')", 0),
        ("no result", ":expected_stdout_icarus: other\n", "", "sys.exit(5)", 77),
        ("single", output + ":args: --compilation-unit=single\n",
         "assert '--single-unit' in sys.argv", "assert '--single-unit' in sys.argv;print('ok')", 0),
        ("default", output + ":args: --compilation-unit=per-file\n",
         "assert '--single-unit' not in sys.argv", "print('ok')", 0),
        ("parse refusal", output, f"sys.exit({unsupported!r})", "", 1),
        ("positioned", output, f"print({unsupported!r},file=sys.stderr);sys.exit(2)", "", 77),
        ("vectored", output + selector, f"print({refusal!r},file=sys.stderr);sys.exit(2)", "", 77),
        ("unexpected", output, f"print({refusal!r},file=sys.stderr);sys.exit(2)", "", 1),
        ("matched error", output + ":expected_stderr_regex: wanted\n",
         "print('ok');print('wanted',file=sys.stderr);sys.exit(2)", "", 0),
        ("different error", output + ":expected_stderr_regex: wanted\n",
         "print('ok');print('another',file=sys.stderr);sys.exit(2)", "", 1),
        ("internal", output + ":expected_exit: nonzero\n", "", "print('ok');sys.exit(3)", 1),
        ("exit", output + ":expected_exit: 0\n", "", "print('ok');sys.exit(1)", 1),
        ("trace", ":expected_stdout: returned=outer\n", "", f"print({trace!r})", 0),
        ("frames", ":expected_stdout: returned=inner\n", "", f"print({trace!r})", 1),
        ("missing wave", output + wave, "", "print('ok')", 1),
        ("alias", output + wave, "", f"open('v.vcd','w').write({vcd!r});print('ok')", 0),
        ("different wave", output + wave, "",
         f"open('v.vcd','w').write({vcd.replace('bz', 'bx')!r});print('ok')", 1),
        ("missing fst", output + ":fst_file: a.fst\n", "", "print('ok')", 1),
        ("fst", output + ":fst_file: a.fst\n", "",
         "assert '--wave=a.fst' in sys.argv;open('a.fst','w').write('x');print('ok')", 0),
    ]:
        test.write_text(header + items + "*/\nmodule m;initial $stacktrace;endmodule\n")
        exe.write_text(f"#!{sys.executable}\nimport sys\n"
                       "assert not any(a.startswith('--compilation-unit=') for a in sys.argv)\n"
                       f"if sys.argv[1]=='parse':\n    {parse or 'pass'}\nelse:\n    {run or 'pass'}\n")
        exe.chmod(0o755)
        p = subprocess.run([sys.executable, str(TOOLS / "run_suite_test.py"), "--kirimasim",
                            str(exe), str(test)], capture_output=True, text=True, timeout=30)
        if p.returncode != want:
            failures.append(f"external {case}: exit {p.returncode}, expected {want}\n{p.stderr}")


def suite_test(kirimasim: str, tmp: Path) -> None:
    """run_suite_test.py on a copy of values/unique_case_violation."""
    src = ROOT / "tests/suite/values/unique_case_violation"
    run = [sys.executable, str(TOOLS / "run_suite_test.py"), "--kirimasim", kirimasim]

    def case(name: str, edit, want_ok: bool) -> None:
        d = tmp / name
        d.mkdir()
        for ext in (".sv", ".expected", ".stderr"):
            shutil.copy(src.with_suffix(ext), d / ("unique_case_violation" + ext))
        edit(d / "unique_case_violation")
        expect("run_suite_test " + name, run + [str(d / "unique_case_violation.sv")], want_ok)

    def sub(ext: str, old: str, new: str):
        def edit(base: Path) -> None:
            f = base.with_suffix(ext)
            text = f.read_text(encoding="utf-8")
            assert old in text, (ext, old)
            f.write_text(text.replace(old, new, 1), encoding="utf-8")
        return edit

    case("unchanged", lambda base: None, True)
    case("blank_lines_ignored", sub(".expected", "\n", "\n\n  \n"), True)
    case("stdout_changed", sub(".expected", "hit=1", "hit=2"), False)
    case("exit_changed", sub(".sv", ":expected_stderr:", ":expected_exit: 1\n:expected_stderr:"),
         False)
    case("stderr_changed", sub(".stderr", "@ 2ns", "@ 1ns"), False)
    case("stderr_line_added", sub(".stderr", "\n", "\nunique_case_violation.sv:1: warning: x\n"),
         False)

    def both(*edits):
        def edit(base: Path) -> None:
            for e in edits:
                e(base)
        return edit

    # A header that is not read as written (tools/suite_header.py); the
    # lines stay where they were, so that nothing else fails.
    case("header_not_first", sub(".sv", "/*\n", "/* note */ /*\n"), False)
    case("type_misspelt", sub(".sv", ":type: simulation", ":type: simulaton"), False)
    case("item_misspelt", sub(".sv", ":expected_stderr:", ":expected_sterr:"), False)
    case("required_missing", sub(".sv", ":lrm: 1800-2023", "lrm 1800-2023"), False)
    case("yes_no", sub(".sv", ":fourstate: no", ":fourstate: maybe"), False)
    # Allowed outputs of a nondeterministic test: an empty one is a mistake.
    nondeterministic = sub(".sv", ":nondeterministic: no", ":nondeterministic: yes")

    def before(text: str):
        def edit(base: Path) -> None:
            f = base.with_suffix(".expected")
            f.write_text(text + f.read_text(encoding="utf-8"), encoding="utf-8")
        return edit

    case("other_allowed_output", both(nondeterministic, before("x\n---\n")), True)
    case("empty_allowed_output", both(nondeterministic, before("---\n")), False)


def severity_test(kirimasim: str, tmp: Path) -> None:
    """run_suite_test.py on a copy of proc/severity_tasks: the fatal and info
    lines are compared too (TEST_SUITE.md, :expected_stderr:)."""
    src = ROOT / "tests/suite/proc/severity_tasks"
    run = [sys.executable, str(TOOLS / "run_suite_test.py"), "--kirimasim", kirimasim]

    def case(name: str, old: str, new: str, want_ok: bool) -> None:
        d = tmp / ("severity_" + name)
        d.mkdir()
        for ext in (".sv", ".expected", ".stderr"):
            shutil.copy(src.with_suffix(ext), d / ("severity_tasks" + ext))
        f = d / "severity_tasks.stderr"
        text = f.read_text(encoding="utf-8")
        assert old in text, old
        f.write_text(text.replace(old, new, 1), encoding="utf-8")
        expect("run_suite_test severity " + name, run + [str(d / "severity_tasks.sv")], want_ok)

    case("unchanged", "", "", True)
    case("info_line_missing", "severity_tasks.sv:32: info: info 4 [top.main @ 0ps]\n", "", False)
    case("fatal_line_changed", "fatal: fatal 4", "fatal: fatal 5", False)


def items_test(kirimasim: str, tmp: Path) -> None:
    """run_suite_test.py with the items of the test suite repository
    (TEST_SUITE.md, added 2026-10-21): :expected_stderr_regex: on an illegal
    design and on a run, nonzero of :expected_exit:, :files:, and :dpi_c: or
    :vpi_c:, each next to a change that must fail."""
    run = [sys.executable, str(TOOLS / "run_suite_test.py"), "--kirimasim", kirimasim]

    def copy(name: str, test: str, old: str, new: str) -> Path:
        d = tmp / ("items_" + name)
        d.mkdir()
        src = ROOT / "tests/suite" / test
        for f in src.parent.glob(src.name + ".*"):
            shutil.copy(f, d / f.name)
        f = d / (src.name + ".sv")
        text = f.read_text(encoding="utf-8")
        assert old in text, old
        f.write_text(text.replace(old, new, 1), encoding="utf-8")
        return f

    illegal = "proc/task_write_direct_comb"
    error = (":expected_error: 21:15: error: variable 't' driven by always_comb procedure "
             "cannot be written to by any other process")
    # Each change takes the place of a header line, so that the lines of
    # the design, which the messages name, stay where they were.
    for name, old, new, want_ok in [
        ("regex_at_the_place", error, r":expected_stderr_regex: task_write_direct_comb\.sv:21:",
         True),
        ("regex_elsewhere", error, r":expected_stderr_regex: task_write_direct_comb\.sv:20:",
         False),
        ("regex_and_error", ":issue: 21", ":expected_stderr_regex: :21:", True),
        ("regex_and_error_elsewhere", ":issue: 21", ":expected_stderr_regex: :20:", False),
        ("neither", error, ":issue: 21", False),
        ("regex_not_a_regex", error, ":expected_stderr_regex: (", False),
        # An item given twice, with the same value or with another one
        # before the one that holds.
        ("item_twice", ":generator: gen_task_write_matrix.py@2", ":issue: 21", False),
        ("error_twice", ":issue: 21", ":expected_error: 20:15: error: another message", False),
    ]:
        expect("run_suite_test items " + name, run + [str(copy(name, illegal, old, new))],
               want_ok)

    passes = "values/unique_case_violation"  # exits 0, with a warning
    stderr = ":expected_stderr: @unique_case_violation.stderr"
    fatal = "proc/severity_tasks"            # exits 1
    for name, test, old, new, want_ok in [
        ("nonzero_of_1", fatal, ":expected_exit: 1", ":expected_exit: nonzero", True),
        ("nonzero_of_0", passes, stderr, ":expected_exit: nonzero", False),
        ("exit_a_word", fatal, ":expected_exit: 1", ":expected_exit: some", False),
        ("run_regex_matches", passes, stderr,
         r":expected_stderr_regex: :31: warning: unique case", True),
        ("run_regex_misses", passes, stderr,
         r":expected_stderr_regex: :31: error: unique case", False),
    ]:
        expect("run_suite_test items " + name, run + [str(copy(name, test, old, new))], want_ok)

    # Explicitly disabled DPI follows the same skip ledger as unsupported HDL.
    for name, listed, code in [("c_code_outside", None, 77), ("c_code_listed", True, 77),
                               ("c_code_not_listed", False, 1)]:
        f = copy(name, passes, stderr, ":dpi_c: @app.c")
        args = ["--no-dpi-calls"]
        if listed is not None:
            skips = f.parent / "skips.txt"
            skips.write_text("unique_case_violation  # a reason\n" if listed else "",
                             encoding="utf-8")
            args.extend(["--skips", str(skips)])
        expect_code("run_suite_test items " + name, run + args + [str(f)], code)

    # C compiler failures and missing inputs are test failures even outside the ledger.
    for key in ("dpi_c", "vpi_c"):
        f = copy(key + "_fixture", passes, stderr, f":{key}: @app.c")
        expect_code("missing " + key + " source", run + [str(f)], 1)
        app = f.parent / "app.c"
        app.write_text("#error deliberate fixture failure\n")
        expect_code("broken " + key + " source", run + [str(f)], 1)

    # The library must actually execute for the expected output to be produced.
    vpi_source = (
        '#include <vpi_user.h>\n'
        'static PLI_INT32 hello(PLI_BYTE8 *data) { (void)data; vpi_printf("VPI called\\n"); return 0; }\n'
        'static void start(void) { s_vpi_systf_data f = {0}; f.type=vpiSysTask; '
        'f.tfname="$fixture_hello"; f.calltf=hello; vpi_register_systf(&f); }\n'
        'void (*vlog_startup_routines[])(void) = {start, 0};\n')
    f = copy("live_vpi", passes, stderr, ":vpi_c: @app.c")
    (f.parent / "app.c").write_text(vpi_source)
    # Add a final call so its position after the design's existing output is fixed.
    f.write_text(f.read_text().replace("endmodule", "final $fixture_hello();\nendmodule", 1))
    expected = f.with_suffix(".expected")
    expected.write_text(expected.read_text().rstrip("\n") + "\nVPI called\n")
    for flags in ([], ["--sir-roundtrip"], ["--execution-cache", str(tmp / "foreign-cache")]):
        expect_code("VPI fixture " + repr(flags[:1]), run + flags + [str(f)], 0)

    # :files: gives a source before the test and an included file's directory.
    d = tmp / "items_files"
    (d / "inc").mkdir(parents=True)
    (d / "files_part.sv").write_text("module files_part(output int v);\n  assign v = 3;\n"
                                     "endmodule\n", encoding="utf-8")
    (d / "inc" / "files_add.svh").write_text("localparam int ADD = 4;\n", encoding="utf-8")
    header = ("/*\n:name: files\n:description: d\n:tags: t\n:type: simulation\n"
              ":lrm: 1800-2023 22.4\n:oracle: spec\n:spec_check: ai\n:fourstate: no\n"
              ":nondeterministic: no\n:expected_stdout: 7\n{files}*/\n")
    body = ("`include \"files_add.svh\"\nmodule top;\n  int v;\n  files_part p(v);\n"
            "  initial #1 $display(\"%0d\", v + ADD);\nendmodule\n")
    for name, files, want_ok in [("files", ":files: files_part.sv inc/files_add.svh\n", True),
                                 ("files_without_source", ":files: inc/files_add.svh\n", False),
                                 ("files_without_include", ":files: files_part.sv\n", False)]:
        f = d / f"test_{name}.sv"
        f.write_text(header.format(files=files) + body, encoding="utf-8")
        expect("run_suite_test items " + name, run + [str(f)], want_ok)

    # With stand-ins for kirimasim whose parse accepts everything: an
    # illegal design rejected after slang, or stopped there as unsupported,
    # and :args:, given to the run only, after the test's file.
    d = tmp / "items_fake"
    d.mkdir()
    late = ("/*\n:name: late\n:description: d\n:tags: t\n:type: elaboration\n"
            ":lrm: 1800-2023 9.2.2.2\n:oracle: spec\n:spec_check: ai\n:fourstate: no\n"
            ":nondeterministic: no\n:should_fail_because: r\n{regex}*/\nmodule top;\nendmodule\n")
    plusargs = ("/*\n:name: plusargs\n:description: d\n:tags: t\n:type: simulation\n"
                ":lrm: 1800-2023 21.6\n:oracle: spec\n:spec_check: ai\n:fourstate: no\n"
                ":nondeterministic: no\n:expected_stdout: hello\n{args}*/\nmodule top;\n"
                "endmodule\n")
    for name, body, text, code in [
        ("late_error", "sys.stderr.write(sys.argv[-1] + ':3:1: error: rejected\\n'); sys.exit(2)",
         late.format(regex=":expected_stderr_regex: test_late_error\\.sv:3:\n"), 0),
        ("late_error_elsewhere",
         "sys.stderr.write(sys.argv[-1] + ':3:1: error: rejected\\n'); sys.exit(2)",
         late.format(regex=":expected_stderr_regex: test_late_error_elsewhere\\.sv:4:\n"), 1),
        ("late_unsupported", "sys.stderr.write(sys.argv[-1] + ':3:1: error: unsupported: "
         "a thing (not implemented yet)\\n'); sys.exit(2)",
         late.format(regex=":expected_stderr_regex: test_late_unsupported\\.sv:3:\n"), 77),
        ("args", "print('hello' if sys.argv[-1] == '+a=1' and sys.argv[-2].endswith('.sv') "
         "else 'no')", plusargs.format(args=":args: +a=1\n"), 0),
        ("args_missing", "print('hello' if sys.argv[-1] == '+a=1' else 'no')",
         plusargs.format(args=""), 1),
    ]:
        fake = d / f"fake_{name}"
        fake.write_text(f"#!{sys.executable}\nimport sys\nif sys.argv[1] == 'parse':\n"
                        "    sys.exit(3 if '+a=1' in sys.argv else 0)\n"
                        f"{body}\n", encoding="utf-8")
        fake.chmod(0o755)
        test = d / f"test_{name}.sv"
        test.write_text(text, encoding="utf-8")
        expect_code("run_suite_test items fake " + name,
                    [sys.executable, str(TOOLS / "run_suite_test.py"), "--kirimasim", str(fake),
                     str(test)], code)


def diagnostic_profiles(tmp: Path) -> None:
    """The upstream profile changes one oracle, retaining strict rejection checks."""
    d = tmp / "diagnostic_profiles"
    d.mkdir()
    fixture = ROOT / "tests/suite/proc/random_seed_not_a_variable.sv"
    pinned = "18:15: error: the seed of $random is to be a variable (20.14.1)"
    upstream = "18:23: error: expression is not assignable"
    copied = d / fixture.name
    copied.write_text(fixture.read_text(encoding="utf-8"), encoding="utf-8")

    def check(name, profile, diagnostic, exit_code, wanted, test=fixture, wrong_file=False):
        fake = d / ("fake_" + name)
        where = "'other.sv'" if wrong_file else "sys.argv[-1]"
        fake.write_text(f"#!{sys.executable}\nimport sys\n"
                        f"sys.stderr.write({where} + ':' + {diagnostic!r} + '\\n')\n"
                        f"sys.exit({exit_code})\n", encoding="utf-8")
        fake.chmod(0o755)
        command = [sys.executable, str(TOOLS / "run_suite_test.py"),
                   "--kirimasim", str(fake), str(test)]
        if profile is not None:
            command += ["--diagnostic-profile", profile]
        expect_code("diagnostic profile " + name, command, wanted)

    check("default_pinned", None, pinned, 2, 0)
    check("explicit_pinned", "pinned", pinned, 2, 0)
    check("upstream", "slang-main", upstream, 2, 0)
    check("default_rejects_upstream", None, upstream, 2, 1)
    check("pinned_rejects_upstream", "pinned", upstream, 2, 1)
    check("upstream_rejects_pinned", "slang-main", pinned, 2, 1)
    check("wrong_line", "slang-main", upstream.replace("18:", "19:"), 2, 1)
    check("wrong_column", "slang-main", upstream.replace(":23:", ":22:"), 2, 1)
    check("wrong_message", "slang-main", "18:23: error: unrelated diagnostic", 2, 1)
    check("wrong_file", "slang-main", upstream, 2, 1, wrong_file=True)
    for code in (0, 1, 3, 77, 139):
        check(f"wrong_exit_{code}", "slang-main", upstream, code, 1)
    check("unregistered_pinned", "slang-main", pinned, 2, 0, test=copied)
    check("unregistered_upstream", "slang-main", upstream, 2, 1, test=copied)
    check("unknown_profile", "unknown", pinned, 2, 2)

    spec = importlib.util.spec_from_file_location("suite_diagnostics", TOOLS / "run_suite_test.py")
    runner = importlib.util.module_from_spec(spec)
    with mock.patch.object(sys, "path", [*sys.path, str(TOOLS)]):
        spec.loader.exec_module(runner)
    meta, problems = runner.read_header(fixture)
    if problems:
        failures.append(f"diagnostic profile fixture: {problems}")
    original = dict(meta)
    runner.diagnostic_metadata(fixture, meta, "slang-main")
    if meta != original:
        failures.append("diagnostic profile changed the original metadata")
    for name, changed in [("oracle", {**meta, "expected_error": "19:23: error: changed"}),
                          ("kind", {k: v for k, v in meta.items()
                                    if k != "should_fail_because"})]:
        try:
            runner.diagnostic_metadata(fixture, changed, "slang-main")
        except ValueError:
            pass
        else:
            failures.append(f"diagnostic profile silently replaced a changed {name}")


def banned(tmp: Path) -> None:
    for name, line, want_ok in [
        ("pass_string", 'puts("TEST PASSED");', False),
        ("file_name", 'if (name.ends_with("-fail.sv")) {}', False),
        ("uvm_name", 'if (cls == "uvm_test") {}', False),
        ("metadata", "bool should_fail = true;", False),
        ("waived", '// kirimasim: banned-ok needed for DPI-C\nreg("uvm_hdl_deposit");', True),
        ("clean", "int x = 1;", True),
        # Unordered containers need their waiver in all of src/, front too.
        ("unordered_front", "std::unordered_map<int, int> m;", False),
        ("unordered_front_waived",
         "// kirimasim: unordered-ok lookup only\nstd::unordered_set<int> s;", True),
        # The other waiver does not cover an unordered container.
        ("unordered_other_waiver",
         "// kirimasim: banned-ok needed for DPI-C\nstd::unordered_set<int> s;", False),
    ]:
        root = tmp / ("banned_" + name)
        (root / "src/front").mkdir(parents=True)
        (root / "src/front/x.cpp").write_text(line + "\n", encoding="utf-8")
        expect("check_banned " + name,
               [sys.executable, str(TOOLS / "check_banned.py"), "--root", str(root)], want_ok)
    # The X-macro tables are sources too.
    root = tmp / "banned_def"
    (root / "src/sir").mkdir(parents=True)
    (root / "src/sir/names.def").write_text('NAME(Deposit, "uvm_hdl_deposit")\n', encoding="utf-8")
    expect("check_banned a .def file",
           [sys.executable, str(TOOLS / "check_banned.py"), "--root", str(root)], False)


def banned_kernel(tmp: Path) -> None:
    """The constructs banned in src/kernel and src/vm, in every spelling
    (CLAUDE.md), and prose that only names them."""
    for name, line, want_ok in [
        ("shared_ptr", "std::shared_ptr<int> p;", False),
        ("shared_ptr_using", "using namespace std;\nshared_ptr<int> p;", False),
        ("make_shared", "auto p = std::make_shared<int>(1);", False),
        ("weak_ptr", "std::weak_ptr<int> w;", False),
        ("shared_from_this", "struct S : std::enable_shared_from_this<S> {};", False),
        ("pointer_cast", "auto q = std::static_pointer_cast<int>(p);", False),
        ("dynamic_cast", "auto* d = dynamic_cast<D*>(b);", False),
        ("function", "std::function<void()> f;", False),
        ("function_using", "using namespace std;\nfunction<void()> f;", False),
        ("getenv", 'const char* e = std::getenv("X");', False),
        ("typeid", "auto& t = typeid(x);", False),
        ("unordered", "std::unordered_map<int, int> m;", False),
        ("unordered_waived",
         "// kirimasim: unordered-ok lookup only\nstd::unordered_map<int, int> m;", True),
        ("unordered_using", "using namespace std;\nunordered_set<int> s;", False),
        ("unordered_alias", "namespace s = std;\ns::unordered_multimap<int, int> m;", False),
        ("unordered_include", "#include <unordered_map>", True),
        ("prose", "// a shared pointer would do; a function takes it", True),
        ("longer_name", "auto f = make_function<int>();", True),
        ("reserve_one", "list.reserve(list.size() + 1);", False),
        ("reserve_pointer", "at->reserve(at->size() + more);", False),
        ("reserve_member", "events_[i].list.reserve(events_[i].list.size() + 1);", False),
        ("reserve_half", "list.reserve(list.size() + std::max(n, list.size() / 2));", True),
        ("reserve_other", "roots.reserve(other.size() + 1);", True),
    ]:
        for where in ("src/kernel", "src/vm"):
            root = tmp / ("banned_" + name + "_" + where.split("/")[1])
            (root / where).mkdir(parents=True)
            (root / where / "x.cpp").write_text(line + "\n", encoding="utf-8")
            expect(f"check_banned {name} in {where}",
                   [sys.executable, str(TOOLS / "check_banned.py"), "--root", str(root)], want_ok)


def banned_library(tmp: Path) -> None:
    """What the libraries of the oldest supported compilers lack, in every
    C++ file, and names that only look like it."""
    for name, line, where, want_ok in [
        ("append_range", "all.append_range(more);", "src/front", False),
        ("braced_default", "take(found.value_or({}));", "src/kernel", False),
        ("named_default", "take(found.value_or(Times{}));", "src/kernel", True),
        ("own_span", "struct Part {\n    std::span<const Part> parts;\n};", "src/kernel", False),
        ("own_span_default", "struct Part {\n    std::span<const Part> parts = {};\n};",
         "src/kernel", False),
        ("own_span_defined_later",
         "struct Part {\n    std::span<const Part> parts;\n    Part(const Part&) noexcept;\n};",
         "src/kernel", True),
        ("other_span", "struct Part {\n    std::span<const Word> parts;\n};", "src/kernel", True),
        ("append_range_pointer", "all->append_range(more);", "src/vm", False),
        ("append_range_test", "all.append_range(more);", "tests/unit", False),
        ("append_range_tool", "all.append_range(more);", "tools", False),
        ("insert_range", "all.insert_range(all.begin(), more);", "src/kernel", False),
        ("from_range", "std::vector v(std::from_range, more);", "src/sir", False),
        ("ranges_to", "auto v = more | std::ranges::to<std::vector>();", "src/front", False),
        ("ranges_to_deduced", "auto v = std::ranges::to<std::vector<int>>(more);", "src/sir", False),
        ("flat_map", "std::flat_map<int, int> m;", "src/front", False),
        ("print", 'std::println("{}", x);', "src/driver", False),
        ("generator", "#include <generator>", "src/front", False),
        ("out_ptr", "open(std::out_ptr(p));", "src/driver", False),
        ("move_only_function", "std::move_only_function<void()> f;", "src/front", False),
        ("zip", "for (auto [a, b] : std::views::zip(x, y)) {}", "src/front", False),
        ("enumerate", "for (auto [i, x] : std::views::enumerate(y)) {}", "tests/unit", False),
        ("find_last", "std::ranges::find_last(x, 1);", "src/front", False),
        ("fold_left", "std::ranges::fold_left(x, 0, std::plus{});", "src/analysis", False),
        ("waived", "// kirimasim: banned-ok behind a test macro\nall.append_range(more);",
         "src/front", True),
        ("own_name", "const auto range = appendRange(all, more);", "src/front", True),
        ("string_find_last", "const auto dot = name.find_last_of('.');", "src/front", True),
        ("contains", "std::ranges::contains(all, 1);", "src/front", True),
        ("expected", "std::expected<int, int> e;", "src/front", True),
        ("printf", 'std::printf("%d", x);', "src/driver", True),
        ("chunk_by", "x | std::views::chunk_by(same);", "src/front", True),
    ]:
        root = tmp / ("library_" + name)
        (root / where).mkdir(parents=True)
        (root / where / "x.cpp").write_text(line + "\n", encoding="utf-8")
        expect(f"check_banned {name} in {where}",
               [sys.executable, str(TOOLS / "check_banned.py"), "--root", str(root)], want_ok)


def banned_c(tmp: Path) -> None:
    """C files that only the headers of macOS accept as C11."""
    for name, text, want_ok in [
        ("no_header", "void f(int* a) { qsort(a, 1, 4, 0); }", False),
        ("other_header", "#include <string.h>\nvoid f(int* a) { free(a); }", False),
        ("header", "#include <stdlib.h>\nvoid f(int* a) { qsort(a, 1, 4, 0); }", True),
        ("beside", '#include "own.h"\nvoid f(int* a) { free(a); }', True),
        ("posix", "#include <string.h>\nchar* f(char* a) { return strdup(a); }", False),
        ("posix_asked", "#define _POSIX_C_SOURCE 200809L\n#include <string.h>\n"
                        "char* f(char* a) { return strdup(a); }", True),
        ("comment", "/* strdup(a) and\n free(a) */ int x; // free(a)", True),
        ("string", 'const char* f(void) { return "free(a)"; }', True),
        ("member", "void f(struct own* a) { a->free(a); }", True),
        ("own_name", "void f(int* a) { my_free(a); }", True),
    ]:
        root = tmp / ("c_" + name)
        (root / "tests/probes").mkdir(parents=True)
        (root / "tests/probes/x.c").write_text(text + "\n", encoding="utf-8")
        (root / "tests/probes/own.h").write_text("#include <stdlib.h>\n", encoding="utf-8")
        expect(f"check_banned {name} in C",
               [sys.executable, str(TOOLS / "check_banned.py"), "--root", str(root)], want_ok)


def banned_state(tmp: Path) -> None:
    """RUNTIME_ABI.md 9.3: outside inputs, ending the process and the
    process's output, banned in src/ but the driver; abort and the like,
    banned in the driver too; and calls that only look like them."""
    for name, line, where, want_ok in [
        ("getenv_front", 'const char* e = std::getenv("X");', "src/front", False),
        ("getenv_sir", 'const char* e = getenv("X");', "src/sir", False),
        ("getenv_driver", 'const char* e = std::getenv("X");', "src/driver", True),
        ("setenv", 'setenv("X", "1", 1);', "src/front", False),
        ("locale", 'std::setlocale(LC_ALL, "");', "src/kernel", False),
        ("std_locale", "std::locale l;", "src/vm", False),
        ("system_clock", "auto t = std::chrono::system_clock::now();", "src/kernel", False),
        ("std_time", "auto t = std::time(nullptr);", "src/vm", False),
        ("localtime", "auto* tm = localtime(&t);", "src/front", False),
        ("random_device", "std::random_device rd;", "src/kernel", False),
        ("rand", "int r = rand();", "src/vm", False),
        ("srand", "srand(1);", "src/kernel", False),
        ("getpid", "auto seed = getpid();", "src/kernel", False),
        ("exit", "std::exit(1);", "src/kernel", False),
        ("exit_unqualified", "exit(1);", "src/front", False),
        ("quick_exit", "std::quick_exit(1);", "src/vm", False),
        ("exit_driver", "std::_Exit(130);", "src/driver", True),
        ("abort", "std::abort();", "src/kernel", False),
        ("abort_driver", "std::abort();", "src/driver", False),
        ("terminate", "std::terminate();", "src/vm", False),
        ("assert", "assert(x > 0);", "src/front", False),
        ("cassert", "#include <cassert>", "src/kernel", False),
        ("stdout", "std::fwrite(p, 1, n, stdout);", "src/kernel", False),
        ("stderr", "std::fputs(s, stderr);", "src/vm", False),
        ("cout", "std::cout << x;", "src/front", False),
        ("printf", 'std::printf("%d", x);', "src/vm", False),
        ("puts", 'puts("x");', "src/kernel", False),
        ("print", 'std::println("{}", x);', "src/kernel", False),
        ("stdout_driver", "std::fputs(s, stdout);", "src/driver", True),
        ("stdout_waived", "// kirimasim: banned-ok the defaults\nf(stdout);", "src/kernel", True),
        # Names that only look like the banned ones.
        ("member_time", "const auto now = sched_.time();", "src/vm", True),
        ("member_exit", "terminate(Op::Br, {Operand::block(*n.exit)}, sl);", "src/front", True),
        ("fprintf_given", 'std::fprintf(to_.err, "%s", s);', "src/kernel", True),
        ("snprintf", "std::snprintf(b, sizeof b, \"%d\", x);", "src/kernel", True),
        ("static_assert", "static_assert(sizeof(int) == 4);", "src/kernel", True),
        ("operand_random", "int r = op.random(seed);", "src/vm", True),
    ]:
        root = tmp / ("state_" + name)
        (root / where).mkdir(parents=True)
        (root / where / "x.cpp").write_text(line + "\n", encoding="utf-8")
        expect(f"check_banned {name} in {where}",
               [sys.executable, str(TOOLS / "check_banned.py"), "--root", str(root)], want_ok)


def global_state(tmp: Path) -> None:
    """check_global_state.py: each suppression of the global-state checks in
    src/ has its line in the allowlist, and each line its suppression
    (RUNTIME_ABI.md 9.4)."""
    both = "cppcoreguidelines-avoid-non-const-global-variables,custom-kirimasim-global-state"
    flag = f"// NOLINTNEXTLINE({both})\nvolatile std::sig_atomic_t flag = 0;\n"
    entry = "src/driver/main.cpp | flag | 9.4 item 3 | the flag of SIGINT\n"
    for name, source, allowlist, want_ok in [
        ("listed", flag, entry, True),
        ("same_line", f"volatile int flag = 0;  // NOLINT({both})\n", entry, True),
        ("not_listed", flag, "", False),
        ("other_name", flag.replace("flag =", "other ="), entry, False),
        ("no_suppression", "int x = 0;\n", entry, False),
        ("listed_twice", flag, entry + entry, False),
        ("no_item", flag, "src/driver/main.cpp | flag | the flag of SIGINT\n", False),
        ("bare_nolint", "int f();  // NOLINT\n", "", False),
        ("pattern", "// NOLINTNEXTLINE(custom-*)\nint x = 0;\n", "", False),
        ("everything", "// NOLINTNEXTLINE(*)\nint x = 0;\n", "", False),
        ("begin", f"// NOLINTBEGIN({both})\nint x = 0;\n// NOLINTEND({both})\n", "", False),
        ("other_check", "int f();  // NOLINT(bugprone-unused-return-value)\n", "", True),
    ]:
        root = tmp / ("global_" + name)
        (root / "src/driver").mkdir(parents=True)
        (root / "tools").mkdir()
        (root / "src/driver/main.cpp").write_text(source, encoding="utf-8")
        (root / "tools/global_state_allowlist.txt").write_text("# header\n" + allowlist,
                                                              encoding="utf-8")
        expect("check_global_state " + name,
               [sys.executable, str(TOOLS / "check_global_state.py"), "--root", str(root)],
               want_ok)


def simulation_outputs(tmp: Path) -> None:
    with mock.patch.object(sys, "path", [*sys.path, str(TOOLS)]):
        import compare_simulation
    case = ("fixture", "default", (), False)
    def simulator(name, version, date, bit):
        path = tmp / name
        header = f"$date\n\t{date}\n$end\n$version\n\tkirimasim {version}\n$end\n"
        contents = header + "$enddefinitions $end\n#0\n" + bit + "!\n"
        path.write_text(f"#!{sys.executable}\nfrom pathlib import Path\n"
                        f"Path('from-design.vcd').write_bytes({contents.encode()!r})\n")
        path.chmod(0o700)
        return path
    old = simulator("compare-old", "0.1.2", "day one", "0")
    new = simulator("compare-new", "0.1.3", "day two", "0")
    if compare_simulation.compare(case, old, new) is not None:
        failures.append("simulation comparison treats a VCD build header as a signal change")
    simulator("compare-new", "0.1.3", "day two", "1")
    diff = compare_simulation.compare(case, old, new)
    if diff is None or diff["differences"] != ["from-design.vcd"]:
        failures.append("simulation comparison missed a waveform written by the design")
    wave = ("fixture", "wave", (), True)
    diff = compare_simulation.compare(wave, old, old)
    if diff is None or "missing compare.vcd" not in diff["differences"]:
        failures.append("simulation comparison accepted two missing requested waveforms")

    def instrumented(path, changes, steps):
        path.write_text(f"#!{sys.executable}\nimport json, sys\n"
                        "print('kirimasim: info: kirimasim 1 seed=19 args: ' + "
                        "' '.join(sys.argv[1:]), file=sys.stderr)\n"
                        "print('done')\n"
                        f"print(json.dumps({{'slot.changes': {changes}, 'vm.instrs': {steps}}}))\n")
        path.chmod(0o700)
    mode_case = ("counter", "portable", ("design.sv",), False)
    instrumented(old, 17, 200)
    instrumented(new, 17, 10)
    def check():
        return compare_simulation.compare(mode_case, old, new, ["--vm"], ["--native"], "portable")
    if check() is not None:
        failures.append("tier comparison rejected a mode flag or tier-specific instruction count")
    instrumented(new, 18, 10)
    if check() is None:
        failures.append("tier comparison accepted a changed portable counter")


def svtests_judgment() -> None:
    with mock.patch.object(sys, "path", [*sys.path, str(TOOLS)]):
        import svtests
    for expression, expected in [
        ("((-1 << 8) + 2 == -254) and ('Test' in 'Test case')", True),
        ("(3.0 > 3) or (5 != 5)", False),
        ("(False)", False), ("(True)", True),
        ("unknown()", False), ("'data'.upper()", False),
    ]:
        if svtests.assert_ok(":assert: " + expression) != expected:
            failures.append(f"sv-tests assertion misjudged: {expression}")
    for code, expected in [(2, True), (-11, False), (139, False), (svtests.TIMEOUT_RC, False)]:
        if svtests.judge(code, "", True, True) != expected:
            failures.append(f"sv-tests expected failure misjudged for status {code}")


def bench_report(tmp: Path) -> None:
    """bench_report.py (PERFORMANCE.md 5.1): a warning for each value worse
    than the median of the last seven nights by its limit, none for the
    others, and exit code 0 either way."""
    def record(seconds: float, mib: float) -> dict:
        return {"results": {"kirimasim": {"d": {"simulation_seconds": seconds,
                                                "max_rss_mib": mib}}}}
    same = [(1.0, 10.0)] * 3
    for name, past, now, build, want in [
        ("same", same, (1.0, 10.0), 100.0, set()),
        ("time_below", same, (1.14, 10.0), 100.0, set()),
        ("time_at_limit", same, (1.15, 10.0), 100.0, {"d seconds"}),
        ("rss", same, (1.0, 11.5), 100.0, {"d MiB"}),
        ("build_below", same, (1.0, 10.0), 124.0, set()),
        ("build_at_limit", same, (1.0, 10.0), 125.0, {"build seconds"}),
        ("median_not_mean", [(1.0, 10.0), (9.0, 10.0), (1.0, 10.0)], (1.2, 10.0), 100.0,
         {"d seconds"}),
        # Eight nights: the oldest one is left out, or the median would be 5.5.
        ("last_seven", [(10.0, 10.0)] * 4 + [(1.0, 10.0)] * 4, (1.2, 10.0), 100.0,
         {"d seconds"}),
        ("no_history", [], (5.0, 10.0), 100.0, set()),
    ]:
        root = tmp / ("bench_" + name)
        for i, (seconds, mib) in enumerate(past):
            night = root / "history" / str(i)
            night.mkdir(parents=True)
            (night / "nightly.json").write_text(json.dumps(
                {"date": f"2026-10-{i + 1:02d}T00:00:00Z", "commit": "c", "build_seconds": 100.0,
                 "results": record(seconds, mib)}), encoding="utf-8")
        root.mkdir(parents=True, exist_ok=True)
        (root / "results.json").write_text(json.dumps(record(*now)), encoding="utf-8")
        p = subprocess.run([sys.executable, str(TOOLS / "bench_report.py"),
                            "--results", str(root / "results.json"),
                            "--build-seconds", str(build), "--commit", "0123456789ab",
                            "--out", str(root / "out" / "nightly.json"),
                            "--history", str(root / "history")],
                           capture_output=True, text=True, check=False)
        got = {line.removeprefix("::warning::benchmark ").split(":")[0]
               for line in p.stdout.splitlines() if line.startswith("::warning::benchmark ")}
        if p.returncode != 0 or got != want or not (root / "out" / "nightly.json").is_file():
            failures.append(f"bench_report {name}: exit code {p.returncode}, warnings "
                            f"{sorted(got)}, expected {sorted(want)}\n{p.stdout}{p.stderr}")


def bench_tool(tmp: Path) -> None:
    """bench.py (PERFORMANCE.md 5): with stand-in simulators, a result line
    that differs, a count that does not reach the design, a run that fails
    and a build that fails each make it exit 1 and record the step, and an
    honest stand-in passes."""
    expect = "comb_chain n=3000000 sum=d3369c10"
    for name, body, option, want_stage in [
        ("honest", f"print('{expect}' if n == 3000000 else f'comb_chain n={{n}} sum=0')",
         "--kirimasim", None),
        ("mismatch", "print(f'comb_chain n={n} sum=0')", "--kirimasim", "output"),
        ("count_ignored", f"print('{expect}')", "--kirimasim", "output"),
        ("exit_code", "sys.exit(3)", "--kirimasim", "warmup"),
        ("build_fails", "sys.exit(1)", "--iverilog", "build"),
    ]:
        root = tmp / ("bench_tool_" + name)
        root.mkdir()
        fake = root / "sim"
        fake.write_text("#!/usr/bin/env python3\nimport sys\n"
                        "n = next((int(a[3:]) for a in sys.argv if a.startswith('+n=')), 0)\n"
                        + body + "\n", encoding="utf-8")
        fake.chmod(0o755)
        p = subprocess.run([sys.executable, str(TOOLS / "bench.py"), option, str(fake),
                            "--only", "comb_chain", "--runs", "1", "--out", str(root / "out")],
                           capture_output=True, text=True, check=False)
        tool = "kirimasim" if option == "--kirimasim" else "icarus"
        try:
            r = json.loads((root / "out" / "results.json").read_text())["results"][tool][
                "comb_chain"]
        except (OSError, KeyError, ValueError):
            r = {}
        got = r.get("stage") if "error" in r else None
        if (p.returncode == 0) != (want_stage is None) or got != want_stage:
            failures.append(f"bench.py {name}: exit code {p.returncode}, stage {got!r}, "
                            f"expected {want_stage!r}\n{p.stdout}{p.stderr}")
    # On Linux, the maximum RSS is the program's own, not that of the Python
    # process that started it: a small shell stand-in stays far below it.
    if not sys.platform.startswith("linux"):
        return
    root = tmp / "bench_tool_rss"
    root.mkdir()
    fake = root / "sim"
    fake.write_text("#!/bin/sh\nsleep 0.2\nfor a; do case $a in +n=*) n=${a#+n=};; esac; done\n"
                    f"if [ \"$n\" = 3000000 ]; then echo '{expect}'; "
                    "else echo \"comb_chain n=$n sum=0\"; fi\n", encoding="utf-8")
    fake.chmod(0o755)
    p = subprocess.run([sys.executable, str(TOOLS / "bench.py"), "--kirimasim", str(fake),
                        "--only", "comb_chain", "--runs", "1", "--out", str(root / "out")],
                       capture_output=True, text=True, check=False)
    try:
        rss = json.loads((root / "out" / "results.json").read_text())["results"][
            "kirimasim"]["comb_chain"]["max_rss_mib"]
    except (OSError, KeyError, ValueError):
        rss = None
    if p.returncode != 0 or rss is None or rss >= 8:
        failures.append(f"bench.py rss: exit code {p.returncode}, maximum RSS {rss!r} MiB, "
                        f"expected the shell's, under 8 MiB\n{p.stdout}{p.stderr}")


def suite_files(tmp: Path) -> None:
    for name, files, skips, want_ok in [
        ("paired", ["a.sv", "a.expected", "a.stderr"], "", True),
        ("orphan", ["a.sv", "b.expected"], "", False),
        # The list of allowed skips names tests that exist, once, with a reason.
        ("skip_listed", ["a.sv"], "x/a  # a reason\n", True),
        ("skip_of_no_test", ["a.sv"], "x/b  # a reason\n", False),
        ("skip_without_reason", ["a.sv"], "x/a\n", False),
        ("skip_twice", ["a.sv"], "x/a  # a reason\nx/a  # again\n", False),
    ]:
        root = tmp / ("files_" + name)
        (root / "tests/suite/x").mkdir(parents=True)
        (root / "tests/dump_sir").mkdir(parents=True)
        for f in files:
            (root / "tests/suite/x" / f).write_text("", encoding="utf-8")
        if skips:
            (root / "tests/suite/skips.txt").write_text(skips, encoding="utf-8")
        expect("check_suite_files " + name,
               [sys.executable, str(TOOLS / "check_suite_files.py"), "--root", str(root)],
               want_ok)


def perfcount(kirimasim: str, tmp: Path) -> None:
    test = "tests/suite/sched/nba_order_same_proc.sv"
    real = json.loads((ROOT / "tests/perf_counts/expected.json").read_text(encoding="utf-8"))
    base = real[test]
    for name, change, header, want_ok in [
        ("unchanged", {}, None, True),
        ("budget_exceeded", {"proc.wakeups": base["proc.wakeups"] // 2}, None, False),
        ("end_reason", {"sim.end_reason": "finish"}, None, False),
        # The exit code of the run, and the header, are checked too.
        ("exit_code", {}, (":nondeterministic:", ":expected_exit: 1\n:nondeterministic:"), False),
        ("header", {}, (":lrm:", ":lrn:"), False),
    ]:
        root = ROOT
        if header:
            root = tmp / f"perf_{name}_root"
            (root / test).parent.mkdir(parents=True)
            text = (ROOT / test).read_text(encoding="utf-8")
            assert header[0] in text, header
            (root / test).write_text(text.replace(header[0], header[1], 1), encoding="utf-8")
        exp = tmp / f"perf_{name}.json"
        exp.write_text(json.dumps({test: {**base, **change}}), encoding="utf-8")
        expect("perfcount_check " + name,
               [sys.executable, str(TOOLS / "perfcount_check.py"), "--kirimasim", kirimasim,
                "--expected", str(exp), "--root", str(root)], want_ok)


def expected_change(tmp: Path) -> None:
    """check_expected_change.py on a scratch repository: a change under src/
    may not come with a change to an existing line of an expectation."""
    repo = tmp / "expected_change"
    repo.mkdir()

    def git(*args: str) -> None:
        # No maintenance left running, which would write while the scratch is removed.
        subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=",
                        "-c", "maintenance.auto=false", *args], cwd=repo,
                       check=True, capture_output=True)

    def write(files: dict[str, str]) -> None:
        for path, text in files.items():
            (repo / path).parent.mkdir(parents=True, exist_ok=True)
            (repo / path).write_text(text, encoding="utf-8")

    git("init", "-q")
    write({"src/a.cpp": "int a;\n", "tests/suite/t.sv": "module t; endmodule\n",
           "tests/suite/t.expected": "out\n", "tests/suite/t.stderr": "warning\n",
           "tests/suite/n.expected": "a\n", "tests/suite/n.choice": "a\n",
           "tests/suite/d.expected": "--- not a separator\n",
           "tests/cli/m/c.warnings": "24:18\n", "tests/cli/p.stdout": "leaf\n",
           "tests/cli/u.accepted": "case_a\n", "tests/gates/g.txt": "suite/t\n",
           "tests/suite/skips.txt": "# allowed skips\nu  # a reason\n"})
    git("add", ".")
    git("commit", "-qm", "base")
    git("tag", "base")
    src = {"src/a.cpp": "int b;\n"}
    for name, files, want_ok in [
        ("src_only", src, True),
        ("expected_only", {"tests/suite/t.expected": "changed\n"}, True),
        ("src_and_expected", {**src, "tests/suite/t.expected": "changed\n"}, False),
        ("src_and_stderr", {**src, "tests/suite/t.stderr": "changed\n"}, False),
        ("src_and_new_stderr_line", {**src, "tests/suite/t.stderr": "warning\nmore\n"}, True),
        # An added "---" line allows one more result; a line added to the
        # body of an existing test changes it; .choice holds an expectation.
        ("src_and_alternative", {**src, "tests/suite/n.expected": "a\n---\nb\n"}, False),
        ("src_and_body_line",
         {**src, "tests/suite/t.sv": "module t; endmodule\nmodule u; initial $finish; endmodule\n"},
         False),
        ("src_and_inserted_line", {**src, "tests/suite/t.sv": "// a\nmodule t; endmodule\n"}, False),
        ("src_and_choice", {**src, "tests/suite/n.choice": "b\n"}, False),
        ("src_and_removed_dashes", {**src, "tests/suite/d.expected": "other\n"}, False),
        ("alternative_only", {"tests/suite/n.expected": "a\n---\nb\n"}, True),
        # The command-line matrices' expectations and the gate lists.
        ("src_and_warnings", {**src, "tests/cli/m/c.warnings": "99:99\n"}, False),
        ("src_and_stdout", {**src, "tests/cli/p.stdout": "other\n"}, False),
        ("src_and_accepted_removed", {**src, "tests/cli/u.accepted": ""}, False),
        ("src_and_accepted_added", {**src, "tests/cli/u.accepted": "case_a\ncase_b\n"}, True),
        ("src_and_gate_removed", {**src, "tests/gates/g.txt": ""}, False),
        # Allowing a skip loosens an expectation; taking one off does not.
        ("src_and_new_skip",
         {**src, "tests/suite/skips.txt": "# allowed skips\nu  # a reason\nt  # new\n"}, False),
        ("src_and_skip_removed", {**src, "tests/suite/skips.txt": "# allowed skips\n"}, True),
        ("new_skip_only", {"tests/suite/skips.txt": "# allowed skips\nu  # a reason\nt  # new\n"},
         True),
    ]:
        git("checkout", "-q", "-B", name, "base")
        write(files)
        git("commit", "-qam", name)
        expect("check_expected_change " + name,
               [sys.executable, str(TOOLS / "check_expected_change.py"), "--base", "base",
                "--head", "HEAD"], want_ok, cwd=repo)
    # --require-approval: a commit that changes a specification or an
    # existing expectation carries an Approved-by trailer.
    write({"docs/spec/S.md": "rule\n"})
    git("checkout", "-q", "-B", "with_spec", "base")
    git("add", ".")
    git("commit", "-qm", "spec base")
    git("tag", "spec")
    approved = "Approved-by: a person <person@users.noreply.github.com>"
    for name, files, trailer, flag, want_ok in [
        ("spec_no_trailer", {"docs/spec/S.md": "another rule\n"}, None, True, False),
        ("spec_with_trailer", {"docs/spec/S.md": "another rule\n"}, approved, True, True),
        ("spec_other_trailer", {"docs/spec/S.md": "another rule\n"},
         "Reviewed-by: a person <person@users.noreply.github.com>", True, False),
        ("spec_no_trailer_unchecked", {"docs/spec/S.md": "another rule\n"}, None, False, True),
        ("expected_no_trailer", {"tests/suite/t.expected": "changed\n"}, None, True, False),
        ("expected_with_trailer", {"tests/suite/t.expected": "changed\n"}, approved, True, True),
        ("new_expected_line_no_trailer", {"tests/suite/t.stderr": "warning\nmore\n"}, None, True,
         True),
        ("src_no_trailer", src, None, True, True),
        ("notes_no_trailer", {"docs/notes/n.md": "a note\n"}, None, True, True),
    ]:
        git("checkout", "-q", "-B", "approval_" + name, "spec")
        write(files)
        git("add", ".")
        message = ["-m", name] + (["-m", trailer] if trailer else [])
        git("commit", "-q", *message)
        expect("check_expected_change approval " + name,
               [sys.executable, str(TOOLS / "check_expected_change.py"), "--base", "HEAD^",
                "--head", "HEAD", *(["--require-approval"] if flag else [])], want_ok, cwd=repo)


def release_flags(tmp: Path) -> None:
    """check_release_flags.py on made-up compile commands: an own unit needs
    -O2 or -O3 and -ffp-contract=off as the last of each, and no fast-math
    flag; a dependency's unit is not checked."""
    root = tmp / "release_flags"
    (root / "src").mkdir(parents=True)
    good = "c++ -O2 -ffp-contract=off -c"
    for name, own, dep, want_ok in [
        ("good", good, "c++ -O0 -c", True),
        ("no_fp_contract", "c++ -O2 -c", "c++ -O2 -c", False),
        ("fp_contract_overridden", good + " -ffp-contract=fast", good, False),
        ("fast_math", good + " -ffast-math", good, False),
        ("not_optimized", "c++ -O0 -ffp-contract=off -c", good, False),
    ]:
        entries = [{"directory": str(root), "file": str(root / "src/a.cpp"), "command": own},
                   {"directory": str(root), "file": str(root / "build/_deps/d.cpp"),
                    "command": dep}]
        cc = root / f"{name}.json"
        cc.write_text(json.dumps(entries), encoding="utf-8")
        expect("check_release_flags " + name,
               [sys.executable, str(TOOLS / "check_release_flags.py"), "--root", str(root),
                "--compile-commands", str(cc)], want_ok)


def mutants_check(tmp: Path) -> None:
    """mutants.py --check on a copy of src/: it passes, and fails once the
    text that one mistake rewrites is changed."""
    spec = importlib.util.spec_from_file_location("mutants", TOOLS / "mutants.py")
    mutants = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mutants)
    run = [sys.executable, str(TOOLS / "mutants.py"), "--check", "--root"]
    for name, change in [("unchanged", False), ("text_changed", True)]:
        root = tmp / ("mutants_" + name)
        shutil.copytree(ROOT / "src", root / "src")
        for rel in {entry[1] for entry in mutants.MUTANTS if not entry[1].startswith("src/")}:
            target = root / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / rel, target)
        if change:
            _, rel, old, _ = mutants.MUTANTS[0]
            f = root / rel
            half = len(old) // 2  # a character in the middle, so that the text is not there
            f.write_text(f.read_text(encoding="utf-8").replace(old, old[:half] + "@" + old[half:]),
                         encoding="utf-8")
        expect("mutants check " + name, run + [str(root)], not change)


def mutant_near(tmp: Path) -> None:
    """--near takes a mistake by a comment at its place or just above it, and
    not by code, a comment far above or one below."""
    spec = importlib.util.spec_from_file_location("mutants_near", TOOLS / "mutants.py")
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    root = tmp / "mutants_near"
    root.mkdir()
    far = "// slang far above\n" + "int pad;\n" * 20
    for name, text, want in (("above", "// slang does this\nint a;\nplace;\n", True),
                             ("inside", "place;  // for slang\n", True),
                             ("code", "slang::call();\nplace;\n", False),
                             ("far", far + "place;\n", False),
                             ("below", "place;\n// slang\n", False)):
        (root / "probe.cpp").write_text(text, encoding="utf-8")
        old = text.strip() if name == "inside" else "place;"
        with mock.patch.object(runner, "ROOT", root):
            if runner.named_near(("probe", "probe.cpp", old, ""), "slang") != want:
                failures.append(f"mutants --near: wrong answer for a comment {name}")


def mutant_detection(tmp: Path) -> None:
    """Self-check failures cannot turn a surviving mutation into a catch."""
    spec = importlib.util.spec_from_file_location("mutants_runner", TOOLS / "mutants.py")
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    root = tmp / "mutants_runner"
    (root / "src").mkdir(parents=True)
    source = root / "src/probe.cpp"
    source.write_text("correct")
    for genuine_failure in (False, True):
        calls = []

        def tests(command, output=None):
            calls.append(command)
            if len(calls) == 1:
                return 0, set(), []
            exclusions = command[command.index("-E") + 1] if "-E" in command else ""
            self_checks_disabled = all(name in exclusions for name in
                                       ("tools/mutants_apply", "tools/negative_controls"))
            # Without exclusions the anchor self-check fails even when the
            # simulated behaviour is unchanged. A real failure still counts.
            failed = int(genuine_failure or not self_checks_disabled)
            return failed, set(), ["suite/probe"] if failed else []

        output = io.StringIO()
        with mock.patch.object(runner, "ROOT", root), \
             mock.patch.object(runner, "MUTANTS", [("probe", "src/probe.cpp", "correct", "wrong")]), \
             mock.patch.object(runner, "run", return_value=0), \
             mock.patch.object(runner, "run_tests", side_effect=tests), \
             mock.patch.object(sys, "argv", ["mutants.py"]), contextlib.redirect_stdout(output):
            result = runner.main()
        wanted = 0 if genuine_failure else 1
        label = "caught" if genuine_failure else "SURVIVED"
        if result != wanted or label not in output.getvalue() or len(calls) != 2:
            failures.append("mutant detection misclassified a self-check or real test failure")
        # The line of a caught mistake names the test that caught it.
        if genuine_failure and "suite/probe]" not in output.getvalue():
            failures.append("mutant detection did not name the test that failed")
        if source.read_text() != "correct":
            failures.append("mutant detection did not restore its source")


def mutant_unsteady_baseline(tmp: Path) -> None:
    """A test that fails on the unchanged sources has its output printed and
    runs again alone. If it passes then, the mistakes run without it, its
    remembered use is skipped, and it counts as a problem; if it fails
    again, the run stops before the first mistake."""
    spec = importlib.util.spec_from_file_location("mutants_unsteady", TOOLS / "mutants.py")
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    root = tmp / "mutants_unsteady"
    (root / "src").mkdir(parents=True)
    (root / "src/probe.cpp").write_text("correct")
    memory = root / "memory.json"
    memory.write_text(json.dumps({"probe": "tools/flaky"}))
    for passes_alone in (True, False):
        calls = []

        def tests(command, output=None):
            calls.append(command)
            if len(calls) == 1:
                if output is not None:
                    output.append("    Start 7: tools/flaky\n"
                                  "1/9 Test #7: tools/flaky ....***Timeout 300.05 sec\n"
                                  "flaky reason\n"
                                  "2/9 Test #8: suite/x ....   Passed    0.10 sec\n")
                return 8, set(), ["tools/flaky"]
            if "--output-on-failure" in command:
                if output is not None:
                    output.append("rerun output\n")
                return (0, set(), []) if passes_alone else (8, set(), ["tools/flaky"])
            return 8, set(), ["suite/probe"]

        out, err = io.StringIO(), io.StringIO()
        with mock.patch.object(runner, "ROOT", root), \
             mock.patch.object(runner, "MUTANTS", [("probe", "src/probe.cpp", "correct", "wrong")]), \
             mock.patch.object(runner, "run", return_value=0), \
             mock.patch.object(runner, "run_tests", side_effect=tests), \
             mock.patch.object(sys, "argv", ["mutants.py", "--memory", str(memory)]), \
             contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            result = runner.main()
        mistakes = [c for c in calls if "--stop-on-failure" in c]
        if any(part not in err.getvalue()
               for part in ("***Timeout 300.05 sec", "flaky reason", "rerun output")):
            failures.append("mutants: a failure on the unchanged sources does not print its output")
        if passes_alone:
            excluded = mistakes[0][mistakes[0].index("-E") + 1] if mistakes else ""
            if (result != 1 or len(mistakes) != 1 or "tools/flaky" not in excluded
                    or "then passed alone: tools/flaky" not in out.getvalue()
                    or "caught" not in out.getvalue()):
                failures.append(f"mutants: a test that passes alone is not set aside: {calls}")
        elif result != 2 or mistakes:
            failures.append(f"mutants: a test that fails again alone does not stop the run: {calls}")
        if (root / "src/probe.cpp").read_text() != "correct":
            failures.append("mutants: the unsteady baseline run did not restore its source")


def mutant_memory(tmp: Path) -> None:
    """A remembered test runs first and alone, and the whole suite runs only
    when it passes; the mistakes checked longest ago come first, and of the
    same day those with a remembered test; --learned records the catching
    test and the day, or null; --merge pools such files; --stop-after leaves
    the mistakes it does not reach as problems, with --within only the old
    ones; and --baseline takes the place of the run that --save-baseline made."""
    spec = importlib.util.spec_from_file_location("mutants_memory_map", TOOLS / "mutants.py")
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    root = tmp / "mutants_memory_map"
    (root / "src").mkdir(parents=True)
    for name in ("old", "new", "gone", "kept"):
        (root / f"src/{name}.cpp").write_text("correct")
    mistakes = [(name, f"src/{name}.cpp", "correct", "wrong") for name in ("new", "gone", "old", "kept")]
    memory = root / "memory.json"
    memory.write_text(json.dumps({"old": "suite/a.b", "gone": "suite/renamed", "kept": "suite/k"}))
    learned = root / "learned.json"
    calls = []

    def tests(command, output=None):
        calls.append(command)
        mutated = [f for f in ("old", "new", "gone", "kept") if (root / f"src/{f}.cpp").read_text() == "wrong"]
        if not mutated:
            return 0, set(), []
        if "-R" in command:
            # The remembered tests of old and kept fail; the renamed one finds no test.
            pattern = command[command.index("-R") + 1]
            caught = {"old": r"^suite/a\.b$", "kept": "^suite/k$"}.get(mutated[0]) == pattern
            return int(caught), set(), [pattern.strip("^$").replace("\\", "")] if caught else []
        # The whole suite: gone is caught by another test, new survives.
        return (1, set(), ["suite/other"]) if mutated[0] == "gone" else (0, set(), [])

    def run_main(extra, clock=None):
        output = io.StringIO()
        with mock.patch.object(runner, "ROOT", root), \
             mock.patch.object(runner, "today", return_value=datetime.date(2026, 12, 27)), \
             mock.patch.object(runner.time, "monotonic", side_effect=clock) if clock \
             else contextlib.nullcontext(), \
             mock.patch.object(runner, "MUTANTS", mistakes), \
             mock.patch.object(runner, "run", return_value=0), \
             mock.patch.object(runner, "run_tests", side_effect=tests), \
             mock.patch.object(sys, "argv", ["mutants.py", *extra]), \
             contextlib.redirect_stdout(output):
            return runner.main(), output.getvalue()

    result, output = run_main(["--memory", str(memory), "--learned", str(learned)])
    order = [line.split()[1] for line in output.splitlines()
             if line.startswith(("caught", "SURVIVED"))]
    whole = [c for c in calls if "--stop-on-failure" in c]
    alone = [c for c in calls if "-R" in c]
    if order != ["gone", "old", "kept", "new"]:
        failures.append(f"mutant memory: remembered mistakes do not come first: {order}")
    if [c[c.index("-R") + 1] for c in alone] != ["^suite/renamed$", r"^suite/a\.b$", "^suite/k$"]:
        failures.append(f"mutant memory: remembered tests ran as {alone}")
    if len(whole) != 2 or result != 1:
        failures.append(f"mutant memory: {len(whole)} whole-suite runs, exit code {result}")
    on = {"on": "2026-12-27"}
    if json.loads(learned.read_text()) != {"gone": {"test": "suite/other", **on},
                                            "old": {"test": "suite/a.b", **on},
                                            "kept": {"test": "suite/k", **on}, "new": None}:
        failures.append(f"mutant memory: learned {learned.read_text()!r}")

    pooled = root / "pooled.json"
    shard = root / "shard.json"
    shard.write_text(json.dumps({"old": None, "gone": {"test": "suite/other", **on}}))
    with mock.patch.object(sys, "argv", ["mutants.py", "--merge", str(pooled), str(memory),
                                         str(root / "missing.json"), str(shard)]), \
         contextlib.redirect_stdout(io.StringIO()):
        merged = runner.main()
    if merged != 0 or json.loads(pooled.read_text()) != {"gone": {"test": "suite/other", **on},
                                                         "kept": {"test": "suite/k", "on": ""}}:
        failures.append(f"mutant memory: merge gave {pooled.read_text()!r}")

    calls.clear()
    # A clock that moves a minute at each look: the first mistake starts at
    # the limit of one minute, and the second would start past it.
    result, output = run_main(["--stop-after", "1"], clock=(60.0 * i for i in range(100)))
    if result != 1 or "3 mistake(s) not run" not in output or "4 problem(s)" not in output:
        failures.append(f"mutant memory: --stop-after gave {result}, {output!r}")
    # The nights take turns: the mistake never checked, then the oldest day.
    # Of those that the limit leaves, the old ones are problems.
    memory.write_text(json.dumps({name: {"test": test, "on": day} for name, test, day in (
        ("old", "suite/a.b", "2026-12-19"), ("gone", "suite/renamed", "2026-12-26"),
        ("kept", "suite/k", "2026-12-20"))}))
    result, output = run_main(["--memory", str(memory)])
    order = [line.split()[1] for line in output.splitlines()
             if line.startswith(("caught", "SURVIVED"))]
    if order != ["new", "old", "kept", "gone"]:
        failures.append(f"mutant memory: the oldest mistakes do not come first: {order}")
    for days, wanted in ((7, 2), (8, 1), (0, 4)):
        result, output = run_main(["--memory", str(memory), "--stop-after", "1", "--within",
                                   str(days)], clock=(60.0 * i for i in range(100)))
        # new survives, and is a problem of its own.
        if result != 1 or f"{wanted} problem(s)" not in output:
            failures.append(f"mutant memory: --within {days} gave {result}, {output!r}")

    # One run of the unchanged sources for many jobs.
    saved = root / "baseline.json"
    calls.clear()
    result, output = run_main(["--save-baseline", str(saved)])
    if result != 0 or len(calls) != 1 or json.loads(saved.read_text()) != {"skipped": [],
                                                                           "unsteady": []}:
        failures.append(f"mutant baseline: saved {result}, {calls}")
    saved.write_text(json.dumps({"skipped": ["suite/s"], "unsteady": ["tools/flaky"]}))
    calls.clear()
    result, output = run_main(["--baseline", str(saved), "--memory", str(memory)])
    if (any("--output-on-failure" in c for c in calls) or "1 problem(s)" not in output
            or not all("tools/flaky" in c[c.index("-E") + 1] for c in calls if "-E" in c)):
        failures.append(f"mutant baseline: read {result}, {output!r}, {calls}")
    with contextlib.redirect_stderr(io.StringIO()):
        result, _ = run_main(["--baseline", str(root / "missing.json")])
    if result != 2:
        failures.append(f"mutant baseline: a missing file gave {result}")
    for name in ("old", "new", "gone", "kept"):
        if (root / f"src/{name}.cpp").read_text() != "correct":
            failures.append(f"mutant memory: src/{name}.cpp was not restored")


def mutant_memory_bound() -> None:
    """mutants.py stops a process under ctest whose resident memory passes
    the bound, so that its test fails at once, and lets a process below the
    bound run to its end. A stand-in for ctest runs one test process and
    fails when that process fails."""
    spec = importlib.util.spec_from_file_location("mutants_memory", TOOLS / "mutants.py")
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    # A generic t.sv or an unrelated link still gets the ordinary bound.
    driver = "/build/dev/src/driver/kirimasim"
    archive = "build/dev/src/embed/libkirimasim_embed.a"
    link = "/usr/bin/ld -shared -o out/.lib-create-xyz/libdut.so"
    cross = f"{driver} --coverage=cross_set_elements.json"
    for command, want in [
            (f"{cross} --tier=vm cross_set_elements.sv", 6144),
            (f"{cross} --tier=native cross_set_elements.sv", 6144),
            (f"{cross} --load-sir=cross_set_elements.sir", 6144),
            (f"{driver} --dump-sir=1 cross_set_elements.sv", 1024),
            (f"{cross} --tier=vm unrelated.sv", 1024),
            (f"{driver} --tier=native random_index_limit.sv", 2048),
            (f"{link} {archive}", 2048),
            (f"{driver} --tier=vm t.sv", 1024),
            (f"{driver} --tier=vm not_cross_set_elements.sv", 1024),
            ("python3 random_index_limit.sv", 1024),
            (f"{link} libother.a", 1024),
            (f"/usr/bin/ld {archive}", 1024),
            ("", 1024)]:
        got = runner.rss_limit_mib(command, runner.MAX_TEST_RSS_MIB)
        if got != want:
            failures.append(f"mutants: {command!r} has bound {got} MiB, expected {want}")
    if runner.rss_limit_mib("", 6144) != 6144:
        failures.append("mutants: lost a process's bound when its command line disappeared")
    for name, mib, seconds, want_stopped in [("below", 8, 1, False), ("above", 256, 60, True)]:
        test = [sys.executable, "-c",
                f"import time; b = b'x' * ({mib} << 20); time.sleep({seconds})"]
        ctest = [sys.executable, "-c",
                 f"import subprocess, sys; sys.exit(subprocess.call({test!r}) != 0)"]
        output = io.StringIO()
        start = time.monotonic()
        with contextlib.redirect_stdout(output):
            rc, _, _ = runner.run_tests(ctest, max_rss_mib=64)
        elapsed = time.monotonic() - start
        stopped = "stopped above 64 MiB" in output.getvalue()
        if (rc != 0) != want_stopped or stopped != want_stopped or elapsed > 30:
            failures.append(f"mutants memory bound {name}: exit code {rc}, "
                            f"{elapsed:.1f} s, output {output.getvalue()!r}")


def mutant_failed_names() -> None:
    """run_tests names every test that failed, also one that a signal ended,
    and a large test has a bound of its own."""
    spec = importlib.util.spec_from_file_location("mutants_names", TOOLS / "mutants.py")
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    printed = ("1/5 Test #1: suite/a ....   Passed    0.10 sec\n"
               "2/5 Test #2: suite/b ....***Failed    0.10 sec\n"
               "3/5 Test #3: Unit.Killed ....Subprocess killed***Exception:   0.10 sec\n"
               "4/5 Test #4: suite/c ....***Skipped   0.10 sec\n"
               "5/5 Test #5: suite/d ....***Timeout   9.00 sec\n")
    _, skipped, failed = runner.run_tests([sys.executable, "-c", f"print({printed!r}, end='')"])
    if skipped != {"suite/c"} or failed != ["suite/b", "Unit.Killed", "suite/d"]:
        failures.append(f"mutants: skipped {skipped}, failed {failed}")
    for large in (False, True):
        # The one to be stopped lives long enough to be seen on a busy host.
        test = [sys.executable, "-c",
                f"import time; b = b'x' * (160 << 20); time.sleep({1 if large else 60})",
                "Large.Test"]
        ctest = [sys.executable, "-c",
                 f"import subprocess, sys; sys.exit(subprocess.call({test!r}) != 0)"]
        with mock.patch.object(runner, "LARGE_TESTS_MIB", {"Large.Test": 2048} if large else {}), \
             contextlib.redirect_stdout(io.StringIO()):
            rc, _, _ = runner.run_tests(ctest, max_rss_mib=64)
        if (rc == 0) != large:
            failures.append(f"mutants: a large test {'with' if large else 'without'} a bound of "
                            f"its own gave exit code {rc}")


def feature_probe_report(tmp: Path) -> None:
    """Reference mismatches remain visible and cannot count as passing gaps."""
    spec = importlib.util.spec_from_file_location("feature_probe", TOOLS / "icarus_feature_probe.py")
    probe = importlib.util.module_from_spec(spec)
    with mock.patch.object(sys, "path", [*sys.path, str(TOOLS)]):
        spec.loader.exec_module(probe)
    cases = [(name, "test", name, "7\n", []) for name in
             ("confirmed_gap", "reference_wrong", "both_wrong", "both_correct",
              "aggregate_nba_rhs_order", "aggregate_blocking_rhs_order")]

    def engine(command, **kwargs):
        if "-V" in command or "--version" in command:
            return subprocess.CompletedProcess(command, 0, b"mock version\n", b"")
        if command[0] == "iverilog":
            return subprocess.CompletedProcess(command, 0, b"", b"")
        name = (Path(kwargs["cwd"]) / "probe.sv").read_text().strip()
        reference = command[0] == "vvp"
        correct = name in ("both_correct", "aggregate_nba_rhs_order", "aggregate_blocking_rhs_order") or \
            (reference and name == "confirmed_gap") or \
            (not reference and name == "reference_wrong")
        return subprocess.CompletedProcess(command, 0, b"7\n" if correct else b"9\n", b"")

    for only in (None, "reference_wrong"):
        report = tmp / ("feature_all.json" if only is None else "feature_reference_wrong.json")
        arguments = ["icarus_feature_probe.py", "--kirimasim", str(tmp / "sim"),
                     "--output", str(report), "--require-parity"]
        if only:
            arguments += ["--only", only]
        with mock.patch.object(probe, "PROBES", cases), \
             mock.patch.object(probe.bounded_run, "run", side_effect=engine), \
             mock.patch.object(sys, "argv", arguments), contextlib.redirect_stdout(io.StringIO()):
            code = probe.main()
        data = json.loads(report.read_text())
        gaps = ["confirmed_gap"] if only is None else []
        mismatches = ["reference_wrong", "both_wrong"] if only is None else ["reference_wrong"]
        if data["gaps"] != gaps or data["reference_mismatches"] != mismatches:
            failures.append("feature probe confuses reference mismatches with passing gaps")
        if code != int(only is None):
            failures.append("feature probe require-parity exit ignores its passing-gap scope")
        rows = {row["name"]: row for row in data["probes"]}
        if rows["reference_wrong"]["icarus"]["status"] != "result_mismatch" or \
                rows["reference_wrong"]["kirimasim"]["status"] != "passed":
            failures.append("feature probe loses the independent per-engine result")
        if only is None:
            for name in ("aggregate_nba_rhs_order", "aggregate_blocking_rhs_order"):
                row = rows[name]
                if row["category"] != "project_policy" or "unspecified" not in row.get("policy", ""):
                    failures.append("feature probe mislabels the project evaluation order as a standard rule")


def acceptance_flow() -> None:
    """acceptance_flow.py (P6 M8): nothing it fetches or writes belongs in
    the repository, so a work directory inside it is refused before
    anything runs (no fetch, no directory made)."""
    for work in (ROOT, ROOT / "build" / "acceptance-flow-test"):
        existed = work.exists()
        p = subprocess.run([sys.executable, str(TOOLS / "acceptance_flow.py"), "--work", str(work)],
                           capture_output=True, text=True)
        if p.returncode != 2 or "outside the repository" not in p.stderr:
            failures.append(f"acceptance_flow takes {work} as its work directory: exit code "
                            f"{p.returncode}\n{p.stderr}")
        if not existed and work.exists():
            failures.append(f"acceptance_flow made {work}")
    # The SDF file's checks: each SETUP and HOLD, or RECOVERY and REMOVAL,
    # on the same ports of one TIMINGCHECK, in either order, become one
    # SETUPHOLD or RECREM where the first was; nothing else changes. A
    # negative limit with no partner, or a pair whose sum is not above 0,
    # is refused (IEEE 1497).
    spec = importlib.util.spec_from_file_location("acceptance_flow", TOOLS / "acceptance_flow.py")
    flow = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(flow)
    head = '(DELAYFILE\n (CELL\n  (CELLTYPE "f")\n  (INSTANCE u)\n  (TIMINGCHECK\n'
    tail = '  )\n )\n)'
    given = head + (
        '    (REMOVAL (posedge R) (posedge C) (-0.1:-0.1:-0.1))\n'
        '    (HOLD (negedge D) (posedge C) (-0.04:-0.05:-0.06))\n'
        '    (WIDTH (posedge C) (0.06))\n'
        '    (RECOVERY (posedge R) (posedge C) (0.12:0.12:0.12))\n'
        '    (SETUP (negedge D) (posedge C) (0.1:0.1:0.1))\n'
        '    (SETUP (posedge D) (posedge C) (0.2))\n') + tail
    wanted = head + (
        '    (RECREM (posedge R) (posedge C) (0.12:0.12:0.12) (-0.1:-0.1:-0.1))\n'
        '    (SETUPHOLD (negedge D) (posedge C) (0.1:0.1:0.1) (-0.04:-0.05:-0.06))\n'
        '    (WIDTH (posedge C) (0.06))\n'
        '    (SETUP (posedge D) (posedge C) (0.2))\n') + tail
    got = flow.conform(given)
    if got != (wanted, {"RECREM": 1, "SETUPHOLD": 1}):
        failures.append(f"acceptance_flow.conform: {got!r}")
    for bad in ('    (HOLD (posedge D) (posedge C) (-0.01))\n',
                '    (SETUP (posedge D) (posedge C) (0.1))\n    (HOLD (posedge D) (posedge C) (-0.1))\n'):
        try:
            flow.conform(head + bad + tail)
            failures.append(f"acceptance_flow.conform takes {bad!r}")
        except SystemExit:
            pass


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kirimasim", required=True)
    args = ap.parse_args()
    with tempfile.TemporaryDirectory() as t:
        tmp = Path(t)
        suite_test(args.kirimasim, tmp)
        skips_test(args.kirimasim, tmp)
        timeout_test(args.kirimasim, tmp)
        fake_kirimasim_test(tmp)
        external_judge_test(tmp)
        severity_test(args.kirimasim, tmp)
        items_test(args.kirimasim, tmp)
        diagnostic_profiles(tmp)
        banned(tmp)
        banned_kernel(tmp)
        banned_library(tmp)
        banned_c(tmp)
        banned_state(tmp)
        global_state(tmp)
        svtests_judgment()
        simulation_outputs(tmp)
        bench_report(tmp)
        bench_tool(tmp)
        suite_files(tmp)
        perfcount(args.kirimasim, tmp)
        expected_change(tmp)
        release_flags(tmp)
        mutants_check(tmp)
        mutant_near(tmp)
        mutant_detection(tmp)
        mutant_memory(tmp)
        mutant_unsteady_baseline(tmp)
        mutant_memory_bound()
        mutant_failed_names()
        feature_probe_report(tmp)
        acceptance_flow()
    for f in failures:
        print("FAIL: " + f, file=sys.stderr)
    if failures:
        return 1
    print("tool tests: every judging tool rejects the changed copies")
    return 0


if __name__ == "__main__":
    sys.exit(main())
