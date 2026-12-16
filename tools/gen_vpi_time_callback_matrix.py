#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of P5.6 slice 1 (VPI_SPEC.md, "Time callbacks in every region,
read-only writes and control"): callback reason x time format x the place of
the registration x the time asked for, then writes in the read-only part,
element value changes and simulation control.

Each design is a ladder: every 10 ticks one process prints `active` and
toggles a variable with a nonblocking assignment, whose change prints `nba`.
The model below is written from the region order of IEEE 1800-2023 4.4 and
4.5 and the rules of the specification, and shares no code with kirimasim: it
runs the regions of each time slot with queues and says where each callback
runs or that its registration fails. tests/probes/vpi/time_callbacks.c is the
library; tests/cli/run_vpi_time_callback_tests.py runs the cases."""

import argparse
from collections import deque
import json
from pathlib import Path

REASONS = {'after_delay': 9, 'start': 5, 'nba': 30, 'rw': 6, 'end': 31, 'ro': 7}
ABSOLUTE = ('start', 'end')
REGION = {'after_delay': 'PreActive', 'start': 'PreActive', 'nba': 'PreNba', 'rw': 'PostNba',
          'end': 'PrePostponed', 'ro': 'Postponed'}
ACTIVE_PART = ('Active', 'Inactive', 'PreNba', 'Nba', 'PostNba')
REGIONS = ('PreActive', *ACTIVE_PART, 'PrePostponed', 'Postponed')
# `timescale 1ns/100ps: a unit of the module is 10 ticks of the precision.
# Without an object, a callback asked for inside another reads the finest
# precision, so there a unit is one tick.
TICKS_PER_UNIT = 10
STEPS = 5
CHAIN_AT = 20
LEVEL_ERROR = 3  # vpiError


class Model:
    """The regions of IEEE 1800-2023 4.5 that the ladder and the callbacks use."""

    def __init__(self):
        self.out = []
        self.now = 0
        self.seq = 0
        self.future = {}
        self.queues = {r: deque() for r in REGIONS}
        self.begun = False
        self.pre_active_done = False
        self.postponed = False
        self.in_start = 0

    def schedule(self, region, action, delay):
        if delay == 0:
            self.queues[region].append(action)
        else:
            self.future.setdefault(self.now + delay, []).append((self.seq, region, action))
            self.seq += 1

    def register(self, tag, reason, ticks, action=None):
        """vpi_register_cb of a time callback; ticks is the time it reads."""
        if reason in ABSOLUTE:
            if ticks < self.now:
                return self.reject(tag)
            delay = ticks - self.now
        else:
            delay = ticks
        if delay == 0:
            if self.postponed:
                return self.reject(tag)
            if reason == 'start' and self.begun and not self.in_start:
                return self.reject(tag)
        region = REGION[reason]
        # Asked for with no delay after the Pre-Active region has run: an
        # event of the active region set (SCHEDULER_SPEC.md 17.2).
        if delay == 0 and region == 'PreActive' and self.pre_active_done:
            region = 'Active'
        self.schedule(region, Callback(tag, reason, action), delay)

    def reject(self, tag):
        self.out.append(f'{self.now} rejected{tag} level={LEVEL_ERROR}')

    def run_region(self, region):
        queue = self.queues[region]
        while queue:
            queue.popleft()(self)

    def run_slot(self):
        self.begun = True
        self.run_region('PreActive')
        self.pre_active_done = True
        while any(self.queues[r] for r in (*ACTIVE_PART, 'PrePostponed')):
            while any(self.queues[r] for r in ACTIVE_PART):
                self.run_region('Active')
                for r in ACTIVE_PART[1:]:
                    if self.queues[r]:
                        self.queues['Active'].extend(self.queues[r])
                        self.queues[r].clear()
                        break
            self.run_region('PrePostponed')
        self.postponed = True
        self.run_region('Postponed')
        self.postponed = False
        self.pre_active_done = False

    def run(self):
        while True:
            self.run_slot()
            if not self.future:
                return self.out
            self.now = min(self.future)
            self.begun = False
            for _, region, action in sorted(self.future.pop(self.now), key=lambda f: f[0]):
                self.queues[region].append(action)


class Callback:
    def __init__(self, tag, reason, action):
        self.tag, self.reason, self.action = tag, reason, action

    def __call__(self, m):
        m.in_start += self.reason == 'start'
        if self.action:
            self.action(m)
        else:
            m.out.append(f'{m.now} cb{self.tag}')
        m.in_start -= self.reason == 'start'


def ladder(m, steps, before=None):
    """The ladder's process: setup[k] runs after the k-th `active` line."""
    before = before or {}

    def step(k):
        def run(m):
            if k:
                m.out.append(f'{m.now} active')
            for f in before.get(k, ()):
                f(m)
            if k:
                # v <= !v: the update wakes the `always @(v)` in the Active region.
                m.schedule('Nba', lambda m: m.schedule('Active', lambda m: m.out.append(f'{m.now} nba'), 0), 0)
            if k < steps:
                m.schedule('Active', step(k + 1), 10)
        return run
    m.queues['Active'].append(step(0))


