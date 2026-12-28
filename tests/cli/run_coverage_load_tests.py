#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check $load_coverage_db (IEEE 1800-2023 19.9; ASSERTION_COVERAGE_SPEC,
"Results of P5.5"): for each kind of covergroup and each moment of the load, a
run that loads the file of another one writes what tools/merge_coverage.py
makes of the two files, and its queries give what one run with the samples of
both gives."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from copy import deepcopy
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
MERGE = ROOT / 'tools/merge_coverage.py'

# name: (declarations, constructions, samples of the first run, of the second).
# `a` and `b` are the sampled variables; each sample is a statement list. The
# second run begins with a value that ends no transition of the first.
KINDS = {
    'automatic': ('covergroup c; p: coverpoint a; endgroup c g;', 'g = new;',
                  'a = 1; g.sample(); a = 2; g.sample();', 'a = 2; g.sample(); a = 3; g.sample();'),
    'ranges': ('covergroup c; p: coverpoint a { bins lo = {[0:3]}; bins mid[2] = {[4:9]};'
               ' ignore_bins no = {5}; bins rest = default; } endgroup c g;', 'g = new;',
               'a = 1; g.sample(); a = 12; g.sample();', 'a = 5; g.sample(); a = 4; g.sample();'),
    'default array': ('covergroup c; p: coverpoint a { bins lo = {[0:12]}; bins rest[] = default; }'
                      ' endgroup c g;', 'g = new;',
                      'a = 14; g.sample();', 'a = 15; g.sample(); a = 1; g.sample();'),
    'transitions': ('covergroup c; p: coverpoint a { bins up = (1 => 2 => 3); bins back = (3 => 1);'
                    ' bins other = default sequence; } endgroup c g;', 'g = new;',
                    'a = 1; g.sample(); a = 2; g.sample(); a = 3; g.sample();',
                    'a = 9; g.sample(); a = 3; g.sample(); a = 1; g.sample();'),
    'cross': ('covergroup c; p: coverpoint a { bins x = {1}; bins y = {2}; }'
              ' q: coverpoint b { bins z = {[0:7]}; bins w = {[8:15]}; }'
              ' r: cross p, q { bins one = binsof(p.x) && binsof(q.z); } endgroup c g;', 'g = new;',
              'a = 1; b = 1; g.sample();', 'a = 1; b = 9; g.sample(); a = 2; b = 2; g.sample();'),
    'implicit points': ('covergroup c; r: cross a, b { option.at_least = 2; } endgroup c g;', 'g = new;',
                        'a = 1; b = 1; g.sample();', 'a = 1; b = 1; g.sample(); b = 3; g.sample();'),
    'argument': ('covergroup c(int n); p: coverpoint a { bins lo = {[0:n]}; bins hi[] = {[n+1:9]}; }'
                 ' endgroup c g;', 'g = new(k + 4);',
                 'a = 3; g.sample(); a = 8; g.sample();', 'a = 7; g.sample(); a = 9; g.sample();'),
    'argument cross': ('covergroup c(int n); p: coverpoint a { bins v[] = {[0:n]}; }'
                       ' q: coverpoint b { bins w[] = {1, 2}; } r: cross p, q; endgroup c g;',
                       'g = new(k + 2);', 'a = 1; b = 1; g.sample();', 'a = 0; b = 2; g.sample();'),
    'argument merged': ('covergroup c(int n); type_option.merge_instances = 1;'
                        ' p: coverpoint a { bins v[] = {[0:n]}; } endgroup c g, h;',
                        'g = new(k + 1); h = new(k + 3);', 'a = 1; g.sample(); a = 3; h.sample();',
                        'a = 0; h.sample(); a = 1; h.sample();'),
    'individual': ('covergroup c; option.get_inst_coverage = 1; type_option.merge_instances = 1;'
                   ' p: coverpoint a { bins v[] = {[0:3]}; } endgroup c g, h;', 'g = new; h = new;',
                   'a = 1; g.sample();', 'a = 2; h.sample(); g.sample();'),
    'options': ('covergroup c; option.weight = 3; option.goal = 80; option.name = "the \\"name\\"";'
                ' option.comment = "a\\\\b\\nc\\377d/日本 é 😀";'
                ' p: coverpoint a { option.at_least = 2; option.weight = 2; option.goal = 70;'
                ' bins v[] = {[0:2]}; } q: coverpoint b; endgroup c g;', 'g = new;',
                'a = 1; g.sample(); a = 2; g.sample();', 'a = 1; g.sample();'),
    'weightless': ('covergroup c; option.weight = 0; p: coverpoint a; endgroup c g;', 'g = new;',
                   'a = 1; g.sample();', 'a = 2; g.sample();'),
    'no bins': ('covergroup c; p: coverpoint a { ignore_bins all = {[0:15]}; } q: coverpoint b;'
                ' endgroup c g;', 'g = new;', 'b = 1; g.sample();', 'b = 2; g.sample();'),
    'real': ('real x; covergroup c; p: coverpoint x { bins lo = {[0.0:1.5]}; bins hi = {[2.0:9.0]}; }'
             ' endgroup c g;', 'g = new;', 'x = 1.0; g.sample();', 'x = 3.0; g.sample();'),
    'wide': ('bit [99:0] x; covergroup c; p: coverpoint x { bins one = {100\'h1 << 90};'
             ' bins two = {7}; } endgroup c g;', 'g = new;',
             'x = 100\'h1 << 90; g.sample();', 'x = 7; g.sample();'),
    'enumeration': ('typedef enum {RED, GREEN, BLUE} color; color x; covergroup c; p: coverpoint x;'
                    ' endgroup c g;', 'g = new;', 'x = GREEN; g.sample();', 'x = BLUE; g.sample();'),
    'array': ('covergroup c; p: coverpoint a { bins v[] = {[0:3]}; } endgroup c g[3];',
              'foreach (g[i]) g[i] = new;', 'a = 1; g[0].sample(); g[2].sample();',
              'a = 2; g[1].sample(); g[2].sample();'),
    'class': ('class holder; bit [3:0] v; covergroup c; p: coverpoint v { bins w[] = {[0:3]}; }'
              ' endgroup function new(); c = new; endfunction endclass holder g, h;',
              'g = new; h = new;', 'g.v = 1; g.c.sample();', 'h.v = 1; h.c.sample(); g.v = 2; g.c.sample();'),
}


