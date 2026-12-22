#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Substitution of typed and untyped integral actuals, IEEE 1800-2023 16.8.1."""

import argparse
import collections
import itertools
import re
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import bounded_run  # noqa: E402


def cases(four):
    for n in (1, 2, 8, 32, 65, 129):
        mask = (1 << n) - 1
        for expr, result, self_width in [
                ('a + b', 2, 1), ('a - b - a', -1, 1), ('~a', -2, 1),
                ('a << b', 2, 1), ('a << (a + b)', 1, 1), ('-(a + b)', -2, 1),
                ('a ? a + b : b', 2, 1), ('(a + b) * (a + b)', 4, 1),
                ('(a + b) ** 2', 4, 1), ("'1", -1, 1),
                ("1'(a + b)", 0, 1), ('{a + b}', 0, 1), ('a', 1, 1),
                ("1'b1 + 1'b1", 2, 1), ('s + s', -2, 2),
                ('a + s', 4, 2), ('s >>> 1', -1, 2)]:
            yield f'logic [{n - 1}:0] ', expr, str(result & mask)
            if n == 1 and expr not in ('s + s', 's >>> 1'):
                yield '', expr, str(result & ((1 << self_width) - 1))
        if four:
            yield f'logic [{n - 1}:0] ', "x + b", f"{n}'bx"
            yield f'bit [{n - 1}:0] ', "x + b", "0"
            yield f'logic [{n - 1}:0] ', "'z", f"{n}'bz"


def comparisons(four):
    for dtype, expr, value in cases(four):
        yield dtype, expr, value, 'v'
    # A concatenation fixes its operand's width before the comparison.
    for dtype, expr, expect in [('logic [1:0] ', 'a + b', 2),
                                ('logic ', 'a + b', 0),
                                ('untyped ', 'a + b', 0),
                                ('logic [1:0] ', "2'(a + b)", 2)]:
        yield dtype, expr, str(expect), "{1'b0, v}"


def design(four, parent, style):
    lines = ['module top;', 'bit c;', "logic a = 1, b = 1, x = 1'bx;",
             "logic signed [1:0] s = -1;"]
    checks = []
    for i, (dtype, expr, value, use) in enumerate(comparisons(four)):
        expected = value if "'" in value else f"130'd{value}"
        arg = ' = ' + expr if style == 'default' else ''
        lines += [f'int hits{i};', f'{parent} p{i}({dtype}v{arg}); {use} === {expected}; end{parent}']
        if style == 'forward':
            lines.append(f'{parent} q{i}({dtype}v); p{i}(v); end{parent}')
            call = f'q{i}({expr})'
        elif style == 'default':
            call = f'p{i}()'
        else:
            call = f'p{i}(.v({expr}))'
        lines.append(f'cover property (@(posedge c) {call}) hits{i}++;')
        checks.append(f'  if (hits{i} != 1) $display("{i}");')
    return '\n'.join(lines + ['initial begin #1 c = 1; #1;', *checks,
                               '  $display("done");', 'end', 'endmodule', '']), list(comparisons(four))


def sampled_streams(kind, shape, word):
    # A typed formal applies a bit-stream cast (6.24.3, 16.8.1, 16.12.18).
    # The first two edges also write the live element in Active. The third
    # removes the element. All three guards must use their Preponed copy.
    first, second = ("'x", "'z") if word.startswith("logic") else ("'1", "'0")
    return f"""module top;
    typedef {word} word_t;
    bit clk;
    int good, bad, history;
    word_t data{shape} = '{{{first}}};
    word_t prior = {first};
    {kind} equal(word_t arg);
      arg === word_t'({first});
    end{kind}
    property delayed(word_t arg);
      $past(arg) === prior;
    endproperty
    assert property (@(posedge clk) equal(.arg(data))) good++; else bad++;
    assert property (@(posedge clk) delayed(data)) history++; else $fatal(1,"history");
    initial begin
      #1 clk=1; data[0]={second};
      #1 clk=0;
      if (good!=1 || bad || history!=1) $fatal(1,"first");
      #1 clk=1; data[0]={first};
      #1 clk=0; prior={second};
      if (good!=1 || bad!=1 || history!=2) $fatal(1,"second");
      #1 clk=1; data.delete();
      #1 if (good!=2 || bad!=1 || history!=3) $fatal(1,"last");
      $display("ok");
    end
    endmodule
    """


