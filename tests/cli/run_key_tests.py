#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Keys of associative arrays of any type (IEEE 1800-2023 7.8.1 and 7.8.5;
SIR_SPEC.md 5.8).

A design has one associative array whose key is a queue, a dynamic or an
associative array, a fixed-size array, a structure of such members, an event,
a class or interface handle inside a structure, or a number under a wildcard,
in one place, with elements of one type. Statements made from a fixed seed
write, read, change, search and delete its entries, copy and compare it and
walk through it. The key is a variable, a value written out, the result of a
function or an element of a queue. What they print is worked out here from a
dictionary, in the order of UNSPECIFIED_BEHAVIOR J8 where that is one of values.
Designs of their own check the printed form of a key.

axes: place x kind of key x element x spelling of the key x statement"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import random
import subprocess
import sys
import tempfile
from pathlib import Path

PLACES = ('module', 'automatic', 'property', 'method', 'static', 'member', 'package', 'interface',
          'queue', 'ref')


class Kind:
    """A type of key: its declaration, a pool of values and how each is written."""
    typedef = ''
    ordered = True  # Whether the order of the keys is one of values.
    setup = ''      # Statements that make what the keys name.
    wildcard = False
    literal = True  # Whether a value can be written out as an index.

    def values(self, rng):
        raise NotImplementedError

    def text(self, value):
        raise NotImplementedError

    def order(self, value):
        return value

    def invalid(self, rng):
        """A value with X or Z bits as it is written, or None."""
        return None


class Queue(Kind):
    typedef = 'typedef int key_t[$];'

    def values(self, rng):
        return [(), (3,), (3, 8), (3, 8, 0), (-2,), (3, -8), (rng.randrange(-9, 9), 1)]

    def text(self, value):
        return "'{" + ', '.join(map(str, value)) + '}' if value else '{}'


class Dynamic(Queue):
    typedef = 'typedef logic [3:0] key_t[];'

    def values(self, rng):
        return [(), (3,), (3, 8), (3, 8, 0), (15,), (0,), (rng.randrange(16), rng.randrange(16))]

    def invalid(self, rng):
        return rng.choice(["'{4'b1x01}", "'{4'd3, 4'bz000}", "'{4'd3, 4'd8, 4'bx}"])


class Strings(Kind):
    typedef = 'typedef string key_t[$];'

    def values(self, rng):
        return [(), ('',), ('a',), ('a', ''), ('ab',), ('a', 'b'), ('b',)]

    def text(self, value):
        return "'{" + ', '.join(f'"{v}"' for v in value) + '}' if value else '{}'


class Nested(Kind):
    typedef = 'typedef byte row_t[$];\n  typedef row_t key_t[$];'

    def values(self, rng):
        return [(), ((1,),), ((1,), (2,)), ((1, 2),), ((), (1,)), ((-1,),), ((1, 2), (3,))]

    def text(self, value):
        rows = ["'{" + ', '.join(map(str, row)) + '}' if row else 'none' for row in value]
        return "'{" + ', '.join(rows) + '}' if value else '{}'


class Table(Kind):
    typedef = 'typedef int key_t[string];'

    def values(self, rng):
        return [(), (('a', 1),), (('a', 2),), (('a', 1), ('b', 0)), (('b', 0),),
                (('', 5), ('a', 1))]

    def text(self, value):
        return "'{" + ', '.join(f'"{k}":{v}' for k, v in value) + '}' if value else "'{default:0}"


class Fixed(Kind):
    typedef = 'typedef shortint key_t[2:0];'

    def values(self, rng):
        return [(0, 0, 0), (1, 0, 0), (0, 0, 1), (-1, 5, 5), (-1, 5, 6), (300, -300, 0)]

    def text(self, value):
        return "'{" + ', '.join(map(str, value)) + '}'


