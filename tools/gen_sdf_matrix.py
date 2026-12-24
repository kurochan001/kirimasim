#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrices of SDF back-annotation (P6 M6, steps 1 to 5).

Approved 2026-12-06: docs/notes/p6-sdf-proposal.md sections 2 to 11,
SYSTEM_TASKS.md 16, UNSPECIFIED_BEHAVIOR.md O17. Step 1 of section 14:
the reader, the arguments of $sdf_annotate, scopes and cells, IOPATH, COND,
CONDELSE, PATHPULSE and PATHPULSEPERCENT, ABSOLUTE and INCREMENT, selection
and scaling, warnings and the log file. Step 2: TIMINGCHECK, also for checks
whose delayed signals O14 solved, which the kernel solves again. Step 3:
DEVICE on paths and gates, and gate cells. Step 4: PORT, NETDELAY and
INTERCONNECT on load points (section 8). Step 5: INTERCONNECT on nets with
several sources, a row of each load bit for each source (section 8).

The axes:
- VALUES: the delay values of one IOPATH, by count (1, 2, 3, 4, 6, 7, 12),
  empty values, pulse limits (one, two or three values), ABSOLUTE and
  INCREMENT, negative results, against a path with 1, 2 or 6 delays;
- MEMBERS: triples x mtm_spec x --mintypmax x scale_factors x scale_type,
  and TIMESCALE against the module's precision;
- MATCHES: the path forms of M1 (parallel, full, vector bits and parts,
  edge-sensitive, conditional beside ifnone) x IOPATH's ports, bits, edges,
  COND and CONDELSE, and PATHPULSE and PATHPULSEPERCENT with and without
  ports;
