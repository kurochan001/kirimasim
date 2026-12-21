#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Original source checks for fixed array members in automatic records."""

import argparse
from dataclasses import dataclass
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import bounded_run  # noqa: E402


@dataclass
class Case:
    name: str
    source: str
    warnings: tuple[str, ...] = ()


TYPES = '''typedef struct {
  int words[3:1];
  logic [128:0] wide[-1:0][2:1];
  string text[2];
  real fraction[2];
  int preset[2]='{11,13};
} record_t;
typedef struct {int prefix=17; record_t inner;} nested_t;
'''


def module(declarations, body):
    return ('`timescale 1ns/1ns\nmodule top;\n' + declarations
            + '\ninitial begin\n' + body + '\n$display("passed");\nend\nendmodule\n')


def ordering_cases():
    types = """
typedef struct {logic signed [64:0] key[2]; string text;} fields_t;
typedef struct {fields_t info; int tag; int payload[2];} row_t;
"""
    keys = [-2, 1, -2, 4]
    for lo, hi in [(-2, 1), (5, 2)]:
        step = 1 if lo < hi else -1
        bounds = f'[{lo}:{hi}]'
        init = []
        for pos, key in enumerate(keys):
            i = lo + pos * step
            init.append(f"""rows[{i}].info.key[0] = {key};
rows[{i}].info.key[1] = {pos + 40};
rows[{i}].info.text = "record-{pos}";
rows[{i}].tag = {pos + 10};
rows[{i}].payload[0] = {pos + 20}; rows[{i}].payload[1] = {pos + 30};""")
        for method in ('sort', 'rsort', 'reverse'):
            order = (list(reversed(range(len(keys)))) if method == 'reverse' else
                     sorted(range(len(keys)), key=keys.__getitem__, reverse=method == 'rsort'))
            arguments = ('(entry) with (entry.info.key[which])'
                         if method != 'reverse' else '()')
            checks = '\n'.join(
                f'''if (rows[{i}].info.key[0] !== {keys[pos]} ||
    rows[{i}].info.key[1] !== {pos + 40} || rows[{i}].info.text != "record-{pos}" ||
    rows[{i}].tag != {pos + 10} || rows[{i}].payload[0] != {pos + 20} ||
    rows[{i}].payload[1] != {pos + 30}) $fatal(1,"payload at {i}");'''
                for i, pos in zip(range(lo, hi + step, step), order)
            )
            for home in ('slot', 'frame', 'ref', 'selected'):
                body = '\n'.join(init) + '\n' + f'rows.{method}{arguments};\n' + checks
                if home == 'slot':
                    source = module(types + f'row_t rows{bounds}; int which=0;', body)
                elif home == 'frame':
                    source = module(types, f'automatic row_t rows{bounds};\n'
                                            'automatic int which=0;\n' + body)
                elif home == 'ref':
                    routine = (f'task automatic order_rows(ref row_t rows{bounds});\n'
                               'int which=0;\n' + body + '\nendtask\n')
                    source = module(types + f'row_t actual{bounds};\n' + routine,
                                    'order_rows(actual);')
                else:
                    declarations = types + f'row_t rows[2]{bounds}; int which=0, count=0;\n'
                    body = re.sub(r'\brows\[', 'rows[0][', body)
                    body = body.replace(f'rows.{method}', f'rows[count++].{method}')
                    source = module(declarations, body + '\nif (count!=1) $fatal(1,"receiver");')
                yield Case(f'ordering_{method}_{home}_{lo}_{hi}', source)

    yield Case('ordering_preserves_refs_inside_moved_members', module("""
typedef int queue_t[$];
typedef struct {int id; queue_t items;} row_t;
row_t rows[2];
task automatic order_rows(ref int held);
  rows.sort() with (item.id);
  held = 97;
endtask
""", """
rows[0].id = 4; rows[0].items.push_back(41);
rows[1].id = 1; rows[1].items.push_back(11);
order_rows(rows[0].items[0]);
if (rows[0].id != 1 || rows[0].items[0] != 11 ||
    rows[1].id != 4 || rows[1].items[0] != 97) $fatal(1,"moved queue ref");
"""))