class Record(Kind):
    typedef = ('typedef struct { string name; logic [3:0] samples[]; } key_t;')

    def values(self, rng):
        return [('', ()), ('bank', (11, 2)), ('bank', (11,)), ('bank', (11, 2, 4)), ('back', (15,)),
                ('b', (rng.randrange(16),))]

    def text(self, value):
        samples = "'{" + ', '.join(map(str, value[1])) + '}' if value[1] else '{}'
        return f"'{{\"{value[0]}\", {samples}}}"

    def invalid(self, rng):
        return rng.choice(["'{\"bank\", '{4'd11, 4'b001x}}", "'{\"\", '{4'bz}}"])


class Inner(Kind):
    typedef = ('typedef struct { struct { byte a; int b[$]; } head; bit [6:0] c[1:2]; } key_t;')

    def values(self, rng):
        return [((0, ()), (0, 0)), ((1, (7,)), (0, 0)), ((1, (7,)), (0, 1)), ((1, (7, 7)), (0, 0)),
                ((-1, (7,)), (99, 0)), ((-1, (7,)), (98, 1))]

    def text(self, value):
        (a, b), c = value
        queue = "'{" + ', '.join(map(str, b)) + '}' if b else '{}'
        return f"'{{'{{{a}, {queue}}}, '{{{c[0]}, {c[1]}}}}}"


class Event(Kind):
    typedef = 'typedef event key_t;'
    ordered = False
    names = ('e0', 'e1', 'e2', 'null')

    def values(self, rng):
        return list(self.names)

    def text(self, value):
        return value


class Handle(Event):
    typedef = ('class item_t; int n; function new(int n); this.n = n; endfunction endclass\n'
               '  typedef struct { int tag; item_t item; } key_t;')
    setup = 'o0 = new(5); o1 = new(5);'
    names = ((0, 'null'), (0, 'o0'), (0, 'o1'), (1, 'o0'), (1, 'null'))

    def text(self, value):
        return f"'{{{value[0]}, {value[1]}}}"


class Occasion(Event):
    typedef = 'typedef struct { event when; int n[$]; } key_t;'
    names = (('null', ()), ('e0', (1,)), ('e0', (2,)), ('e1', (1,)), ('e2', ()))

    def text(self, value):
        queue = "'{" + ', '.join(map(str, value[1])) + '}' if value[1] else '{}'
        return f"'{{{value[0]}, {queue}}}"


class Bus(Event):
    typedef = 'typedef virtual key_bus key_t;'
    names = ('b0', 'b1', 'null')
    literal = True

    def text(self, value):
        return {'b0': 'key_test.b0', 'b1': 'key_test.b1'}.get(value, value)


class Wildcard(Kind):
    wildcard = True

    def values(self, rng):
        return [0, 1, 255, 2**32 - 1, 2**64, 2**127 + 1, 0x4142, rng.randrange(2**20)]

    def text(self, value, rng=random):
        forms = [f"{width}'h{value:x}" for width in (1, 8, 16, 32, 64, 65, 128, 200)
                 if value < 2**width]
        forms += [f"{width}'sh{value:x}" for width in (8, 32, 128) if value < 2**width]
        if value == 0x4142:
            forms.append('"AB"')
        return rng.choice(forms)

    def invalid(self, rng):
        return rng.choice(["8'b1x", "65'bz", "200'hx1"])


KINDS = {
    'queue': Queue(), 'dynamic': Dynamic(), 'strings': Strings(), 'nested': Nested(),
    'table': Table(), 'fixed': Fixed(), 'record': Record(), 'inner': Inner(), 'event': Event(),
    'handle': Handle(), 'occasion': Occasion(), 'bus': Bus(), 'wildcard': Wildcard(),
}
ELEMENTS = {'int': 'int', 'string': 'string', 'record': 'rec_t', 'list': 'list_t'}
DEFAULT = {'int': 0, 'string': '', 'record': (0, ''), 'list': ()}