- SCOPES: the scope argument and the INSTANCE forms (a path, a generate
  block's element, a deeper instance, `*`, the scope itself), and a call
  from a module below the top;
- the run-time errors and the warnings of sections 2, 3, 6 and 10;
- SIMULATED: delays and limits that the run then uses, compared with
  tools/module_path_reference.py with the annotation as a write;
- CHECKS: each SDF check against the tasks of Table 32-2, ports by role,
  edges, COND, SCOND and CCOND, bits, values and the warnings of section 7,
  and runs whose violations the annotated limits decide, compared with
  tools/timing_check_reference.py with the annotation as a write;
- DEVICE: gates of each kind, by gate cell, by port and through instances,
  Table 28-9, and runs of annotated gates and of gates no file annotates;
- LOADS: values and limits of load points, INCREMENT, NETDELAY by port, net
  and bits, INTERCONNECT by its source, nested load points, vector ports,
  connections, net kinds, forces, the load's precision and ports that are no
  load points; on nets with several sources, PORT and INTERCONNECT in either
  order, INCREMENT and NETDELAY, a pull, one source beside other drivers, a
  source with no driver, nested loads and nested sources, and the errors of
  nets whose drivers are not apart; as waveforms under $monitor compared
  with tools/module_path_reference.py, one run for each source's row,
  resolved on the load as a wire.

The expected log lines and warnings come from tools/sdf_reference.py, never
from simulator output. tests/cli/run_sdf_tests.py runs the cases on both
tiers.
"""

import argparse
import json
from fractions import Fraction
from pathlib import Path

import module_path_reference as paths_reference
import sdf_reference as reference
import timing_check_reference as timing_reference

GLOBAL = -12  # the top's `timescale 1ns/1ps


def num(text):
    return None if text is None else Fraction(text)


def value(spec):
    """A value as data: None for (), a string for a single number, a tuple
    of three strings or Nones for a triple."""
    if spec is None:
        return None
    if isinstance(spec, tuple):
        return tuple(num(s) for s in spec)
    return (num(spec),) * 3


def value_text(spec):
    if spec is None:
        return '()'
    if isinstance(spec, tuple):
        return '(' + ':'.join('' if s is None else s for s in spec) + ')'
    return f'({spec})'


def delval(*specs):
    """One delval: a delay, or a delay with one or two limits."""
    d = {'delay': value(specs[0]), 'count': len(specs), 'text': None}
    d['reject'] = value(specs[1]) if len(specs) > 1 else None
    d['error'] = value(specs[2]) if len(specs) > 2 else d['reject']
    if len(specs) == 1:
        d['text'] = value_text(specs[0])
    else:
        d['text'] = '(' + ' '.join(value_text(s) for s in specs) + ')'
    return d


def port_text(name, bits):
    if bits is None:
        return name
    return f'{name}[{bits[0]}]' if len(bits) == 1 else f'{name}[{bits[0]}:{bits[1]}]'


def iopath(src, dst, *values, edge=None, cond=None, cond_text=None, src_bits=None,
           dst_bits=None, increment=False, retain=None):
    """An IOPATH item as data and as text."""
    source = port_text(src, src_bits)
    text_from = f'({edge} {source})' if edge else source
    body = f'(IOPATH {text_from} {port_text(dst, dst_bits)}'
    if retain:
        body += f' (RETAIN {retain})'
    body += ' ' + ' '.join(v['text'] for v in values) + ')'
    name = f'IOPATH {text_from} {port_text(dst, dst_bits)}'
    if cond == 'else':
        body, name = f'(CONDELSE {body})', 'CONDELSE ' + name
    elif cond is not None:
        body, name = f'(COND {cond_text} {body})', 'COND ' + name
    return {'kind': 'IOPATH', 'from': src, 'to': dst, 'from_bits': src_bits, 'to_bits': dst_bits,
            'edge': edge, 'cond': cond, 'values': list(values), 'increment': increment,
            'body': body, 'text': name, 'retain': retain is not None}


def pathpulse(kind, *values, ports=None):
    body = f'({kind} '
    name = kind
    item = {'kind': kind, 'pulse': [value(v) for v in values]}
    if ports:
        body += f'{ports[0]} {ports[1]} '
        name += f' {ports[0]} {ports[1]}'
        item.update({'from': ports[0], 'to': ports[1]})
    else:
        item['all'] = True
    body += ' '.join(value_text(v) for v in values) + ')'
    item.update({'body': body, 'text': name})
    return item


# The cells. Delays are written in ns with 1 ps precision unless stated.
SCALAR = {
    'module': 'cs',
    'text': ('module cs(input a, input b, input en, output y, output z);\n'
             '  assign y = a & b;\n  assign z = a | b;\n  specify\n'
             '    (a => y) = (1, 2);\n'
             '    (a, b *> z) = (3, 4, 5, 6, 7, 8);\n'
             '    if (en) (b => y) = 6;\n'
             "    if (en == 1'b0 && a) (b => y) = 7;\n"
             '    ifnone (b => y) = 8;\n'
             '  endspecify\nendmodule\n'),
    'declarations': [
        {'inputs': [('a', 0, 0, False)], 'outputs': [('y', 0, 0, False)], 'connection': 'parallel',
         'edge': 'any', 'enable': 'always', 'condition': None, 'delays': (1, 2)},
        {'inputs': [('a', 0, 0, False), ('b', 0, 0, False)], 'outputs': [('z', 0, 0, False)],
         'connection': 'full', 'edge': 'any', 'enable': 'always', 'condition': None,
         'delays': (3, 4, 5, 6, 7, 8)},
        {'inputs': [('b', 0, 0, False)], 'outputs': [('y', 0, 0, False)], 'connection': 'parallel',
         'edge': 'any', 'enable': 'condition', 'condition': ('signal', 'en', None),
         'delays': (6,)},
        {'inputs': [('b', 0, 0, False)], 'outputs': [('y', 0, 0, False)], 'connection': 'parallel',
         'edge': 'any', 'enable': 'condition',
         'condition': ('&&', ('==', ('signal', 'en', None), ('constant', 0)),
                       ('signal', 'a', None)),
         'delays': (7,)},
        {'inputs': [('b', 0, 0, False)], 'outputs': [('y', 0, 0, False)], 'connection': 'parallel',
         'edge': 'any', 'enable': 'ifnone', 'condition': None, 'delays': (8,)},
    ],
    'ports': '(.a(a), .b(b), .en(en), .y(), .z())',
}
VECTOR = {
    'module': 'cv',
    'text': ('module cv(input [3:0] a, input [1:0] s, input clk, input [0:3] d,\n'
             '          output [3:0] y, output [1:0] q, output [0:3] w, output [1:0] r);\n'
             '  assign y = a;\n  assign q = s;\n  assign w = d;\n  assign r = s;\n  specify\n'
             '    (a => y) = 1;\n'
             '    (s *> q) = 2;\n'
             '    (a[1] => q[0]) = 3;\n'
             '    (posedge clk => (q[1] +: s[0])) = (4, 5);\n'
             '    (negedge clk *> (r : s)) = 6;\n'
             '    (d[0:1] => w[2:3]) = 7;\n'
             '  endspecify\nendmodule\n'),
    'declarations': [
        {'inputs': [('a', 3, 0, False)], 'outputs': [('y', 3, 0, False)],
         'connection': 'parallel', 'edge': 'any', 'enable': 'always', 'condition': None,
         'delays': (1,)},
        {'inputs': [('s', 1, 0, False)], 'outputs': [('q', 1, 0, False)], 'connection': 'full',
         'edge': 'any', 'enable': 'always', 'condition': None, 'delays': (2,)},
        {'inputs': [('a', 1, 1, True)], 'outputs': [('q', 0, 0, True)], 'connection': 'parallel',
         'edge': 'any', 'enable': 'always', 'condition': None, 'delays': (3,)},
        {'inputs': [('clk', 0, 0, False)], 'outputs': [('q', 1, 1, True)],
         'connection': 'parallel', 'edge': 'posedge', 'enable': 'always', 'condition': None,
         'delays': (4, 5)},
        {'inputs': [('clk', 0, 0, False)], 'outputs': [('r', 1, 0, False)], 'connection': 'full',
         'edge': 'negedge', 'enable': 'always', 'condition': None, 'delays': (6,)},
        {'inputs': [('d', 0, 1, True)], 'outputs': [('w', 2, 3, True)],
         'connection': 'parallel', 'edge': 'any', 'enable': 'always', 'condition': None,
         'delays': (7,)},
    ],
    'ports': "(.a(4'b0), .s(2'b0), .clk(1'b0), .d(4'b0), .y(), .q(), .w(), .r())",
}


def declarations(cell, unit=1000, percent=(100, 100)):
    """The declarations with their delays in ticks and their limits."""
    made = []
    for d in cell['declarations']:
        d = dict(d)
        table = paths_reference.table([x * unit for x in d['delays']])
        d['delays'] = table
        d['limits'] = {t: (('percent', percent[0]), ('percent', percent[1]))
                       for t in reference.ORDER}
        made.append(d)
    return made


class Sdf:
    """An SDF file, written line by line so that each item's place is known."""

    def __init__(self, name, timescale=None, divider=None, version='3.0'):
        self.name = name
        self.lines = ['(DELAYFILE', f' (SDFVERSION "{version}")']
        if divider:
            self.lines.append(f' (DIVIDER {divider})')
        if timescale:
            self.lines.append(f' (TIMESCALE {timescale})')
        self.cells = []

    def cell(self, celltype, instance, blocks):
        """blocks: a list of ('ABSOLUTE' | 'INCREMENT' | 'PULSE' | 'LABEL',
        [items]). Gives the places of the instance and of each item."""
        self.lines += [' (CELL', f'  (CELLTYPE "{celltype}")']
        text = '  (INSTANCE' + ('' if instance == '' else ' ' + instance) + ')'
        self.lines.append(text)
        instance_at = (len(self.lines), 13 if instance != '' else 12)
        placed = []
        for kind, items in blocks:
            if kind == 'TIMINGCHECK':
                self.lines.append('  (TIMINGCHECK')
                for item in items:
                    self.lines.append('   ' + item['body'])
                    placed.append(((len(self.lines), 4), item))
                self.lines.append('  )')
                continue
            if kind == 'LABEL':
                self.lines += ['  (LABEL', '   (ABSOLUTE']
                for name, v in items:
                    self.lines.append(f'    ({name} {value_text(v)})')
                    placed.append(((len(self.lines), 5), {'kind': 'LABEL', 'name': name}))
                self.lines += ['   )', '  )']
                continue
            self.lines.append('  (DELAY')
            if kind == 'PULSE':
                for item in items:
                    self.lines.append('   ' + item['body'])
                    placed.append(((len(self.lines), 4), item))
            else:
                self.lines.append(f'   ({kind}')
                for item in items:
                    self.lines.append('    ' + item['body'])
                    placed.append(((len(self.lines), 5), item))
                self.lines.append('   )')
            self.lines.append('  )')
        self.lines.append(' )')
        return instance_at, placed

    def text(self):
        return '\n'.join(self.lines + [')']) + '\n'


def expect(cells, located, options, timescale, sdfname):
    """Run the reference over the cells; gives the log and the warnings with
    their places. located: for each cell of the file, the reference Cells
    it names, in order, or a warning text."""
    log, warnings = [], []
    for (instance_at, placed), found in zip(cells, located):
        if isinstance(found, str):
            warnings.append((instance_at, found))
            log.append(f'{sdfname}:{instance_at[0]}:{instance_at[1]}: warning: {found}')
            continue
        for cell in found:
            for at, item in placed:
                prefix = f'{sdfname}:{at[0]}:{at[1]}: '
                if item['kind'] == 'LABEL':
                    text = (f'LABEL {item["name"]}: specparams are not annotated '
                            '(IEEE 1800-2023 32.4.3)')
                    warnings.append((at, text))
                    log.append(prefix + 'warning: ' + text)
                    continue
                if item.get('retain'):
                    text = (f'{item["text"]}: RETAIN is ignored (IEEE 1800-2023 Table 32-1); '
                            'the delays are annotated')
                    warnings.append((at, text))
                    log.append(prefix + 'warning: ' + text)
                lines, warned = reference.apply(cell, item, options, timescale)
                for text in warned:
                    warnings.append((at, text))
                    log.append(prefix + 'warning: ' + text)
                log += [prefix + line for line in lines]
    return log, warnings


def top(cells, call, extra=''):
    """A top module with the instances and one call at time 0."""
    body = ['module top;', "  logic a = 1'b0, b = 1'b0, en = 1'b0;"]
    body += [f'  {line}' for line in cells]
    if extra:
        body.append(extra)
    body += ['  initial begin', f'    {call};', '    #10 $display("done");', '  end',
             'endmodule']
    return '\n'.join(body) + '\n'


def case(name, cell_names, instances, call, sdf, located, options=None, timescale=-9,
         args=(), extra_modules='', extra=''):
    """One log case: the cells, the top's instances, the call, the file."""
    source = '`timescale 1ns/1ps\n' + ''.join(CELLS[c]['text'] for c in cell_names)
    source += extra_modules + top(instances, call, extra)
    log, warnings = expect(sdf.cells, located, options or reference.Options(), timescale,
                           sdf.name)
    stderr = [f'{sdf.name}:{at[0]}:{at[1]}: warning: {text} [top @ 0ps]'
              for at, text in warnings]
    return {'name': name, 'source': source, 'sdf': {sdf.name: sdf.text()}, 'args': list(args),
            'expected_exit': 0, 'expected_stdout': ['done'], 'expected_stderr': stderr,
            'log': 'out.log', 'expected_log': log}


def scalar_cell(name='top.u', percent=(100, 100), precision=-12):
    return reference.Cell(name, declarations(SCALAR, 10 ** (-9 - GLOBAL), percent), precision,
                          GLOBAL, percent)


def vector_cell(name='top.u'):
    return reference.Cell(name, declarations(VECTOR), -12, GLOBAL)


def single_cell_case(name, items, block='ABSOLUTE', options=None, mtm='', scale='', stype='',
                     timescale=None, args=(), percent=(100, 100), cell=SCALAR, blocks=None):
    sdf = Sdf('t.sdf', timescale=timescale)
    sdf.cells.append(sdf.cell(cell['module'], 'u', blocks or [(block, items)]))
    model = scalar_cell(percent=percent) if cell is SCALAR else vector_cell()
    exponent = {None: -9, '100ps': -10, '10ps': -11, '1ps': -12, '1ns': -9, '10ns': -8}[timescale]
    call = f'$sdf_annotate("t.sdf", , , "out.log", "{mtm}", "{scale}", "{stype}")'
    return case(name, [cell['module']], [f'{cell["module"]} u{cell["ports"]};'], call, sdf,
                [[model]], options, exponent, args)


def values():
    """VALUES: one IOPATH a y of the scalar cell (path (1, 2))."""
    d = delval
    rows = {
        'one': [d('3')],
        'two': [d('3'), d('4')],
        'three': [d('3'), d('4'), d('5')],
        'four': [d('3'), d('4'), d('5'), d('6')],
        'six': [d(str(k)) for k in range(3, 9)],
        'seven': [d(str(k)) for k in range(3, 10)],
        'twelve': [d(str(k)) for k in range(3, 15)],
        'empty_first': [d(None), d('4')],
        'empty_second': [d('3'), d(None)],
        'empty_all': [d(None)],
        'fraction': [d('1.5'), d('0.25')],
        # 1.5 ps and 2.5 ps at a precision of 1 ps: half away from zero.
        'rounding': [d('0.0015'), d('0.0025')],
        'reject': [d('5', '2')],
        'reject_error': [d('5', '1', '2')],
        'limits_kept': [d('5', None, None)],
        'reject_kept': [d('5', None, '6')],
        'error_kept': [d('5', '1', None)],
        'limits_kept_six': [d('5', None, None), d('6', None, None), d('7', '1', None),
                            d('8', None, '9'), d('9', None, None), d('10', '2', '3')],
        'limits_only': [d(None, '1', '2')],
        'limits_spread': [d('5', '1', '2'), d('6', '2', '3'), d('7', '3', '3')],
        'mixed_counts': [d('5'), d('6', '1', '2')],
        'negative': [d('-1'), d('2')],
    }
    for name, vals in rows.items():
        item = iopath('a', 'y', *vals)
        yield single_cell_case('value_' + name, [item])
    # INCREMENT over the path's own (1, 2), and over values just written.
    for name, vals in {'one': [d('0.5')], 'two': [d('1'), d('-0.5')],
                       'negative': [d('-3')], 'limits': [d('1', '0.5', '1')],
                       'rounding': [d('-0.0015')],
                       'empty': [d(None), d('1')],
                       'limits_kept': [d('1', None, None), d('2', '0.5', None)]}.items():
        yield single_cell_case('increment_' + name, [iopath('a', 'y', *vals, increment=True)],
                               block='INCREMENT')
    yield single_cell_case('increment_after_absolute', [], blocks=[
        ('ABSOLUTE', [iopath('a', 'y', d('4', '1', '2'))]),
        ('INCREMENT', [iopath('a', 'y', d('1', '1', '1'), increment=True)])])
    # A limit that an item leaves empty holds its time when the delay moves,
    # a percentage too (section 5; 32.5).
    yield single_cell_case('percent_kept', [], blocks=[
        ('PULSE', [pathpulse('PATHPULSEPERCENT', '25', '50', ports=('a', 'y'))]),
        ('ABSOLUTE', [iopath('a', 'y', d('8', None, None))])])
    yield single_cell_case('pathpulse_kept', [], blocks=[
        ('PULSE', [pathpulse('PATHPULSE', '0.5', '1', ports=('a', 'y'))]),
        ('ABSOLUTE', [iopath('a', 'y', d('8', None, None))])])
    yield single_cell_case('percent_kept_twice', [], blocks=[
        ('ABSOLUTE', [iopath('a', 'y', d('4', None, None))]),
        ('ABSOLUTE', [iopath('a', 'y', d('8', None, None))])])
    yield single_cell_case('pulse_options', [iopath('a', 'y', d('8'))], percent=(25, 50),
                           args=['--pulse-reject=25', '--pulse-error=50'])
    # An error limit below its reject limit is not annotated (section 5).
    yield single_cell_case('error_below_reject', [iopath('a', 'y', d('5', '3', '2'))])


def members():
    """MEMBERS: triples, mtm_spec, --mintypmax, scaling and TIMESCALE."""
    d = delval
    triple = [d(('1', '2', '3')), d(('4', None, '6'))]
    for mtm, member in (('MINIMUM', 0), ('typical', 1), ('MAXIMUM', 2), ('', 1),
                        ('TOOL_CONTROL', 1)):
        yield single_cell_case(f'mtm_{mtm.lower() or "default"}', [iopath('a', 'y', *triple)],
                               options=reference.Options(member), mtm=mtm)
    for choice, member in (('min', 0), ('max', 2)):
        yield single_cell_case(f'mintypmax_{choice}', [iopath('a', 'y', *triple)],
                               options=reference.Options(member), mtm='TOOL_CONTROL',
                               args=[f'--mintypmax={choice}'])
    scale = ('1.5', '2', '0.5')
    for stype, base in (('FROM_MTM', None), ('FROM_MINIMUM', 0), ('from_typical', 1),
                        ('FROM_MAXIMUM', 2)):
        for mtm, member in (('MINIMUM', 0), ('MAXIMUM', 2)):
            yield single_cell_case(f'scale_{stype.lower()}_{mtm.lower()}',
                                   [iopath('a', 'y', *triple)],
                                   options=reference.Options(member, scale, base), mtm=mtm,
                                   scale=':'.join(scale), stype=stype)
    for timescale in ('100ps', '10ps', '1ps', '10ns'):
        yield single_cell_case(f'timescale_{timescale}',
                               [iopath('a', 'y', d('1.25'), d('3.5'))], timescale=timescale)
    # A cell of precision 10 ps below a top of 1 ps: values round to the
    # cell's precision (section 4), 15.6 ps to 20 ps and 14.4 ps to 10 ps.
    sdf = Sdf('t.sdf')
    sdf.cells.append(sdf.cell('cs', 'u', [('ABSOLUTE', [iopath('a', 'y', d('0.0156'),
                                                               d('0.0144'))])]))
    yield case('precision_of_the_cell', [], [f'cs u{SCALAR["ports"]};'],
               '$sdf_annotate("t.sdf", , , "out.log")', sdf, [[scalar_cell(precision=-11)]],
               extra_modules='`timescale 1ns/10ps\n' + SCALAR['text'] + '`timescale 1ns/1ps\n')


def matches():
    """MATCHES: the path forms against IOPATH's ports, bits, edges and
    conditions, and PATHPULSE."""
    d = delval
    scalar = {
        'all_paths_b_y': iopath('b', 'y', d('9')),
        'cond_en': iopath('b', 'y', d('9'), cond=('signal', 'en', None), cond_text='en'),
        'cond_expression': iopath('b', 'y', d('9'), cond_text="en == 1'b0 && a",
                                  cond=('&&', ('==', ('signal', 'en', None), ('constant', 0)),
                                        ('signal', 'a', None))),
        'cond_spelling': iopath('b', 'y', d('9'), cond_text='(en==0) && (a)',
                                cond=('&&', ('==', ('signal', 'en', None), ('constant', 0)),
                                      ('signal', 'a', None))),
        'cond_equivalent': iopath('b', 'y', d('9'), cond_text='!en && a',
                                  cond=('&&', ('!', ('signal', 'en', None)),
                                        ('signal', 'a', None))),
        'cond_other': iopath('b', 'y', d('9'), cond=('signal', 'a', None), cond_text='a'),
        'cond_operator': iopath('b', 'y', d('9'), cond_text="en != 1'b0 && a",
                                cond=('&&', ('!=', ('signal', 'en', None), ('constant', 0)),
                                      ('signal', 'a', None))),
        'cond_constant_name': iopath('b', 'y', d('9'), cond_text='en == b0 && a',
                                     cond=('&&', ('==', ('signal', 'en', None),
                                                  ('constname', 'b0', 0)),
                                           ('signal', 'a', None))),
        'condelse': iopath('b', 'y', d('9'), cond='else'),
        'full_one_input': iopath('b', 'z', d('9')),
        'full_both_inputs': iopath('a', 'z', d('9')),
        'no_such_port': iopath('a', 'q', d('9')),
        'posedge_on_plain': iopath('a', 'y', d('9'), edge='posedge'),
        'edge_01': iopath('a', 'y', d('9'), edge='01'),
        'retain': iopath('a', 'y', d('9'), retain='(1)'),
    }
    for name, item in scalar.items():
        yield single_cell_case('match_' + name, [item])
    vector = {
        'parallel_whole': iopath('a', 'y', d('9')),
        'parallel_bit': iopath('a', 'y', d('9'), src_bits=(2,), dst_bits=(2,)),
        'parallel_part': iopath('a', 'y', d('9'), src_bits=(3, 2), dst_bits=(3, 0)),
        'parallel_crossed': iopath('a', 'y', d('9'), src_bits=(2,), dst_bits=(1,)),
        'full_whole': iopath('s', 'q', d('9')),
        'full_bit': iopath('s', 'q', d('9'), src_bits=(1,), dst_bits=(0,)),
        'select_declared': iopath('a', 'q', d('9')),
        'posedge': iopath('clk', 'q', d('9'), edge='posedge'),
        'negedge_bit': iopath('clk', 'r', d('9'), edge='negedge', dst_bits=(1,)),
        'negedge_on_posedge': iopath('clk', 'q', d('9'), edge='negedge'),
        'posedge_on_negedge': iopath('clk', 'r', d('9'), edge='posedge'),
        'any_edge': iopath('clk', 'r', d('9')),
        'ascending': iopath('d', 'w', d('9'), src_bits=(1,), dst_bits=(3,)),
    }
    for name, item in vector.items():
        yield single_cell_case('vector_' + name, [item], cell=VECTOR)
    pulses = {
        'pathpulse_ports': pathpulse('PATHPULSE', '0.5', '1', ports=('a', 'y')),
        'pathpulse_one': pathpulse('PATHPULSE', '0.5', ports=('b', 'y')),
        'pathpulse_all': pathpulse('PATHPULSE', '0.25'),
        'pathpulse_empty': pathpulse('PATHPULSE', None, '1', ports=('a', 'y')),
        'percent_ports': pathpulse('PATHPULSEPERCENT', '25', '75', ports=('a', 'z')),
        'percent_all': pathpulse('PATHPULSEPERCENT', '12.5'),
        'pathpulse_below': pathpulse('PATHPULSE', '2', '1', ports=('a', 'y')),
    }
    for name, item in pulses.items():
        yield single_cell_case(name, [], blocks=[('PULSE', [item])])
    yield single_cell_case('label', [], blocks=[
        ('LABEL', [('dhigh', '6')]), ('ABSOLUTE', [iopath('a', 'y', d('3'))])])


MID = 'module mid(input a, output y);\n  cs u(.a(a), .b(a), .en(a), .y(y), .z());\nendmodule\n'


def scopes():
    """SCOPES: the scope argument and the INSTANCE forms."""
    d = delval
    item = iopath('a', 'y', d('3'))
    instances = [f'cs u1{SCALAR["ports"]};',
                 f'for (genvar i = 0; i < 2; i++) begin : g cs u{SCALAR["ports"]}; end',
                 'mid m(.a(a), .y());']
    forms = {
        # (call's scope argument, INSTANCE, the instances found, or a warning)
        'path': ('', 'u1', ['top.u1']),
        'generate_element': ('', r'g\[1\].u', ['top.g[1].u']),
        'deeper': ('', 'm.u', ['top.m.u']),
        'scope_argument': ('m', 'u', ['top.m.u']),
        'scope_itself': ('u1', '', ['top.u1']),
        'all': ('', '*', ['top.u1', 'top.g[0].u', 'top.g[1].u', 'top.m.u']),
        'all_below_scope': ('m', '*', ['top.m.u']),
        'missing': ('', 'u9', 'no instance u9 below top; the cell is skipped'),
        'missing_below_scope': ('m', 'u1', 'no instance u1 below top.m; the cell is skipped'),
    }
    for name, (scope, instance, found) in forms.items():
        sdf = Sdf('t.sdf')
        sdf.cells.append(sdf.cell('cs', instance, [('ABSOLUTE', [item])]))
        located = [found if isinstance(found, str) else [scalar_cell(n) for n in found]]
        call = f'$sdf_annotate("t.sdf", {scope}, , "out.log")'
        yield case('scope_' + name, ['cs'], instances, call, sdf, located, extra_modules=MID)
    # The divider `/` and a call from a module below the top: its scope is
    # its own instance.
    sdf = Sdf('t.sdf', divider='/')
    sdf.cells.append(sdf.cell('cs', 'm/u', [('ABSOLUTE', [item])]))
    yield case('scope_divider', ['cs'], instances, '$sdf_annotate("t.sdf", , , "out.log")', sdf,
               [[scalar_cell('top.m.u')]], extra_modules=MID)
    # Ports of an instance below the cell (1497 A.1.3): both in the same
    # instance, which must be there.
    call = '$sdf_annotate("t.sdf", , , "out.log")'
    through = dict(item)
    through['body'] = item['body'].replace('IOPATH a y', 'IOPATH u.a u.y')
    through['text'] = 'IOPATH u.a u.y'
    sdf = Sdf('t.sdf')
    sdf.cells.append(sdf.cell('mid', 'm', [('ABSOLUTE', [through])]))
    yield case('port_path', ['cs'], instances, call, sdf, [[scalar_cell('top.m.u')]],
               extra_modules=MID)
    for name, ports, text in (
            ('port_path_split', 'u.a y', 'the ports are in different instances; not annotated'),
            ('port_path_missing', 'v.a v.y', 'no instance v below top.m; not annotated')):
        wrong = dict(item)
        wrong['body'] = item['body'].replace('IOPATH a y', 'IOPATH ' + ports)
        sdf = Sdf('t.sdf')
        sdf.cells.append(sdf.cell('mid', 'm', [('ABSOLUTE', [wrong])]))
        made = case(name, ['cs'], instances, call, sdf, [[]], extra_modules=MID)
        (line, column), _ = sdf.cells[0][1][0]
        warning = f't.sdf:{line}:{column}: warning: IOPATH {ports}: {text}'
        made.update({'expected_log': [warning], 'expected_stderr': [warning + ' [top @ 0ps]']})
        yield made


# Section 2 and 3: run-time errors, at the call or in the file (« marks the
# place in the file).
ERRORS = {
    # (call, file text or None for no file, the error)
    'config_file': ('$sdf_annotate("t.sdf", , "c.cfg")', None,
                    '$sdf_annotate: config_file "c.cfg": kirimasim reads no configuration file'),
    'mtm_spec': ('$sdf_annotate("t.sdf", , , , "LARGEST")', None,
                 '$sdf_annotate: mtm_spec "LARGEST" is none of MAXIMUM, MINIMUM, TYPICAL and '
                 'TOOL_CONTROL'),
    'scale_factors': ('$sdf_annotate("t.sdf", , , , , "1:2")', None,
                      '$sdf_annotate: scale_factors "1:2" is not three numbers not below 0, as '
                      '1.0:1.0:1.0'),
    'scale_negative': ('$sdf_annotate("t.sdf", , , , , "1:-2:1")', None,
                       '$sdf_annotate: scale_factors "1:-2:1" is not three numbers not below 0, '
                       'as 1.0:1.0:1.0'),
    'scale_type': ('$sdf_annotate("t.sdf", , , , , , "FROM_LARGEST")', None,
                   '$sdf_annotate: scale_type "FROM_LARGEST" is none of FROM_MINIMUM, '
                   'FROM_TYPICAL, FROM_MAXIMUM and FROM_MTM'),
    'no_file': ('$sdf_annotate("t.sdf")', None, '$sdf_annotate: cannot open "t.sdf"'),
    'syntax': ('$sdf_annotate("t.sdf")',
               '(DELAYFILE (SDFVERSION "3.0")\n (CELL (CELLTYPE "cs") (INSTANCE u)\n'
               '  (DELAY (ABSOLUTE (IOPATH a y «3)))))\n', 'expected a delay value'),
    'sign_on_value': ('$sdf_annotate("t.sdf")',
                      '(DELAYFILE (SDFVERSION "3.0")\n (CELL (CELLTYPE "cs") (INSTANCE u)\n'
                      '  (DELAY (PATHPULSE a y («-1)))))\n', 'a sign is not allowed in this value'),
    'mixed': ('$sdf_annotate("t.sdf")',
              '(DELAYFILE (SDFVERSION "3.0")\n (CELL (CELLTYPE "cs") (INSTANCE u)\n'
              '  (DELAY (ABSOLUTE (IOPATH a y (1) «(1:2:3))))))\n',
              'single numbers and triples are mixed in one file (IEEE 1497-2001 5.4.1)'),
    'percent_above_100': ('$sdf_annotate("t.sdf")',
                          '(DELAYFILE (SDFVERSION "3.0")\n (CELL (CELLTYPE "cs") (INSTANCE u)\n'
                          '  (DELAY (PATHPULSEPERCENT «(100.5)))))\n',
                          'a PATHPULSEPERCENT value above 100 (IEEE 1497-2001 5.4.15)'),
    'celltype': ('$sdf_annotate("t.sdf")',
                 '(DELAYFILE (SDFVERSION "3.0")\n (CELL (CELLTYPE "cs") (INSTANCE u)\n'
                 '  (DELAY (ABSOLUTE (IOPATH a y (1)))))\n «(CELL (CELLTYPE "cv") (INSTANCE u)\n'
                 '  (DELAY (ABSOLUTE (IOPATH a y (1))))))\n',
                 'CELLTYPE "cv" differs from the module of top.u, "cs" (IEEE 1497-2001 5.3.2)'),
}


def errors():
    for name, (call, text, error) in ERRORS.items():
        source = ('`timescale 1ns/1ps\n' + SCALAR['text'] +
                  top([f'cs u{SCALAR["ports"]};'], call))
        if text is None:
            call_line = source.splitlines().index(f'    {call};') + 1
            line = f'top.sv:{call_line}: error: {error} [top @ 0ps]'
            files = {}
        else:
            before = text[:text.index('«')]
            at = (before.count('\n') + 1, len(before) - (before.rfind('\n') + 1) + 1)
            line = f't.sdf:{at[0]}:{at[1]}: error: {error} [top @ 0ps]'
            files = {'t.sdf': text.replace('«', '')}
        yield {'name': 'error_' + name, 'source': source, 'sdf': files, 'args': [],
               'expected_exit': 2, 'expected_stdout': [], 'expected_stderr': [line],
               'log': None, 'expected_log': None}


BUFFER = ('module b1(input a, output y);\n  assign y = a;\n'
          '  specify\n    (a => y) = (1, 2);\n  endspecify\nendmodule\n')
BUFFER_ZERO = BUFFER.replace('(1, 2)', '0')
STIMULUS = [(10000, '1'), (20000, '0'), (30000, '1'), (30500, '0'), (40000, '1'), (42500, '0'),
            (50000, '1'), (50900, '0')]


def simulated():
    """SIMULATED: the delays and limits that the run then uses (section 5),
    against module_path_reference with the annotation at 1 ns as a write."""
    d = delval
    rows = {
        'delays': [d('3'), d('4')],
        'reject': [d('3', '1'), d('4', '1')],
        'reject_error': [d('3', '0.6', '2.6'), d('4', '0.6', '2.6')],
        'increment': [d('2'), d('2')],
        'limits_kept': [d('3', None, None), d('4', None, None)],
        'error_kept': [d('3', '0.6', None), d('4', '0.6', None)],
    }
    # A path of delay 0, whose limits are 0: an item that leaves them empty
    # keeps them at 0 (32.5), one value sets them from the new delay (32.7).
    zero_rows = {
        'zero_limits_kept': [d('3', None, None)],
        'zero_delay_only': [d('3')],
        'zero_limits_given': [d('3', '0', '0')],
    }
    for name, vals in [*rows.items(), *zero_rows.items()]:
        increment = name == 'increment'
        zero = name in zero_rows
        before = [0, 0] if zero else [1000, 2000]
        item = iopath('a', 'y', *vals, increment=increment)
        sdf = Sdf('t.sdf')
        sdf.cells.append(sdf.cell('b1', 'u', [('INCREMENT' if increment else 'ABSOLUTE',
                                                [item])]))
        cell = reference.Cell('top.u', [
            {'inputs': [('a', 0, 0, False)], 'outputs': [('y', 0, 0, False)],
             'connection': 'parallel', 'edge': 'any', 'enable': 'always', 'condition': None,
             'delays': paths_reference.table(before),
             'limits': {t: (('percent', 100), ('percent', 100)) for t in reference.ORDER}}],
            -12, GLOBAL)
        reference.apply(cell, item, reference.Options(), -9)
        row = cell.paths[0]['rows'][0]
        pulse = {t: (reference.limit_ticks(row['limits'][t][0], row['delays'][t]),
                     reference.limit_ticks(row['limits'][t][1], row['delays'][t]))
                 for t in reference.ORDER}
        written = {'source': 'a', 'edge': 'any', 'delays': row['delays'], 'pulse': pulse}
        original = {'source': 'a', 'edge': 'any', 'delays': paths_reference.table(before)}
        changes = [(t, 'a', v) for t, v in STIMULUS]
        out = paths_reference.run({'a': '0'}, changes, lambda v: v['a'], [original],
                                  writes=[(1000, 0, written)])
        lines, now = [], 'x'
        for time, v in out:
            if v != now:
                lines.append(f'{time} {v}')
                now = v
        script, at = [], 1000
        for time, v in STIMULUS:
            script.append(f"    #{time - at} a = 1'b{v};")
            at = time
        source = ('`timescale 1ns/1ps\n' + (BUFFER_ZERO if zero else BUFFER) +
                  '`timescale 1ps/1ps\nmodule top;\n'
                  "  logic a = 1'b0;\n  wire y;\n  b1 u(a, y);\n"
                  '  always @(y) $display("%0t %b", $time, y);\n'
                  '  initial begin\n    #1000 $sdf_annotate("t.sdf");\n' + '\n'.join(script) +
                  '\n    #20000 $display("done");\n  end\nendmodule\n')
        yield {'name': 'simulated_' + name, 'source': source, 'sdf': {'t.sdf': sdf.text()},
               'args': [], 'expected_exit': 0, 'expected_stdout': lines + ['done'],
               'expected_stderr': [], 'log': None, 'expected_log': None}


# Timing checks (section 7, step 2). The cell ct has one check of each
# task, conditions on events and of $setuphold's timestamp and timecheck,
# edge-control specifiers and vector terminals; its limits, in ns, differ so
# that each line shows which limit an item set. The last check's condition
# is one that SDF's timing_check_condition cannot write (1497 A.1.6), so no
# COND names it; it reads one signal, as 31.7 requires of a condition. The ports' change from x to 0 at time 0 is a negedge, so no
# check that a lone negedge starts (a $fullskew window) is on them.
POS, NEG = reference.SDF_EDGES['posedge'], reference.SDF_EDGES['negedge']
EN = ('signal', 'en', None)
CHECKS = {
    'module': 'ct',
    'text': ('module ct(input clk, input d, input en, input rst, input [3:0] v, output q);\n'
             '  reg n;\n  assign q = d;\n  specify\n'
             '    $setup(d, posedge clk, 1);\n'
             '    $hold(posedge clk, d, 2);\n'
             '    $setuphold(posedge clk, d, 3, 4, n);\n'
             "    $setuphold(negedge clk &&& en, d &&& (rst == 1'b0), 5, 6);\n"
             '    $setuphold(posedge rst, d, 7, 8, , en, ~en);\n'
             '    $recovery(posedge rst, posedge clk, 9);\n'
             '    $removal(posedge rst, posedge clk, 10);\n'
             '    $recrem(negedge rst, posedge clk, 11, 12);\n'
             '    $skew(posedge clk, negedge d, 13);\n'
             '    $timeskew(posedge d, posedge clk, 14);\n'
             '    $fullskew(posedge clk, posedge rst, 15, 16);\n'
             '    $width(posedge clk, 17);\n'
             '    $period(negedge clk, 18);\n'
             '    $nochange(posedge clk, d, 1, 2);\n'
             '    $hold(edge [01] clk, d, 19);\n'
             '    $hold(edge [x1] clk, d, 20);\n'
             '    $setup(v, posedge clk, 21);\n'
             '    $hold(posedge clk, v[1], 22);\n'
             "    $setup(d, posedge clk &&& (en ^ 1'b1), 23);\n"
             '    $hold(edge [01, 0x, x1] clk, d, 24);\n'
             '  endspecify\nendmodule\n'),
    'ports': "(.clk(a), .d(b), .en(en), .rst(a), .v(4'b0), .q())",
}


CELLS = {'cs': SCALAR, 'cv': VECTOR, 'ct': CHECKS}  # and, below, cg, ch and ca


def tc(task, reference_, data, limits, ref_edges=frozenset(), data_edges=frozenset(),
       ref_cond=None, data_cond=None, scond=None, ccond=None):
    """A check of ct as the reference takes it; reference_ and data are
    (terminal, text)."""
    return {'task': task, 'reference': reference_[0], 'data': data and data[0],
            'reference_edges': ref_edges, 'data_edges': data_edges, 'reference_cond': ref_cond,
            'data_cond': data_cond, 'scond': scond, 'ccond': ccond,
            'limits': [x * 1000 for x in limits], 'texts': (reference_[1], data and data[1])}


def terminal(name, msb=0, lsb=0, select=False):
    return (name, msb, lsb, select)


CLK, D, RST, V = terminal('clk'), terminal('d'), terminal('rst'), terminal('v', 3, 0)
CT_CHECKS = [
    tc('$setup', (CLK, 'posedge clk'), (D, 'd'), (1, 0), ref_edges=POS),
    tc('$hold', (CLK, 'posedge clk'), (D, 'd'), (2, 0), ref_edges=POS),
    tc('$setuphold', (CLK, 'posedge clk'), (D, 'd'), (3, 4), ref_edges=POS),
    tc('$setuphold', (CLK, 'negedge clk'), (D, 'd'), (5, 6), ref_edges=NEG, ref_cond=EN,
       data_cond=('==', ('signal', 'rst', None), ('constant', 0))),
    tc('$setuphold', (RST, 'posedge rst'), (D, 'd'), (7, 8), ref_edges=POS, scond=EN,
       ccond=('~', EN)),
    tc('$recovery', (RST, 'posedge rst'), (CLK, 'posedge clk'), (9, 0), ref_edges=POS,
       data_edges=POS),
    tc('$removal', (RST, 'posedge rst'), (CLK, 'posedge clk'), (10, 0), ref_edges=POS,
       data_edges=POS),
    tc('$recrem', (RST, 'negedge rst'), (CLK, 'posedge clk'), (11, 12), ref_edges=NEG,
       data_edges=POS),
    tc('$skew', (CLK, 'posedge clk'), (D, 'negedge d'), (13, 0), ref_edges=POS, data_edges=NEG),
    tc('$timeskew', (D, 'posedge d'), (CLK, 'posedge clk'), (14, 0), ref_edges=POS,
       data_edges=POS),
    tc('$fullskew', (CLK, 'posedge clk'), (RST, 'posedge rst'), (15, 16), ref_edges=POS,
       data_edges=POS),
    tc('$width', (CLK, 'posedge clk'), None, (17, 0), ref_edges=POS),
    tc('$period', (CLK, 'negedge clk'), None, (18, 0), ref_edges=NEG),
    tc('$nochange', (CLK, 'posedge clk'), (D, 'd'), (1, 2), ref_edges=POS),
    tc('$hold', (CLK, 'edge [01] clk'), (D, 'd'), (19, 0), ref_edges=frozenset({'01'})),
    tc('$hold', (CLK, 'edge [x1] clk'), (D, 'd'), (20, 0), ref_edges=frozenset({'x1'})),
    tc('$setup', (CLK, 'posedge clk'), (V, 'v'), (21, 0), ref_edges=POS),
    tc('$hold', (CLK, 'posedge clk'), (terminal('v', 1, 1, True), 'v[1]'), (22, 0),
       ref_edges=POS),
    tc('$setup', (CLK, 'posedge clk'), (D, 'd'), (23, 0), ref_edges=POS,
       ref_cond=('^', EN, ('constant', 1))),
    tc('$hold', (CLK, 'edge [01, 0x, x1] clk'), (D, 'd'), (24, 0), ref_edges=POS),
]


def tport(name, edge=None, cond=None, cond_text=None, bits=None):
    """A port_tchk as data, as written and as warnings name it."""
    body = port_text(name, bits)
    if edge:
        body = f'({edge} {body})'
    label = body
    if cond is not None:
        body, label = f'(COND {cond_text} {body})', f'(COND {label})'
    return {'name': name, 'bits': bits, 'edge': edge, 'cond': cond, 'body': body, 'label': label}


def tcheck(kind, ports, *values, scond=None, scond_text=None, ccond=None, ccond_text=None):
    """A TIMINGCHECK item as data and as text."""
    body = f'({kind} ' + ' '.join(p['body'] for p in ports) + ' '
    body += ' '.join(value_text(v) for v in values)
    if scond is not None:
        body += f' (SCOND {scond_text})'
    if ccond is not None:
        body += f' (CCOND {ccond_text})'
    return {'kind': 'TIMINGCHECK', 'check': kind, 'ports': ports,
            'values': [value(v) for v in values], 'scond': scond, 'ccond': ccond,
            'body': body + ')', 'text': kind + ' ' + ' '.join(p['label'] for p in ports)}


def check_cell(name='top.u'):
    return reference.Cell(name, [], -12, GLOBAL, checks=CT_CHECKS)


def check_case(name, items, options=None, mtm='', scale='', stype='', args=()):
    sdf = Sdf('t.sdf')
    sdf.cells.append(sdf.cell('ct', 'u', [('TIMINGCHECK', items)]))
    call = f'$sdf_annotate("t.sdf", , , "out.log", "{mtm}", "{scale}", "{stype}")'
    return case(name, ['ct'], [f'ct u{CHECKS["ports"]};'], call, sdf, [[check_cell()]], options,
                -9, args)


def checks():
    """CHECKS: each SDF check against the tasks of Table 32-2, ports by role,
    edges, conditions, bits, values, and the warnings of section 7."""
    p = tport
    clk, d_, rst = p('clk', 'posedge'), p('d'), p('rst', 'posedge')
    rst_cond = ('==', ('signal', 'rst', None), ('constant', 0))
    items = {
        'setup': tcheck('SETUP', [d_, clk], '2.5'),
        'hold': tcheck('HOLD', [d_, clk], '2.5'),
        'setuphold': tcheck('SETUPHOLD', [d_, clk], '2.5', '3.5'),
        'setuphold_negedge': tcheck('SETUPHOLD', [d_, p('clk', 'negedge')], '2.5', '3.5'),
        'setuphold_cond': tcheck('SETUPHOLD', [p('d', cond=rst_cond, cond_text="rst == 1'b0"),
                                               p('clk', 'negedge', cond=EN, cond_text='en')],
                                 '2.5', '3.5'),
        'setuphold_cond_other': tcheck('SETUPHOLD', [d_, p('clk', 'negedge', cond=('!', EN),
                                                           cond_text='!en')], '2.5', '3.5'),
        'setup_cond_on_plain': tcheck('SETUP', [d_, p('clk', 'posedge', cond=EN,
                                                      cond_text='en')], '2.5'),
        'scond_ccond': tcheck('SETUPHOLD', [d_, rst], '2.5', '3.5', scond=EN, scond_text='en',
                              ccond=('~', EN), ccond_text='~en'),
        'scond_other': tcheck('SETUPHOLD', [d_, rst], '2.5', '3.5', scond=('~', EN),
                              scond_text='~en'),
        'recovery': tcheck('RECOVERY', [rst, clk], '2.5'),
        'recovery_negedge': tcheck('RECOVERY', [p('rst', 'negedge'), clk], '2.5'),
        'removal': tcheck('REMOVAL', [rst, clk], '2.5'),
        'removal_negedge': tcheck('REMOVAL', [p('rst', 'negedge'), clk], '2.5'),
        'recrem': tcheck('RECREM', [rst, clk], '2.5', '3.5'),
        'recrem_negedge': tcheck('RECREM', [p('rst', 'negedge'), clk], '2.5', '3.5'),
        'skew': tcheck('SKEW', [clk, p('d', 'negedge')], '2.5'),
        'skew_timeskew': tcheck('SKEW', [p('d', 'posedge'), clk], '2.5'),
        'skew_negative': tcheck('SKEW', [p('d', 'negedge'), clk], '-2.5'),
        'skew_negative_unmatched': tcheck('SKEW', [clk, p('d', 'negedge')], '-2.5'),
        'bidirectskew': tcheck('BIDIRECTSKEW', [clk, rst], '2.5', '3.5'),
        'width': tcheck('WIDTH', [clk], '2.5'),
        'width_negedge': tcheck('WIDTH', [p('clk', 'negedge')], '2.5'),
        'period': tcheck('PERIOD', [p('clk', 'negedge')], '2.5'),
        'period_any_edge': tcheck('PERIOD', [p('clk')], '2.5'),
        'nochange': tcheck('NOCHANGE', [clk, d_], '-1.5', '2.5'),
        'nochange_negative_end': tcheck('NOCHANGE', [clk, d_], '1.5', '-2.5'),
        'edge_01': tcheck('HOLD', [d_, p('clk', '01')], '2.5'),
        'edge_z1': tcheck('HOLD', [d_, p('clk', 'z1')], '2.5'),
        'edge_10': tcheck('HOLD', [d_, p('clk', '10')], '2.5'),
        'any_edge': tcheck('HOLD', [d_, p('clk')], '2.5'),
        'vector_whole': tcheck('SETUP', [p('v'), clk], '2.5'),
        'vector_part': tcheck('SETUP', [p('v', bits=(3, 0)), clk], '2.5'),
        'vector_part_reversed': tcheck('SETUP', [p('v', bits=(0, 3)), clk], '2.5'),
        'vector_bit_of_whole': tcheck('SETUP', [p('v', bits=(1,)), clk], '2.5'),
        'vector_bit': tcheck('HOLD', [p('v', bits=(1,)), clk], '2.5'),
        'vector_whole_of_bit': tcheck('HOLD', [p('v'), clk], '2.5'),
        'no_such_port': tcheck('SETUP', [p('q'), clk], '2.5'),
        'empty_value': tcheck('SETUPHOLD', [d_, clk], None, '3.5'),
        'negative_setuphold': tcheck('SETUPHOLD', [d_, clk], '-1', '3.5'),
        'negative_recrem': tcheck('RECREM', [rst, clk], '2.5', '-1'),
        'rounding': tcheck('SETUP', [d_, clk], '2.5004'),
        'too_large': tcheck('SETUP', [d_, clk], '10000000000000000'),
        'triple': tcheck('SETUP', [d_, clk], ('1', '2', '3')),
        'triple_empty_member': tcheck('SETUP', [d_, clk], ('1', None, '3')),
    }
    for name, item in items.items():
        yield check_case('check_' + name, [item])
    # Several items in turn: each sees the limits the one before it left.
    yield check_case('check_sequence', [items['setuphold'], items['hold'],
                                        items['empty_value']])
    # mtm_spec, scale_factors and scale_type select and scale limits as they
    # do delays (section 2).
    triple = tcheck('SETUPHOLD', [d_, clk], ('1', '2', '3'), ('4', '5', '6'))
    for mtm, member in (('MINIMUM', 0), ('MAXIMUM', 2)):
        yield check_case('check_mtm_' + mtm.lower(), [triple], reference.Options(member), mtm)
    yield check_case('check_scale', [triple], reference.Options(1, (1, '1.5', 1), 2),
                     scale='1:1.5:1', stype='FROM_MAXIMUM')


def check_errors():
    """With --negative-timing-checks=on, an item that names a $setuphold or
    $recrem annotates it, and the kernel solves O14 again for the instance
    (P6 M6 step 2b); the limits here leave every delay 0."""
    clk = tport('clk', 'posedge')
    for name, item in (('setup', tcheck('SETUP', [tport('d'), clk], '2.5')),
                       ('recovery', tcheck('RECOVERY', [tport('rst', 'negedge'), clk], '2.5'))):
        yield check_case('check_solved_' + name, [item], args=['--negative-timing-checks=on'])
    yield check_case('check_unsolved_with_negative_checks', [tcheck('WIDTH', [clk], '2.5')],
                     args=['--negative-timing-checks=on'])


def check_ports_through():
    """Ports of an instance below the cell (1497 A.1.3)."""
    wrapper = 'module cw(input clk, input d);\n  ct u(.clk(clk), .d(d), .en(d), .rst(d), ' \
              ".v(4'b0), .q());\nendmodule\n"
    call = '$sdf_annotate("t.sdf", , , "out.log")'
    instances = ['cw w(.clk(a), .d(b));']
    for name, ports, found in (('port_path', ('u.d', 'u.clk'), True),
                               ('port_path_split', ('u.d', 'clk'), False)):
        item = tcheck('SETUP', [tport(ports[0]), tport(ports[1], 'posedge')], '2.5')
        sdf = Sdf('t.sdf')
        sdf.cells.append(sdf.cell('cw', 'w', [('TIMINGCHECK', [item])]))
        if found:
            # The reference names the ports of top.w.u as its own.
            plain = tcheck('SETUP', [tport('d'), tport('clk', 'posedge')], '2.5')
            plain['text'] = item['text']
            sdf.cells[0][1][0] = (sdf.cells[0][1][0][0], plain)
            yield case('check_' + name, ['ct'], instances, call, sdf,
                       [[check_cell('top.w.u')]], extra_modules=wrapper)
            continue
        made = case('check_' + name, ['ct'], instances, call, sdf, [[]], extra_modules=wrapper)
        (line, column), _ = sdf.cells[0][1][0]
        warning = (f't.sdf:{line}:{column}: warning: {item["text"]}: the ports are in different '
                   'instances; not annotated')
        made.update({'expected_log': [warning], 'expected_stderr': [warning + ' [top @ 0ps]']})
        yield made


def time_text(ticks):
    return f'{ticks // 1000} ns' if ticks % 1000 == 0 else f'{ticks} ps'


def simulated_checks():
    """SIMULATED: limits annotated at 1 ns that the checks then use, against
    timing_check_reference with the annotation as a write."""
    cell = ('`timescale 1ns/1ps\nmodule cf(input clk, input d);\n  specify\n'
            '    $setup(d, posedge clk, 1);\n    $hold(posedge clk, d, 1);\n'
            '  endspecify\nendmodule\n')
    # (time in ps, signal, value): setup 2.5 ns and hold 1.5 ns, which the
    # limits of 1 ns allow, then a hold of 0.7 ns, which they do not.
    stimulus = [(10000, 'd', '1'), (12500, 'clk', '1'), (14000, 'd', '0'), (20000, 'clk', '0'),
                (30000, 'clk', '1'), (30700, 'd', '1')]
    for name, items in (('setup_hold', [('SETUP', '3'), ('HOLD', '2')]),
                        ('setup_only', [('SETUP', '3')]),
                        ('relaxed', [('SETUP', '0.5'), ('HOLD', '0.5')])):
        made = [tcheck(k, [tport('d'), tport('clk', 'posedge')], v) for k, v in items]
        sdf = Sdf('t.sdf')
        sdf.cells.append(sdf.cell('cf', 'u', [('TIMINGCHECK', made)]))
        model = reference.Cell('top.u', [], -12, GLOBAL, checks=[
            tc('$setup', (CLK, 'posedge clk'), (D, 'd'), (1, 0), ref_edges=POS),
            tc('$hold', (CLK, 'posedge clk'), (D, 'd'), (1, 0), ref_edges=POS)])
        for item in made:
            reference.apply(model, item, reference.Options(), -9)
        events, now = [], {'clk': '0', 'd': '0'}
        for time, signal, v in stimulus:
            role = 'ref' if signal == 'clk' else 'data'
            events.append((time, role, now[signal], v, True, None))
            now[signal] = v
        lines = []
        for row, (task, check) in zip((4, 5), (('setup', model.checks[0]),
                                               ('hold', model.checks[1]))):
            spec = {'kind': task, 'limits': (1000, 0), 'ref_edges': set(POS)}
            writes = [(1000, tuple(check['limits']))]
            for _, rt, dt, _ in timing_reference.violations(spec, events, 60000, writes=writes):
                limit = timing_reference.limits_in_force(spec, writes)(max(rt, dt))[0]
                lines.append((max(rt, dt), f'top.sv:{row}:5: warning: timing violation in top.u: '
                              f'${task}, reference posedge clk at {time_text(rt)}, data d at '
                              f'{time_text(dt)}, limit {time_text(limit)} '
                              '[kirima-timing-violation]'))
        stderr = [text for _, text in sorted(lines)]
        if stderr:
            stderr.append(f'kirimasim: warning: {len(stderr)} timing violation'
                          + ('s' if len(stderr) > 1 else ''))
        script, at = [], 1000
        for time, signal, v in stimulus:
            script.append(f"    #{time - at} {signal} = 1'b{v};")
            at = time
        source = (cell + '`timescale 1ps/1ps\nmodule top;\n'
                  "  logic clk = 1'b0, d = 1'b0;\n  cf u(clk, d);\n"
                  '  initial begin\n    #1000 $sdf_annotate("t.sdf");\n' + '\n'.join(script) +
                  '\n    #20000 $display("done");\n  end\nendmodule\n')
        yield {'name': 'simulated_check_' + name, 'source': source, 'sdf': {'t.sdf': sdf.text()},
               'args': [], 'expected_exit': 0, 'expected_stdout': ['done'],
               'expected_stderr': stderr, 'log': None, 'expected_log': None}


# DEVICE (step 3; section 6, Table 32-1, 1497 5.4.13). The cell cg has no
# module path, so DEVICE on it reaches the gates that drive its outputs:
# b1 drives only an internal net, the others the ports y, z, w and v; ch
# holds a cg, whose y and z it passes up as y2 and z2; x2 is a switch
# between internal nets, which drives no port; ca has an array of gates.
# Delays in ns.
GATES = {
    'module': 'cg',
    'text': ('primitive uand(output o, input a, input b);\n  table\n    0 ? : 0;\n'
             '    ? 0 : 0;\n    1 1 : 1;\n  endtable\nendprimitive\n'
             'module cg(input a, input b, input en, output y, output [1:0] z, output w,\n'
             '          output v);\n  wire n1;\n  buf b1(n1, a);\n  and #(1, 2) g1(y, n1, b);\n'
             '  bufif1 #(3, 4, 5) t1(z[1], a, en);\n  nmos m1(z[0], b, en);\n  not (w, a);\n'
             '  uand u1(v, a, b);\n  wire n2, n3;\n  tranif1 #(6) x2(n2, n3, en);\nendmodule\n'),
    'ports': '(.a(a), .b(b), .en(en), .y(), .z(), .w(), .v())',
}
HOLDER = {
    'module': 'ch',
    'text': ('module ch(input a, input b, input en, output y2, output [1:0] z2);\n'
             '  cg i(.a(a), .b(b), .en(en), .y(y2), .z(z2), .w(), .v());\nendmodule\n'),
    'ports': '(.a(a), .b(b), .en(en), .y2(), .z2())',
}
ARRAY = {
    'module': 'ca',
    'text': 'module ca(input [1:0] d, output [1:0] q);\n  buf #(1) ba[1:0] (q, d);\nendmodule\n',
    'ports': "(.d(2'b0), .q())",
}


CELLS.update({'cg': GATES, 'ch': HOLDER, 'ca': ARRAY})


def device(*values, port=None, bits=None, path=None, increment=False):
    """A DEVICE item as data and as text."""
    target = None
    if port is not None:
        target = port_text(port, bits)
        if path:
            target = f'{path}.{target}'
    body = '(DEVICE ' + (target + ' ' if target else '') + ' '.join(v['text'] for v in values)
    return {'kind': 'DEVICE', 'to': port, 'to_bits': bits, 'path': path, 'values': list(values),
            'increment': increment, 'body': body + ')',
            'text': 'DEVICE' + (' ' + target if target else '')}


def cg_model(name, above=None):
    """A cg instance as the reference takes it: its gates in the order of
    their declarations and the cell. `above`: the instance above and the
    names there of the ports that connect to cg's."""
    def drives(port, msb, lsb):
        made = [(name, port, msb, lsb)]
        if above and port in above[1]:
            made.append((above[0], above[1][port], msb, lsb))
        return made
    G = reference.Gate
    gates = {
        'b1': G(f'{name}.b1', 'buf', [0, 0, 0], -12, GLOBAL),
        'g1': G(f'{name}.g1', 'and', [1000, 2000, 1000], -12, GLOBAL, drives('y', 0, 0)),
        't1': G(f'{name}.t1', 'bufif1', [3000, 4000, 5000], -12, GLOBAL, drives('z', 1, 1)),
        'm1': G(f'{name}.m1', 'nmos', [0, 0, 0], -12, GLOBAL, drives('z', 0, 0)),
        'not': G(f'an unnamed not of {name}', 'not', [0, 0, 0], -12, GLOBAL,
                 drives('w', 0, 0)),
        'u1': G(f'{name}.u1', 'uand', [0, 0, 0], -12, GLOBAL, drives('v', 0, 0)),
        'x2': G(f'{name}.x2', 'tranif1', [6000, 6000, 6000], -12, GLOBAL),
    }
    below = {k: reference.GateCell(g) for k, g in gates.items() if k != 'not'}
    cell = reference.Cell(name, [], -12, GLOBAL, gates=list(gates.values()), below=below)
    return gates, cell


def device_case(name, cells, sdf_cells, located, call_args='', extra_cells=(), args=()):
    """cells: the instances in the top; sdf_cells: (celltype, instance,
    blocks) of the file; located: for each, the reference targets."""
    sdf = Sdf('t.sdf')
    for celltype, instance, blocks in sdf_cells:
        sdf.cells.append(sdf.cell(celltype, instance, blocks))
    modules = ['cg', 'ch', 'ca', 'cs', 'cv']
    instances = [f'{CELLS[m]["module"]} {i}{CELLS[m]["ports"]};' for m, i in cells]
    call = f'$sdf_annotate("t.sdf", , , "out.log"{call_args})'
    return case(name, modules, instances, call, sdf, located, args=args)


def devices():
    """DEVICE: gate cells by each primitive kind, value counts, empty values,
    INCREMENT, triples, pulse limits; module cells through ports, bits, no
    port, an instance or gate below, a port below, nesting; paths; warnings
    and the error of a gate's cell type."""
    d = delval
    one = [('cg', 'u')]
    both = [('cg', 'u'), ('ch', 'h')]

    def gate_cell(key, items, block='ABSOLUTE', primitive=None, gates_of=None):
        gates, _ = cg_model('top.u')
        g = gates[key]
        return ([(primitive or g.primitive, f'u.{key}', [(block, items)])],
                [[reference.GateCell(g)]])

    rows = {
        'one': ('b1', [device(d('2'))]),
        'two': ('g1', [device(d('5'), d('6'))]),
        'three': ('t1', [device(d('1'), d('2'), d('3'))]),
        'more': ('t1', [device(d('1'), d('2'), d('3'), d('4'), d('5'), d('6'))]),
        'empty_first': ('g1', [device(d(None), d('7'))]),
        'empty_second': ('g1', [device(d('4'), d(None))]),
        'negative': ('g1', [device(d('-1'))]),
        'limits': ('g1', [device(d('2', '1', '1'))]),
        'mos': ('m1', [device(d('1'), d('2'), d('3'))]),
        'udp': ('u1', [device(d('4'), d('5'))]),
        'tranif': ('x2', [device(d('1'), d('2'))]),
        'too_large': ('g1', [device(d('20000000000000000'))]),
        'three_mixed': ('t1', [device(d(None), d('1'), d('-9'))]),
        'port_warning': ('b1', [device(d('1'), port='y')]),
        'iopath_warning': ('b1', [iopath('a', 'y', d('1'))]),
    }
    for name, (key, items) in rows.items():
        sdf_cells, located = gate_cell(key, items)
        yield device_case(f'device_gate_{name}', one, sdf_cells, located)
    sdf_cells, located = gate_cell('g1', [device(d('1'), d('-5'), increment=True)], 'INCREMENT')
    yield device_case('device_gate_increment', one, sdf_cells, located)
    sdf_cells, located = gate_cell('b1', [tcheck('SETUP', [tport('a'), tport('b', 'posedge')],
                                                 '1')], 'TIMINGCHECK')
    yield device_case('device_gate_check_warning', one, sdf_cells, located)
    sdf_cells, located = gate_cell('b1', [('x', '1')], 'LABEL')
    yield device_case('device_gate_label', one, sdf_cells, located)
    # A triple whose member mtm_spec chooses.
    gates, _ = cg_model('top.u')
    sdf = Sdf('t.sdf')
    sdf.cells.append(sdf.cell('buf', 'u.b1', [('ABSOLUTE', [device(d(('1', '2', '3')))])]))
    yield case('device_gate_triple', ['cg', 'ch', 'ca', 'cs'], ['cg u' + GATES['ports'] + ';'],
               '$sdf_annotate("t.sdf", , , "out.log", "MAXIMUM")', sdf,
               [[reference.GateCell(gates['b1'])]], reference.Options(member=2))
    # Every `and` at or below the scope.
    u, _ = cg_model('top.u')
    h, _ = cg_model('top.h.i', ('top.h', {'y': 'y2', 'z': 'z2'}))
    yield device_case('device_gate_all', both, [('and', '*', [('ABSOLUTE', [device(d('3'))])])],
                      [[reference.GateCell(u['g1']), reference.GateCell(h['g1'])]])
    # An element of an array of gates, by its index in escaped brackets.
    element = reference.Gate('top.w.ba[1]', 'buf', [1000, 1000, 1000], -12, GLOBAL,
                             [('top.w', 'q', 1, 1)])
    yield device_case('device_gate_array', [('ca', 'w')],
                      [('buf', 'w.ba\\[1\\]', [('ABSOLUTE', [device(d('3'))])])],
                      [[reference.GateCell(element)]])
    # Module cells: the gates that drive the port, its bits, or any output.
    module_rows = {
        'port': [device(d('5'), port='y')],
        'bit': [device(d('5'), port='z', bits=(0,))],
        'vector': [device(d('6'), port='z')],
        'all': [device(d('7'))],
        'gate_below': [device(d('4'), port='b1')],
        'no_match': [device(d('1'), port='n1')],
    }
    for name, items in module_rows.items():
        _, cell = cg_model('top.u')
        yield device_case(f'device_cell_{name}', one, [('cg', 'u', [('ABSOLUTE', items)])],
                          [[cell]])
    nested_rows = {
        'port': ([device(d('5'), port='y2')], None),
        'all': ([device(d('5'))], None),
        'instance': ([device(d('5'), port='i')], None),
        'path': ([device(d('5'), port='y', path='i')], 'inner'),
        'no_instance': ([device(d('5'), port='y', path='j')], None),
        'gate_path': ([device(d('5'), port='y', path='i.g1')], None),
    }
    for name, (items, target) in nested_rows.items():
        _, inner = cg_model('top.h.i', ('top.h', {'y': 'y2', 'z': 'z2'}))
        outer = reference.Cell('top.h', [], -12, GLOBAL, gates=inner.gates,
                               below={'i': inner, 'i.g1': reference.GateCell(inner.gates[1])})
        yield device_case(f'device_nested_{name}', both, [('ch', 'h', [('ABSOLUTE', items)])],
                          [[outer]])
    # Module paths: DEVICE gives their delays as IOPATH would.
    for name, items, block in [('port', [device(d('2'), port='y')], 'ABSOLUTE'),
                               ('all', [device(d('2'), d('3'))], 'ABSOLUTE'),
                               ('increment', [device(d('1'), port='y', increment=True)],
                                'INCREMENT')]:
        yield device_case(f'device_paths_{name}', [('cs', 'p')],
                          [('cs', 'p', [(block, items)])], [[scalar_cell('top.p')]])
    yield device_case('device_paths_bit', [('cv', 'p')],
                      [('cv', 'p', [('ABSOLUTE', [device(d('2'), port='y', bits=(1,))])])],
                      [[vector_cell('top.p')]])
    # The error of a gate's cell type, at its cell.
    source = ('`timescale 1ns/1ps\n' + GATES['text'] +
              top([f'cg u{GATES["ports"]};'], '$sdf_annotate("t.sdf")'))
    text = ('(DELAYFILE (SDFVERSION "3.0")\n «(CELL (CELLTYPE "or") (INSTANCE u.b1)\n'
            '  (DELAY (ABSOLUTE (DEVICE (1))))))\n')
    before = text[:text.index('«')]
    at = (before.count('\n') + 1, len(before) - (before.rfind('\n') + 1) + 1)
    yield {'name': 'device_error_celltype', 'source': source,
           'sdf': {'t.sdf': text.replace('«', '')}, 'args': [], 'expected_exit': 2,
           'expected_stdout': [],
           'expected_stderr': [f't.sdf:{at[0]}:{at[1]}: error: CELLTYPE "or" differs from the '
                               'primitive of top.u.b1, "buf" (IEEE 1497-2001 5.3.2) [top @ 0ps]'],
           'log': None, 'expected_log': None}


def run_case(name, modules, body, sdf_text, expected):
    """A run whose output the annotated gate delays decide."""
    source = '`timescale 1ns/1ns\n' + modules + 'module top;\n' + body + 'endmodule\n'
    return {'name': name, 'source': source, 'sdf': {'t.sdf': sdf_text}, 'args': [],
            'expected_exit': 0, 'expected_stdout': expected, 'expected_stderr': [],
            'log': None, 'expected_log': None}


def sdf_of(*cells):
    lines = ['(DELAYFILE (SDFVERSION "3.0") (TIMESCALE 1ns)']
    for celltype, instance, block, items in cells:
        lines.append(f' (CELL (CELLTYPE "{celltype}") (INSTANCE {instance}) '
                     f'(DELAY ({block} {" ".join(items)})))')
    return '\n'.join(lines + [')']) + '\n'


def device_runs():
    """DEVICE in runs: a chain of gates whose output times the annotated
    delays give (rise and fall by the transition, Table 28-9); a gate written
    without a delay takes effect at once until annotated, and an annotated 0
    as a written #0 does (SCHEDULER_SPEC 12); a change already scheduled
    keeps its time; INCREMENT during the run."""
    chain = ('module cr(input a, output y);\n  wire n;\n  buf b1(n, a);\n  not n1(y, n);\n'
             'endmodule\n')
    rise_b, fall_b, rise_n, fall_n = 2, 3, 6, 7
    stimulus = [(10, 1), (30, 0), (60, 1), (90, 0)]
    expected = ['0 1']
    for time, v in stimulus:
        # a rising input rises n after b1's rise, then y falls after n1's fall.
        expected.append(f'{time + rise_b + fall_n} 0' if v else f'{time + fall_b + rise_n} 1')
    script = ''.join(f'    #{time - before} a = {v};\n' for (before, _), (time, v) in
                     zip([(1, None)] + stimulus, stimulus))
    yield run_case(
        'device_run_chain', chain,
        '  reg a = 0;\n  wire y;\n  cr u(a, y);\n  always @(y) $display("%0t %b", $time, y);\n'
        '  initial begin\n    #1 $sdf_annotate("t.sdf");\n' + script + '  end\n',
        sdf_of(('buf', 'u.b1', 'ABSOLUTE', [f'(DEVICE ({rise_b}) ({fall_b}))']),
               ('cr', 'u', 'ABSOLUTE', [f'(DEVICE y ({rise_n}) ({fall_n}))'])),
        expected)
    yield run_case(
        'device_run_zero', 'module cz(input a, output y);\n  buf b1(y, a);\nendmodule\n',
        '  reg a = 0;\n  wire y;\n  cz u(a, y);\n  initial begin\n'
        '    #1 a = 1;\n    #0 $display("before %b", y);\n    $sdf_annotate("t.sdf");\n'
        '    #1 a = 0;\n    #0 $display("after %b", y);\n    #1 $display("later %b", y);\n'
        '  end\n',
        sdf_of(('buf', 'u.b1', 'ABSOLUTE', ['(DEVICE (0))'])),
        ['before 1', 'after 1', 'later 0'])
    yield run_case(
        'device_run_pending', 'module cp(input a, output y);\n  buf #10 b1(y, a);\nendmodule\n',
        '  reg a = 0;\n  wire y;\n  cp u(a, y);\n  always @(y) $display("%0t %b", $time, y);\n'
        '  initial begin\n    #1 a = 1;\n    #4 $sdf_annotate("t.sdf");\n    #15 a = 0;\n'
        '  end\n',
        sdf_of(('buf', 'u.b1', 'ABSOLUTE', ['(DEVICE (2))'])),
        ['11 1', '22 0'])
    yield run_case(
        'device_run_increment', 'module ci(input a, output y);\n  not #(3, 4) n1(y, a);\n'
        'endmodule\n',
        '  reg a = 0;\n  wire y;\n  ci u(a, y);\n  always @(y) $display("%0t %b", $time, y);\n'
        '  initial begin\n    #5 $sdf_annotate("t.sdf");\n    #5 a = 1;\n    #10 a = 0;\n'
        '  end\n',
        sdf_of(('ci', 'u', 'INCREMENT', ['(DEVICE y (1) (2))'])),
        ['3 1', '16 0', '24 1'])
    # Each kind of gate with a written delay takes the annotated one: a MOS
    # switch, a UDP, a bufif and a tranif (its first two delays turn it on
    # and off). The written delays differ so that the changes of one time
    # come one at a time.
    yield run_case(
        'device_run_kinds',
        'primitive ub(output o, input a);\n  table 0 : 0; 1 : 1; endtable\nendprimitive\n'
        'module ck(input a, input en, output y1, output y2, output y3, output y4);\n'
        "  wire n = a;\n  nmos #5 m1(y1, a, 1'b1);\n  ub #6 u1(y2, a);\n"
        "  bufif1 #7 t1(y3, a, 1'b1);\n  tranif1 #(8, 9) x1(n, y4, en);\nendmodule\n",
        '  reg a = 0, en = 0;\n  wire y1, y2, y3, y4;\n  ck u(a, en, y1, y2, y3, y4);\n'
        '  always @(y1) $display("%0t y1 %b", $time, y1);\n'
        '  always @(y2) $display("%0t y2 %b", $time, y2);\n'
        '  always @(y3) $display("%0t y3 %b", $time, y3);\n'
        '  always @(y4) $display("%0t y4 %b", $time, y4);\n'
        '  initial begin\n    #1 $sdf_annotate("t.sdf");\n    #9 a = 1;\n    #10 en = 1;\n'
        '    #10 en = 0;\n    #10 a = 0;\n  end\n',
        sdf_of(('nmos', 'u.m1', 'ABSOLUTE', ['(DEVICE (2))']),
               ('ub', 'u.u1', 'ABSOLUTE', ['(DEVICE (3))']),
               ('bufif1', 'u.t1', 'ABSOLUTE', ['(DEVICE (4))']),
               ('tranif1', 'u.x1', 'ABSOLUTE', ['(DEVICE (1) (2))'])),
        ['5 y1 0', '6 y2 0', '7 y3 0', '12 y1 1', '13 y2 1', '14 y3 1', '21 y4 1', '32 y4 z',
         '42 y1 0', '43 y2 0', '44 y3 0'])


# Designs whose gates SDF never annotates: the call that is never made
# gives each gate a table, and the output stays that of the design without
# it (SIR_SPEC.md, gate-delay rows), in the regions of its changes too, and
# with the delays as written: in the time unit of the gate's module, from a
# parameter, past the largest time (a run-time error), or not a constant
# (not supported, as without the call). Each is the design without its last
# `endmodule`; the call goes at the end, so the lines keep their numbers.
UNITS = (
    '`timescale 10ps/10ps\nmodule top;\n  child u();\n'
    '  function void report(string what);\n    $display("%s at %0d", what, $time);\n'
    '  endfunction\nendmodule\n`timescale 1ns/10ps\nmodule child;\n  reg a = 0;\n'
    '  wire w0, w1, w2;\n  parameter real D = 0.135;\n  buf #(0.125) g0(w0, a);\n'
    '  not #(D, 0.144) g1(w1, a);\n  bufif1 #(1, 2, 0.155) g2(w2, a, a);\n'
    '  initial #10 a = 1;\n  initial #20 a = 0;\n'
    '  always @(w0) top.report($sformatf("w0 %b", w0));\n'
    '  always @(w1) top.report($sformatf("w1 %b", w1));\n'
    '  always @(w2) top.report($sformatf("w2 %b", w2));\n')
PLAIN = {
    'units': (UNITS, 0),
    'past_largest': (
        '`timescale 1s/1fs\nmodule top;\n  reg a = 0;\n  wire w;\n  buf #(18447) g(w, a);\n'
        '  initial #0 a = 1;\n  final $display("final w=%b", w);\n', 2),
    'not_constant': (
        '`timescale 1ns/1ns\nmodule top;\n  reg a = 0;\n  integer d = 2;\n  wire y;\n'
        '  buf #(d) g(y, a);\n  initial #5 $display("%b", y);\n', 2),
    'regions': (
        'module top;\n  reg a = 0, b = 0, en = 0;\n  wire y, n, w, v;\n  wire [1:0] z;\n'
        '  buf b1(n, a);\n  and g1(y, n, b);\n  not (w, a);\n  bufif1 t1(z[1], a, en);\n'
        '  nmos m1(z[0], b, en);\n  uand u1(v, a, b);\n'
        '  always @(y or z or v) $display("chg %0t %b %b %b", $time, y, z, v);\n'
        '  initial begin\n    #1 a = 1;\n    b = 1;\n'
        '    #0 $display("%0t %b %b %b %b", $time, y, n, w, z);\n'
        '    #1 en = 1;\n    #0 $display("%0t %b", $time, z);\n'
        '    #1 a = 0;\n    $display("%0t %b %b", $time, n, w);\n'
        '    #0 $display("%0t %b %b", $time, n, w);\n  end\n'),
    'strengths': (
        'module top;\n  reg a = 0, b = 1, c = 0;\n  wire w, k;\n'
        '  tri1 t;\n  trireg r;\n  wire s, m;\n'
        '  and (strong0, weak1) g1(w, a, b);\n  or (weak0, strong1) g2(w, b, c);\n'
        '  pullup(t);\n  bufif0 (t, a, b);\n  nmos n1(r, a, b);\n  tranif1 x1(s, m, c);\n'
        '  buf (m, b);\n  rnmos n2(k, b, c);\n  pulldown (weak0) (k);\n'
        '  initial begin\n    #1 $display("%0t %v %v %v %v %v", $time, w, t, r, s, k);\n'
        '    c = 1;\n    #0 $display("%0t %v %v %v", $time, w, s, k);\n'
        '    #1 b = 0;\n    #1 $display("%0t %v %v %v %v %v", $time, w, t, r, s, k);\n'
        '  end\n'),
    'sequential': (
        'primitive ff(output reg q, input c, input d);\n  initial q = 1;\n  table\n'
        '    r 0 : ? : 0;\n    r 1 : ? : 1;\n    f ? : ? : -;\n    ? * : ? : -;\n  endtable\n'
        'endprimitive\n'
        'module top;\n  reg c = 0, d = 0;\n  wire q, p;\n  wire [3:0] o;\n  reg [3:0] i = 0;\n'
        '  ff f1(q, c, d);\n  ff #(2, 3) f2(p, c, d);\n  not ga[3:0] (o, i);\n'
        '  always @(q or p or o) $display("%0t %b %b %b", $time, q, p, o);\n'
        '  initial begin\n    #1 d = 1;\n    #1 c = 1;\n    #0 $display("now %b %b", q, p);\n'
        '    #5 i = 4\'b1010;\n    #0 $display("o %b", o);\n  end\n'),
}


def plain_runs():
    for name, entry in PLAIN.items():
        text, exit_ = entry if isinstance(entry, tuple) else (entry, 0)
        if not text.startswith('`timescale'):
            text = '`timescale 1ns/1ns\n' + ('' if 'uand' not in text else
                                             GATES['text'][:GATES['text'].index('module')]) + text
        yield {'name': f'device_plain_{name}',
               'source': text + '  initial if (0) $sdf_annotate("t.sdf");\nendmodule\n',
               'plain': text + 'endmodule\n', 'plain_exit': exit_, 'sdf': {}, 'args': [],
               'log': None, 'expected_log': None}


# Load points (step 4; the proposal's section 8, IEEE 1800-2023 32.4.4):
# in a design that calls $sdf_annotate, each bit of an input port between
# nets with no driver inside is a load point, whose delays PORT, NETDELAY
# and INTERCONNECT write as a path row's. The axes: the item and its
# values; the selection (a port, its bits, a net, a source on the net or
# not); the hierarchy (an item to a load point reaching those inside it, the
# order of writes, INCREMENT on a delay from outside); the bits of vector ports by their declared ranges; the
# connection's spelling; generate blocks; the kind of the net outside; force
# outside and inside; ports that are no load point; the time unit of the
# load's module. Each run prints with $monitor, which shows each time step's
# final values once, so changes at one time come in no order of their own;
# the expected lines come from sdf_reference.apply_loads and
# module_path_reference.run, the forces laid over them by hand.
LD = 'module ld(input a);\nendmodule\n'
LN = 'module ln(input a);\n  ld c(a);\nendmodule\n'
L3 = 'module l3(input a);\n  ln k(a);\nendmodule\n'
DR = "module dr(input r, input e, output y);\n  assign y = e ? r : 1'bz;\nendmodule\n"
# A source whose port is inout, as a net with a driver in the top makes an
# output port (6.5, 23.3.3.7).
DB = "module db(input r, input e, inout y);\n  assign y = e ? r : 1'bz;\nendmodule\n"
WAVE = [(10, '1'), (20, '0'), (30, 'z'), (40, '1'), (50, 'z'), (60, '0'), (70, 'x'), (80, '1'),
        (90, '0')]
PULSES = [(10, '1'), (30, '0'), (31, '1'), (50, '0'), (53, '1'), (70, '0'), (75, '1'), (90, '0')]
VECTOR_WAVE = [(10, '1111'), (20, '0101'), (30, '0000'), (40, '1010'), (50, 'xxxx'),
               (60, '0110')]


def load_item(kind, port, *values, source=None, increment=False):
    """A PORT, NETDELAY or INTERCONNECT item as data and as text."""
    text = f'{kind} ' + (f'{source} ' if source else '') + port
    return {'kind': kind, 'values': list(values), 'increment': increment,
            'body': f'({text} ' + ' '.join(v['text'] for v in values) + ')', 'text': text}


class Root:
    """A net outside the load points, its kind and its values: from the
    registers <name>_r and <name>_e, z when the enable is 0."""

    def __init__(self, name, wave, width=1, kind='wire', initial=None, driver=None,
                 module='dr'):
        self.name, self.wave, self.width, self.kind = name, wave, width, kind
        # An instance of `module` (dr, or one around it) that drives it, in
        # place of an assign.
        self.driver, self.module = driver, module
        self.initial = initial or '0' * width
        # The kind of a net inside a port that is one net with it and gives
        # it its kind (23.3.3.7).
        self.inside = None
        self.forces = []  # (start, end, value): force <name> = value

    def declaration(self):
        w = self.width
        vector = f'[{w - 1}:0] ' if w > 1 else ''
        return (f"  reg {vector}{self.name}_r = {w}'b{self.initial};\n  reg {self.name}_e = 1;\n"
                f'  {self.kind} {vector}{self.name};\n' +
                (f'  {self.module} {self.driver}({self.name}_r, {self.name}_e, {self.name});\n'
                 if self.driver else
                 f"  assign {self.name} = {self.name}_e ? {self.name}_r : {w}'b{'z' * w};\n"))

    def script(self):
        """The statements, at the wave's times."""
        events = [(t, f"{self.name}_e = 0;") if set(v) == {'z'} else
                  (t, f"{self.name}_r = {self.width}'b{v}; {self.name}_e = 1;")
                  for t, v in self.wave]
        for start, end, v in self.forces:
            events += [(start, f"force {self.name} = {self.width}'b{v};"),
                       (end, f'release {self.name};')]
        return events

    def bit(self, k):
        """The resolved values of bit k from the least significant, as
        [(time, value)] from time 0, the forces laid over them."""
        held = self.initial[-1 - k]
        out = [(0, held)]
        for t, v in self.wave:
            v = v[-1 - k]
            if v == 'z':
                v = {'tri1': '1', 'tri0': '0', 'trireg': out[-1][1]}.get(
                    self.inside or self.kind, 'z')
            out.append((t, v))
        for start, end, v in self.forces:
            out = overlay(out, start, end, v[-1 - k])
        return out


def resolve(values):
    """Strong values on a wire (6.6.1, Table 6-2): z adds nothing, two different
    values give x."""
    driven = {v for v in values if v != 'z'}
    return 'z' if not driven else driven.pop() if len(driven) == 1 else 'x'


def resolve_waves(waves):
    times = sorted({t for wave in waves for t, _ in wave})
    return [(t, resolve([value_at(w, t) for w in waves])) for t in times]


class Sources:
    """Step 5: a wire n with several sources (32.4.4), each an instance of
    dr with its own wave, and, if `rest` is given, an assign in the top
    with that wave, behind no source port. Each starts as z."""

    def __init__(self, name, drivers, rest=None, module='db', extra='', pull=None, width=1,
                 at=None, lag=0):
        self.name, self.drivers, self.rest, self.module = name, drivers, rest, module
        self.extra = extra  # more lines in the top
        # A pullup (pull '1') or pulldown in the top in place of the assign:
        # weaker than the drivers, behind no source port as the assign is.
        self.pull = pull
        # P6 M8 step 2: a vector net whose bit `at` ('[1]') the drivers and
        # the assign drive, its other bits z; lag: the delay of the paths
        # in `module` from each input to y, which start it at x.
        self.width, self.kind = width, 'wire'
        self.at, self.lag = at, lag
        self.forces = []  # (start, end, value): force <name> = value

    def declaration(self):
        vector = f'[{self.width - 1}:0] ' if self.width > 1 else ''
        target = self.name + (self.at or '')
        text = f'  wire {vector}{self.name};\n' + self.extra
        for instance, _, *module in self.drivers:
            text += (f'  reg {instance}_r = 0;\n  reg {instance}_e = 0;\n'
                     f'  {module[0] if module else self.module} '
                     f'{instance}({instance}_r, {instance}_e, {target});\n')
        if self.rest is not None:
            text += (f'  reg {self.name}_r = 0;\n  reg {self.name}_e = 0;\n'
                     f"  assign {target} = {self.name}_e ? {self.name}_r : 1'bz;\n")
        if self.pull is not None:
            text += f"  {'pullup' if self.pull == '1' else 'pulldown'} ({self.name});\n"
        return text

    def script(self):
        events = []
        waves = [(instance, wave) for instance, wave, *_ in self.drivers]
        waves += [(self.name, self.rest)] if self.rest is not None else []
        for prefix, wave in waves:
            events += [(t, f'{prefix}_e = 0;') if v == 'z' else
                       (t, f"{prefix}_r = 1'b{v}; {prefix}_e = 1;") for t, v in wave]
        for start, end, v in self.forces:
            events += [(start, f"force {self.name} = 1'b{v};"), (end, f'release {self.name};')]
        return events

    def group(self, source):
        """The wave of one row's drivers: 'top.<instance>.y...' or 'rest',
        the forces laid over it."""
        if source == 'rest':
            wave = [(0, self.pull)] if self.pull is not None else self.rest
            out = [(0, 'z')] + list(wave)
        else:
            instance = source.split('.')[1]
            out = self.driven({i: wave for i, wave, *_ in self.drivers}[instance])
        for start, end, v in self.forces:
            out = overlay(out, start, end, v)
        return out

    def driven(self, wave):
        """A driver's wave on the net, after the paths of its module."""
        if not self.lag:
            return [(0, 'z')] + list(wave)
        return [(0, 'x'), (self.lag, 'z')] + [(t + self.lag, v) for t, v in wave]

    def bit(self, k):
        if k != (0 if self.at is None else int(self.at[1:-1])):
            return [(0, 'z')]
        waves = [self.driven(wave) for _, wave, *_ in self.drivers]
        if self.rest is not None:
            waves.append([(0, 'z')] + list(self.rest))
        out = self.weak(resolve_waves(waves), [(0, self.pull or 'z')])
        for start, end, v in self.forces:
            out = overlay(out, start, end, v)
        return out

    @staticmethod
    def weak(strong, pulled):
        """A wave of strong drivers over a wave of the pull, which shows
        where they are z (28.12)."""
        times = sorted({t for t, _ in strong} | {t for t, _ in pulled})
        return [(t, value_at(pulled, t) if value_at(strong, t) == 'z' else value_at(strong, t))
                for t in times]

    def rows(self, waves, rows):
        """The load's value from its rows' delayed waves."""
        strong = [w for w, row in zip(waves, rows) if row.source != 'rest' or self.pull is None]
        pulled = [w for w, row in zip(waves, rows) if row.source == 'rest' and self.pull]
        out = resolve_waves(strong)
        return self.weak(out, pulled[0]) if pulled else out


def value_at(wave, t):
    v = wave[0][1]
    for time, x in wave:
        if time <= t:
            v = x
    return v


def overlay(wave, start, end, v):
    """A wave with the value v from start until end (a force)."""
    times = sorted({t for t, _ in wave} | {start, end})
    return [(t, v if start <= t < end else value_at(wave, t)) for t in times]


def delayed(root_bit, snaps):
    """The values at a load point of a root's bit: snaps are (time, Load
    state) of each call that changes its values."""
    zero = {'source': 's', 'edge': 'any', 'delays': {t: 0 for t in reference.ORDER}}
    writes = [(time, 0, {'source': 's', 'edge': 'any', 'delays': delays, 'pulse': pulse})
              for time, delays, pulse in snaps]
    out = paths_reference.run({'s': root_bit[0][1]}, [(t, 's', v) for t, v in root_bit[1:]],
                              lambda v: v['s'], [zero], writes=writes)
    # A bit that starts at x publishes nothing at time 0: it is x then.
    return out if out and out[0][0] == 0 else [(0, root_bit[0][1])] + out


def monitor_lines(signals):
    """The lines of $monitor("%0t %b ...") over signals, each a list of
    waves from its most significant bit."""
    times = sorted({t for bits in signals for wave in bits for t, _ in wave})
    lines, last = [], None
    for t in times:
        values = ' '.join(''.join(value_at(w, t) for w in bits) for bits in signals)
        if values != last:
            lines.append(f'{t} {values}')
            last = values
    return lines


def load_run(name, modules, instances, roots, calls, loads, monitored, *,
             timescale='`timescale 1ns/1ns\n', args=(), error=None, force_inside=(),
             uwire_ports=()):
    """One run. Times are in the top's unit, which is its precision.
    calls: (time, [(celltype, instance, [(block, [(item, what)])])]): each
    call's file; `what` is the list of Loads the item writes, in the
    design's order, a warning, or (warning, Loads) for an item that warns
    and writes. loads: every Load of the design, in the design's order.
    monitored: (expression, [bits from the most significant]), each bit
    ('root', Root, k), ('load', Load, Root, k), or ('rows', [Load], Sources,
    k), the rows of a bit whose sources are apart, each delaying its own
    drivers, resolved on the load. error: (item, text) of an
    item that ends the run (exit 2) before anything is annotated.
    force_inside: (start, end, expression, value) of a force on a load's net
    inside, laid over that expression's values. uwire_ports: (instance,
    connection, port) of each port between a uwire and a net that are not
    merged, which warns as the design is compiled (23.3.3.6, SIR_SPEC.md
    3.5, #167)."""
    snaps = {id(load): [] for load in loads}
    files, log, stderr = {}, [], []
    options = reference.Options()
    for c, (time, cells) in enumerate(calls):
        sdf = Sdf('t.sdf' if c == 0 else f't{c}.sdf', timescale='1ns')
        before = {id(load): (dict(load.delays), dict(load.limits)) for load in loads}
        lines = []
        for celltype, instance, blocks in cells:
            _, placed = sdf.cell(celltype, instance,
                                 [(block, [item for item, _ in items]) for block, items in blocks])
            whats = [what for _, items in blocks for _, what in items]
            for (at, item), what in zip(placed, whats):
                prefix = f'{sdf.name}:{at[0]}:{at[1]}: '
                if error is not None:
                    if item is error[0]:
                        stderr.append(f'{prefix}error: {error[1]} [top @ {time}ns]')
                    continue
                warned, written = [], []
                if isinstance(what, str):
                    warned = [what]
                else:
                    if isinstance(what, tuple):
                        warned, what = [what[0]], what[1]
                    written, more = reference.apply_loads(loads, what, item, options, -9)
                    warned += more
                for text in warned:
                    lines.append(prefix + 'warning: ' + text)
                    stderr.append(f'{prefix}warning: {text} [top @ {time}ns]')
                lines += [prefix + line for line in written]
        for load in loads:
            if (load.delays, load.limits) != before[id(load)]:
                snaps[id(load)].append((time, dict(load.delays), load.pulse()))
        files[sdf.name] = sdf.text()
        if c == 0:
            log = lines
    signals = []
    for expression, bits in monitored:
        waves = []
        for bit in bits:
            if bit[0] == 'root':
                wave = bit[1].bit(bit[2])
            elif bit[0] == 'rows':
                wave = bit[2].rows([delayed(bit[2].group(row.source), snaps[id(row)])
                                    for row in bit[1]], bit[1])
            else:
                wave = delayed(bit[2].bit(bit[3]), snaps[id(bit[1])])
            for start, end, target, v in force_inside:
                if target == expression:
                    wave = overlay(wave, start, end, v)
            waves.append(wave)
        signals.append(waves)
    expected = monitor_lines(signals)
    if error is not None:
        expected = [line for line in expected if int(line.split()[0]) < calls[0][0]]
    source = timescale + modules + 'module top;\n'
    source += ''.join(root.declaration() for root in roots)
    source += ''.join(f'  {line}\n' for line in instances)
    fmt = ' '.join(['%0t'] + ['%b'] * len(monitored))
    source += (f'  initial $monitor("{fmt}", $time, ' + ', '.join(e for e, _ in monitored) +
               ');\n  initial begin\n')
    at = 0
    for c, (time, _) in enumerate(calls):
        call = '$sdf_annotate("t.sdf", , , "out.log")' if c == 0 else \
            f'$sdf_annotate("t{c}.sdf")'
        source += f'    #{time - at} {call};\n'
        at = time
    source += '  end\n  initial begin\n'
    events = [e for root in roots for e in root.script()]
    events += [(start, f"force {e} = 1'b{v};") for start, _, e, v in force_inside]
    events += [(end, f'release {e};') for _, end, e, _ in force_inside]
    at = 0
    for time, statement in sorted(events, key=lambda e: e[0]):
        source += f'    #{time - at} {statement}\n'
        at = time
    source += '  end\nendmodule\n'
    for instance, connection, port in uwire_ports:
        lines = source.splitlines()
        row = next(k for k, line in enumerate(lines) if line.strip() == instance)
        column = lines[row].index(connection) + 1
        stderr.insert(0, f"top.sv:{row + 1}:{column}: warning: the nets of port '{port}' are not "
                      "merged into one net, and one is a uwire (IEEE 1800-2023 23.3.3.6) "
                      "[kirima-uwire-not-merged]")
    return {'name': 'load_' + name, 'source': source, 'sdf': files, 'args': list(args),
            'expected_exit': 0 if error is None else 2, 'expected_stdout': expected,
            'expected_stderr': stderr, 'log': None if error is not None else 'out.log',
            'expected_log': None if error is not None else log}


def load_runs():
    d = delval
    Load = reference.Load
    ns = -9

    def port(*values, increment=False):
        return load_item('PORT', 'a', *values, increment=increment)

    def single(name, items, wave=WAVE, args=(), percent=(100, 100)):
        n = Root('n', wave)
        u = Load('top.u.a', ns, ns, percent=percent)
        return load_run(name, LD, ['ld u(n);'], [n],
                        [(1, [('ld', 'u', [(block, [(item, [u])]) for block, item in items])])],
                        [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])], args=args)

    # The values of one item, by count, empty, with limits (section 5).
    for name, values in [('one', [d('3')]), ('two', [d('3'), d('5')]),
                         ('three', [d('3'), d('5'), d('7')]),
                         ('six', [d(str(k)) for k in range(1, 7)]),
                         ('twelve', [d(str(k)) for k in range(1, 13)]),
                         ('empty', [d(None), d('5')])]:
        yield single('values_' + name, [('ABSOLUTE', port(*values))])
    yield single('limits', [('ABSOLUTE', port(d('6', '2', '4')))], wave=PULSES)
    yield single('percent', [('ABSOLUTE', port(d('6')))], wave=PULSES,
                 args=['--pulse-reject=25', '--pulse-error=75'], percent=(25, 75))
    yield single('increment', [('ABSOLUTE', port(d('3'), d('4'))),
                               ('INCREMENT', port(d('2'), increment=True))])
    # INCREMENT later in the run: a change already scheduled keeps its time.
    n = Root('n', [(10, '1'), (20, '0'), (34, '1'), (50, '0')])
    u = Load('top.u.a', ns, ns)
    yield load_run('increment_later', LD, ['ld u(n);'], [n],
                   [(1, [('ld', 'u', [('ABSOLUTE', [(port(d('3'), d('4')), [u])])])]),
                    (35, [('ld', 'u', [('INCREMENT', [(port(d('2'), increment=True), [u])])])])],
                   [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])])

    # The selection: NETDELAY by port and by net, INTERCONNECT from a source
    # on the net, off it, not found, and from an enclosing load port.
    n = Root('n', WAVE)
    u = Load('top.u.a', ns, ns)
    yield load_run('netdelay_port', LD, ['ld u(n);'], [n],
                   [(1, [('ld', 'u', [('ABSOLUTE', [(load_item('NETDELAY', 'a', d('3')), [u])])])])],
                   [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])])
    n = Root('n', WAVE)
    u, wa = Load('top.u.a', ns, ns), Load('top.w.a', ns, ns)
    wca = Load('top.w.c.a', ns, ns, parent=wa)
    yield load_run('netdelay_net', LD + LN, ['ld u(n);', 'ln w(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [(load_item('NETDELAY', 'n', d('3'), d('4')),
                                                     [u, wa, wca])])])])],
                   [u, wa, wca], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)]),
                                  ('w.a', [('load', wa, n, 0)]), ('w.c.a', [('load', wca, n, 0)])])
    for name, source, warned in [('on_net', 'd.y', False), ('off_net', 'd.r', True),
                                 ('not_found', 'x.y', True)]:
        n = Root('n', WAVE, driver='d')
        u = Load('top.u.a', ns, ns)
        item = load_item('INTERCONNECT', 'u.a', d('3'), d('4'), source=source)
        what = (reference.source_off_net(item), [u]) if warned else [u]
        yield load_run('interconnect_' + name, DR + LD, ['ld u(n);'], [n],
                       [(1, [('top', '', [('ABSOLUTE', [(item, what)])])])],
                       [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])])
    n = Root('n', WAVE, driver='d')
    wa = Load('top.w.a', ns, ns)
    wca = Load('top.w.c.a', ns, ns, parent=wa)
    yield load_run('interconnect_enclosing', DR + LD + LN, ['ln w(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (load_item('INTERCONNECT', 'w.c.a', d('2'), source='w.a'), [wca]),
                       (load_item('INTERCONNECT', 'w.a', d('5'), source='d.y'), [wa])])])])],
                   [wa, wca], [('n', [('root', n, 0)]), ('w.a', [('load', wa, n, 0)]),
                               ('w.c.a', [('load', wca, n, 0)])])
    # A source port with another inside it is one source (32.4.4): either
    # names the net's source.
    n = Root('n', WAVE, driver='d', module='dw')
    u = Load('top.u.a', ns, ns)
    yield load_run('interconnect_nested_source',
                   DR + 'module dw(input r, input e, output y);\n  dr i(r, e, y);\nendmodule\n' + LD,
                   ['ld u(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (load_item('INTERCONNECT', 'u.a', d('2'), source='d.i.y'), [u]),
                       (load_item('INTERCONNECT', 'u.a', d('3'), d('4'), source='d.y'), [u])])])])],
                   [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])])
    # A wor net with two sources: their drivers resolve as wor, so they are
    # not apart (step 5), and INTERCONNECT on it is an error before
    # anything is annotated.
    n = Root('n', WAVE, kind='wor', driver='d1')
    u = Load('top.u.a', ns, ns)
    item = load_item('INTERCONNECT', 'u.a', d('3'), source='d1.y')
    yield load_run('interconnect_sources', DR + LD, ["dr d2(1'b0, 1'b0, n);", 'ld u(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [(load_item('PORT', 'u.a', d('1')), [u]),
                                                    (item, [u])])])])],
                   [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])],
                   error=(item, 'unsupported: SDF INTERCONNECT on a net with several sources '
                                'whose drivers are not apart: joined to another net by a switch, '
                                'or of a kind other than wire and tri (not implemented)'))

    # A source port with another inside it is one source on a wor net too.
    n = Root('n', WAVE, kind='wor', driver='d', module='dw')
    u = Load('top.u.a', ns, ns)
    yield load_run('interconnect_nested_source_wor',
                   DR + 'module dw(input r, input e, output y);\n  dr i(r, e, y);\nendmodule\n' + LD,
                   ['ld u(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (load_item('INTERCONNECT', 'u.a', d('3'), source='d.y'), [u])])])])],
                   [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])])
    # Nor are those of a wire joined to another net by a switch.
    n = Sources('n', [('d1', WAVE), ('d2', [])], extra='  wire m;\n  tran t(n, m);\n')
    u = Load('top.u.a', ns, ns)
    item = load_item('INTERCONNECT', 'u.a', d('3'), source='d1.y')
    yield load_run('interconnect_sources_switch', DB + LD, ['ld u(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [(item, [u])])])])],
                   [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])],
                   error=(item, 'unsupported: SDF INTERCONNECT on a net with several sources '
                                'whose drivers are not apart: joined to another net by a switch, '
                                'or of a kind other than wire and tri (not implemented)'))

    # Step 5: a wire with several sources whose drivers are apart. Each bit
    # of a load on it has a row for each source with a driver and one for
    # the drivers behind none; INTERCONNECT writes its source's row, PORT
    # and NETDELAY every row, and the load resolves the rows, each delayed
    # by its own (32.4.4, section 8).
    d1 = [(10, '1'), (30, 'z'), (50, '0'), (70, 'z'), (90, 'x'), (100, 'z')]
    d2 = [(20, '0'), (40, 'z'), (60, '1'), (80, 'z'), (95, '1'), (110, 'z')]
    rest = [(25, '1'), (35, 'z'), (85, '0'), (88, 'z')]

    def rows(load, sources, parents=None):
        return [Load(load, ns, ns, source=s, parent=parents[k] if parents else None)
                for k, s in enumerate(sources)]

    def ic(source, load, *values, increment=False):
        return load_item('INTERCONNECT', load, *values, source=source, increment=increment)

    names = ['top.d1.y', 'top.d2.y', 'rest']
    for name, blocks in [
            ('interconnect', lambda r: [('ABSOLUTE', [(load_item('PORT', 'u.a', d('1')), r),
                                                      (ic('d1.y', 'u.a', d('3')), [r[0]]),
                                                      (ic('d2.y', 'u.a', d('7'), d('4')),
                                                       [r[1]])])]),
            ('port_after', lambda r: [('ABSOLUTE', [(ic('d1.y', 'u.a', d('3')), [r[0]]),
                                                    (ic('d2.y', 'u.a', d('7')), [r[1]]),
                                                    (load_item('PORT', 'u.a', d('2')), r)])]),
            ('increment', lambda r: [('ABSOLUTE', [(load_item('PORT', 'u.a', d('2')), r)]),
                                     ('INCREMENT', [(ic('d2.y', 'u.a', d('3'), increment=True),
                                                     [r[1]])])]),
            ('netdelay', lambda r: [('ABSOLUTE', [(ic('d1.y', 'u.a', d('6')), [r[0]]),
                                                  (load_item('NETDELAY', 'n', d('2')), r)])])]:
        n = Sources('n', [('d1', d1), ('d2', d2)], rest=rest)
        r = rows('top.u.a', names)
        yield load_run('sources_' + name, DB + LD, ['ld u(n);'], [n],
                       [(1, [('top', '', blocks(r))])], r,
                       [('n', [('root', n, 0)]), ('u.a', [('rows', r, n, 0)])])
    # With one source, the drivers behind none still take PORT's delay; a
    # second source with no driver on the net has no row, and its
    # INTERCONNECT warns.
    n = Sources('n', [('d1', d1)], rest=rest)
    r = rows('top.u.a', ['top.d1.y', 'rest'])
    yield load_run('sources_one_rest', DB + LD, ['ld u(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [(load_item('PORT', 'u.a', d('1')), r),
                                                    (ic('d1.y', 'u.a', d('4')), [r[0]])])])])],
                   r, [('n', [('root', n, 0)]), ('u.a', [('rows', r, n, 0)])])
    n = Sources('n', [('d1', d1)])
    r = rows('top.u.a', ['top.d1.y'])
    yield load_run('sources_one_driving', DB + 'module nd(inout y);\nendmodule\n' + LD,
                   ['nd q(n);', 'ld u(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (ic('d1.y', 'u.a', d('4')), r),
                       (ic('q.y', 'u.a', d('5')),
                        f"{ic('q.y', 'u.a', d('5'))['text']}: the source port drives nothing on "
                        "the load's net; not annotated")])])])],
                   r, [('n', [('root', n, 0)]), ('u.a', [('rows', r, n, 0)])])
    # A pull in the top is a driver behind no source port, weaker than the
    # sources (28.10, 28.12).
    n = Sources('n', [('d1', d1), ('d2', d2)], pull='1')
    r = rows('top.u.a', names)
    yield load_run('sources_pull', DB + LD, ['ld u(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [(load_item('PORT', 'u.a', d('1')), r),
                                                    (ic('d1.y', 'u.a', d('3')), [r[0]]),
                                                    (ic('d2.y', 'u.a', d('7')), [r[1]])])])])],
                   r, [('n', [('root', n, 0)]), ('u.a', [('rows', r, n, 0)])])
    # A force on such a net, joined through ports, is not supported
    # (lowerHeldTargets); the kernel's tests show it reaching every row.
    # Inside another load point, each row takes the items to the same
    # source's row outside, in the file's order.
    n = Sources('n', [('d1', d1), ('d2', d2)], rest=rest)
    wa = rows('top.w.a', names)
    wca = rows('top.w.c.a', names, parents=wa)
    yield load_run('sources_nested', DB + LD + LN, ['ln w(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (ic('d1.y', 'w.a', d('3')), [wa[0]]),
                       (ic('d2.y', 'w.c.a', d('5')), [wca[1]]),
                       (ic('d2.y', 'w.a', d('2')), [wa[1]]),
                       (load_item('PORT', 'w.c.a', d('1')), wca)])])])],
                   wa + wca, [('n', [('root', n, 0)]), ('w.a', [('rows', wa, n, 0)]),
                              ('w.c.a', [('rows', wca, n, 0)])])
    # A source port stands for the sources inside it, and one with no
    # driver on the net has no row: INTERCONNECT from it warns.
    n = Sources('n', [('d1', d1), ('d2', d2)], module='dw')
    r = rows('top.u.a', ['top.d1.i.y', 'top.d2.i.y'])
    yield load_run('sources_inside',
                   DR + 'module dw(input r, input e, output y);\n  dr i(r, e, y);\nendmodule\n'
                   + 'module nd(output y);\nendmodule\n' + LD,
                   ['nd q(n);', 'ld u(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (ic('d1.y', 'u.a', d('3')), [r[0]]),
                       (ic('d2.i.y', 'u.a', d('6')), [r[1]]),
                       (ic('q.y', 'u.a', d('9')),
                        f"{ic('q.y', 'u.a', d('9'))['text']}: the source port drives nothing on "
                        "the load's net; not annotated")])])])],
                   r, [('n', [('root', n, 0)]), ('u.a', [('rows', r, n, 0)])])

    # A row's delays count from its own change, not from the net's: d2's
    # 0 at 65 leaves n at 0, which d1 holds, and still reaches the load at
    # 71; d1's z at 70 shows there before it (O17: each source after its
    # own delays). The same, with INCREMENT, for d1's row.
    for name, items in [
            ('held', lambda r: [('ABSOLUTE', [(ic('d2.y', 'u.a', d('6')), [r[1]])])]),
            ('held_increment', lambda r: [
                ('ABSOLUTE', [(load_item('PORT', 'u.a', d('2')), r)]),
                ('INCREMENT', [(ic('d1.y', 'u.a', d('3'), increment=True), [r[0]])])])]:
        n = Sources('n', [('d1', [(50, '0'), (70, 'z'), (120, '1'), (140, 'z')]),
                          ('d2', [(65, '0'), (95, 'z'), (110, '1'), (150, 'z')])])
        r = rows('top.u.a', ['top.d1.y', 'top.d2.y'])
        yield load_run('sources_' + name, DB + LD, ['ld u(n);'], [n],
                       [(1, [('top', '', items(r))])], r,
                       [('n', [('root', n, 0)]), ('u.a', [('rows', r, n, 0)])])
    # P7 (#219, 32.4.4): a source port around the load annotates down the
    # hierarchy: it stands for the sources outside its instance and the
    # drivers behind no source port, which reach the load from above it,
    # not for those inside it. The branch w holds a source k of its own
    # and the load c.
    BD = 'module bd(input r, input e, inout a);\n  db k(r, e, a);\n  ld c(a);\nendmodule\n'
    dw = [(15, '1'), (45, 'z'), (65, '0'), (75, 'z'), (105, '1')]
    down = ['top.d1.y', 'top.d2.y', 'top.w.k.y', 'rest']
    for name, blocks in [
            ('down', lambda r: [('ABSOLUTE', [(ic('w.a', 'w.c.a', d('5')),
                                               [r[0], r[1], r[3]])])]),
            ('down_then_inside', lambda r: [('ABSOLUTE', [
                (ic('w.a', 'w.c.a', d('5')), [r[0], r[1], r[3]]),
                (ic('w.k.y', 'w.c.a', d('2')), [r[2]])])]),
            ('down_increment', lambda r: [
                ('ABSOLUTE', [(load_item('PORT', 'w.c.a', d('1')), r)]),
                ('INCREMENT', [(ic('w.a', 'w.c.a', d('3'), increment=True),
                                [r[0], r[1], r[3]])])])]:
        n = Sources('n', [('d1', d1), ('d2', d2), ('w', dw, 'bd')], rest=rest)
        r = rows('top.w.c.a', down)
        yield load_run('sources_' + name, DB + LD + BD, [], [n],
                       [(1, [('top', '', blocks(r))])], r,
                       [('n', [('root', n, 0)]), ('w.c.a', [('rows', r, n, 0)])])
    # With no source outside, the rows are not apart: the item takes the
    # load's one row.
    n = Sources('n', [('w', dw, 'bd')])
    wca = Load('top.w.c.a', ns, ns)
    yield load_run('sources_down_whole', DB + LD + BD, [], [n],
                   [(1, [('top', '', [('ABSOLUTE', [(ic('w.a', 'w.c.a', d('4')), [wca])])])])],
                   [wca], [('n', [('root', n, 0)]), ('w.c.a', [('load', wca, n, 0)])])
    # P7 (#223, 32.4.4): a source is an output or inout port; an input port
    # not around the load, or a net, is warned and annotated as a PORT.
    for name, source, kind in [('input_source', 'q.a', 'an input port'),
                               ('net_source', 'n', 'a net')]:
        n = Root('n', WAVE, driver='d')
        q, u = Load('top.q.a', ns, ns), Load('top.u.a', ns, ns)
        item = load_item('INTERCONNECT', 'u.a', d('3'), d('4'), source=source)
        yield load_run('interconnect_' + name, DR + LD, ['ld q(n);', 'ld u(n);'], [n],
                       [(1, [('top', '', [('ABSOLUTE', [
                           (item, (reference.source_not_port(item, source, kind), [u]))])])])],
                       [q, u], [('n', [('root', n, 0)]), ('q.a', [('load', q, n, 0)]),
                                ('u.a', [('load', u, n, 0)])])
    # P7 (#221, 32.4.4): an INTERCONNECT whose load is an output or inout
    # port around its source, driven inside, annotates up the hierarchy:
    # the load points above the load or on its net above it take the
    # delay, the outermost of them reaching those inside; the load point
    # below it (w.c) does not, nor do the nets themselves (O17).
    UU = 'module uu(input r, input e, inout o);\n  db k(r, e, o);\n  ld c(o);\nendmodule\n'
    n = Root('n', WAVE, driver='w', module='uu')
    wca, fa, fca, sa = (Load('top.w.c.a', ns, ns), Load('top.f.a', ns, ns),
                        None, Load('top.s.a', ns, ns))
    fca = Load('top.f.c.a', ns, ns, parent=fa)
    yield load_run('up', DB + LD + LN + UU, ['ln f(n);', 'ld s(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (ic('w.k.y', 'w.o', d('6')), [fa, sa])])])])],
                   [wca, fa, fca, sa],
                   [('n', [('root', n, 0)]), ('w.c.a', [('load', wca, n, 0)]),
                    ('f.a', [('load', fa, n, 0)]), ('f.c.a', [('load', fca, n, 0)]),
                    ('s.a', [('load', sa, n, 0)])])
    # With a source outside the branch too, only the inside source's rows.
    n = Sources('n', [('d1', d1), ('w', dw, 'uu')])
    up = ['top.d1.y', 'top.w.k.y']
    wc, f = rows('top.w.c.a', up), rows('top.f.a', up)
    yield load_run('sources_up', DB + LD + UU, ['ld f(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [(ic('w.k.y', 'w.o', d('6')), [f[1]])])])])],
                   wc + f, [('n', [('root', n, 0)]), ('w.c.a', [('rows', wc, n, 0)]),
                            ('f.a', [('rows', f, n, 0)])])
    # No load point above: warned, nothing annotated.
    n = Root('n', WAVE, driver='w', module='uu')
    wca = Load('top.w.c.a', ns, ns)
    item = ic('w.k.y', 'w.o', d('6'))
    yield load_run('up_none', DB + LD + UU, [], [n],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (item, reference.no_load_above(item, 'top.w.o'))])])])],
                   [wca], [('n', [('root', n, 0)]), ('w.c.a', [('load', wca, n, 0)])])
    # P7 (#221, 32.4.4): an inout port between whole nets with no driver
    # inside is a load point as an input port is, by itself or inside
    # another; with a driver inside it joins the net (no_load_point).
    LI = 'module li(inout a);\nendmodule\nmodule lk(inout a);\n  li c(a);\nendmodule\n'
    for name, item in [('port', load_item('PORT', 'u.a', d('3'), d('4'))),
                       ('netdelay', load_item('NETDELAY', 'n', d('2'))),
                       ('interconnect', load_item('INTERCONNECT', 'u.a', d('5'), source='d.y'))]:
        n = Root('n', WAVE, driver='d')
        u = Load('top.u.a', ns, ns)
        yield load_run('inout_' + name, DR + LI, ['li u(n);'], [n],
                       [(1, [('top', '', [('ABSOLUTE', [(item, [u])])])])],
                       [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])],
                       args=['-Wno-port-coercion'])
    n = Root('n', WAVE, driver='d')
    wa = Load('top.w.a', ns, ns)
    wca = Load('top.w.c.a', ns, ns, parent=wa)
    yield load_run('inout_nested', DR + LI, ['lk w(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (load_item('PORT', 'w.c.a', d('2')), [wca]),
                       (load_item('INTERCONNECT', 'w.a', d('6'), source='d.y'), [wa])])])])],
                   [wa, wca], [('n', [('root', n, 0)]), ('w.a', [('load', wa, n, 0)]),
                               ('w.c.a', [('load', wca, n, 0)])],
                   # A driver outside an inout port coerces the driver's output
                   # to inout (23.3.3.2).
                   args=['-Wno-port-coercion'])

    # The hierarchy: an item to a load point is an item to each inside it,
    # in the file's order, and their delays count from the net's sources
    # (32.4.4, 32.5).
    def nested(name, cells):
        n = Root('n', WAVE)
        wa = Load('top.w.a', ns, ns)
        wca = Load('top.w.c.a', ns, ns, parent=wa)
        points = {'wa': wa, 'wca': wca}
        made = [(celltype, instance, [(block, [(item, [points[p] for p in which])])
                                      for block, item, which in blocks])
                for celltype, instance, blocks in cells]
        return load_run('nested_' + name, LD + LN, ['ln w(n);'], [n], [(1, made)], [wa, wca],
                        [('n', [('root', n, 0)]), ('w.a', [('load', wa, n, 0)]),
                         ('w.c.a', [('load', wca, n, 0)])])
    outer = ('ln', 'w', [('ABSOLUTE', port(d('4'), d('6')), ['wa'])])
    yield nested('inherit', [outer])
    yield nested('own_after', [outer, ('ld', 'w.c', [('ABSOLUTE', port(d('1')), ['wca'])])])
    yield nested('own_before', [('ld', 'w.c', [('ABSOLUTE', port(d('1')), ['wca'])]), outer])
    yield nested('increment_after_own',
                 [('ld', 'w.c', [('ABSOLUTE', port(d('1')), ['wca'])]),
                  ('ln', 'w', [('INCREMENT', port(d('2'), increment=True), ['wa'])])])
    yield nested('increment_inherited',
                 [outer, ('ld', 'w.c', [('INCREMENT', port(d('1'), increment=True), ['wca'])])])
    n = Root('n', WAVE)
    ta = Load('top.t.a', ns, ns)
    tka = Load('top.t.k.a', ns, ns, parent=ta)
    tkca = Load('top.t.k.c.a', ns, ns, parent=tka)
    yield load_run('nested_three', LD + LN + L3, ['l3 t(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE',
                                       [(load_item('PORT', 't.k.a', d('2'), d('3')), [tka])])])])],
                   [ta, tka, tkca],
                   [('n', [('root', n, 0)]), ('t.a', [('load', ta, n, 0)]),
                    ('t.k.a', [('load', tka, n, 0)]), ('t.k.c.a', [('load', tkca, n, 0)])])
    # The middle one written, then the outer one: the later item replaces
    # all three (32.5).
    n = Root('n', WAVE)
    ta = Load('top.t.a', ns, ns)
    tka = Load('top.t.k.a', ns, ns, parent=ta)
    tkca = Load('top.t.k.c.a', ns, ns, parent=tka)
    yield load_run('nested_three_outer_last', LD + LN + L3, ['l3 t(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (load_item('PORT', 't.k.a', d('2'), d('3')), [tka]),
                       (load_item('PORT', 't.a', d('5')), [ta])])])])],
                   [ta, tka, tkca],
                   [('n', [('root', n, 0)]), ('t.a', [('load', ta, n, 0)]),
                    ('t.k.a', [('load', tka, n, 0)]), ('t.k.c.a', [('load', tkca, n, 0)])])

    # The bits of vector ports, by their declared indices.
    for name, decl, indices, items in [
            ('descending', '[3:0]', [3, 2, 1, 0], [('v[1]', [1], d('1')), ('v[3:2]', [2, 3], d('3'))]),
            ('ascending', '[0:3]', [0, 1, 2, 3], [('v[1]', [1], d('1')), ('v[2:3]', [3, 2], d('3'))]),
            ('offset', '[7:4]', [7, 6, 5, 4], [('v', [4, 5, 6, 7], d('2')), ('v[5]', [5], d('5'))])]:
        m = Root('m', VECTOR_WAVE, width=4)
        bits = {i: Load(f'top.u.v[{i}]', ns, ns) for i in indices}
        # The design's order: from the least significant bit.
        order = [bits[i] for i in reversed(indices)]
        what = [(load_item('PORT', text, value), [bits[i] for i in which])
                for text, which, value in items]
        yield load_run('vector_' + name, f'module lv(input {decl} v);\nendmodule\n', ['lv u(m);'],
                       [m], [(1, [('lv', 'u', [('ABSOLUTE', what)])])], order,
                       [('m', [('root', m, 3 - k) for k in range(4)]),
                        ('u.v', [('load', bits[i], m, 3 - k) for k, i in enumerate(indices)])])

    # NETDELAY on bits of a vector net names the load points of those bits.
    m = Root('m', VECTOR_WAVE, width=4)
    bits = {i: Load(f'top.u.v[{i}]', ns, ns) for i in (3, 2, 1, 0)}
    yield load_run('netdelay_bits', 'module lv(input [3:0] v);\nendmodule\n', ['lv u(m);'], [m],
                   [(1, [('top', '', [('ABSOLUTE', [(load_item('NETDELAY', 'm[2:1]', d('4')),
                                                     [bits[1], bits[2]])])])])],
                   [bits[i] for i in (0, 1, 2, 3)],
                   [('m', [('root', m, 3 - k) for k in range(4)]),
                    ('u.v', [('load', bits[i], m, 3 - k) for k, i in enumerate((3, 2, 1, 0))])])

    # A path from the load port inside: the relay drives the port's net, not
    # the path's view of it.
    n = Root('n', WAVE)
    u = Load('top.u.a', ns, ns)
    yield load_run('path_inside',
                   'module lp(input a, output y);\n  assign y = a;\n'
                   '  specify\n    (a => y) = 1;\n  endspecify\nendmodule\n',
                   ['wire o;', 'lp u(n, o);'], [n],
                   [(1, [('lp', 'u', [('ABSOLUTE', [(port(d('3')), [u])])])])],
                   [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])])

    # The spellings of a connection, and an instance in a generate block.
    a = Root('a', WAVE)
    points = [Load(f'top.u{k}.a', ns, ns) for k in range(1, 5)]
    yield load_run('connections', LD, ['ld u1(a);', 'ld u2(.a(a));', 'ld u3(.a);', 'ld u4(.*);'],
                   [a], [(1, [('ld', f'u{k + 1}', [('ABSOLUTE', [(port(d(str(k + 1))), [p])])])
                              for k, p in enumerate(points)])], points,
                   [('a', [('root', a, 0)])] +
                   [(f'u{k}.a', [('load', p, a, 0)]) for k, p in enumerate(points, 1)])
    n = Root('n', WAVE)
    g0, g1 = Load('top.g[0].u.a', ns, ns), Load('top.g[1].u.a', ns, ns)
    yield load_run('generate', LD,
                   ['for (genvar i = 0; i < 2; i++) begin : g\n    ld u(n);\n  end'], [n],
                   [(1, [('ld', r'g\[1\].u', [('ABSOLUTE', [(port(d('3')), [g1])])])])],
                   [g0, g1], [('n', [('root', n, 0)]), ('g[0].u.a', [('load', g0, n, 0)]),
                              ('g[1].u.a', [('load', g1, n, 0)])])

    # The kind of the net outside: its resolved value, z pulled or charged.
    for kind in ('tri', 'tri1', 'trireg'):
        n = Root('n', WAVE, kind=kind)
        u = Load('top.u.a', ns, ns)
        yield load_run('net_' + kind, LD, ['ld u(n);'], [n],
                       [(1, [('ld', 'u', [('ABSOLUTE', [(port(d('3'), d('5'), d('7')), [u])])])])],
                       [u], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])])

    # A force outside reaches the load after its delay; one inside stays
    # inside, and after its release the load shows its own value again.
    n = Root('n', [(10, '1'), (20, '0'), (30, '1'), (80, '0')])
    n.forces = [(42, 52, '0')]
    u1, u2 = Load('top.u1.a', ns, ns), Load('top.u2.a', ns, ns)
    yield load_run('force', LD, ['ld u1(n);', 'ld u2(n);'], [n],
                   [(1, [('ld', 'u2', [('ABSOLUTE', [(port(d('4'), d('5')), [u2])])])])],
                   [u1, u2], [('n', [('root', n, 0)]), ('u1.a', [('load', u1, n, 0)]),
                              ('u2.a', [('load', u2, n, 0)])],
                   force_inside=[(62, 72, 'u1.a', '0'), (64, 74, 'u2.a', '0')])

    # The time unit of the load's module rounds the values, the item's cell
    # being the load's or another (section 4).
    n = Root('n', [(10000, '1'), (20000, '0'), (30000, '1')])
    u = Load('top.u.a', -10, -12)
    w = Load('top.w.a', -10, -12)
    yield load_run('precision', LD + '`timescale 1ps/1ps\n', ['ld u(n);', 'ld w(n);'], [n],
                   [(1000, [('ld', 'u', [('ABSOLUTE', [(port(d('2.25')), [u])])]),
                            ('top', '', [('ABSOLUTE', [(load_item('PORT', 'w.a', d('1.04')),
                                                        [w])])])])],
                   [u, w], [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)]),
                            ('w.a', [('load', w, n, 0)])],
                   timescale='`timescale 1ns/100ps\n')

    # Ports that are no load point: an output, an inout with a driver
    # inside, a variable or an expression outside, a driver inside, at any
    # depth, a uwire, a net with a delay of its own, a tri0 inside (section
    # 8; an inout with none inside is one, below).
    modules = (LD + 'module ko(input a, output y);\n  assign y = a;\nendmodule\n'
               "module ki(inout a);\n  assign a = 1'bz;\nendmodule\n"
               "module kd(input a);\n  assign a = 1'bz;\nendmodule\n"
               'module kn(a);\n  input a;\n  wire #2 a;\nendmodule\n'
               'module k0(input tri0 a);\nendmodule\n'
               'module kj(input a);\n  kd d(a);\nendmodule\n')
    n = Root('n', WAVE)
    cells = []
    for celltype, instance, name in [('ko', 'k', 'y'), ('ki', 'i', 'a'), ('ld', 'v', 'a'),
                                     ('ld', 'x', 'a'), ('kd', 'e', 'a'), ('ld', 'y', 'a'),
                                     ('kn', 't', 'a'), ('k0', 'z', 'a'), ('kj', 'j', 'a')]:
        item = load_item('PORT', name, d('3'))
        cells.append((celltype, instance, [('ABSOLUTE', [(item, reference.no_load_point(
            item, 'top.' + instance, name))])]))
    # Nor is the port of a wire that is one net with a net of another kind
    # inside it (23.3.3.7), at any depth (#373): that kind is the net's
    # outside too.
    for kind in ('wand', 'triand', 'wor', 'trior', 'tri0', 'tri1', 'trireg'):
        inside = f'module kk(a);\n  inout a;\n  {kind} a;\nendmodule\n'
        for depth in (1, 2, 3):
            text, cell = inside, 'kk'
            for level in range(depth):
                text += f'module w{level}(inout wire a);\n  {cell} c(a);\nendmodule\n'
                cell = f'w{level}'
            net = Root('n', WAVE)
            net.inside = kind
            port = load_item('PORT', 'w.' + 'c.' * (depth - 1) + 'a', d('3'))
            at = 'top.w' + '.c' * (depth - 1)
            yield load_run(f'kind_inside_{kind}_{depth}', text + LD, [f'{cell} w(n);', 'ld u(n);'],
                           [net], [(1, [('top', '', [('ABSOLUTE', [
                               (port, reference.no_load_point(port, at, 'a'))])])])], [],
                           [('n', [('root', net, 0)]), ('w.a', [('root', net, 0)]),
                            ('u.a', [('root', net, 0)])], args=['-Wno-net-inconsistent'])
        # The port inside is connected to a bit of the net, which it joins.
        net = Root('n', VECTOR_WAVE, width=4)
        net.inside = kind
        port = load_item('PORT', 'w.a', d('3'))
        yield load_run(f'kind_inside_{kind}_bit', inside + 'module wb(inout [3:0] a);\n  '
                       + '\n  '.join(f'kk c{k}(a[{k}]);' for k in range(4)) + '\nendmodule\n',
                       ['wb w(n);'], [net],
                       [(1, [('top', '', [('ABSOLUTE', [
                           (port, reference.no_load_point(port, 'top.w', 'a'))])])])], [],
                       [('n', [('root', net, 3 - k) for k in range(4)]),
                        ('w.a', [('root', net, 3 - k) for k in range(4)])],
                       args=['-Wno-net-inconsistent'])
    # A port that is a concatenation has no load point by its name (23.2.2.1,
    # #373).
    vector = Root('m', VECTOR_WAVE, width=4)
    port = load_item('PORT', 'u.p', d('3'))
    yield load_run('port_concatenation',
                   'module pc(.p({a, v[3:1]}));\n  input a;\n  input [4:0] v;\nendmodule\n',
                   ['pc u(m);'], [vector],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (port, reference.no_load_point(port, 'top.u', 'p'))])])])], [],
                   [('m', [('root', vector, 3 - k) for k in range(4)]), ('u.a', [('root', vector, 3)]),
                    ('u.v[3:1]', [('root', vector, 2 - k) for k in range(3)])])

    yield load_run('no_load_point', modules,
                   ['wire ky;', 'ko k(n, ky);', 'ki i(n);', 'ld v(n_r);', 'ld x(~n);', 'kd e(n);',
                    'uwire nu;', 'assign nu = n;', 'ld y(nu);', 'kn t(n);',
                    # tri0 inside makes its net tri0 (23.3.3.7): a net of its own.
                    'wire n0;', 'assign n0 = n;', 'k0 z(n0);',
                    # A driver inside a port inside drives the net outside it.
                    'kj j(n);'],
                   [n], [(1, cells)], [], [('n', [('root', n, 0)])],
                   # A driver inside coerces the port to inout (23.3.3.2).
                   args=['-Wno-port-coercion'])


