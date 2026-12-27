#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the P6 M3 and M4 timing-check matrices on the VM and on native code.

tools/gen_timing_check_eval_matrix.py (M3) and
tools/gen_negative_timing_matrix.py (M4, negative timing checks) give each
case: its source, its flags, and what the run must give, from
tools/timing_check_reference.py and the approved texts
(docs/notes/p6-timing-checks-proposal.md,
docs/notes/p6-negative-limits-proposal.md, CLI.md 2.2). Each case runs
with --tier=vm and with --tier=native.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
import bounded_run  # noqa: E402
import gen_negative_timing_matrix  # noqa: E402
import gen_timing_check_eval_matrix  # noqa: E402

TIERS = ('vm', 'native')
VIOLATION = re.compile(r'^(\S+):(\d+):(\d+): (warning|error): (timing violation in .*)$')


def judge(case, ran, directory):
    """None if the run gives the case's expected result, else the reason."""
    expected_exit = case.get('expected_exit', 0)
    if ran.returncode != expected_exit:
        return f'exit {ran.returncode}, expected {expected_exit}'
    if 'internal error' in ran.stderr:
        return 'internal error'
    diagnostic = case.get('diagnostic')
    if diagnostic is not None:
        if not re.search(r':\d+:\d+: error: unsupported: ' + re.escape(diagnostic), ran.stderr):
            return f'no positioned diagnostic {diagnostic!r}'
    if 'error' in case:
        line, column, message = case['error']
        file = case.get('file', case['name'] + '.sv')
        if f'{file}:{line}:{column}: error: {message}' not in ran.stderr.splitlines():
            return f'no error {message!r} at {line}:{column}'
    stdout = ran.stdout
    if 'stats' in case:
        last = stdout.rstrip('\n').splitlines()[-1] if stdout.strip() else '{}'
        counters = json.loads(last)
        for name, value in case['stats'].items():
            if counters.get(name) != value:
                return f'counter {name} is {counters.get(name)}, expected {value}'
    if 'result' in case:
        reports = json.loads((directory / 'result.json').read_text()).get('reports', {})
        for name, value in case['result'].items():
            if reports.get(name) != value:
                return f'result reports.{name} is {reports.get(name)}, expected {value}'
    if 'expected_lines' in case:
        if sorted(stdout.splitlines()) != sorted(case['expected_lines']):
            missing = sorted(set(case['expected_lines']) - set(stdout.splitlines()))
            extra = sorted(set(stdout.splitlines()) - set(case['expected_lines']))
            return f'lines differ: missing {missing[:8]}, unexpected {extra[:8]}'
    elif case.get('expected_stdout') is not None and stdout != case['expected_stdout']:
        return f'stdout {stdout[:2048]!r}, expected {case["expected_stdout"]!r}'
    lines = ran.stderr.splitlines()
    if 'expected_violations' in case:
        got = []
        for line in lines:
            match = VIOLATION.match(line)
            if match:
                if match[1] != case.get('file', case['name'] + '.sv'):
                    return f'violation at another file: {line}'
                got.append(match[5])
        if sorted(got) != sorted(case['expected_violations']):
            missing = sorted(set(case['expected_violations']) - set(got))
            extra = sorted(set(got) - set(case['expected_violations']))
            return (f'violations differ ({len(got)} for {len(case["expected_violations"])}): '
                    f'missing {missing[:6]}, unexpected {extra[:6]}')
        count = len(case['expected_violations'])
        end = [line for line in lines if re.match(r'kirimasim: (warning|error): \d+ timing violation', line)]
        if count and end != [f'kirimasim: warning: {count} timing violation' + ('s' if count != 1 else '')]:
            return f'end count {end}, expected {count}'
        if not count and end:
            return f'end count {end} without violations'
    if 'expected_warnings' in case:
        # Exactly these warnings of negative timing checks.
        got = sorted(line for line in lines if 'kirima-negative-timing-limit' in line)
        if got != sorted(case['expected_warnings']):
            return f'negative-limit warnings {got[:6]}, expected {case["expected_warnings"][:6]}'
    for expected in case.get('stderr_lines', []):
        if expected not in lines:
            return f'no stderr line {expected!r}'
    for pattern in case.get('stderr_patterns', []):
        if not re.search(pattern, ran.stderr):
            return f'stderr does not match {pattern!r}'
    for pattern in case.get('stderr_absent', []):
        if re.search(pattern, ran.stderr):
            return f'stderr matches {pattern!r}'
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True, type=Path)
    parser.add_argument('--report', type=Path)
    parser.add_argument('--case', action='append')
    parser.add_argument('--ports', choices=('nets', 'variables'),
                        help='only the cases whose terminals are of this kind')
    args = parser.parse_args()
    binary = str(args.kirimasim.resolve())
    every = [*gen_timing_check_eval_matrix.cases(), *gen_negative_timing_matrix.cases()]
    assert len({c['name'] for c in every}) == len(every)
    kind = {True: 'variables', False: 'nets'}
    selected = [c for c in every if (not args.case or c['name'] in args.case) and
                args.ports in (None, kind['input var ' in c['source']])]
    assert selected and (not args.case or set(args.case) == {c['name'] for c in selected})
    records = []
    failures = []
    for case in selected:
        for tier in TIERS:
            with tempfile.TemporaryDirectory(prefix='kirimasim-timing-checks-') as temp:
                directory = Path(temp)
                path = directory / case.get('file', case['name'] + '.sv')
                path.write_text(case['source'])
                for name, text in case.get('files', {}).items():  # an SDF file (P6 M6)
                    (directory / name).write_text(text)
                command = [binary, '--tier=' + tier, *case.get('flags', []), path.name]
                ran = bounded_run.run(command, cwd=directory, timeout=300)
                reason = judge(case, ran, directory)
            if reason:
                failures.append(f"{case['name']} ({tier}): {reason}\n{ran.stderr[:2048]}")
            records.append({'case': case['name'], 'tier': tier,
                            'source_sha256': hashlib.sha256(case['source'].encode()).hexdigest(),
                            'exit': ran.returncode, 'status': 'failed' if reason else 'passed'})
    if args.report:
        args.report.write_text(json.dumps(records, indent=2) + '\n')
    if failures:
        raise AssertionError('\n'.join(failures))
    scenarios = sum(c.get('scenarios', 1) for c in selected)
    print(f'P6 M3/M4: {len(records)} runs passed ({len(selected)} cases, {scenarios} scenarios, '
          f'on {len(TIERS)} tiers)')


if __name__ == '__main__':
    main()
