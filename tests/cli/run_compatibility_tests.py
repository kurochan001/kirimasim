#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Check the approved slang mode delegation and strict executable writer boundary."""

import argparse
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import bounded_run  # noqa: E402


MODES = {'run': [], 'parse': ['parse'], 'dump-sir': ['--dump-sir']}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--section', choices=['modes', 'drivers'], required=True)
    parser.add_argument('--diagnostic-profile', choices=('pinned', 'slang-main'), default='pinned')
    parser.add_argument('--fail-fast', action='store_true')
    # One mode runs a third of the checks of a section, so that a slow
    # (sanitizer) build can run a section as several tests.
    parser.add_argument('--mode', choices=list(MODES), action='append',
                        help='the mode to check (repeatable); all three when omitted')
    args = parser.parse_args()
    exe = str(Path(args.kirimasim).resolve())
    fixtures = Path(__file__).resolve().parent / 'compatibility'
    cases = json.loads((fixtures / 'cases.json').read_text())
    failures = []
    checked = 0

    with tempfile.TemporaryDirectory(prefix='kirimasim-compat-') as tmp:
        root = Path(tmp)
        shutil.copytree(fixtures, root, dirs_exist_ok=True)

        def check(label, source, flags, mode, transport, code, stdout='7\n', after=False,
                  source_error=False, strict_error=False, diagnostic=None):
            nonlocal checked
            checked += 1
            argv = [source, *flags] if after else [*flags, source]
            if transport == 'file':
                (root / 'args.f').write_text('\n'.join(argv) + '\n')
                argv = ['-f', 'args.f']
            problems = []
            try:
                run = bounded_run.run([exe, *mode, *argv], cwd=tmp, timeout=20)
                if run.returncode != code:
                    problems.append(f'exit={run.returncode}, expected={code}')
                if code == 0:
                    if mode == ['parse']:
                        if run.stdout:
                            problems.append('parse produced stdout')
                    elif mode == ['--dump-sir']:
                        if not run.stdout.startswith('; sir format 0\n'):
                            problems.append('no SIR output')
                    elif run.stdout != stdout:
                        problems.append(f'stdout={run.stdout!r}, expected={stdout!r}')
                    if re.search(r'(?:fatal )?error:', run.stderr):
                        problems.append('unexpected source error')
                else:
                    if run.stdout:
                        problems.append('failed compilation produced stdout')
                    if 'error:' not in run.stderr:
                        problems.append('missing error diagnostic')
                    if source_error and re.search(r'[^\n]+\.sv:\d+:\d+: (?:fatal )?error:', run.stderr) is None:
                        problems.append('missing source-position error')
                    if diagnostic and diagnostic not in run.stderr:
                        problems.append(f'missing {diagnostic} diagnostic')
                    if strict_error and 'unsupported: conflicting source drivers' not in run.stderr:
                        problems.append('missing executable writer diagnostic')
                if 'internal error' in run.stderr:
                    problems.append('unexpected internal error')
                if problems:
                    problems.append(f'stdout={run.stdout!r}, stderr={run.stderr!r}')
            except (subprocess.TimeoutExpired, bounded_run.OutputLimit) as error:
                problems.append(str(error))
            if problems:
                detail = f'FAIL: {label} mode={mode} {transport} after={after}: ' + '; '.join(problems)
                failures.append(detail)
                if args.fail_fast:
                    print(detail)
                    raise SystemExit(1)

        if args.section == 'modes':
            (root / 'implicit.sv').write_text(
                'module top; initial begin byte letter = "Z"; $display("%0d", letter); end endmodule\n')
            (root / 'message.sv').write_text(
                'module top; initial begin if ($test$plusargs("trip")) $fatal("bad %0d", 17); '
                '$display("ready"); end endmodule\n')
            (root / 'level.sv').write_text('module top; initial $fatal(3, "bad level"); endmodule\n')
            (root / 'profile.f').write_text('--compat=default\n--compat=all\n')

        for mode in (MODES[name] for name in (args.mode or list(MODES))):
            if args.section == 'modes':
                # 6.21 and 20.10. Apply the final expanded mode before user warning options.
                for transport in ('command', 'file'):
                    for profile, relaxed in (([], False), (['--compat=default'], False),
                                             (['--compat=vcs'], True), (['--compat=all'], True),
                                             (['-f', 'profile.f'], True),
                                             (['-f', 'profile.f', '--compat=default'], False)):
                        check('implicit static', 'implicit.sv', profile, mode, transport,
                              0 if relaxed else 2, '90\n', source_error=not relaxed,
                              diagnostic='[-Wexplicit-static]')
                        check('leading message', 'message.sv', profile, mode, transport,
                              0 if relaxed or mode == ['parse'] else 2, 'ready\n')
                    for option in ('-Werror=explicit-static', '-Werror=finish-num'):
                        source = 'implicit.sv' if option.endswith('static') else 'message.sv'
                        for flags in ([option, '--compat=all'], ['--compat=vcs', option]):
                            check('explicit warning', source, flags, mode, transport, 2,
                                  source_error=True, diagnostic='[-W' + option.split('=')[1] + ']')
                    if mode != ['parse']:
                        check('invalid numeric level', 'level.sv', ['--compat=all'], mode, transport,
                              2, source_error=True)
                    for after in (False, True):
                        for case in cases['behaviors']:
                            for selected in (None, 'default', 'vcs', 'all'):
                                effective = selected or 'default'
                                flags = [f'--compat={selected}'] if selected else []
                                flags += case.get('flags', [])
                                accepted = effective in case['accepted']
                                check(case['source'] + f' {selected}', case['source'], flags,
                                      mode, transport, 0 if accepted else 2,
                                      case['stdout'].get(effective, ''), after, source_error=not accepted)
                    for value in ('', 'unknown', '0'):
                        check('invalid compat ' + repr(value), 'clean.sv', ['--compat=' + value],
                              mode, transport, 2)
                    for first, second in [('default', 'vcs'), ('vcs', 'default')]:
                        valid = second == 'vcs'  # CLI 2.1 keeps the last occurrence.
                        check('repeated modes ' + first + '/' + second, 'enum.sv',
                              ['--compat=' + first, '--compat=' + second], mode, transport,
                              0 if valid else 2, '1\n')
                # A file contributes its options at the position of -f.
                (root / 'nested.f').write_text('--compat=default\n--compat=vcs\n')
                (root / 'outer.f').write_text('--compat=default\n-f nested.f\n')
                check('nested file last', 'enum.sv', ['--compat=default', '-f', 'outer.f'],
                      mode, 'command', 0, '1\n')
                check('command last', 'enum.sv', ['-f', 'outer.f', '--compat=default'],
                      mode, 'command', 2)
                (root / 'invalid.f').write_text('--compat=unknown\n--compat=vcs\n')
                check('invalid earlier mode', 'enum.sv', ['-f', 'invalid.f'], mode, 'command', 2)
                for flags in (['--compat'], ['--compat-extra=all']):
                    check('unlisted option alias', 'clean.sv', flags, mode, 'command', 2)
                for source, stdout in cases['positives'].items():
                    for selected in (None, 'default', 'vcs', 'all'):
                        flags = [f'--compat={selected}'] if selected else []
                        # slang attributes a task's writes to its caller
                        # (upstream 54666003, in the pin since ee345d42).
                        upstream_writer = source == 'task_writer.sv'
                        rejected = upstream_writer and (selected != 'all' or mode != ['parse'])
                        strict = rejected and selected == 'all'
                        check(source + f' {selected}', source, flags, mode, 'command',
                              2 if rejected else 0, stdout, source_error=rejected, strict_error=strict,
                              diagnostic='[-Wmultiple-always-assigns]' if rejected and not strict else None)
            else:
                for transport in ('command', 'file'):
                    for case in cases['drivers']:
                        for policy in ('default', 'suppressed', 'all'):
                            flags = ([] if policy == 'default' else ['--compat=all'] if policy == 'all'
                                     else [f'-Wno-{case["warning"]}'])
                            rejected = case['overlap'] and (policy == 'default' or mode != ['parse'])
                            own_error = rejected and policy != 'default' and mode != ['parse']
                            check(case['source'] + ' ' + policy, case['source'], flags, mode, transport,
                                  2 if rejected else 0, source_error=rejected, strict_error=own_error)
        if args.section == 'modes' and (not args.mode or 'run' in args.mode):
            # Exercise the taken branch as well as the idle branch above.
            for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                for profile in ('vcs', 'all'):
                    for literal, message in [('"missing"', 'missing'), ('"bad %0d", 17', 'bad 17')]:
                        checked += 1
                        (root / 'taken.sv').write_text(
                            f'module top; initial begin #1 $fatal({literal}); $display("later"); end endmodule\n')
                        result = bounded_run.run([exe, tier, '--cache-dir=cache', '--compat=' + profile,
                                                  'taken.sv'], cwd=tmp, timeout=60)
                        if (result.returncode != 1 or result.stdout or
                                result.stderr.count(': fatal: ' + message + ' [') != 1):
                            failures.append(f'FAIL: {tier} {profile} {literal}: {result}')
        if args.section == 'modes':
            checked += 1
            help_run = bounded_run.run([exe, '--help'], cwd=tmp, timeout=20)
            if help_run.returncode or '--compat=default|vcs|all' not in help_run.stdout:
                failures.append('FAIL: --help omits compatibility modes')

    modes = ', '.join(args.mode) if args.mode else 'all modes'
    print(f'compatibility {args.section} ({modes}): {checked} checks, {len(failures)} failures')
    for failure in failures[:12]:
        print(failure)
    return bool(failures)


if __name__ == '__main__':
    raise SystemExit(main())
