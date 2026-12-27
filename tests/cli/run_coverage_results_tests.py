#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check the results of P5.5 slice 4: the file $set_coverage_db_name names and
the rows of cover statements (IEEE 1800-2023 16.14.3, 19.9; ASSERTION_COVERAGE_SPEC,
"Results of P5.5")."""
import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
MERGE = ROOT / 'tools/merge_coverage.py'

NAMES = """module top;
  bit [1:0] d;
  covergroup cg;
    p: coverpoint d { bins lo = {0}; bins hi = {1}; }
  endgroup
  cg g = new;
  reg [8*8:1] packed_name = "int.json";
  class namer;
    static function void name();
      $set_coverage_db_name("method.json");
    endfunction
  endclass
  initial begin
    if ($test$plusargs("named")) $set_coverage_db_name("named.json");
    if ($test$plusargs("twice")) begin
      $set_coverage_db_name("first.json");
      $set_coverage_db_name("second.json");
    end
    if ($test$plusargs("withdrawn")) begin
      $set_coverage_db_name("gone.json");
      $set_coverage_db_name("");
    end
    if ($test$plusargs("integral")) $set_coverage_db_name(packed_name);
    if ($test$plusargs("method")) namer::name();
    if ($test$plusargs("missing")) $set_coverage_db_name("absent/x.json");
    d = 0;
    g.sample();
    if ($test$plusargs("late")) #5 $set_coverage_db_name("late.json");
  end