def container_cases():
    """7.4, 7.5, 7.6 and 7.10. Each member row belongs to its outer element."""
    record = """typedef struct {
  int tag;
  logic [64:0] a[4:2];
  bit [3:0] b[-2:0];
} entry;
"""
    init = """src = '{7, '{65'h10000000000000001, 2, 3}, '{4,5,6}};"""
    for kind, suffix, key, prep in (
            ('queue', '[$]', '1', 'c = {src,src};'),
            ('dynamic', '[]', '1', 'c = new[2];'),
            ('integer_key', '[int]', '17', ''),
            ('string_key', '[string]', '"k"', '')):
        for storage in ('static', 'automatic'):
            decl = f"entry c{suffix}, backup{suffix};"
            body = f"""
  entry src, dst;
  int i, j, invalid;
  logic [64:0] ordered[5:7];
  {init}
  {prep}
  c[{key}] = src;
  backup = c;
  i = 3;
  j = -1;
  c[{key}].a[i++][63+:2] = 3;
  c[{key}].b[j++] += 4;
  invalid = 5;
  c[{key}].a[invalid] = '1;
  dst = c[{key}];
  if (i != 4 || j != 0 || dst.tag != 7) $fatal(1, "indices");
  if (dst.a[4] !== 65'h10000000000000001 || dst.a[3] !== 65'h18000000000000002 ||
      dst.a[2] !== 3 || dst.b[-1] != 9 || dst.b[-2] != 4 || dst.b[0] != 6)
    $fatal(1, "selected row");
  if (backup[{key}].a[3] !== 2 || backup[{key}].b[-1] != 5) $fatal(1, "copy");
  ordered = c[{key}].a;
  if (ordered[5] !== dst.a[4] || ordered[7] !== dst.a[2]) $fatal(1, "order");
  c[{key}].a = '{{11, 12, 13}};
  if (c[{key}].a[3] !== 12 || c[{key}].b[-1] != 9) $fatal(1, "whole row");
  c.delete();
  if (c.size() || backup[{key}].a[4] !== src.a[4]) $fatal(1, "delete");
"""
            if storage == 'automatic':
                design = module(record + f"task automatic check_rows(); {decl}\n{body}endtask",
                                "check_rows();")
            else:
                design = module(record + decl, body)
            yield Case(f'member_row_{storage}_{kind}', design)
    yield Case('member_row_queue_methods', module(record + """
entry q[$], d[], src, dst, pair[2];
task automatic update(ref entry v[$]);
  v[0].a[2] += 1;
endtask
""", init + """
  q.push_back(src);
  update(q);
  q.insert(0, src);
  pair = q;
  if (pair[0].a[2] !== 3 || pair[1].a[2] !== 4 ||
      pair[0].b[-1] != 5 || pair[1].tag != 7) $fatal(1, "fixed destination");
  dst = q.pop_back();
  if (dst.a[2] !== 4 || q[0].a[2] !== 3) $fatal(1, "pop");
  d = new[1];
  d[0] = q.pop_front();
  d = new[3](d);
  if (q.size() || d[0].a[4] !== 65'h10000000000000001 || d[0].b[-2] != 4)
    $fatal(1, "resize");
"""))
    yield Case('member_row_nested_singleton', module("""
typedef struct { logic [7:0] one[7:7]; int tag; } nested;
typedef struct { int k; nested inner; } entry;
entry q[$], src, dst;
int i, j;
""", """
  src = '{4, '{'{8'he5}, 9}};
  q = '{src, src};
  i = 0; j = 7;
  q[i++].inner.one[j++][3:0] = 4'hc;
  dst = q[0];
  if (i != 1 || j != 8 || dst.inner.one[7] !== 8'hec || dst.inner.tag != 9 ||
      q[1].inner.one[7] !== 8'he5) $fatal(1, "nested singleton");
"""))


def element_reference_cases():
    """7.4.5, 7.8.7, 7.10.3 and 13.5.2. The cell stays live across a wait."""
    yield Case('member_row_live_alias', module("""
typedef logic [64:0] word_t;
typedef struct { int tag; word_t values[4:2]; } rec_t;
rec_t q[$], src;
int i, j;
task automatic forward_ref(ref word_t x, const ref word_t y);
  #1;
  q.push_front(src);
  #1;
  q[1].values[3] = 9;
  if (x !== 9 || y !== 9) $fatal(1, "stale");
  x[63+:2] = 3;
  if (y !== 65'h18000000000000009 || q[1].values[3] !== y) $fatal(1, "alias");
  if (q[0].values[3] !== 2 || q[1].values[2] !== 3 || q[1].values[4] !== 1)
    $fatal(1, "neighbor");
  q.delete(1);
  #1;
  x = '1;
  if (y !== '1 || q[0].values[3] !== 2) $fatal(1, "detached");
endtask
task automatic hold(ref word_t w);
  forward_ref(w, w);
endtask
""", """
  src = '{11,'{1,2,3}};
  q.push_back(src);
  i = 0;
  j = 3;
  hold(q[i++].values[j++]);
  if (i != 1 || j != 4) $fatal(1, "indices");
"""))
    for keytype, key in (('string', '"key"'), ('bit [128:0]', "129'h10000000000000003")):
        yield Case('member_row_ref_' + keytype.split()[0], module(f"""
typedef struct {{ int tag; logic [6:0] data[-2:0]; }} entry;
entry h[{keytype}];
task automatic fill(ref logic [6:0] leaf);
  #1;
  leaf = 7'b10xz011;
endtask
""", f"""
  fill(h[{key}].data[-1]);
  if (h.num() != 1 || !h.exists({key}) || h[{key}].data[-1] !== 7'b10xz011)
    $fatal(1, "key or value");
  h[{key}].tag = 21;
  fill(h[{key}].data[-2]);
  if (h[{key}].tag != 21 || h[{key}].data[-1] !== 7'b10xz011 ||
      h[{key}].data[-2] !== 7'b10xz011) $fatal(1, "neighbors");
"""))
    yield Case('fixed_row_ref_dynamic', module("""
int d[][-1:1];
task automatic update(ref int a, const ref int b);
  a = 12;
  if (d[0][0] != 12 || b != 12) $fatal(1, "write");
  d = new[2](d);
  #1;
  a = 18;
  if (b != 18 || d[0][0] != 12) $fatal(1, "resized");
endtask
""", """
  d = new[1];
  d[0] = '{1, 2, 3};
  update(d[0][0], d[0][0]);
  if (d[0][-1] != 1 || d[0][1] != 3) $fatal(1, "adjacent");
"""))
    yield Case('fixed_row_ref_invalid', module("""
logic [8:0] rows[$][3:1];
logic [31:0] j;
task automatic missing(ref logic [8:0] a);
  if (a !== 'x) $fatal(1, "read");
  a = 7;
  if (a !== 'x) $fatal(1, "write");
endtask
""", """
  rows.push_back('{1,2,3});
  j = 4;
  missing(rows[0][j]);
  j = 'x;
  missing(rows[0][j]);
  if (rows[0][3] !== 1 || rows[0][2] !== 2 || rows[0][1] !== 3)
    $fatal(1, "out of bounds");
"""))


