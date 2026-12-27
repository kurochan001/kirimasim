#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check coverage files and use the public merge command on real simulator results."""
import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from code_coverage import check_code

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT/'tests/probes/coverage/file_merge.sv'


def run(args, work, code=0):
    result = subprocess.run(args, cwd=work, capture_output=True, text=True, timeout=45)
    assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
    return result


def check_output_identity(exe, work):
    """CLI 2.8: a path and a design digest alone cannot identify a run (#280)."""
    design = work / 'choice.sv'
    design.write_text("""module choice;
  int selected;
  initial begin
    if ($test$plusargs("left")) selected = 1;
    else selected = 2;
    $finish;
  end
endmodule
""")
    output = work / 'shared "coverage".json'
    flags = ['--coverage=' + output.name, '--code-coverage=line,branch']
    results = []
    for name, args in [('a', []), ('b', ['+left'])]:
        run([exe, *flags, '--result=' + name + '.json', design, *args], work)
        raw = output.read_bytes()
        doc = json.loads(raw)
        files = json.loads((work / (name + '.json')).read_text())['files']
        assert files['coverage'] == [output.name], files
        assert files['coverage_sha256'] == [hashlib.sha256(raw).hexdigest()], files
        hits = {r['arm']: r['count'] for r in doc['code']['points'] if r['kind'] == 'branch'}
        results.append((doc['design'], hits, files['coverage_sha256'][0]))
    a, b = results
    assert a[0] == b[0] and a[1] == {'true': 0, 'false': 1} and b[1] == {'true': 1, 'false': 0}
    assert a[2] != b[2] and b[2] == hashlib.sha256(output.read_bytes()).hexdigest()

    # A previous file can still exist after an unsuccessful write. A busy
    # temporary path makes the exclusive create fail without changing it.
    busy = work / (output.name + '.tmp')
    busy.write_bytes(b'busy')
    run([exe, *flags, '--result=failed.json', design], work, 2)
    files = json.loads((work / 'failed.json').read_text())['files']
    assert files['coverage'] == [] and 'coverage_sha256' not in files, files
    assert busy.read_bytes() == b'busy' and hashlib.sha256(output.read_bytes()).hexdigest() == b[2]