def value_of(ticks, form, scale):
    return ticks // scale if form == 'scaled' else ticks


def time_cases():
    """reason x format x place x time: (name, source, expected, plusargs)."""
    places = ['task_0', 'task_10'] + [f'from_{q}' for q in REASONS]
    for reason, code in REASONS.items():
        for form in ('sim', 'scaled'):
            for place in places:
                now = {'task_0': 0, 'task_10': 10}.get(place, CHAIN_AT)
                scale = TICKS_PER_UNIT if place.startswith('task') and form == 'scaled' else 1
                times = {'now': now if reason in ABSOLUTE else 0,
                         'next': now + 10 if reason in ABSOLUTE else 10}
                if reason in ABSOLUTE and now:
                    times['past'] = now - 10
                for label, ticks in times.items():
                    tag = 1
                    value = value_of(ticks, form, scale)
                    f = 1 if form == 'scaled' else 0
                    m = Model()
                    if place.startswith('task'):
                        call = f'$tc_at({code}, {f}, {value}, {tag});'
                        k = 0 if place == 'task_0' else 1
                        setup = {k: [lambda m, t=ticks: m.register(tag, reason, t)]}
                    else:
                        first = place.removeprefix('from_')
                        call = f'$tc_chain({REASONS[first]}, {CHAIN_AT}, {code}, {f}, {value}, {tag});'
                        k = 0

                        def relay(m, t=ticks):
                            m.out.append(f'{m.now} via{tag}')
                            m.register(tag, reason, t)
                        setup = {0: [lambda m: m.register(None, first, CHAIN_AT, relay)]}
                    ladder(m, STEPS, setup)
                    expected = m.run()
                    yield (f'{reason}_{form}_{place}_{label}', design({k: call}), expected, [])


def design(calls):
    lines = ['`timescale 1ns/100ps', 'module top;', '  bit v;', '  always @(v) $tc_mark(2);',
             '  initial begin']
    if 0 in calls:
        lines.append('    ' + calls[0])
    for k in range(1, STEPS + 1):
        lines.append('    #1; $tc_mark(1);' + (' ' + calls[k] if k in calls else '') + ' v <= !v;')
    lines += ['  end', 'endmodule']
    return '\n'.join(lines) + '\n'


def island_variant(source):
    """The same ladder with its nonblocking assignment made by a process
    that tier 2 can run as an island; the model's lines do not change."""
    out = source.replace(' v <= !v;\n', ' c = !c;\n')
    return out.replace('  always @(v) $tc_mark(2);',
                       '  bit c;\n  always @(c) v <= !v;\n  always @(v) $tc_mark(2);')


def startup_case():
    """Callbacks asked for before time 0 begins: two from the end of
    compilation (registered before the run), three from the start of
    simulation (registered at the run's start, before its first slot)."""
    m = Model()
    for tag, reason, ticks in [(80, 'start', 0), (84, 'start', 10), (81, 'end', 0),
                               (82, 'nba', 0), (83, 'start', 0)]:
        m.register(tag, reason, ticks)
    ladder(m, STEPS)
    return ('startup_before_time_0', design({}), m.run(), ['+tc_startup'])


# vpi_put_value flags: no delay, the three delays, force and release.
FLAGS = {'nodelay': 1, 'inertial': 2, 'transport': 3, 'pure_transport': 4, 'force': 5, 'release': 6}


