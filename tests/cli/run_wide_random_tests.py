#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Random values of more than 64 bits that depend on each other (1800-2023
18.5; RANDOMIZE_SPEC.md, "Random values of more than 64 bits").

Four groups. Operators: each operator of tools/gen_random_wide_matrix.py
with random variables as its operands, at 65, 128 and 200 bits, signed and
unsigned. After each call the design evaluates the same expression as an
ordinary statement does and compares. Values: constraints that leave a few
values, some of them on either side of the border between two words; every
value must be drawn and no other one. Forms: orders, soft constraints, modes,
names and contradictions, with what each call must give. Unknown: a value of
the state with an x bit in its second word is an error under each operator."""

import argparse
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
import gen_random_wide_matrix as matrix  # noqa: E402

CALLS = 3
B64 = 1 << 64


def operator_design(width, sign, rows):
    kind = f'bit {sign} [{width - 1}:0]'
    ends = f'a[{width - 1}:{width - 2}] != 0; a != b; c[64:0] != 0; k <= {width};'
    out = []
    for op, result, text in rows:
        out += [f'class c_{op};', f'  rand {kind} a, b, c;', '  rand bit signed [39:0] n;',
                '  rand bit [63:0] m;', '  rand bit [7:0] k;', '  rand bit f;',
                f'  rand bit {sign if result > 1 else ""} [{result - 1}:0] y;',
                f'  constraint result {{ y == ({text}); }}',
                # The operands depend on each other, too.
                f'  constraint ends {{ {ends} }}',
                '  function bit right();',
                f'    return y === ({text}) && {ends.replace(";", " &&").removesuffix(" &&")};',
                '  endfunction', 'endclass']
    out += ['module top;', '  initial begin']
    for op, _, _ in rows:
        out += ['    begin', f'      automatic c_{op} o = new;', f'      repeat ({CALLS})',
                f'        if (!o.randomize()) $display("{op} failed");',
                f'        else if (!o.right()) $display("{op} wrong %h %h %h %h %h %h %h %h", o.y, '
                'o.a, o.b, o.c, o.n, o.m, o.k, o.f);', '    end']
    return '\n'.join(out + ['    $display("done");', '  end', 'endmodule', ''])


def lit(width, value):
    return f"{width}'h{value & ((1 << width) - 1):x}"


# Width, sign, constraint and the values that it leaves.
VALUES = {
    'across_the_border': (128, 'unsigned', f'x inside {{[{lit(128, B64 - 3)}:{lit(128, B64 + 4)}]}};',
                          range(B64 - 3, B64 + 5)),
    'around_zero': (128, 'signed', "x > -128'sd3; x < 128'sd4;", range(-2, 4)),
    'below_the_least_word': (100, 'signed', f"x >= -{lit(100, B64 + 2).replace('h', 'sh')}; "
                             f"x <= -{lit(100, B64 - 2).replace('h', 'sh')};",
                             range(-B64 - 2, -B64 + 3)),
    'two_ranges': (130, 'unsigned', f'x inside {{[{lit(130, 1 << 129)}:{lit(130, (1 << 129) + 2)}], '
                   f'[{lit(130, 5)}:{lit(130, 7)}]}};',
                   [*range(1 << 129, (1 << 129) + 3), 5, 6, 7]),
    'multiples': (66, 'unsigned', f"x[2:0] == 0; x < {lit(66, B64 + 20)}; x >= {lit(66, B64 - 20)};",
                  range(B64 - 16, B64 + 20, 8)),
    'top_word_only': (129, 'unsigned', "x[127:0] == 0;", [0, 1 << 128]),
    'sum': (128, 'unsigned', f'x + 1 inside {{{lit(128, B64)}, {lit(128, 0)}, {lit(128, 1)}}};',
            [B64 - 1, (1 << 128) - 1, 0]),
}


def value_design(width, sign, constraint, values):
    values = list(values)
    calls = 40 * len(values)
    lines = ['class item;', f'  rand bit {sign} [{width - 1}:0] x;', f'  constraint c {{ {constraint} }}',
             'endclass', 'module top;', '  item o = new;', f'  int n[bit [{width - 1}:0]], other;',
             '  initial begin']
    lines += [f'    n[{lit(width, v)}] = 0;' for v in values]
    lines += [f'    repeat ({calls}) begin', '      if (!o.randomize()) $display("failed");',
              '      if (n.exists(o.x)) n[o.x]++; else other++;', '    end',
              '    foreach (n[v]) if (n[v] == 0) $display("%h never", v);',
              '    $display("other %0d", other);', '    $display("done");', '  end', 'endmodule', '']
    return '\n'.join(lines), 'other 0\ndone\n'


FORMS = {
    # x before s: one of the 2**128 values of x has s, so s is never drawn 1.
    'solve_before': ("""class item;
  rand bit s;
  rand bit [127:0] x;
  constraint c { s -> x == 0; solve x before s; }
