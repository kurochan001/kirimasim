#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""One-bit updates in constant functions, IEEE 1800-2023 11.4.2 and 13.4.3."""

import argparse
import itertools
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import bounded_run  # noqa: E402


def source():
    lines = ['module top;']
    checks = []
    for n, (domain, select, prefix, op, bit) in enumerate(itertools.product(
            ('bit', 'logic'), ('[3]', '[3:3]', '[3+:1]', '[3-:1]', '.mid'),
            (False, True), ('++', '--'), (0, 1))):
        dtype = f'{domain} [7:0]'
        if select == '.mid':
            dtype = f't{n}'
            lines.append(f'typedef struct packed {{ {domain} [3:0] hi; {domain} mid; '
                         f'{domain} [2:0] lo; }} {dtype};')
        base = 0xa5 | (bit << 3)
        # A one-bit increment and decrement both toggle the selected bit.
        # The expression gives the new bit for prefix, the old bit for postfix.
        after = base ^ 8
        result = ((bit ^ int(prefix)) << 8) | after
        expr = op + 'x' + select if prefix else 'x' + select + op
        lines += [f'function automatic logic [8:0] f{n}(input {dtype} x);',
                  f'  {domain} r;', f'  r = {expr};', '  return {r, x};', 'endfunction',
                  f"localparam logic [8:0] a{n} = f{n}(8'h{base:x});"]
        checks.append(f"""  if (a{n} !== 9'h{result:x}) $fatal(1, "case {n}");""")
    for n, (domain, sign, prefix, op, bit) in enumerate(itertools.product(
            ('bit', 'logic'), ('', 'signed '), (False, True), ('++', '--'), (0, 1))):
        expr = op + 'x' if prefix else 'x' + op
        lines += [f'function automatic int scalar{n}(input {domain} {sign}x);',
                  f'  {expr};', "  return int'(x);", 'endfunction',
                  f"localparam int s{n} = scalar{n}(1'b{bit});"]
        checks.append(f'''  if (s{n} !== {(1 - bit) * (-1 if sign else 1)}) $fatal(1, "scalar {n}");''')
    return '\n'.join(lines + ['initial begin', *checks, '  $display("passed");',
                               'end', 'endmodule', '']), len(checks)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--kirimasim', required=True, type=Path)
    binary = str(ap.parse_args().kirimasim.resolve())
    program, count = source()
    with tempfile.TemporaryDirectory() as work:
        path = Path(work) / 'constant_updates.sv'
        path.write_text(program)
        for args in (['--tier=vm', path.name], ['--tier=native', path.name],
                     ['--dump-sir=1', path.name], ['--load-sir=design.sir']):
            run = bounded_run.run([binary, *args], timeout=60, cwd=work)
            if run.returncode or 'warning:' in run.stderr or 'error:' in run.stderr:
                raise SystemExit(str(args) + ' exit ' + str(run.returncode) + ' ' + run.stderr[:400])
            if args[0] == '--dump-sir=1':
                (Path(work) / 'design.sir').write_text(run.stdout)
                path.unlink()
            elif run.stdout != 'passed\n':
                raise SystemExit(run.stdout[:200])
    print(count, 'one-bit update cases match in VM, native and saved SIR')


if __name__ == '__main__':
    main()