def row_default_cases():
    """7.2.2, 7.4.5, 7.5.1 and 7.8.7. A missing row and a missing leaf differ."""
    # The last element starts at bit zero. The adjacent element has
    # nonzero X/Z bits in the same word, outside the argument's width.
    for left, right in ((1, 0), (-2, -1)):
        for width in (3, 65):
            yield Case(f'member_default_ref_{left}_{width}', module(f"""
typedef logic [{width - 1}:0] word_t;
typedef struct {{ word_t v[{left}:{right}] = '{{'z, 3}}; }} rec;
rec q[$], d[];
int absent, last;
task automatic check(const ref word_t y);
  if (y !== {width}'h3) $fatal(1, "low element");
  #1;
  if (y !== {width}'h3) $fatal(1, "retained default");
endtask
""", f"""
  absent = 4;
  last = {right};
  check(q[absent].v[last]);
  check(d[absent].v[last]);
  if (q.size() || d.size()) $fatal(1, "unexpected insertion");
"""))
    record = """
typedef logic [64:0] word_t;
typedef struct {
  int tag = 11;
  word_t v[2:0] = '{65'h10000000000000001,65'hz2,65'h3};
  int a[-1:1] = '{10,20,30};
} rec;
function automatic word_t read(const ref word_t y);
  return y;
endfunction
"""
    yield Case('member_default_missing', module(record + """
rec d[], q[$];
int absent, j;
""", """
  absent = 6;
  j = 1;
  d = new[1];
  d[0].v[1] = 12;
  d = new[3](d);
  if (d[0].v[1] !== 12 || d[1].v[1] !== 65'hz2 || d[2].a[-1] != 10 ||
      d[1].v[2] !== 65'h10000000000000001 || d[1].tag != 11)
    $fatal(1, "resize and padding");
  if (q[absent].v[2] !== 65'h10000000000000001 || d[absent].v[j] !== 65'hz2 ||
      read(q[absent].v[2]) !== 65'h10000000000000001 || read(d[absent].v[j]) !== 65'hz2)
    $fatal(1, "missing row");
  if (d[0].v[absent] !== 'x || read(d[0].v[absent]) !== 'x || q.size() != 0)
    $fatal(1, "invalid leaf");
"""))
    for kind, keytype, key in (('string', 'string', '"k"'), ('integer', 'int', '12')):
        yield Case('member_default_' + kind, module(record + f"""
rec h[{keytype}];
""", f"""
  h[{key}].a[0] = 7;
  if (h.num() != 1 || h[{key}].tag != 11 || h[{key}].a[0] != 7 ||
      h[{key}].a[-1] != 10 || h[{key}].a[1] != 30 || read(h[{key}].v[1]) !== 65'hz2)
    $fatal(1, "sibling");
  h.delete({key});
  h[{key}].v[0]++;
  if (h[{key}].v[0] !== 4 || h[{key}].v[2] !== 65'h10000000000000001 ||
      h[{key}].a[0] != 20) $fatal(1, "recreated entry");
"""))
    yield Case('member_default_enclosing', module("""
typedef struct {int row[4:5] = '{3,4};} inner_t;
typedef struct {inner_t inner = '{'{8,9}}; bit [2:0] zero[2] = '{0,0};} outer_t;
task automatic grow(ref outer_t d[]);
  d = new[2];
endtask
""", """
  automatic outer_t d[];
  grow(d);
  if (d[1].inner.row[4] != 8 || d[1].inner.row[5] != 9 || d[0].zero[0] != 0)
    $fatal(1, "enclosing default");
"""))


def queue_index_cases():
    # IEEE 1800-2023 7.10.1, 20.7 and 21.3.4.3. An unpacked element is
    # stored in columns. The queue index is common to all of them (SIR 4.2).
    types = '''
typedef struct {int tag=17; int samples[2];} reading_t;
int calls;
function automatic int offset(); calls++; return 1; endfunction
'''
    for bound, suffix in (('[$]', 'open'), ('[$:3]', 'bounded')):
        decl = f'reading_t frames{bound};'
        for place, extra, local in (
                ('module', decl, ''),
                ('automatic', '', 'automatic ' + decl)):
            body = f"""
{local}
automatic reading_t saved;
automatic int distances[$] = '{{9, 1}};
calls = 0;
if ($size(frames) != 0 || $right(frames) != -1 || frames[$].tag != 17)
  $fatal(1, "empty queue");
for (int i=0; i<3; i++) begin
  saved.tag = 30+i;
  saved.samples[0] = i+50; saved.samples[1] = i+70;
  frames.push_back(saved);
end
if ($size(frames) != 3 || $left(frames) != 0 || $right(frames) != 2 ||
    $low(frames) != 0 || $high(frames) != 2 || $increment(frames) != -1)
  $fatal(1, "queue bounds");
if (frames[$].tag != 32 || frames[$-1].samples[1] != 71 ||
    frames[$-distances[$]].tag != 31 || frames[frames.size()-1].samples[0] != 52)
  $fatal(1, "index scope");
saved = frames[$-offset()];
if (calls!=1 || saved.tag!=31 || saved.samples[1]!=71)
  $fatal(1, "read once");
frames[$].samples[0] = 90;
frames[$-1].tag = 15;
if (frames[2].samples[0]!=90 || frames[2].samples[1]!=72 || frames[1].tag!=15)
  $fatal(1, "field update");
frames[$-offset()] = frames[$];
if (calls!=2 || frames[1].tag!=32 || frames[1].samples[0]!=90 || frames[1].samples[1]!=72)
  $fatal(1, "write once");
if ($sscanf("86", "%d", frames[$-offset()].tag)!=1 || calls!=3 ||
    frames[1].tag!=86 || frames[2].tag!=32)
  $fatal(1, "captured target");
void'(frames.pop_back());
if (frames[$].tag!=86 || frames[$-1].tag!=30 || $high(frames)!=1)
  $fatal(1, "new last element");
"""
            yield Case(f'queue_index_{place}_{suffix}', module(types + extra, body))

    declarations = """
typedef struct { int number=19; int row[2]; } data_t;
typedef data_t batch_t[$];
data_t d[], v;
batch_t groups[$], a, b;
int k;
function automatic int visit(); k++; return 1; endfunction
"""
    yield Case("queue_of_queues", module(declarations, """
k=0;
v.number=44; v.row[1]=87;
a.push_back(v); v.number=22; a.push_back(v);
v.number=12; b.push_back(v);
groups[0]=a; groups[1]=b;
if ($size(groups[$])!=1 || $right(groups[$-1])!=1) $fatal(1,"size");
v=groups[$-visit()][$-1];
if(k!=1 || v.number!=44 || v.row[1]!=87) $fatal(1,"read");
groups[$-visit()][$].number=73;
if(k!=2 || groups[0][1].number!=73 || groups[1][0].number!=12) $fatal(1,"write");
if($sscanf("101","%d",groups[$-visit()][$].number)!=1 || k!=3 || groups[0][1].number!=101)
  $fatal(1,"capture");
"""))
    yield Case("array_of_records", module(declarations, """
if ($size(d)!=0 || $high(d)!=-1 || $right(d)!=-1) $fatal(1,"empty");
d=new[4]; k=1;
if ($size(d,k)!=4 || $low(d)!=0 || $left(d)!=0 || $high(d)!=3 || $right(d,k)!=3)
    $fatal(1,"bounds");
d=new[2](d);
if ($size(d)!=2 || $high(d)!=1) $fatal(1,"resized");
"""))
    yield Case("queue_by_key", module("""
typedef struct {int code=2; int word[2];} item_t;
item_t table_by_key[string][$], item;
""", """
if ($size(table_by_key["missing"])!=0 || table_by_key.exists("missing")) $fatal(1,"absent");
item.code=4; table_by_key["ok"].push_back(item);
item.code=5; table_by_key["ok"].push_back(item);
if (table_by_key["ok"][$].code!=5 || table_by_key["ok"][$-1].code!=4) $fatal(1,"index");
"""), ("read of a nonexistent associative array entry",))


