#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate VPI call boundary cases for 36.8, 37.3, 37.17 and 38."""

import argparse
import json
from itertools import product
from pathlib import Path
import tempfile

from run_vpi_tests import ROOT, build_plugin
import bounded_run


def cases():
    for kind in ("logic", "bit", "wire"):
        for bounds in ("", "[0:0]", "[3:0]", "[0:3]"):
            source = (f"{kind} {bounds} obj; initial begin "
                      "$check_status(obj); $check_select(obj); end")
            yield f"index {kind} {bounds}", source, f"status 1 1\nselect {int(bool(bounds))} 0\n"

    for delay, target, place in product("itp", ("write", "bit"), ("slot", "task", "function")):
        call = f"${target}_{delay}(word);"
        declaration = "logic [3:0] word = 0;"
        if place == "slot":
            source = f'{declaration} initial begin {call} #2 $display("word %0d", word); end'
            expected = "write 1 0\nword 1\n"
        else:
            read = '#2 $display("word %0d", word);' if place == "task" else ""
            result = "void " if place == "function" else ""
            source = (f"{place} automatic {result}run(); {declaration} {call} {read} "
                      f"end{place} initial run();")
            expected = "write 0 3\n" + ("word 0\n" if read else "")
        yield f"{place} {target} {delay}", source, expected

    for label, expr, effect in (("increment", "i++", True), ("call", "effect()", True),
                                ("read", "i", False), ("pure", "identity(i)", False)):
        for container, target in (("bits", "bits"), ("array", "words")):
            source = f"""int i = 0;
  bit [3:0] bits;
  bit words[4];
  function automatic int effect(); return i++; endfunction
  function automatic int identity(int arg); return arg; endfunction
  initial begin
    $write_now({target}[{expr}]);
    $display("index %0d value %0d", i, {target}[0]);
  end"""
            yield f"{container} {label}", source, ("write 0 3\nindex 0 value 0\n" if effect
                                                  else "write 0 0\nindex 0 value 1\n")

    for kind in ("real", "realtime"):
        for number in ("1234.5", "-0.125"):
            source = (f'{kind} r = {number}; initial begin $check_real(r); '
                      f'$display("unchanged %0d", r == {number}); end')
            yield kind + number, source, f"real 0 {number}\nwrite error 3\nunchanged 1\n"
    yield "real function", 'initial $display("%.2f", $check_result());', "result error 3\n3.25\n"
    for reason in (1, 5, 6, 7, 8, 9, 30, 31):
        source = f"bit flag; initial begin $check_watch({reason}); #1 flag = 1; #1; end"
        yield f"callback {reason}", source, ("register 0 3\n" if reason == 1 else
                                             f"register 1 0\nfired {reason}\n")
    for kind in ("signed", "unsigned"):
        source = (f'initial $display("%0d %0d", $bits($size_{kind}()), '
                  f'$size_{kind}() < 0);')
        yield kind, source, "32 " + ("1" if kind == "signed" else "0") + "\n"


def path_cases():
    for port, driven in (("logic", True), ("wire", True), ("wire", False)):
        for place in ("root", "connected", "open"):
            module = "top" if place == "root" else "leaf"
            source = f"""module {module}(input wire a, output {port} y);
  {"assign y = a;" if driven else ""}
  specify (a => y) = 3; endspecify
  initial #1 $check_path;
endmodule
"""
            if place != "root":
                target = "y" if place == "connected" else ""
                source += f"module top; wire a, y; leaf u(.a(a), .y({target})); endmodule\n"
            status = 2 if not driven else int(port == "logic" and place != "connected")
            yield f"path {port} {driven} {place}", source, f"path {status} {status}\n"


def scope_cases():
    # 37.42: module and generate scope arguments are non-value handles.
    # Primitive arguments still require a diagnostic.
    for name in ("u", "g", "g.leaf", "group[1]", "driver"):
        for call in ("$check_status({})", "$display(\"%0f\", $check_result({}))"):
            yield name, call, f"""module cell_unit; bit data; endmodule
module top;
  cell_unit u();
  if (1) begin : g cell_unit leaf(); end
  cell_unit group[1:0]();
  wire link;
  buf driver(link, 1'b0);
  initial {call.format(name)};
endmodule
"""


