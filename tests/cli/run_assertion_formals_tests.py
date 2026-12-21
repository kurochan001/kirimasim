#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Substitution of typed and untyped integral actuals, IEEE 1800-2023 16.8.1."""

import argparse
import collections
import itertools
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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--kirimasim', required=True, type=Path)
    ap.add_argument('--vm-only', action='store_true')
    args = ap.parse_args()
    binary = str(args.kirimasim.resolve())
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
