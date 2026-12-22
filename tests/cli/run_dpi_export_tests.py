#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check named C calls into SV, instance selection, scalar ABIs and nested activation restoration."""

import argparse
import itertools
import json
from pathlib import Path
import subprocess
import tempfile


SCALARS = (("bit", "bit"), ("logic", "logic"), ("byte", "byte"),
           ("ubyte", "byte unsigned"), ("short", "shortint"), ("ushort", "shortint unsigned"),
           ("int", "int"), ("uint", "int unsigned"), ("long", "longint"),
           ("ulong", "longint unsigned"), ("single", "shortreal"), ("real", "real"))


def design(first, second, value):
    scalars = []
    for name, kind in SCALARS:
        scalars.extend([f'  export "DPI-C" {name}_sv = function echo_{name};',
                        f'  function automatic {kind} echo_{name}(input {kind} x); entries++; return x; endfunction'])
    return "\n".join([
        "module child #(parameter int BASE = 3);", "  int calls, entries;",
        '  import "DPI-C" context function int nested_callback(input int x);',
        '  import "DPI-C" context function int visit_scopes(input string peer, int x);',
        '  import "DPI-C" context function int exercise_scalars();',
        '  import "DPI-C" function chandle test_marker();',
        '  import "DPI-C" context function int absent_export();',
        '  import "DPI-C" function int forbidden_export();',
        '  import "DPI-C" context function void stop_from_c();',
        '  export "DPI-C" inner_sv = function inner;',
        '  function automatic int inner(input int x); entries++; return BASE + 2*x; endfunction',
        '  export "DPI-C" score_sv = function score;',
        '  function automatic int score(input int x); entries++; calls++; return nested_callback(x) + calls; endfunction',
        '  export "DPI-C" text_sv = function verify_text;',
        '  function automatic int verify_text(string text, chandle h);',
        '    entries++;',
        '    if (text == "first string" && h == test_marker()) return 1;',
        '    if (text == "second string" && h == null) return 2;',
        '    return 0; endfunction',
        '  export "DPI-C" stop_sv = function stop_now;',
        '  function void stop_now(); $finish(0); $display("after finish in SV"); endfunction',
        *scalars,
        '  task automatic visit(input string path, int x);',
        '    if (exercise_scalars() != 1) $fatal(1, "scalar ABI");',
        '    $display("scores %0d", visit_scopes(path, x)); endtask',
        '  task failures(); int ignored;',
        '    if ($test$plusargs("absent")) ignored = absent_export();',
        '    if ($test$plusargs("ordinary")) ignored = forbidden_export();',
        '    if ($test$plusargs("stop")) stop_from_c(); endtask',
        'endmodule', f'module top; child #({first}) a(); child #({second}) b();',
        f'  initial begin a.failures(); a.visit("top.b", {value}); b.visit("top.a", {value+3});',
        '    $display("counts %0d %0d entries %0d %0d", a.calls, b.calls, a.entries, b.entries); end',
        '  final $display("final"); endmodule', ""])


def expected(first, second, v):
    a = 1000*(first + 2*v + 1) + second + 2*(v+1) + 1
    b = 1000*(second + 2*(v+3) + 2) + first + 2*(v+4) + 2
    return f"scores {a}\nscores {b}\ncounts 2 2 entries 24 24\nfinal\n"


