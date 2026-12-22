#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""DPI array handles and normalized fixed buffers (35.5.6, H.7.6, H.8.7, H.8.8)."""

import argparse
import itertools
from pathlib import Path
import subprocess
import tempfile


def design(rank, seed, mask, kind, width, automatic=False, container=None):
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
    if container:
        dims = container
        lows, sizes = [0], [seed]
        audit = f"audit_dynamic({seed}, {kind}, {width}, a, o, m)"
        head = 'import "DPI-C" function int audit_dynamic(int n, int kind, int width,'
    else:
        audit = f"audit_array({rank}, {seed}, {mask}, {kind}, {width}, a, o, m)"
        head = 'import "DPI-C" function int audit_array(int rank, int seed, int mask, int kind, int width,'
    lines = ["module top;", f"typedef {decl} element_t;",
             head,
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
    if container:
        for name in ("a", "m", "o"):
            if container == "[]":
                lines.append(f"{name} = new[{seed}];")
            elif seed:
                lines.append(f"repeat ({seed}) {name}.push_back('0);")
    for pos, addr in enumerate(elements):
        lines.append(f"a{addr} = {value(pos, 0)}; m{addr} = {value(pos, 2)}; o{addr} = '1;")
    lines += [f"status = {audit};",
              'if (status) $fatal(1, "C array check %0d", status);']
    if container:
        lines.append(f"if (a.size() != {seed} || o.size() != {seed} || m.size() != {seed}) "
                     '$fatal(1, "length changed");')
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
    # A sized formal uses its declared bounds even with a dynamic
    # actual. Copy-out sizes an initially empty target from that formal.
    for src, out, acc in itertools.product(("[]", "[$]"), repeat=3):
        for dims, descending in (("[-2:0]", False), ("[4:2]", True)):
            order = (2, 1, 0) if descending else (0, 1, 2)

            def pattern(base, step):
                return "'{" + ", ".join(str(base + i*step) for i in order) + "}"

            yield f"""module top;
            import "DPI-C" function int fixed_numeric(int n, input int a{dims},
                     output int b{dims}, inout int m{dims});
            int a{src}, b{out}, m{acc}, rc;
            initial begin
              a = {pattern(107, 1)};
              m = {pattern(73, -1)};
              rc = fixed_numeric(3, a, b, m);
              if (rc || b.size()!=3 || m.size()!=3) $fatal(1,"formal size");
              for (int i=0; i<3; ++i) begin
                int k;
                k = {"2-i" if descending else "i"};
                if (a[i] != 107+k || b[i] != 56+k || m[i] != 50-k) $fatal(1,"order");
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

    for length in (0, 2, 4):
        source.write_text(f"""module top;
          import "DPI-C" function int fixed_numeric(int n, input int a[3],
                            output int b[3], inout int m[3]);
          int a[], b[], m[]; int rc;
          initial begin
            a = new[{length}];
            m = new[3];
            rc = fixed_numeric(3, a, b, m);
          end endmodule
        """)
        for tier in ("vm", "native"):
            run("--tier=" + tier, "--fail-on-error", "-sv_lib", library, source, code=1,
                error="the source array has not as many elements as its fixed-size target")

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

    sv, sir = root / "arrays.sv", root / "arrays.sir"
    load = "--load-sir=" + str(sir)

    def check_open(case):
        sv.write_text(case)
        text = run("--dump-sir=1", sv)
        sir.write_text(text)
        assert run("--dump-sir=1", load) == text
        for tier, source in itertools.product(("vm", "native"), (sv, load)):
            assert run("--tier=" + tier, "-sv_lib", library, source) == "passed\n"
        return text

    for rank, kind in itertools.product(range(1, 5), range(5)):
        width = (32, (1, 33, 65, 129)[rank-1], (32, 64, 97, 127)[rank-1], 1, 1)[kind]
        text = check_open(design(rank, (rank + kind) % 4, 9 + kind, kind, width, bool(kind % 2)))
    # An unrecognized direction must be diagnosed when loading saved SIR.
    invalid = root / "invalid.sir"
    assert '"iiiiiiiiiiiIbObMb"' in text
    invalid.write_text(text.replace('"iiiiiiiiiiiIbObMb"', '"iiiiiiiiiiilbObMb"'))
    run("--load-sir=" + str(invalid), code=2, error="DPI")

    # A legal call to the same import precedes the error. Even without
    # linking C, locate the second call before execution (7.7, 35.5.6.1).
    for shape, sub in itertools.product(("[]", "[$]", "[$:2]"), ("function void", "task")):
        sv.write_text(f"""module top;
  typedef int readings{shape};
  import "DPI-C" {sub} sample(output int dst[]);
  int slots[7:5];
  readings data;
  initial begin
    sample(slots);
    sample(data);
  end
endmodule
""")
        for args in (("parse",), ("--dump-sir=1",), ()):
            assert not run(*args, sv, code=2,
                           error="arrays.sv:8:5: error: an unsized DPI output cannot take")

    for actual, n, kind in itertools.product(("[]", "[$]", "[$:3]"), (0, 1, 4), range(5)):
        width = (32, 129, 65, 1, 1)[kind]
        # 7.7: even a preallocated actual cannot supply an unsized output.
        # Keep each original call and load the C symbol so linkage cannot mask it.
        original = design(1, n, 0, kind, width, actual != "[$]", actual)
        sv.write_text(original)
        for tier in ("vm", "native"):
            run("--tier=" + tier, "-sv_lib", library, sv, code=2,
                error="an unsized DPI output cannot take a dynamic array or queue")
        text = check_open(original.replace("output element_t o", "inout element_t o"))
    # The last design uses a queue. A fixed formal requires a frame
    # with explicit ranges, and the code must agree with the element.
    for before, after, diagnostic in (("IbMbMb", "rbwbub", "invalid DPI fixed array frame"),
                                      ("IbMbMb", "IiMiMi", "invalid DPI open array frame"),
                                      ("IbMbMb", "IbObMb", "invalid DPI open array frame")):
        assert before in text
        sir.write_text(text.replace(before, after))
        run(load, code=2, error=diagnostic)

    # Equal numerical bounds do not imply the same extent or increment.
    # The first input is captured before a subsequent argument grows it.
    check_open("""module top;
      import "DPI-C" function int inspect_lengths(input int a[], input int n, input int b[]);
      import "DPI-C" function int replace_ends(inout int data[]);
      int q[$], d[], fixed_pair[0:-1], fixed_one[0:0];
      function automatic int grow();
        q.push_back(19);
        return q.size();
      endfunction
      initial begin
        q = '{11,13};
        if (inspect_lengths(q, grow(), q) || q[1] != 13) $fatal;
        if (replace_ends(d) != -1 || d.size() != 0) $fatal;
        fixed_pair = '{3,7};
        if (replace_ends(fixed_pair) != 2 || fixed_pair[0] != 7 || fixed_pair[-1] != 8) $fatal;
        fixed_one[0] = 20;
        if (replace_ends(fixed_one) != 1 || fixed_one[0] != 25) $fatal;
        if (replace_ends(q) != 3 || q[0] != 12 || q[2] != 23) $fatal;
        $display("passed");
      end endmodule
    """)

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
    print("48 fixed and 66 open array designs passed; 45 unsized outputs rejected")
