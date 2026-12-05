#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrices of pulse control at module path outputs (P6 M2).

Approved 2026-12-06: docs/notes/p6-pulse-control-proposal.md sections 2 to
6 and 8, UNSPECIFIED_BEHAVIOR.md O15. The axes of section 8:
- the width of each pulse, from negative to wider than the delay, high and
  low, to x and to z (single_changes, three_state_changes);
- the limits: by default, by the options' percentages (PERCENTS), by the
  module's PATHPULSE$ and by a path's (LIMITS);
- the style and showcancelled setting, by declaration (DECLARATIONS) and by
  option (OVERRIDES);
- the transition: rise and fall delays that differ, a source that goes to x,
  a three-state driver that goes to z, seen beside a pulldown so that the
  strength of the x shows;
- the kind of path (KINDS): parallel, full, edge-sensitive, conditional and
  ifnone, a bit of a vector, a three-state driver with two sources, and two
  declarations that share a source, where the first in source order gives
  the limits.
Each design runs on both tiers. The expected changes come from
tools/module_path_reference.py, never from simulator output. Figures 30-5 to
30-9 (FIGURES), the values of PATHPULSE$, the errors and the warnings are
separate cases.
"""

import argparse
import json
from pathlib import Path

import gen_module_path_matrix as drivers
import module_path_reference as reference

# The changes before this time settle the outputs from their start at x; a
# line is printed and expected only after it.
QUIET = 30

DECLARATIONS = [(style, cancel) for style in (None, 'onevent', 'ondetect')
                for cancel in (None, 'show', 'noshow')]
FEW_DECLARATIONS = [(None, None), ('onevent', 'show'), ('ondetect', 'show'), ('ondetect', None)]
# name: (the module's PATHPULSE$, or a single value; a path's PATHPULSE$)
LIMITS = {
    'default': (None, None),
    'module_2_5': ((2, 5), None),
    'module_3': (3, None),
    'module_0': ((0, 0), None),
    'path_1_8': (None, (1, 8)),
    'path_over_module': ((0, 0), (4, 7)),
}
FEW_LIMITS = ('default', 'module_2_5', 'path_1_8')
# --pulse-reject and --pulse-error.
PERCENTS = [(0, 0), (50, 50), (50, 100), (0, 100), (25, 75), (100, 100)]
# Options that override the declarations: (reject, error, style, showcancelled).
OVERRIDES = [(25, 75, 'on-detect', 'on'), (0, 100, 'on-event', 'off'),
             (50, 100, 'on-detect', None), (0, 50, None, 'on')]


def single_changes():
    """Changes of one source that starts at 0, a pattern every 40 ticks, and
    the end. With a rise delay of 6 and a fall delay of 10, a high pulse of
    width w leaves a pulse of w + 4 at the output against the fall delay,
    and a low one w - 4 against the rise delay: from -3, negative, to wider
    than the delay. No change meets a deadline (the reference checks it), so
    widths 6 high and 10 low are left out. Then pulses to x from 1 and from
    0, and bursts that leave several transitions pending."""
    out, t = [], 40
    for w in (1, 2, 3, 4, 5, 7, 9):
        out += [(t, '1'), (t + w, '0')]
        t += 40
    out.append((t, '1'))
    t += 40
    for w in (1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 13):
        out += [(t, '0'), (t + w, '1')]
        t += 40
    for w in (1, 3, 5, 7):
        out += [(t, 'x'), (t + w, '1')]
        t += 40
    out.append((t, '0'))
    t += 40
    for w in (1, 3, 5):
        out += [(t, 'x'), (t + w, '0')]
        t += 40
    value = '0'
    for offsets in ((0, 1, 2), (0, 1, 2, 3), (0, 3, 5), (0, 2, 7), (0, 1, 3, 4, 6)):
        for o in offsets:
            value = '1' if value == '0' else '0'
            out.append((t + o, value))
        t += 40
    return out, t


def three_state_changes():
    """Changes of a and en, which start at 1, for a bufif1 with delays (6,
    10, 8): low pulses of en with a at 1 (1 to z, then back with the rise
    delay), with a at 0 (0 to z, then back with the fall delay), pulses of
    en to x (L or H), and pulses of a."""
    out, t = [], 40
    for w in (1, 2, 3, 4, 5, 6, 7, 9):
        out += [(t, 'en', '0'), (t + w, 'en', '1')]
        t += 40
    out.append((t, 'a', '0'))
    t += 40
    for w in (1, 2, 3, 5, 7, 9):
        out += [(t, 'en', '0'), (t + w, 'en', '1')]
        t += 40
    for w in (1, 3, 5):
        out += [(t, 'en', 'x'), (t + w, 'en', '1')]
        t += 40
    for w in (1, 3, 5, 7):
        out += [(t, 'a', '1'), (t + w, 'a', '0')]
        t += 40
    return out, t


def either(a, b):
    """The or of two four-state values."""
    if '1' in (a, b):
        return '1'
    return '0' if a == b == '0' else 'x'


SINGLE, SINGLE_END = single_changes()
THREE_STATE, THREE_STATE_END = three_state_changes()


def on_source(changes, source):
    return [(time, source, value) for time, value in changes]


# A kind of path. ports, driver and paths are the cell's text; primary is
# the first input and first output that a path's PATHPULSE$ names; target
# the output the declarations name. connect makes the instance's ports from
# the top's names and the output wire's; width is that wire's. regs are the
# top's sources with their values at time 0, script the top's changes as
# (time, left-hand side, value). bits gives each printed bit: its suffix in
# the printed name, its select, and the reference's sources at time 0,
# changes, function and paths, whose 'decl' is the first input and first
# output of their declaration.
def parallel_kind():
    return {
        'ports': 'input a, output y', 'driver': 'assign y = a;',
        'paths': '(a => y) = (6, 10);', 'primary': ('a', 'y'), 'target': 'y',
        'connect': lambda y: f'(a, {y})', 'width': 1, 'regs': {'a': '0'},
        'script': on_source(SINGLE, 'a'), 'end': SINGLE_END,
        'bits': [('', '', {'a': '0'}, on_source(SINGLE, 'a'),
                  lambda v: drivers.buffer(v['a']),
                  [{'source': 'a', 'edge': 'any', 'delays': reference.table((6, 10)),
                    'decl': ('a', 'y')}])],
    }


def full_kind():
    # y[1] = a[1] | a[0] and y[0] = a[0], every bit of a to every bit of y.
    first = on_source(SINGLE, 'a0')
    second = [(t + SINGLE_END, 'a1', v) for t, v in SINGLE]
    changes = first + second
    path = {'source': ['a0', 'a1'], 'edge': 'any', 'delays': reference.table((6, 10)),
            'decl': ('a', 'y')}
    return {
        'ports': 'input [1:0] a, output [1:0] y', 'driver': 'assign y = {a[1] | a[0], a[0]};',
        'paths': '(a *> y) = (6, 10);', 'primary': ('a', 'y'), 'target': 'y',
        'connect': lambda y: f'(av, {y})', 'width': 2, 'regs': {'av': '00'},
        'script': [(t, 'av[0]' if s == 'a0' else 'av[1]', v) for t, s, v in changes],
        'end': 2 * SINGLE_END,
        'bits': [('1', '[1]', {'a0': '0', 'a1': '0'}, changes,
                  lambda v: either(v['a1'], v['a0']), [path]),
                 ('0', '[0]', {'a0': '0', 'a1': '0'}, changes,
                  lambda v: drivers.buffer(v['a0']), [path])],
    }


def edge_kind():
    return {
        'ports': 'input a, output y', 'driver': 'assign y = a;',
        'paths': '(posedge a => (y +: a)) = (6, 10); (negedge a => (y +: a)) = (5, 12);',
        'primary': ('a', 'y'), 'target': 'y',
        'connect': lambda y: f'(a, {y})', 'width': 1, 'regs': {'a': '0'},
        'script': on_source(SINGLE, 'a'), 'end': SINGLE_END,
        'bits': [('', '', {'a': '0'}, on_source(SINGLE, 'a'),
                  lambda v: drivers.buffer(v['a']),
                  [{'source': 'a', 'edge': 'posedge', 'delays': reference.table((6, 10)),
                    'decl': ('a', 'y')},
                   {'source': 'a', 'edge': 'negedge', 'delays': reference.table((5, 12)),
                    'decl': ('a', 'y')}])],
    }


def conditional_kind(c):
    # The condition is a constant input: the if path when it is 1, ifnone
    # when it is 0.
    delays = (6, 10) if c == '1' else (8, 12)
    return {
        'ports': 'input a, c, output y', 'driver': 'assign y = a;',
        'paths': 'if (c) (a => y) = (6, 10); ifnone (a => y) = (8, 12);',
        'primary': ('a', 'y'), 'target': 'y',
        'connect': lambda y: f"(a, 1'b{c}, {y})", 'width': 1, 'regs': {'a': '0'},
        'script': on_source(SINGLE, 'a'), 'end': SINGLE_END,
        'bits': [('', '', {'a': '0'}, on_source(SINGLE, 'a'),
                  lambda v: drivers.buffer(v['a']),
                  [{'source': 'a', 'edge': 'any', 'delays': reference.table(delays),
                    'decl': ('a', 'y')}])],
    }


def vector_bit_kind():
    # A path from each bit to the same bit, with delays of their own; the
    # bits change at different times.
    first = on_source(SINGLE, 'a1')
    second = [(t + SINGLE_END, 'a0', v) for t, v in SINGLE]
    return {
        'ports': 'input [1:0] a, output [1:0] y', 'driver': 'assign y = a;',
        'paths': '(a[1] => y[1]) = (6, 10); (a[0] => y[0]) = (8, 12);',
        'primary': ('a', 'y'), 'target': 'y',
        'connect': lambda y: f'(av, {y})', 'width': 2, 'regs': {'av': '00'},
        'script': [(t, 'av[1]' if s == 'a1' else 'av[0]', v) for t, s, v in first + second],
        'end': 2 * SINGLE_END,
        'bits': [('1', '[1]', {'a1': '0'}, first, lambda v: drivers.buffer(v['a1']),
                  [{'source': 'a1', 'edge': 'any', 'delays': reference.table((6, 10)),
                    'decl': ('a', 'y')}]),
                 ('0', '[0]', {'a0': '0'}, second, lambda v: drivers.buffer(v['a0']),
                  [{'source': 'a0', 'edge': 'any', 'delays': reference.table((8, 12)),
                    'decl': ('a', 'y')}])],
    }


def three_state_kind(pull):
    # Two sources: a path's PATHPULSE$ names (a => y), and the pulses of en
    # take the limits of (en => y), which gives their delays.
    paths = [{'source': 'a', 'edge': 'any', 'delays': reference.table((6, 10, 8)),
              'decl': ('a', 'y')},
             {'source': 'en', 'edge': 'any', 'delays': reference.table((6, 10, 8)),
              'decl': ('en', 'y')}]
    return {
        'ports': 'input a, en, output y', 'driver': 'bufif1 g(y, a, en);',
        'paths': '(a => y) = (6, 10, 8); (en => y) = (6, 10, 8);',
        'primary': ('a', 'y'), 'target': 'y', 'pull': pull,
        'connect': lambda y: f'(a, en, {y})', 'width': 1, 'regs': {'a': '1', 'en': '1'},
        'script': THREE_STATE, 'end': THREE_STATE_END,
        'bits': [('', '', {'a': '1', 'en': '1'}, THREE_STATE,
                  lambda v: drivers.three_state(v['a'], v['en'], '1'), paths)],
    }


KINDS = {
    'full': full_kind, 'edge': edge_kind,
    'conditional': lambda: conditional_kind('1'), 'ifnone': lambda: conditional_kind('0'),
    'vector_bit': vector_bit_kind,
    'three_state': lambda: three_state_kind('none'),
    'three_state_pulldown': lambda: three_state_kind('pulldown'),
}


def shared_kind(first):
    """Two declarations with a path from b each, (a, b *> y) with
    PATHPULSE$a$y and (b *> y) with PATHPULSE$b$y, written in either order.
    A change of b makes both eligible at once with the same delay; the
    first in source order gives the limits (O15)."""
    one = ('(a, b *> y) = (6, 10);', [('a', (1, 3)), ('b', (1, 3))])
    two = ('(b *> y) = (6, 10);', [('b', (4, 8))])
    order = (one, two) if first == 'ab' else (two, one)
    paths = [{'source': s, 'edge': 'any', 'delays': reference.table((6, 10)), 'pulse': limits}
             for _, rows in order for s, limits in rows]
    changes = on_source(SINGLE, 'b')
    return {
        'ports': 'input a, b, output y', 'driver': 'assign y = a | b;',
        'paths': ' '.join(text for text, _ in order) +
        ' specparam PATHPULSE$a$y = (1, 3); specparam PATHPULSE$b$y = (4, 8);',
        'primary': None, 'target': 'y',
        'connect': lambda y: f"(1'b0, b, {y})", 'width': 1, 'regs': {'b': '0'},
        'script': changes, 'end': SINGLE_END,
        'bits': [('', '', {'a': '0', 'b': '0'}, changes, lambda v: either(v['a'], v['b']),
                  paths)],
    }


def declarations(style, cancel, target):
    text = ''
    if style:
        text += f'pulsestyle_{style} {target}; '
    if cancel:
        text += f'{"showcancelled" if cancel == "show" else "noshowcancelled"} {target}; '
    return text


def limit_text(kind, limits):
    module, path = LIMITS[limits]
    text = ''
    if module is not None:
        value = module if isinstance(module, int) else f'({module[0]}, {module[1]})'
        text += f'specparam PATHPULSE$ = {value}; '
    if path is not None:
        source, destination = kind['primary']
        text += f'specparam PATHPULSE${source}${destination} = ({path[0]}, {path[1]}); '
    return text


def with_limits(paths, limits, primary):
    """The reference's paths, with the PATHPULSE$ of these limits: a path's
    applies to the declarations that it names by their first input and
    first output, and the module's to the others (30.7.1)."""
    if limits is None:
        return paths
    module, path = LIMITS[limits]
    if isinstance(module, int):
        module = (module, module)
    out = []
    for p in paths:
        pulse = path if path is not None and p.get('decl') == primary else module
        out.append(dict(p, pulse=pulse) if pulse is not None else p)
    return out


