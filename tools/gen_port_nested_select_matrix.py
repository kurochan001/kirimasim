#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the tests of port expressions with several selects (IEEE 1800-2023
23.2.2.1, A.1.3, A.8.4).

  tools/gen_port_nested_select_matrix.py           # writes the files
  tools/gen_port_nested_select_matrix.py --check   # exit 1 if a file differs

A port reference is a port identifier and a constant select, which can have
several bit-selects before the last bit-select or part-select. The axes: the
object inside (a file each) x the selects x the form of the port (named, by
position, in a concatenation) x the direction. A port connects the bits that it
names alone: an output gives them, and an input drives them and leaves the others
undriven (z).
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / 'tests/suite/ports'

# name: (the packed dimensions, the unpacked ones, the bits of an element, a two-digit index of a
# bit as (text, position)); positions count from the right of {all elements}.
OBJECTS = {
    'packed': ('[1:0][3:0]', '', lambda i, j: 4 * i + j),
    'ascending': ('[0:1][0:3]', '', lambda i, j: 4 * (1 - i) + 3 - j),
    'offset': ('[5:4][7:4]', '', lambda i, j: 4 * (i - 4) + j - 4),
    'three': ('[1:0][1:0][1:0]', '', lambda i, j: 4 * i + j),
}
VALUES = [0b10110010, 0b01001101]


def bit(name, i, j):
    """A bit-select of all dimensions, written in the object's own bounds, and its position."""
    if name == 'ascending':
        return f'[{1 - i}][{3 - j}]', 4 * i + j
    if name == 'offset':
        return f'[{i + 4}][{j + 4}]', 4 * i + j
    if name == 'three':
        return f'[{i}][{j // 2}][{j % 2}]', 4 * i + j
    return f'[{i}][{j}]', 4 * i + j


def part(name, i, high, low):
    """A part-select of the last dimension (of the last two bits for three dimensions)."""
    bits = [4 * i + j for j in range(high, low - 1, -1)]
    if name == 'ascending':
        return f'[{1 - i}][{3 - high}:{3 - low}]', bits
    if name == 'offset':
        return f'[{i + 4}][{high + 4}:{low + 4}]', bits
    if name == 'three':
        return f'[{i}][{high // 2}][{high % 2}:{low % 2}]', bits
    return f'[{i}][{high}:{low}]', bits


def files():
    for name, (packed, _, _) in OBJECTS.items():
        test = f'port_nested_select_{name}'
        one, one_bits = bit(name, 1, 3)[0], [bit(name, 1, 3)[1]]
        low = 2 if name == 'three' else 1
        two, two_bits = part(name, 0, low + 1, low)
        parts = [bit(name, 0, 0), bit(name, 1, 1)]
        joined, joined_bits = ', '.join('@' + p for p, _ in parts), [b for _, b in parts]
        all_bits = one_bits + two_bits + joined_bits
        assert len(set(all_bits)) == len(all_bits)
        ports = [('one', '@' + one), ('two', '@' + two), ('three', '{' + joined + '}')]

        def listed(v, named):
            return ', '.join(f'.{v}_{p}({e.replace("@", v)})' if named else e.replace('@', v)
                             for p, e in ports)
        text = ''
        for module, named in (('named', True), ('ordered', False)):
            text += f"""module {module}({listed('o', named)}, {listed('i', named)});
  output {packed} o;
  input {packed} i;
  logic {packed} o = 8'b{VALUES[0]:08b};
  initial begin
    #1 $display("{module} in %b", i);
    #4 o = 8'b{VALUES[1]:08b};
    #1 $display("{module} in %b", i);
  end
endmodule
"""
        def wires(p):
            return f'  wire {p}1;\n  wire [1:0] {p}2, {p}3;\n  logic {p}4;\n  logic [1:0] {p}5, {p}6;\n'
        named_list = ', '.join([f'.o_{p}(n{k + 1})' for k, (p, _) in enumerate(ports)] +
                               [f'.i_{p}(n{k + 4})' for k, (p, _) in enumerate(ports)])
        ordered_list = ', '.join(f'r{k + 1}' for k in range(6))
        text += 'module top;\n' + wires('n') + wires('r') + f"""  named n({named_list});
  ordered r({ordered_list});
  initial begin
    n4 = 1; n5 = 2'b10; n6 = 2'b01;
    r4 = 0; r5 = 2'b01; r6 = 2'b10;
    #2 $display("out %b %b %b, %b %b %b", n1, n2, n3, r1, r2, r3);
    #2 n4 = 0; n5 = 2'b11; r6 = 2'b00;
    #3 $display("out %b %b %b, %b %b %b", n1, n2, n3, r1, r2, r3);
  end
endmodule
"""
        def inner(values):
            word = ['z'] * 8
            for b, v in zip(all_bits, values):
                word[7 - b] = v
            return ''.join(word)

        def outer(value):
            return ' '.join(''.join(str(value >> b & 1) for b in bits)
                            for bits in (one_bits, two_bits, joined_bits))
        yield test + '.sv', header(test, 'Port expressions with several selects') + text
        expected = [f"named in {inner('11001')}", f"ordered in {inner('00110')}",
                    f'out {outer(VALUES[0])}, {outer(VALUES[0])}',
                    f"named in {inner('01101')}", f"ordered in {inner('00100')}",
                    f'out {outer(VALUES[1])}, {outer(VALUES[1])}']
        yield test + '.expected', '\n'.join(expected) + '\n'


def header(test, description):
    return f'''/*
:name: {test}
:description: {description}
:tags: ports
:type: simulation
:lrm: 1800-2023 23.2.2.1 11.5.1 A.1.3 A.8.4
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:issue: 408
:generator: gen_port_nested_select_matrix.py@1
:top_module: top
:expected_stdout: @{test}.expected
*/
// Generated by tools/gen_port_nested_select_matrix.py; edit the generator.
`timescale 1ns/1ns
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    made = dict(files())
    wrong = [n for n, text in made.items()
             if not (OUT / n).exists() or (OUT / n).read_text() != text]
    if args.check:
        for name in wrong:
            print(f'out of date: tests/suite/ports/{name}')
        return 1 if wrong else 0
    for name in wrong:
        (OUT / name).write_text(made[name])
    print(f'port nested select matrix: {len(made) // 2} tests')
    return 0


if __name__ == '__main__':
    sys.exit(main())
