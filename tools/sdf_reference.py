#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""A plain reference annotator for SDF (P6 M6).

Written from the approved proposal (docs/notes/p6-sdf-proposal.md sections 2
to 10), IEEE 1800-2023 32 (Table 32-4, which repeats 30.5.1) and IEEE
1497-2001 5.4, as UNSPECIFIED_BEHAVIOR.md O17 reads them. It shares no code
with kirimasim: it takes the items as data, not text, works with exact
fractions, and gives what the log file of $sdf_annotate says of each row and
each warning (SYSTEM_TASKS.md 16), and the delays and limits that
module_path_reference.run then simulates.

A declaration is a dict: 'inputs' and 'outputs', lists of terminals
(name, msb, lsb, select) with the declared indices of the bits each names
and whether it was written with a select; 'connection' ('full' or
'parallel'); 'edge' ('any', 'posedge', 'negedge' or 'edge'); 'enable'
('always', 'condition' or 'ifnone'); 'condition', a tree of tuples
(see `matches`) or None when SDF cannot write it; 'delays', the transition
delays in ticks (a dict over ORDER); 'limits', each transition's
(reject, error) as ('percent', p) or ('ticks', n) pairs.

A timing check (section 7) is a dict: 'task' ('$setup' and the others);
'reference' and 'data' (None for $width and $period), terminals as above;
'reference_edges' and 'data_edges', the frozenset of transitions of 31.5
each event matches (empty for none), z written as x; 'reference_cond',
'data_cond', 'scond' and 'ccond', a condition tree, 'unwritable' for one
SDF cannot write, or None when there is none; 'limits', the one or two
limits in ticks; 'texts', the events as reports name them.
"""

from fractions import Fraction
import math

ORDER = ('01', '10', '0z', 'z1', '1z', 'z0', '0x', 'x1', '1x', 'x0', 'xz', 'zx')
# Table 30-3 (32-4): an x transition and the two it takes the least or most of.
X = {'0x': ('01', '0z', min), 'x1': ('01', 'z1', max), '1x': ('10', '1z', min),
     'x0': ('10', 'z0', max), 'xz': ('0z', '1z', max), 'zx': ('z1', 'z0', min)}
# Which of 1, 2, 3 or 6 values gives each of the first six transitions.
SOURCE = {1: (0, 0, 0, 0, 0, 0), 2: (0, 1, 0, 0, 1, 1), 3: (0, 1, 2, 0, 2, 1),
          6: (0, 1, 2, 3, 4, 5)}


def bits(terminal):
    """The declared indices of a terminal's bits, least significant first."""
    _, msb, lsb, _ = terminal
    step = 1 if msb >= lsb else -1
    return [lsb + step * k for k in range(abs(msb - lsb) + 1)]


def rows(declaration):
    """The pairs of bits of a declaration, in the order the kernel keeps
    them: each input, each output, each destination bit, each source bit
    (30.4.5); an edge-sensitive path takes its source's least significant
    bit (30.4.3)."""
    made = []
    for i, source in enumerate(declaration['inputs']):
        for o, destination in enumerate(declaration['outputs']):
            sb, db = bits(source), bits(destination)
            for k, d in enumerate(db):
                if declaration['edge'] != 'any':
                    pairs = [sb[0]]
                elif declaration['connection'] == 'parallel':
                    pairs = [sb[k]]
                else:
                    pairs = sb
                for s in pairs:
                    made.append({'input': i, 'output': o, 'source': s, 'destination': d})
    return made


def half_up(x):
    """Round half away from zero, as the kernel does."""
    return math.floor(x + Fraction(1, 2)) if x >= 0 else -math.floor(-x + Fraction(1, 2))


class Options:
    """mtm_spec's member (0, 1, 2), scale_factors and scale_type's base
    (None for FROM_MTM)."""

    def __init__(self, member=1, scale=(1, 1, 1), base=None):
        self.member, self.scale, self.base = member, tuple(Fraction(s) for s in scale), base

    def select(self, value):
        """The member of a value (a triple of Fractions or Nones, or None
        for an empty value), scaled; None when empty."""
        if value is None:
            return None
        x = value[self.member if self.base is None else self.base]
        return None if x is None else x * self.scale[self.member]


def to_ticks(x, timescale, precision, global_precision):
    """A time of 10**timescale seconds, rounded to the module's precision,
    in ticks of the global precision (section 4)."""
    rounded = half_up(x * Fraction(10) ** (timescale - precision))
    return rounded * 10 ** (precision - global_precision)