def script_lines(script, end):
    lines, now = [], 0
    for time, target, value in sorted(script, key=lambda c: c[0]):
        lines.append(f"    #{time - now} {target} = 1'b{value};")
        now = time
    lines.append(f'    #{end - now} $display("done");')
    return lines


def design(name, kind, configs, percent=(100, 100), style=None, cancel=None):
    """A design with one cell per config (limits, declared style, declared
    showcancelled), and its expected lines under these options."""
    modules, body, lines = ['`timescale 1ns/1ns'], ['module top;'], []
    for source, value in kind['regs'].items():
        width = len(value)
        body.append(f"  reg {'[%d:0] ' % (width - 1) if width > 1 else ''}{source} = "
                    f"{width}'b{value};")
    for k, (limits, declared_style, declared_cancel) in enumerate(configs):
        text = declarations(declared_style, declared_cancel, kind['target'])
        if limits is not None:
            text += limit_text(kind, limits)
        modules.append(f'module cell_{k}({kind["ports"]});\n  {kind["driver"]}\n'
                       f'  specify {text}{kind["paths"]} endspecify\nendmodule')
        wire = f'y{k}'
        size = f'[{kind["width"] - 1}:0] ' if kind['width'] > 1 else ''
        body.append(f'  wire {size}{wire}; cell_{k} u{k}{kind["connect"](wire)};')
        pull = kind.get('pull', 'none')
        if pull != 'none':
            body.append(f'  {pull} p{k}({wire});')
        on_detect = (style == 'on-detect') if style else declared_style == 'ondetect'
        show = (cancel == 'on') if cancel else declared_cancel == 'show'
        for suffix, select, initial, changes, function, paths in kind['bits']:
            label = f'{name}_{k}{suffix}'
            body.append(f'  always @({wire}{select}) if ($time > {QUIET}) '
                        f'$display("{label} %0t %b", $time, {wire}{select});')
            try:
                out = reference.run(initial, changes, function,
                                    with_limits(paths, limits, kind['primary']), percent=percent,
                                    on_detect=on_detect, show_cancelled=show)
            except ValueError as error:
                raise ValueError(f'{label} {configs[k]}: {error}') from None
            now = 'x'
            for time, value in out:
                value = drivers.seen(value, pull)
                if value != now and time > QUIET:
                    lines.append(f'{label} {time} {value}')
                now = value
    body += ['  initial begin', *script_lines(kind['script'], kind['end']), '  end', 'endmodule']
    lines.append('done')
    return '\n'.join(modules + body) + '\n', lines