endclass
module top;
  item o = new;
  int ones;
  initial begin
    repeat (50) begin void'(o.randomize()); ones += o.s; end
    $display("%0d", ones);
  end
endmodule
""", '0\n'),
    # s before x: s is as often 1 as 0.
    'solved_after': ("""class item;
  rand bit s;
  rand bit [127:0] x;
  constraint c { s -> x == 0; solve s before x; }
endclass
module top;
  item o = new;
  int ones;
  initial begin
    repeat (200) begin
      void'(o.randomize());
      ones += o.s;
      if (o.s && o.x != 0) $display("wrong");
    end
    $display("%0d", ones > 50 && ones < 150);
  end
endmodule
""", '1\n'),
    'soft': ("""class item;
  rand bit [127:0] x, y;
  constraint c { soft x == 128'h1_0000_0000_0000_0001; soft y == 7; x != y; }
endclass
module top;
  item o = new;
  initial begin
    void'(o.randomize());
    $display("%h %h", o.x, o.y);
    void'(o.randomize() with { x < 128'h1_0000_0000_0000_0001; x > 128'hffff_ffff_ffff_fffe; });
    $display("%0d %0d", o.x inside {128'hffff_ffff_ffff_ffff, 128'h1_0000_0000_0000_0000}, o.y);
    void'(o.randomize() with { disable soft x; x[127:1] == 0; x[0] == 1; });
    $display("%h %h", o.x, o.y);
  end
endmodule
""", '00000000000000010000000000000001 00000000000000000000000000000007\n'
     '1 7\n00000000000000000000000000000001 00000000000000000000000000000007\n'),
    'unique': ("""class item;
  rand bit [99:0] x[4];
  constraint c { unique {x}; foreach (x[i]) x[i] inside {[100'hffff_ffff_ffff_fffe:100'h1_0000_0000_0000_0001]}; }
endclass
module top;
  item o = new;
  initial begin
    repeat (20) begin
      if (!o.randomize()) $display("failed");
      o.x.sort();
      foreach (o.x[i]) if (o.x[i] != 100'hffff_ffff_ffff_fffe + i) $display("wrong %p", o.x);
    end
    $display("done");
  end
endmodule
""", 'done\n'),
    # The bits of the elements joined by a reduction (7.12.3), whose with clause
    # may also give a part or a wider value.
    'reductions': ("""class item;
  rand bit [127:0] x[3];
  rand bit [69:0] y[$];
  constraint c {
    x.or() == 128'h30_0000_0000_0000_0005; x.xor() with (item >> 60) == 'h100; x[0] != 0;
    y.size() == 4; y.and() with (item | 70'h1) == 70'h3f_0000_0000_0000_0001;
  }
endclass
module top;
  item o = new;
  initial begin
    repeat (20) begin
      if (!o.randomize()) $display("failed");
      if (o.x.or() != 128'h30_0000_0000_0000_0005 || o.x[0] == 0 ||
          o.x.xor() with (item >> 60) != 'h100) $display("wrong %p", o.x);
      if (o.y.and() with (item | 70'h1) != 70'h3f_0000_0000_0000_0001) $display("wrong %p", o.y);
    end
    $display("done");
  end
endmodule
""", 'done\n'),
    # A call that fails changes no variable (18.6.1).
    'contradiction': ("""class item;
  rand bit [127:0] x;
  rand bit [127:0] y;
  constraint c { x < y; }
endclass
module top;
  item o = new;
  initial begin
    o.x = 128'h5_0000_0000_0000_0006; o.y = 3;
    $display("%0d %h %h", o.randomize() with { y == 0; }, o.x, o.y);
    o.x.rand_mode(0);
    $display("%0d", o.randomize());
    $display("%h %0d", o.x, o.y > o.x);
    o.c.constraint_mode(0);
    $display("%0d", o.randomize() with { y[127:64] == 0; y == x[63:0]; });
    $display("%h %h", o.x, o.y);
  end
endmodule
""", '0 00000000000000050000000000000006 00000000000000000000000000000003\n1\n'
     '00000000000000050000000000000006 1\n1\n'
     '00000000000000050000000000000006 00000000000000000000000000000006\n'),
    # A variable named by the call; the other one is state (18.11).
    'named': ("""class item;
  rand bit [127:0] x;
  bit [127:0] y;
  constraint c { x == y + 1; }
endclass
module top;
  item o = new;
  initial begin
    o.x = 128'h1_0000_0000_0000_0000;
    $display("%0d %h %h", o.randomize(y), o.x, o.y);
    $display("%0d", o.randomize(null));
    o.y = 9;
    $display("%0d", o.randomize(null));
  end
endmodule
""", '1 00000000000000010000000000000000 0000000000000000ffffffffffffffff\n1\n0\n'),
    # Elements that are state, of each kind of array.
    'elements': ("""class item;
  rand bit [127:0] x[4];
  bit [127:0] s[2], d[], q[$], m[int];
  constraint c { x[0] == s[1]; x[1] == d[0]; x[2] == q[1]; x[3] == m[5] + 1; }
endclass
module top;
  item o = new;
  initial begin
    o.s[1] = 128'h1_0000_0000_0000_000a; o.d = '{128'h2_0000_0000_0000_000b};
    o.q = '{0, 128'h3_0000_0000_0000_000c}; o.m[5] = 128'h4_ffff_ffff_ffff_ffff;
    $display("%0d", o.randomize());
    foreach (o.x[i]) $display("%h", o.x[i]);
  end
endmodule
""", '1\n0000000000000001000000000000000a\n0000000000000002000000000000000b\n'
     '0000000000000003000000000000000c\n00000000000000050000000000000000\n'),
    # std::randomize (18.12): variables, values and constants of the scope.
    'scope': ("""module top;
  bit [127:0] x, y, low = 128'h5_0000_0000_0000_0007;
  bit [99:0] z;
  initial begin
    $display("%0d", std::randomize(x, y, z) with {
      x > low; x < 128'h5_0000_0000_0000_0009; y == x + low; z == low - 1;
    });
    $display("%h %h %h", x, y, z);
  end
endmodule
""", '1\n00000000000000050000000000000008 000000000000000a000000000000000f '
     '0000000050000000000000006\n'),
    # Values of the caller, read before the call (18.7).
    'caller': ("""class item;
  rand bit [127:0] x;
  rand bit [199:0] w;
endclass
module top;
  item o = new;
  initial begin
    automatic bit [127:0] low = 128'hffff_ffff_ffff_ffff_ffff_ffff_ffff_fffe;
    automatic logic signed [69:0] s = -1;
    $display("%0d", o.randomize() with { x > low; w == s; });
    $display("%h %h", o.x, o.w);
  end
endmodule
""", '1\n' + 'f' * 32 + ' ' + '0' * 32 + '3' + 'f' * 17 + '\n'),
}


# Values of the state with an x bit in the second word only: the error of
# 18.3, as for narrow values, and not that of a condition (18.5.12).
UNKNOWN = """class item;
  rand bit [127:0] x;
endclass
module top;
  item o = new;
  logic [127:0] s = {60'd0, 4'bx, 64'd5};
  logic [7:0] k = 8'bx;
  initial void'(o.randomize() with { @; });
endmodule
"""
UNKNOWN_IN = ('x == s', 'x != s', 'x < s', 's >= x', 'x + s == 1', 'x inside {5, [s:s + 1]}',
              '(x << s) == 0', '(x >> k) == 1', '|(x & s)', '(x[0] ? s : x) == 3',
              '{s, x} != 0', "x == 128'(s[70:60])")


def run(tool, directory, name, text):
    path = directory / f'{name}.sv'
    path.write_text(text)
    try:
        r = subprocess.run([tool, path.name], cwd=directory, capture_output=True, text=True,
                           timeout=280)
    except subprocess.TimeoutExpired:
        return 'time', '', ''
    return r.returncode, r.stdout, r.stderr


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--only', default='')
    args = parser.parse_args()
    tool = args.kirimasim.resolve()
    cases = {}
    for width in matrix.WIDTHS:
        for sign in matrix.SIGNS:
            # $onehot reads no random variable yet (RANDOMIZE_SPEC.md, "Not yet").
            rows = [r for r in matrix.operators(width) if not r[0].startswith('one_hot')]
            for part in range(4):
                cases[f'operators_{sign}_{width}_{part}'] = (
                    operator_design(width, sign, rows[part::4]), 'done\n')
    for name, row in VALUES.items():
        cases[f'values_{name}'] = value_design(*row)
    for name, (text, expected) in FORMS.items():
        cases[f'form_{name}'] = (text, expected)
    cases = {n: c for n, c in cases.items() if args.only in n}
    failures = 0
    with tempfile.TemporaryDirectory() as temporary:
        directory = Path(temporary)
        with ThreadPoolExecutor(args.jobs) as pool:
            jobs = {n: pool.submit(run, tool, directory, n, c[0]) for n, c in cases.items()}
        for name, job in jobs.items():
            code, out, err = job.result()
            if code != 0 or out != cases[name][1]:
                failures += 1
                print(f'{name}: exit {code}\n{out[:600]}{err[-600:]}')
        if not args.only:
            for k, text in enumerate(UNKNOWN_IN):
                cases[text] = ()
                code, _, err = run(tool, directory, f'unknown_{k}', UNKNOWN.replace('@', text))
                if code != 2 or 'kirima-constraint-unknown' not in err:
                    failures += 1
                    print(f'unknown in {text}: exit {code}\n{err[-600:]}')
    print(f'{len(cases) - failures} of {len(cases)} passed')
    return failures != 0


if __name__ == '__main__':
    sys.exit(main())
