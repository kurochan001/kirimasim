#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of P6 M7 (VPI_SPEC.md, "Module paths, timing checks and their
delays"): the module path, path term, timing check and timing check term
objects of every path form and check kind, in three containers.

The expected lines come from a model of the declarations written from IEEE
1800-2023 37.39, 37.40 and Annex K here, sharing no code with kirimasim:
each path knows its connection, polarities, terms and edges, and each check
its type, terms and notifier. tests/probes/vpi/timing.c is the library; it
walks every scope at the start of simulation. tests/cli/run_vpi_timing_tests.py
runs the cases."""

import argparse
import json
from dataclasses import dataclass
from pathlib import Path

# Annex K numbers.
INPUT, OUTPUT, INOUT, NO_DIRECTION = 1, 2, 3, 5
POSITIVE, NEGATIVE, UNKNOWN = 1, 2, 3
EDGE01, EDGE10, EDGE0X, EDGEX1, EDGE1X, EDGEX0 = 0x01, 0x02, 0x04, 0x08, 0x10, 0x20
POSEDGE = EDGEX1 | EDGE01 | EDGE0X
NEGEDGE = EDGEX0 | EDGE10 | EDGE1X
ANYEDGE = POSEDGE | NEGEDGE
FULL, PARALLEL = 1, 2
NET, NET_BIT, PART_SELECT, OPERATION, CONSTANT, REG, TCHK_TERM = 36, 37, 42, 39, 7, 48, 62
PATH_TERM, BIT_VAR = 43, 620
SETUP, HOLD, PERIOD, WIDTH, SKEW, RECOVERY, NOCHANGE, SETUPHOLD = 1, 2, 3, 4, 5, 6, 7, 8
FULLSKEW, RECREM, REMOVAL, TIMESKEW = 9, 10, 11, 12


@dataclass
class Term:
    """A terminal as written: the port it names and its select (None for
    the whole port, an index for a bit, 'part' or 'expr' for an expression
    without a name), and the condition of an event."""
    port: str
    select: object = None
    direction: int = 0
    edge: int = 0
    condition: object = None

    def expr(self, inst):
        if self.select in ('part', 'expr'):
            return str(PART_SELECT if self.select == 'part' else OPERATION)
        if self.select is None:
            return f'{NET} {inst}.{self.port}'
        return f'{NET_BIT} {inst}.{self.port}[{self.select}]'


@dataclass
class ModPath:
    text: str
    connection: int
    inputs: list
    outputs: list
    polarity: int = UNKNOWN
    data: Term | None = None
    data_polarity: int = UNKNOWN
    ifnone: bool = False
    condition: Term | None = None


@dataclass
class Check:
    text: str
    kind: int
    reference: Term
    data: Term | None = None
    notifier: bool = False


def I(port, select=None, edge=0):
    return Term(port, select, INPUT, edge)


def O(port, select=None):
    return Term(port, select, OUTPUT)


def D(port, select=None, direction=0):
    """A check's data term, or a path's data source with the direction of
    the port it names (none for a net that is no port or an expression)."""
    return Term(port, select, direction)


PORTS = ('input i1, i2, i3, i4, i5, i6, i7, i8, ck, c2, dd, dz, rs, s, input [3:0] iv, inout io, '
         'output o1, o2, o3, o4, o5, o6, o7, o8, o9, o10, o11, o12, o13, o14, output [3:0] ov, ow, '
         'ow2, '
         'output [1:0] ox')
NETS = ('wire i1, i2, i3, i4, i5, i6, i7, i8, ck, c2, dd, dz, rs, s; wire [3:0] iv; wire io; '
        'wire o1, o2, o3, o4, o5, o6, o7, o8, o9, o10, o11, o12, o13, o14; wire [3:0] ov, ow, ow2; '
        'wire [1:0] ox;')
DRIVERS = ('assign o1 = i1; assign o2 = i2; assign o3 = i3; assign o4 = i4 ^ i5; '
           'assign ov = {4{i4 ^ i5}}; assign ow = iv; assign o5 = iv[1]; assign ox = iv[3:2]; '
           'assign o6 = dd; assign o7 = dd; assign o8 = i1 & i2; assign o9 = i6 & s; '
           'assign o10 = io; assign ow2 = {3\'b0, i7}; assign o11 = i8; assign o12 = i8; '
           'assign iw = dd; assign o13 = dz; assign o14 = iw;')


def paths():
    return [
        ModPath('(i1 => o1) = 1;', PARALLEL, [I('i1')], [O('o1')]),
        ModPath('(i2 +=> o2) = 1;', PARALLEL, [I('i2')], [O('o2')], POSITIVE),
        ModPath('(i3 -=> o3) = 1;', PARALLEL, [I('i3')], [O('o3')], NEGATIVE),
        ModPath('(i4, i5 *> o4, ov) = 1;', FULL, [I('i4'), I('i5')], [O('o4'), O('ov')]),
        ModPath('(iv => ow) = 1;', PARALLEL, [I('iv')], [O('ow')]),
        ModPath('(iv[1] => o5) = 1;', PARALLEL, [I('iv', 1)], [O('o5')]),
        ModPath('(iv[3:2] => ox) = 1;', PARALLEL, [I('iv', 'part')], [O('ox')]),
        ModPath('(posedge ck => (o6 +: dd)) = 1;', PARALLEL, [I('ck', edge=POSEDGE)], [O('o6')],
                   data=D('dd', direction=INPUT), data_polarity=POSITIVE),
        ModPath('(negedge ck => (o7 -: dd)) = 1;', PARALLEL, [I('ck', edge=NEGEDGE)], [O('o7')],
                   data=D('dd', direction=INPUT), data_polarity=NEGATIVE),
        ModPath('(edge ck => (o8 : i1 & i2)) = 1;', PARALLEL, [I('ck', edge=ANYEDGE)], [O('o8')],
                   data=D('', 'expr', NO_DIRECTION)),
        # A port that no terminal names: in an instance its net is the one
        # the port connects, shared with the parent's.
        ModPath('(posedge ck => (o13 +: dz)) = 1;', PARALLEL, [I('ck', edge=POSEDGE)], [O('o13')],
                   data=D('dz', direction=INPUT), data_polarity=POSITIVE),
        # A net that is no port.
        ModPath('(posedge ck => (o14 : iw)) = 1;', PARALLEL, [I('ck', edge=POSEDGE)], [O('o14')],
                   data=D('iw', direction=NO_DIRECTION)),
        ModPath('if (s) (i6 => o9) = 2;', PARALLEL, [I('i6')], [O('o9')], condition=I('s')),
        ModPath('ifnone (i6 => o9) = 3;', PARALLEL, [I('i6')], [O('o9')], ifnone=True),
        ModPath('(io => o10) = 1;', PARALLEL, [Term('io', None, INOUT)], [O('o10')]),
        ModPath('(i7 *> ow2[0]) = 1;', FULL, [I('i7')], [O('ow2', 0)]),
        ModPath('(i8 -*> o11, o12) = 1;', FULL, [I('i8')], [O('o11'), O('o12')], NEGATIVE),
    ]


def checks():
    return [
        Check('$setup(dd, posedge ck, 1, n);', SETUP, Term('ck', edge=POSEDGE), D('dd'), True),
        Check('$hold(posedge ck, dd, 1);', HOLD, Term('ck', edge=POSEDGE), D('dd')),
        # 31.7: the condition of an event.
        Check('$hold(posedge ck &&& s, dd &&& (s == 1), 1);', HOLD,
              Term('ck', edge=POSEDGE, condition=I('s')), Term('dd', condition=I('', 'expr'))),
        Check('$setuphold(posedge ck, dd, 1, 1, n);', SETUPHOLD, Term('ck', edge=POSEDGE),
              D('dd'), True),
        Check('$recovery(posedge rs, posedge ck, 1);', RECOVERY, Term('rs', edge=POSEDGE),
              Term('ck', edge=POSEDGE)),
        Check('$removal(posedge rs, posedge ck, 1);', REMOVAL, Term('rs', edge=POSEDGE),
              Term('ck', edge=POSEDGE)),
        Check('$recrem(posedge rs, posedge ck, 1, 1);', RECREM, Term('rs', edge=POSEDGE),
              Term('ck', edge=POSEDGE)),
        Check('$skew(posedge ck, negedge c2, 1);', SKEW, Term('ck', edge=POSEDGE),
              Term('c2', edge=NEGEDGE)),
        Check('$timeskew(posedge ck, negedge c2, 1);', TIMESKEW, Term('ck', edge=POSEDGE),
              Term('c2', edge=NEGEDGE)),
        Check('$fullskew(posedge ck, negedge c2, 1, 1);', FULLSKEW, Term('ck', edge=POSEDGE),
              Term('c2', edge=NEGEDGE)),
        Check('$period(posedge ck, 4);', PERIOD, Term('ck', edge=POSEDGE)),
        Check('$width(negedge ck, 3, 1);', WIDTH, Term('ck', edge=NEGEDGE)),
        Check('$nochange(posedge ck, dd, 1, 1);', NOCHANGE, Term('ck', edge=POSEDGE), D('dd')),
        Check('$setup(iv[2], edge [01, 0x] ck, 1);', SETUP, Term('ck', edge=EDGE01 | EDGE0X),
              D('iv', 2)),
    ]


def cell(name, header):
    """The cell: its ports, drivers and specify block, and the line of each
    path and check."""
    lines = [f'module {name}({PORTS});' if header is None else header, '  reg n;', '  wire iw;',
             '  ' + DRIVERS, '  specify']
    path_lines, check_lines = [], []
    for p in paths():
        lines.append('    ' + p.text)
        path_lines.append(len(lines))
    for c in checks():
        lines.append('    ' + c.text)
        check_lines.append(len(lines))
    lines += ['  endspecify', 'endmodule']
    return lines, path_lines, check_lines


def term_line(role, term, inst):
    return f'  {role} dir={term.direction} edge={term.edge} expr={term.expr(inst)}'


def event_line(role, term, inst):
    condition = term.condition.expr(inst) if term.condition else 'none'
    return f'  {role} edge={term.edge} expr={term.expr(inst)} condition={condition} back=1'


def argument_line(text, terms):
    """37.40: the events are terms, and the others the expressions given; the
    delay is the limit, or the list of the two."""
    kinds = []
    for argument in text[text.index('(') + 1:text.rindex(')')].replace('[01, 0x]', '').split(','):
        argument = argument.strip()
        if len(kinds) < terms:
            kinds.append(TCHK_TERM)
        elif argument:
            kinds.append(CONSTANT if argument.isdigit() else OPERATION if argument[0] == '-'
                         else REG if argument == 'n' else NET)
    several = text.split('(')[0] in ('$setuphold', '$recrem', '$fullskew', '$nochange')
    return (f'  delay={OPERATION if several else kinds[terms]} '
            f'arguments {" ".join(map(str, kinds))}')


def objects(inst, path_lines, check_lines, checked=True):
    """The lines of one instance; without timing checks (--timing-checks=off)
    there are no check objects."""
    out = [f'module {inst}']
    if not checked:
        check_lines = []
    for p, line in zip(paths(), path_lines):
        out.append(f'path line={line} type={p.connection} polarity={p.polarity} '
                   f'data-polarity={p.data_polarity} ifnone={int(p.ifnone)} module={inst}')
        out += [term_line('in', t, inst) for t in p.inputs]
        out += [term_line('out', t, inst) for t in p.outputs]
        if p.data:
            out.append(term_line('data', p.data, inst))
        condition = p.condition.expr(inst) if p.condition else 'none'
        out.append(f'  condition={condition} delay={CONSTANT}')
        out.append('  refuses name=1 size=1 value=1')
    for c, line in zip(checks(), check_lines):
        out.append(f'check line={line} type={c.kind} '
                   f'notifier={inst + ".n" if c.notifier else "none"} module={inst}')
        out.append(event_line('ref', c.reference, inst))
        out.append(event_line('data', c.data, inst) if c.data else '  data none')
        out.append(argument_line(c.text, 2 if c.data else 1))
        out.append('  refuses name=1 direction=1')
    return [*out, f'variable {inst}.n none none']


def empty(inst):
    return [f'module {inst}', 'paths none checks none']


def variables():
    """Terminals that are variables (30.3, 23.2.2.3): the output of a path,
    and the inputs of checks, of four and of two states. 37.17: a variable
    gives its path term and its check term, or none."""
    source = ['module top;', '  wire y, z; reg a = 0, k = 0, d = 0;', '  pcell u(a, k, d, y, z);',
              'endmodule',
              'module pcell(input wire a, input var logic k, input var bit d,',
              '             output var logic y, output var logic z);',
              '  reg n;', '  always_comb y = a;', '  always_comb z = d;', '  specify',
              '    (a => y) = 1;', '    $setup(d, posedge k, 2, n);', '    $hold(posedge k, d, 1);',
              '  endspecify', 'endmodule']

    def event(role, kind, name, edge):
        return f'  {role} edge={edge} expr={kind} top.u.{name} condition=none back=1'
    expected = ['module top', 'paths none checks none']
    expected += [f'variable top.{v} none none' for v in 'akd']
    expected += ['module top.u',
                 f'path line=11 type={PARALLEL} polarity={UNKNOWN} data-polarity={UNKNOWN} ifnone=0 '
                 'module=top.u', f'  in dir={INPUT} edge=0 expr={NET} top.u.a',
                 f'  out dir={OUTPUT} edge=0 expr={REG} top.u.y',
                 f'  condition=none delay={CONSTANT}', '  refuses name=1 size=1 value=1']
    for line, kind, notifier in ((12, SETUP, 'top.u.n'), (13, HOLD, 'none')):
        expected += [f'check line={line} type={kind} notifier={notifier} module=top.u',
                     event('ref', REG, 'k', POSEDGE), event('data', BIT_VAR, 'd', 0),
                     argument_line(source[line - 1].strip(), 2), '  refuses name=1 direction=1']
    path, check = f'type={PATH_TERM} same=1', f'type={TCHK_TERM} same=1'
    given = {'k': ('none', check), 'd': ('none', check), 'y': (path, 'none'), 'z': ('none', 'none'),
             'n': ('none', 'none')}
    expected += [f'variable top.u.{v} {given[v][0]} {given[v][1]}' for v in given]
    return '\n'.join(source) + '\n', expected


def cases():
    """(name, source, expected lines, options)."""
    source, expected = variables()
    yield 'variables', source, expected, []
    yield 'variables_negative', source, expected, ['--negative-timing-checks=on']
    # A cell that is the top level itself, with and without timing checks.
    lines, path_lines, check_lines = cell('top', None)
    yield 'top', '\n'.join(lines) + '\n', objects('top', path_lines, check_lines), []
    yield ('top_unchecked', '\n'.join(lines) + '\n',
           objects('top', path_lines, check_lines, checked=False), ['--timing-checks=off'])
    # Negative limits: with --negative-timing-checks=on the checks read
    # delayed signals, and their terms still name the ports as written.
    negative = ['module top(input ck, dd, output q);', '  reg n;', '  wire dck, ddd;',
                '  assign q = dd;', '  specify',
                '    $setuphold(posedge ck, dd, -1, 3, n, , , dck, ddd);',
                '    $setup(dd, posedge ck, 2);', '    $recrem(posedge dd, posedge ck, 2, -1, n);',
                '  endspecify', 'endmodule']
    terms = [(6, SETUPHOLD, 'ck', 'dd', 'top.n'), (7, SETUP, 'ck', 'dd', 'none'),
             (8, RECREM, 'dd', 'ck', 'top.n')]
    expected = ['module top']
    for line, kind, reference, data, notifier in terms:
        expected += [f'check line={line} type={kind} notifier={notifier} module=top',
                     event_line('ref', Term(reference, edge=POSEDGE), 'top'),
                     event_line('data', Term(data, edge=POSEDGE if kind == RECREM else 0), 'top'),
                     argument_line(negative[line - 1].strip(), 2), '  refuses name=1 direction=1']
    expected.append('variable top.n none none')
    yield 'negative', '\n'.join(negative) + '\n', expected, ['--negative-timing-checks=on']
    # A nested instance.
    lines, path_lines, check_lines = cell('pcell', None)
    offset = 3
    source = ['module top;', '  mid m();', 'endmodule',
              *lines, 'module mid;', '  ' + NETS, '  pcell u(.*);', 'endmodule']
    yield ('nested', '\n'.join(source) + '\n',
           empty('top') + empty('top.m') +
           objects('top.m.u', [n + offset for n in path_lines], [n + offset for n in check_lines]),
           [])
    # A cell in a generate loop; the loop's scopes give no paths.
    source = ['module top;', '  for (genvar k = 0; k < 2; k++) begin : g', '    ' + NETS,
              '    pcell u(.*);', '  end', 'endmodule', *lines]
    offset = 6
    expected = empty('top')
    for k in range(2):
        expected += [f'scope top.g[{k}] paths refused']
        expected += objects(f'top.g[{k}].u', [n + offset for n in path_lines],
                            [n + offset for n in check_lines])
    yield 'generate', '\n'.join(source) + '\n', expected, []


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    rows = [{'name': n, 'source': s, 'expected': e, 'options': o} for n, s, e, o in cases()]
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        for row in rows:
            (args.out / (row['name'] + '.sv')).write_text(row['source'])
            (args.out / (row['name'] + '.expected')).write_text('\n'.join(row['expected']) + '\n')
    else:
        print(json.dumps(rows, indent=1))


if __name__ == '__main__':
    main()
