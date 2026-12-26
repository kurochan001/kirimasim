# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""CLI 2.10 and ASSERTION_COVERAGE_SPEC, code-1. Stimulus determines every count."""
from copy import deepcopy
import json
from pathlib import Path
import re
import sys

BOTH = '--code-coverage=line,branch'
OUT = '--coverage=code.json'
SAVED = '--load-sir=code.sir'
ROOT = Path(__file__).resolve().parents[2]


def matrix():
    # IEEE 1800-2023 12.4, 12.5, 12.7, 9.3, 9.6 and 18.17. Each body is
    # entered once. Its selected arm runs once. The other arm never runs.
    containers = {
        'process': 'initial begin BODY end',
        'function': 'function automatic void f(); BODY endfunction initial f();',
        'task': 'task automatic f(); BODY endtask initial f();',
        'fork': 'initial fork begin BODY end join',
        'generate': 'if (1) begin : live initial begin BODY end end',
        'production': 'initial randsequence(main) main : part; part : { BODY }; endsequence',
        # Compiled in each rand join; one of them runs.
        'joined': 'initial randsequence(main) main : if (v < 2) one else two; '
                  'one : rand join part rest; two : rand join rest part; rest : { ; }; '
                  'part : { BODY }; endsequence',
        'interface': 'initial begin BODY end',
    }
    bodies = {
        'if': 'if (v) x++; else x--;',
        'case': 'case (v) 1, 2: x++; default: x--; endcase',
        'casez': 'casez (v) 1: x++; endcase',
        'casex': 'casex (v) 1: x++; endcase',
        'inside': 'case (v) inside [1:2]: x++; endcase',
        'select': 'x = v ? 1 : 2;',
    }
    lines = ['module top;']
    expected = {}
    modules = []
    for i, (name, template) in enumerate(containers.items()):
        unit = 'interface' if name == 'interface' else 'module'
        lines.append(f'  u{i} #(.V(1)) a{i}[1:0](); u{i} #(.V(0)) b{i}();')
        modules.append(f'{unit} u{i} #(parameter int V=0); int v=V, x;')
        prefix, suffix = template.split('BODY')
        modules.append(prefix)
        for kind, body in bodies.items():
            modules.append(body)
            for inst, value in [(f'a{i}[0]', 1), (f'a{i}[1]', 1), (f'b{i}', 0)]:
                arms = ('true', 'false') if kind in ('if', 'select') else ('0', 'default')
                expected['top.' + inst, len(modules)] = (kind, dict(zip(arms, (value, 1-value))))
        modules.extend([suffix, f'end{unit}'])
    lines.append('endmodule')
    return '\n'.join(lines + modules) + '\n', len(lines), expected


def check_matrix(exe, work, run):
    source, offset, expected = matrix()
    (work/'matrix.sv').write_text(source)
    saved = run([exe, BOTH, '--dump-sir=1', 'matrix.sv'], work).stdout
    (work/'code.sir').write_text(saved)
    for state in (2, 4):
        for design in ('matrix.sv', SAVED):
            run([exe, f'--state={state}', '--tier=auto', BOTH, OUT, design], work)
            doc = json.loads((work/'code.json').read_bytes())
            if state == 2 and design == 'matrix.sv':
                reference = doc
            assert doc == reference
            code = doc['code']
            assert code['definitions'] == 'code-1' and code['kinds'] == ['line', 'branch']
            assert code['scopes'] == ['top']
            decisions, statements = {}, {}
            for row in code['points']:
                key = row['instance'], row['source'][1] - offset
                if row['kind'] == 'branch':
                    decisions.setdefault(key, []).append((row['arm'], row['count']))
                elif key in expected:
                    statements.setdefault(key, []).append(row['count'])
            assert decisions == {k: list(v[1].items()) for k, v in expected.items()}, decisions
            for key, (kind, arms) in expected.items():
                counts = list(arms.values())
                # No statement for the implicit default or the arms of ?:.
                wanted = [1] + (counts if kind in ('if', 'case') else [] if kind == 'select' else counts[:1])
                assert statements[key] == wanted, (key, kind, statements[key], wanted)