def flags(percent, style=None, cancel=None):
    out = [f'--pulse-reject={percent[0]}', f'--pulse-error={percent[1]}']
    if style:
        out.append(f'--pulse-style={style}')
    if cancel:
        out.append(f'--show-cancelled={cancel}')
    return out


def matrices():
    # Every limit by declaration x every declaration, on a parallel path.
    configs = [(limits, s, c) for limits in LIMITS for s, c in DECLARATIONS]
    source, lines = design('p', parallel_kind(), configs)
    yield {'name': 'pulse_parallel', 'source': source, 'expected_lines': lines}
    # The other kinds of path, with fewer of each.
    for name, make in KINDS.items():
        configs = [(limits, s, c) for limits in FEW_LIMITS for s, c in FEW_DECLARATIONS]
        source, lines = design(name, make(), configs)
        yield {'name': 'pulse_' + name, 'source': source, 'expected_lines': lines}
    for first in ('ab', 'ba'):
        source, lines = design('s', shared_kind(first), [(None, s, c) for s, c in DECLARATIONS])
        yield {'name': 'pulse_shared_' + first, 'source': source, 'expected_lines': lines}
    # The percentages of the options: every declaration, and a module's and
    # a path's PATHPULSE$, which come before them.
    configs = ([(None, s, c) for s, c in DECLARATIONS] +
               [('module_2_5', 'ondetect', 'show'), ('path_1_8', None, None)])
    for percent in PERCENTS:
        source, lines = design('r', parallel_kind(), configs, percent)
        yield {'name': f'pulse_percent_{percent[0]}_{percent[1]}', 'source': source,
               'flags': flags(percent), 'expected_lines': lines}
    for reject, error, style, cancel in OVERRIDES:
        source, lines = design('o', parallel_kind(), configs, (reject, error), style, cancel)
        yield {'name': f'pulse_override_{reject}_{error}_{style or "declared"}_'
                       f'{cancel or "declared"}'.replace('-', '_'),
               'source': source, 'flags': flags((reject, error), style, cancel),
               'expected_lines': lines}


