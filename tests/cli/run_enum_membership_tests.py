#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Exact enum membership before assignment (6.19, 6.24.2, 12.5; VALUE_SEMANTICS 7.4)."""

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import bounded_run  # noqa: E402


def design(width, signed, task):
    """The oracle compares strings of individual four-state digits."""
    known = '1' * width
    middle = '01' * ((width - 3) // 2)
    tagged = 'x' + middle.ljust(width - 3, '0') + '1z'
    other = 'z' + '1' * (width - 2) + 'x'
    members = (known, tagged, other)
    digits = [known, tagged, other, 'z' + tagged[1:], tagged[:-1] + 'x',
              other[:-1] + 'z', tagged[:-2] + '0z', '0' * width]
    # Each input gets a fresh destination. Check the neighboring element
    # and the evaluation order of both arguments even on failure.
    def literal(v):
        return f"{width}'b{v}"

    lines = [
        'module top;',
        f"  typedef logic {'signed' if signed else 'unsigned'} [{width-1}:0] word_t;",
        f"  typedef bit {'signed' if signed else 'unsigned'} [{width-1}:0] plain_t;",
        f'  typedef enum word_t {{A={literal(known)}, B={literal(tagged)}, C={literal(other)}}} id_t;',
        '  id_t dest[2];',
        '  int trace, pos, result;',
        '  function automatic int index_of(); trace=trace*10+1; return pos; endfunction',
        '  function automatic word_t source(input word_t w);',
        '    trace=trace*10+2; pos=1; return w;',
        '  endfunction',
        '  initial begin',
    ]
    output, failures = [], []
    for plain, values in ((False, digits), (True, members)):
        for raw in values:
            bits = raw.replace('x', '0').replace('z', '0') if plain else raw
            valid = bits in members
            src = f'source({literal(raw)})'
            if plain:
                src = f"plain_t'({src})"
            lines.append('    trace=0; pos=0; result=-1; dest[0]=A; dest[1]=C;')
            if task and not valid:
                failures.append(len(lines) + 1)
            lines.append(f"    {'' if task else 'result='}$cast(dest[index_of()], {src});")
            lines.append('    $display("%0d %0d %b %b",result,trace,dest[0],dest[1]);')
            output.append(f"{-1 if task else int(valid)} 12 {bits if valid else known} {other}")
    lines += ['  end', 'endmodule']
    return '\n'.join(lines) + '\n', output, failures


def check(exe, root, width, signed, task):
    name = f"w{width}_{'signed' if signed else 'unsigned'}_{'task' if task else 'function'}"
    path = root / (name + '.sv')
    source, output, failures = design(width, signed, task)
    path.write_text(source)
    saved = root / (name + '.sir')
    dump = bounded_run.run([exe, '--dump-sir=1', path.name], cwd=root, timeout=30)
    if dump.returncode or not dump.stdout:
        raise ValueError(f'{name}: {dump.stderr}')
    saved.write_text(dump.stdout)
    expected = [f'{path.name}:{i}: error: $cast failed [top @ 0ns]' for i in failures]
    for flags in (['--tier=vm', path.name], ['--tier=native', path.name],
                  ['--fail-on-error', '--load-sir=' + saved.name]):
        run = bounded_run.run([exe, *flags], cwd=root, timeout=30)
        errors = [line for line in run.stderr.splitlines() if ': error:' in line]
        status = int(task and '--fail-on-error' in flags)
        if run.returncode != status or run.stdout.splitlines() != output or errors != expected:
            raise ValueError(f'{name} {flags}: exit={run.returncode}, expected {status}\n'
                             f'{run.stdout}\n{run.stderr}\nwant {output} and {expected}')
    return 3 * len(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    exe = str(parser.parse_args().kirimasim.resolve())
    with tempfile.TemporaryDirectory(prefix='kirimasim-enum-') as work:
        count = sum(check(exe, Path(work), width, signed, task)
                    for width in (4, 31, 32, 33, 65, 129)
                    for signed in (False, True) for task in (False, True))
    print(f'enum membership: {count} checks')


if __name__ == '__main__':
    try:
        main()
    except (ValueError, bounded_run.OutputLimit, subprocess.TimeoutExpired) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