def check_sequence(exe, work, run):
    (work/'part.svh').write_text('x++; x++;\n')
    source = r"""`define PAIR begin x++; x++; end
module top;
  int x=0;
  logic u;
  bit ready;
  wire z;
  assign z = x[0];
  function int f(input int a);
    return a;
    x++;
  endfunction
  initial begin
    `PAIR
    `include "part.svh"
    repeat (2) begin
      x++;
      break;
      x++;
    end
    begin : leave
      disable leave;
      x++;
    end
    x = f(x);
    if (u) x++;
    x = u ? 3 : 7;
    unique0 if (x) x++; else if (!x) x++;
    priority if (1) x++; else if (1) x++; else x--;
    wait (ready) x++;
    #2 x++;
    $finish;
    x++;
  end
  initial #1 ready=1;
  initial #9 x++;
  always @(posedge ready) x++;
  if (0) initial x++;
endmodule
"""
    (work/'sequence.sv').write_text(source)
    run([exe, BOTH, OUT, 'sequence.sv'], work)
    code = json.loads((work/'code.json').read_bytes())['code']
    rows = code['points']

    def at(line, kind='line'):
        return [r for r in rows if r['source'][:2] == [0, line] and r['kind'] == kind]

    def counts(line, kind='line'):
        return [r['count'] for r in at(line, kind)]

    assert [p['ordinal'] for p in at(13)] == [0, 1] and counts(13) == [1, 1]
    assert [p['count'] for p in rows if p['source'][0] != 0] == [1, 1]
    assert counts(9) == [1] and counts(10) == [0]
    for live, dead in [(17, 18), (21, 22), (31, 32)]:
        assert counts(live) == [1] and counts(dead) == [0], (live, dead, rows)
    assert counts(15) == counts(16) == [1]
    assert counts(25, 'branch') == [0, 1] and counts(25) == [1, 0]
    assert counts(26, 'branch') == [1, 1]  # 11.4.11, merge on X
    assert counts(27, 'branch') == counts(28, 'branch') == [1, 0, 0, 0]
    assert counts(29) == counts(30) == [1, 1]
    assert counts(35) == [1, 0] and counts(36) == [2, 1] and counts(37) == []
    assert [(r['source'][1], r['reason']) for r in code['unmeasured']] == [
        (3, 'initializer'), (7, 'continuous'), (15, 'loop')]


def check_selection(exe, work, run):
    source = r"""package p;
  function int f(input int a); if (a) return a; else return 0; endfunction
endpackage
module leaf;
  int v;
  initial begin v = p::f(1); if (v) v++; end
endmodule
module parent; leaf child(); endmodule
module top;
  parent first(), second();
  leaf \first.child ();
endmodule
"""
    (work/'names.sv').write_text(source)
    name = 'names.sv'
    parent = '--coverage-scope=top.first'
    child = parent + '.child'
    escape = '--coverage-scope=top.\\first.child '
    scope = [child, parent, parent]
    branch = '--code-coverage=branch'
    run([exe, name, OUT, BOTH], work)
    code = json.loads((work/'code.json').read_bytes())['code']
    assert code['unmeasured'] and all(not r['instance'] and r['reason'] == 'no-instance'
                                      for r in code['unmeasured'])
    for roots, expected in [(scope, 'top.first.child'), ([escape], 'top.\\first.child ')]:
        run([exe, OUT, branch, *roots, name], work)
        code = json.loads((work/'code.json').read_bytes())['code']
        assert code['kinds'] == ['branch'] and not code['unmeasured']
        assert [(r['instance'], r['count']) for r in code['points']] == [(expected, 1), (expected, 0)]
    text = run([exe, '--dump-sir=1', '--code-coverage=branch,line', *scope, name], work).stdout
    (work/'code.sir').write_text(text)
    run([exe, BOTH, OUT, parent, SAVED], work)
    assert json.loads((work/'code.json').read_bytes())['code']['scopes'] == ['top.first']
    # CLI 2.10 (P12 M2). A tier change must preserve the selected file.
    reference = (work/'code.json').read_bytes()
    for args in (['--tier=vm', '--disable-pass=islands'], ['--enable-pass=islands'],
                 ['--tier=native'], ['--tier=native', '--tier-check'], ['--tier-check']):
        run([exe, BOTH, OUT, parent, SAVED, '--cache-dir=cache', *args], work)
        assert (work/'code.json').read_bytes() == reference, args
    for args in ([SAVED], [BOTH, SAVED], [branch, parent, SAVED], [BOTH, child, SAVED],
                 [parent, name], [BOTH, parent + 'x', name], [BOTH, '--coverage-scope=', name],
                 [BOTH, BOTH, name], [BOTH, '--dump-sir', name],
                 ['parse', BOTH, name], ['inspect', BOTH, name]):
        run([exe, OUT, *args], work, 2)
    for kinds in ('', 'foo', 'line,line', 'branch,', 'line,,branch', 'branch,branch', 'LINE'):
        run([exe, OUT, '--code-coverage=' + kinds, name], work, 2)
    run([exe, BOTH, name], work, 2)
    (work/'code.sir').write_text(run([exe, '--dump-sir=1', name], work).stdout)
    run([exe, BOTH, OUT, SAVED], work, 2)