def check(exe, work):
    source = work/'original.sv'
    moved = work/'relocated.sv'
    shutil.copyfile(SOURCE, source)
    shutil.copyfile(SOURCE, moved)
    saved = work/'saved.sir'
    saved.write_text(run([exe, '--dump-sir=1', source], work).stdout)
    text = saved.read_text()
    begin = text.index(';sources=') + len(';sources=')
    sources, length = json.JSONDecoder().raw_decode(text[begin:])
    normalized = json.dumps([str(i) for i in range(len(sources))], separators=(',', ':'))
    digest = hashlib.sha256((text[:begin]+normalized+text[begin+length:]).encode()).hexdigest()
    result_file = work/'result.json'
    cache = '--cache-dir='+str(work/'cache')
    inputs = [source, '--load-sir='+str(saved), moved]

    def simulate(name, design, tier, seed, args, expected):
        dest = work/(name+'.json')
        result = run([exe, cache, '--tier='+tier, f'--seed={seed}', '--coverage='+dest.name,
                      '--result='+result_file.name, design, *args], work)
        assert result.stdout == expected, result.stdout
        report = json.loads(result_file.read_text())
        assert report['stage'] == 'simulation' and report['files']['coverage'] == [dest.name], report
        assert report['files']['coverage_sha256'] == [hashlib.sha256(dest.read_bytes()).hexdigest()]
        doc = json.loads(dest.read_text())
        assert doc['design'] == digest and doc['unmeasured'] == [], doc
        keys = [(p['instance'], p['point'], p['bin']) for p in doc['points']]
        assert keys == sorted(keys)
        for instance in doc['instances']:
            rows = [row for row in doc['points'] if row['instance'] == instance['id']]
            assert instance['items'] == 3 and len(rows) == 8
            assert [(r['label'], r['bin']) for r in rows] == [
                (label, i) for label, count in [('magnitude', 2), ('lane', 2), ('pairs', 4)] for i in range(count)]
            assert all(r['source'][1] > 0 and r['source'][2] > 0 for r in rows)
        return dest, doc

    for i, design in enumerate(inputs):
        for tier, seed in [('vm', 1), ('native', 73)]:
            _, doc = simulate('mode', design, tier, seed, ['+extras=2'], 'primary=15.000\n')
            if i == 0 and tier == 'vm':
                reference = doc
            # K1 keeps the design and rows stable across a rename.
            # Replaying SIR keeps the name at the time of the save.
            assert reference['sources'] == [source.name]
            assert doc == dict(reference, sources=[moved.name if i == 2 else source.name])
    assert len(reference['instances']) == 3
    ids = [r['id'] for r in reference['instances']]
    assert len({tuple(key[:4]) for key in ids}) == 2 and sorted(key[4] for key in ids) == [0, 0, 1]
    single, first = simulate('single', source, 'vm', 1, [], 'primary=15.000\n')
    both, union = simulate('both', inputs[1], 'native', 73, ['+extras=2'], 'primary=15.000\n')
    empty, none = simulate('empty', source, 'vm', 1, ['+none'], '')
    assert none['instances'] == none['points'] == []
    double, repeated = simulate('double', source, 'native', 1, ['+repeats=2'], 'primary=45.000\n')
    assert sorted(p['hits'] for p in first['points']) == [0, 0, 0, 0, 0, 1, 1, 1]
    assert repeated['instances'][0]['percentage'] == 45.0
    merged = work/'merged.json'
    merge = [sys.executable, ROOT/'tools/merge_coverage.py', '-o', merged]
    run([*merge, single, single, empty], work)
    assert json.loads(merged.read_text()) == repeated
    run([*merge, empty, both, single], work)
    combination = json.loads(merged.read_text())
    assert len(combination['instances']) == 3
    for inst in combination['instances']:
        key = inst['id']
        wanted = repeated if key == first['instances'][0]['id'] else union
        assert inst == next(r for r in wanted['instances'] if r['id'] == key)
        assert [r for r in combination['points'] if r['instance'] == key] == [
            r for r in wanted['points'] if r['instance'] == key]
    previous = merged.read_bytes()
    run([*merge, single, both, empty], work)
    assert merged.read_bytes() == previous
    bad = work/'bad.json'
    for fault in ('overflow', 'negative', 'bool', 'duplicate', 'missing', 'inconsistent', 'design',
                  'definition', 'instance', 'unmeasured', 'member'):
        doc = deepcopy(first)
        row = next(r for r in doc['points'] if r['hits'])
        if fault == 'overflow':
            row['hits'] = (1 << 64) - 1
        elif fault == 'negative':
            row['hits'] = -1
        elif fault == 'bool':
            row['hits'] = True
        elif fault == 'duplicate':
            doc['points'].append(row)
        elif fault == 'missing':
            doc['points'].pop()
        elif fault == 'inconsistent':
            row['weight'] += 1
        elif fault == 'design':
            doc['design'] = '0'*64
        elif fault == 'definition':
            doc['definitions'] = 'unknown'
        elif fault == 'instance':
            doc['instances'].append(doc['instances'][0])
        elif fault == 'unmeasured':
            doc['unmeasured'].append({})
        content = json.dumps(doc)
        if fault == 'member':
            content = '{"points":[],'+content[1:]
        bad.write_text(content)
        run([*merge, single, bad], work, 2)
        assert merged.read_bytes() == previous, fault
    for arg in ('parse', '--dump-sir=1'):
        unused = work/'unused.json'
        run([exe, arg, '--coverage='+str(unused), source], work)
        assert not unused.exists()
    run([exe, '--coverage=missing/out', '--result='+str(result_file), source], work, 2)
    assert json.loads(result_file.read_text())['files']['coverage'] == []
    run([exe, '--coverage=', source], work, 2)
    run([exe, '--coverage=one', '--coverage=two', source], work, 2)
    run([exe, '--coverage='+str(result_file), '--result='+str(result_file), source], work, 2)