def module(names, queries):
    """Each kind in a scope of its own. +samples=1, 2 or 3 selects the samples;
    +load=0, 10 or 20 the time of the load, which is before the constructions,
    after them, or after the samples."""
    text = ['module top;']
    for i, name in enumerate(names):
        decl, new, first, second = KINDS[name]
        query = ''.join(f'$display("{name} %0d {q} %0.6f", samples, {q});' for q in queries)
        text.append(f'''  if (1) begin : k{i}
    bit [3:0] a, b; int k, samples;
    {decl}
    initial begin
      if (!$value$plusargs("samples=%d", samples)) samples = 0;
      k = $test$plusargs("larger") ? 1 : 0;
      #5;
      if (!$test$plusargs("without={i}.")) begin {new} end
      #10;
      if (!$test$plusargs("without={i}.")) begin
        if (samples & 1) begin {first} end
        if (samples & 2) begin {second} end
      end
      #10;
      {query}
    end
  end''')
    text.append('''  int when; string file;
  initial begin
    if ($value$plusargs("load=%d", when) && $value$plusargs("file=%s", file)) begin
      #when;
      $load_coverage_db(file);
      if ($test$plusargs("twice")) $load_coverage_db(file);
    end
  end
  initial #30 $display("overall %0.6f", $get_coverage());
endmodule
''')
    return '\n'.join(text)