def buffer_cell(name, specify, delays='(4, 6)'):
    return (f'module {name}(input a, output y);\n  assign y = a;\n'
            f'  specify {specify}(a => y) = {delays}; endspecify\nendmodule\n')


# Figures 30-5 to 30-9 of IEEE 1800-2023, read as section 4 of the proposal
# says: (title, cell's delays, path pairs, function, the top's changes,
# percentages, [(name, declarations)]). Figures 30-8 and 30-9 are moved 100
# ticks later, so that no change meets the first publication; 30-6 is read
# as reject 0 and error 100% (O15).
def figures():
    buf = lambda v: drivers.buffer(v['a'])  # noqa: E731
    nand = drivers.nand
    single = [{'source': 'a', 'edge': 'any'}]
    pair = [{'source': 'a', 'edge': 'any', 'delays': reference.table((10,))},
            {'source': 'en', 'edge': 'any', 'delays': reference.table((14,))}]
    styles = [('default', ''), ('onevent_show', 'pulsestyle_onevent y; showcancelled y; '),
              ('ondetect_show', 'pulsestyle_ondetect y; showcancelled y; ')]
    yield ('30_5', (7, 9), single, buf, {'a': '1'}, [(20, 'a', '0'), (24, 'a', '1')],
           (100, 100), styles[:1])
    yield ('30_6', (4, 6), single, buf, {'a': '0'}, [(10, 'a', '1'), (12, 'a', '0')], (0, 100),
           [('onevent', 'pulsestyle_onevent y; '), ('ondetect', 'pulsestyle_ondetect y; ')])
    yield ('30_7', (4, 6), single, buf, {'a': '1'}, [(10, 'a', '0'), (11, 'a', '1')], (100, 100),
           styles)
    yield ('30_8', None, pair, lambda v: nand(v['a'], v['en']), {'a': '1', 'en': '0'},
           [(110, 'en', '1'), (112, 'a', '0')], (100, 100), styles)
    yield ('30_9', None, pair, lambda v: nand(v['a'], v['en']), {'a': '1', 'en': '0'},
           [(110, 'en', '1'), (114, 'a', '0')], (100, 100), styles)


