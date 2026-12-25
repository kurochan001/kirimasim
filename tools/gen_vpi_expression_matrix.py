#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of the values of expressions (VPI_SPEC.md, "Values of
expressions"; IEEE 1800-2023 37.3.5, 37.47, 37.59, 38.15, 38.36.1): operator x
place of the expression x way of asking for its value.

The design prints each expression, and each part of it, with $display, or with
an event control on it. tests/probes/vpi/expressions.c prints what VPI gives
for the same ones, and `arrange` compares the two."""
import re

VALUES = [("8'h5a", "8'h3c", "8'sh81", "8'sh02"), ("8'bx0z1_1010", "8'h0f", "8'sh7f", "-8'sd3"),
          ("8'h00", "8'h00", "8'sd0", "8'sd0"), ("8'hff", "8'h01", "-8'sd1", "8'sd5"),
          ("8'h3c", "8'hzz", "8'sh80", "8'sbx")]


class E:
    """An expression: its text, with {0}, {1} for the operands, and the way the
    design prints it. The parts that VPI has are the operands in order."""

    def __init__(self, text, *operands, format='%b', known=True, watched=None, shown=None,
                 prefix=None):
        self.operands = [o if isinstance(o, E) else E(o) for o in operands]
        self.text = text.format(*(o.text for o in self.operands)) if operands else text
        self.format, self.known, self.shown = format, known, shown or self.text
        self.prefix = prefix
        # An expression is watched unless one that it is made of cannot be.
        self.watched = all(o.watched for o in self.operands if o.known)
        if watched is not None:
            self.watched = watched

    def parts(self, name):
        if self.known:
            yield name, self
        if self.prefix:
            yield from self.prefix.parts(name + '.prefix')
        for i, operand in enumerate(self.operands):
            yield from operand.parts(f'{name}.{i}')


def method(text, prefix, format='%b', **more):
    """A call of a built-in method, whose object is no argument."""
    return E(f'{prefix.text}.{text}', format=format, prefix=prefix, **more)


R = lambda text, *operands, **more: E(text, *operands, format='%f', **more)
S = lambda text, *operands, **more: E(text, *operands, format='%s', watched=False, **more)
# What has no value here: a container, a range.
NONE = lambda text: E(text, known=False)


def forms():
    """name: the expression and the type of what it is assigned to."""
    byte = 'logic [7:0]'
    for name, op in (('plus', '+'), ('minus', '-'), ('not', '~')):
        yield 'unary_' + name, byte, E(f'({op}{{0}})', 'a')
        yield 'unary_' + name + '_signed', 'logic signed [7:0]', E(f'({op}{{0}})', 'sa')
    for name, op in (('lognot', '!'), ('and', '&'), ('nand', '~&'), ('or', '|'), ('nor', '~|'),
                     ('xor', '^'), ('xnor', '~^')):
        yield 'reduce_' + name, 'logic', E(f'({op}{{0}})', 'a')
    for name, op in (('add', '+'), ('sub', '-'), ('mult', '*'), ('div', '/'), ('mod', '%'),
                     ('power', '**'), ('and', '&'), ('or', '|'), ('xor', '^'), ('xnor', '~^')):
        yield 'binary_' + name, byte, E(f'({{0}} {op} {{1}})', 'a', 'b')
        yield 'binary_' + name + '_signed', 'logic signed [7:0]', E(f'({{0}} {op} {{1}})',
                                                                    'sa', 'sb')
    for name, op in (('eq', '=='), ('ne', '!='), ('ceq', '==='), ('cne', '!=='), ('wild', '==?'),
                     ('notwild', '!=?'), ('lt', '<'), ('le', '<='), ('gt', '>'), ('ge', '>='),
                     ('logand', '&&'), ('logor', '||'), ('implies', '->'), ('iff', '<->')):
        yield 'binary_' + name, 'logic', E(f'({{0}} {op} {{1}})', 'a', 'b')
        yield 'binary_' + name + '_signed', 'logic', E(f'({{0}} {op} {{1}})', 'sa', 'sb')
    for name, op in (('left', '<<'), ('right', '>>'), ('arithmetic_left', '<<<'),
                     ('arithmetic_right', '>>>')):
        yield 'shift_' + name, 'logic signed [7:0]', E(f'({{0}} {op} {{1}})', 'sa', 'b[2:0]')
    yield 'condition', byte, E('({0} ? {1} : {2})', 'a[0]', 'a', 'b')
    yield 'inside', 'logic', E('({0} inside {{{1}, {2}}})', 'a', 'b', NONE("[8'd1:8'd90]"))
    yield 'concatenation', 'logic [15:0]', E('{{{0}, {1}}}', 'a', 'b')
    yield 'replication', 'logic [15:0]', E('{{2{{{1}}}}}', NONE('2'), 'a')
    yield 'cast_size', 'logic [3:0]', E("4'({0})", E('({0} + {1})', 'a', 'b'))
    yield 'cast_type', 'byte', E("byte'({0})", 'a')
    yield 'cast_sign', 'logic signed [7:0]', E('$signed({0})', 'a')
    yield 'stream', byte, E('{{<<{{{0}}}}}', 'a', shown="octet'({<<{a}})")
    yield 'wide', 'logic [99:0]', E('({0} ^ {1})', 'w', E('{{{0}, {1}}}', 'w[49:0]', 'w[99:50]'))
    yield 'two_state', 'bit [7:0]', E('({0} + {1})', 'ta', 'tb')
    yield 'nested', byte, E('({0} | {1})', E('({0} + {1})', 'a', E('(~{0})', 'b')),
                            E('({0} & {1})', E('(-{0})', 'b'), "8'h33"))
    yield 'skipped', 'logic', E('({0} && {1})', E('(!{0})', 'a[0]'),
                                E('({0} || {1})', 'b[0]', E('({0} < {1})', 'a', 'b')))
    yield 'element', byte, E('({0} + {1})', 'm[b[1:0]]', 'a')
    # A range of a packed array chooses elements (11.5.1).
    yield 'slices', 'logic [39:0]', E('{{{0}, {1}, {2}, {3}}}', 'rows[2:1]', 'rows[b[0]+:2]',
                                      'up[1:2]', E('({0} + {1})', 'deep[1][1:0]', 'deep[0][2-:2]'))
    yield 'member', 'logic [3:0]', E('({0} ^ {1})', 'p.hi', 'p.lo')
    yield 'mixed_member', 'logic [3:0]', E('({0} ^ {1})', 'mix.two', 'mix.four')
    yield 'real_add', 'real', R('({0} + {1})', R('r'), R('({0} * {1})', R('r'), R('0.5')))
    yield 'real_minus', 'real', R('(-{0})', R('r'))
    yield 'real_less', 'logic', E('({0} < {1})', R('r'), R('1.5'))
    yield 'real_of', 'real', R('$itor({0})', 'sa')
    yield 'short', 'shortreal', R('({0} * {1})', R('h'), R('h'))
    yield 'string_concatenation', 'string', S('{{{0}, {1}}}', S('s'), S('u'))
    yield 'string_equal', 'logic', E('({0} == {1})', S('s'), S('u'), watched=True)
    yield 'string_name', 'string', method('name()', E('e'), '%s', watched=False)
    yield 'string_length', 'int', method('len()', S('s'))
    yield 'queue_size', 'int', method('size()', NONE('q'), watched=False)
    yield 'queue_sum', byte, E('({0} + {1})', method('sum() with (item + 1)', NONE('q'),
                                                     watched=False), 'a')
    yield 'array_sum', byte, method('sum()', NONE('m'))
    yield 'enum_next', 'logic [1:0]', method('next()', E('e'))
    yield 'count', 'int', E('$countones({0})', 'a')
    yield 'function', byte, E('f({0}, {1})', E('({0} + {1})', 'a', 'b'), 'b')
    yield 'function_static', byte, E('g({0})', 'a')
    yield 'let', byte, E('both({0}, {1})', 'a', 'b')


DECLARATIONS = '''typedef logic [7:0] octet; typedef enum logic [1:0] {RED, GREEN, BLUE} color;
typedef struct packed {logic [3:0] hi, lo;} pair;
struct packed {bit [3:0] two; logic [3:0] four;} mix = 9;
logic [7:0] a = 1, b = 2; logic signed [7:0] sa = 3, sb = 4; bit [7:0] ta = 5, tb = 6;
logic [3:0][7:0] rows = 5; logic [0:3][3:0] up = 6; logic [1:0][2:0][1:0] deep = 7;
logic [99:0] w = 7; logic [7:0] m[4] = '{1, 2, 3, 4}; pair p = 8; real r = 0.25; shortreal h = 3;
string s = "ab", u = "c"; logic [7:0] q[$] = {1, 2}; color e = RED;
function automatic logic [7:0] f(logic [7:0] x, y); return x ^ (y << 1); endfunction
function logic [7:0] g(logic [7:0] x); g = 8'd1; for (int i = 0; i < 3; ++i) g += x[i]; endfunction
let both(x, y) = x & ~y;
'''


def changes():
    """The writes, each in a time step of its own."""
    lines, last = [], ('8\'d1', '8\'d2', '8\'sd3', '8\'sd4')
    for i, row in enumerate(VALUES):
        for name, value in zip(('a', 'b', 'sa', 'sb'), row):
            lines.append(f'{name} = {value};')
        lines += [f'ta = {17 * i + 3};', f'tb = {40 * i};',
                  f"w = {{25'd{1234567 * (i + 1)}, 25'd{7654321 * i}, 25'd{99 * i}, 25'd{31 ** i}}};",
                  f"rows = 32'h{0x13579bdf * (i + 1) % 2 ** 32:x};", f"up = 16'h{0x1234 * (i + 3):x};",
                  f"deep = 12'b{'x1z001101011'[i:]}{'x1z001101011'[:i]};",
                  f'm[{i % 4}] = {i + 9};', f"mix = 8'b{'x1z01xz0'[i:]}{'x1z01xz0'[:i]};", f'p.lo = {i + 2};', f'p.hi = {15 - i};',
                  f'r = {i}.75;', f'h = {i}.5;', f's = "{"xyzab"[i] * (i + 1)}";',
                  f'u = "{"xy"[i % 2]}";',
                  f'q.push_back({i});', f"e = color'({i % 3});"]
    return lines


def checked(name, expression, watch):
    """What the design prints for the expression with this name."""
    shows, watches = [], []
    for path, part in expression.parts(name):
        shows.append(f'$display("sv {path} {part.format}", {part.shown});')
        if watch and part.watched and not re.fullmatch(r"[\d.]+('\w+)?|\d+'\w+", part.text):
            # The clocks of real numbers are their bits.
            of = f'$realtobits({part.shown})' if part.format == '%f' else part.shown
            watches.append(f'always @({of}) $display("seen %0d {path} {part.format}", $time, '
                           f'{part.shown});')
    return shows, watches


def design(body, shows, watches, ask, watch, outside=''):
    lines = [outside, 'module top;', f'parameter WATCH = {int(watch)};', DECLARATIONS, body]
    lines += watches
    lines += ['task show();', *shows, 'endtask', 'initial begin', '#5;']
    for change in changes():
        lines.append(f'{change} #1;')
        if not watch:
            lines.append(f'show(); {ask}; #1;')
    return '\n'.join([*lines, 'end', 'endmodule', ''])


def arrange(lines):
    """The two reports of a run, compared: the expressions whose value is the
    same each time, and every difference."""
    said, found, out = {}, {}, []
    seen, told = {}, {}
    for line in lines:
        kind, _, rest = line.partition(' ')
        if kind in ('sv', 'vpi'):
            name, _, value = rest.partition(' ')
            (said if kind == 'sv' else found).setdefault(name, []).append(value)
        elif kind in ('seen', 'change'):
            at, name, value = (rest.split(' ', 2) + [''])[:3]
            (seen if kind == 'seen' else told).setdefault(name, []).append(f'{at}:{value}')
        else:
            out.append(line)
    for name in {**said, **seen}:
        if name in said and said[name] == found.get(name):
            out.append(f'same {name}')
        elif name in said:
            out.append(f'different {name}: {said[name]} is {found.get(name)}')
        if name in seen and seen[name] == told.get(name):
            out.append(f'follows {name}')
        elif name in seen:
            out.append(f'misses {name}: {seen[name]} is {told.get(name)}')
    return sorted(out)


def cases():
    for name, kind, expression in forms():
        body = f'{kind} v; initial begin : k v = {expression.text}; end'
        parts = dict(expression.parts('top.k'))
        shows, _ = checked('top.k', expression, False)
        same = sorted(f'same {path}' for path in parts)
        yield name + '_call', design(body, shows, [], '$ask', False), same
        yield name + '_late', design(body, shows, [], '$ask_late', False), same
        _, watches = checked('top.k', expression, True)
        follows = [f'follows {re.search("%0d (\\S+)", w)[1]}' for w in watches]
        refused = [f'refused {path}' for path, part in parts.items()
                   if f'follows {path}' not in follows and not re.fullmatch(
                       r"[\d.]+('\w+)?|\d+'\w+", part.text)]
        yield name + '_change', design(body, [], watches, '', True), sorted(follows + refused)
    yield from places()
    yield 'rules', RULES, sorted(RULES_OUTPUT.splitlines())
    yield 'quiet', QUIET, sorted(QUIET_OUTPUT), (
        '--cond-x=error', '--bounds-check=warn', '--coverage=coverage.json',
        '--code-coverage=line,expression')


# What an application asks is no part of the run (VPI_SPEC.md, "Values of
# expressions"). Nothing is reported of a condition with x bits, of an index out
# of range or of a null handle, no code is covered, and the run goes on.
QUIET = '''interface bus; logic [7:0] d = 3; endinterface
module top;
parameter WATCH = 0;
class box; int n = 4; function int get(); return n; endfunction endclass
logic s = 'x; int i = 9, w; logic [7:0] a = 1, b = 2, v, m[4] = '{1, 2, 3, 4}, q[$];
int entries[string]; box none; virtual bus missing; typedef union tagged {int t; byte u;} tag; tag g = tagged u 5;
function int looks(int x); if (x > 1 && x < 9) return x ? 5 : 6; return none.n; endfunction
function int ends(int x); $fatal(1, "never %0d", x); $display("not reached"); return 1; endfunction
initial if (0) begin : x_condition v = s ? a : b; end
initial if (0) begin : outside v = m[i] + a; end
initial if (0) begin : null_object w = none.n + (a + b); end
initial if (0) begin : null_method w = none.get() + (a + b); end
initial if (0) begin : null_interface w = missing.d + (a + b); end
initial if (0) begin : other_tag w = g.t + (a + b); end
initial if (0) begin : short_queue w = q[2] + (a + b); end
initial if (0) begin : no_entry w = entries["x"] + (a + b); end
initial if (0) begin : covers w = (looks(a) + looks(b)) > 1 && s; end
initial if (0) begin : fatal w = ends(3) + (a + b); end
initial begin
#1 $ask;
#1 $display("goes on");
VALUES end
endmodule
'''
QUIET_VALUES = {
    'x_condition': '000000xx', 'x_condition.0': 'x', 'outside': 'x' * 8, 'outside.0': 'x' * 8,
    'short_queue': 'x' * 32, 'short_queue.0': 'x' * 8,
    'no_entry': f'{3:032b}', 'no_entry.0': '0' * 32, 'covers': 'none',
    'covers.0.0.1': f'{5:032b}',
    **{name + part: value
       for name in ('null_object', 'null_method', 'null_interface', 'other_tag', 'fatal')
       for part, value in (('', 'none'), ('.1', f'{3:032b}'), ('.1.0', f'{1:08b}'))}}
QUIET = QUIET.replace('VALUES', '\n'.join(
    f'$display("sv top.{name} {value}");' for name, value in QUIET_VALUES.items()) + '\n')
QUIET_OUTPUT = ['goes on', 'points of coverage: 74', *(f'same top.{name}' for name in QUIET_VALUES),
                # The statements that the run itself executes.
                *(f'covered line at line {i}: 1' for i in (
                    *range(9, 19), 20, 20, 21, 21, *range(22, 22 + len(QUIET_VALUES))))]
RULES = '''module through(input i, output o);
assign o = i;
specify (i => o) = 1; $width(posedge i, 2); endspecify
endmodule
module top;
parameter LIMIT = 3;
logic [7:0] a = 60, b = 5, v, unused; logic [7:0] m[4] = '{10, 11, 12, 13}; string s = "ab"; bit c;
int calls = 0, i = 2, w, q[$] = {1, 2}; bit x; string t;
class box; rand int k; function void set(); k = calls + 1; endfunction endclass
function void give(output byte z); z = 1; endfunction
box none; event fired; int found[string]; through pass(.i(a[7]), .o());
wire [3:0] #(LIMIT) late; wire n;
assign #4 late = a[3:0];
and gate (n, a[0], c);
function int count(); ++calls; return calls % 4; endfunction
task automatic job(int x); begin : frame w = x + 1; end endtask
initial begin : sum v = a + b; end
initial begin : text t = {s, "c"}; end
initial begin : bit_of x = a > b; end
initial begin : effect w = count() + 100; end
initial begin : indexed v = m[count()]; end
initial begin : sized w = q.size() + 1; end
initial begin : moving v = m[i]; end
initial if (a < LIMIT) v = m[1];
initial if (c) begin : random w = std::randomize(v); end
initial if (c) begin : called
w = q.sum() with (item + 1);
w = fired.triggered;
w = std::randomize(v, i);
w = std::randomize(v) with {v > 3;};
w = none.randomize(k);
w = none.randomize() with {k > 3;};
w = found.first(t);
w = $sscanf(s, "%d", v);
give(w);
end
initial if (c) begin : nothing w = none.k + 1; end
initial if (c) w = late + a[3:0] + a[2:1];
if (1) begin : other
wire p, r, s;
assign (weak0, weak1) p = 1;
assign (strong0, pull1) p = 0;
assign (weak0, weak1) #1 r = 1;
assign (strong0, pull1) #1 r = 0;
assign #1 s = 0;
initial force s = 1;
end
initial begin
#2 calls = 0; $rules;
#1 a = 7; #1 i = 1; #1 m[1] = 3; #1 m[2] = 4; #1 i = 9; #1 c = 1; #1 a = 8;
end
endmodule
'''
RULES_OUTPUT = '''\
top.sum as binary: '01000001'
top.sum as octal: '101'
top.sum as decimal: '65'
top.sum as hex: '41'
top.sum as string: 'A'
top.sum as scalar: scalar 1
top.sum as integer: 65
top.sum as real: 65
top.sum as time: 0 65
top.sum as vector: 41 0
top.sum as own type: 41 0
top.text as binary: VPI value of a string needs vpiStringVal
top.text as octal: VPI value of a string needs vpiStringVal
top.text as decimal: VPI value of a string needs vpiStringVal
top.text as hex: VPI value of a string needs vpiStringVal
top.text as string: 'abc'
top.text as scalar: VPI value of a string needs vpiStringVal
top.text as integer: VPI value of a string needs vpiStringVal
top.text as real: VPI value of a string needs vpiStringVal
top.text as time: VPI value of a string needs vpiStringVal
top.text as vector: VPI value of a string needs vpiStringVal
top.text as own type: 'abc'
top.bit_of as binary: '1'
top.bit_of as octal: '1'
top.bit_of as decimal: '1'
top.bit_of as hex: '1'
top.bit_of as string: character 1
top.bit_of as scalar: scalar 1
top.bit_of as integer: 1
top.bit_of as real: 1
top.bit_of as time: 0 1
top.bit_of as vector: 1 0
top.bit_of as own type: scalar 1
effect: 101 after 1 calls
effect: 102 after 2 calls
effect: a value callback on an expression with side effects
indexed: 13 (no error)
write: the index of this select has side effects: only its value can be asked for
indexed: a value callback on an expression with side effects
3 calls in all
frame: VPI value of this object is unavailable
with: VPI value of this object is unavailable
random: VPI value of this object is unavailable
null handle: null class handle access
class definition: VPI value of this object is unavailable
write: an expression takes no value from VPI
text: a value callback on a string
sized: a value callback on an expression that reads more than variables and nets
top.m[i] of top.m[i]
moving: 12 (no error)
written: 77 (no error)
delay of the net: 3 (no error)
delay of another: 0 (no error)
delay of a bit: 4 (no error)
use of top.a: vpiPort line 0
use of top.a: vpiContAssign line 13
use of top.a: vpiPrimTerm line 14
use of top.a: vpiAssignment line 17
use of top.a: vpiAssignment line 19
use of top.a: vpiIf line 24
use of top.a: vpiAssignment line 38
use of top.a: vpiAssignment line 50
use of top.a: vpiAssignment line 50
use of top.a[0]: vpiContAssign line 13
use of top.a[0]: vpiPrimTerm line 14
use of top.a[0]: vpiAssignment line 17
use of top.a[0]: vpiAssignment line 19
use of top.a[0]: vpiIf line 24
use of top.a[0]: vpiAssignment line 38
use of top.a[0]: vpiAssignment line 50
use of top.a[0]: vpiAssignment line 50
use of top.a[7]: vpiPort line 0
use of top.a[7]: vpiAssignment line 17
use of top.a[7]: vpiAssignment line 19
use of top.a[7]: vpiIf line 24
use of top.a[7]: vpiAssignment line 50
use of top.a[7]: vpiAssignment line 50
use of top.m: vpiAssignment line 21
use of top.m: vpiAssignment line 23
use of top.m: vpiAssignment line 24
use of top.m: vpiAssignment line 50
use of top.m: vpiAssignment line 50
use of top.LIMIT: vpiIf line 24
use of top.n: vpiPrimTerm line 14
use of top.pass.i: vpiPort line 0
use of top.pass.i: vpiContAssign line 2
use of top.pass.i: vpiPathTerm line 3
use of top.pass.i: vpiTchkTerm line 3
no use of top.unused: no error
vpiMethodFuncCall q.sum() with (item + 1), of q, with item + 1, function 0
vpiMethodFuncCall fired.triggered, of fired, function 0
vpiFuncCall std::randomize(v, i), given v, given i, function 0
vpiFuncCall std::randomize(v), given v, function 0
vpiMethodFuncCall none.randomize(k), of none, given k, function 0
vpiMethodFuncCall none.randomize(), of none, function 0
vpiMethodFuncCall found.first(t), of found, given t, function 0
vpiSysFuncCall $sscanf(s, "%d", v), given s, given "%d", given v, function 0
vpiFuncCall give(w), given w, function 1
assignment in line 41: 1
assignment in line 42: 0
assignment in line 43: 1
assignment in line 44: 0
assignment in line 45: VPI value of this object is unavailable
sum at 3: 00001100
input at 3: 1
moving at 4: 00001011
moving at 5: 00000011
moving at 7: xxxxxxxx
input at 8: 1
output at 8: 1
sum at 9: 00001101
input at 9: 0
output at 9: 0
'''


def place(name, body, parts, outside='', ask='$ask', watch=False, more=()):
    """A design with expressions in one kind of place: what each has as its
    name in the application, and how the design prints it there."""
    if not watch:
        shows = [f'$display("sv {path} {part.format}", {part.shown});' for path, part in parts]
        return name, design(body, shows, [], ask, False, outside), sorted(
            [f'same {path}' for path, _ in parts] + list(more))
    # The application has asked after the variables have their first values, and
    # so knows what a net gets from them.
    watches = [f'always @({part.shown}) if ($time) $display("seen %0d {path} {part.format}", '
               f'$time, {part.shown});' for path, part in parts]
    return name, design(body, [], watches, '', True, outside), sorted(
        [f'follows {path}' for path, _ in parts] + list(more))


def places():
    total = E('({0} + {1})', 'a', E('({0} ^ {1})', 'b', "8'h11"))
    at = lambda name, e=total: list(e.parts(name))
    block = f'initial begin : k v = {total.text}; end'
    inner = '(top.a + (top.b ^ 8\'h11))'
    logic = 'logic [7:0] v;'
    containers = {
        'always': (f'{logic} always @(a) begin : k v = {total.text}; end', at('top.k'), ''),
        'comb': (f'{logic} always_comb begin : k v = {total.text}; end', at('top.k'), ''),
        'final': (f'{logic} final begin : k v = {total.text}; end', at('top.k'), ''),
        'nested': (f'{logic} initial begin : o begin : k v = {total.text}; end end',
                   at('top.o.k'), ''),
        'condition': (f'{logic} initial begin : k if ({total.text}) v = 1; end', at('top.k'), ''),
        'case': (f'{logic} initial begin : k case ({total.text}) 8\'d1: v = 1; default: v = 2; '
                 'endcase end', at('top.k'), ''),
        'task_argument': (f'task t(logic [7:0] x); endtask initial begin : k t({total.text}); end',
                          at('top.k'), ''),
        'system_argument': (f'initial begin : k $display({total.text}); end', at('top.k'), ''),
        'never': (f'{logic} initial if (0) begin : k v = {total.text}; end', at('top.k'), ''),
        'static_task': (f'task job; begin : k static logic [7:0] v; v = {total.text}; end endtask',
                        at('top.job.k'), ''),
        # What an automatic routine reads of the design has values, and what it
        # has in its frame has none outside a call.
        'automatic_task': (f'task automatic job(logic [7:0] x); begin : k x = {total.text}; end '
                           'endtask', at('top.job.k'), ''),
        'generate': (f'for (genvar i = 1; i < 3; ++i) begin : each {logic} initial begin : k '
                     f'v = {total.text}; end end',
                     at('top.each[1].k') + at('top.each[2].k'), ''),
        'instance': ('sub dut[1:0]();', at('top.dut[0].k', E(inner, *total.operands)) +
                     at('top.dut[1].k', E(inner, *total.operands)),
                     f'module sub; {logic} initial begin : k v = {inner}; end endmodule'),
        'interface': ('bus dut();', at('top.dut.k', E(inner, *total.operands)),
                      f'interface bus; {logic} initial begin : k v = {inner}; end endinterface'),
        'program': ('test dut();', at('top.dut.k', E(inner, *total.operands)),
                    f'program test; {logic} initial begin begin : k v = {inner}; end #1000; end '
                    'endprogram'),
        'port': (f'sub dut(.x({total.text}));', at('top.dut.x'),
                 'module sub(input [7:0] x); endmodule'),
        # The operators take the size of the port, and the objects keep theirs.
        'port_context': (f'sub dut(.x({total.text}));', at('top.dut.x', E(
            "(16'(a) + 16'((b ^ 8'h11)))", 'a', E("(16'(b) ^ 16'h11)", 'b', "8'h11"))),
            'module sub(input [15:0] x); endmodule')}
    for name, (body, parts, outside) in containers.items():
        more = [' 20'] if name == 'system_argument' else []
        yield place('in_' + name, body, parts, outside, more=more)
        yield place('in_' + name + '_change', body,
                    [(path, part) for path, part in parts if "'h" not in part.text[:4]], outside,
                    watch=True, more=more)
    # Continuous assignments (37.47): the value is what the assignment drives.
    drives = {
        'net': ('wire [7:0] n; assign n = a + b;', ['n']),
        'declaration': ('wire [7:0] n = a - b;', ['n']),
        'variable': ('logic [7:0] n; assign n = a | b;', ['n']),
        'delay': ('wire [7:0] n; assign #2 n = a + b;', ['n']),
        'variable_delay': ('logic [7:0] n; assign #2 n = a + b;', ['n']),
        'narrow': ('wire [3:0] n; assign n = a + b;', ['n']),
        'wide': ('wire [11:0] n; assign n = a + b;', ['n'])}
    for name, (body, nets) in drives.items():
        parts = [(f'top.{net}', E(net)) for net in nets]
        width = int(re.search(r'\[(\d+):0\]', body)[1])
        whole = [(f'top.{net}:bits', E(net)) for net in nets]
        # $ask runs before a continuous assignment follows a change.
        yield place('assign_' + name, body, parts + whole, ask='#0 $ask_late')
        yield place('assign_' + name + '_change', body, parts + [
            (f'top.n:{i}', E(f'n[{i}]')) for i in range(width + 1)], watch=True)
    # Of several drivers each has its own value, whatever the net has.
    for name, delay in (('', ''), ('_delay', '#2 ')):
        shadow = f'logic [7:0] d, e; assign {delay}d = a; assign {delay}e = b; '
        body = f'wire [7:0] n; assign {delay}n = a; assign {delay}n = b;'
        yield place('assign_drivers' + name, body + shadow.replace('e;', 'c;').replace(
            'e =', 'c ='), [('top.n', E('d')), ('top.n+1', E('c')), ('top.n:bits', E('d')),
                            ('top.n+1:bits', E('c')), ('top.d', E('d')), ('top.c', E('c')),
                            ('top.d:bits', E('d')), ('top.c:bits', E('c'))], ask='#0 $ask_late')
