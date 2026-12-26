#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrices of trireg nets alone (P6 M5, step 1).

Approved 2026-12-06: docs/notes/p6-charge-storage-proposal.md sections 2
and 4, UNSPECIFIED_BEHAVIOR.md O16. Each bit of a trireg holds a stored
value at its charge strength: driven, it takes its drivers' range; with no
driver on, it shows the stored value at its size; with L or H, the hull of
the driven end and the charge. Its third delay is its decay time, and its
first two delay its transitions as O13's net delays do.

The matrix is kind of driver (DRIVERS) x the delays declared on the net
(TIMINGS); each case holds one trireg of each size (SIZES) driven alike,
through one stimulus (STEPS) that turns the drivers on, off, to L and H, and
off for less and for more than the decay times. Then come the ports of
Table 23-1 (PORTS), cases written by hand, and the forms that stay
unsupported. The expected lines come from tools/charge_reference.py, never
from simulator output. Icarus Verilog 13.0 and 14.0 (devel) were not
compared: whether they model decay and the charge of L and H is not
confirmed.

Each trireg is sampled half a nanosecond after every whole nanosecond, so
no sample races a change; a line names the trireg, the nanosecond and the
%v text whenever that text changes.
"""

import argparse
import json
from pathlib import Path

import charge_reference as ref

TICK = 10  # ticks of 100ps in a nanosecond
STEP = 20  # nanoseconds between changes of the stimulus
END = 400  # nanoseconds sampled
SIZES = {'small': 'small', 'medium': 'medium', 'large': 'large', 'default': None}

# {en, d} at every STEP; None keeps the value. The comments name what the
# change makes of a bufif1.
STEPS = [
    '11',  # 0: driven 1
    '10',  # 20: off, holds 1
    '01',  # 40: driven 0
    '00',  # 60: off, holds 0 for one step
    '11',  # 80: driven 1 again, before the longer decays end
    '01',  # 100: off, holds 1 for three steps
    None,
    None,
    'x0',  # 160: L with the charge
    'x1',  # 180: H with the charge
    '00',  # 200: off
    '10',  # 220: driven 0 (bufif1), on
    '01',  # 240: off, holds 0
    'x1',  # 260: H against a held 0
    '1z',  # 280: data z: x from a bufif1, off for an nmos
    '01',  # 300: off
    'z1',  # 320: control z, as x
    '00',  # 340: off
    None,
    None,
]


def bit(value, index):
    return value[1 - index]


def bufif1(d, en, s0=6, s1=6):
    """Table 28-6 with the gate's strengths (5.3)."""
    if en == '0':
        return ref.Z
    if en == '1':
        return ref.signal('x' if d == 'z' else d, s0, s1)
    return ref.signal({'0': 'L', '1': 'H'}.get(d, 'x'), s0, s1)


def nmos(d, en):
    """Table 28-7: z data passes as z; strong data stays strong (28.14)."""
    if en == '0' or d == 'z':
        return ref.Z
    if en == '1':
        return ref.signal(d)
    return ref.signal({'0': 'L', '1': 'H'}.get(d, 'x'))


def conditional(d, en):
    """en ? d : 1'bz (11.4.11, Table 11-20): an unknown condition gives x."""
    if en == '1':
        return ref.signal(d)
    if en == '0':
        return ref.Z
    return ref.signal('x')


