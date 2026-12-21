#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Exercise canonical DPI packed words across direction, domain, layout and word boundaries."""

import argparse
import itertools
from pathlib import Path
import subprocess
import tempfile


WIDTHS = (1, 31, 32, 33, 63, 64, 65, 127, 128, 129)
SHAPES = ("descending", "ascending", "struct", "union")


def literal(width, seed, four):
    alphabet = "01zx" if four else "01"
    digits = [alphabet[(i * 5 + i // 7 + seed * 3 + i // 32) % len(alphabet)]
              for i in reversed(range(width))]
    return f"{width}'b{''.join(digits)}"


def design(width, four, shape):
    word = "logic" if four else "bit"
    base = f"{word} [{width - 1}:0]"
    if shape == "descending":
        decl = f"typedef {word} signed [{width + 4}:5] packed_t;"
    elif shape == "ascending":
        decl = f"typedef {word} [5:{width + 4}] packed_t;"
    elif shape == "struct":
        high = f"{word} [{width - 2}:0] high;" if width > 1 else ""
        decl = f"typedef struct packed {{ {high} {word} low; }} packed_t;"
    else:
        decl = f"typedef union packed {{ {base} first; {base} second; }} packed_t;"
    cname = "verify_logic" if four else "verify_bits"
    source = [
        "module top;", "  " + decl,
        f'  import "DPI-C" {cname} = function int probe(input int unsigned w, input int unsigned seed,',
        "          input packed_t x, output packed_t o, inout packed_t m);",
        "  packed_t x, o, m;",
        "  int ok;",
        "  initial begin",
    ]
    for seed in range(4):
        a, m, result, changed = [literal(width, seed + delta, four) for delta in range(4)]
        source += [
            f"    x = {a}; m = {m};",
            f"    ok = probe({width}, {seed}, x, o, m);",
            f"    if (ok != 1 || x !== {a} || o !== {result} || m !== {changed})",
            f'      $fatal(1, "packed {width} {word} {shape} seed {seed}");',
        ]
    return "\n".join([*source, '    $display("passed");', "  end", "endmodule", ""])


def check(exe, lib, work):
    def run(*args, code=0, error=None):
        r = subprocess.run([exe, "--cache-dir=" + str(work / "cache"), *map(str, args)], cwd=work,
                           capture_output=True, text=True, timeout=45)
        assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
        if error is not None:
            assert error in r.stderr, (args, r.stderr)
        return r.stdout

    runs = 0
    for width, four, shape in itertools.product(WIDTHS, (False, True), SHAPES):
        stem = f"w{width}_{'logic' if four else 'bit'}_{shape}"
        sv, saved = work / (stem + ".sv"), work / (stem + ".sir")
        sv.write_text(design(width, four, shape))
        text = run("--dump-sir=1", sv)
        saved.write_text(text)
        load = "--load-sir=" + str(saved)
        assert run("--dump-sir=1", load) == text
        for tier, arg in itertools.product(("vm", "native"), (sv, load)):
            assert run("--tier=" + tier, "-sv_lib", lib, arg) == "passed\n"
            runs += 1
    # Packed arguments with the same signature text must agree on width at each call.
    widths = work / "linkage.sv"
    widths.write_text(
        'module top; import "DPI-C" function int narrow(input bit [0:0] x);\n'
        '  import "DPI-C" function int wide(input bit [64:0] x);\n'
        """  initial $display("%0d %0d", narrow(1'b1), wide(65'b1)); endmodule\n"""
    )
    original = run("--dump-sir=1", widths)
    invalid = work / "invalid.sir"
    for old, new, diagnostic in (
        ('"narrow"', '"wide"', "conflicting DPI signatures"),
        ('"iiB"', '"iiL"', "invalid DPI input type"),
        ('"iiB"', '"BiB"', "invalid DPI function signature or result"),
    ):
        assert old in original
        invalid.write_text(original.replace(old, new))
        run("--load-sir=" + str(invalid), code=2, error=diagnostic)

    # Modern packed words and the deprecated DPI vector ABI are distinct (35.4, H.14).
    legacy = work / "legacy.sv"
    for version in ("DPI", "DPI-C"):
        other = "DPI-C" if version == "DPI" else "DPI"
        for export in (False, True):
            second = (f'function int later(int a); return a; endfunction\n'
                      f'export "{other}" pixel = function later;' if export else
                      f'import "{other}" pixel = function int later(int a);')
            first = (f'function int earlier(int a); return a; endfunction\n'
                     f'export "{version}" pixel = function earlier;' if export else
                     f'import "{version}" pixel = function int earlier(int a);')
            legacy.write_text(f'package p; {first} endpackage\nmodule top; {second} endmodule\n')
            for option in ("parse", "--dump-sir=1"):
                run(option, legacy, code=2, error="conflicting DPI versions for C linkage name 'pixel'")
    legacy.write_text('module top; import "DPI" function void legacy_bits(input bit [36:0] b); '
                      'endmodule\n')
    run("parse", legacy)
    # H.14.1 and H.14.2. An unused packed import requires no library.
    original = run("--dump-sir=1", legacy)
    saved = work / "legacy.sir"
    saved.write_text(original)
    assert run("--dump-sir=1", "--load-sir=" + str(saved)) == original
    assert run(legacy) == ""
    legacy.write_text('module top; import "DPI" function int shared(int a); '
                      'if (0) begin : unused import "DPI-C" shared = function int newer(int a); '
                      'end endmodule\n')
    run("parse", legacy)
    run("--dump-sir=1", legacy)

    print(f"{len(WIDTHS) * len(SHAPES) * 2} packed designs, {runs} executions")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True, type=Path)
    parser.add_argument("--library", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="kirimasim dpi packed ") as temp:
        check(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(temp))