class Runner:
    def __init__(self, exe, work):
        self.exe, self.work = exe, work

    def run(self, name, source, *args, code=0, out=None):
        """The standard output and the lines of the warnings and errors."""
        cache = f'--cache-dir={self.work / "cache"}'
        command = [self.exe, cache, *args, *([f'--coverage={out}'] if out else []), source]
        r = subprocess.run([str(c) for c in command], cwd=self.work, capture_output=True, text=True,
                           timeout=300, errors='surrogateescape')
        assert r.returncode == code, (name, r.returncode, r.stdout[-500:], r.stderr[-1500:])
        return r.stdout, [line for line in (r.stdout + r.stderr).splitlines()
                          if 'warning:' in line or 'error:' in line]

    def merge(self, out, *files):
        subprocess.run([sys.executable, MERGE, '-o', out, *files], cwd=self.work, check=True,
                       timeout=60)
        return load(self.work / out)


def load(path):
    return json.loads(Path(path).read_text(encoding='utf-8'))


def same(name, have, want):
    """Whether two files hold the same, up to rounding of the percentages."""
    have, want = deepcopy(have), deepcopy(want)
    for doc in (have, want):
        for row in doc['instances']:
            row['percentage'] = round(row['percentage'], 9)
    for key in want:
        assert have[key] == want[key], (name, key, [
            (x, y) for x, y in zip(have[key], want[key]) if x != y][:2], len(have[key]), len(want[key]))
    assert have.keys() == want.keys(), name


QUERIES = {name: ('c::get_coverage()', *(f'{g}.get_inst_coverage()' for g in handles))
           for name, handles in {**{n: ('g',) for n in KINDS}, 'argument merged': ('g', 'h'),
                                 'individual': ('g', 'h'), 'array': ('g[0]', 'g[1]', 'g[2]')}.items()}
QUERIES['class'] = ('g.c.get_coverage()', 'g.c.get_inst_coverage()', 'h.c.get_inst_coverage()')
QUERIES['transitions'] = ('c::get_coverage()', 'c::p::get_coverage()', 'g.get_inst_coverage()')


def check_kind(r, name):
    source = r.work / f'{name.replace(" ", "_")}.sv'
    source.write_text(module([name], QUERIES[name]))
    stem = source.stem
    first, second = f'{stem}.1.json', f'{stem}.2.json'
    r.run(name, source, '+samples=1', out=first)
    r.run(name, source, '+samples=2', out=second)
    both, _ = r.run(name, source, '+samples=3')
    want = r.merge(f'{stem}.m.json', first, second)
    for when in (0, 10, 20):
        for tier in ('vm', 'native') if when == 10 else ('vm',):
            out = f'{stem}.{when}.{tier}.json'
            text, lines = r.run(name, source, f'--tier={tier}', '+samples=2', f'+load={when}',
                                f'+file={first}', out=out)
            assert not lines, (name, when, lines)
            same((name, when, tier), load(r.work / out), want)
            # The queries of the run are those of one run with every sample.
            assert text.replace(f'{name} 2', f'{name} 3').splitlines()[:-1] == both.splitlines()[:-1], \
                (name, when, tier, text, both)
            assert text.splitlines()[-1] == both.splitlines()[-1], (name, when, tier, text, both)
    # Two loads add twice; an instance that the run does not construct stays.
    r.run(name, source, '+samples=2', '+load=0', f'+file={first}', '+twice', out=f'{stem}.t.json')
    same((name, 'twice'), load(r.work / f'{stem}.t.json'), r.merge(f'{stem}.mt.json', first, first, second))