def figure_cases():
    for title, delays, paths, function, initial, changes, percent, variants in figures():
        modules, body, lines = ['`timescale 1ns/1ns'], ['module top;'], []
        body.append('  reg ' + ', '.join(f"{s} = 1'b{v}" for s, v in initial.items()) + ';')
        for name, specify in variants:
            if delays is None:
                modules.append(f'module cell_{name}(input a, en, output y);\n  nand g(y, a, en);\n'
                               f'  specify {specify}(a => y) = 10; (en => y) = 14; endspecify\n'
                               'endmodule')
                body.append(f'  wire y_{name}; cell_{name} u_{name}(a, en, y_{name});')
                refs = paths
            else:
                modules.append(buffer_cell(f'cell_{name}', specify, f'({delays[0]}, {delays[1]})')
                               .rstrip('\n'))
                body.append(f'  wire y_{name}; cell_{name} u_{name}(a, y_{name});')
                refs = [dict(paths[0], delays=reference.table(delays))]
            body.append(f'  always @(y_{name}) $display("{name} %0t %b", $time, y_{name});')
            out = reference.run(initial, changes, function, refs, percent=percent,
                                on_detect='ondetect' in specify,
                                show_cancelled='showcancelled' in specify)
            now = 'x'
            for time, value in out:
                value = reference.logic(value)
                if value != now:
                    lines.append(f'{name} {time} {value}')
                now = value
        end = changes[-1][0] + 30
        body += ['  initial begin', *script_lines(changes, end), '  end', 'endmodule']
        lines.append('done')
        case = {'name': 'pulse_figure_' + title, 'source': '\n'.join(modules + body) + '\n',
                'expected_lines': lines}
        if percent != (100, 100):
            case['flags'] = flags(percent)
        yield case


