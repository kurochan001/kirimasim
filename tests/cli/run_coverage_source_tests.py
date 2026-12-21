#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""P12 K1: associate rows with files independently of the design digest."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


MERGE = Path(__file__).resolve().parents[2] / 'tools' / 'merge_coverage.py'
CODE = '--code-coverage=line,branch,toggle'
TOP = """module top;
bit clk, a;
`include "local.svh"
`include "probes.svh"
`define DRIVE a = 1;
initial begin
  group1 = new;
  `DRIVE
  #1 clk = 1;
  #1 if (a) group1.sample(a,clk);
end
endmodule
"""
LOCAL = """covergroup group_t with function sample(bit x, bit y);
  one: coverpoint x;
  two: coverpoint y;
  pair: cross one,two;
endgroup
group_t group1;
"""
PROBES = """p: cover property (@(posedge clk) a);
s: cover sequence (@(posedge clk) a);
"""


def run(cwd, *args, status=0):
    p = subprocess.run(args, cwd=cwd, capture_output=True, text=True, timeout=90)
    assert p.returncode == status, (args, p.returncode, p.stderr[-1000:])
    return p


def relative(file, root):
    return file.relative_to(root).as_posix() if file.is_relative_to(root) else ''


def check_rows(doc, expected):
    files = doc['sources']
    assert sorted(files) == sorted(expected.values()), (files, expected)
    for name in files:
        assert not name or all(s not in ('', '.', '..') for s in name.split('/')), name
    seen = set()
    for group in (doc, doc['code']):
        for key in ('points', 'unmeasured', 'directives'):
            for row in group.get(key, []):
                kind = row['kind']
                index, line, _ = row['source']
                # The non-integral group handle is an unmeasured toggle.
                if (kind.startswith(('coverpoint', 'cross')) or
                        (kind == 'toggle' and row.get('reason') == 'non-integral')):
                    target = 'local'
                elif kind.startswith('cover-') or (kind == 'line' and line <= 2):
                    target = 'probes'
                else:
                    target = 'top'
                assert files[index] == expected[target], (row, files, expected)
                seen.add(kind)
    assert {'coverpoint-bin', 'cross-bin', 'line', 'toggle', 'branch',
            'cover-property', 'cover-sequence'} <= seen, seen


def measure(exe, cwd, inputs, flags, expected):
    output, report = cwd / 'out.json', cwd / 'run.json'
    output.unlink(missing_ok=True)
    report.unlink(missing_ok=True)
    args = [CODE, '--coverage=out.json', '--result=run.json', *flags, *inputs]
    p = run(cwd, exe, *args)
    assert ' args: ' + ' '.join(args) + '\n' in p.stderr, p.stderr
    result = json.loads(report.read_bytes())
    assert result['args'] == args
    data = output.read_bytes()
    assert result['files']['coverage_sha256'] == [hashlib.sha256(data).hexdigest()]
    assert b'private-home' not in data
    doc = json.loads(data)
    assert list(doc)[2:5] == ['design', 'sources', 'instances']
    check_rows(doc, expected)
    # Compare every other byte, including the design digest and the newline.
    return data[:data.index(b',"sources":')] + data[data.index(b',"instances":'):]