def check_mutants(exe, work, run):
    # At time 1 the first process has entered #2 and is still suspended.
    source = 'module t; int i; initial begin #2 i++; end initial #1 $finish; endmodule\n'
    (work/'delay.sv').write_text(source)
    line = '--code-coverage=line'
    text = run([exe, line, '--dump-sir=1', 'delay.sv'], work).stdout
    hits = re.findall(r'instr\{op=code.hit;[^]]+\];loc=loc\{[^}]+\};\}', text)
    first, next_hit = hits[:2]

    def replay(sir):
        (work/'code.sir').write_text(sir)
        run([exe, line, OUT, SAVED], work)
        return [r['count'] for r in json.loads((work/'code.json').read_bytes())['code']['points']]

    expected = [1, 0, 1, 1]
    assert replay(text) == expected
    removed = text.replace(first + ',', '', 1)
    duplicated = text.replace(first, first + ',' + first, 1)
    wrong = text.replace(first, next_hit, 1)
    moved = removed.replace(next_hit, first + ',' + next_hit, 1)
    for mutant in (removed, duplicated, wrong, moved):
        assert mutant != text and replay(mutant) != expected

    def reject(sir, old, new, kinds):
        changed = sir.replace(old, new, 1)
        assert changed != sir, old
        (work/'code.sir').write_text(changed)
        run([exe, kinds, OUT, SAVED], work, 2)

    for old, new in [('codeKinds=["line"]', 'codeKinds=["line","line"]'),
                     ('codeScopes=["t"]', 'codeScopes=["unknown"]'),
                     ('kind="line"', 'kind="other"'), ('instance="t"', 'instance="bad"'),
                     ('ordinal=0;', 'ordinal=5;'), ('arm=""', 'arm="true"'),
                     ('reason=""', 'reason="continuous"'), ('reason=""', 'reason="invalid"'),
                     ('aWords=[0]', 'aWords=[65535]'), ('kind=U2;width=32', 'kind=S2;width=32'),
                     (first, first.replace('const{id=0;}', ''))]:
        reject(text, old, new, line)
    (work/'choice.sv').write_text('module m; logic b; int x; initial x = b ? 1 : 2; endmodule')
    choice = run([exe, BOTH, '--dump-sir=1', 'choice.sv'], work).stdout
    pair = re.search(r'operands=\[(const\{id=\d+;\}),(const\{id=\d+;\}),(temp\{id=\d+;\})\]', choice)
    assert pair
    reject(choice, pair.group(), pair.group().replace(pair[2], pair[1]), BOTH)
    reject(choice, pair.group(), pair.group().replace(pair[3], pair[1]), BOTH)
    reject(choice, 'kind="branch";instance="m";loc=loc{file=0;', 'kind="branch";instance="m";loc=loc{file=9;', BOTH)


