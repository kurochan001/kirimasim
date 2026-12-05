#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the P6 M5 matrices of charge storage on the VM and on native code.

tools/gen_charge_matrix.py: trireg nets alone, their decay, the delays
declared on them, forces, the ports of Table 23-1 and the forms that wait
for later steps. tools/gen_charge_network_matrix.py: capacitive networks
joined by each kind of switch, and designs written anew after the figures
of 6.6.4 and 28.16.2.2. Each case runs with --tier=vm and with --tier=native, and
both must give the expected result; run_specify_p6_tests.judge() judges it.
"""
import argparse
import hashlib
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import bounded_run  # noqa: E402
import gen_charge_matrix  # noqa: E402
import gen_charge_network_matrix  # noqa: E402
from run_specify_p6_tests import judge  # noqa: E402

TIERS = ('vm', 'native')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True, type=Path)
    parser.add_argument('--report', type=Path)
    parser.add_argument('--case', action='append')
    args = parser.parse_args()
    binary = str(args.kirimasim.resolve())
    every = list(gen_charge_matrix.cases()) + list(gen_charge_network_matrix.cases())
    assert len({c['name'] for c in every}) == len(every)
    selected = [c for c in every if not args.case or c['name'] in args.case]
    assert selected and (not args.case or set(args.case) == {c['name'] for c in selected})
    records = []
    failures = []
    with tempfile.TemporaryDirectory(prefix='kirimasim-charge-') as temp:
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
    print(f'P6 M5: {len(records)} runs passed ({len(selected)} cases on {len(TIERS)} tiers)')


if __name__ == '__main__':
    main()