def check_unconstructed(r):
    # Declarations that only the file has count in $get_coverage (19.9), and are
    # in the file that the run writes.
    names = [n for n in KINDS if n != 'weightless']
    source = r.work / 'all.sv'
    source.write_text(module(names, ()))
    r.run('all', source, '+samples=1', out='all.1.json')
    whole, _ = r.run('all', source, '+samples=1')
    empty = [f'+without={i}.' for i in range(len(names))]
    text, lines = r.run('all', source, '+samples=2', '+load=20', '+file=all.1.json', *empty, out='all.l.json')
    assert not lines, lines
    same('unconstructed', load(r.work / 'all.l.json'), load(r.work / 'all.1.json'))
    assert text == whole, (text, whole)
    # Another writer spells the same JSON in other ways: tools/merge_coverage.py
    # with escapes, and a person with white space.
    r.merge('all.n.json', 'all.1.json')
    (r.work / 'all.w.json').write_text(json.dumps(load(r.work / 'all.1.json'), indent=1).replace('/', '\\/'))
    for other in ('all.n.json', 'all.w.json'):
        r.run('all', source, '+samples=2', '+load=20', f'+file={other}', *empty, out='all.o.json')
        same(other, load(r.work / 'all.o.json'), load(r.work / 'all.1.json'))
    assert text != r.run('all', source, '+samples=2', *empty)[0]
    # Some constructed and some not.
    some = empty[::2]
    r.run('all', source, '+samples=2', *some, out='all.2.json')
    want = r.merge('all.m.json', 'all.1.json', 'all.2.json')
    for when in (0, 20):
        r.run('all', source, '+samples=2', f'+load={when}', '+file=all.1.json', *some, out='all.s.json')
        same(('some', when), load(r.work / 'all.s.json'), want)
    # A design from a saved SIR is the same design.
    saved = r.work / 'all.sir'
    done = subprocess.run([r.exe, '--dump-sir=1', source], cwd=r.work, capture_output=True, timeout=120)
    assert done.returncode == 0, done.stderr[-500:]
    saved.write_bytes(done.stdout)
    r.run('saved', f'--load-sir={saved}', '+samples=2', '+load=0', '+file=all.1.json', *some,
          out='all.v.json')
    same('saved', load(r.work / 'all.v.json'), want)


def check_written_options(r):
    """Options that the run of the file wrote (19.7.1) stay with an instance
    that this run does not construct: the threshold of a bin, and a weight of 0
    of an instance without a bin to count, which makes its coverage 100 %."""
    source = r.work / 'written.sv'
    source.write_text('''module top;
  bit [3:0] a;
  covergroup c; p: coverpoint a { bins v[] = {[0:3]}; } endgroup
  covergroup e; p: coverpoint a { ignore_bins all = {[0:15]}; } endgroup
  covergroup z; endgroup
  c g;
  e h;
  z i;
  initial begin
    if ($test$plusargs("make")) begin
      g = new; h = new; i = new;
      g.p.option.at_least = 2; h.option.weight = 0;
      a = 1; g.sample(); g.sample(); a = 2; g.sample(); h.sample();
    end
    else $load_coverage_db("written.json");
    $display("%0.2f %0.2f", $get_coverage(), c::get_coverage());
  end
endmodule
''')
    made, _ = r.run('written', source, '+make', out='written.json')
    text, lines = r.run('written', source, out='written.l.json')
    assert not lines and text == made, (lines, text, made)
    doc = load(r.work / 'written.json')
    assert [p['at_least'] for p in doc['points']] == [2] * 4, doc['points']
    assert [i['percentage'] for i in doc['instances']] == [25, 100, 0], doc['instances']
    same('written options', load(r.work / 'written.l.json'), doc)
    # An instance without a coverpoint has no row but its own, which comes once.
    doc['instances'].append(doc['instances'][-1])
    (r.work / 'written.json').write_text(json.dumps(doc))
    _, lines = r.run('an instance without items twice', source)
    assert len(lines) == 1 and 'malformed' in lines[0], lines