def override_cases(executable, root, cc, failures):
    """Check registration, binding, preserved argument widths and SIR playback."""
    probe = ROOT / "tests/probes/vpi/overrides.c"
    plugin = root / "overrides.vpi"
    source = root / "overrides.sv"
    model = root / "overrides.sir"
    checked = 0
    build_plugin(cc, probe, plugin)
    flags = ["--vpi=" + str(plugin)]
    for kind, names in (("task", ("write", "display", "finish", "stop")),
                        ("function", ("signed", "unsigned", "random", "size"))):
        for name in names:
            arg = "" if name in ("random", "stop", "finish") else "8'd3"
            call = f"${name}({arg})"
            if kind == "task":
                statement = f"{call};"
            else:
                statement = (f"if ($bits({call}) != 13) $fatal; "
                             f"if ({call} != 29) $fatal;")
            source.write_text(f'module top; initial begin {statement} $strobe("end"); '
                              'end endmodule\n')
            saved = bounded_run.run([executable, *flags, "--dump-sir=1", source.name],
                                    cwd=root, timeout=60, text=False)
            if saved.returncode:
                failures.append((name, "dump", saved.stderr))
                continue
            model.write_bytes(saved.stdout)
            for tier, arg in product(("vm", "native"), (source.name, "--load-sir=" + model.name)):
                result = bounded_run.run([executable, *flags, "--tier=" + tier, "--cache-dir=cache",
                                          arg], cwd=root, timeout=60)
                if result.returncode or result.stdout != f"called ${name}\nend\n":
                    failures.append((name, tier, arg, result.stdout, result.stderr))
                checked += 1
    for check in ("setup", "width", "recrem"):
        invalid = root / f"{check}.vpi"
        build_plugin(cc, probe, invalid, [f'-DCHECK_NAME="${check}"'])
        result = bounded_run.run([executable, "--vpi=" + str(invalid), source.name],
                                 cwd=root, timeout=60)
        if result.returncode != 2 or "cannot override system timing check" not in result.stderr:
            failures.append((check, result.returncode, result.stderr))
        checked += 1
        # Accepted declarations still participate in elaboration. Neither
        # a valid design nor one with unrelated errors may run after refusal.
        broken = root / "rejected.sv"
        path = root / "rejected.json"
        for stmt in (f"${check}(a, b, 1);", "bad_name = 1;", ""):
            broken.write_text("module top; bit a, b;\ninitial begin $accepted_task;\n" +
                              stmt + '\n$display("ran"); end endmodule\n')
            for flags in ([], ["parse"], ["--dump-sir=1"]):
                path.unlink(missing_ok=True)
                result = bounded_run.run([executable, *flags, "--vpi=" + str(invalid),
                                          "--result=" + path.name, broken.name],
                                         cwd=root, timeout=60)
                record = json.loads(path.read_text())
                if (result.returncode != 2 or result.stdout or
                        "cannot override system timing check" not in result.stderr or
                        "$accepted_task" in result.stderr or
                        ("rejected.sv:3:" in result.stderr) != bool(stmt) or
                        record["stage"] != "vpi_load" or
                        "cannot override" not in record["first_error"]["message"] or
                        (record["diagnostics"]["errors"] > 0) != bool(stmt)):
                    failures.append((check, stmt, flags, result.stdout, result.stderr, record))
                checked += 1
    return checked