class Design:
    def __init__(self, place, kind, seed):
        self.place, self.kind, self.name = place, KINDS[kind], kind
        self.rng = random.Random(f'key {place} {kind} {seed}')
        self.element = self.rng.choice([name for name in ELEMENTS
                                        if self.allowed(name)])
        self.keys = self.kind.values(self.rng)
        self.held = {}
        self.lines, self.expected = [], []

    def allowed(self, element):
        # Containers of structures inside a structure, a queue or an interface
        # variable have member containers of their own, which other tests check.
        return element != 'record' or self.place in ('module', 'automatic', 'package', 'static',
                                                     'property', 'method')

    # --- The model ---------------------------------------------------------

    def order(self):
        return sorted(self.held, key=self.kind.order)

    def shown(self, value):
        if self.element == 'record':
            return f'{value[0]}/{value[1]}'
        if self.element == 'list':
            return f'{len(value)}:{sum(value)}'
        return str(value)

    def value(self):
        n = self.rng.randrange(-50, 50)
        return {'int': n, 'string': f's{n}', 'record': (n, f'r{n}'),
                'list': tuple(range(n % 4))}[self.element]

    # --- The spelling ------------------------------------------------------

    def literal(self, value):
        if self.element == 'string':
            return f'"{value}"'
        if self.element == 'record':
            return f"'{{{value[0]}, \"{value[1]}\"}}"
        if self.element == 'list':
            return "'{" + ', '.join(map(str, value)) + '}' if value else '{}'
        return str(value)

    def read(self, entry):
        return {'record': f'{entry}.x, {entry}.s', 'list': f'{entry}.size(), {entry}.sum()'
                }.get(self.element, entry)

    @property
    def format(self):
        return {'int': '%0d', 'string': '%s', 'record': '%0d/%s', 'list': '%0d:%0d'}[self.element]

    def spell(self, key):
        """An index expression for the key; statements that it needs go first."""
        text = self.kind.text(key) if not self.kind.wildcard else self.kind.text(key, self.rng)
        if self.kind.wildcard:
            if text.startswith('"') or self.rng.random() < 0.5:
                return text
            width = self.rng.choice([w for w in (128, 200) if key < 2**w])
            self.lines.append(f'wide{width} = {text if "s" not in text else hex_of(key)};')
            return f'wide{width}'
        way = self.rng.choice(('variable', 'variable', 'written', 'function', 'queue'))
        if way == 'written':
            return f"key_t'({text})" if text.startswith("'") else text if text != '{}' else 'none_key'
        self.lines.append(f'k = {text};')
        if way == 'function':
            return 'same(k)'
        if way == 'queue':
            if self.name in ('event', 'occasion', 'inner', 'record', 'handle', 'table', 'fixed'):
                return 'k'  # Queues of these are not what this test is about.
            self.lines.append('pool = {k};')
            return 'pool[0]'
        return 'k'

    # --- The statements ----------------------------------------------------

    def step(self):
        op = self.rng.choice(('write', 'write', 'write', 'change', 'change', 'read', 'exists',
                              'delete', 'num', 'moved', 'copy', 'walk', 'invalid', 'traverse',
                              'search', 'remove'))
        key = self.rng.choice(self.keys)
        a = self.array
        if op == 'write':
            value = self.value()
            entry = self.spell(key)
            self.lines.append(f'{a}[{entry}] = {self.literal(value)};')
            self.held[key] = value
        elif op == 'change':
            old = self.held.get(key, DEFAULT[self.element])
            n = self.rng.randrange(1, 9)
            entry = f'{a}[{self.spell(key)}]'
            if self.element == 'int':
                form, new = self.rng.choice([(f'{entry} += {n};', old + n), (f'{entry}++;', old + 1),
                                             (f'bump({entry}, {n});', old + n)])
            elif self.element == 'string':
                form, new = f'{entry} = {{"<", {entry}, ">"}};', f'<{old}>'
            elif self.element == 'record':
                form, new = f'{entry}.x = {n};', (n, old[1])
            else:
                form, new = f'{entry}.push_back({n});', old + (n,)
            self.lines.append(form)
            self.held[key] = new
        elif op == 'read':
            entry = f'{a}[{self.spell(key)}]'
            self.show(self.format, self.read(entry),
                      self.shown(self.held.get(key, DEFAULT[self.element])))
        elif op == 'exists':
            self.show('%0d', f'{a}.exists({self.spell(key)})', int(key in self.held))
        elif op == 'delete':
            self.lines.append(f'{a}.delete({self.spell(key)});')
            self.held.pop(key, None)
        elif op == 'num':
            self.show('%0d', f'{a}.num()', len(self.held))
        elif op == 'moved':
            # The entry keeps the key that it was written with.
            if self.kind.wildcard:
                return
            other = self.rng.choice(self.keys)
            value = self.value()
            self.lines += [f'k = {self.kind.text(key)};', f'{a}[k] = {self.literal(value)};',
                           f'k = {self.kind.text(other)};']
            self.held[key] = value
            self.show('%0d', f'{a}.exists(k)', int(other in self.held))
        elif op == 'copy':
            if self.element in ('record', 'list'):
                return
            self.lines += [f'copied = {a};']
            self.show('%0d', f'copied == {a}', 1)
            entry = self.spell(key)
            value = self.value()
            self.lines.append(f'copied[{entry}] = {self.literal(value)};')
            self.show('%0d', f'copied == {a}', int(self.held.get(key) == value))
        elif op == 'invalid':
            bad = self.kind.invalid(self.rng)
            if bad is None:
                return
            if not self.kind.wildcard:
                self.lines.append(f'k = {bad};')
                bad = 'k'
            self.lines.append(f'{a}[{bad}] = {self.literal(self.value())};')
            self.lines.append(f'{a}.delete({bad});')
            self.show('%0d %0d', f'{a}.num(), {a}.exists({bad})', f'{len(self.held)} 0')
        elif self.kind.wildcard:
            return  # No statement walks through a wildcard array (7.8.1).
        elif op == 'walk':
            entry = f'{a}[each]'
            self.lines += ['seen = 0; text = "";',
                           f'foreach ({a}[each]) begin seen++; text = {{text, $sformatf('
                           f'"{self.format},", {self.read(entry)})}}; end']
            self.walked([self.shown(self.held[k]) for k in self.order_or_any()])
        elif op == 'traverse':
            first, following = self.rng.choice((('first', 'next'), ('last', 'prev')))
            entry = f'{a}[k]'
            self.lines += ['seen = 0; text = "";',
                           f'if ({a}.{first}(k) == 1) do begin seen++; text = {{text, $sformatf('
                           f'"{self.format},", {self.read(entry)})}}; end '
                           f'while ({a}.{following}(k) == 1);']
            values = [self.shown(self.held[k]) for k in self.order_or_any()]
            self.walked(values if first == 'first' else values[::-1])
        elif op == 'search' and self.kind.ordered:
            # The neighbours of a key that need not be there.
            following, step = self.rng.choice((('next', 1), ('prev', -1)))
            self.lines.append(f'k = {self.kind.text(key)};')
            near = [k for k in self.order() if (self.kind.order(k) > self.kind.order(key)
                                                if step == 1 else
                                                self.kind.order(k) < self.kind.order(key))]
            found = near[0 if step == 1 else -1] if near else None
            self.show('%0d', f'{a}.{following}(k)', int(found is not None))
            held = found if found is not None else key
            self.show('%0d', f'{a}.exists(k)', int(held in self.held))
            if held in self.held:
                self.show(self.format, self.read(f'{a}[k]'), self.shown(self.held[held]))
        elif op == 'remove':
            # Each key is visited although its entry goes away (J9).
            self.lines += ['seen = 0;', f'foreach ({a}[each]) begin seen++; {a}.delete(each); end']
            self.show('%0d %0d', f'seen, {a}.num()', f'{len(self.held)} 0')
            self.held.clear()

    def order_or_any(self):
        return self.order() if self.kind.ordered else list(self.held)

    def walked(self, values):
        if self.kind.ordered:
            self.show('%0d %s', 'seen, text', f'{len(values)} ' + ''.join(v + ',' for v in values))
        else:
            self.show('%0d %0d', 'seen, text.len()',
                      f'{len(values)} {sum(len(v) + 1 for v in values)}')

    def show(self, form, args, expected):
        self.lines.append(f'$display("{len(self.expected)}: {form}", {args});')
        self.expected.append(f'{len(self.expected)}: {expected}')

    # --- The design --------------------------------------------------------

    @property
    def array(self):
        return {'property': 'holder.a', 'static': 'home_t::sa', 'member': 'whole.a',
                'package': 'keys_pkg::pa', 'interface': 'there.a', 'queue': 'rows[1]'
                }.get(self.place, 'a')

    def source(self, steps):
        while len(self.expected) < steps:
            self.step()
        wild = self.kind.wildcard
        index = '*' if wild else 'key_t'
        element = ELEMENTS[self.element]
        types = f'''  {self.kind.typedef}
  typedef struct {{ int x; string s; }} rec_t;
  typedef int list_t[$];
  typedef {element} element_t;
  typedef element_t array_t[{index}];'''
        body = '\n      '.join(self.lines)
        helpers = '' if wild else '''
  function automatic key_t same(key_t from); return from; endfunction'''
        helpers += '''
  function automatic void bump(ref int value, input int n); value += n; endfunction'''
        # Variables of static lifetime, whose keys are read again after a wait.
        variables = '''array_t copied;
    int seen;
    string text;
    bit [127:0] wide128;
    bit [199:0] wide200;''' + ('' if wild else '''
    key_t k;''' + ('' if self.name in ('event', 'occasion', 'inner', 'record', 'handle', 'table',
                                       'fixed') else '''
    key_t pool[$];'''))
        none = {'queue': 'key_t none_key;', 'dynamic': 'key_t none_key;', 'strings':
                'key_t none_key;', 'nested': 'key_t none_key; row_t none;'}.get(self.name, '')
        objects = {'handle': 'item_t o0, o1;'}.get(self.name, '')
        events = 'event e0, e1, e2;'
        home = f'''
  class home_t;
    array_t a;
    static array_t sa;
    function automatic void run();
{indent('int seen; string text; array_t copied; bit [127:0] wide128; bit [199:0] wide200;' + ('' if wild else ' key_t k;') + ('' if 'pool' not in variables else ' key_t pool[$];'))}
      {body if self.place == 'method' else ''}
    endfunction
  endclass''' if self.place in ('property', 'static', 'method') else ''
        declared = {'module': 'array_t a;', 'automatic': 'automatic array_t a;',
                    'property': 'automatic home_t holder = new;', 'static': '',
                    'member': 'struct { int first; array_t a; } whole;', 'package': '',
                    'interface': '', 'queue': 'array_t rows[$];', 'ref': 'array_t held;',
                    'method': 'automatic home_t holder = new;'}[self.place]
        start = {'queue': 'rows = new_rows();', 'method': 'holder.run();',
                 'ref': 'work(held);'}.get(self.place, '')
        extra = {'queue': '''
  function automatic list_of_arrays new_rows();
    array_t empty;
    return '{empty, empty, empty};
  endfunction''', 'ref': f'''
  task automatic work(ref array_t a);
    {variables.replace(chr(10) + '    ', chr(10) + '    ')}
      {body}
  endtask'''}.get(self.place, '')
        if self.place == 'queue':
            types += '\n  typedef array_t list_of_arrays[$];'
        if self.place == 'method':
            body = ''
        if self.place == 'ref':
            body = ''
        package = f'''
package keys_pkg;
{types}
  array_t pa;
endpackage''' if self.place in ('package', 'interface') else ''
        inside = '  import keys_pkg::*;' if package else types
        return f'''interface key_bus; int n; endinterface{package}
{"interface holder_if; import keys_pkg::*; array_t a; endinterface" if self.place == 'interface' else ''}
module key_test;
  key_bus b0(), b1();
  {events}
{inside}
  {objects}
  {none}
  {"holder_if there();" if self.place == 'interface' else ''}{helpers}{home}{extra}
  initial begin
    {variables}
    {declared}
      {self.kind.setup}
      {start}
      {body}
  end
endmodule
'''