# name: (the drivers in SystemVerilog for the trireg {t}, the drivers'
# ranges from {en, d})
DRIVERS = {
    'bufif1': ('  bufif1 g_{n} ({t}, s[0], s[1]);\n',
               lambda s: [bufif1(bit(s, 0), bit(s, 1))]),
    'bufif1_weak': ('  bufif1 (weak0, weak1) g_{n} ({t}, s[0], s[1]);\n',
                    lambda s: [bufif1(bit(s, 0), bit(s, 1), 3, 3)]),
    'nmos': ('  nmos g_{n} ({t}, s[0], s[1]);\n',
             lambda s: [nmos(bit(s, 0), bit(s, 1))]),
    'assign': ("  assign {t} = s[1] ? s[0] : 1'bz;\n",
               lambda s: [conditional(bit(s, 0), bit(s, 1))]),
    # A pull keeps the trireg driven: it never shows its charge.
    'pullup': ('  bufif1 g_{n} ({t}, s[0], s[1]);\n  pullup p_{n} ({t});\n',
               lambda s: [bufif1(bit(s, 0), bit(s, 1)), ref.signal('1', 0, 5)]),
    # Two drivers that are both off only when en and d are both 0.
    'pair': ('  bufif1 g_{n} ({t}, s[0], s[1]);\n'
             '  bufif1 (pull0, pull1) h_{n} ({t}, s[1], s[0]);\n',
             lambda s: [bufif1(bit(s, 0), bit(s, 1)), bufif1(bit(s, 1), bit(s, 0), 5, 5)]),
}

# name: (the delay text, (rise, fall) or None, the decay time or None), in
# nanoseconds. Decays of 7 and 30 fall due away from the stimulus's times.
TIMINGS = {
    'none': ('', None, None),
    'one': ('#4 ', (4, 4), None),
    'two': ('#(3, 5) ', (3, 5), None),
    'decay0': ('#(0, 0, 0) ', (0, 0), 0),
    'decay7': ('#(0, 0, 7) ', (0, 0), 7),
    'decay30': ('#(0, 0, 30) ', (0, 0), 30),
    'delays_decay': ('#(3, 5, 30) ', (3, 5), 30),
}


def ticks(ns):
    return None if ns is None else round(ns * TICK)


def sample_lines(name, trireg, end=END, start=0):
    """The lines the sampler prints for one trireg."""
    trireg.advance(end * TICK)
    lines, last = [], None
    changes = sorted(trireg.changes, key=lambda c: c[0])
    value, at = trireg.first, 0
    for i in range(start, end):
        when = i * TICK + TICK // 2
        while at < len(changes) and changes[at][0] <= when:
            value = changes[at][1]
            at += 1
        text = ref.show(value)
        if text != last:
            lines.append(f'{name} {i} {text}')
            last = text
    return lines


def sampler(names, end=END, start=0):
    """An initial procedure per trireg that prints its %v when it changes,
    from nanosecond `start`."""
    body = ''
    for name in names:
        body += (f'  initial begin : w_{name}\n'
                 '    string last, now;\n'
                 + (f'    #{start};\n' if start else '') +
                 f'    for (int i = {start}; i < {end}; i++) begin\n'
                 f'      #0.5 now = $sformatf("%v", t_{name});\n'
                 f'      if (now != last) $display("{name} %0d %s", i, now);\n'
                 '      last = now;\n'
                 '      #0.5;\n'
                 '    end\n'
                 '  end\n')
    return body


def stimulus(steps):
    body = f"  reg [1:0] s = 2'b{steps[0]};\n  initial begin\n"
    for value in steps[1:]:
        body += f'    #{STEP};\n' if value is None else f"    #{STEP} s = 2'b{value};\n"
    return body + '  end\n'


def run_steps(trireg, ranges, steps):
    """Drive the reference through the stimulus."""
    for index, value in enumerate(steps):
        if value is None:
            continue
        trireg.drive(index * STEP * TICK, ref.resolve(ranges(value)))


def matrix_design(driver, timing):
    text, ranges = DRIVERS[driver]
    delay, delays, decay = TIMINGS[timing]
    # Before a net delay first publishes, the net shows its drivers' x as
    # O13 and VALUE_SEMANTICS.md 5.3 make it, for every kind of net; the
    # case 'start' checks that a trireg's is a wire's.
    start = 0 if delays is None else 10
    source = '`timescale 1ns/100ps\nmodule top;\n' + stimulus(STEPS)
    expected = []
    for name, size in SIZES.items():
        charge = f'({size}) ' if size else ''
        source += f'  trireg {charge}{delay}t_{name};\n'
        source += text.format(t=f't_{name}', n=name)
        trireg = ref.Trireg(ref.SIZES[size or 'medium'], ticks(decay),
                            None if delays is None else tuple(map(ticks, delays)))
        run_steps(trireg, ranges, STEPS)
        expected += sample_lines(name, trireg, start=start)
    source += sampler(SIZES, start=start) + 'endmodule\n'
    return source, expected