def write_cases():
    for target, declaration in (('variable', 'logic w = 0;'), ('net', 'wire w = 0;')):
        for name, flag in FLAGS.items():
            source = (f'`timescale 1ns/1ns\nmodule top;\n  {declaration}\n  initial begin\n'
                      f'    #1; $tc_write(w, {flag});\n    #1 $display("w=%b", w);\n'
                      '    #1 $display("w=%b", w);\n  end\nendmodule\n')
            expected = [f'1 write flag={flag} null=1 level={LEVEL_ERROR}', 'w=0', 'w=0']
            yield (f'readonly_write_{target}_{name}', source, expected, [])


# Element value changes: the array, how the element is found, the container.
ARRAYS = {'int': ('int', '[4]', 0), 'logic': ('logic [7:0]', '[0:3]', 0),
          'bit_offset': ('bit [3:0]', '[1:4]', 1)}


def element_cases():
    for array, (kind, dims, low) in ARRAYS.items():
        for lookup in ('index', 'iteration'):
            if lookup == 'iteration' and low:
                continue
            for container in ('module', 'generate'):
                watched = low + 1
                other = low
                values = [1, 2, 3, 4]
                scope = 'top.g' if container == 'generate' else 'top'
                body = [f'$tc_elem("{scope}.a", {watched}, {int(lookup == "iteration")}, 1);',
                        f'#1 a[{other}] = 5;', f'#1 a[{watched}] = 7;', f'#1 a[{watched}] <= 9;',
                        f'#1 a[{watched}] = 9;', "#1 a = '{" + ', '.join(map(str, values)) + "};",
                        f'#1 a[{watched + 1}] = 6;', f'#1 a[{watched}] = 0;']
                inner = (f'  {kind} a{dims};\n  initial begin\n' +
                         ''.join(f'    {s}\n' for s in body) + '  end\n')
                if container == 'generate':
                    inner = '  if (1) begin : g\n' + inner + '  end\n'
                source = '`timescale 1ns/1ns\nmodule top;\n' + inner + 'endmodule\n'
                expected = ['2 elem1 7', '3 elem1 9', f'5 elem1 {values[watched - low]}',
                            '7 elem1 0']
                yield (f'element_{array}_{lookup}_{container}', source, expected, [])


def cases():
    yield from time_cases()
    yield startup_case()
    yield from write_cases()
    yield from element_cases()


# vpi_control against the system task it stands for (VPI_SPEC.md,
# "Simulation control"): operation x level x --stop.
def control_cases():
    for operation, task, code in (('stop', '$stop', 66), ('finish', '$finish', 67)):
        for level in (0, 1, 2):
            for action in (('finish', 'ignore', 'error') if operation == 'stop' else ('finish',)):
                def source(call):
                    return f'module top; initial begin {call}; $display("same"); #1 $display("later"); end endmodule\n'
                yield (f'control_{operation}_{level}_{action}', source(f'$tc_control({code}, {level})'),
                       source(f'{task}({level})'), [f'--stop={action}'])

    # 9.2.3, 38.4: control during finalization, including a nested call
    # and both exhaustion and explicit termination of the active process.
    for operation, task, code in (('stop', '$stop', 66), ('finish', '$finish', 67)):
        for action in (('finish', 'ignore') if operation == 'stop' else ('finish',)):
            for place in ('direct', 'function'):
                for ending, end in (('empty', ''), ('finish', '$finish(0);')):
                    def final_source(call):
                        body = call + '; $display("after call");'
                        decl = ''
                        if place == 'function':
                            decl = f'function void inner(); {body} endfunction'
                            body = 'inner();'
                        return (f'module top; {decl} initial begin #5; {end} end '
                                f'final begin $display("in final"); {body} '
                                '$display("after body"); end endmodule\n')
                    yield (f'final_{operation}_{action}_{place}_{ending}',
                           final_source(f'$tc_control({code}, 0)'), final_source(task + '(0)'),
                           [f'--stop={action}'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, help='write the cases here as JSON')
    args = parser.parse_args()
    rows = [dict(name=n, source=s, expected=e, plusargs=p) for n, s, e, p in cases()]
    if args.output:
        args.output.write_text(json.dumps(rows, indent=1) + '\n')
    print(f'{len(rows)} cases, {len(list(control_cases()))} control cases')


if __name__ == '__main__':
    main()