def check_places(r):
    """The forms of the name and the places of the call."""
    source = r.work / 'places.sv'
    source.write_text('''package p;
  function automatic void read(string s); $load_coverage_db(s); endfunction
endpackage
module top;
  bit [3:0] a;
  covergroup c; q: coverpoint a { bins v[] = {[0:9]}; } endgroup
  c g = new;
  reg [8*6:1] packed_name = "f.json";
  string name = "f.json";
  class reader;
    string s = "f.json";
    function void go(); $load_coverage_db(s); endfunction
  endclass
  reader r = new;
  task automatic later(string s); #1 $load_coverage_db({s, ".json"}); endtask
  initial begin
    a = 1; g.sample();
    if ($test$plusargs("literal")) $load_coverage_db("f.json");
    if ($test$plusargs("variable")) $load_coverage_db(name);
    if ($test$plusargs("integral")) $load_coverage_db(packed_name);
    if ($test$plusargs("method")) r.go();
    if ($test$plusargs("function")) p::read("f.json");
    if ($test$plusargs("task")) later("f");
    if ($test$plusargs("fork")) fork #2 $load_coverage_db("f.json"); join_none
    if ($test$plusargs("absolute")) begin void'($value$plusargs("absolute=%s", name)); $load_coverage_db(name); end
  end
  final begin
    if ($test$plusargs("last")) $load_coverage_db("f.json");
  end
endmodule
''')
    r.run('places', source, out='f.json')
    want = r.merge('f2.json', 'f.json', 'f.json')
    for place in ('literal', 'variable', 'integral', 'method', 'function', 'task', 'fork', 'last',
                  f'absolute={r.work / "f.json"}'):
        for tier in ('vm', 'native'):
            r.run(place, source, f'--tier={tier}', f'+{place}', out='g.json')
            same((place, tier), load(r.work / 'g.json'), want)
    # The file that a run reads is the one that it replaces at its end.
    (r.work / 'h.json').write_bytes((r.work / 'f.json').read_bytes())
    r.run('own', source, f'+absolute={r.work / "h.json"}', out='h.json')
    same('own', load(r.work / 'h.json'), want)


FAULTS = {
    'absent': None,
    'a directory': None,
    'no JSON': lambda d, t: t[:-20],
    'more than one value': lambda d, t: t + '{}',
    'a member twice': lambda d, t: t.replace('{', '{"schema":"kirimasim.coverage/1",', 1),
    'too deep': lambda d, t: '[' * 100 + ']' * 100,
    'a number too large': lambda d, t: t.replace('"hits":1', '"hits":18446744073709551616', 1),
    'a real count': lambda d, t: t.replace('"hits":1', '"hits":1.0', 1),
    'a negative count': lambda d, t: t.replace('"hits":1', '"hits":-1', 1),
    'a control character': lambda d, t: t.replace('"label":"q"', '"label":"q\t"', 1),
    'half a character': lambda d, t: t.replace('"label":"q"', '"label":"\\ud800"', 1),
    'another schema': lambda d, t: d.update(schema='kirimasim.coverage/2'),
    'other definitions': lambda d, t: d.update(definitions='functional-2'),
    'another design': lambda d, t: d.update(design='0' * 64),
    'no instances': lambda d, t: d.pop('instances'),
    'no unmeasured items': lambda d, t: d.pop('unmeasured'),
    'an instance twice': lambda d, t: d['instances'].append(d['instances'][-1]),
    'instances out of order': lambda d, t: d['instances'].reverse(),
    'a short identity': lambda d, t: d['instances'][0]['id'].pop(),
    'an unknown place': lambda d, t: move(d, [0, 0, 0, 77, 0]),
    'another type': lambda d, t: d['instances'][0].update(type='top.d'),
    'a missing item': lambda d, t: d['instances'][0].update(items=2),
    'points of no instance': lambda d, t: d['instances'].pop(),
    'a missing bin': lambda d, t: d['points'].pop(),
    'a bin twice': lambda d, t: d['points'].insert(0, d['points'][0]),
    'another number of bins': lambda d, t: fewer(d),
    'an unknown kind': lambda d, t: d['points'][0].update(kind='bin'),
    'another kind': lambda d, t: [p.update(kind='cross-bin') for p in d['points']],
    'another label': lambda d, t: [p.update(label='z') for p in d['points']],
    'two labels': lambda d, t: d['points'][0].update(label='z'),
    'another source': lambda d, t: [p.update(source=[0, 1, 1]) for p in d['points']],
    'another bin name': lambda d, t: d['points'][3].update(name='v[4]'),
    'a name that is no string': lambda d, t: d['points'][3].update(name=4),
    'a threshold of 0': lambda d, t: [p.update(at_least=0) for p in d['points']],
}