endmodule
"""

COVERS = """module sub(input bit clk, input bit [1:0] v, input bit rst);
  c_prop: cover property (@(posedge clk) disable iff (rst) v == 1 |-> ##1 v == 2);
  cover sequence (@(posedge clk) disable iff (rst) v == 1 ##[1:2] v == 2);
  a_ok: assert property (@(posedge clk) v <= 3);
  always @(posedge clk) c_now: cover (v == 0);
endmodule
module top;
  bit clk;
  bit [1:0] v;
  bit [1:0] values [8];
  sub u1(clk, v, 1'b0);
  sub u2(clk, v, 1'b1);
  initial begin
    if ($test$plusargs("alt")) values = '{0, 1, 2, 1, 0, 1, 1, 2};
    else values = '{1, 2, 2, 0, 1, 3, 2, 0};
    foreach (values[i]) begin
      v = values[i];
      #1 clk = 1;
      #1 clk = 0;
    end
  end
endmodule
"""
MAIN = [1, 2, 2, 0, 1, 3, 2, 0]
ALT = [0, 1, 2, 1, 0, 1, 1, 2]


def run(args, work, code=0):
    result = subprocess.run([str(a) for a in args], cwd=work, capture_output=True, text=True,
                            timeout=60)
    assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
    return result


def written(work):
    return sorted(p.name for p in work.glob('*.json') if p.name != 'result.json')


def check_names(exe, work):
    source = work / 'names.sv'
    source.write_text(NAMES)
    saved = work / 'names.sir'
    saved.write_text(run([exe, '--dump-sir=1', source], work).stdout)
    cases = [
        (['+named'], ['named.json']),
        (['+named', '--coverage=cli.json'], ['cli.json']),  # --coverage wins
        (['+twice'], ['second.json']),
        (['+withdrawn'], []),
        (['+integral'], ['int.json']),
        (['+method'], ['method.json']),
        (['+late'], ['late.json']),
        ([], []),
    ]
    reference = None
    for origin, design in (('saved', ['--load-sir=' + str(saved)]), ('source', [source])):
        for tier in ('vm', 'native'):
            for index, (args, files) in enumerate(cases):
                case = work / f'names-{origin}-{tier}-{index}'
                case.mkdir()
                run([exe, '--tier=' + tier, '--result=result.json', *args, *design], case)
                assert written(case) == files, (args, written(case))
                report = json.loads((case / 'result.json').read_text())
                assert report['files']['coverage'] == files, report
                if files:
                    assert report['files']['coverage_sha256'] == [
                        hashlib.sha256((case / name).read_bytes()).hexdigest() for name in files]
                else:
                    assert 'coverage_sha256' not in report['files'], report
                for name in files:
                    doc = json.loads((case / name).read_text())
                    assert [r['hits'] for r in doc['points']] == [1, 0], doc
                    assert doc['directives'] == []
                    if reference is None:
                        reference = doc
                    # The run directory is a child of the save directory.
                    # SIR retains the spelling relative to the original cwd.
                    # The live source is outside this run's default root.
                    expected = source.name if origin == 'saved' else ''
                    assert doc == dict(reference, sources=[expected])
    # A name the run cannot write is an input/output error, as with
    # --coverage, and nothing is recorded.
    case = work / 'names-missing'
    case.mkdir()
    result = run([exe, '--result=result.json', '+missing', source], case, 2)
    assert 'cannot write coverage file absent/x.json' in result.stderr, result.stderr
    assert json.loads((case / 'result.json').read_text())['files']['coverage'] == []
    # Parse and dump commands write no coverage.
    case = work / 'names-parse'
    case.mkdir()
    run([exe, 'parse', '+named', source], case)
    run([exe, '--dump-sir=1', '+named', source], case)
    assert written(case) == []


def cover_counts(values, disabled):
    """The counts of 16.14.3 for the two cover statements of sub."""
    n = len(values)
    if disabled:
        return dict(attempts=n, successes=0, vacuous=0), dict(attempts=n, matches=0)
    successes = vacuous = matches = 0
    for k, v in enumerate(values):
        # c_prop: v == 1 |-> ##1 v == 2; a false antecedent is vacuous, and
        # an attempt still pending at the end counts as neither.
        if v != 1:
            vacuous += 1
        elif k + 1 < n and values[k + 1] == 2:
            successes += 1
        # The sequence: each match of each attempt (##1 and ##2).
        if v == 1:
            matches += sum(1 for d in (1, 2) if k + d < n and values[k + d] == 2)
    return (dict(attempts=n, successes=successes, vacuous=vacuous),
            dict(attempts=n, matches=matches))


def expected_rows(dump, values):
    """The rows the coverage file gives: names as --dump-sir gives the
    processes, sources as the statements' positions."""
    lines = COVERS.splitlines()
    prop_line = next(i for i, l in enumerate(lines) if 'cover property' in l) + 1
    seq_line = next(i for i, l in enumerate(lines) if 'cover sequence' in l) + 1
    column = {n: len(lines[n - 1]) - len(lines[n - 1].lstrip()) + 1 for n in (prop_line, seq_line)}
    rows = []
    for name, body in re.findall(r'^process @\d+ "([^"]+)" kind=initial [^\n]*\n(.*?)^\}', dump,
                                 re.M | re.S):
        if '"$assert.property"' not in body or '"cover"' not in body:
            continue
        loc = re.search(r'"\$assert\.property"[^\n]*; (\d+):(\d+):(\d+)', body)
        source = [int(x) for x in loc.groups()]
        assert source[0] == 0 and source[1] in column and source[2] == column[source[1]], (name, source)
        disabled = '.u2.' in name
        prop, seq = cover_counts(values, disabled)
        if source[1] == prop_line:
            rows.append(dict(kind='cover-property', name=name, source=source, **prop))
        else:
            rows.append(dict(kind='cover-sequence', name=name, source=source, **seq))
    rows.sort(key=lambda r: (r['name'], r['source']))
    return rows


def check_directives(exe, work):
    source = work / 'covers.sv'
    source.write_text(COVERS)
    dump = run([exe, '--dump-sir', source], work).stdout
    saved = work / 'covers.sir'
    saved.write_text(run([exe, '--dump-sir=1', source], work).stdout)
    want = expected_rows(dump, MAIN)
    # Two instances of two statements; the labeled one keeps its label, and
    # neither the assertion nor the immediate cover has a row.
    assert len(want) == 4 and sum(r['name'].endswith('.c_prop') for r in want) == 2, want
    first = next(r for r in want if r['name'] == 'top.u1.c_prop')
    assert first['successes'] == 1 and first['vacuous'] == 6, want
    files = {}
    for design in (source, '--load-sir=' + str(saved)):
        for tier in ('vm', 'native'):
            for args, values in (([], MAIN), (['+alt'], ALT)):
                name = f'covers-{tier}-{len(files)}.json'
                run([exe, '--tier=' + tier, '--coverage=' + name, *args, design], work)
                doc = json.loads((work / name).read_text())
                assert doc['instances'] == doc['points'] == doc['unmeasured'] == []
                assert doc['directives'] == expected_rows(dump, values), (args, doc['directives'])
                files[(str(design), tier, bool(args))] = work / name
    main = files[(str(source), 'vm', False)]
    alt = files[(str(source), 'native', True)]
    merged = work / 'merged.json'
    run([sys.executable, MERGE, '-o', merged, main, alt, main], work)
    doc = json.loads(merged.read_text())
    sums = expected_rows(dump, MAIN)
    for row, other in zip(sums, expected_rows(dump, ALT)):
        for key in ('attempts', 'successes', 'vacuous', 'matches'):
            if key in row:
                row[key] = 2 * row[key] + other[key]
    assert doc['directives'] == sums, doc['directives']
    previous = merged.read_bytes()
    base = json.loads(main.read_text())
    bad = work / 'bad.json'
    for fault in ('duplicate', 'kind', 'unknown', 'missing', 'extra', 'negative', 'overflow',
                  'name', 'source', 'member'):
        doc = deepcopy(base)
        row = next(r for r in doc['directives'] if r['kind'] == 'cover-property')
        if fault == 'duplicate':
            doc['directives'].append(deepcopy(row))
        elif fault == 'kind':
            # The same statement as a sequence: inconsistent with the other file.
            row['kind'] = 'cover-sequence'
            row['matches'] = row.pop('successes')
            del row['vacuous']
        elif fault == 'unknown':
            row['kind'] = 'cover-other'
        elif fault == 'missing':
            del row['vacuous']
        elif fault == 'extra':
            row['matches'] = 0
        elif fault == 'negative':
            row['attempts'] = -1
        elif fault == 'overflow':
            row['attempts'] = (1 << 64) - 1
        elif fault == 'name':
            row['name'] = ''
        elif fault == 'source':
            row['source'] = row['source'][:2]
        elif fault == 'member':
            del doc['directives']
        bad.write_text(json.dumps(doc))
        run([sys.executable, MERGE, '-o', merged, main, bad], work, 2)
        assert merged.read_bytes() == previous, fault


def check_load(exe, work):
    # A design may load coverage (19.9; run_coverage_load_tests.py has the
    # counts). A file that is not there is a warning, and the run goes on.
    source = work / 'load.sv'
    source.write_text('module top;\n  initial $load_coverage_db("x.json");\nendmodule\n')
    result = run([exe, source], work, 0)
    assert "load.sv:2:11: warning: $load_coverage_db cannot read 'x.json'" in result.stderr, \
        result.stderr


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    exe = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory(prefix='coverage results ') as tmp:
        check_names(exe, Path(tmp))
        check_directives(exe, Path(tmp))
        check_load(exe, Path(tmp))