def hex_of(value):
    return f"200'h{value:x}"


def indent(text):
    return '      ' + text


def run(args, path, extra):
    done = subprocess.run([str(args.kirimasim), *extra, str(path)], capture_output=True, text=True,
                          timeout=120)
    return done


def check(args, place, kind, seed):
    design = Design(place, kind, seed)
    source = design.source(args.steps)
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / f'{place}_{kind}_{seed}.sv'
        path.write_text(source)
        for way in ('--tier=vm', '--tier=auto', 'saved'):
            if way == 'saved':
                saved = run(args, path, ['--dump-sir=1'])
                image = Path(folder) / 'saved.sir'
                image.write_text(saved.stdout)
                done = subprocess.run([str(args.kirimasim), f'--load-sir={image}'],
                                      capture_output=True, text=True, timeout=120)
            else:
                done = run(args, path, [way])
            lines = done.stdout.splitlines()
            errors = [line for line in done.stderr.splitlines() if 'error' in line]
            if done.returncode or errors or lines != design.expected:
                if args.keep:
                    Path(args.keep).mkdir(parents=True, exist_ok=True)
                    (Path(args.keep) / path.name).write_text(source)
                wrong = [f'{want!r} but {got!r}' for want, got in zip(design.expected, lines)
                         if want != got][:3]
                return (f'{place} {kind} {seed} {design.element} {way}: exit {done.returncode}, '
                        f'{len(errors)} errors {errors[:1]}, {wrong}')
    return None