def run_lines(paths, changes, label='y', **options):
    out = reference.run({'a': '0'}, changes, lambda v: drivers.buffer(v['a']), paths, **options)
    lines, now = [], 'x'
    for time, value in out:
        value = reference.logic(value)
        if value != now:
            lines.append(f'{label} {time} {value}')
        now = value
    return lines


# Pulses of width 1, 3 and 6 into a buffer of delay 10.
WIDTHS = [(20, 'a', '1'), (21, 'a', '0'), (41, 'a', '1'), (44, 'a', '0'), (64, 'a', '1'),
          (70, 'a', '0')]


def top(cells, changes, end):
    """A top that drives a into each named cell and prints its output."""
    body = ['module top;', "  reg a = 1'b0;"]
    for label, cell in cells:
        body.append(f'  wire {label}; {cell} u_{label}(a, {label});')
        body.append(f'  always @({label}) $display("{label} %0t %b", $time, {label});')
    body += ['  initial begin', *script_lines(changes, end), '  end', 'endmodule']
    return '\n'.join(body) + '\n'


def values():
    """The values of PATHPULSE$ (section 3): scaled from the module's time
    unit, chosen by --mintypmax, rounded as a delay; negative and unknown
    values are 0; one value gives both limits. slang gives both values the
    type of the first, so the unknown one is 4 bits wide, enough for the
    error limit 4."""
    path = [{'source': 'a', 'edge': 'any', 'delays': reference.table((10,))}]
    # 10 ns units at 1 ns: delay 1.0 is 10 ticks, the limits 0.2 and 0.5 are
    # 2 and 5.
    source = ('`timescale 10ns/1ns\n'
              'module scaled(input a, output y);\n  assign y = a;\n'
              '  specify specparam PATHPULSE$ = (0.2, 0.5); (a => y) = 1.0; endspecify\n'
              'endmodule\n`timescale 1ns/1ns\n' + top([('y', 'scaled')], WIDTHS, 100))
    yield {'name': 'pulse_value_scaled', 'source': source,
           'expected_lines': run_lines([dict(path[0], pulse=(2, 5))], WIDTHS) + ['done']}
    cells = ('`timescale 1ns/1ns\n' +
             buffer_cell('chosen', 'specparam PATHPULSE$ = (1:2:4, 3:5:7); ', '10') +
             buffer_cell('rounded', 'specparam PATHPULSE$ = (2.4, 4.6); ', '10') +
             buffer_cell('negative', 'specparam PATHPULSE$ = (-2, 5); ', '10') +
             buffer_cell('unknown', "specparam PATHPULSE$ = (4'bx, 4); ", '10') +
             buffer_cell('single', 'specparam PATHPULSE$ = 3; ', '10'))
    names = [('ch', 'chosen'), ('ro', 'rounded'), ('ne', 'negative'), ('un', 'unknown'),
             ('si', 'single')]
    for mode, chosen in (('typ', (2, 5)), ('max', (4, 7))):
        limits = {'ch': chosen, 'ro': (2, 5), 'ne': (0, 5), 'un': (0, 4), 'si': (3, 3)}
        lines = []
        for label, _ in names:
            lines += run_lines([dict(path[0], pulse=limits[label])], WIDTHS, label)
        yield {'name': f'pulse_values_{mode}', 'source': cells + top(names, WIDTHS, 100),
               'flags': [f'--mintypmax={mode}'], 'expected_lines': lines + ['done']}