def check_merge(exe, work, run):
    source = ROOT/'tests/probes/coverage/file_merge.sv'
    base = [exe, source, '+extras=2', '--stats=json']
    plain = run(base, work)
    legacy = run([*base, OUT], work)
    assert plain.stdout == legacy.stdout  # Includes every PerfCount.
    functional = json.loads((work/'code.json').read_bytes())
    assert 'code' not in functional
    for dump in ('--dump-sir', '--dump-sir=1'):
        a = run([exe, source, dump], work).stdout
        assert 'code.hit' not in a and 'codePoints=' not in a
        assert a == run([exe, source, dump, OUT], work).stdout
    result = run([*base, OUT, BOTH], work)
    assert result.stdout.splitlines()[:-1] == plain.stdout.splitlines()[:-1]
    counted = json.loads((work/'code.json').read_bytes())
    assert counted['design'] != functional['design']
    # Constructor IDs include actual instruction offsets. Match each
    # constructor with its counterpart before comparing functional bins.
    actual = deepcopy(counted)
    del actual['code'], actual['design'], functional['design']
    ids = {}
    for old, new in zip(functional['instances'], actual['instances']):
        assert old['id'][:3] == new['id'][:3] and old['id'][4:] == new['id'][4:]
        ids[tuple(new['id'])] = old['id']
        new['id'] = old['id']
    for row in actual['points'] + actual['unmeasured']:
        row['instance'] = ids[tuple(row['instance'])]
    assert actual == functional

    merge = [sys.executable, ROOT/'tools/merge_coverage.py', '-o', 'sum.json', 'code.json', 'second.json']
    second = work/'second.json'
    second.write_text(json.dumps(counted))
    run(merge, work)
    doc = json.loads((work/'sum.json').read_bytes())
    expected = deepcopy(counted['code'])
    for row in expected['points']:
        row['count'] *= 2
    assert doc['code'] == expected
    maximum = (1 << 64) - 1
    for change in ['saturate', 'absent', 'order', 'selection', 'location', 'reason', 'version', 'overflow']:
        other = deepcopy(counted)
        code = other['code']
        if change == 'saturate':
            for row in code['points']:
                row['count'] = maximum
        elif change == 'absent':
            del other['code']
        elif change == 'order':
            code['points'].reverse()
        elif change == 'selection':
            code['scopes'] = ['other']
        elif change == 'location':
            code['points'][0]['source'][1] += 1000
        elif change == 'reason':
            code['unmeasured'].pop()
        elif change == 'version':
            code['definitions'] = 'other'
        elif change == 'overflow':
            code['points'][0]['count'] = maximum + 1
        second.write_text(json.dumps(other))
        run(merge, work, 0 if change == 'saturate' else 2)
        assert all(r['count'] == maximum for r in json.loads((work/'sum.json').read_bytes())['code']['points'])


def check_short_circuit(exe, work, run):
    source = """module top;
  bit enable, flag;
  int result;
  initial begin
    result = enable && (flag ? 1 : 0);
    result = enable ? (flag ? 1 : 0) : 1;
    result = $bits(flag ? 1 : 0);
  end
endmodule
"""
    (work/'short.sv').write_text(source)
    run([exe, OUT, '--code-coverage=branch', 'short.sv'], work)
    code = json.loads((work/'code.json').read_bytes())['code']
    assert [r['count'] for r in code['points']] == [0, 0, 0, 1, 0, 0], code
    assert [r['reason'] for r in code['unmeasured']] == ['constant-folded'] * 2, code


def check_properties(exe, work, run):
    # ASSERTION_COVERAGE_SPEC, "Code points in the coverage file": a select in
    # a concurrent assertion, a sequence or a property has no row; the actions
    # and the procedures around it keep theirs (16.5 to 16.14). One module for
    # each place of the select. w is 1 and n counts the clock's four edges.
    sequence = 'sequence s(x); (w ? x : b) ##1 1; endsequence '
    places = {
        'boolean': ('', 'assert property (@(posedge clk) w ? a : b)'),
        'operand': ('', 'assert property (@(posedge clk) n <= (w ? 5 : 3))'),
        'nested': ('', 'assert property (@(posedge clk) w ? (a ? a : b) : b)'),
        'antecedent': ('', 'assert property (@(posedge clk) (w ? a : b) |-> a)'),
        'consequent': ('', 'assert property (@(posedge clk) a |-> (w ? a : b))'),
        'disable': ('', 'assert property (@(posedge clk) disable iff (w ? b : a) a)'),
        'sampled': ('', 'assert property (@(posedge clk) $past(w ? b : a) == 0)'),
        'sequence': (sequence, 'assert property (@(posedge clk) s(a) |-> a)'),
        'argument': (sequence, 'assert property (@(posedge clk) s(w ? a : b) |-> a)'),
        'property': ('property p; @(posedge clk) w ? a : b; endproperty', 'assert property (p)'),
        'local': ('sequence s; int v; (a, v = w ? 3 : 4) ##0 (v == (w ? 3 : 4)); endsequence',
                  'assert property (@(posedge clk) s |-> a)'),
        'cover': ('', 'cover property (@(posedge clk) w ? a : b)'),
        'matches': (sequence, 'cover sequence (@(posedge clk) s(w ? a : b))'),
    }
    lines, expected = ['module top;'], {}
    modules = []
    for i, (name, (declared, statement)) in enumerate(places.items()):
        lines.append(f'  m{i} in_{name}();')
        modules += [f'module m{i};', '  bit clk, w = 1, a = 1, b; int n, hits;', f'  {declared}',
                    '  always #1 clk = !clk;',
                    '  always @(posedge clk) n <= w ? n + 1 : 0;',
                    f'  {statement} hits += w ? 1 : 2;', 'endmodule']
        # The procedure at each edge; the action at each success. An attempt
        # of s succeeds one edge later. The last one has no later edge.
        successes = 3 if name in ('sequence', 'argument', 'matches') else 4
        expected['top.in_' + name] = {'n <=': 4, 'hits +=': successes}
    text = lines + ['  initial #8 $finish;', 'endmodule'] + modules
    (work/'property.sv').write_text('\n'.join(text) + '\n')
    branch = '--code-coverage=branch'
    (work/'code.sir').write_text(run([exe, branch, '--dump-sir=1', 'property.sv'], work).stdout)
    for state in (2, 4):
        for args in (['--tier=vm', 'property.sv'], ['--tier=native', 'property.sv'], [SAVED]):
            run([exe, f'--state={state}', '--cache-dir=property-cache', branch, OUT, *args], work)
            code = json.loads((work/'code.json').read_bytes())['code']
            assert not code['unmeasured'], code['unmeasured']
            found = {}
            for row in code['points']:
                line = text[row['source'][1] - 1]
                what = next(k for k in ('hits +=', 'n <=') if k in line)
                # The last select of the line is the one of the action.
                assert row['source'][2] == line.rindex('?') + 1, (line, row)
                found.setdefault(row['instance'], {}).setdefault(what, []).append(
                    (row['arm'], row['count']))
            assert found == {k: {w: [('true', c), ('false', 0)] for w, c in v.items()}
                             for k, v in expected.items()}, found


