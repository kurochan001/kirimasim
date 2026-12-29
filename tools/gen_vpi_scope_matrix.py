#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of scopes of VPI (VPI_SPEC.md, "Scopes"): what a scope holds x
the scope that holds it.

A design is a tree of scopes. Its source and what an application must find
come from the same tree (IEEE 1800-2023 37.5 to 37.10, 37.12, 37.13, 37.27, 37.29,
37.48, 37.76, 37.85). tests/probes/vpi/scopes.c walks a design."""

# The relations in the order in which the application asks them.
ORDER = ['parameter', 'specparam', 'typedef', 'let', 'sequence', 'property', 'class', 'variable',
         'assign', 'event',
         'event array', 'virtual interface', 'alias', 'import', 'clocking', 'modport', 'signal', 'io',
         'instance array', 'gates', 'module', 'interface', 'program', 'loop', 'block', 'begin', 'routine']


class Scope:
    """One scope: its source, and what each relation finds in it."""

    def __init__(self, kind, path, head='', tail=''):
        self.kind, self.path, self.head, self.tail = kind, path, head, tail
        self.source, self.items, self.defaults = [], [], None

    def local(self, name):
        """The full name without the first component `top.`."""
        if self.kind in ('package', 'unit'):
            return f'{self.path}::{name}'
        return f'{self.path}.{name}' if self.path else name

    def add(self, relation, line, source='', inner=None):
        self.items.append((relation, line, inner))
        if source:
            self.source.append(source)

    def text(self):
        return '\n'.join(x for x in (self.head, *self.source, self.tail) if x)

    def lines(self, depth):
        out = []
        for relation in ORDER:
            label = 'instance' if relation in ('module', 'interface', 'program') else relation
            for found, line, inner in self.items:
                if found != relation:
                    continue
                out.append(f'{" " * depth}{label} {line}')
                if inner:
                    out += inner.lines(depth + 1)
        if self.defaults and self.kind in ('module', 'interface', 'program'):
            out.append(f'{" " * depth}defaults {", ".join(self.defaults)}')
        return out


class Design:
    def __init__(self):
        self.top = Scope('module', '', 'module top;', 'endmodule')
        self.definitions, self.tail, self.asked = [], [], [('top', self.top)]

    def result(self):
        names = ', '.join(f'"{name}"' for name, _ in self.asked)
        self.top.source.append(f'initial #1 $scopes({names});')
        lines = []
        for name, scope in self.asked:
            kind = 'vpiPackage' if scope.kind in ('package', 'unit') else 'vpiModule'
            lines += [f'{name} {kind}', *scope.lines(1)]
        # A loop without a name is what one of the cases is about.
        return ('`pragma diagnostic ignore="-Wunnamed-generate"\n' +
                '\n'.join([*self.definitions, self.top.text()]) + '\n', lines)


# The scopes that hold something, each made in the design and given back.
def in_top(design):
    return design.top


def definition(design, word, kind):
    """An instance `u` of a definition of its own."""
    scope = Scope(word, 'u', f'{word} held;', f'end{word}')
    design.top.add(word, f'u vpi{kind} of held index none', 'held u();', scope)
    design.definitions.append(scope)
    return scope


def in_module(design):
    return definition(design, 'module', 'Module')


def in_interface(design):
    return definition(design, 'interface', 'Interface')


def in_program(design):
    return definition(design, 'program', 'Program')


def in_package(design):
    scope = Scope('package', 'pack', 'package pack;', 'endpackage')
    design.definitions.append(scope)
    design.asked.append(('pack', scope))
    return scope


def in_unit(design):
    scope = Scope('unit', '$unit')
    design.definitions.append(scope)
    design.asked.append(('$unit', scope))
    return scope


def in_block(design):
    """A generate block, whose source is written once it is full."""
    scope = Scope('generate', 'g', 'if (1) begin : g', 'end')
    design.top.add('block', 'g implicit 0 member 0 index none', scope, scope)
    return scope


def in_loop(design):
    """The second element of a loop; the first is the same, so the loop gives
    the declarations of only one by a condition."""
    first = Scope('generate', 'l[0]')
    first.add('parameter', 'i = 0')
    scope = Scope('generate', 'l[1]', 'for (genvar i = 0; i < 2; i++) begin : l\nif (i) begin : in',
                  'end end')
    held = Scope('generate', 'l[1].in')
    scope.add('parameter', 'i = 1')
    scope.items.append(('block', 'in implicit 0 member 0 index none', held))
    held.source = scope.source
    design.top.add('loop', 'l size 2 over i, which has l')
    for index, element in enumerate((first, scope)):
        design.top.add('block', f'l[{index}] implicit 0 member 1 index {index}',
                       scope if index else '', element)
    return held


def in_begin(design):
    scope = Scope('begin', 'nb', 'initial begin : nb', 'end')
    design.top.add('begin', 'nb', scope, scope)
    return scope


def in_task(design):
    scope = Scope('task', 't', 'task t;', 'endtask')
    # Nothing is known of what a task holds that no statement calls.
    design.top.source.append('initial t();')
    design.top.add('routine', 't', scope, scope)
    return scope


CONTAINERS = [in_top, in_module, in_interface, in_program, in_package, in_unit, in_block, in_loop,
              in_begin, in_task]


# What a scope holds. Each says which kinds of scope can have it.
def declarations(design, scope):
    scope.add('parameter', 'P = 5', 'localparam int P = 5;')
    scope.add('parameter', 'Q = -3', 'localparam signed [3:0] Q = -3;')
    scope.add('typedef', 'pair of p1 of p2',
              'typedef struct packed {logic [3:0] a, b;} pair; pair p1, p2;')
    scope.add('typedef', 'state', 'typedef enum {IDLE, BUSY} state;')
    scope.add('let', 'more', 'let more(x) = x + P;')
    scope.add('event', 'e', 'event e;')
    scope.add('event array', 'one size 3: one[2] one[3] one[4]', 'event one [2:4];')
    scope.add('event array', 'two size 4: two[1][0] two[1][1] two[0][0] two[0][1]',
              'event two [1:0][0:1];')


def sequences(design, scope):
    shared = scope.kind in ('package', 'unit')
    where, formal = ('', '(a, b)') if shared else ('logic a, b;', '')
    scope.add('sequence', 'after', f'{where} sequence after{formal}; a ##1 b; endsequence')
    scope.add('sequence', 'other', f'sequence other{formal}; a and b; endsequence')


def specparams(design, scope):
    scope.add('specparam', 'rise = 7', 'specify specparam rise = 7, fall = 2; endspecify')
    scope.add('specparam', 'fall = 2')
    scope.add('specparam', 'width = 9', 'specparam width = 9;')


def aliases(design, scope):
    scope.source.append('wire [3:0] n1, n2, n3; wire [1:0] h, l;')
    scope.add('alias', 'n1 = n3', 'alias n1 = n2 = n3;')
    scope.add('alias', 'n2 = n3')
    scope.add('alias', '{h, l} = n1', 'alias {h, l} = n1;')


def clocking(design, scope):
    scope.source.append('logic clk, rst, a, b, c; logic [3:0] w;')
    block = Scope('clocking', scope.local('cb'))
    block.add('sequence', 'sq')
    block.add('property', 'pr')
    none = 'edges 0 0'
    block.add('signal', f'a vpiInput of a skews -1 -1 {none}')
    block.add('signal', f'b vpiOutput of b skews -1 3 {none}')
    block.add('signal', f'low vpiInput of w[1:0] skews 1000 -1 {none}')
    block.add('signal', f'c vpiInout of c skews 4 5 {none}')
    scope.add('clocking', f'cb at posedge clk skews 2 1 {none}',
              'default clocking cb @(posedge clk); default input #2 output #1; input a; '
              'output #3 b; input #1step low = w[1:0]; input #4 output #5 c; '
              'property pr; low[0]; endproperty '
              'sequence sq; low[0] ##1 low[1]; endsequence endclocking', block)
    scope.add('clocking', f'plain at a or negedge b skews -1 -1 {none}',
              'clocking plain @(a or negedge b); endclocking', Scope('clocking', ''))
    wide = 'NULL'
    if scope.kind in ('module', 'interface'):
        scope.add('clocking', f'gc at negedge clk skews -1 -1 {none}',
                  'global clocking gc @(negedge clk); endclocking', Scope('clocking', ''))
        wide = scope.local('gc')
    scope.source.append('default disable iff (rst);')
    # A default is that of the instance (14.12, 16.15), not of the block.
    scope.defaults = (scope.local('cb'), wide, 'rst')
    if scope.kind in ('generate',):
        design.top.defaults = (scope.local('cb'), 'NULL', 'NULL')


def inherited(design, scope):
    """The global clocking is the nearest one above (14.14); the others are
    those of the instance itself."""
    design.definitions.insert(0, 'module below; endmodule')
    lower = Scope('module', '')
    scope.add('module', 'd vpiModule of below index none', 'below d();', lower)
    scope.source.append('logic clk, rst;')
    scope.add('clocking', 'gc at posedge clk skews -1 -1 edges 0 0',
              'global clocking gc @(posedge clk); endclocking', Scope('clocking', ''))
    scope.add('clocking', 'cb at posedge clk skews -1 -1 edges 0 0',
              'default clocking cb @(posedge clk); endclocking', Scope('clocking', ''))
    scope.source.append('default disable iff rst;')
    scope.defaults = (scope.local('cb'), scope.local('gc'), 'rst')
    lower.defaults = ('NULL', scope.local('gc'), 'NULL')


def nameless(design, scope):
    """A clocking block may have no name (14.3): it has no full name either,
    and no path finds it."""
    scope.source.append('logic clk, rst; logic [1:0] w;')
    none = 'NULL at {} skews -1 -1 edges 0 0'
    scope.add('clocking', none.format('posedge clk'),
              'default clocking @(posedge clk); endclocking', Scope('clocking', ''))
    wide = scope.kind in ('module', 'interface')
    if wide:
        scope.add('clocking', none.format('negedge clk'),
                  'global clocking @(negedge clk); endclocking', Scope('clocking', ''))
    scope.defaults = ('no name', 'no name' if wide else 'NULL', 'NULL')
    if scope.kind == 'generate':
        design.top.defaults = ('no name', 'NULL', 'NULL')


BUS = '''interface bus #(parameter int W = 2);
logic [W-1:0] d; logic r;
modport m (input d, output r, input .low(d[0]));
endinterface'''


def bus(path):
    """What an instance of the interface above holds."""
    scope = Scope('interface', path)
    scope.add('parameter', 'W = 2')
    view = Scope('modport', '')
    view.add('io', 'd vpiInput of d')
    view.add('io', 'r vpiOutput of r')
    view.add('io', 'low vpiInput of d[0]')
    scope.add('modport', 'm', '', view)
    return scope


def modports(design, scope):
    """The same signals in opposite directions, in two instances of one interface."""
    design.definitions.insert(0, '''interface link;
logic data, ready;
modport source(output data, input ready);
modport sink(input data, output ready);
endinterface''')
    for name in ('left', 'right'):
        link = Scope('interface', scope.local(name))
        for port, data, ready in (('source', 'Output', 'Input'), ('sink', 'Input', 'Output')):
            view = Scope('modport', link.local(port))
            view.add('io', f'data vpi{data} of data')
            view.add('io', f'ready vpi{ready} of ready')
            link.add('modport', port, '', view)
        scope.add('interface', f'{name} vpiInterface of link index none', f'link {name}();', link)


def views(design, scope):
    design.definitions.insert(0, BUS)
    holder = scope if scope.kind not in ('begin', 'task', 'program') else design.top
    at = holder.local('b')
    holder.add('interface', 'b vpiInterface of bus index none', '', bus(at))
    holder.source.insert(0, 'bus b();')
    static = 'static ' if scope.kind in ('begin', 'task') else ''
    seen = 'b' if holder is scope or scope.kind != 'program' else 'top.b'
    scope.add('virtual interface',
              f'first modport 0 of bus, declared {at}, holds vpiInterface {at}',
              f'{static}virtual bus first = {seen};')
    scope.add('virtual interface',
              f'late modport 0 of bus, declared NULL, holds vpiInterface {at}',
              f'{static}virtual bus late;')
    scope.add('virtual interface', 'never modport 0 of bus, declared NULL, holds NULL NULL',
              f'{static}virtual bus never;')
    scope.add('virtual interface',
              f'part modport 1 of m, declared NULL, holds vpiModport {at}.m',
              f'{static}virtual bus.m part;')
    for index, held in ((1, 'NULL NULL'), (0, f'vpiInterface {at}')):
        scope.add('virtual interface',
                  f'both[{index}] modport 0 of bus, declared NULL, holds {held}',
                  f'{static}virtual bus both [1:0];' if index else '')
    given = f'late = {seen}; part = {seen}; both[0] = {seen};'
    if scope.kind == 'program':
        given += ' #5;'  # The end of the last program ends the simulation (24.7).
    scope.source.append(given if scope.kind in ('begin', 'task') else
                        f'initial begin : set\n{given} end')
    if scope.kind not in ('begin', 'task'):
        scope.add('begin', 'set')
        scope.items[-1] = ('begin', 'set', Scope('begin', ''))


def instances(design, scope):
    words = ['interface'] if scope.kind == 'interface' else ['module', 'interface', 'program']
    for word in words:
        kind = word.capitalize()
        design.definitions.insert(0, f'{word} low_{word} #(parameter int W = 1); end{word}')
        name = word[0] + '1'
        plain = Scope(word, scope.local(name))
        plain.add('parameter', 'W = 1')
        scope.add(word, f'{name} vpi{kind} of low_{word} index none', f'low_{word} {name}();',
                  plain)
        name = word[0] + 's'
        scope.add('instance array', f'{name} vpi{kind}Array size 2 with W = 3',
                  f'low_{word} #(.W(3)) {name} [3:2] ();')
        for index in (2, 3):
            element = Scope(word, '')
            element.add('parameter', 'W = 3')
            scope.add(word, f'{name}[{index}] vpi{kind} of low_{word} index {index} '
                      f'member of {name}', '', element)
    if scope.kind != 'interface':
        scope.add('gates', 'gs vpiGateArray size 3 delay 4',
                  'wire [2:0] y, a, b; nand #4 gs [2:0] (y, a, b);')


GIVEN = '''package given;
int a = 1, b = 2, c = 3, d = 4; parameter int P = 4; localparam int Q = 5;
typedef logic [1:0] two; typedef int none; typedef enum {ON, OFF} mode; event ev, quiet;
let half(x) = x / 2; let same(x) = x;
function automatic int f(); return 7; endfunction
task automatic t(); endtask
endpackage'''


def imports(design, scope):
    """What an import makes visible and nothing names is not imported (37.12)."""
    design.definitions.insert(0, GIVEN)
    held = 'automatic ' if scope.kind in ('begin', 'task') else ''
    text = f'import given::*; import given::b; import given::d; {held}two w; {held}int sum;'
    use = 'sum = a + b + P + f() + half(4) + ON; -> ev;'
    if scope.kind == 'program':
        use += ' #5;'  # The end of the last program ends the simulation (24.7).
    if scope.kind == 'unit':
        scope.source.append(f'{text} function void doing();\n{use} endfunction')
        scope.items.append(('routine', 'doing', Scope('task', '')))
        scope.add('variable', 'sum = 0')
    else:
        scope.source.append(f'{text} {use}' if held else
                            f'{text} initial begin : doing\n{use} end')
    if not held and scope.kind != 'unit':
        scope.items.append(('begin', 'doing', Scope('begin', '')))
    # By name. An enumeration constant belongs to its type, not to a scope.
    for kind, name in (('EnumConst', 'ON'), ('Parameter', 'P'), ('IntVar', 'a'), ('IntVar', 'b'),
                       ('NamedEvent', 'ev'), ('Function', 'f'), ('LetDecl', 'half'),
                       ('LogicTypespec', 'two')):
        where = 'NULL' if kind == 'EnumConst' else 'given::'
        scope.add('import', f'vpi{kind} {name} in {where}')


def element(parameters, inner=()):
    scope = Scope('generate', '')
    for name, value in parameters:
        scope.add('parameter', f'{name} = {value}')
    for item in inner:
        scope.add(*item)
    return scope


def generates(design, scope):
    """Loops over one declared genvar and over their own, conditions, and
    blocks without a name (27.4 to 27.6)."""
    inline = scope.kind == 'program'
    del inline
    shared = f'{scope.local("i")}, which has up down step'
    scope.source.append('genvar i;')
    for name, head, values in (('up', 'i = 0; i < 2; i++', (0, 1)),
                               ('down', 'i = 1; i >= 0; i--', (1, 0)),
                               ('step', 'i = -2; i < 5; i += 3', (-2, 1, 4))):
        scope.add('loop', f'{name} size {len(values)} over {shared}',
                  f'for ({head}) begin : {name} event e; end')
        for value in values:
            scope.add('block', f'{name}[{value}] implicit 0 member 1 index {value}', '',
                      element([('i', value)], [('event', 'e')]))
    scope.add('loop', f'nest size 1 over {scope.local("j")}, which has nest',
              'for (genvar j = 4; j < 5; j++) begin : nest\n'
              'for (genvar k = j; k < 6; k++) begin : deep end end')
    inner = element([('j', 4)])
    at = scope.local('nest[4]')
    inner.add('loop', f'deep size 2 over {at}.k, which has deep')
    for value in (4, 5):
        inner.add('block', f'deep[{value}] implicit 0 member 1 index {value}', '',
                  element([('k', value)]))
    scope.add('block', 'nest[4] implicit 0 member 1 index 4', '', inner)
    # 27.6: the number of a block without a name counts every generate
    # construct of the scope, those with a name too.
    scope.add('block', 'yes implicit 0 member 0 index none',
              'if (1) begin : yes event e; end else begin : no end', element([], [('event', 'e')]))
    scope.add('block', 'two implicit 0 member 0 index none',
              'case (2) 1: begin : one end 2: begin : two end endcase', element([]))
    scope.add('block', 'genblk7 implicit 1 member 0 index none', 'if (1) begin event e; end',
              element([], [('event', 'e')]))
    scope.add('loop', f'genblk8 size 1 over {scope.local("n")}, which has genblk8',
              'for (genvar n = 0; n < 1; n++) begin event e; end')
    scope.add('block', 'genblk8[0] implicit 1 member 1 index 0', '',
              element([('n', 0)], [('event', 'e')]))


MODULES = ('module', 'interface', 'program', 'generate')
CONTENTS = {declarations: MODULES + ('package', 'unit', 'begin', 'task'),
            sequences: MODULES + ('package', 'unit'),
            specparams: ('module',),
            aliases: ('module', 'interface', 'generate'),
            clocking: MODULES,
            inherited: ('module',),
            nameless: MODULES,
            modports: ('module', 'interface', 'generate'),
            views: ('module', 'generate', 'begin', 'task', 'program'),
            instances: ('module', 'interface', 'generate'),
            imports: MODULES + ('unit', 'begin', 'task'),
            generates: MODULES}


def units():
    """Three files, each a compilation unit of its own (3.12.1). Two declare
    the same names, which an expression finds in its own file, and the last
    declares nothing."""
    texts, lines = [], []
    for k in (1, 2):
        first = 10 * k
        texts.append(f'''class box; static int n; endclass
int marker = {first}; localparam int P = {first + 1};
typedef enum {{OFF{k}, ON{k}}} mode; let more(x) = x + P; event e;
function int get(int x); static int s = 1; localparam int L = {first + 2};
begin : held localparam int M = {first + 3}; s += M; end return s; endfunction
module user{k}(output int o); assign o = marker + P; endmodule
''')
        lines += ['$unit vpiPackage' if k == 1 else '$unit 2 vpiPackage', f' parameter P = {first + 1}',
                  ' typedef mode', ' let more', ' class box has $unit::box::n', f' variable marker = {first}', ' event e',
                  ' routine get', f'  parameter L = {first + 2}', '  begin held',
                  f'   parameter M = {first + 3}']
    texts.append('''module top; int x, y; user1 a(x); user2 b(y);
initial #1 $scopes("$unit", "$unit 2", "$unit 3", "top"); endmodule
''')
    lines += ['$unit 3 vpiPackage', 'top vpiModule']
    for k, name in ((1, 'a'), (2, 'b')):
        lines += [f' instance {name} vpiModule of user{k} index none',
                  f'  assign $unit::marker = {10 * k} of unit {k} '
                  f'$unit::P = {10 * k + 1} of unit {k}']
    return 'units', texts, lines


def cases():
    yield units()
    for content, kinds in CONTENTS.items():
        for container in CONTAINERS:
            design = Design()
            scope = container(design)
            if scope.kind not in kinds:
                continue
            content(design, scope)
            # A scope inside another one is written now that it is full.
            for each in (design.top, *(s for s in design.definitions if isinstance(s, Scope))):
                each.source = [s.text() if isinstance(s, Scope) else s for s in each.source]
            design.definitions = [s.text() if isinstance(s, Scope) else s
                                  for s in design.definitions]
            yield (f'{content.__name__}_{container.__name__}', *design.result())


if __name__ == '__main__':
    for name, source, expected in cases():
        source = source if isinstance(source, str) else '// The next file.\n'.join(source)
        print(f'// {name}\n{source}/*\n' + '\n'.join(expected) + '\n*/')
