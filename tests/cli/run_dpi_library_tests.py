#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Compile separate C libraries and check their actual loading, order and lifetime."""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
SUFFIX = '.dylib' if sys.platform == 'darwin' else '.so'


def execute(args, work, code=0):
    result = subprocess.run(args, cwd=work, capture_output=True, text=True, timeout=30)
    assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
    return result


def check_thread_exit(options, work, source, saved):
    """Even a rejected library can own cleanup on the simulation thread."""
    for stem, flags in [('plugin', ['-DPROVIDE_STARTUP']), ('library', [])]:
        execute([options.cc, '-std=c11', '-fPIC', '-pthread',
                 '-dynamiclib' if sys.platform == 'darwin' else '-shared', *flags,
                 ROOT/'tests/probes/dpi/library_lifetime.c', '-o', work/(stem+SUFFIX)], work)
    (work/('broken'+SUFFIX)).write_text('not a library\n')
    (work/'partial.list').write_text('#!SV_LIBRARIES\n  library\n  broken\n')
    audit = work/'lifetime.audit'
    report = work/'lifetime.json'
    plugin = '--vpi='+str(work/('plugin'+SUFFIX))
    instrumented = work/'instrumented.sir'
    instrumented.write_text(execute([options.kirimasim, plugin, '--dump-sir=1', source], work).stdout)
    cases = [
        ([plugin], 'simulation', ''),
        (['--vpi='+str(work/('library'+SUFFIX))], 'vpi_load', 'no vlog_startup_routines'),
        (['-sv_lib', 'library'], 'simulation', ''),
        (['-sv_lib', 'library', '-sv_lib', 'broken'], 'dpi_load', 'cannot load DPI library'),
        (['-sv_liblist', 'partial.list'], 'dpi_load', 'cannot load DPI library'),
    ]
    for flags, stage, error in cases:
        sir = instrumented if flags[0].startswith('--vpi=') else saved
        for tier in ('vm', 'native'):
            for design in (source, '--load-sir='+str(sir)):
                audit.unlink(missing_ok=True)
                report.unlink(missing_ok=True)
                code = 2 if error else 0
                args = [options.kirimasim, '--result='+str(report), '--tier='+tier, *flags, design]
                ran = execute(args, work, code)
                assert audit.exists(), (args, ran.stderr)
                events = audit.read_text().splitlines()
                assert events == ['open', 'thread exit', 'close'], (args, events)
                data = json.loads(report.read_text())
                assert (data['stage'], data['exit_code']) == (stage, code), data
                assert ran.stdout == ('' if error else 'SV ran\n'), (args, ran.stdout)
                if error:
                    assert error in ran.stderr and error in data['first_error']['message'], data