# name: (source, what it prints)
PRINTED = {
    'patterns': ('''module t;
  typedef struct { string name; int n[$]; } key_t;
  typedef byte fixed_t[1:0];
  typedef struct { fixed_t f; struct { bit [2:0] a; string s; } in[2]; } deep_t;
  typedef int int_q[$];
  int a[key_t], b[fixed_t], c[deep_t], d[*], e[int_q];
  initial begin
    a['{"x", '{1, 2}}] = 5; a['{"", '{}}] = 6;
    b['{1, -2}] = 7;
    c['{'{3, 4}, '{'{5, "p"}, '{6, "q"}}}] = 8;
    d[8'hff] = 9; d[100'h1] = 10;
    e['{-1, 2}] = 11;
    $display("%p", a);
    $display("%p", b);
    $display("%p", c);
    $display("%p", d);
    $display("%p", e);
  end
endmodule
''', ["'{'{name:\"\", n:'{}}:6, '{name:\"x\", n:'{1, 2}}:5}", "'{'{1, -2}:7}",
      "'{'{f:'{3, 4}, in:'{'{a:5, s:\"p\"}, '{a:6, s:\"q\"}}}:8}", "'{1:10, 255:9}",
      "'{'{-1, 2}:11}"]),
    'the key of the statement': ('''module t;
  typedef int key_t[$];
  int a[key_t];
  key_t q;
  function automatic int cut(); return q.pop_front(); endfunction
  initial begin
    q = '{1, 2, 3};
    a[q] = cut();
    $display("%p", a);
    a[q] += cut();
    $display("%p %p", a, q);
  end
endmodule
''', ["'{'{2, 3}:1}", "'{'{2, 3}:3} '{3}"]),
    'constants': ('''module t;
  typedef int key_t[$];
  typedef struct { shortint f[2]; string s; } deep_t;
  parameter int A[key_t] = '{'{1, 2}:3, '{4}:5, default:9};
  parameter int B[*] = '{8'shff:3, 200'h1_00000000_00000000:5};
  parameter int C[deep_t] = '{'{'{-1, 2}, "x"}:7};
  key_t k;
  deep_t d;
  initial begin
    k = '{1, 2};
    d = '{'{-1, 2}, "x"};
    $display("%0d %0d %0d %0d", A[k], A['{4}], A['{0}], A.num());
    $display("%0d %0d %0d", B[255], B[65'h1_00000000_00000000], B.num());
    $display("%0d %0d", C[d], C.num());
  end
endmodule
''', ['3 5 9 2', '3 5 2', '7 1']),
    'an event as it was': ('''module t;
  int a[event];
  event first, second;
  initial begin
    a[first] = 1; a[second] = 2;
    #1 foreach (a[e]) if (a[e] == 2) begin
      automatic event same = e;
      -> same;
    end
    #1 $display("%0d %0d", a[first], a[second]);
  end
  initial @second $display("second at %0t", $time);
  initial @first $display("first");
endmodule
''', ['second at 1', '1 2']),
    'unknown bits': ('''module t;
  typedef struct { logic [3:0] q[$]; string s; } key_t;
  int a[key_t], w[*], m[logic signed [70:0]];
  key_t k;
  initial begin
    k = '{'{1, 2}, "x"};
    a[k] = 1;
    k.q[1] = 4'b1x00;
    a[k] = 2;
    $display("%0d %0d %0d", a.num(), a.exists(k), a[k]);
    w[4'b1x00] = 3; w['z] = 4; w[8] = 5; m['x] = 6;
    $display("%0d %0d %0d", w.num(), w.exists(4'b1x00), m.num());
  end
endmodule
''', ['1 0 0', '1 0 0']),
    'a wildcard index in a package': ('''package p;
  int seen[*];
  function automatic void note(bit [99:0] at); seen[at]++; endfunction
endpackage
module t;
  initial begin
    p::note(1); p::note(100'h1_00000000_00000000_00000001); p::note(1);
    // No index is this wide outside the package.
    $display("%0d %0d", p::seen.num(), p::seen[1]);
  end
endmodule
''', ['2 2']),
    'queues with a bound': ('''module t;
  typedef int short_t[$:2];
  typedef int long_t[$];
  int a[short_t], b[long_t], c[short_t];
  long_t q;
  short_t s;
  initial begin
    q = '{1, 2, 3, 4};
    b[q] = 1;
    b['{1, 2, 3}] = 2;
    a['{1, 2}] = 3;
    c = a;
    q = '{1, 2};
    c[q]++;
    s = q;
    $display("%p %p %p %0d", a, b, c, b.exists(s));
    if (a.first(q)) $display("%p", q);
  end
endmodule
''', ["'{'{1, 2}:3} '{'{1, 2, 3}:2, '{1, 2, 3, 4}:1} '{'{1, 2}:4} 0", "'{1, 2}"]),
}