def fewer(doc):
    """Nine bins instead of ten, in each instance."""
    doc['points'] = [p for p in doc['points'] if p['bin'] != 9]
    for p in doc['points']:
        p['bins'] = 9


def move(doc, identity):
    old = doc['instances'][-1]['id']
    for row in doc['points']:
        if row['instance'] == old:
            row['instance'] = identity
    doc['instances'][-1]['id'] = identity


def check_faults(r):
    """A file that is not there is a warning, and one that is no coverage of
    this design an error with a result: nothing of it is loaded."""
    source = r.work / 'faults.sv'
    source.write_text('''module top;
  bit [3:0] a;
  covergroup c; q: coverpoint a { bins v[] = {[0:9]}; } endgroup
  c g = new, h = new;
  initial begin
    a = 1; g.sample(); a = 2; h.sample();
    if ($test$plusargs("read"))
      repeat (2)
        $load_coverage_db("bad.json");
    $display("done %0.2f", $get_coverage());
  end
endmodule
''')
    good, _ = r.run('faults', source, out='good.json')
    text = (r.work / 'good.json').read_text(encoding='utf-8')
    for fault, change in FAULTS.items():
        work = r.work / fault.replace(' ', '_')
        work.mkdir()
        bad = work / 'bad.json'
        if fault == 'a directory':
            bad.mkdir()
        elif change:
            doc = json.loads(text)
            changed = change(doc, text)
            bad.write_text(changed if isinstance(changed, str) else json.dumps(doc))
        local = Runner(r.exe, work)
        out, lines = local.run(fault, source, '+read', out='out.json')
        assert out.splitlines()[-1] == good.splitlines()[-1], (fault, out)
        have, want = load(work / 'out.json'), json.loads(text)
        del have['sources'], want['sources']  # Another working directory.
        assert have == want, fault
        if change:
            # A run-time error is given each time.
            assert len(lines) == 2 and all(': error: ' in x and "$load_coverage_db: 'bad.json' " in x and
                                           'no coverage is loaded' in x for x in lines), (fault, lines)
            what = ('another design' if fault == 'another design' else
                    'no coverage file of this version'
                    if fault in ('no JSON', 'more than one value', 'a member twice', 'too deep',
                                 'a number too large', 'a control character', 'half a character',
                                 'another schema', 'other definitions') else
                    'other bins' if fault in ('an unknown place', 'another type', 'another number of bins',
                                              'another kind', 'another label', 'another source',
                                              'another bin name') else 'malformed')
            assert what in lines[0], (fault, lines)
        else:
            assert len(lines) == 1 and lines[0].endswith(
                "faults.sv:9:9: warning: $load_coverage_db cannot read 'bad.json'; no coverage is loaded"), lines
    # The counts stay at the largest number.
    doc = json.loads(text)
    # One bin has a hit of the run, and the other none; the file is read twice.
    for point in doc['points'][1:3]:
        point['hits'] = (1 << 64) - 1
    (r.work / 'bad.json').write_text(json.dumps(doc))
    r.run('most', source, '+read', out='out.json')
    assert [p['hits'] for p in load(r.work / 'out.json')['points'][:4]] == \
        [0, (1 << 64) - 1, (1 << 64) - 1, 0]


def counts_by_instance(doc):
    out = {}
    for p in doc['points']:
        out.setdefault(tuple(p['instance']), []).append(p['hits'])
    return out