def check(options, work):
    root = work / 'some libraries'
    other = work / 'other'
    nested = root / 'sub'
    nested.mkdir(parents=True)
    other.mkdir()
    source = work / 'top.sv'
    source.write_text('module top; initial $display("SV ran"); endmodule\n')
    saved = work / 'saved.sir'
    saved.write_text(execute([options.kirimasim, '--dump-sir=1', source], work).stdout)
    for index, stem in enumerate((root/'alpha', root/'beta', other/'with space', work/'delta'), 1):
        execute([options.cc, '-std=c11', '-fPIC', '-dynamiclib' if sys.platform == 'darwin' else '-shared',
                 '-I', ROOT/'src/kernel/include', f'-DLIBRARY_ID={index}', ROOT/'tests/probes/dpi/library.c',
                 '-o', stem.with_suffix(SUFFIX)], work)
    os.link(root/('beta'+SUFFIX), root/('twin'+SUFFIX))
    (root/('symbolic'+SUFFIX)).symlink_to('beta'+SUFFIX)
    (root/'listed').write_bytes(b'#!SV_LIBRARIES\r\n# banner\r\n\t beta  \r\n  symbolic\r\n\t \r\n   # end\r\n')
    (nested/'list').write_text('#! SV_LIBRARIES\n  alpha\n')
    (other/'second').write_text('#!\tSV_LIBRARIES\n  with space\n   '+str(root/'twin')+'\n')
    (root/('invalid'+SUFFIX)).write_text('not an object file\n')
    audit = work/'foreign.audit'
    report = work/'result.json'

    def invoke(args, expected, code=0, error='', stage='simulation', output=True):
        audit.unlink(missing_ok=True)
        report.unlink(missing_ok=True)
        result = execute([options.kirimasim, '--result='+str(report), *args], work, code)
        events = audit.read_text().splitlines() if audit.exists() else []
        opens = [int(x[1:]) for x in events if x.startswith('+')]
        closes = [int(x[1:]) for x in events if x.startswith('-')]
        assert opens == expected and Counter(closes) == Counter(opens), (args, events)
        data = json.loads(report.read_text())
        assert (data['stage'], data['exit_code']) == (stage, code), data
        if error:
            assert error in result.stderr and error in data['first_error']['message'], data
            assert data['first_error']['kind'] == ('command_line' if stage == 'command_line' else 'input'), data
            assert not result.stdout and 'end' not in data, data
        elif output:
            assert result.stdout == 'SV ran\n', (args, result.stdout)

    order = ['-sv_root', root, '-sv_lib', 'alpha', '-sv_liblist', 'listed', '-sv_lib', 'symbolic',
             '-sv_root', other, '-sv_liblist', 'second', '-sv_lib', work/'delta']
    groups = [(order, [2, 3, 1, 4]), (['-sv_lib', 'delta'], [4]),
              (['-sv_root', 'unused', '-sv_lib', root/'alpha'], [1]),
              (['-sv_root', root.name, '-sv_liblist', 'sub/list'], [1]),
              (['-sv_root', root, '-sv_lib', 'twin', '-sv_lib', 'symbolic', '-sv_lib', 'beta'], [2]),
              (['-sv_root', other.name, '-sv_lib', 'with space', '-sv_root', root.name, '-sv_lib', 'beta'], [3, 2]),
              ([], [])]
    for design in (source, '--load-sir='+str(saved)):
        for tier in ('vm', 'native'):
            for flags, ids in groups:
                invoke([*flags, '--tier='+tier, design], ids)
    for opt in ('-sv_root', '-sv_lib', '-sv_liblist'):
        for args in ([source, opt], [source, opt, '']):
            invoke(args, [], 2, 'needs a nonempty path', 'command_line')
    for body, line in ((b'', 1), (b'#!UNKNOWN\n', 1), (b'#!SV_LIBRARIESx\n', 1),
                       (b'#!SV_LIBRARIES\nalpha\n', 2), (b'#!SV_LIBRARIES\n  a\0b\n', 2)):
        listed = root/'bad-list'
        listed.write_bytes(body)
        invoke(['-sv_lib', 'delta', '-sv_liblist', listed, source], [], 2, f'{listed}:{line}:', 'dpi_load')
    for flags, error, ids in ((['-sv_liblist', 'missing'], 'cannot open DPI library list', []),
                              (['-sv_lib', 'missing'], 'cannot open DPI library', []),
                              (['-sv_root', root, '-sv_lib', 'alpha', '-sv_lib', 'invalid'], 'cannot load DPI library', [1])):
        invoke([*flags, source], ids, 2, error, 'dpi_load')
    for command, stage in (('parse', 'elaboration'), ('--dump-sir', 'lowering'), ('--dump-sir=1', 'lowering')):
        invoke([command, *order, source], [], stage=stage, output=False)
    execute([options.session, root], work)
    check_thread_exit(options, work, source, saved)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--session', type=Path, required=True)
    parser.add_argument('--cc', default='cc')
    options = parser.parse_args()
    options.kirimasim = options.kirimasim.resolve()
    options.session = options.session.resolve()
    with tempfile.TemporaryDirectory(prefix='kirimasim dpi ') as temp:
        check(options, Path(temp))