def check_assertion_lines(exe, work, run):
    # ASSERTION_COVERAGE_SPEC "Code points in the coverage file" (#357). The
    # statements of the scope's items are lines of their own; ACT marks an
    # action. The clock has four rising edges and the values hold at each.
    concurrent = {
        'assert': 'assert property (@(posedge clk) a |-> b)',
        'assume': 'assume property (@(posedge clk) b)',
        'cover': 'cover property (@(posedge clk) a && b)',
        'sequence': 'cover sequence (@(posedge clk) a)',
        'restrict': 'restrict property (@(posedge clk) b);',
    }
    text, expected = [], {}
    kinds = {'module': '{}', 'interface': '{}', 'program': '{}', 'generate': 'if (1) begin : g {} end'}
    top = ['module top;']
    for kind, form in kinds.items():
        container = 'module' if kind == 'generate' else kind
        # A program has neither an always nor a deferred assertion item (24.3, A.1.7).
        # It keeps the simulation going for the four edges: no assertion does (24.3).
        procedures = ['initial #8;'] if kind == 'program' else [
            'always @(posedge clk) assert property (a |-> b);', 'd: assert #0 (a);']
        for name, statement in concurrent.items():
            for label in ('', 'l: '):
                unit = f'{kind}_{name}{len(label)}'
                top.append(f'  {unit} i_{unit}(clk);')
                body = label + statement
                body += '' if name == 'restrict' else ' /*ACT*/ hits();'
                text += [f'{container} {unit}(input bit clk);', '  bit a = 1, b = 1;',
                         '  function automatic void hits(); endfunction', '  ' + form.format(body),
                         *procedures, '  initial assert property (@(posedge clk) a);',
                         f'end{container}']
                want = [('initial', [1, 1])] if kind == 'program' else [
                    ('initial', [1]), ('always', [5, 4]), ('#0', [1])]
                if name != 'restrict':
                    want.append(('ACT', [4]))
                expected[f'top.i_{unit}'] = sorted(want)
    top = ['module top;', '  bit clk;', *top[1:], '  always #1 clk = !clk;',
           '  initial #8 $finish;', 'endmodule']
    text = top + text
    (work/'items.sv').write_text('\n'.join(text) + '\n')
    line = '--code-coverage=line'
    (work/'code.sir').write_text(run([exe, line, '--dump-sir=1', 'items.sv'], work).stdout)
    for args in (['--tier=vm', 'items.sv'], ['--tier=native', 'items.sv'], [SAVED]):
        run([exe, '--cache-dir=items-cache', line, OUT, *args], work)
        code = json.loads((work/'code.json').read_bytes())['code']
        found = {}
        for row in code['points']:
            if row['instance'] == 'top':
                continue
            source = text[row['source'][1] - 1]
            what = next((k for k in ('initial', 'always', '#0', 'ACT') if k in source), source)
            found.setdefault(row['instance'], {}).setdefault(what, []).append(row['count'])
        assert {k: sorted(v.items()) for k, v in found.items()} == expected, found