def associative_declaration_cases():
    # A default on the array overrides the one on a member (7.8.6).
    # Reads do not insert. A reference makes the entire record first (7.9.11).
    for width in (8, 65, 129):
        for key, index in (('int', '-5'), ('string', '"cell"')):
            decl = f"""
typedef logic [{width - 1}:0] word_t;
typedef word_t row_t [3:2];
typedef row_t matrix_t [-1:0];
typedef struct {{int tag=72; matrix_t m;}} record_t;
localparam word_t high = word_t'(1) << {width - 1};
localparam record_t seed = '{{17, '{{'{{high,22}},'{{33,44}}}}}};
record_t items [{key}] = '{{default:seed}};
record_t other [{key}] = '{{default:record_t'{{12, '{{'{{1,2}},'{{3,4}}}}}}}};
record_t plain [{key}];
task automatic change(ref row_t r);
  if (r[2] !== 44) $fatal(1,"first read through ref");
  r[2] = r[3]+1;
endtask
task automatic run;
  record_t local_items [{key}] = '{{default:seed}};
  if (local_items.num()!=0 || local_items[{index}].tag!=17) $fatal(1,"automatic");
  local_items[{index}].tag++;
  if (local_items[{index}].tag!=18 || local_items[{index}].m[-1][3]!==high)
    $fatal(1,"other member");
endtask
"""
            body = f"""
if (items[{index}].tag!=17 || items[{index}].m[-1][3]!==high ||
    items.exists({index}) || items.num()!=0) $fatal(1,"missing read");
change(items[{index}].m[0]);
if (items.num()!=1 || items[{index}].m[0][2]!==34 ||
    items[{index}].m[-1][3]!==high || items[{index}].tag!=17)
  $fatal(1,"ref");
other=items;
plain=other;
items.delete();
if (items.num()!=0 || items[{index}].m[0][2]!==44 || other[{index}].m[0][2]!==34 ||
    plain[{index}].tag!=17) $fatal(1,"copy");
other.delete({index});
if (other[{index}].tag!=12 || other[{index}].m[0][2]!==4 || other.num()!=0 ||
    plain[{index}].m[0][2]!==34) $fatal(1,"destination");
run(); run();
"""
            yield Case(f'declared_missing_{key}_{width}', module(decl, body))
    yield Case('declared_missing_zero', module("""
typedef struct {int tag; bit ready;} item_t;
localparam item_t zero = '{0, 0};
item_t quiet[int] = '{default:zero};
item_t ordinary[int];
""", """
if (quiet[3].tag!=0 || quiet[3].ready!=0 || quiet.exists(3)) $fatal(1,"explicit zero");
if (ordinary[3].tag!=0 || ordinary.exists(3)) $fatal(1,"ordinary");
"""), ("read of a nonexistent associative array entry",))
    yield Case('declared_missing_invalid', module("""
typedef struct {int tag;} item_t;
localparam item_t seed = '{37};
item_t items[logic [7:0]] = '{default:seed};
""", """
if (items[8'hxz].tag!=37 || items.num()!=0) $fatal(1,"invalid index");
"""), ("associative array index contains X or Z",))