def check(exe, plugin, root):
    library = plugin.with_suffix("")

    def run(*args, code=0):
        r = subprocess.run([exe, "--cache-dir=cache", *map(str, args)], cwd=root,
                           capture_output=True, text=True, timeout=60)
        assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
        return r

    sv = root/"export.sv"
    sv.write_text(design(3, 25, 11))
    sir = root/"export.sir"
    original = run("--dump-sir=1", sv).stdout
    sir.write_text(original)
    load = "--load-sir=" + str(sir)
    assert run("--dump-sir=1", load).stdout == original
    for tier, source in itertools.product(("--tier=vm", "--tier=native"), (sv, load)):
        assert run(tier, "-sv_lib", library, source).stdout == expected(3, 25, 11)
        for arg, diagnostic in (("+absent", "absent from the selected scope"),
                                ("+ordinary", "requires a context import"),
                                ("+stop", None)):
            r = run(tier, "-sv_lib", library, "--result=end.json", source, arg,
                    code=2 if diagnostic else 0)
            result = json.loads((root/"end.json").read_text())
            assert r.stdout == "final\n", (arg, r.stdout, r.stderr)
            assert result["end"]["reason"] == ("error" if diagnostic else "finish"), result
            if diagnostic:
                assert diagnostic in r.stderr and result["first_error"]["line"] > 0
    assert run("--cxx=/missing/export-compiler", "--dump-sir=1", sv).stdout == original
    assert "cannot compile DPI export adapter" in run("--cxx=/missing/export-compiler",
               "-sv_lib", library, sv, code=2).stderr
    # 35.5.3, 35.7: the context import calls the exports only after
    # initialization, but the system loader needs their addresses earlier.
    vpi = "--vpi=" + str(plugin)
    listing = root/"combined.list"
    listing.write_text(f"#!SV_LIBRARIES\n  {library}\n")
    orders = [(vpi, "-sv_lib", library), ("-sv_lib", library, vpi),
              ("-sv_liblist", listing, vpi)]
    wanted = "bridge ready\n" + expected(3, 25, 11)
    for tier, source, flags in itertools.product(("--tier=vm", "--tier=native"), (sv, load), orders):
        r = run(tier, *flags, source)
        assert r.stdout == wanted, (r.stdout, r.stderr)
    # A VPI registration needed for elaboration must still take effect.
    mixed = root/"mixed.sv"
    mixed.write_text(design(3, 25, 11).replace(
        "initial begin a.failures();", 'initial begin $display("flag %0d", $bridge_flag()); a.failures();'))
    for tier in ("--tier=vm", "--tier=native"):
        r = run(tier, *orders[0], mixed)
        assert r.stdout == "bridge ready\nflag 42\n" + expected(3, 25, 11), (r.stdout, r.stderr)
    r = run("--cxx=/missing/export-compiler", "--result=joint.json", *orders[1], sv, code=2)
    assert not r.stdout and "cannot compile DPI export adapter" in r.stderr, (r.stdout, r.stderr)
    assert json.loads((root/"joint.json").read_text())["stage"] == "dpi_load"

    # One C symbol can name distinct SV functions in each declaration scope.
    scoped = """export "DPI-C" inner_sv = function unit_inner;
function automatic int unit_inner(int x); return 17+x; endfunction
import "DPI-C" context function int nested_callback(int x);
function automatic int unit_probe(int x); return nested_callback(x); endfunction
package pkg;
  export "DPI-C" inner_sv = function pkg_inner;
  function automatic int pkg_inner(int x); return 27+x; endfunction
  import "DPI-C" context function int nested_callback(int x);
  function automatic int probe(int x); return nested_callback(x); endfunction
endpackage
"""
    generate = """if (1) begin : outer
  if (1) begin : inner
    export "DPI-C" inner_sv = function gen_inner;
    function automatic int gen_inner(int x); return 37+x; endfunction
    import "DPI-C" context function int nested_callback(int x);
    function automatic int probe(int x); return nested_callback(x); endfunction
  end
end
"""
    probe = 'initial begin $display("owners %0d %0d %0d", unit_probe(3), pkg::probe(3), outer.inner.probe(3));'
    sv.write_text(scoped + design(3, 25, 11).replace('initial begin a.failures();',
                                                     generate + probe + ' a.failures();'))
    sir.write_text(run("--dump-sir=1", sv).stdout)
    for tier, source in itertools.product(("--tier=vm", "--tier=native"), (sv, load)):
        assert run(tier, "-sv_lib", library, source).stdout == "owners 20 30 40\n" + expected(3, 25, 11)
    for old, new in (('dpiExport="inner_sv"', 'dpiExport="bad name"'),
                     ('dpiScope="top.a"', 'dpiScope="missing"'),
                     ('dpiScope="top.b";dpiSignature="iii"', 'dpiScope="top.a";dpiSignature="iii"'),
                     ('dpiExport="inner_sv";dpiScope="top.a";dpiSignature="iii"',
                      'dpiExport="inner_sv";dpiScope="top.a";dpiSignature="did"')):
        assert old in original
        sir.write_text(original.replace(old, new, 1))
        assert "invalid or conflicting scoped DPI export" in run(load, code=2).stderr


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--library", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(args.kirimasim.resolve(), args.library.resolve(), Path(tmp))
