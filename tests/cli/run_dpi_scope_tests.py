#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check context imports at their declaration, including location and scope-local C data."""

import argparse
from pathlib import Path
import subprocess
import tempfile


def design(children, scopes, rounds):
    declaration = [
        'import "DPI-C" context function int scope_probe(string expected, string peer,',
        "                                                string path, int line, int round);",
        "function automatic int check_scope(string owner, string peer, int round);",
        "  return scope_probe(owner, peer, `__FILE__, `__LINE__, round);",
        "endfunction",
    ]
    lines = []
    for begin, end in (("package pkg;", "endpackage"), ("module leaf;", "endmodule"),
                       ("interface link;", "endinterface")):
        lines.extend([begin, *declaration, end])
    lines.extend(["module top;", *declaration, "link bus();"])
    names = [("top", "check_scope"), ("pkg", "pkg::check_scope"), ("top.bus", "bus.check_scope")]
    for i in range(children):
        leaf = f"child{i}"
        lines.append(f"leaf {leaf}();")
        names.append(("top." + leaf, leaf + ".check_scope"))
    path = []
    for i in range(scopes):
        path.append("g" + str(i))
        lines.extend(["if (1) begin : " + path[-1], *declaration])
        names.append(("top." + ".".join(path), ".".join(path + ["check_scope"])))
    lines.extend(["end"] * scopes)
    lines.extend(["integer err;", "initial begin"])
    for turn in range(rounds):
        for i, (owner, func) in enumerate(names):
            peer = names[(i + 1) % len(names)][0]
            lines.extend([f'err = {func}("{owner}", "{peer}", {turn});',
                          f'if (err) $fatal(1, "scope {owner} round {turn} error %0d", err);'])
    return "\n".join([*lines, '$display("passed");', "end", "endmodule", ""])


def verify(exe, library, root):
    def run(*args, code=0, error=None):
        r = subprocess.run([exe, "--cache-dir=" + str(root / "cache"), *map(str, args)], cwd=root,
                           capture_output=True, text=True, timeout=60)
        assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
        if error is not None:
            assert error in r.stderr, (args, r.stderr)
        return r.stdout

    for children, scopes in ((0, 0), (2, 0), (0, 2), (3, 3)):
        sv = root / "scopes.sv"
        sv.write_text(design(children, scopes, 4))
        sir = root / "scopes.sir"
        text = run("--dump-sir=1", sv)
        sir.write_text(text)
        load = "--load-sir=" + str(sir)
        assert run("--dump-sir=1", load) == text
        # A scope is the sole optional final operand and must be a nonempty name.
        call = text.index('"$dpi.call"')
        end = text.index("];loc=", call)
        start = text.rindex(",name{text=", call, end)
        scope = text[start:end]
        assert scope.endswith('";}') and len(scope) > len(',name{text="";}')
        invalid = root / "invalid.sir"
        for replacement in (',name{text="";}', ',text{text="";}', ',const{id=0;}',
                            scope + scope):
            invalid.write_text(text[:start] + replacement + text[end:])
            run("--load-sir=" + str(invalid), code=2, error="declaring scope")
        for tier in ("vm", "native"):
            for source in (sv, load):
                assert run("--tier=" + tier, "-sv_lib", library, source) == "passed\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--library", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="kirimasim dpi scopes ") as temp:
        verify(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(temp))
    print("DPI declaring scopes and caller locations passed")