# Ports of Table 23-1: (internal declaration, external declaration, the
# kind and size that dominate). A bufif1 inside drives the port.
PORTS = {
    'inner_trireg': ('trireg (large)', 'wire', 4),
    'outer_trireg': ('wire', 'trireg (small)', 1),
    'both_trireg': ('trireg (large)', 'trireg (small)', 1),
    'outer_tri0': ('trireg (large)', 'tri0', 'tri0'),
    'inner_tri1': ('tri1', 'trireg (small)', 'tri1'),
    'inner_supply0': ('supply0', 'trireg', 'supply0'),
}


def port_design(inner, outer, dominant):
    # A charge strength cannot be written in an ANSI port (23.2.2.3).
    source = ('`timescale 1ns/100ps\n'
              'module part(q, s);\n  output q;\n  input [1:0] s;\n'
              f'  {inner} q;\n  bufif1 g (q, s[0], s[1]);\nendmodule\n'
              'module top;\n' + stimulus(STEPS) +
              f'  {outer} t_port;\n  part u (t_port, s);\n' + sampler(['port']) + 'endmodule\n')
    if isinstance(dominant, int):
        trireg = ref.Trireg(dominant)
        run_steps(trireg, lambda s: [bufif1(bit(s, 0), bit(s, 1))], STEPS)
    else:
        trireg = ref.Wire({'tri0': [ref.signal('0', 5, 0)], 'tri1': [ref.signal('1', 0, 5)],
                           'supply0': [ref.signal('0', 7, 0)]}[dominant])
        run_steps(trireg, lambda s: [bufif1(bit(s, 0), bit(s, 1))], STEPS)
    return source, sample_lines('port', trireg)