def check_other_bins(r):
    """An instance whose constructor lays out other bins than the file has."""
    source = r.work / 'other.sv'
    source.write_text(module(['argument', 'automatic'], ()))
    r.run('other', source, '+samples=1', out='o.1.json')
    r.run('other', source, '+samples=2', '+larger', out='o.2.json')
    own = load(r.work / 'o.2.json')
    # The instance is there: nothing is loaded.
    _, lines = r.run('other', source, '+samples=2', '+larger', '+load=20', '+file=o.1.json', out='o.l.json')
    assert len(lines) == 1 and "has other bins for an instance of 'top.k0.c'" in lines[0], lines
    same('present', load(r.work / 'o.l.json'), own)
    # It is constructed later: its counts are left out, with a warning at the constructor,
    # whichever of the two has more bins.
    smaller = load(r.work / 'o.1.json')
    for mine, options, others in ((own, ['+larger'], smaller), (smaller, [], own)):
        (r.work / 'o.f.json').write_text(json.dumps(others))
        samples = '+samples=2' if options else '+samples=1'
        _, lines = r.run('other', source, samples, *options, '+load=0', '+file=o.f.json', out='o.l.json')
        assert len(lines) == 1 and 'other.sv:9:' in lines[0] and \
            'warning: $load_coverage_db has read other bins for this covergroup instance' in lines[0], lines
        have, run, before = (counts_by_instance(doc) for doc in (load(r.work / 'o.l.json'), mine, others))
        first, second = sorted(run)
        assert have[first] == run[first]
        assert have[second] == [x + y for x, y in zip(run[second], before[second])]


def check_bytes(r):
    """A byte of a name that is no character is written by its number, and read so."""
    source = r.work / 'bytes.sv'
    source.write_text("""module top;
  bit [1:0] v;
  covergroup group;
    option.per_instance = 1;
    coverpoint v;
  endgroup
  group g;
  initial
    if ($test$plusargs("load")) $load_coverage_db("bytes.1.json");
    else begin
      g = new;
      g.set_inst_name({"caf", 8'he9, "/", 8'hc3, 8'ha9});
      g.sample();
    end
endmodule
""")
    r.run('bytes', source, out='bytes.1.json')
    first = (r.work / 'bytes.1.json').read_bytes()
    assert b'"caf\\u00e9/\xc3\xa9"' in first, first
    _, lines = r.run('bytes', source, '+load', out='bytes.2.json')
    assert not lines and (r.work / 'bytes.2.json').read_bytes() == first, lines


def check_names(r):
    """The instances that a run constructs have the names that they have without a loaded file."""
    source = r.work / 'names.sv'
    source.write_text("""module top;
  class holder #(int W = 1);
    int v;
    covergroup cg; option.per_instance = 1; coverpoint v { bins b[2] = {[0:1]}; } endgroup
    function new(int x); cg = new; v = x; cg.sample(); endfunction
  endclass
  covergroup plain with function sample(int v); coverpoint v { bins b[2] = {[0:1]}; } endgroup
  initial begin
    automatic holder #(1) p;
    automatic holder #(2) q;
    automatic plain r, s;
    if ($test$plusargs("load")) $load_coverage_db("names.1.json");
    p = new(0); q = new(1); p = new(1); r = new; s = new;
    $display("%s %s %s %s", p.cg.option.name, q.cg.option.name, r.option.name, s.option.name);
  end
endmodule
""")
    names = 'top.holder#(1)::cg_1 top.holder#(2)::cg_0 top.plain_0 top.plain_1\n'
    for loads in ([], ['+load']):
        text, lines = r.run('names', source, *loads, out='names.1.json')
        assert text == names and not lines, (loads, text, lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    exe = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory(prefix='coverage load ') as tmp:
        root = Path(tmp).resolve()

        def job(task):
            name, function, *args = task
            work = root / name.replace(' ', '_')
            work.mkdir()
            function(Runner(exe, work), *args)

        jobs = [(name, check_kind, name) for name in KINDS]
        jobs += [('unconstructed', check_unconstructed), ('places', check_places),
                 ('written options', check_written_options),
                 ('faults', check_faults), ('other bins', check_other_bins),
                 ('bytes', check_bytes), ('names', check_names)]
        with ThreadPoolExecutor(min(4, os.cpu_count() or 1)) as pool:
            list(pool.map(job, jobs))


if __name__ == '__main__':
    main()