def spread(values):
    """The twelve transitions of 1, 2, 3, 6 or 12 values, None for those
    that an empty value gives or whose minimum or maximum names one."""
    if len(values) == 12:
        return dict(zip(ORDER, values))
    made = {t: values[i] for t, i in zip(ORDER[:6], SOURCE[len(values)])}
    for t, (a, b, f) in X.items():
        made[t] = None if made[a] is None or made[b] is None else f(made[a], made[b])
    return made


def length(n):
    return n if n in (1, 2, 3) else 6 if n <= 6 else 12


def limit_ticks(limit, delay):
    kind, value = limit
    return value if kind == 'ticks' else -(-value * delay // 100)


class Cell:
    """The paths of one instance and the state of their rows."""

    def __init__(self, name, declarations, precision, global_precision, percent=(100, 100),
                 checks=()):
        self.name, self.precision, self.global_precision = name, precision, global_precision
        self.percent = percent
        self.checks = [dict(c, limits=list(c['limits'])) for c in checks]
        self.paths = []
        for d in declarations:
            path = dict(d)
            path['rows'] = []
            for r in rows(d):
                r = dict(r)
                r['delays'] = dict(d['delays'])
                r['limits'] = {t: d['limits'][t] for t in ORDER}
                path['rows'].append(r)
            self.paths.append(path)

    def row_name(self, path, row):
        def bit(t, i):
            name, msb, lsb, select = t
            return f'{name}[{i}]' if select or msb != lsb else name
        return (f'{self.name}.({bit(path["inputs"][row["input"]], row["source"])} => '
                f'{bit(path["outputs"][row["output"]], row["destination"])})')

    def log_line(self, path, row):
        def text(t):
            kind, value = row['limits'][t][0 if part == 'reject' else 1]
            return f'{value}%' if kind == 'percent' else str(value)
        line = f'{self.row_name(path, row)}: delays = ' + ' '.join(str(row['delays'][t])
                                                                    for t in ORDER)
        for part in ('reject', 'error'):
            line += f', {part} = ' + ' '.join(text(t) for t in ORDER)
        return line


def within(port_bits, index):
    """Whether a row's bit is among those an SDF port names: None for the
    whole port, (msb, lsb) otherwise."""
    if port_bits is None:
        return True
    return min(port_bits) <= index <= max(port_bits)


def matches(sdf, design):
    """Structural equality of two condition trees (section 9): tuples
    ('signal', name, bits) with bits None, (i,) or (i, j); ('constant',
    value); ('constname', name, value) for SDF's b0/b1 spellings; and
    (operator, operand, ...)."""
    if sdf[0] == 'constname':
        if design[0] == 'constant':
            return design[1] == sdf[2]
        return design[0] == 'signal' and design[1] == sdf[1] and design[2] is None
    if sdf[0] != design[0] or len(sdf) != len(design):
        return False
    if sdf[0] in ('signal', 'constant'):
        return sdf[1:] == design[1:]
    return all(matches(a, b) for a, b in zip(sdf[1:], design[1:]))


def iopath_rows(cell, item):
    """The rows an IOPATH or PATHPULSE names (section 6)."""
    found = []
    for path in cell.paths:
        if not item.get('all'):
            edge = item.get('edge')
            if edge in ('posedge', 'negedge') and path['edge'] != edge:
                continue
            cond = item.get('cond')
            if cond == 'else' and path['enable'] != 'ifnone':
                continue
            if cond not in (None, 'else') and (path['enable'] != 'condition' or
                                               path['condition'] is None or
                                               not matches(cond, path['condition'])):
                continue
        for row in path['rows']:
            if not item.get('all'):
                if path['inputs'][row['input']][0] != item['from'] or \
                        path['outputs'][row['output']][0] != item['to']:
                    continue
                if not within(item.get('from_bits'), row['source']) or \
                        not within(item.get('to_bits'), row['destination']):
                    continue
            found.append((path, row))
    return found


def annotate_iopath(cell, row, item, options, timescale):
    """New delays and limits of a row (section 5), or the problem."""
    values = item['values']
    n = len(values)
    tick = lambda x: None if x is None else to_ticks(x, timescale, cell.precision,
                                                     cell.global_precision)
    given = [tick(options.select(v['delay'])) for v in values]
    given += [None] * (length(n) - n)
    inc = spread(given)
    old = dict(row['delays'])
    new = dict(old)
    for t in ORDER:
        if inc[t] is not None:
            new[t] = max(0, old[t] + inc[t] if item['increment'] else inc[t])
    limits = dict(row['limits'])
    computed = {}

    def limit(value, current, old_delay):
        x = tick(options.select(value))
        if x is None:
            return None
        return max(0, limit_ticks(current, old_delay) + x if item['increment'] else x)

    direct = ORDER if length(n) == 12 else ORDER[:6]
    for k, t in enumerate(direct):
        i = k if length(n) == 12 else SOURCE[length(n)][k]
        if i >= n:
            continue
        v = values[i]
        if v['count'] == 1:
            if inc[t] is None:
                continue
            computed[t] = (-(-cell.percent[0] * new[t] // 100), -(-cell.percent[1] * new[t] // 100))
            continue
        r = limit(v['reject'], limits[t][0], old[t])
        e = limit(v['error'], limits[t][1], old[t])
        computed[t] = (r, e)
    if length(n) != 12:
        for t, (a, b, f) in X.items():
            if a in computed and b in computed:
                r = None if computed[a][0] is None or computed[b][0] is None else \
                    f(computed[a][0], computed[b][0])
                e = None if computed[a][1] is None or computed[b][1] is None else \
                    f(computed[a][1], computed[b][1])
                computed[t] = (r, e)
    for t, (r, e) in computed.items():
        reject, error = limits[t]
        if r is not None:
            reject = ('ticks', r)
        if e is not None:
            error = ('ticks', e)
        limits[t] = (reject, error)
    for t in ORDER:
        if limit_ticks(limits[t][1], new[t]) < limit_ticks(limits[t][0], new[t]):
            return 'an error limit below its reject limit'
    return new, limits


def annotate_pulse(cell, row, item, options, timescale):
    percent = item['kind'] == 'PATHPULSEPERCENT'
    values = []
    for v in item['pulse']:
        x = options.select(v) if not percent else (
            None if v is None else v[options.member if options.base is None else options.base])
        if x is None:
            values.append(None)
        elif percent:
            values.append(('percent', half_up(min(max(x, 0), 100))))
        else:
            values.append(('ticks', max(0, to_ticks(x, timescale, cell.precision,
                                                    cell.global_precision))))
    reject = values[0]
    error = values[1] if len(values) == 2 else values[0]
    limits = dict(row['limits'])
    for t in ORDER:
        r, e = limits[t]
        limits[t] = (reject or r, error or e)
    for t in ORDER:
        if limit_ticks(limits[t][1], row['delays'][t]) < limit_ticks(limits[t][0],
                                                                     row['delays'][t]):
            return 'an error limit below its reject limit'
    return dict(row['delays']), limits


# Table 32-2: for each SDF check, the tasks it annotates and, for each, the
# pairs (limit of the task, value of the SDF check).
TABLE_32_2 = {
    'SETUP': {'$setup': [(0, 0)], '$setuphold': [(0, 0)]},
    'HOLD': {'$hold': [(0, 0)], '$setuphold': [(1, 0)]},
    'SETUPHOLD': {'$setup': [(0, 0)], '$hold': [(0, 1)], '$setuphold': [(0, 0), (1, 1)]},
    'RECOVERY': {'$recovery': [(0, 0)], '$recrem': [(0, 0)]},
    'REMOVAL': {'$removal': [(0, 0)], '$recrem': [(1, 0)]},
    'RECREM': {'$recovery': [(0, 0)], '$removal': [(0, 1)], '$recrem': [(0, 0), (1, 1)]},
    'SKEW': {'$skew': [(0, 0)], '$timeskew': [(0, 0)]},
    'BIDIRECTSKEW': {'$fullskew': [(0, 0), (1, 1)]},
    'WIDTH': {'$width': [(0, 0)]},
    'PERIOD': {'$period': [(0, 0)]},
    'NOCHANGE': {'$nochange': [(0, 0), (1, 1)]},
}
# 1497 5.5.4 to 5.5.6: these name the data event first.
DATA_FIRST = ('SETUP', 'HOLD', 'SETUPHOLD')
# The transitions of an SDF edge, z written as x as 31.5 counts it.
SDF_EDGES = {'posedge': frozenset({'01', '0x', 'x1'}), 'negedge': frozenset({'10', '1x', 'x0'}),
             '01': frozenset({'01'}), '10': frozenset({'10'}), '0z': frozenset({'0x'}),
             'z1': frozenset({'x1'}), '1z': frozenset({'1x'}), 'z0': frozenset({'x0'})}
TWO_LIMITS = ('$setuphold', '$recrem', '$fullskew', '$nochange')


def port_names(port, terminal):
    """A port of a check names a terminal by its name and, when it gives
    bits, by exactly the terminal's bits."""
    name, msb, lsb, _ = terminal
    if port['name'] != name:
        return False
    if port.get('bits') is None:
        return True
    given = port['bits'] if len(port['bits']) == 2 else (port['bits'][0],) * 2
    return sorted(given) == sorted((msb, lsb))


def condition_holds(sdf, design):
    """A condition the SDF gives names only an event or check with a
    condition that it matches; none names any."""
    if sdf is None:
        return True
    return design not in (None, 'unwritable') and matches(sdf, design)


def event_matches(port, check, role):
    if not port_names(port, check[role]):
        return False
    if port.get('edge') and SDF_EDGES[port['edge']] != check[role + '_edges']:
        return False
    return condition_holds(port.get('cond'), check[role + '_cond'])


def check_line(cell, check):
    """The log line of a check: its events in the order of the task's
    arguments, $setup naming the data event first."""
    reference, data = check['texts']
    events = reference if check['data'] is None else (
        f'{data}, {reference}' if check['task'] == '$setup' else f'{reference}, {data}')
    count = 2 if check['task'] in TWO_LIMITS else 1
    limits = ' '.join(str(x) for x in check['limits'][:count])
    return f'{cell.name}.{check["task"]}({events}): limits = {limits}'


def apply_check(cell, item, options, timescale):
    """Annotate a TIMINGCHECK item (section 7): gives (log lines,
    warnings)."""
    kind, text = item['check'], item['text']
    chosen = [options.select(v) for v in item['values']]
    # A negative SKEW names the checks whose reference is its second port.
    reverse = kind == 'SKEW' and chosen[0] is not None and chosen[0] < 0
    if len(item['ports']) == 1:
        roles = ['reference']
    else:
        roles = ['data', 'reference'] if kind in DATA_FIRST else ['reference', 'data']
        if reverse:
            roles.reverse()
    targets = [c for c in cell.checks
               if c['task'] in TABLE_32_2[kind] and
               (len(roles) == 1 or c['data'] is not None) and
               all(event_matches(p, c, r) for p, r in zip(item['ports'], roles)) and
               condition_holds(item.get('scond'), c['scond']) and
               condition_holds(item.get('ccond'), c['ccond'])]
    if not targets:
        return [], [f'{text}: no timing check of {cell.name} matches; not annotated']
    made, zeroed = [], []
    for check in targets:
        limits = list(check['limits'])
        zero = False
        for limit, v in TABLE_32_2[kind][check['task']]:
            if chosen[v] is None:
                continue  # an empty value keeps the limit
            x = to_ticks(chosen[v], timescale, cell.precision, cell.global_precision)
            if reverse:
                x = -x
            if abs(x) >= 2 ** 63:
                return [], [f'{text}: a limit of 2^63 ticks or more; not annotated']
            if x < 0 and not (check['task'] == '$nochange' and limit == 0):
                if check['task'] == '$nochange':
                    return [], [f'{text}: a negative end offset of $nochange is not supported; '
                                'not annotated']
                zero, x = True, 0  # O11
            limits[limit] = x
        made.append((check, limits))
        if zero:
            zeroed.append(check['task'])
    warnings = []
    for task in zeroed:
        warning = f'{text}: negative limit of {task} used as 0'
        if task in ('$setuphold', '$recrem'):
            warning += '; --negative-timing-checks=on uses it'
        warnings.append(warning + ' [kirima-negative-timing-limit]')
    lines = []
    for check, limits in made:
        check['limits'] = limits
        lines.append(check_line(cell, check))
    return lines, warnings


def apply(cell, item, options, timescale):
    """Annotate one item of a cell; gives (log lines, warnings), each
    without its position."""
    if item['kind'] == 'TIMINGCHECK':
        return apply_check(cell, item, options, timescale)
    if item['kind'] == 'IOPATH' and item.get('edge') not in (None, 'posedge', 'negedge'):
        return [], [f'{item["text"]}: an edge of 01, 10, 0z, z1, 1z or z0 matches no module '
                    'path; not annotated']
    found = iopath_rows(cell, item)
    if not found:
        return [], [f'{item["text"]}: no module path of {cell.name} matches; not annotated']
    updates = []
    for path, row in found:
        made = (annotate_iopath if item['kind'] == 'IOPATH' else annotate_pulse)(
            cell, row, item, options, timescale)
        if isinstance(made, str):
            return [], [f'{item["text"]}: {made}; not annotated']
        updates.append((path, row, made))
    lines = []
    for path, row, (delays, limits) in updates:
        row['delays'], row['limits'] = delays, limits
        lines.append(cell.log_line(path, row))
    return lines, []