def check_saved_defaults(binary, root, failures):
    checks = 0
    for case in associative_declaration_cases():
        path = root / (case.name + '.sv')
        path.write_text(case.source)
        for flags in (['--tier=native', path.name], ['--dump-sir=1', path.name],
                      ['--load-sir=default.sir']):
            result = bounded_run.run([binary, *flags], cwd=root, timeout=40)
            dump = flags[0] == '--dump-sir=1'
            warnings = tuple(re.findall(r': warning: (.*)', result.stderr))
            if (result.returncode or re.search(r': (?:fatal|error):', result.stderr) or
                    (not dump and result.stdout != 'passed\n') or
                    warnings != (() if dump else case.warnings)):
                failures.append(f'{case.name} {flags}: exit={result.returncode}\n{result.stderr}')
                break
            if dump:
                (root / 'default.sir').write_text(result.stdout)
                path.unlink()
            checks += 1
    return checks


def whole_row_reference_cases():
    """13.5.2, 7.8.7, 7.10.3. Follow the same row across calls and a wait."""
    for left, right, middle in [(3, 1, 2), (-3, -1, -2)]:
        for width in (5, 32, 65, 129):
            # Preserve the high bit and its four-state neighbour during a part write.
            high = f"{width}'b1x" + '0' * (width - 2)
            decl = f"""
typedef logic [{width-1}:0] word_t;
typedef word_t samples_t [{left}:{right}];
typedef struct {{ int id=13; samples_t v='{{7, {high}, 12}}; }} record_t;
record_t q[$], replacement, first, d[], h[int], names[string];
samples_t rows[$];
int seen, key;
task automatic leaf(ref word_t part);
  part[2:1] = 2'b11;
endtask
task automatic change(ref samples_t a, const ref samples_t view);
  #2;
  a[{left}]++;
  leaf(a[{middle}]);
  a[{right}][3:0] -= 2;
  if (view[{left}] !== 8 || view[{middle}] !== ({high} | {width}'d6) ||
      view[{right}] !== 10) $fatal(1, "alias");
  seen++;
endtask
task automatic forward(ref samples_t a);
  change(a, a);
endtask
"""
            for label, init, actual, shift, final, extra in [
                    ('queue', 'q.push_back(first);', 'q[key++].v',
                     'q.push_front(replacement);', 'q[1].v',
                     'q[0].v[' + str(left) + '] !== 3 || q[1].id != 13 || key != 1'),
                    ('bare', 'rows.push_back(first.v);', 'rows[0]',
                     'rows.push_front(replacement.v);', 'rows[1]',
                     'rows[0][' + str(left) + '] !== 3'),
                    ('dynamic', 'd = new[1]; d[0] = first;', 'd[0].v', '', 'd[0].v',
                     'd[0].id != 13'),
                    ('int', '', 'h[key++].v', '', 'h[0].v',
                     'key != 1 || h.num() != 1 || h[0].id != 13'),
                    ('string', '', 'names["id"].v', '', 'names["id"].v',
                     'names.num() != 1 || names["id"].id != 13')]:
                body = f"""
replacement.v[{left}] = 3;
{init}
fork
  forward({actual});
  begin #1; {shift} end
join
if (seen != 1 || {extra} || {final}[{left}] !== 8 ||
    {final}[{middle}] !== ({high} | {width}'d6) || {final}[{right}] !== 10)
  $fatal(1, "row after return");
"""
                yield Case(f'whole_{label}_{left}_{width}', module(decl, body))


def matrix_member_cases():
    """Use both directions at every level, including a selected, forwarded row."""
    for width in (5, 32, 65, 129):
        for rev in range(4):
            i, j = ((-1, 0) if rev & 1 else (0, -1))
            left, right = ((2, 4) if rev & 2 else (4, 2))
            # The top bit crosses a word boundary at widths 65 and 129.
            start = (1 << (width - 1)) | 5
            decl = f"""
typedef logic [{width-1}:0] item_t;
typedef item_t row_t [{left}:{right}];
typedef row_t matrix_t [{i}:{j}];
typedef struct {{
  int id=9;
  matrix_t nums='{{'{{12,11,10}},'{{4,{width}'h{start:x},6}}}};
}} rec_t;
rec_t source, guard, q[$], h[int], d[];
int index={j}, col=3, evals=0;
function automatic int pos(); evals++; return index; endfunction
task automatic change(ref item_t v); v[1:0] = 3; endtask
task automatic step(ref row_t a);
  #2;
  if (a[col] !== {width}'h{start:x}) $fatal(1,"read at call");
  change(a[col]);
  a[{right}] += 2;
endtask
task automatic relay(ref matrix_t m);
  step(m[pos()]);
endtask
"""
            for label, init, actual, concurrent, after, guard in [
                    ('queue', 'q.push_back(source);', 'step(q[$].nums[pos()]);',
                     'q.push_front(guard);', 'q[1]', f'q[0].nums[{j}][3] !== 2'),
                    ('assoc', '', 'step(h[-7].nums[pos()]);', '', 'h[-7]',
                     'h.num() != 1 || !h.exists(-7)'),
                    ('dynamic', 'd=new[1]; d[0]=source;', 'relay(d[0].nums);',
                     '', 'd[0]', 'd.size() != 1')]:
                body = f"""
guard.nums[{j}][3]=2;
{init}
fork
  {actual}
  begin #1; index={i}; {concurrent} end
join
if ({guard} || evals!=1 || {after}.id!=9 || {after}.nums[{i}][3] !== 11 ||
    {after}.nums[{j}][3] !== {width}'h{start+2:x} || {after}.nums[{j}][{right}] !== 8)
  $fatal(1,"alias across wait");
{after}.nums[index][col]++;
{after}.nums[{j}]='{{13,14,15}};
if ({after}.nums[{i}][3] !== 12 || {after}.nums[{j}][{left}] !== 13 ||
    {after}.nums[{j}][{right}] !== 15) $fatal(1,"update");
index = {j}; col = {right+1 if right>left else right-1};
{after}.nums[index][col]=0;
if ({after}.nums[{i}][{left}] !== 12 || {after}.nums[{j}][{right}] !== 15)
  $fatal(1,"outside inner bounds");
"""
                yield Case(f'matrix_{label}_{rev}_{width}', module(decl, body))
    yield Case('matrix_assoc_default_update', module("""
typedef struct {int tag=3; int a[2][2][2]='{'{'{1,2},'{3,4}},'{'{5,6},'{7,8}}};} block_t;
block_t map[string], snapshot, saved[string];
""", """
map["word"].a[1][0][1]++;
snapshot=map["word"];
saved=map;
map["word"].a[1][1][0] += 9;
if (snapshot.tag!=3 || snapshot.a[1][0][1]!=7 || map["word"].a[1][1][0]!=16 ||
    saved["word"].a[1][1][0]!=7 || map["word"].a[0][1][0]!=3) $fatal(1,"copy");
"""))


