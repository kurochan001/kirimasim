#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate record-column presentations (21.2.1.6, SIR_SPEC 5.9)."""

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def pattern(values):
    return "'{" + ",".join(values) + "}"


def record(named, **values):
    return pattern(k + ':' + v if named else v for k, v in values.items())


def lane(i, width, container, descending, automatic):
    indices = (3, 2, 1) if descending else (-1, 0, 1)
    declarations = [
        'typedef enum logic[1:0] {LOW=1, HIGH=2} level_t;',
        'typedef struct packed {bit ready; logic signed [6:0] data;} cell_t;',
        'typedef struct {level_t states[2]; cell_t cells[4:3];} detail_t;',
        f'typedef struct {{logic signed [{width-1}:0] a[{indices[0]}:{indices[-1]}];'
        ' int tag; detail_t inner; bit last[1];} row_t;',
        f'row_t rows{container}; row_t r; string fmt; string text;',
    ]
    expected = [f'{i}.empty \'{{}}|\'{{}}']
    body = [f'$display("{i}.empty %p|%0p",rows,rows);']
    if container == '[]':
        body.append('rows=new[2];')
    rows = []
    for j in (0, 1):
        values = ([-(1 << (width-1)), (1 << (width-1)) - 1, -1] if j == 0 else
                  [0, -1, (1 << (width-1)) - 1])
        for index, value in zip(indices, values):
            sign = '-' if value < 0 else ''
            body.append(f"r.a[{index}]={sign}{width}'d{abs(value)};")
        levels = ['LOW', 'HIGH'][::1 if j == 0 else -1]
        body += [f'r.tag={i + 10*j}; r.last[0]={j};',
                 f'r.inner.states[0]={levels[0]}; r.inner.states[1]={levels[1]};',
                 f'r.inner.cells[4].ready={j}; r.inner.cells[4].data=-7;',
                 f'r.inner.cells[3].ready={1-j}; r.inner.cells[3].data=61;',
                 f'rows[{j}]=r;' if container == '[]' else 'rows.push_back(r);']
        pair = []
        for named in (True, False):
            cells = [record(named, ready=str(j), data='-7'),
                     record(named, ready=str(1-j), data='61')]
            inner = record(named, states=pattern(levels), cells=pattern(cells))
            pair.append(record(named, a=pattern(map(str, values)), tag=str(i+10*j),
                               inner=inner, last=pattern([str(j)])))
        rows.append(pair)
    result = '|'.join(pattern(row[k] for row in rows) for k in (0, 1))
    body += [f'$display("{i}.literal %p|%0p", rows, rows);',
             'fmt="%p|%0p"; text=$sformatf(fmt,rows,rows);',
             f'$display("{i}.runtime %s", text);']
    expected += [f'{i}.{mode} {result}' for mode in ('literal', 'runtime')]
    lines = [f'module case{i};']
    if automatic:
        lines += ['task automatic show;'] + declarations + body + ['endtask', 'initial show();']
    else:
        lines += declarations + ['initial begin'] + body + ['end']
    return '\n'.join(lines + ['endmodule\n']), expected


def run(exe, work, *args):
    p = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=90)
    assert p.returncode == 0 and not re.search(r': (?:error|fatal|warning):', p.stderr), (
        args, p.returncode, p.stderr[:1200])
    return p.stdout


def check(exe, work, name, source, lines, states):
    sv, sir = work / (name + '.sv'), work / (name + '.sir')
    sv.write_text(source)
    sir.write_text(run(exe, work, '--dump-sir=1', sv.name))
    expected = sorted(s.replace(' ', '') for s in lines)
    for design in (sv.name, '--load-sir=' + sir.name):
        if design.startswith('--load'):
            sv.unlink()
        for state in states:
            for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                output = run(exe, work, f'--state={state}', '--cache-dir=cache', tier, design)
                actual = sorted(re.sub(r'[ \t]', '', s) for s in output.splitlines())
                if actual != expected:
                    bad = next((pair for pair in zip(expected, actual) if pair[0] != pair[1]), ())
                    raise AssertionError((design, state, tier, len(expected), len(actual), bad))


