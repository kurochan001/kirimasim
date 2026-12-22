#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Exercise the Annex H scalar C representations through source and saved SIR."""

import argparse
import itertools
from pathlib import Path
import subprocess
import sys
import tempfile


# Each row supplies the SV type, its separately compiled C probe and three
# distinct values. C returns its input, exchanges it with the inout, and
# copies the incoming inout to the output (IEEE 1800-2023 H.7.4 and H.8).
TYPES = [
    ("byte", "byte", ["8'h80", "8'h7f", "8'hfe"]),
    ("byte unsigned", "ubyte", ["8'hff", "8'h81", "8'h00"]),
    ("shortint", "short", ["16'h8000", "16'h7fff", "16'hff23"]),
    ("shortint unsigned", "ushort", ["16'hff01", "16'h8012", "16'h0023"]),
    ("int", "int", ["32'h80000000", "32'h7fffffff", "32'hfedc1234"]),
    ("int unsigned", "uint", ["32'hf1234567", "32'h812300ab", "17"]),
    ("longint", "long", ["64'h80000000fedcba98", "64'h7fffffff76543210", "-17"]),
    ("longint unsigned", "ulong", ["64'hfedcba9876543210", "64'h8123456789abcdef", "17"]),
    ("shortreal", "single", ["-3.125", "0.0625", "9.75"]),
    ("real", "real", ["-193.125", "0.015625", "610.75"]),
    ("bit", "bit", ["1'b0", "1'b1"]),
    ("logic", "logic", ["1'b0", "1'b1", "1'bz", "1'bx"]),
    ("string", "string", ['""', '"scalar"', '"output and inout"']),
    ("chandle", "handle", ["get_token(0)", "get_token(1)", "null"]),
]


def design(kind, name, literals):
    declarations = [
        "module top;",
        '  import "DPI-C" token = function chandle get_token(input int unsigned index);',
        f'  import "DPI-C" probe_{name} = function {kind} probe(input {kind} x,'
        f' output {kind} o, inout {kind} m);',
        f"  {kind} x, o, m, r, before_call;",
        "  initial begin",
    ]
    unequal = "!=" if kind in ("real", "shortreal", "string", "chandle") else "!=="
    for a, b in itertools.product(literals, repeat=2):
        declarations += [
            f"    x = {a}; m = {b}; before_call = m;",
            "    r = probe(x, o, m);",
            f"    if ((r {unequal} x) || (o {unequal} before_call) || (m {unequal} x))",
            f'      $fatal(1, "wrong {name} input, result or copy-out");',
        ]
    return "\n".join([*declarations, f'    $display("passed {name}");', "  end", "endmodule", ""])


def mixed_design():
    formals = ", ".join(f"input int i{i}, input real f{i}" for i in range(10))
    actuals = ", ".join(f"{v}, {v + 0.25}" for v in range(10))
    terms = [1, -1, 2, -3, 4, -5, 6, -7, 8, -9]
    output = sum(i * weight for i, weight in enumerate(terms)) - 301 + len("mixed ABI")
    accumulator = 9.5 + sum((i + 0.25) * weight for i, weight in enumerate(terms))
    return f'''module top;
  import "DPI-C" function real mixed({formals}, input string label_arg, input shortint small_arg,
                                      output int o, inout real accumulator);
  real accumulator, result;
  int o;
  initial begin
    accumulator = 9.5;
    result = mixed({actuals}, "mixed ABI", -301, o, accumulator);
    if ((result != {output + accumulator}) || (o != {output}) || (accumulator != {accumulator}))
      $fatal(1, "mixed ABI");
    $display("passed mixed");
  end
endmodule
'''


LIFETIMES = '''module top;
  import "DPI-C" mutable_string = function string make_text(input int index);
  import "DPI-C" probe_string = function string swap_text(input string x, output string o,
                                                          inout string m);
  import "DPI-C" probe_int = function int swap_int(input int x, output int o, inout int m);
  string first, second, copy, original;
  int v, alias_result;
  initial begin
    first = make_text(1);
    second = make_text(22);
    original = second;
    copy = swap_text(first, second, original);
    if (first != "text-1" || second != "text-22" || original != first || copy != first)
      $fatal(1, "C string lifetimes");
    v = 9;
    alias_result = swap_int(4, v, v);
    if (v != 4 || alias_result != 4) $fatal(1, "copy-back order");
    $display("passed lifetimes");
  end
endmodule
'''