def cases():
    result = []
    for nested in (False, True):
        dtype = 'nested_t' if nested else 'record_t'
        field = 'value.inner' if nested else 'value'
        body = (f'automatic {dtype} value;\n'
                f'if ({field}.words[3]!=0 || {field}.text[1]!="" || {field}.fraction[0]!=0.0 ||\n'
                f'    {field}.preset[0]!=11 || {field}.preset[1]!=13) $fatal(1,"defaults");\n'
                f'for (int i=3;i>=1;i--) {field}.words[i]=i*7;\n'
                f'{field}.wide[-1][2]=\'1; {field}.wide[0][1]=129\'h123;\n'
                f'{field}.wide[0][1][8:4]=5\'h1f;\n'
                f'{field}.text[1]="kept"; {field}.fraction[0]=1.5;\n'
                f'if ({field}.words[1]!=7 || {field}.words[3]!=21 ||\n'
                f'    {field}.wide[-1][2]!=={{129{{1\'b1}}}} || {field}.wide[0][1][8:4]!=31 ||\n'
                f'    {field}.text[1]!="kept" || {field}.fraction[0]!=1.5) $fatal(1,"elements");\n'
                f'if ($size({field}.words)!=3 || $left({field}.words)!=3 ||\n'
                f'    $dimensions({field}.wide)!=3 || $size({field}.wide,2)!=2) $fatal(1,"shape");\n')
        if nested:
            body += 'if (value.prefix!=17) $fatal(1,"nested default");\n'
        for home in ('initial', 'task', 'function', 'interface', 'package', 'unit', 'generate', 'program'):
            printed = '$display("passed");\n'
            if home in ('initial', 'generate', 'interface', 'program'):
                scope = ('interface holder;\n' if home == 'interface' else
                         'program holder;\n' if home == 'program' else 'module top;\n')
                start = 'if (1) begin : generated\n' if home == 'generate' else ''
                end = 'end\n' if home == 'generate' else ''
                source = ('`timescale 1ns/1ns\n' + scope + TYPES + start
                          + 'initial begin\n' + body + printed + 'end\n' + end)
                source += ('endinterface\nmodule top; holder h(); endmodule\n' if home == 'interface'
                           else 'endprogram\nmodule top; holder h(); endmodule\n' if home == 'program'
                           else 'endmodule\n')
            else:
                keyword = 'function automatic void' if home == 'function' else 'task automatic'
                ending = 'endfunction' if home == 'function' else 'endtask'
                routine = keyword + ' check_value();\n' + body + ending + '\n'
                call = 'pool::check_value();' if home == 'package' else 'check_value();'
                if home == 'package':
                    source = ('`timescale 1ns/1ns\npackage pool;\n' + TYPES + routine
                              + 'endpackage\nmodule top; initial begin ' + call*3 + printed + 'end endmodule\n')
                elif home == 'unit':
                    source = ('`timescale 1ns/1ns\n' + TYPES + routine
                              + 'module top; initial begin ' + call*3 + printed + 'end endmodule\n')
                else:
                    source = module(TYPES + routine, call*3)
            result.append(Case(('nested_' if nested else 'flat_') + home, source))

    result.append(Case('copies_patterns_and_returns', module('''
typedef struct {int words[3:1]; string text[2];} T;
function automatic T make(input int n);
  T value='{words:'{n,n+1,n+2}, text:'{"left","right"}};
  return value;
endfunction
task automatic check_value();
  T a=make(7);
  T b=a;
  if (b.words[3]!=7 || b.words[1]!=9 || b.text[1]!="right") $fatal(1,"copy");
  b.words[3]=31; b.text[1]="changed";
  if (a.words[3]!=7 || a.text[1]!="right") $fatal(1,"independent copy");
  a=b;
  if (a.words[3]!=31 || a.text[1]!="changed") $fatal(1,"assignment");
endtask
''', 'check_value();')))
    result.append(Case('input_output_inout_and_defaults', module('''
typedef struct {int words[2]='{3,5}; int tag=7;} T;
T actual;
task automatic put(output T value);
  if (value.words[0]!=3 || value.words[1]!=5 || value.tag!=7) $fatal(1,"output default");
  value.words[0]=11;
endtask
task automatic change(inout T value); #1; value.words[1]+=2; endtask
task automatic take(input T value='{words:'{17,19},tag:23});
  if (value.words[0]!=17 || value.words[1]!=19 || value.tag!=23) $fatal(1,"input default");
  value.words[0]=99;
endtask
''', 'put(actual); change(actual); take(); if (actual.words[0]!=11 || actual.words[1]!=7) $fatal(1,"copyback");')))
    result.append(Case('array_arguments_and_refs', module('''
typedef struct {int words[3:1];} T;
task automatic change(ref int words[3:1]); words[2]=41; endtask
task automatic copy(output int words[3:1]); words='{5,7,11}; endtask
task automatic check_value();
  T value;
  copy(value.words); change(value.words);
  if (value.words[3]!=5 || value.words[2]!=41 || value.words[1]!=11) $fatal(1,"array formal");
endtask
''', 'check_value();')))
    result.append(Case('captured_reentry_waits_and_owner_return', module('''
typedef struct {int words[2]; logic [128:0] wide[2];} T;
int completed,total;
task automatic launch(input int n);
  T value;
  value.words[0]=n; value.wide[1]='1;
  fork
    begin #1; value.words[1]=value.words[0]+1; end
    begin
      wait(value.words[1]!=0);
      if (value.words[1]!=n+1 || value.wide[1]!=={129{1'b1}}) $fatal(1,"capture");
      total+=value.words[0]; completed++;
    end
  join_none
endtask
''', 'for (int n=0;n<12;n++) launch(n); #2; if (completed!=12 || total!=66) $fatal(1,"completion");')))
    result.append(Case('fixed_arrays_of_containers', module('''
typedef int queue_t[$];
typedef struct {queue_t queues[2]; int dynamic_words[2][];} T;
task automatic check_value();
  T value;
  T copied;
  if (value.queues[0].size()!=0 || value.dynamic_words[1].size()!=0) $fatal(1,"empty");
  value.queues[0].push_back(7); value.dynamic_words[1]=new[2]; value.dynamic_words[1][0]=13;
  copied=value;
  copied.queues[0].push_back(11); copied.dynamic_words[1][0]=17;
  if (value.queues[0].size()!=1 || value.dynamic_words[1][0]!=13 || copied.queues[0][1]!=11)
    $fatal(1,"container deep copy");
endtask
''', 'for (int n=0;n<100;n++) check_value();')))
    result.append(Case('invalid_indices', module('''
typedef struct {int words[2]; logic [128:0] wide[2]; string text[2];} T;
task automatic check_value();
  T value;
  logic [1:0] bad='x;
  int below=-1, above=3;
  value.words[0]=7; value.words[1]=11;
  value.words[bad]=99; value.words[below]=101;
  if (value.words[0]!=7 || value.words[1]!=11 || value.words[above]!=0 ||
      value.wide[bad]!=={129{1'bx}} || value.text[below]!="") $fatal(1,"invalid index");
endtask
''', 'check_value();')))
    result.append(Case('four_state_defaults', module('''
typedef struct {logic [128:0] wide[2]; logic [4:0] narrow[2]; bit [7:0] bits[2];
                logic [4:0] preset[2]='{5'd7,5'd11};} T;
task automatic inspect(input T value);
  if (value.bits[0]!=0 || value.bits[1]!=0 || value.preset[0]!=7 || value.preset[1]!=11)
    $fatal(1,"explicit and two-state defaults");
  if ($test$plusargs("one")) begin
    if (value.wide[0]!=={129{1'b1}} || value.wide[1]!=={129{1'b1}} ||
        value.narrow[0]!==5'b11111 || value.narrow[1]!==5'b11111) $fatal(1,"one defaults");
  end else if ($test$plusargs("zero")) begin
    if (value.wide[0]!==129'b0 || value.wide[1]!==129'b0 ||
        value.narrow[0]!==5'b0 || value.narrow[1]!==5'b0) $fatal(1,"zero defaults");
  end else if ($test$plusargs("random")) begin
    if ($isunknown(value.wide[0]) || $isunknown(value.wide[1]) ||
        value.wide[0]===value.wide[1]) $fatal(1,"independent random defaults");
  end else begin
    if (value.wide[0]!=={129{1'bx}} || value.wide[1]!=={129{1'bx}} ||
        value.narrow[0]!==5'bx || value.narrow[1]!==5'bx) $fatal(1,"four-state defaults");
  end
endtask
task automatic produce(output T value); endtask
task automatic check_value();
  T value;
  T output_value;
  inspect(value); produce(output_value); inspect(output_value);
endtask
''', 'check_value();')))
    result.append(Case('blocking_snapshot_across_wait', module('''
typedef int queue_t[$];
typedef struct {int words[2]; queue_t queues[2];} T;
task automatic check_value();
  T source, copied;
  source.words='{7,11}; source.queues[1].push_back(13);
  fork begin #1; source.words[0]=41; source.queues[1][0]=43; end join_none
  copied=#2 source;
  if (copied.words[0]!=7 || copied.words[1]!=11 || copied.queues[1][0]!=13 ||
      source.words[0]!=41 || source.queues[1][0]!=43) $fatal(1,"blocking snapshot");
endtask
''', 'check_value();')))
    result.append(Case('pattern_retains_earlier_container_arrays', module('''
typedef int queue_t[$];
typedef struct {queue_t queues[2]; int mark;} T;
T source;
function automatic int mutate(); source.queues[0].push_back(99); return 1; endfunction
task automatic check_value();
  T value='{queues:source.queues,mark:mutate()};
  if (value.queues[0].size()!=1 || value.queues[0][0]!=7 || value.queues[1][0]!=11 ||
      value.mark!=1 || source.queues[0].size()!=2) $fatal(1,"pattern snapshot");
endtask
''', 'source.queues[0].push_back(7); source.queues[1].push_back(11); check_value();')))
    result.extend(ordering_cases())
    result.extend(container_cases())
    result.extend(element_reference_cases())
    result.extend(whole_row_reference_cases())
    result.extend(associative_declaration_cases())
    result.extend(matrix_member_cases())
    result.extend(row_default_cases())
    result.extend(queue_index_cases())
    return result


