#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Ordering keys that call functions (VALUE_SEMANTICS.md 7.9, approved
2026-12-02): each key is evaluated once per element before values move."""

import argparse
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    args = parser.parse_args()
    executable = args.kirimasim.resolve()
    count = 0
    with tempfile.TemporaryDirectory(prefix='kirimasim-order-key-') as directory:
        source = Path(directory) / 'key.sv'
        for shape in ('[2:0]', '[]', '[$]'):
            # The elements in increasing cardinality order (7.4.1).
            order = (2, 1, 0) if shape == '[2:0]' else (0, 1, 2)
            show = ('$display("%0d %0d %0d %0d", calls, '
                    + ', '.join(f'a[{i}]' for i in order) + ');')
            for context in ('initial', 'automatic', 'ref'):
                for method in ('sort', 'rsort'):
                    for effectful in (False, True):
                        action = f'a.{method}() with (key(item));'
                        declaration = f'int a{shape};'
                        fill = "a = '{1, 3, 2};"
                        if context == 'initial':
                            run = (declaration + '\ninitial begin\n' + fill + '\n' + action
                                   + '\n' + show + '\nend')
                        elif context == 'automatic':
                            run = ('task automatic run();\n' + declaration + '\n' + fill + '\n'
                                   + action + '\n' + show + '\nendtask\ninitial run();')
                        else:
                            run = (declaration + f'\ntask automatic run(ref int a{shape});\n'
                                   + action + '\nendtask\ninitial begin\n' + fill
                                   + '\nrun(a);\n' + show + '\nend')
                        program = ('module top;\nint calls;\nfunction int key(input int value);\n'
                                   + ('calls++;\n' if effectful else '')
                                   + 'return value;\nendfunction\n' + run + '\nendmodule\n')
                        source.write_text(program)
                        parsed = subprocess.run([str(executable), 'parse', str(source)],
                                                capture_output=True, text=True, timeout=15)
                        assert parsed.returncode == 0, parsed.stderr
                        ran = subprocess.run([str(executable), str(source)],
                                             capture_output=True, text=True, timeout=15)
                        values = '1 2 3' if method == 'sort' else '3 2 1'
                        expected = f'{3 if effectful else 0} {values}'
                        assert ran.returncode == 0, ran.stderr
                        assert ran.stdout.splitlines() == [expected], (program, ran.stdout,
                                                                       ran.stderr)
                        count += 1
    print(f'array ordering keys: {count} designs sort as their keys say')


if __name__ == '__main__':
    main()