def test(exe, library, work):
    def invoke(*args, code=0, error=None):
        result = subprocess.run([exe, "--cache-dir=" + str(work / "cache"), *map(str, args)],
                                cwd=work, capture_output=True, text=True, timeout=45)
        assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
        if error is not None:
            assert error in result.stderr, (args, error, result.stderr)
        return result.stdout

    designs = [(name, design(kind, name, literals)) for kind, name, literals in TYPES]
    designs += [("mixed", mixed_design()), ("lifetimes", LIFETIMES)]
    for name, source in designs:
        sv = work / (name + ".sv")
        saved = work / (name + ".sir")
        sv.write_text(source)
        saved.write_text(invoke("--dump-sir=1", sv))
        load = "--load-sir=" + str(saved)
        assert invoke("--dump-sir=1", load) == saved.read_text()
        for tier, arg in itertools.product(("vm", "native"), (sv, load)):
            assert invoke("--tier=" + tier, "-sv_lib", library, arg) == f"passed {name}\n"
    # Malformed saved signatures must fail verification before a C symbol can be called.
    example = (work / "int.sir").read_text()
    for replacement in ("xiioimi", "iivi", "iiioimm", "iiiommi", "jiioimi", "iiiiimi"):
        invalid = work / "invalid.sir"
        signature = '"iiioimi"'
        assert signature in example and replacement != signature[1:-1]
        invalid.write_text(example.replace(signature, '"' + replacement + '"'))
        invoke("--load-sir=" + str(invalid), "-sv_lib", library, code=2, error="DPI")
    mixed = (work / "lifetimes.sir").read_text()
    assert '"mutable_string"' in mixed and '"probe_int"' in mixed
    invalid = work / "conflicting.sir"
    invalid.write_text(mixed.replace('"mutable_string"', '"probe_int"'))
    invoke("--load-sir=" + str(invalid), "-sv_lib", library, code=2, error="conflicting DPI signatures")
    uncalled = work / "task.sv"
    uncalled.write_text('module child; import "DPI-C" task suspend(); endmodule\n'
                        'module top; child first(); child second(); endmodule\n')
    invoke(uncalled)
    for tier in ("vm", "native"):
        invoke("--tier=" + tier, work / "int.sv", code=2, error="unresolved DPI-C function 'probe_int'")
        bad = work / "bad.sv"
        bad.write_text('module top; import "DPI-C" function string bad_string(); '
                       'initial $display("%s", bad_string()); endmodule\n')
        invoke("--tier=" + tier, "-sv_lib", library, bad, code=2, error="null string from DPI-C")
    print(f"{len(designs)} scalar designs, {len(designs) * 4} executions, 7 malformed signatures")


def prototype_qualifiers(cc, cxx):
    """The default I.3 qualifiers are temporary, and must respect caller guards."""
    include = Path(__file__).resolve().parents[2] / "src/kernel/include"
    for compiler, language in ((cc, "c"), (cxx, "c++")):
        def preprocess(prefix, checks):
            source = prefix + '\n#include <svdpi.h>\n' + checks + '\n'
            command = [compiler, '-x', language, '-E', '-dD', '-Werror', '-I', include, '-']
            run = subprocess.run(command, input=source, capture_output=True, text=True,
                                 timeout=30, check=True)
            return [line.split() for line in run.stdout.splitlines() if line.startswith('#define ')]

        clean = """#if defined(XXTERN) || defined(EETERN) || defined(DPI_PROTOTYPES) || defined(DPI_EXTERN)
#error prototype qualifiers escaped the header
#endif"""
        defaults = preprocess('', clean)
        for name, qualifier in (('XXTERN', 'DPI_DLLISPEC'), ('EETERN', 'DPI_DLLESPEC')):
            if ['#define', name, 'DPI_EXTERN', qualifier] not in defaults:
                raise AssertionError(f'{language}: missing default {name} qualifier')
            # An unrelated name, supplied without DPI_PROTOTYPES, is not ours to remove.
            preprocess(f'#define {name} 13', f'#if {name} != 13\n#error lost caller name\n#endif')
        preprocess('#define DPI_PROTOTYPES\n#define XXTERN extern\n#define EETERN extern', clean)


def suite_fixtures(exe, work, cc, cxx):
    """One C++ library supplies both a C-linkage import and a VPI task."""
    directory = work / "fixture with spaces"
    directory.mkdir()
    (directory / "shared.cpp").write_text(
        '#include <vpi_user.h>\n#include <svdpi.h>\n'
        'namespace { int square(int x) { return x*x; } }\n'
        'extern "C" {\nint c_square(int x) { return square(x); }\n'
        'static PLI_INT32 greet(PLI_BYTE8*) { vpi_printf("VPI says hello\\n"); return 0; }\n'
        'static void start() { s_vpi_systf_data f{}; f.type=vpiSysTask; '
        'f.tfname=const_cast<char*>("$fixture_greet"); f.calltf=greet; vpi_register_systf(&f); }\n'
        'void (*vlog_startup_routines[])() = {start, nullptr};\n}\n')
    design = work / "shared.sv"
    design.write_text(
        '/*\n:name: shared\n:description: use a C++ fixture for DPI and VPI\n:tags: dpi vpi\n'
        ':type: simulation\n:lrm: 1800-2023 35.5.1.6 38.40\n:oracle: spec\n:spec_check: ai\n'
        ':fourstate: no\n:nondeterministic: no\n:dpi_c: @fixture with spaces/shared.cpp\n'
        ':vpi_c: @fixture with spaces/shared.cpp\n:expected_stdout: @shared.expected\n'
        ':expected_exit: 0\n*/\nmodule top; import "DPI-C" function int c_square(int x);\n'
        'initial begin $fixture_greet; $display("square=%0d", c_square(-7)); end endmodule\n')
    (work / "shared.expected").write_text("VPI says hello\nsquare=49\n")
    runner = Path(__file__).resolve().parents[2] / "tools/run_suite_test.py"
    for flags in ([], ["--sir-roundtrip"], ["--execution-cache", work / "suite-cache",
                                            "--execution-compiler", cxx]):
        command = [sys.executable, runner, "--kirimasim", exe, "--fixture-cc", cc,
                   "--fixture-cxx", cxx, *flags, design]
        result = subprocess.run(command, cwd=work, capture_output=True, text=True, timeout=60)
        assert not result.returncode, (flags, result.stdout, result.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True, type=Path)
    parser.add_argument("--library", required=True, type=Path)
    parser.add_argument("--fixture-cc", default="cc")
    parser.add_argument("--fixture-cxx", default="c++")
    opts = parser.parse_args()
    prototype_qualifiers(opts.fixture_cc, opts.fixture_cxx)
    with tempfile.TemporaryDirectory(prefix="kirimasim dpi scalars ") as directory:
        test(opts.kirimasim.resolve(), opts.library.resolve().with_suffix(""), Path(directory))
        suite_fixtures(opts.kirimasim.resolve(), Path(directory), opts.fixture_cc, opts.fixture_cxx)