def check_streams(binary, vm_only):
    tiers = ('vm',) if vm_only else ('vm', 'native')
    with tempfile.TemporaryDirectory() as folder:
        path, saved = (Path(folder) / name for name in ('stream.sv', 'stream.sir'))

        def run(*args, code=0, error=''):
            result = bounded_run.run([binary, '--cache-dir=cache', *args], cwd=folder, timeout=60)
            if result.returncode != code or error not in result.stderr:
                raise SystemExit(f'{args} exit {result.returncode} {result.stderr[:480]}')
            return result.stdout

        def check(text, code=0, message=''):
            path.write_text(text)
            saved.write_text(run('--dump-sir=1', path.name))
            for tier in tiers:
                for item in (path.name, '--load-sir=' + saved.name):
                    output = run('--tier=' + tier, item, code=code, error=message)
                    if not code and output != "ok\n":
                        raise SystemExit(f'{tier} {item} {output[:140]}')

        for kind, shape, word in itertools.product(('sequence', 'property'), ('[$]', '[$:2]', '[]'),
                                                    ('int', 'bit [64:0]', 'logic signed [128:0]')):
            check(sampled_streams(kind, shape, word))

        # The declaration default is an element constant, not a handle.
        encoded = saved.read_text()
        broken, count = re.subn(r'elementInitials=\[[0-9]+\]', 'elementInitials=[4294967294]',
                                encoded, count=1)
        assert count == 1
        saved.write_text(broken)
        run('--load-sir=' + saved.name, code=2, error='invalid container default samples')

        # Only the previous sample is cast. The live queue is empty by
        # the second edge, and would be an invalid source at that edge.
        check("""module top;
          bit clk;
          int data[$] = '{6};
          int want = 6, hits;
          property old(int x); $past(x) == want; endproperty
          assert property (@(posedge clk) old(data)) hits++; else $fatal;
          initial begin
            data[0] = -14;
            #1 clk = 1;
            #1 clk = 0; want = -14; data.delete();
            #1 clk = 1;
            #1 if (hits != 2) $fatal;
            $display("ok");
          end
        endmodule""")

        for kind in ('sequence', 'property'):
            # A cast is evaluated at an edge, not while taking a snapshot.
            for n, drive in ((0, True), (2, True), (2, False)):
                check(f"""module top;
                  bit c; int q[$];
                  {kind} test(int x); x == 0; end{kind}
                  assert property (@(posedge c) test(q));
                  initial begin
                    repeat ({n}) q.push_back(0);
                    #2 c={int(drive)};
                    #1 $display("ok");
                  end
                endmodule""", 2 if drive else 0, 'bit-stream cast' if drive else '')
            for declaration in ('event obj', 'int obj[2]', 'real obj[$]'):
                path.write_text(f"""module top;
                  bit c; {declaration};
                  {kind} test(int x); x != 0; end{kind}
                  assert property (@(posedge c) test(obj));
                endmodule""")
                run(path.name, code=2, error='stream.sv:4:')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--kirimasim', required=True, type=Path)
    ap.add_argument('--vm-only', action='store_true')
    args = ap.parse_args()
    binary = str(args.kirimasim.resolve())
    check_streams(binary, args.vm_only)
    total, wrong = 0, collections.Counter()
    for four, parent, style in itertools.product((True, False), ('sequence', 'property'),
                                                   ('named', 'default', 'forward')):
        program, rows = design(four, parent, style)
        with tempfile.TemporaryDirectory() as work:
            path = Path(work) / 'args.sv'
            path.write_text(program)
            flags = [] if four else ['--state=2']
            runs = [['--tier=vm', path.name]]
            if not args.vm_only:
                runs += [['--tier=native', path.name], ['--tier-check', path.name],
                         ['--dump-sir=1', path.name], ['--load-sir=design.sir']]
            for mode in runs:
                run = bounded_run.run([binary, *flags, *mode], timeout=120, cwd=work)
                if run.returncode or 'error:' in run.stderr:
                    raise SystemExit(str((four, parent, style, mode)) + ' exit ' +
                                     str(run.returncode) + ' ' + run.stderr[:900])
                if mode[0] == '--dump-sir=1':
                    (Path(work) / 'design.sir').write_text(run.stdout)
                    path.unlink()
                else:
                    lines = run.stdout.splitlines()
                    if not lines or lines[-1] != 'done':
                        raise SystemExit(f'incomplete run {mode}: {lines[-3:]}')
                    failed = [rows[int(i)] for i in lines[:-1]]
                    wrong.update(failed)
                    total += len(rows)
                    if failed:
                        print(four, parent, style, mode[0], len(failed), 'wrong', failed[:3])
    print(total, 'cases checked including all modes,', sum(wrong.values()), 'wrong')
    if wrong:
        print('frequent failures', wrong.most_common(6))
        raise SystemExit(1)


if __name__ == '__main__':
    main()