def hand():
    """(name, source, expected lines, flags) written for one rule each."""
    # 6.7.1: x at each size until something drives it; a net declaration
    # assignment is a driver with its strengths (6.7.1, 10.3.4).
    undriven = ('`timescale 1ns/100ps\nmodule top;\n'
                '  trireg (small) t_a;\n  trireg t_b;\n  trireg (large) t_c;\n'
                "  trireg t_d = 1'b1;\n  trireg (pull0, pull1) t_e = 1'b0;\n"
                + sampler('abcde', 10) + 'endmodule\n')
    yield ('undriven', undriven, ['a 0 SmX', 'b 0 MeX', 'c 0 LaX', 'd 0 St1', 'e 0 Pu0'], [])

    # O16: a force drives the trireg node and is stored; after a release
    # with no driver on, the forced value is held and decays.
    events = [(0, 'drive', '11'), (20, 'drive', '10'), (30, 'force', '0'), (50, 'release', None),
              (100, 'drive', '11'), (120, 'force', 'z'), (130, 'drive', '10'),
              (140, 'release', None), (160, 'force', '1'), (170, 'release', None)]
    for name, delay, delays, decay in (('force', '', None, None),
                                       ('force_decay', '#(0, 0, 15) ', (0, 0), 15),
                                       ('force_delayed', '#(3, 5) ', (3, 5), None)):
        body = ("`timescale 1ns/100ps\nmodule top;\n  reg [1:0] s = 2'b11;\n"
                f'  trireg {delay}t_f;\n  bufif1 g (t_f, s[0], s[1]);\n  initial begin\n')
        now = 0
        trireg = ref.Trireg(2, ticks(decay), None if delays is None else tuple(map(ticks, delays)))
        for when, kind, value in events:
            if when:
                body += f'    #{when - now} '
                if kind == 'drive':
                    body += f"s = 2'b{value};\n"
                elif kind == 'force':
                    body += f"force t_f = 1'b{value};\n"
                else:
                    body += 'release t_f;\n'
            now = when
            if kind == 'drive':
                trireg.drive(when * TICK, ref.resolve([bufif1(value[1], value[0])]))
            elif kind == 'force':
                trireg.force(when * TICK, ref.signal(value))
            else:
                trireg.release(when * TICK)
        start = 0 if delays is None else 10
        body += '  end\n' + sampler(['f'], 250, start) + 'endmodule\n'
        yield (name, body, sample_lines('f', trireg, 250, start), [])

    # O16, 28.16.2.1 (#328): a net with no driver follows the same rules as
    # one whose drivers are off, whatever its declared delays.
    for name, delay, delays, decay in (('undriven_force', '', None, None),
                                       ('undriven_force_decay', '#(0, 0, 15) ', (0, 0), 15),
                                       ('undriven_force_delayed', '#(3, 5) ', (3, 5), None),
                                       ('undriven_force_both', '#(3, 5, 15) ', (3, 5), 15)):
        trireg = ref.Trireg(2, ticks(decay), None if delays is None else tuple(map(ticks, delays)),
                            (-2, 2))
        trireg.drive(0, ref.Z)
        body = (f"`timescale 1ns/100ps\nmodule top;\n  trireg {delay}t_f;\n  initial begin\n")
        now = 0
        for when, value in ((30, '1'), (50, None), (90, '0'), (110, 'z'), (130, None), (160, '0'),
                            (170, None)):
            body += f'    #{when - now} '
            now = when
            if value is None:
                body += 'release t_f;\n'
                trireg.release(when * TICK)
            else:
                body += f"force t_f = 1'b{value};\n"
                trireg.force(when * TICK, ref.signal(value))
        body += '  end\n' + sampler(['f'], 250, 10) + 'endmodule\n'
        yield (name, body, sample_lines('f', trireg, 250, 10), [])

    # O16: a forced trireg shows its force and adds no charge, while the
    # charge of the others still passes it; a force to z stores z. Written
    # from the rule for a network of two, which the one-node reference does
    # not model: driven 1 through a tran, then both hold 1 at the larger
    # size; forced to z, the small one keeps only its own charge; released,
    # the small one's charge reaches the other.
    shared = ("`timescale 1ns/100ps\nmodule top;\n  reg [1:0] s = 2'b11;\n"
              '  trireg t_a;\n  trireg (small) t_b;\n  bufif1 g (t_a, s[0], s[1]);\n'
              '  tran w (t_a, t_b);\n'
              "  initial begin\n    #20 s = 2'b01;\n    #20 force t_a = 1'bz;\n"
              '    #20 release t_a;\n  end\n' + sampler('ab', 80) + 'endmodule\n')
    yield ('force_shared', shared, ['a 0 St1', 'a 20 Me1', 'a 40 HiZ', 'a 60 Sm1',
                                    'b 0 St1', 'b 20 Me1', 'b 40 Sm1'], [])

    # A device's output starts a trireg's net delay at x, as a wire's.
    start = ('`timescale 1ns/100ps\nmodule top;\n  reg [1:0] s = 2\'b11;\n'
             '  wire #(3, 5) t_w;\n  nmos g_w (t_w, s[0], s[1]);\n'
             '  trireg #(3, 5) t_t;\n  nmos g_t (t_t, s[0], s[1]);\n'
             + sampler('wt', 10) + 'endmodule\n')
    yield ('start', start, ['w 0 StX', 'w 3 St1', 't 0 StX', 't 3 St1'], [])

    # The decay time is scaled and rounded as other delays are, and
    # --mintypmax chooses it.
    for flag, decay in ((None, 2.6), ('min', 1), ('max', 30)):
        body = ("`timescale 1ns/100ps\nmodule top;\n  reg [1:0] s = 2'b11;\n"
                '  trireg #(0, 0, 1:2.55:30) t_m;\n  bufif1 g (t_m, s[0], s[1]);\n'
                "  initial #20 s = 2'b01;\n" + sampler(['m'], 60) + 'endmodule\n')
        trireg = ref.Trireg(2, ticks(decay), (0, 0))
        trireg.drive(0, ref.signal('1'))
        trireg.drive(20 * TICK, ref.Z)
        yield ('decay_' + (flag or 'typ'), body, sample_lines('m', trireg, 60),
               [] if flag is None else ['--mintypmax=' + flag])