REDECLARED = '[kirima-pulse-style-redeclared]'
IGNORED = '[kirima-pathpulse-ignored]'


def separate():
    figure7 = [(10, 'a', '0'), (11, 'a', '1')]
    # A second declaration of the same kind applies, with a warning.
    source = ('`timescale 1ns/1ns\n' +
              buffer_cell('leaf', 'pulsestyle_onevent y; pulsestyle_ondetect y; '
                          'noshowcancelled y; showcancelled y; ') +
              "module top; reg a = 1'b1; wire y; leaf u(a, y);\n"
              '  always @(y) $display("y %0t %b", $time, y);\n'
              "  initial begin #10 a = 1'b0; #1 a = 1'b1; #30 $display(\"done\"); end\n"
              'endmodule\n')
    out = reference.run({'a': '1'}, figure7, lambda v: drivers.buffer(v['a']),
                        [{'source': 'a', 'edge': 'any', 'delays': reference.table((4, 6))}],
                        on_detect=True, show_cancelled=True)
    yield {'name': 'pulse_redeclared', 'source': source,
           'expected_lines': [f'y {t} {v}' for t, v in out] + ['done'],
           'warnings': [f'a second pulse style declaration for this output; this one applies '
                        f'{REDECLARED}',
                        f'a second showcancelled declaration for this output; this one '
                        f'applies {REDECLARED}']}
    # A path's PATHPULSE$ that names a later input of its declaration is
    # ignored, with a warning: the delays filter as by default.
    path = [{'source': 'a', 'edge': 'any', 'delays': reference.table((10,))}]
    source = ('`timescale 1ns/1ns\nmodule leaf(input a, b, output y);\n  assign y = a & b;\n'
              '  specify (a, b *> y) = 10; specparam PATHPULSE$b$y = (0, 0); endspecify\n'
              'endmodule\n'
              "module top; reg a = 1'b0; wire y; leaf u(a, 1'b1, y);\n"
              '  always @(y) $display("y %0t %b", $time, y);\n'
              '  initial begin\n' + '\n'.join(script_lines(WIDTHS, 100)) + '\n  end\nendmodule\n')
    yield {'name': 'pulse_pathpulse_ignored', 'source': source,
           'expected_lines': run_lines(path, WIDTHS) + ['done'],
           'warnings': ['PATHPULSE$ names no module path declaration by its first input and '
                        f'first output; ignored (IEEE 1800-2023 30.7.1) {IGNORED}']}
    # The notes of --report-pulses (section 6), at the time each pulse is
    # detected: rejected (width 1), filtered (width 3), cancelled and shown.
    source = ('`timescale 1ns/1ns\n' +
              buffer_cell('filtering', 'specparam PATHPULSE$ = (2, 5); ', '10') +
              buffer_cell('hiding', '', '(4, 6)') +
              buffer_cell('showing', 'showcancelled y; ', '(4, 6)') +
              "module top; reg a = 1'b0, b = 1'b1; wire f, h, s;\n"
              '  filtering uf(a, f); hiding uh(b, h); showing us(b, s);\n'
              "  initial begin #20 a = 1'b1; #1 a = 1'b0; #20 a = 1'b1; #3 a = 1'b0;\n"
              "    #20 b = 1'b0; #1 b = 1'b1; #40 $display(\"done\"); end\nendmodule\n")
    yield {'name': 'pulse_report', 'source': source, 'flags': ['--report-pulses'],
           'expected_stdout': 'done\n',
           'notes': ['module path rejected a pulse at 21 ns (--report-pulses)',
                     'module path filtered a pulse to x at 44 ns (--report-pulses)',
                     'module path cancelled a pulse at 65 ns (--report-pulses)',
                     'module path showed a cancelled pulse as x at 65 ns (--report-pulses)']}


