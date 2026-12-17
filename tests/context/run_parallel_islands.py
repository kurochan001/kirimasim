#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Exercise real generated entries and require worker activity in the Context."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile


def design(assignment, size=17):
    # Only x0 follows bit 2. A change limited to that bit must not wake
    # the final reduction, which reads just the low two bits of x0.
    lines = ['module top;', '  logic [31:0] data, result;']
    for i in range(size):
        kind = 'bit' if i % 3 == 1 else 'logic'
        value = "((data & ~32'd4) | ((data & 32'd8) >> 1))" if i else 'data'
        lines += [f'  {kind} [31:0] x{i};', f"  {assignment} x{i} = {value} ^ 32'd{i};"]
    terms = ["{30'b0, x0[1:0]}"] + [f'x{i}' for i in range(1, size)]
    lines += ['  ' + assignment + ' result = ' + ' ^ '.join(terms) + ';', '''
  initial begin
    data = 0;
    #1 data = 4;
    #1 data = 0;
    repeat (21) begin
      #1 $display("%h", result);
      data = data + 1;
    end
    #1 data = 'x;
    #1 $display("%h", result);
    data = 'z;
    #1 $display("%h", result);
    data = 0;
    #1 $display("%h", result);
  end
endmodule''']
    return '\n'.join(lines) + '\n'


def run(exe, source, *args):
    p = subprocess.run([exe, source, *args], capture_output=True, timeout=90)
    assert p.returncode == 0, (args, p.returncode, p.stderr[-600:])
    *lines, counts = p.stdout.splitlines()
    return lines, json.loads(counts)


def main():
    exe, compiler, root = sys.argv[1:]
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        cases = [('always_comb', 'fusion-serial', 'fusion-workers'),
                 ('assign', 'run', 'continuous-workers'),
                 ('assign', 'run', 'wide-workers')]
        for assignment, serial, parallel in cases:
            source = work / 'case.sv'
            source.write_text(design(assignment, 273 if parallel == 'wide-workers' else 17))
            model = work / 'model.cpp'
            model.write_bytes(subprocess.check_output([exe, source, 'emit']))
            module = work / 'model.so'
            subprocess.run([compiler, '-std=c++20', '-fno-exceptions', '-fno-rtti',
                            '-ffp-contract=off', '-O2', '-shared', '-fPIC', '-I',
                            Path(root) / 'src/kernel/include', model, '-o', module], check=True)
            baseline = run(exe, source, module, serial)
            if parallel == 'wide-workers':
                # 272 equal operands cancel. XOR of 1 through 272 is 272.
                expected = [f'{272 ^ (i & 3):08x}'.encode() for i in range(21)]
                assert baseline[0] == expected + [b'xxxxxxxx', b'xxxxxxxx', b'00000110']
                assert baseline[0] == run(exe, source, 'vm')[0]
                assert run(exe, source, module, parallel) == baseline
                continue
            # XOR of 1 through 16 is 16. Sixteen equal operands cancel.
            expected = [f'{16 ^ (i & 3):08x}'.encode() for i in range(21)]
            assert baseline[0] == expected + [b'xxxxxxxx', b'xxxxxxxx', b'00000010'], baseline[0]
            assert baseline[0] == run(exe, source, 'vm')[0]
            for _ in range(3):
                assert run(exe, source, module, parallel) == baseline, parallel


if __name__ == '__main__':
    main()