def pattern_member_cases():
    """21.2.1.6. Each key and matrix appears once, in language key order."""
    for kind, keytype, low, high, first, last in [
            ('int', 'int', '-7', '21', '-7', '21'),
            ('string', 'string', '"alpha"', '"omega"', '"alpha"', '"omega"'),
            ('packed', 'packed_t', "8'h23", "8'h50", "'{hi:2,lo:3}", "'{hi:5,lo:0}"),
            ('unpacked', 'pair_t', 'a', 'b', """'{k:4,s:"a"}""", """'{k:4,s:"z"}""")]:
        for leading in (True, False):
            cells = 'logic [7:0] data[-1:0][1:0];'
            tag = 'int code;'
            fields = cells + tag if leading else tag + cells
            source = f"""module top;
typedef struct packed {{bit [3:0] hi, lo;}} packed_t;
typedef struct {{int k; string s;}} pair_t;
typedef struct {{{fields}}} rec_t;
pair_t a='{{4,"a"}}, b='{{4,"z"}};
rec_t r, table_by_id[{keytype}];
initial begin
  $display("%p", table_by_id);
  r.data='{{'{{5,6}},'{{7,8}}}}; r.code=23;
  table_by_id[{high}]=r;
  r.data='{{'{{1,2}},'{{3,4}}}}; r.code=17;
  table_by_id[{low}]=r;
  $display("%p", table_by_id);
  $display("%0p", table_by_id);
  if (table_by_id.num()!=2) $fatal(1,"format mutated the array");
end
endmodule
"""
            expected = ["'{}"]
            for named in (True, False):
                entries = []
                for key, code, data in [(first, '17', "'{'{1,2},'{3,4}}"),
                                        (last, '23', "'{'{5,6},'{7,8}}")]:
                    if named:
                        code, data = 'code:' + code, 'data:' + data
                    else:
                        key = re.sub(r'(hi|lo|k|s):', '', key)
                    values = [data, code] if leading else [code, data]
                    entries.append(key + ":'{" + ','.join(values) + "}")
                expected.append("'{" + ','.join(entries) + "}")
            yield f'{kind}_{leading}', source, '\n'.join(expected) + '\n'