def check_assertion_actions(exe, work, run):
    # The action of an assertion of each kind, an item and in a procedure,
    # runs where the kind says (16.3, 16.4) and counts there. a is 1, b is 0.
    actions = {
        'simple': ('initial assert (a)', 'hits();', 'hits();', (1, 0)),
        'observed': ('assert #0 (a)', 'hits();', 'hits();', (1, 0)),
        'final': ('assert final (b)', 'hits();', 'hits();', (0, 1)),
        'cover': ('l: cover #0 (a)', 'hits();', None, (1,)),
        'observed_body': ('initial assert #0 (b)', 'hits();', 'hits();', (0, 1)),
        'final_body': ('initial assert final (a)', 'hits();', 'hits();', (1, 0)),
        'task': ('initial assume #0 (b)', '$info("t");', '$info("f");', (0, 1)),
        'method': ('initial assert #0 (a)', 'h.hits();', 'hits();', (1, 0)),
        'expect': ('initial expect (@(posedge clk) a)', 'hits();', 'hits();', (1, 0)),
        'concurrent': ('l: assert property (@(posedge clk) b)', 'hits();', 'hits();', (0, 4)),
    }
    top, text = ['module top;', '  bit clk;'], []
    for name, (head, first, other, _) in actions.items():
        top.append(f'  m_{name} i_{name}(clk);')
        text += [f'module m_{name}(input bit clk);', '  bit a = 1, b;',
                 '  class c; function void hits(); endfunction endclass', '  c h = new;',
                 '  function automatic void hits(); endfunction', '  ' + head,
                 f'    /*0*/ {first}', *([f'    else /*1*/ {other}'] if other else []), 'endmodule']
    text = top + ['  always #1 clk = !clk;', '  initial #8 $finish;', 'endmodule'] + text
    (work/'actions.sv').write_text('\n'.join(text) + '\n')
    line = '--code-coverage=line'
    (work/'code.sir').write_text(run([exe, line, '--dump-sir=1', 'actions.sv'], work).stdout)
    for args in (['--tier=vm', 'actions.sv'], ['--tier=native', 'actions.sv'], [SAVED]):
        run([exe, '--cache-dir=items-cache', line, OUT, *args], work)
        code = json.loads((work/'code.json').read_bytes())['code']
        found = {name: {} for name in actions}
        for row in code['points']:
            source = text[row['source'][1] - 1]
            if '/*' in source:
                arm = int(source[source.index('/*') + 2])
                found[row['instance'].removeprefix('top.i_')][arm] = row['count']
        assert found == {n: dict(enumerate(a[3])) for n, a in actions.items()}, found