def check_clocks(exe, work):
    source_dir = ROOT / 'tests/probes/coverage'
    cache = '--cache-dir=' + str(work / 'clock-cache')
    cases = [('clock_receivers', [], '75 25', [1, 1, 1, 0, 0, 0, 0, 2]),
             ('clock_resolved', [], '100', [1, 1]),
             ('clock_fusion', [], '0 b 0 d 0 f', []),
             ('clock_fusion', ['+observe'], '0 b 0 d 0 f',
              [int(i in (9, 15)) for i in range(16)])]
    for name, plusargs, expected, hits in cases:
        source = source_dir / (name + '.sv')
        saved = work / (name + '.sir')
        saved.write_text(run([exe, '--dump-sir=1', source], work).stdout)
        reference = None
        for model in (source, '--load-sir=' + str(saved)):
            for tier in ('vm', 'native'):
                cov, fusion = work / 'clock.json', work / 'fusion.json'
                flags = [cache, '--tier=' + tier, '--coverage=' + str(cov),
                         '--report-fusion=' + str(fusion)]
                result = run([exe, *flags, model, *plusargs], work)
                assert result.stdout.split() == expected.split(), (name, result.stdout)
                doc = json.loads(cov.read_text())
                assert [row['hits'] for row in doc['points']] == hits, (name, doc)
                if reference is None:
                    reference = doc
                assert doc == reference
                if name == 'clock_fusion' and tier == 'native':
                    region, = json.loads(fusion.read_text())['regions']
                    assert region['fused_calls'] > 0
                    assert bool(region['observer_fallbacks']) == bool(plusargs)
    base = (source_dir / 'clock_receivers.sv').read_text()
    clock = 'covergroup counts @(posedge clk);'
    assert base.count(clock) == 1
    source = work / 'unsupported-clock.sv'
    source.write_text('import "DPI-C" function void tick();\n' +
                      base.replace(clock, 'covergroup counts @@(begin tick);'))
    result = run([exe, '--dump-sir=1', source], work, 2)
    assert 'unsupported: a block event of a subroutine without a body here' in result.stderr
    assert source.name + ':' in result.stderr
    # Original format-1 constructors begin directly with the first item.
    # The subsequent clock registration still belongs to that legacy instance.
    typed = (work / 'clock_resolved.sir').read_text()
    legacy, count = re.subn(r'(text\{text="\$coverage\.new";\},name\{text="[^"]+";\},)'
                            r'const\{id=\d+;\},const\{id=\d+;\},', r'\1', typed)
    assert count == 1
    old = work / 'legacy-clock.sir'
    old.write_text(legacy)
    source_run = run([exe, source_dir / 'clock_resolved.sv'], work)
    for tier in ('vm', 'native'):
        result = run([exe, cache, '--tier=' + tier, '--load-sir=' + str(old)], work)
        assert result.stdout == source_run.stdout

    # Reject a malformed registration in a saved design before simulation.
    saved = work / 'clock_resolved.sir'
    bad = work / 'bad-edge.sir'
    text = saved.read_text()
    marker = 'text="posedge"'
    assert text.count(marker) == 1
    bad.write_text(text.replace(marker, 'text="invalid"'))
    result = run([exe, '--load-sir=' + str(bad)], work, 2)
    assert 'coverage clock requires an edge' in result.stderr

    # A strobed sample needs the process that takes it in Postponed, and only
    # that process may ask for the next instance.
    strobed = run([exe, '--dump-sir=1', ROOT / 'tests/suite/proc/covergroup_strobe_stop.sv'],
                  work).stdout
    asks = re.compile(r'(text="\$coverage\.strobe";\},temp\{id=\d+;\},process\{id=)\d+')
    assert asks.search(strobed)
    for changed, message in (
            (asks.sub(r'\g<1>0', strobed, count=1), 'coverage strobe needs a postponed process'),
            (strobed.replace('$coverage.self', '$coverage.strobed', 1),
             'coverage strobed needs a postponed process')):
        assert changed != strobed
        bad.write_text(changed)
        result = run([exe, '--load-sir=' + str(bad)], work, 2)
        assert message in result.stderr, result.stderr