def check_pattern_members(binary, root, failures):
    checks = 0
    for name, source, expected in pattern_member_cases():
        path = root / 'format.sv'
        path.write_text(source)
        for flags in (['--tier=vm', path.name], ['--tier=native', path.name],
                      ['--dump-sir=1', path.name], ['--load-sir=pattern.sir']):
            result = bounded_run.run([binary, *flags], cwd=root, timeout=40)
            dump = flags[0] == '--dump-sir=1'
            if result.returncode or re.search(r': (?:error|fatal|warning):', result.stderr):
                failures.append(f'{name} {flags}: exit={result.returncode}\n{result.stderr}')
                break
            if dump:
                (root / 'pattern.sir').write_text(result.stdout)
                path.unlink()
            else:
                if re.sub(r'[ \t]', '', result.stdout) != expected:
                    failures.append(f'{name} {flags}: {result.stdout!r} expected {expected!r}')
                checks += 1
    return checks


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True, type=Path)
    binary = str(parser.parse_args().kirimasim.resolve())
    failures = []
    checks = 0
    with tempfile.TemporaryDirectory(prefix='kirimasim-struct-arrays-') as directory:
        root = Path(directory)
        checks += check_pattern_members(binary, root, failures)
        checks += check_saved_defaults(binary, root, failures)
        for case in cases():
            path = root / (case.name + '.sv')
            path.write_text(case.source)
            for flags in (('parse',), ('--dump-sir',), (), ('--init-values=zero',),
                          ('--init-values=one',), ('--init-values=random', '--seed=43')):
                mode = next((flag.split('=', 1)[1] for flag in flags
                             if flag.startswith('--init-values=')), None)
                plusargs = ['+' + mode] if mode else []
                result = bounded_run.run([binary, *flags, '--max-steps=1000000', str(path), *plusargs],
                                         cwd=root, timeout=20)
                runs = flags[:1] not in (('parse',), ('--dump-sir',))
                warnings = tuple(re.findall(r': warning: (.*)', result.stderr))
                if (result.returncode or re.search(r': (?:fatal|error):', result.stderr) or
                        (runs and result.stdout != 'passed\n') or
                        warnings != (case.warnings if runs else ())):
                    failures.append(f'{case.name} {flags}: exit={result.returncode}\n'
                                    f'{result.stdout}\n{result.stderr}')
                checks += 1
        # A fixed row is one member column (SIR_SPEC 5.9). Check the
        # full pattern, ignoring only whitespace (21.2.1.6).
        for members, prefix, expected in (
                ('int a[2]; int tag;', '', "a:'{7,-3},tag:9"),
                ('int tag; int a[2];', '', "tag:9,a:'{7,-3}"),
                ('int tag; struct { int a[2]; } inner;', 'inner.', "tag:9,inner:'{a:'{7,-3}}")):
            path = root / 'format_row.sv'
            path.write_text(module(f'typedef struct {{ {members} }} rec; rec q[$]; rec r;',
                                   '$display("%p", q);\n'
                                   f'r.tag=9; r.{prefix}a[0]=7; r.{prefix}a[1]=-3;\n'
                                   'q.push_back(r); $display("%p", q);'))
            result = bounded_run.run([binary, path.name], cwd=root, timeout=20)
            want = "'{}\n'{'{" + expected + "}}\npassed\n"
            if (result.returncode or re.search(r': (?:error|fatal|warning):', result.stderr) or
                    re.sub(r'[ \t]', '', result.stdout) != want):
                failures.append(f'format {members}: exit={result.returncode}\n'
                                f'{result.stdout}\n{result.stderr}')
            checks += 1
    print(f'struct-array-members: {checks} checks; {len(failures)} failures')
    for failure in failures:
        print(failure)
    return bool(failures)


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (bounded_run.OutputLimit, subprocess.TimeoutExpired) as error:
        print(f'FAIL: {error}', file=sys.stderr)
        raise SystemExit(1)