def check_tiers(exe, work, run):
    # TEST_SUITE P12 M2. Keep the scheduling pass fixed when comparing
    # evaluations. The matrix, short circuit and sequence also run flat.
    source = """module t;
  bit a, x, y;
  always_comb begin x = a; x = ~a; end
  always_comb y = x;
  initial begin #1 a = 1; #1 $display("%b", y); $finish; end
endmodule
"""
    (work/'hit.sv').write_text(source)
    args = [exe, OUT, '--cache-dir=tier-cache', '--report-tier=tier.jsonl',
            '--report-fusion=fusion.json']
    chain = ROOT/'bench/comb_chain.sv'
    # CLI 2.10. Reuse one cache across plain, line and line+branch models.
    run([*args, '--tier=native', '--state=2', chain, '+n=8'], work)
    plain = list((work/'tier-cache').rglob('model.cpp'))
    assert plain and all('code_coverage' not in p.read_text() for p in plain)
    for state in (2, 4):
        for design in ('matrix.sv', 'sequence.sv', 'short.sv', 'hit.sv', chain):
            stimulus = ['+n=8'] if design == chain else []
            kinds = ['--code-coverage=line', BOTH] if stimulus else [BOTH]
            for kind in kinds:
                flags = [*args, f'--state={state}', kind, design, *stimulus]
                reference = run([*flags, '--tier=vm', '--enable-pass=islands'], work)
                expected = (work/'code.json').read_bytes()
                routes = [['--tier=native'], ['--tier-check']]
                if not stimulus:
                    routes.append(['--tier=vm', '--disable-pass=islands'])
                    routes.extend([[tier, '--disable-pass=islands']
                                   for tier in ('--tier=native', '--tier-check')])
                for route in routes:
                    result = run([*flags, *route], work)
                    assert result.stdout == reference.stdout, (flags, route)
                    assert (work/'code.json').read_bytes() == expected, (flags, route)
                    if stimulus:
                        rows = (work/'tier.jsonl').read_text().splitlines()
                        key = 'check_native_calls' if '--tier-check' in route else 'native_calls'
                        assert sum(json.loads(row)[key] for row in rows) > 0
                        regions = json.loads((work/'fusion.json').read_bytes())['regions']
                        assert sum(r['fused_member_evals'] for r in regions) > 0
    # Stop before the second resumption. Only reached statements count.
    partial = None
    for route in ('--tier=vm', '--tier=native', '--tier-check'):
        run([*args, route, BOTH, '--max-time=1ns', 'hit.sv'], work, 4)
        counts = (work/'code.json').read_bytes()
        if partial is None:
            partial = counts
            rows = json.loads(counts)['code']['points']
            assert rows[0]['count'] == 2 and rows[-1]['count'] == 0
        assert counts == partial, route
    run([*args, '--tier=native', '--state=2', chain, '+n=8'], work)
    assert 'code' not in json.loads((work/'code.json').read_bytes())

    # A stale uninstrumented module under the right name must not run.
    cache = work/'stale-cache'
    flags = [exe, OUT, BOTH, '--tier=native', '--state=2', f'--cache-dir={cache}', chain, '+n=8']
    run(flags, work)
    modules = list(cache.rglob('model.so'))
    assert len(modules) == 1 and len(plain) == 1
    plain[0].with_suffix('.so').replace(modules[0])
    result = run(flags, work, 2)
    assert 'identity or layout mismatch' in result.stderr, result.stderr


def check_reconverging_paths(exe, work, run):
    # TEST_SUITE P12 M2, CODEGEN_SPEC "Island execution on tier 1".
    # One input reaches the comparator directly and through a second
    # stage. Separate wake-ups can expose the intermediate disagreement.
    source = work/'paths.sv'
    source.write_text("""module paths;
  bit a, direct, first, second, different;
  always_comb direct = a;
  always_comb first = a;
  always_comb second = first;
  always_comb begin
    if (direct != second)
      different = 1;
    else
      different = 0;
  end
  initial begin
    #1 a = 1;
    #1 $display("%b %b %b", direct, second, different);
  end
endmodule
""")
    saved = work/'paths.sir'
    saved.write_text(run([exe, BOTH, '--dump-sir=1', source], work).stdout)
    report = work/'paths.jsonl'

    def comparator():
        rows = map(json.loads, report.read_text().splitlines())
        return next(r for r in rows if r['name'] == 'paths.always_comb3')

    for state in (2, 4):
        identities = []
        for enabled in (False, True):
            schedule = '--enable-pass=islands' if enabled else '--disable-pass=islands'
            args = [exe, f'--state={state}', schedule, '--cache-dir=paths-cache',
                    f'--report-tier={report}']
            # Independently count evaluations without any probes. Initial
            # settlement and the final value agree. Only the intervening
            # evaluation can take the true arm (IEEE 1800-2023 9.2.2.2, 12.4).
            plain = run([*args, '--tier=vm', source], work)
            assert plain.stdout == '1 1 0\n'
            entries = comparator()['vm_entries']
            assert entries == (2 if enabled else 3)
            flags = [*args, BOTH, OUT, '--load-sir='+str(saved)]
            vm = run([*flags, '--tier=vm'], work)
            assert vm.stdout == plain.stdout and comparator()['vm_entries'] == entries
            reference = (work/'code.json').read_bytes()
            doc = json.loads(reference)
            counts = {(p['source'][1], p['arm']): p.pop('count') for p in doc['code']['points']}
            assert counts[7, ''] == entries
            assert counts[7, 'true'] == counts[8, ''] == entries - 2
            assert counts[7, 'false'] == counts[10, ''] == 2
            identities.append(doc)
            for tier, key in (('--tier=native', 'native_calls'), ('--tier-check', 'check_native_calls')):
                result = run([*flags, tier], work)
                assert result.stdout == plain.stdout
                assert (work/'code.json').read_bytes() == reference, (state, schedule, tier)
                row = comparator()
                assert row[key] == (entries if enabled else 0), row
                if not enabled:
                    assert row['vm_entries'] == entries
        assert identities[0] == identities[1]