DIRECTIVE = ('is not applied; a trireg takes its charge strength and decay time from its '
             'declaration (IEEE 1800-2023 Annex E) [kirima-directive-ignored]')


def warned():
    """(name, source, expected lines, warnings): O16 does not apply the
    directives of Annex E, and says so where it finds them."""
    source = ('`timescale 1ns/100ps\n`default_decay_time 5\n`default_trireg_strength 30\n'
              "module top;\n  reg [1:0] s = 2'b11;\n  trireg t_d;\n  bufif1 g (t_d, s[0], s[1]);\n"
              "  initial #20 s = 2'b01;\n" + sampler(['d'], 60) + 'endmodule\n')
    trireg = ref.Trireg(2)
    trireg.drive(0, ref.signal('1'))
    trireg.drive(20 * TICK, ref.Z)
    yield ('directives', source, sample_lines('d', trireg, 60),
           ['`default_decay_time ' + DIRECTIVE, '`default_trireg_strength ' + DIRECTIVE])
    modes = ('distributed', 'path', 'unit', 'zero')
    source = '`timescale 1ns/100ps\n' + ''.join(
        f'`delay_mode_{mode}\nmodule {mode}_m(output y, input a);\n  and #5 (y, a, a);\nendmodule\n'
        for mode in modes)
    source += ('module top;\n  reg a = 0;\n  wire [3:0] y;\n'
               + ''.join(f'  {mode}_m u{i}(y[{i}], a);\n' for i, mode in enumerate(modes))
               + '  initial begin\n    #10 a = 1;\n    #4 $display("%b", y);\n'
                 '    #2 $display("%b", y);\n  end\nendmodule\n`delay_mode_zero\n')
    yield ('delay_modes', source, ['0000', '1111'],
           [f'`delay_mode_{mode} is not applied; a module has the delays that it declares '
            '(IEEE 1800-2023 Annex E) [kirima-directive-ignored]' for mode in (*modes, 'zero')])


def unsupported():
    """(name, source, message): what waits for later steps of M5. None is
    left: a trireg joined through part of a port runs since step 4, as it
    keeps its own node (gen_net_join_matrix.py, join_inout_trireg), and a
    trireg with a delay joined by a switch since step 5
    (gen_net_delay_matrix.py)."""
    return iter(())


def cases():
    for driver in DRIVERS:
        for timing in TIMINGS:
            source, expected = matrix_design(driver, timing)
            yield {'name': f'charge_{driver}_{timing}', 'source': source,
                   'expected_lines': expected}
    for name, (inner, outer, dominant) in PORTS.items():
        source, expected = port_design(inner, outer, dominant)
        yield {'name': 'charge_port_' + name, 'source': source, 'expected_lines': expected}
    for name, source, expected, flags in hand():
        yield {'name': 'charge_' + name, 'source': source, 'expected_lines': expected,
               'flags': flags}
    for name, source, expected, warnings in warned():
        yield {'name': 'charge_' + name, 'source': source, 'expected_lines': expected,
               'warnings': warnings}
    for name, source, message in unsupported():
        yield {'name': 'charge_unsupported_' + name, 'source': source, 'expected_stdout': '',
               'expected_exit': 2, 'diagnostic': message}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = []
    for case in cases():
        (args.output / (case['name'] + '.sv')).write_text(case['source'])
        manifest.append({k: v for k, v in case.items() if k != 'source'})
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=1) + '\n')


if __name__ == '__main__':
    main()
