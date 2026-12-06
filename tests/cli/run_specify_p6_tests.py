#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the P6 M1, M1a, M2, M3a and M8 matrices on the VM and on native code.

tools/gen_pulse_control_matrix.py: pulse control at module path outputs
(M2). tools/gen_specify_edge_matrix.py: conditional edge-sensitive paths and
ifnone. tools/gen_module_path_matrix.py: destinations and the drivers inside
and outside their cells, vector and select terminals, and the errors of
section 7 of the M1 proposal. tools/gen_timing_check_matrix.py: --timing-checks
and the delayed signals. tools/gen_net_delay_matrix.py: delays declared on
nets. tools/gen_path_join_matrix.py: path destinations joined to other nets
(M8 step 1). Each case runs with --tier=vm and with --tier=native, and both
must give the expected result.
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
import gen_module_path_matrix  # noqa: E402
import gen_net_delay_matrix  # noqa: E402
import gen_path_join_matrix  # noqa: E402
import gen_pulse_control_matrix  # noqa: E402
import gen_specify_edge_matrix  # noqa: E402
import gen_timing_check_matrix  # noqa: E402

TIERS = ('vm', 'native')


def judge(case, ran, path):
    """None if the run gives the case's expected result, else the reason."""
    expected_exit = case.get('expected_exit', 0)
    if ran.returncode != expected_exit:
        return f'exit {ran.returncode}, expected {expected_exit}'
    if 'internal error' in ran.stderr:
        return 'internal error'
    if expected_exit == 0 and 'error:' in ran.stderr:
        return 'an error was reported'
    diagnostic = case.get('diagnostic')
    if diagnostic is not None:
        if diagnostic not in ran.stderr:
            return f'no diagnostic {diagnostic!r}'
        if not re.search(re.escape(path.name) + r':\d+:\d+: error:', ran.stderr):
            return 'the error has no position'
    note = case.get('note')
    if note is not None and not re.search(
            re.escape(path.name) + r':\d+:\d+: note: ' + re.escape(note), ran.stderr):
        return f'no note {note!r} with a position'
    for kind in ('note', 'warning'):
        for text in case.get(kind + 's', []):
            if not re.search(re.escape(path.name) + r':\d+:\d+: ' + kind + ': ' +
                             re.escape(text) + '$', ran.stderr, re.MULTILINE):
                return f'no {kind} {text!r} with a position'
    for line in case.get('stderr_lines', []):
        if line not in ran.stderr.splitlines():
            return f'no line {line!r} on stderr'
    if 'expected_lines' in case:
        # Instances that change in one time slot print in no set order.
        if sorted(ran.stdout.splitlines()) != sorted(case['expected_lines']):
            missing = sorted(set(case['expected_lines']) - set(ran.stdout.splitlines()))
            extra = sorted(set(ran.stdout.splitlines()) - set(case['expected_lines']))
            return f'lines differ: missing {missing[:8]}, unexpected {extra[:8]}'
    elif case.get('expected_stdout') is not None and ran.stdout != case['expected_stdout']:
        return f'stdout {ran.stdout[:2048]!r}, expected {case["expected_stdout"]!r}'
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True, type=Path)
    parser.add_argument('--report', type=Path)
    parser.add_argument('--case', action='append')
    args = parser.parse_args()
    binary = str(args.kirimasim.resolve())
    every = [*gen_specify_edge_matrix.cases(), *gen_module_path_matrix.cases(),
             *gen_net_delay_matrix.cases(), *gen_timing_check_matrix.cases(),
             *gen_pulse_control_matrix.cases(), *gen_path_join_matrix.cases()]
    assert len({c['name'] for c in every}) == len(every)
    selected = [c for c in every if not args.case or c['name'] in args.case]
    assert selected and (not args.case or set(args.case) == {c['name'] for c in selected})
    records = []
    failures = []
    with tempfile.TemporaryDirectory(prefix='kirimasim-specify-p6-') as temp:
        directory = Path(temp)
        for case in selected:
            path = directory / (case['name'] + '.sv')
            path.write_text(case['source'])
            for tier in TIERS:
                command = [binary, '--tier=' + tier, *case.get('flags', []), path.name]
                ran = bounded_run.run(command, cwd=directory, timeout=120)
                reason = judge(case, ran, path)
                if reason:
                    failures.append(f"{case['name']} ({tier}): {reason}\n{ran.stderr[:2048]}")
                records.append({'case': case['name'], 'tier': tier,
                                'source_sha256': hashlib.sha256(case['source'].encode()).hexdigest(),
                                'exit': ran.returncode, 'status': 'failed' if reason else 'passed'})
    if args.report:
        args.report.write_text(json.dumps(records, indent=2) + '\n')
    if failures:
        raise AssertionError('\n'.join(failures))
    print(f'P6 M1/M1a/M2/M3a/M8: {len(records)} runs passed ({len(selected)} cases on {len(TIERS)} tiers)')


if __name__ == '__main__':
    main()