# A later argument changes the second element. The earlier argument
# keeps its snapshot. Time 2 repeats the same value and stays silent.
OBSERVE = """module top;
  typedef struct {int tag=3; logic [64:0] v[-1:0]='{'x,'z};} row_t;
  row_t q[$], a[], r;
  function automatic int change();
    q[0].v[0]=8;
    return 7;
  endfunction
  initial begin
    a=new[1]; q.push_back(r);
    $display("early %p|%0d|%0p", q, change(), q);
    q[0].v[0]='z;
    $monitor("watch%0d %p|%0p", $time, q, a);
    #1 q[0].v[-1]=65'h10000000000000001;
    #1 q[0].v[-1]=65'h10000000000000001;
    #1 a[0].v[0]=65'h0x1;
    #1 q[0].v[0]='x;
    $strobe("late %0p|%p", q, a);
    q[0].v[-1]=9;
    #1;
  end
endmodule
"""


def watched():
    def one(named, left, right):
        return pattern([record(named, tag='3', v=pattern([left, right]))])

    high = str((1 << 64) + 1)
    return [
        'early ' + one(True, 'x', 'z') + '|7|' + one(False, 'x', '8'),
        'watch0 ' + one(True, 'x', 'z') + '|' + one(False, 'x', 'z'),
        'watch1 ' + one(True, high, 'z') + '|' + one(False, 'x', 'z'),
        'watch3 ' + one(True, high, 'z') + '|' + one(False, 'x', 'X'),
        'watch4 ' + one(True, '9', 'x') + '|' + one(False, 'x', 'X'),
        'late ' + one(False, '9', 'x') + '|' + one(True, 'x', 'X'),
    ]


def nested_diagnostics(exe, work):
    """The unsupported layer surrounds a supported container of records (SIR_SPEC 4.2)."""
    source = work / 'nested.sv'
    for dim, description in (('[$]', 'queues'), ('[]', 'dynamic arrays'),
                             ('[string]', 'associative arrays'),
                             ('[$][]', 'queues of dynamic arrays')):
        for member in (False, True):
            if member:
                prefix = f'typedef struct {{item held{dim}; int tail;}} bucket; '
                decl = 'bucket b;'
                outer = "unpacked structure member 'held' containing "
            else:
                prefix = ''
                decl = f'item b[3:1]{dim};'
                outer = 'a fixed-size array of '
            for body in (prefix + decl, f'initial begin {prefix}automatic {decl} end',
                         f'class box; {prefix}{decl} endclass box obj; initial obj = new;'):
                source.write_text('module top;\n  typedef struct {int id; string label;} item;\n'
                                  f'  {body}\nendmodule\n')
                result = subprocess.run([exe, '--dump-sir=1', source.name], cwd=work, text=True,
                                        capture_output=True, timeout=15)
                why = outer + description + ' of unpacked structures'
                if result.returncode != 2 or why not in result.stderr or 'nested.sv:3:' not in result.stderr:
                    raise AssertionError((body, result.returncode, why, result.stderr[:450]))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--kirimasim', type=Path, required=True)
    exe = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        nested_diagnostics(exe, work)
        sources, expected, instances = [], [], []
        for width in (1, 7, 32, 63, 64, 65, 129, 257):
            for container in ('[$]', '[]', '[$:2]'):
                for descending in (False, True):
                    for automatic in (False, True):
                        i = len(sources)
                        text, lines = lane(i, width, container, descending, automatic)
                        sources.append(text)
                        expected.extend(lines)
                        instances.append(f'case{i} c{i}();')
        sources += ['module top;', *instances, 'endmodule\n']
        check(exe, work, 'rows', '\n'.join(sources), expected, (2, 4))
        check(exe, work, 'observe', OBSERVE, watched(), (4,))
        print(f'{len(instances)} record shapes, named and positional, source and saved SIR')


if __name__ == '__main__':
    main()