# What stays unsupported is reported before the run.
UNSUPPORTED = {
    'keys of another bound': ('''module t;
  typedef int short_t[$:2];
  typedef int long_t[$];
  int a[short_t], b[long_t];
  initial begin b['{1}] = 1; a = b; end
endmodule
''', 'associative arrays whose keys have different bounds'),
    'a tagged union': ('''module t;
  typedef union tagged { int a; void v; } key_t;
  int a[key_t];
endmodule
''', 'a tagged union as an associative key'),
}


def reported(args, name):
    source, message = UNSUPPORTED[name]
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / 't.sv'
        path.write_text(source)
        done = run(args, path, [])
        if done.returncode != 2 or message not in done.stderr or 'internal' in done.stderr:
            return f'{name}: exit {done.returncode}, {done.stderr[:300]!r}'
    return None


def printed(args, name):
    source, expected = PRINTED[name]
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / 't.sv'
        path.write_text(source)
        for way in ('--tier=vm', '--tier=auto'):
            done = run(args, path, [way])
            if done.returncode or done.stdout.splitlines() != expected:
                return f'{name} {way}: exit {done.returncode}, {done.stdout!r} {done.stderr[:300]!r}'
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--seeds', type=int, default=1)
    parser.add_argument('--steps', type=int, default=16)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', metavar='FOLDER', help='where to write the designs that fail')
    parser.add_argument('--print', metavar=('PLACE', 'KIND', 'SEED'), nargs=3)
    args = parser.parse_args()
    if args.print:
        print(Design(args.print[0], args.print[1], int(args.print[2])).source(args.steps))
        return 0
    cases = [(place, kind, seed) for place in PLACES for kind in KINDS
             for seed in range(args.seeds)]
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda case: check(args, *case), cases) if f]
        failures += [f for f in pool.map(lambda name: printed(args, name), PRINTED) if f]
        failures += [f for f in pool.map(lambda name: reported(args, name), UNSUPPORTED) if f]
    for failure in failures:
        print(failure, file=sys.stderr)
    total = len(cases) + len(PRINTED) + len(UNSUPPORTED)
    print(f'associative keys: {total - len(failures)}/{total} designs')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
