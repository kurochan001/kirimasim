#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""DPI array handles and normalized fixed buffers (35.5.6, H.7.6, H.8.7, H.8.8)."""

import argparse
import itertools
from pathlib import Path
import subprocess
import tempfile


def design(rank, seed, mask, kind, width, automatic=False):
    lows = [seed - 5 + 3 * i for i in range(rank)]
    sizes = [2 + (seed + i) % 2 for i in range(rank)]
    ranges = []
    for i, (low, size) in enumerate(zip(lows, sizes)):
        high = low + size - 1
        ranges.append(f"[{high}:{low}]" if mask & (1 << i) else f"[{low}:{high}]")
    types = ("int", f"logic [{width + 3}:4]", f"bit [5:{width + 4}]", "logic", "bit")
    decl = types[kind]
    dims = "".join(ranges)
    unsized = "[]" * rank
    lines = ["module top;", f"typedef {decl} element_t;",
             'import "DPI-C" function int audit_array(int rank, int seed, int mask, int kind, int width,',
             f"    input element_t a{unsized}, output element_t o{unsized}, inout element_t m{unsized});"]
    if automatic:
        lines.append("task automatic exercise();")
    lines += [f"element_t a{dims}, o{dims}, m{dims};", "int status;"]
    if not automatic:
        lines.append("initial begin")

    def value(pos, delta):
        if kind == 0:
            return str((seed + pos, 300 - pos, seed - pos, seed - pos + 57)[delta])
        if kind in (3, 4):
            digits = ("01zx" if kind == 3 else "01")
            return "1'b" + digits[(seed + pos + (0, 1, 2, 0)[delta]) % len(digits)]
        digits = "01zx" if kind == 1 else "0101"
        bits = [digits[(seed + (0, 1, 2, 0)[delta] + pos * 7 + j // 7 + 5 * j) % 4]
                for j in reversed(range(width))]
        return f"{width}'b{''.join(bits)}"

    indices = itertools.product(*(range(low, low + n) for low, n in zip(lows, sizes)))
    elements = ["".join(f"[{i}]" for i in idx) for idx in indices]
    for pos, addr in enumerate(elements):
        lines.append(f"a{addr} = {value(pos, 0)}; m{addr} = {value(pos, 2)}; o{addr} = '1;")
    lines += [f"status = audit_array({rank}, {seed}, {mask}, {kind}, {width}, a, o, m);",
              'if (status) $fatal(1, "C array check %0d", status);']
    for pos, addr in enumerate(elements):
        lines += [f"if (a{addr} !== {value(pos, 0)} || o{addr} !== {value(pos, 1)} || "
                  f'm{addr} !== {value(pos, 3)}) $fatal(1, "copy at {addr}");']
    lines += (["endtask", "initial begin exercise(); exercise();"] if automatic else [])
    return "\n".join([*lines, '$display("passed"); end endmodule', ""])


def fixed_design(rank, flags, automatic):
    # The source is traversed from the numeric low end of every axis.
    sizes = [2 + i % 2 for i in range(rank)]
    low = [2*i - 5 for i in range(rank)]
    ranges = []
    for i, (a, size) in enumerate(zip(low, sizes)):
        b = a + size - 1
        ranges.append(f"[{b}:{a}]" if flags & (1 << i) else f"[{a}:{b}]")
    dims = "".join(ranges)
    cells = ["".join(f"[{n}]" for n in index) for index in itertools.product(
        *(range(a, a + size) for a, size in zip(low, sizes)))]
    lines = ["module top;", f"typedef int block_t {dims};",
             'import "DPI-C" function int fixed_numeric(int n, input block_t src, '
             'output block_t dst, inout block_t delta);',
             "task automatic exercise();" if automatic else "",
             "block_t source, copied, values;",
             "" if automatic else "initial begin"]
    for i, pos in enumerate(cells):
        lines.append(f"source{pos}={107+i}; copied{pos}=17; values{pos}={73-i};")
    lines.append(f'if (fixed_numeric({len(cells)},source,copied,values)) $fatal(1,"C order");')
    for i, pos in enumerate(cells):
        lines.append(f"if (copied{pos} !== {56+i} || values{pos} !== {50-i} || "
                     f'source{pos} !== {107+i}) $fatal(1,"copy {pos}");')
    if automatic:
        lines += ["endtask", "initial begin exercise(); exercise();"]
    return "\n".join([*lines, '$display("passed"); end endmodule', ""])


def fixed_cases():
    for rank in range(1, 5):
        for mask in range(1 << rank):
            yield fixed_design(rank, mask, bool(mask % 2))
    yield """module top;
    typedef logic [64:0] word_t;
    import "DPI-C" function int fixed_vectors(input word_t src[2:0], output word_t dst[2:0],
                                             inout bit [64:0] data[2:0]);
    word_t a[2:0], b[2:0];
    bit [64:0] data[2:0];
    initial begin
      for (int i=0; i<3; i++) begin
        a[i]={1'bx,32'bz,32'(i+11)}; b[i]='0; data[i]={1'b1,32'b0,32'(i)};
      end
      if (fixed_vectors(a,b,data)) $fatal(1,"C words");
      for (int i=0; i<3; i++)
        if (b[i] !== a[i] || data[i] !== {1'b1,32'(i+7),32'(i)}) $fatal(1,"packed");
      $display("passed");
    end endmodule
"""
    # Map the same declared sequence to oppositely directed formal ranges.
    yield """module top;
    import "DPI-C" task fixed_mixed(input int a[6:2], input int b[], output int c[6:2]);
    int up[-3:1], out[10:14];
    initial begin
      for (int i=0; i<5; ++i) up[i-3]=i+4;
      repeat (2) begin
        fixed_mixed(up,up,out);
        for (int i=0; i<5; ++i)
          if (out[i+10] != up[i-3]*(5-i)) $fatal(1,"formal bounds");
        up[1]+=10;
      end
      $display("passed");
    end endmodule
"""


def verify(exe, library, root):
    def run(*args, code=0, error=None):
        p = subprocess.run([exe, "--cache-dir=" + str(root / "cache"), *map(str, args)],
                           cwd=root, capture_output=True, text=True, timeout=60)
        assert p.returncode == code and (error is None or error in p.stderr), (args, p.stderr)
        return p.stdout

    for design_text in fixed_cases():
        source, saved = root / "fixed.sv", root / "fixed.sir"
        source.write_text(design_text)
        text = run("--dump-sir=1", source)
        saved.write_text(text)
        load = "--load-sir=" + str(saved)
        assert run("--dump-sir=1", load) == text
        for tier in ("vm", "native"):
            assert run("--tier=" + tier, "-sv_lib", library, source) == "passed\n"
        source.unlink()
        for tier in ("vm", "native"):
            assert run("--tier=" + tier, "-sv_lib", library, load) == "passed\n"

    # A C symbol cannot change the extent of one fixed dimension or
    # switch between an open handle and a data buffer in saved SIR.
    source = root / "shapes.sv"
    source.write_text('''module top;
      import "DPI-C" function int small_fixed(input int a[2]);
      import "DPI-C" function int larger_fixed(input int a[3]);
      import "DPI-C" function int handle_only(input int a[]);
      int x[2], y[3];
      initial $display("%d %d %d",small_fixed(x),larger_fixed(y),handle_only(x));
    endmodule
    ''')
    text = run("--dump-sir=1", source)
    invalid = root / "conflict.sir"
    for name in ("larger_fixed", "handle_only"):
        assert name in text
        invalid.write_text(text.replace(name, "small_fixed"))
        run("--load-sir=" + str(invalid), code=2, error="conflicting DPI signatures")

    for rank, kind in itertools.product(range(1, 5), range(5)):
        width = (32, (1, 33, 65, 129)[rank-1], (32, 64, 97, 127)[rank-1], 1, 1)[kind]
        sv, sir = root / "arrays.sv", root / "arrays.sir"
        sv.write_text(design(rank, (rank + kind) % 4, 9 + kind, kind, width, bool(kind % 2)))
        text = run("--dump-sir=1", sv)
        sir.write_text(text)
        load = "--load-sir=" + str(sir)
        assert run("--dump-sir=1", load) == text
        for tier, source in itertools.product(("vm", "native"), (sv, load)):
            assert run("--tier=" + tier, "-sv_lib", library, source) == "passed\n"
    # An unrecognized direction must be diagnosed when loading saved SIR.
    invalid = root / "invalid.sir"
    assert '"iiiiiiiiiiiIbObMb"' in text
    invalid.write_text(text.replace('"iiiiiiiiiiiIbObMb"', '"iiiiiiiiiiilbObMb"'))
    run("--load-sir=" + str(invalid), code=2, error="DPI")

    sv.write_text("""module top;
      import "DPI-C" function int numeric_arrays(inout byte b[], inout shortint unsigned h[],
        inout int unsigned i[], inout longint j[], inout shortreal f[], inout real d[]);
      import "DPI-C" function int replace_ends(inout int values[]);
      byte b[-1:-2]; shortint unsigned h[7:8]; int unsigned i[5:4];
      longint j[-4:-5]; shortreal f[5:6]; real d[5:4];
      int up[-2:3], down[10:7]; int rc;
      initial begin
        b[-2]=-17; h[8]=65520; i[4]=32'hf0132435; j[-4]=-64'sd5000000007;
        f[5]=-0.25; d[5]=9.5;
        rc=numeric_arrays(b,h,i,j,f,d);
        if (rc || b[-2]!=-20 || h[8]!=65525 || i[4]!=32'h70132435 ||
            j[-4]!=-64'sd4999999995 || f[5]!=2.0 || d[5]!=-4.75) $fatal(1,"numeric %0d",rc);
        up[-2]=3; up[3]=9; down[10]=10; down[7]=7;
        if (replace_ends(up)!=6 || replace_ends(down)!=4) $fatal;
        if (up[-2]!=4 || up[3]!=13 || down[10]!=14 || down[7]!=8) $fatal;
        $display("passed");
      end endmodule
    """)
    sir.write_text(run("--dump-sir=1", sv))
    for tier, source in itertools.product(("vm", "native"), (sv, load)):
        assert run("--tier=" + tier, "-sv_lib", library, source) == "passed\n"


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--kirimasim", type=Path, required=True)
    cli.add_argument("--library", type=Path, required=True)
    args = cli.parse_args()
    with tempfile.TemporaryDirectory(prefix="kirimasim dpi arrays ") as temp:
        verify(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(temp))
    print("32 fixed and 20 open array designs passed")
