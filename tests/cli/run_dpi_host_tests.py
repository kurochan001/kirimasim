#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Use the VPI services of a DPI library without loading a VPI plugin."""

import argparse
from pathlib import Path
import subprocess
import tempfile


def design(children, rounds):
    calls = []
    for turn in range(rounds):
        for child in range(children):
            a, b = 17 + child + 7 * turn, 200 + child + 7 * turn
            calls.extend([f"cell_{child}.data = {a};",
                          f'err = check_signal("top.cell_{child}.data", {a}, {b});',
                          f'if (err || cell_{child}.data !== {b}) $fatal(1, "signal %0d", err);'])
    return "\n".join([
        "module leaf; logic [11:0] data; endmodule", "module top;",
        'import "DPI-C" function int check_arguments();',
        'import "DPI-C" context function int check_signal(string path, int previous, int value);',
        *(f"leaf cell_{i}();" for i in range(children)), "int err;",
        "initial begin", 'if (check_arguments()) $fatal(1, "argv");',
        'if (!$test$plusargs("token=17")) $fatal(1, "plusargs");',
        *calls, '$display("passed"); end endmodule', "",
    ])


RUNTIME = ("--run-args", "-mixed", "+token=17", "--version", "value with spaces")


def verify(exe, library, root):
    def run(*args):
        p = subprocess.run([exe, "--cache-dir=" + str(root / "cache"), *map(str, args)],
                           cwd=root, capture_output=True, text=True, timeout=60)
        assert not p.returncode, (args, p.stderr)
        return p.stdout

    quiet = 'module top; import "DPI-C" context function int absent();\n' \
            'initial $display("passed"); endmodule\n'
    ordinary = 'module top; import "DPI-C" function int check_arguments();\n' \
               'initial begin if (check_arguments()) $fatal; $display("passed"); end endmodule\n'
    for source, reflected, options in ((quiet, True, ()), (ordinary, False, ("-sv_lib", library)),
                                       (design(3, 4), True, ("-sv_lib", library))):
        sv = root / "host.sv"
        sv.write_text(source)
        sir = root / "host.sir"
        text = run("--dump-sir=1", sv)
        assert ("foreignReflection=true" in text) == reflected
        sir.write_text(text)
        load = "--load-sir=" + str(sir)
        assert run("--dump-sir=1", load) == text
        for tier in ("vm", "native"):
            for model in (sv, load):
                assert run("--tier=" + tier, *options, model, *RUNTIME) == "passed\n"


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--kirimasim", type=Path, required=True)
    cli.add_argument("--library", type=Path, required=True)
    args = cli.parse_args()
    with tempfile.TemporaryDirectory(prefix="kirimasim dpi host ") as temp:
        verify(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(temp))
    print("DPI library command line, hierarchy, callbacks, force and release passed")