def check_probed_calls_and_loops(exe, work, run):
    # CODEGEN_SPEC P12 M2. Neither an unconditional hit in a copy
    # function nor the hit after loop initialization changes eligibility.
    (work/'copy-loop.sv').write_text("""module t;
  logic [7:0] a, b, c;
  function automatic logic [7:0] copy(input logic [7:0] v);
    copy = v;
  endfunction
  always_comb b = copy(a);
  always_comb begin
    for (int unsigned i = 0; i < 8; i = i + 1)
      c[i] = b[7-i];
  end
  initial begin
    #1 a = 8'h56; #1 $display("%h", c);
  end
endmodule
""")
    args = [exe, BOTH, OUT, '--cache-dir=copy-cache', '--report-tier=calls.jsonl', 'copy-loop.sv']
    for state in (2, 4):
        flags = [*args, f'--state={state}']
        reference = run([*flags, '--tier=vm'], work)
        expected = (work/'code.json').read_bytes()
        # Initial settle and one change to a. The loop takes eight trips.
        points = json.loads(expected)['code']['points']
        assert [(p['source'][1], p['count']) for p in points[:4]] == [
            (4, 2), (6, 2), (8, 2), (9, 16)]
        for route, key in [('--tier=native', 'native_calls'), ('--tier-check', 'check_native_calls')]:
            assert run([*flags, route], work).stdout == reference.stdout
            assert (work/'code.json').read_bytes() == expected
            rows = [json.loads(line) for line in (work/'calls.jsonl').read_text().splitlines()]
            assert [r[key] for r in rows if r['island'] is not None] == [2, 2], rows


def check_generated_hits(exe, work, run):
    # Corrupt only generated instructions. Reordering leaves the totals
    # unchanged and must still report the first differing hit (CLI 2.10).
    first = 'coverage->hit(ctx,0u)'
    second = 'coverage->hit(ctx,1u)'
    requirement = '{KIRIMA_SERVICE_CODE_COVERAGE,KIRIMA_CODE_COVERAGE_VERSION}'
    for name, before, after, diagnostic in (
        ('missing', first, 'KIRIMA_DONE', 'at hit 0 expected 0 got 1'),
        ('duplicate', first, f'({first},{first})', 'at hit 1 expected 1 got 0'),
        ('redirect', first, 'coverage->hit(ctx,2u)', 'at hit 0 expected 0 got 2'),
        ('reorder', first, second, 'at hit 0 expected 0 got 1'),
        ('fused', second, 'KIRIMA_DONE', 'at hit 1 expected 1 got end'),
        ('version', requirement, '{KIRIMA_SERVICE_CODE_COVERAGE,3}', 'identity or layout mismatch'),
    ):
        compiler = work/('compiler-' + name)
        compiler.write_text(f"#!{sys.executable}\n" + f"""
import os, sys
from pathlib import Path
for arg in sys.argv[1:]:
    if arg.endswith('model.cpp'):
        path = Path(arg)
        plain, marker, fused = path.read_text().partition('static void fused_member0')
        assert marker
        if {name!r} in ('fused', 'version'):
            assert fused.count({before!r}) == 1
            fused = fused.replace({before!r}, {after!r})
        else:
            assert plain.count({before!r}) == 1
            if {name!r} == 'reorder':
                plain = plain.replace({second!r}, 'swap_hit')
            plain = plain.replace({before!r}, {after!r}).replace('swap_hit', {first!r})
        path.write_text(plain + marker + fused)
os.execvp('c++', ['c++', *sys.argv[1:]])
""")
        compiler.chmod(0o700)
        result = run([exe, OUT, '--tier-check', '--state=2', '--code-coverage=line',
                      f'--cxx={compiler}', '--cache-dir=hit-cache', 'hit.sv'],
                     work, 2 if name == 'version' else 3)
        if name != 'version':
            assert 'code hit mismatch in process 0' in result.stderr, result.stderr
        assert diagnostic in result.stderr, result.stderr


def check_code(exe, work, run):
    check_matrix(exe, work, run)
    check_sequence(exe, work, run)
    check_selection(exe, work, run)
    check_mutants(exe, work, run)
    check_merge(exe, work, run)
    check_short_circuit(exe, work, run)
    check_properties(exe, work, run)
    check_assertion_lines(exe, work, run)
    check_assertion_actions(exe, work, run)
    check_tiers(exe, work, run)
    check_reconverging_paths(exe, work, run)
    check_probed_calls_and_loops(exe, work, run)
    check_generated_hits(exe, work, run)