# Load points on selects (P6 M8 step 2; the acceptance proposal's section
# 4, IEEE 1800-2023 32.4.4): in a design that calls $sdf_annotate, an input
# port connected to a constant bit-select or part-select of a net, of the
# port's width, is a load point bit by bit, whose root is the bit outside,
# as for a whole net; and a source port connected so is a name of that
# bit's net. The axes: a bit and a part, by position and by name, indexed;
# generate; depth; the sources on selects (one, several, a whole load,
# behind a path); the forms that stay no load point.
LV2 = 'module lv(input [1:0] v);\nendmodule\n'
DP = ('module dp(input r, input e, output y);\n  bufif1 g(y, r, e);\n'
      '  specify\n    (r => y) = 1;\n    (e => y) = 1;\n  endspecify\nendmodule\n')


def select_runs():
    d = delval
    Load = reference.Load
    ns = -9

    def port(*values):
        return load_item('PORT', 'a', *values)

    def ic(source, load, *values):
        return load_item('INTERCONNECT', load, *values, source=source)

    def vector(m):
        return ('m', [('root', m, 3 - k) for k in range(4)])

    # Bits by position and by name, a part, an indexed part.
    m = Root('m', VECTOR_WAVE, width=4)
    u, w = Load('top.u.a', ns, ns), Load('top.w.a', ns, ns)
    p = {i: Load(f'top.p.v[{i}]', ns, ns) for i in (0, 1)}
    q = {i: Load(f'top.q.v[{i}]', ns, ns) for i in (0, 1)}
    yield load_run('select_bits', LD + LV2,
                   ['ld u(m[1]);', 'ld w(.a(m[3]));', 'lv p(m[2:1]);', 'lv q(m[0+:2]);'], [m],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (load_item('PORT', 'u.a', d('3')), [u]),
                       (load_item('PORT', 'w.a', d('2'), d('5')), [w]),
                       (load_item('PORT', 'p.v', d('4')), [p[0], p[1]]),
                       (load_item('PORT', 'q.v[1]', d('6')), [q[1]])])])])],
                   [u, w, p[0], p[1], q[0], q[1]],
                   [vector(m), ('u.a', [('load', u, m, 1)]), ('w.a', [('load', w, m, 3)]),
                    ('p.v', [('load', p[1], m, 2), ('load', p[0], m, 1)]),
                    ('q.v', [('load', q[1], m, 1), ('load', q[0], m, 0)])])

    # A force on the vector outside reaches the load after its delay, and
    # one on the load's net inside at once (as for a whole net).
    m = Root('m', VECTOR_WAVE, width=4)
    m.forces = [(33, 44, '0010')]
    u = Load('top.u.a', ns, ns)
    yield load_run('select_force', LD, ['ld u(m[1]);'], [m],
                   [(1, [('ld', 'u', [('ABSOLUTE', [(port(d('3')), [u])])])])],
                   [u], [vector(m), ('u.a', [('load', u, m, 1)])],
                   force_inside=[(52, 58, 'u.a', '1')])

    # A genvar index is constant.
    m = Root('m', VECTOR_WAVE, width=4)
    g = [Load(f'top.g[{i}].u.a', ns, ns) for i in range(2)]
    yield load_run('select_generate', LD,
                   ['for (genvar i = 0; i < 2; i++) begin : g\n    ld u(m[i + 1]);\n  end'], [m],
                   [(1, [('ld', r'g\[1\].u', [('ABSOLUTE', [(port(d('3')), [g[1]])])])])],
                   g, [vector(m), ('g[0].u.a', [('load', g[0], m, 1)]),
                       ('g[1].u.a', [('load', g[1], m, 2)])])

    # A select of a load point's net inside is a load point inside it.
    m = Root('m', VECTOR_WAVE, width=4)
    wa = {i: Load(f'top.w.a[{i}]', ns, ns) for i in (0, 1)}
    wca = Load('top.w.c.a', ns, ns, parent=wa[1])
    yield load_run('select_nested',
                   LD + 'module lnv(input [1:0] a);\n  ld c(a[1]);\nendmodule\n',
                   ['lnv w(m[3:2]);'], [m],
                   [(1, [('top', '', [('ABSOLUTE', [
                       (load_item('PORT', 'w.a', d('2')), [wa[0], wa[1]])])]),
                         ('ld', 'w.c', [('ABSOLUTE', [(port(d('5')), [wca])])])])],
                   [wa[0], wa[1], wca],
                   [vector(m), ('w.a', [('load', wa[1], m, 3), ('load', wa[0], m, 2)]),
                    ('w.c.a', [('load', wca, m, 3)])])

    # Sources on a select: each a name of the bit's net, their drivers
    # apart, each row delayed by its own.
    s1 = [(10, '1'), (30, 'z'), (50, '0'), (70, 'z'), (90, 'x'), (100, 'z')]
    s2 = [(20, '0'), (40, 'z'), (60, '1'), (80, 'z'), (95, '1'), (110, 'z')]
    rest = [(25, '1'), (35, 'z'), (85, '0'), (88, 'z')]

    def rows(load, sources):
        return [Load(load, ns, ns, source=s) for s in sources]

    names = ['top.d1.y', 'top.d2.y', 'rest']
    n = Sources('n', [('d1', s1), ('d2', s2)], rest=rest, width=4, at='[1]')
    r = rows('top.u.a', names)
    yield load_run('select_sources', DB + LD, ['ld u(n[1]);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [(load_item('PORT', 'u.a', d('1')), r),
                                                    (ic('d1.y', 'u.a', d('3')), [r[0]]),
                                                    (ic('d2.y', 'u.a', d('7'), d('4')),
                                                     [r[1]])])])])],
                   r, [('n[1]', [('root', n, 1)]), ('u.a', [('rows', r, n, 1)])])
    # The same sources with a load on the whole net.
    n = Sources('n', [('d1', s1), ('d2', s2)], rest=rest, width=4, at='[1]')
    r = rows('top.u.v[1]', names)
    others = {i: Load(f'top.u.v[{i}]', ns, ns) for i in (0, 2, 3)}
    yield load_run('select_sources_whole_load', DB + 'module lv4(input [3:0] v);\nendmodule\n',
                   ['lv4 u(n);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [(ic('d1.y', 'u.v[1]', d('3')), [r[0]]),
                                                    (ic('d2.y', 'u.v[1]', d('6')), [r[1]])])])])],
                   [others[0]] + r + [others[2], others[3]],
                   [('n[1]', [('root', n, 1)]), ('u.v[1]', [('rows', r, n, 1)])])
    # One source, an output port on a select: INTERCONNECT finds it.
    n = Sources('n', [('d', s1)], module='dr', width=4, at='[2]')
    u = Load('top.u.a', ns, ns)
    yield load_run('select_source_output', DR + LD, ['ld u(n[2]);'], [n],
                   [(1, [('top', '', [('ABSOLUTE', [(ic('d.y', 'u.a', d('4')), [u])])])])],
                   [u], [('n[2]', [('root', n, 2)]), ('u.a', [('load', u, n, 2)])])
    # A source whose output is a module path's destination (step 1): the
    # path's delay, then the load's. The call comes after the path's first
    # publication, at time 1, so that neither is first by chance (4.7).
    n = Sources('n', [('d', s1)], module='dp', width=4, at='[2]', lag=1)
    u = Load('top.u.a', ns, ns)
    yield load_run('select_source_path', DP + LD, ['ld u(n[2]);'], [n],
                   [(5, [('top', '', [('ABSOLUTE', [(ic('d.y', 'u.a', d('3')), [u])])])])],
                   [u], [('n[2]', [('root', n, 2)]), ('u.a', [('load', u, n, 2)])])
    # The load's cell drives another bit of the vector, as a netlist's cells
    # do: that bit's drivers are no source's of this bit's net, though one
    # vector holds both (23.3.3: a net is its bit and the bits ports join to
    # it, not the vector). With a path in the source and without one.
    for module, text, lag in (('dp', DP, 1), ('dr', DR, 0)):
        n = Sources('n', [('d', s1)], module=module, width=4, at='[2]', lag=lag)
        u = Load('top.u.a', ns, ns)
        yield load_run(f'select_source_neighbour_{module}',
                       text + 'module lb(input a, output y);\n  buf (y, a);\nendmodule\n',
                       ['lb u(.a(n[2]), .y(n[3]));'], [n],
                       [(5, [('top', '', [('ABSOLUTE', [(ic('d.y', 'u.a', d('3')), [u])])])])],
                       [u], [('n[2]', [('root', n, 2)]), ('u.a', [('load', u, n, 2)])])

    # Selects that stay no load point: an index that is not constant, a
    # concatenation, a driver inside, a uwire, a net with a delay of its
    # own (the proposal's section 4), a select of another width.
    m = Root('m', VECTOR_WAVE, width=4)
    cells = []
    for celltype, instance, name in [('ld', 's', 'a'), ('lv', 'c', 'v'), ('kd', 'e', 'a'),
                                     ('ld', 'y', 'a'), ('ld', 't', 'a'), ('ld', 'h', 'a')]:
        item = load_item('PORT', name, d('3'))
        cells.append((celltype, instance, [('ABSOLUTE', [(item, reference.no_load_point(
            item, 'top.' + instance, name))])]))
    yield load_run('select_no_load_point',
                   LD + LV2 + "module kd(input a);\n  assign a = 1'bz;\nendmodule\n",
                   ["reg [1:0] k = 1;", 'ld s(m[k]);', 'lv c({m[3], m[0]});', 'kd e(m[2]);',
                    'uwire [3:0] mu;', 'assign mu = m;', 'ld y(mu[1]);',
                    'wire [3:0] #2 md;', 'assign md = m;', 'ld t(md[1]);', 'ld h(m[2:1]);'],
                   [m], [(1, cells)], [], [vector(m)], args=['-Wno-port-coercion'],
                   uwire_ports=[('ld y(mu[1]);', 'mu[1]', 'a')])


def cases():
    yield from values()
    yield from members()
    yield from matches()
    yield from scopes()
    yield from errors()
    yield from simulated()
    yield from checks()
    yield from check_errors()
    yield from check_ports_through()
    yield from simulated_checks()
    yield from devices()
    yield from device_runs()
    yield from plain_runs()
    yield from load_runs()
    yield from select_runs()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--seeds', type=Path,
                        help='also write each SDF file here, as seeds of tests/fuzz/fuzz_sdf.cpp')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = list(cases())
    if args.seeds:
        args.seeds.mkdir(parents=True, exist_ok=True)
        for case in manifest:
            for name, text in case['sdf'].items():
                (args.seeds / f'{case["name"]}.{name}').write_text(text)
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(f'sdf: exported {len(manifest)} cases')


if __name__ == '__main__':
    main()
