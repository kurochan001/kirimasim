#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrices of SDF back-annotation (P6 M6, step 1 and the first part of step 2).

Approved 2026-12-06: docs/notes/p6-sdf-proposal.md sections 2 to 7, 9 and
10, SYSTEM_TASKS.md 16, UNSPECIFIED_BEHAVIOR.md O17. Step 1 of section 14:
the reader, the arguments of $sdf_annotate, scopes and cells, IOPATH, COND,
CONDELSE, PATHPULSE and PATHPULSEPERCENT, ABSOLUTE and INCREMENT, selection
and scaling, warnings and the log file. The first part of step 2: TIMINGCHECK
for checks whose delayed signals O14 did not solve.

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
  tools/timing_check_reference.py with the annotation as a write.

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
                       'empty': [d(None), d('1')]}.items():
        yield single_cell_case('increment_' + name, [iopath('a', 'y', *vals, increment=True)],
                               block='INCREMENT')
    yield single_cell_case('increment_after_absolute', [], blocks=[
        ('ABSOLUTE', [iopath('a', 'y', d('4', '1', '2'))]),
        ('INCREMENT', [iopath('a', 'y', d('1', '1', '1'), increment=True)])])
    # A limit kept as a percentage moves with the delay (section 5).
    yield single_cell_case('percent_kept', [], blocks=[
        ('PULSE', [pathpulse('PATHPULSEPERCENT', '25', '50', ports=('a', 'y'))]),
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
    'device': ('$sdf_annotate("t.sdf")',
               '(DELAYFILE (SDFVERSION "3.0")\n (CELL (CELLTYPE "cs") (INSTANCE u)\n'
               '  (DELAY (ABSOLUTE «(DEVICE (1))))))\n',
               'unsupported: SDF DEVICE (not implemented yet)'),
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
    }
    for name, vals in rows.items():
        increment = name == 'increment'
        item = iopath('a', 'y', *vals, increment=increment)
        sdf = Sdf('t.sdf')
        sdf.cells.append(sdf.cell('b1', 'u', [('INCREMENT' if increment else 'ABSOLUTE',
                                                [item])]))
        cell = reference.Cell('top.u', [
            {'inputs': [('a', 0, 0, False)], 'outputs': [('y', 0, 0, False)],
             'connection': 'parallel', 'edge': 'any', 'enable': 'always', 'condition': None,
             'delays': paths_reference.table([1000, 2000]),
             'limits': {t: (('percent', 100), ('percent', 100)) for t in reference.ORDER}}],
            -12, GLOBAL)
        reference.apply(cell, item, reference.Options(), -9)
        row = cell.paths[0]['rows'][0]
        pulse = {t: (reference.limit_ticks(row['limits'][t][0], row['delays'][t]),
                     reference.limit_ticks(row['limits'][t][1], row['delays'][t]))
                 for t in reference.ORDER}
        written = {'source': 'a', 'edge': 'any', 'delays': row['delays'], 'pulse': pulse}
        original = {'source': 'a', 'edge': 'any', 'delays': paths_reference.table([1000, 2000])}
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
        source = ('`timescale 1ns/1ps\n' + BUFFER + '`timescale 1ps/1ps\nmodule top;\n'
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
# COND names it. The ports' change from x to 0 at time 0 is a negedge, so no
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
             '    $setup(d, posedge clk &&& (en ^ rst), 23);\n'
             '    $hold(edge [01, 0x, x1] clk, d, 24);\n'
             '  endspecify\nendmodule\n'),
    'ports': "(.clk(a), .d(b), .en(en), .rst(a), .v(4'b0), .q())",
}


CELLS = {'cs': SCALAR, 'cv': VECTOR, 'ct': CHECKS}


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
       ref_cond=('^', EN, ('signal', 'rst', None))),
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
    """With --negative-timing-checks=on, until step 2b solves O14 in the
    kernel, an item that names a $setuphold or $recrem is an error at the
    item; others annotate."""
    source = ('`timescale 1ns/1ps\n' + CHECKS['text'] +
              top([f'ct u{CHECKS["ports"]};'], '$sdf_annotate("t.sdf", , , "out.log")'))
    clk = tport('clk', 'posedge')
    for name, item in (('setup', tcheck('SETUP', [tport('d'), clk], '2.5')),
                       ('recovery', tcheck('RECOVERY', [tport('rst', 'negedge'), clk], '2.5'))):
        sdf = Sdf('t.sdf')
        sdf.cells.append(sdf.cell('ct', 'u', [('TIMINGCHECK', [item])]))
        (line, column), _ = sdf.cells[0][1][0]
        error = ('unsupported: SDF limits of a timing check whose delayed signals '
                 '--negative-timing-checks=on solved (not implemented yet)')
        yield {'name': 'error_check_solved_' + name, 'source': source,
               'sdf': {'t.sdf': sdf.text()}, 'args': ['--negative-timing-checks=on'],
               'expected_exit': 2, 'expected_stdout': [],
               'expected_stderr': [f't.sdf:{line}:{column}: error: {error} [top @ 0ps]'],
               'log': None, 'expected_log': None}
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