def evaluation_cases(executable, root, plugin, failures):
    """Read expressions in the live call frame (36.4, 37.3.5 and 37.42)."""
    source = root / "evaluation.sv"
    model = root / "evaluation.sir"
    source.write_text("""module top;
  parameter int P = 42;
  int items[], fifo[$];
  string message;
  int seq = 0;
  int n = 0;
  bit [3:0] data = 4'b0010;
  function automatic int next_value();
    return ++n;
  endfunction
  function automatic void local_reads(input int start);
    int local_count = start;
    $twice(local_count++);
    $live(local_count, ++local_count, "fresh");
    $display("local %0d", local_count);
  endfunction
  initial begin
    $kinds(P, $time, next_value(), n++, "sample", data[n++]);
    $display("untouched %0d", n);
    $container_types(message, items, fifo);
    $real_reads(0.5 + seq++);
    $twice(next_value());
    $twice((n += 3));
    $wide_value({32'd42, 32'd0, n++});
    local_reads(30);
    n = 0;
    $twice(data[n++]);
    $display("index %0d", n);
  end
endmodule
""")
    expected = ("untouched 0\nreads 1 2\nreads 5 8\nwide 42 8\nwide 42 9\n"
                "reads 30 31\nlive 32 33 33 fresh\nlocal 33\nreads 0 1\nindex 2\n")
    flags = ["--vpi=" + str(plugin)]
    saved = bounded_run.run([executable, *flags, "--dump-sir=1", source.name],
                            cwd=root, timeout=60, text=False)
    if saved.returncode or b"kind=VpiArgument;" not in saved.stdout:
        failures.append(("evaluation", "dump", saved.stderr))
        return 1
    model.write_bytes(saved.stdout)
    checked = 0
    for tier, arg in product(("vm", "native"), (source.name, "--load-sir=" + model.name)):
        result = bounded_run.run([executable, *flags, "--tier=" + tier, "--cache-dir=cache", arg],
                                 cwd=root, timeout=60)
        if result.returncode or result.stdout != expected:
            failures.append(("evaluation", tier, arg, result.stdout, result.stderr))
        checked += 1
    for token, replacement, reason in (
            (b"kind=VpiArgument;", b"kind=Watch;", "is not a vpi-argument"),
            (b'text="operation"', b'text="value"', "VPI access kind differs from binding"),
            (b"mayWait=false", b"mayWait=true", "only tasks may wait"),
            (b"frameOf=owner{kind=Process;", b"frameOf=owner{kind=Subroutine;",
             "reads another frame")):
        model.write_bytes(saved.stdout.replace(token, replacement, 1))
        result = bounded_run.run([executable, *flags, "--load-sir=" + model.name],
                                 cwd=root, timeout=60)
        if result.returncode != 2 or reason not in result.stderr:
            failures.append(("invalid evaluator", reason, result.returncode, result.stderr))
        checked += 1
    return checked


def index_cases(executable, root, plugin, failures):
    """The index of an argument's select is worked out once (36.3): an invalid
    access inside it counts once with --bounds-check=warn."""
    checked = 0
    for name, argument in (("element", "a[b[i]]"), ("bits", "v[b[i]+:4]")):
        source = root / "index.sv"
        source.write_text("`timescale 1ns/1ns\nmodule top;\n  int a[4], b[4], i = 9;\n"
                          f"  logic [31:0] v;\n  initial $check_status({argument});\nendmodule\n")
        for tier in ("vm", "native"):
            r = bounded_run.run([executable, "--vpi=" + str(plugin), "--tier=" + tier,
                                 "--cache-dir=cache", "--bounds-check=warn", source.name],
                                cwd=root, timeout=60)
            if (r.returncode != 0 or
                    "bounds check: 1 invalid accesses at 1 source positions" not in r.stderr):
                failures.append(("index once", name, tier, r.returncode, r.stdout, r.stderr))
            checked += 1
    return checked


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    failures = []
    checked = 0
    with tempfile.TemporaryDirectory(prefix="vpi contract ") as tmp:
        root = Path(tmp)
        plugin = root / "contract.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/call_boundary.c", plugin)
        executable = args.kirimasim.resolve()
        checked += evaluation_cases(executable, root, plugin, failures)
        checked += override_cases(executable, root, args.cc, failures)
        checked += index_cases(executable, root, plugin, failures)
        for name, call, program in scope_cases():
            source = root / "symbol.sv"
            source.write_text(program)
            r = bounded_run.run([executable, "--vpi=" + str(plugin), source.name],
                                cwd=root, timeout=60)
            if name == "driver":
                if (r.returncode != 2 or "symbol.sv:8:" not in r.stderr or
                        "error: unsupported: VPI scope or primitive argument" not in r.stderr):
                    failures.append((name, r.returncode, r.stderr))
            else:
                expected = ("status 1 1\n" if call.startswith("$check_status")
                            else "result error 3\n3.250000\n")
                if r.returncode != 0 or r.stdout != expected:
                    failures.append((name, r.returncode, r.stdout, r.stderr))
            checked += 1
        programs = [(name, f"module top;\n{body}\nendmodule\n", expected)
                    for name, body, expected in cases()]
        for name, program, expected in [*programs, *path_cases()]:
            source = root / "case.sv"
            source.write_text("`timescale 1ns/1ns\n" + program)
            for tier in ("vm", "native"):
                r = bounded_run.run([executable, "--vpi=" + str(plugin), "--tier=" + tier,
                                     "--cache-dir=cache", source.name], cwd=root, timeout=60)
                if r.returncode != 0 or r.stdout != expected:
                    failures.append((name, tier, r.returncode, expected, r.stdout, r.stderr))
                checked += 1
    for failure in failures:
        print(failure)
    print(f"VPI call boundary: {checked - len(failures)}/{checked} passed")
    return int(bool(failures))


if __name__ == "__main__":
    raise SystemExit(main())