def errors():
    """Declaration errors (sections 3 and 5) and unsupported forms."""
    top_text = "module top; reg a = 1'b0; wire y; leaf u(a, y); endmodule\n"
    for name, specify, diagnostic in (
            ('error_below_reject', 'specparam PATHPULSE$ = (5, 2); (a => y) = 10; ',
             'PATHPULSE$ with an error limit below its reject limit (IEEE 1800-2023 30.7)'),
            ('style_after_path', '(a => y) = 10; pulsestyle_onevent y; ',
             'pulsestyle_onevent of an output after a module path declaration to it '
             '(IEEE 1800-2023 30.7.4)'),
            ('cancel_after_path', '(a => y) = 10; noshowcancelled y; ',
             'noshowcancelled of an output after a module path declaration to it '
             '(IEEE 1800-2023 30.7.4)')):
        source = ('`timescale 1ns/1ns\nmodule leaf(input a, output y);\n  assign y = a;\n'
                  f'  specify {specify}endspecify\nendmodule\n' + top_text)
        yield {'name': 'pulse_' + name, 'source': source, 'expected_exit': 2,
               'diagnostic': diagnostic}
    vector = ('`timescale 1ns/1ns\nmodule leaf(input [1:0] a, output [1:0] y);\n  assign y = a;\n'
              '  specify showcancelled y[1]; (a *> y) = 10; endspecify\nendmodule\n'
              "module top; reg [1:0] a = 2'b00; wire [1:0] y; leaf u(a, y); endmodule\n")
    yield {'name': 'pulse_unsupported_part', 'source': vector, 'expected_exit': 2,
           'diagnostic': 'unsupported: pulse style or showcancelled declared for part of a '
                         'module path destination'}
    # The option decides for the whole destination: nothing is partial.
    yield {'name': 'pulse_part_overridden', 'source': vector, 'flags': ['--show-cancelled=off'],
           'expected_stdout': ''}
    twice = ('`timescale 1ns/1ns\nmodule leaf(input a, output y);\n  assign y = a;\n'
             '  specify specparam PATHPULSE$ = 1; (a => y) = 10; endspecify\n'
             '  specify specparam PATHPULSE$ = 2; endspecify\nendmodule\n' + top_text)
    # The specparams of both blocks are in the module's scope (slang).
    yield {'name': 'pulse_error_twice', 'source': twice, 'expected_exit': 2,
           'diagnostic': "redefinition of 'PATHPULSE$'"}
    plain = ('`timescale 1ns/1ns\n' + buffer_cell('leaf', '') + top_text)
    for name, option, message in (
            ('reject_over', ['--pulse-reject=101'], '--pulse-reject=101 needs a whole number '
                                                     'from 0 to 100'),
            ('error_word', ['--pulse-error=most'], '--pulse-error=most needs a whole number '
                                                   'from 0 to 100'),
            ('style_word', ['--pulse-style=both'], '--pulse-style=both needs on-event or '
                                                   'on-detect'),
            ('cancel_word', ['--show-cancelled=yes'], '--show-cancelled=yes needs on or off'),
            ('error_below', ['--pulse-reject=60', '--pulse-error=40'],
             '--pulse-error needs a percentage no smaller than --pulse-reject')):
        yield {'name': 'pulse_option_' + name, 'source': plain, 'flags': option,
               'expected_exit': 2, 'stderr_lines': ['kirimasim: error: ' + message]}


def cases():
    yield from matrices()
    yield from figure_cases()
    yield from values()
    yield from separate()
    yield from errors()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = list(cases())
    for case in manifest:
        (args.output / (case['name'] + '.sv')).write_text(case['source'])
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(f'pulse control: exported {len(manifest)} cases')


if __name__ == '__main__':
    main()