def check_auto_bins(exe, work):
    # Width three has eight values. A limit of three leaves four values in
    # the final bin. Two groups of samples cover each bin's lower boundary.
    source = work / 'auto.sv'
    template = """module top;
  logic signed [2:0] datum;
  covergroup cg;
    option.per_instance=1;
    cp: coverpoint datum { option.auto_bin_max=3; }
  endgroup
  cg g;
  initial begin
    g=new;
    datum=-4; g.sample(); datum=-3; g.sample(); datum=-2; g.sample();
    datum=2; g.sample(); datum=3; g.sample(); datum=1; g.sample();
    datum='x; g.sample(); datum='z; g.sample();
  end
endmodule
"""
    source.write_text(template)
    cov = work / 'auto.json'
    run([exe, '--coverage=' + str(cov), source], work)
    assert [p['hits'] for p in json.loads(cov.read_text())['points']] == [2, 1, 3]
    source.write_text(template.replace('[2:0]', '[16:0]').replace('auto_bin_max=3', 'auto_bin_max=65537'))
    result = run([exe, '--dump-sir=1', source], work, 2)
    assert 'auto.sv:' in result.stderr and 'automatic coverage bin count outside' in result.stderr


def check_merged_clocks(exe, work):
    source = work / "merged-clock.sv"
    source.write_text("""module top;
  bit clk, datum;
  covergroup cg @(posedge clk);
    type_option.merge_instances = 1;
    cp: coverpoint datum { option.at_least = 2; }
  endgroup
  cg first, second;
  int n, total;
  real score;
  initial begin
    first = new;
    second = new;
    #1 clk = 1;
    #1 score = first.get_inst_coverage(n, total);
    $display("%0d/%0d %.0f", n, total, score);
  end
endmodule
""")
    saved = work / "merged-clock.sir"
    text = run([exe, "--dump-sir=1", source], work).stdout
    saved.write_text(text)
    coverage = work / "merged-clock.json"
    for model in (source, "--load-sir=" + str(saved)):
        for tier in ("vm", "native"):
            result = run([exe, "--cache-dir=cache", "--tier=" + tier,
                          "--coverage=" + str(coverage), model], work)
            assert result.stdout == "1/2 50\n", result.stdout
            doc = json.loads(coverage.read_text())
            # Each instance contributed one of the two hits needed by bin zero.
            assert [row["percentage"] for row in doc["instances"]] == [0.0, 0.0]
            assert [row["hits"] for row in doc["points"]] == [1, 0, 1, 0]

    header = re.compile(r'text\{text="\$coverage\.new";\},name\{text="[^"]*";\},'
                        r'const\{id=\d+;\},const\{id=\d+;\},const\{id=(\d+);\}')
    flags = [int(m.group(1)) for m in header.finditer(text)]
    assert len(flags) == 2
    # Bits 0 and 1 are the only flags: give the first constructor's flags 4.
    constants = list(re.finditer(r'constant\{type=type\{[^}]*\};aWords=\[([0-9,]*)\];', text))
    value = constants[flags[0]]
    assert value.group(1) == "1"
    bad = text[:value.start(1)] + "4" + text[value.end(1):]
    saved.write_text(bad)
    assert "invalid merged coverage query flags" in run(
        [exe, "--load-sir=" + str(saved)], work, 2).stderr


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    exe = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory(prefix='coverage files ') as tmp:
        check(exe, Path(tmp))
        check_clocks(exe, Path(tmp))
        check_auto_bins(exe, Path(tmp))
        check_merged_clocks(exe, Path(tmp))
        check_code(exe, Path(tmp), run)
        check_output_identity(exe, Path(tmp))