def matrix(exe, home):
    project = home / 'project'
    rtl, inc = project / 'rtl', project / 'inc'
    outside = home / 'other'
    for d in (rtl, inc, outside):
        d.mkdir(parents=True)
    files = dict(top=rtl / 'top.sv', probes=inc / 'probes.svh', local=rtl / 'local.svh')
    for key, text in (('top', TOP), ('local', LOCAL), ('probes', PROBES)):
        files[key].write_text(text)
    link = home / 'alias'
    link.symlink_to(project, target_is_directory=True)
    # Include a sibling whose name starts with the name of the project.
    sibling = home / 'project-extra'
    sibling.mkdir()
    roots = [None, project, home, outside, rtl, sibling, link]
    baseline = None
    for cwd in (project, rtl, outside):
        direct = ['-I' + os.path.relpath(inc, cwd), os.path.relpath(files['top'], cwd)]
        (cwd / 'files.f').write_text(' '.join(direct) + '\n')
        saved = run(cwd, exe, CODE, '--dump-sir=1', *direct).stdout
        assert saved == run(cwd, exe, CODE, '--dump-sir=1', '--coverage-root=..', *direct).stdout
        (cwd / 'design.sir').write_text(saved)
        table, _ = json.JSONDecoder().raw_decode(saved.split(';sources=', 1)[1])
        assert len(table) == len(files)
        replay = ['--load-sir=design.sir']
        routes = [direct, ['-I' + str(inc), str(files['top'])], ['-f', 'files.f'],
                  ['-I' + str(link / 'inc'), str(link / 'rtl/top.sv')], replay]
        for root in roots:
            base = project if root == link else root or cwd
            expected = {k: relative(f, base) for k, f in files.items()}
            opt = [] if root is None else ['--coverage-root=' + os.path.relpath(root, cwd)]
            for route in routes:
                modes = ['--tier=vm']
                if route in (direct, replay):
                    modes.extend(['--tier=native', '--tier-check'])
                for mode in modes:
                    data = measure(exe, cwd, route, [*opt, mode, '--cache-dir=cache'], expected)
                    if baseline is None:
                        baseline = data
                    assert data == baseline, (cwd, root, route, mode)
    # Logical filenames from `line may not exist. Resolve their existing
    # parents and let different source indices name the same file.
    (project / 'away').symlink_to(outside, target_is_directory=True)
    for logical, name in [('generated/unit.svh', 'generated/unit.svh'),
                          ('away/unit.svh', ''), ('../project-extra/unit.svh', ''),
                          ('rtl/top.sv', 'rtl/top.sv')]:
        files['probes'].write_text(f'`line 1 "{logical}" 0\n' + PROBES)
        measure(exe, project, ['-Iinc', 'rtl/top.sv'], ['--coverage-root=' + str(link)],
                dict(top='rtl/top.sv', local='rtl/local.svh', probes=name))
    files['probes'].write_text(PROBES)
    return project


def options(exe, work):
    for roots in ([''], ['missing'], ['rtl/top.sv'], ['.', 'rtl']):
        flags = ['--coverage-root=' + d for d in roots]
        p = run(work, exe, '--result=error.json', *flags, 'rtl/top.sv', status=2)
        assert '--coverage-root' in p.stderr
        assert json.loads((work / 'error.json').read_bytes())['stage'] == 'command_line'
    for command in ([], ['parse', '--coverage=unused.json'],
                    ['--dump-sir=1', '--coverage=unused.json']):
        run(work, exe, *command, '--coverage-root=rtl', '-Iinc', 'rtl/top.sv')
    assert not (work / 'unused.json').exists()


def merges(exe, work):
    for name, root in [('a', '.'), ('b', 'rtl')]:
        run(work, exe, CODE, '--coverage=' + name, '--coverage-root=' + root,
            '-Iinc', 'rtl/top.sv')
    base = json.loads((work / 'a').read_bytes())
    legacy = dict(base)
    del legacy['sources']
    (work / 'old').write_text(json.dumps(legacy))
    output = work / 'sum.json'
    cmd = [sys.executable, MERGE, '-o', output]
    for inputs in (['a', 'a'], ['a', 'b'], ['a', 'old'], ['a', 'b', 'a'], ['old', 'old']):
        previous = None
        for names in (inputs, inputs[::-1]):
            proc = run(work, *cmd, *names)
            data = output.read_bytes()
            doc = json.loads(data)
            if names == ['a', 'a']:
                assert doc['sources'] == base['sources']
            else:
                assert 'sources' not in doc
                if len(set(names)) > 1:
                    assert 'omitting sources' in proc.stderr
            for row, original in zip(doc['code']['points'], base['code']['points'], strict=True):
                assert row['count'] == len(names) * original['count']
            if previous is not None:
                assert previous == data
            previous = data
    for names in (None, 'x', [], [23], ['../x'], ['/x'], ['a/./b']):
        (work / 'invalid').write_text(json.dumps(dict(base, sources=names)))
        run(work, *cmd, 'a', 'invalid', status=2)
        assert output.read_bytes() == previous


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True, type=Path)
    exe = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory(prefix='private-home-') as tmp:
        work = matrix(exe, Path(tmp).resolve())
        options(exe, work)
        merges(exe, work)
    print('coverage source names, file identities and merges passed')


if __name__ == '__main__':
    main()
