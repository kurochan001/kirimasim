#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Structures, arrays of them and of strings, and unsized packed dimensions as
DPI-C arguments (35.5.6, H.7.8, H.8.7, H.8.10.1, H.12).

Each case makes a random type, declares it in SystemVerilog and in C, and lets
the C compiler place its members. C prints each value of the inputs, writes the
outputs, and does the same with an exported function; the expected text comes
from the values alone."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import itertools
import json
from pathlib import Path
import random
import subprocess
import sys
import tempfile

STATES = "01zx"  # By the codes of H.10.1.1.

C_HEAD = r'''
#include <stdio.h>
#include <string.h>
#include "svdpi.h"
static void put_bits(svBitVecVal *v, const char *s) {
    int w = (int)strlen(s);
    for (int i = 0; i < w; ++i) svPutBitselBit(v, i, (svBit)(s[w - 1 - i] - '0'));
}
static void put_logic(svLogicVecVal *v, const char *s) {
    int w = (int)strlen(s);
    for (int i = 0; i < w; ++i)
        svPutBitselLogic(v, i, (svLogic)(strchr("01zx", s[w - 1 - i]) - "01zx"));
}
static void show_bits(const char *n, const svBitVecVal *v, int w) {
    printf("%s ", n);
    for (int i = w; i-- > 0;) putchar("01"[svGetBitselBit(v, i)]);
    putchar('\n');
}
static void show_logic(const char *n, const svLogicVecVal *v, int w) {
    printf("%s ", n);
    for (int i = w; i-- > 0;) putchar("01zx"[svGetBitselLogic(v, i)]);
    putchar('\n');
}
'''


class Leaf:
    """A type that is no aggregate: its declarations and its values."""

    def __init__(self, sv, c, kind, width=0):
        self.sv, self.c, self.kind, self.width = sv, c, kind, width

    def value(self, rng):
        if self.kind in "su":
            n = rng.getrandbits(self.width)
            return n - (1 << self.width) if self.kind == "s" and n >> (self.width - 1) else n
        if self.kind == "r":
            return rng.randrange(-4000, 4000) / 8
        if self.kind == "t":
            return "".join(rng.choice("abcXYZ019_") for _ in range(rng.randrange(6)))
        return "".join(rng.choice(STATES[:2] if self.kind == "b" else STATES)
                       for _ in range(self.width or 1))

    def declare(self, name, dims):
        if self.width and self.kind in "bl":
            return f"{self.c} {name}{dims}[SV_PACKED_DATA_NELEMS({self.width})]"
        return f"{self.c} {name}{dims}"

    def text(self, value):
        return f"{value:g}" if self.kind == "r" else str(value)

    def sv_literal(self, value):
        if self.kind in "su":
            return f"{'-' if value < 0 else ''}{self.width}'{self.kind if self.kind == 's' else ''}d{abs(value)}"
        if self.kind == "r":
            return repr(value)
        return f'"{value}"' if self.kind == "t" else f"{self.width or 1}'b{value}"

    def sv_set(self, place, value):
        return f"{place} = {self.sv_literal(value)};"

    def sv_show(self, label, place):
        form = {"s": "%0d", "u": "%0d", "r": "%g", "t": "%s"}.get(self.kind, "%b")
        return f'$display("{label} {form}", {place});'

    def c_set(self, place, value):
        if self.kind in "su":
            return f"{place} = ({self.c}){value & ((1 << self.width) - 1)}ULL;"
        if self.kind == "r":
            return f"{place} = {value!r};"
        if self.kind == "t":
            return f'{place} = "{value}";'
        if not self.width:
            return f"{place} = {STATES.index(value)};"
        return f'put_{"bits" if self.kind == "b" else "logic"}({place}, "{value}");'

    def c_show(self, label, place):
        if self.kind in "bl" and self.width:
            return f'show_{"bits" if self.kind == "b" else "logic"}("{label}", {place}, {self.width});'
        if self.kind in "bl":
            return f'printf("{label} %c\\n", "{STATES}"[{place}]);'
        form = {"s": "%lld", "u": "%llu", "r": "%g", "t": "%s"}[self.kind]
        cast = {"s": "(long long)", "u": "(unsigned long long)", "r": "(double)", "t": ""}[self.kind]
        if self.c == "char":
            cast += "(signed char)"  # A plain char has no sign in Linux on AArch64.
        return f'printf("{label} {form}\\n", {cast}{place});'


class Struct:
    """An unpacked structure: (name, type, dimensions) of each member."""

    def __init__(self, name, members):
        self.name = self.sv = self.c = name
        self.members = members

    def declare(self, name, dims):
        return f"{self.c} {name}{dims}"


def scalars():
    signed = [("byte", "char", 8), ("shortint", "short", 16), ("int", "int", 32),
              ("longint", "long long", 64)]
    return ([Leaf(sv, c, "s", w) for sv, c, w in signed] +
            [Leaf(sv + " unsigned", "unsigned " + c, "u", w) for sv, c, w in signed] +
            [Leaf("real", "double", "r"), Leaf("shortreal", "float", "r"),
             Leaf("bit", "svBit", "b"), Leaf("logic", "svLogic", "l"),
             Leaf("string", "const char *", "t")])


def packed(rng, state=None):
    width = rng.choice((1, 2, 7, 31, 32, 33, 64, 65, 97))
    left = rng.choice((width - 1, width + 4))
    state = state or rng.choice(("bit", "logic"))
    if width == 32 and state == "logic" and rng.random() < 0.5:
        return Leaf("integer unsigned", "svLogicVecVal", "l", 32)
    word = "svBitVecVal" if state == "bit" else "svLogicVecVal"
    return Leaf(f"{state} [{left}:{left - width + 1}]", word, state[0], width)


def dimension(rng):
    low = rng.choice((0, 0, 1, -2))
    high = low + rng.choice((0, 1, 2))
    return (high, low) if rng.random() < 0.5 else (low, high)


def dimensions(rng, most):
    return [dimension(rng) for _ in range(rng.choice([0] * 3 + list(range(1, most + 1))))]


class Case:
    def __init__(self, rng, shape):
        self.rng, self.shape = rng, shape
        self.structs = []
        if shape in ("structure", "array", "open"):
            self.type = self.structure(rng.choice((1, 2, 3)))
        elif shape == "strings":
            self.type = Leaf("string", "const char *", "t")
        elif shape == "mixed":
            self.type = rng.choice(scalars() + [packed(rng)])
        else:
            self.type = packed(rng, rng.choice(("bit", "logic")))
        rank = {"structure": 0, "vector": 0, "mixed": rng.choice((2, 3))}.get(
            shape, rng.choice((1, 1, 2)))
        self.dims = [dimension(rng) for _ in range(rank)]
        # Which unpacked dimensions the formal leaves open (35.5.6.1).
        if shape in ("array",):
            self.unsized = [False] * rank
        elif shape == "strings":
            self.unsized = [rng.random() < 0.5] * rank
        elif shape == "open":
            self.unsized = [True] * rank
        elif shape == "mixed":
            self.unsized = [rng.random() < 0.5 for _ in range(rank)]
            self.unsized[rng.randrange(rank)] = True
        else:
            self.unsized = [rng.random() < 0.6 for _ in range(rank)]
        self.open_packed = shape in ("vector", "vectors")
        self.open = self.open_packed or any(self.unsized)
        # A sized dimension of the actual may have other bounds than the formal's.
        self.formal = [d if u or rng.random() < 0.5 else (d[1] + 3, d[0] + 3)
                       for d, u in zip(self.dims, self.unsized)]

    def structure(self, depth):
        rng = self.rng
        members = []
        for k in range(rng.choice((1, 2, 3, 4))):
            if depth > 1 and rng.random() < 0.4:
                kind = self.structure(depth - 1)
            else:
                kind = packed(rng) if rng.random() < 0.3 else rng.choice(scalars())
            members.append((f"m{k}", kind, dimensions(rng, 2)))
        made = Struct(f"s{len(self.structs)}_t", members)
        self.structs.append(made)
        return made

    def elements(self):
        return self.inside(self.type, self.dims, "", "")

    def inside(self, kind, dims, sv, c):
        """Each value of a type: its leaf, its place in SV, and that in C,
        where only the dimensions of the argument keep the indices of SV."""
        ranges = [range(l, r + (1 if l <= r else -1), 1 if l <= r else -1) for l, r in dims]
        for index in itertools.product(*ranges):
            at = "".join(f"[{i}]" for i in index)
            low = "".join(f"[{i - min(d)}]" for i, d in zip(index, dims)) if c else at
            if isinstance(kind, Leaf):
                yield kind, sv + at, c + low
            else:
                for name, member, own in kind.members:
                    yield from self.inside(member, own, f"{sv}{at}.{name}", f"{c}{low}.{name}")

    def split(self, at):
        """The indices of the argument itself in a place, and the member."""
        cut = at.index(".") if "." in at else len(at)
        index = [int(i) for i in at[:cut].strip("[]").split("][")] if self.dims else []
        given = [formal_index(i, d, f) for i, d, f in zip(index, self.dims, self.formal)]
        return index, given, at[cut:]

    def variable(self, name, at):
        """A place in a C array of the formal's size."""
        _, given, member = self.split(at)
        return name + "".join(f"[{i - min(f)}]" for i, f in zip(given, self.formal)) + member

    def parameter(self, name, at):
        """A place in an argument of the C function that SV calls."""
        if not self.open:
            return self.variable(name if self.dims else f"(*{name})", at)
        index, given, member = self.split(at)
        # An unsized dimension has the bounds of the actual, and a sized one
        # those of the formal (H.12.1).
        given = [i if u else g for i, g, u in zip(index, given, self.unsized)]
        call = (f"svGetArrElemPtr{len(given) if len(given) <= 3 else ''}"
                f"({name}, {', '.join(map(str, given))})" if given else f"svGetArrayPtr({name})")
        pointer = f"(({self.type.c} *){call})"
        vector = isinstance(self.type, Leaf) and self.type.width and self.type.kind in "bl"
        return pointer if vector else f"(*{pointer}){member}"


def formal_index(index, actual, formal):
    """The index in a dimension of the formal of the element at the same position."""
    position = abs(index - actual[0])
    return formal[0] + (position if formal[0] <= formal[1] else -position)


def bounds(dims):
    return "".join(f"[{l}:{r}]" for l, r in dims)


def sizes(dims):
    return "".join(f"[{abs(l - r) + 1}]" for l, r in dims)


def program(case):
    """The SystemVerilog and the C text of a case, and what a run prints."""
    rng, kind = case.rng, case.type
    leaves = list(case.elements())
    want = []

    def fresh():
        return [leaf.value(rng) for leaf, _, _ in leaves]

    def show(method, label, place, values):
        want.extend(f"{label}{at} {leaf.text(v)}" for (leaf, at, _), v in zip(leaves, values))
        return [getattr(leaf, method)(f"{label}{at}", place(at, low)) for leaf, at, low in leaves]

    def store(method, place, values):
        return [getattr(leaf, method)(place(at, low), v) for (leaf, at, low), v in zip(leaves, values)]

    def parameter(name):
        return lambda at, low: case.parameter(name, low)

    def variable(name):
        return lambda at, low: case.variable(name, low)

    def formal(name):
        return lambda at, low: name + "".join(f"[{i}]" for i in case.split(at)[1]) + case.split(at)[2]

    # The places that the actuals are in.
    home = rng.choice(("module", "automatic", "class", "element", "member"))
    prefix = {"class": "box.", "member": "whole."}.get(home, "")
    suffix = "[1]" if home == "element" else ""

    def actual(name):
        return lambda at, low: f"{prefix}{name}{suffix}{at}"

    sv, c = ["module top;"], [C_HEAD]
    for made in case.structs:
        sv.append("  typedef struct { " + " ".join(f"{m.sv} {n}{bounds(d)};" for n, m, d in made.members) +
                  f" }} {made.name};")
        c.append("typedef struct { " + " ".join(f"{m.declare(n, sizes(d))};" for n, m, d in made.members) +
                 f" }} {made.name};")

    # The import, and the export that C calls with variables of its own.
    export = not case.open
    head = rng.choice(("function int", "task"))
    formal_type = {"b": "bit []", "l": "logic []"}[kind.kind] if case.open_packed else kind.sv
    formal_dims = "".join("[]" if u else bounds([d]) for u, d in zip(case.unsized, case.formal))
    directions = (("input", "i"), ("output", "o"), ("inout", "m"))
    sv.append(f'  import "DPI-C" {"context " if export or head == "task" else ""}{head} c_visit(' +
              ", ".join(f"{d} {formal_type} {n}{formal_dims}" for d, n in directions) + ");")
    if case.open:
        parameters = ", ".join(f"const svOpenArrayHandle {n}" for n in "iom")
    elif case.dims:
        parameters = ", ".join(f"{kind.c} {n}{sizes(case.formal)}" for n in "iom")
    else:
        parameters = f"const {kind.c} *i, {kind.c} *o, {kind.c} *m"
    if export:
        c.append(f"extern int sv_visit({parameters});")
    c.append(f"int c_visit({parameters}) {{")
    given, changed = fresh(), fresh()
    body = store("sv_set", actual("i"), given) + store("sv_set", actual("m"), changed)
    call = f"c_visit({', '.join(actual(n)('', '') for n in 'iom')});"
    body.append(call if head == "task" else f"void'({call[:-1]});")
    c += show("c_show", "i", parameter("i"), given) + show("c_show", "m", parameter("m"), changed)
    given, changed = fresh(), fresh()
    c += store("c_set", parameter("o"), given) + store("c_set", parameter("m"), changed)
    if export:
        mine = {name: fresh() for name in ("xi", "xm", "yo", "ym")}
        c += [f"static {kind.c} {n}{sizes(case.formal)};" for n in ("xi", "xo", "xm")]
        c += store("c_set", variable("xi"), mine["xi"]) + store("c_set", variable("xm"), mine["xm"])
        c.append("sv_visit(" + ", ".join(("" if case.dims else "&") + n for n in ("xi", "xo", "xm")) + ");")
        sv += ['  export "DPI-C" function sv_visit;', "  function automatic int sv_visit(" +
               ", ".join(f"{d} {kind.sv} {n}{bounds(case.formal)}" for d, n in directions) + ");"]
        sv += show("sv_show", "xi", formal("i"), mine["xi"]) + show("sv_show", "xm", formal("m"), mine["xm"])
        sv += store("sv_set", formal("o"), mine["yo"]) + store("sv_set", formal("m"), mine["ym"])
        sv += ["return 0;", "endfunction"]
        c += show("c_show", "yo", variable("xo"), mine["yo"]) + show("c_show", "ym", variable("xm"), mine["ym"])
    c += ["return 0;", "}"]
    body += show("sv_show", "o", actual("o"), given) + show("sv_show", "m", actual("m"), changed)

    declare = f"{kind.sv} " + ", ".join(f"{n}{'[2]' if suffix else ''}{bounds(case.dims)}" for n in "iom") + ";"
    if home == "class":
        sv += ["  class box_t; " + declare + " endclass", "  box_t box = new;"]
    elif home == "member":
        sv.append("  struct { int lead; " + declare + " } whole;")
    elif home != "automatic":
        sv.append("  " + declare)
    sv.append("  initial begin")
    if home == "automatic":
        sv.append("automatic " + declare)
    return "\n".join(sv + body + ["end", "endmodule"]) + "\n", "\n".join(c) + "\n", want


SHAPES = ("structure", "array", "open", "strings", "mixed", "vector", "vectors")

FIXED = []


def fixed(name, sv, c, want, code=0):
    FIXED.append((name, sv, C_HEAD + c, want, code))


fixed("handles in a structure", '''module top;
  typedef struct { byte n; chandle h, more[2]; } box_t;
  import "DPI-C" function void fill(output box_t b);
  import "DPI-C" function int check(input box_t b, inout chandle all[3:1]);
  box_t b; chandle all[3:1]; chandle none;
  initial begin
    fill(b);
    all[3] = b.h; all[2] = null; all[1] = b.more[1];
    $display("%0d %0d %0d", b.n, b.h != null, b.more[0] == null);
    $display("%0d", check(b, all));
    $display("%0d %0d %0d", all[3] == null, all[2] == b.h, all[1] == b.more[1]);
  end
endmodule
''', '''
typedef struct { char n; void *h; void *more[2]; } box_t;
static int a, z;
void fill(box_t *b) { b->n = 7; b->h = &a; b->more[1] = &z; }
int check(const box_t *b, void **all) {
    int good = b->h == &a && b->more[0] == NULL && b->more[1] == &z && all[0] == &z &&
               all[1] == NULL && all[2] == &a;
    all[1] = all[2]; all[2] = NULL;
    return good;
}
''', ["7 1 1", "1", "1 1 1"])
fixed("an output that C leaves alone has the default of each member", '''module top;
  typedef struct { int i; logic l; logic [3:0] v; bit b; string s; real r; } all_t;
  import "DPI-C" function void idle(output all_t o, inout all_t m, input all_t i);
  all_t o = '{1, 1, 5, 1, "kept", 2.5}, m = '{1, 1'bz, 4'bx1z0, 1, "kept", 2.5};
  initial begin
    idle(o, m, m);
    $display("%0d %b %b %b <%s> %g", o.i, o.l, o.v, o.b, o.s, o.r);
    $display("%0d %b %b %b <%s> %g", m.i, m.l, m.v, m.b, m.s, m.r);
  end
endmodule
''', '''
typedef struct { int i; svLogic l; svLogicVecVal v; svBit b; const char *s; double r; } all_t;
void idle(all_t *o, all_t *m, all_t *i) { (void)o; (void)m; i->i = 99; i->s = 0; }
''', ["0 x xxxx 0 <> 0", "1 z x1z0 1 <kept> 2.5"])
fixed("a string without an address in a structure", '''module top;
  typedef struct { int i; string s[2]; } all_t;
  import "DPI-C" function void spoil(output int n, output all_t o);
  all_t o = '{3, '{"a", "b"}}; int n = 5;
  final $display("%0d %0d %s", n, o.i, o.s[1]);
  initial spoil(n, o);
endmodule
''', '''
typedef struct { int i; const char *s[2]; } all_t;
void spoil(int *n, all_t *o) { *n = 6; o->i = 4; o->s[1] = 0; }
''', ["5 3 b", "error: null string from DPI-C function 'spoil'"], 2)
fixed("the queries of an open array of structures", '''module top;
  typedef struct { shortint a; int b; } pair_t;
  import "DPI-C" function void ask(input pair_t v[][]);
  pair_t v[3:2][-1:1];
  initial begin
    foreach (v[i, j]) v[i][j] = '{i, j};
    ask(v);
  end
endmodule
''', '''
typedef struct { short a; int b; } pair_t;
void ask(const svOpenArrayHandle v) {
    printf("%d %d %d\\n", svDimensions(v), svSizeOfArray(v) == 6 * (int)sizeof(pair_t), svSize(v, 0));
    for (int d = 1; d <= 2; ++d)
        printf("%d %d %d %d %d\\n", svLeft(v, d), svRight(v, d), svLow(v, d), svIncrement(v, d), svSize(v, d));
    const pair_t *all = svGetArrayPtr(v);
    for (int k = 0; k < 6; ++k) printf("%d,%d ", all[k].a, all[k].b);
    printf("%d\\n", svGetArrElemPtr2(v, 2, 2) == NULL);
}
''', ["2 1 0", "3 2 2 1 2", "-1 1 -1 -1 3", "2,-1 2,0 2,1 3,-1 3,0 3,1 1"])
fixed("the packed part that the actual gives", '''module top;
  import "DPI-C" function int ask(input logic [] v, input bit [] b[]);
  logic [1:3][7:4] v = 12'bx0z1_0101_1110; bit one[2] = '{1, 0}; int all[2:1] = '{-1, 5};
  initial begin
    $display("%0d", ask(v, one));
    $display("%0d", ask(v[2], all));
    $display("%0d", ask(8'(v[2]) + 8'd1, all[2:2]));
  end
endmodule
''', '''
int ask(const svOpenArrayHandle v, const svOpenArrayHandle b) {
    printf("%d %d %d %d ", svDimensions(v), svLeft(v, 0), svRight(v, 0), svSize(v, 0));
    printf("%d ", svGetArrElemPtr(v, 0) == NULL);
    show_logic("v", svGetArrayPtr(v), svSize(v, 0));
    return svSize(b, 0) * 10 + svSize(b, 1);
}
''', ["0 11 0 12 1 v x0z101011110", "12", "0 3 0 4 1 v 0101", "322", "0 7 0 8 1 v 00000110", "321"])
fixed("a task that waits in an exported task with a structure", '''module top;
  typedef struct { int n; string s; } note_t;
  export "DPI-C" task sv_wait;
  import "DPI-C" context task c_wait(input note_t i, output note_t o);
  task sv_wait(input note_t i, output note_t o);
    #(i.n) o = '{i.n + 1, {i.s, "-later"}};
  endtask
  note_t o;
  initial begin c_wait('{7, "now"}, o); $display("%0t %0d %s", $time, o.n, o.s); end
endmodule
''', '''
typedef struct { int n; const char *s; } note_t;
extern int sv_wait(const note_t *i, note_t *o);
int c_wait(const note_t *i, note_t *o) {
    note_t back = {0, 0};
    int status = sv_wait(i, &back);
    printf("%d %s\\n", back.n, back.s);
    *o = back;
    o->n *= 2;
    return status;
}
''', ["8 now-later", "7 16 now-later"])
fixed("a null address in a structure that C gives to an exported function", '''module top;
  typedef struct { string s; } note_t;
  export "DPI-C" function sv_take;
  import "DPI-C" context function void c_give();
  function void sv_take(input note_t i); $display("taken %s", i.s); endfunction
  initial c_give();
endmodule
''', '''
typedef struct { const char *s; } note_t;
extern void sv_take(const note_t *i);
void c_give(void) { note_t n = {"one"}; sv_take(&n); n.s = 0; sv_take(&n); }
''', ["taken one", "error: null string passed to DPI-C export 'sv_take'"], 2)

fixed("an empty queue is written back though the call filled it", '''module top;
  export "DPI-C" function sv_fill;
  import "DPI-C" context function int c_pass(inout int v[], inout string s[2]);
  int q[$]; string s[2] = '{"a", "b"};
  function void sv_fill(int n); q.push_back(n); $display("filled %0d", q.size()); endfunction
  initial begin
    $display("%0d", c_pass(q, s));
    $display("%0d %s %s", q.size(), s[0], s[1]);
  end
endmodule
''', '''
extern void sv_fill(int n);
int c_pass(const svOpenArrayHandle v, const char **s) {
    const char *first = s[0];
    sv_fill(4);
    s[0] = s[1]; s[1] = first;
    return svSize(v, 1);
}
''', ["filled 1", "0", "0 b a"])

fixed("dynamic arrays, queues and slices", '''module top;
  import "DPI-C" function void names(inout string v[]);
  import "DPI-C" function void pair(output string v[2]);
  import "DPI-C" function int bump(inout logic [] v[], input bit [] w[]);
  import "DPI-C" function void one(input int v[2], inout int w[]);
  string d[] = '{"a", "bc", "d"}, q[$], e[$];
  logic [3:0] a[2:0] = '{4'bx01z, 4'd5, 4'd6}; bit [6:0] b[$] = '{7, 8}; logic [6:0] c[$] = '{7'h7x, 9};
  int f[4] = '{1, 2, 3, 4};
  initial begin
    names(d); names(e); $display("%p %0d", d, e.size());
    pair(d); pair(q); $display("%p %p", d, q);
    $display("%0d", bump(a, b)); $display("%b %b %b", a[2], a[1], a[0]);
    $display("%0d", bump(c, a[1:0])); $display("%b %0d", c[0], c[1]);
    one(f[1:2], f[2:3]); $display("%p", f);
  end
endmodule
''', '''
void names(const svOpenArrayHandle v) {
    for (int i = 0; i < svSize(v, 1); ++i) {
        const char **s = svGetArrElemPtr1(v, i);
        printf("%s ", *s);
        if (i == 1) *s = "new";
    }
    printf("%d\\n", svSizeOfArray(v) == (int)sizeof(char *) * svSize(v, 1));
}
void pair(const char **v) { v[0] = "x"; v[1] = "yz"; }
int bump(const svOpenArrayHandle v, const svOpenArrayHandle w) {
    svLogicVecVal *last = svGetArrElemPtr1(v, svHigh(v, 1));
    last->aval ^= 1;
    return svSize(v, 0) * 100 + svSize(w, 0) * 10 + (int)*(svBitVecVal *)svGetArrElemPtr1(w, 1);
}
void one(const int *v, const svOpenArrayHandle w) { *(int *)svGetArrElemPtr1(w, 3) = v[0] * 10 + v[1]; }
''', ["a bc d 1", "1", """'{"a", "new", "d"} 0""", """'{"x", "yz"} '{"x", "yz"}""",
       "478", "x01x 0101 0110", "745", "111xxxx 8", "'{1, 2, 3, 23}"])


for formal, actual in (("bit", "logic"), ("logic", "bit")):
    # H.12.1 gives C the elements where they are: with no copy of the size of
    # the actual to convert, they need the states of the formal.
    fixed(f"a queue of {actual} for vectors of {formal}", f'''module top;
  import "DPI-C" function void take(input {formal} [] v[]);
  {actual} [6:0] q[$] = '{{7, 8}};
  initial take(q);
endmodule
''', '''
void take(const svOpenArrayHandle v) { printf("%d\\n", svSize(v, 1)); }
''', ["error: unsupported: DPI-C open array of a container of other states (not implemented yet)"], 2)


def compile_library(options, folder, text):
    source = folder / "c.c"
    library = folder / ("c_side.dylib" if sys.platform == "darwin" else "c_side.so")
    source.write_text(text, encoding="utf-8")
    flags = ["-dynamiclib", "-undefined", "dynamic_lookup"] if sys.platform == "darwin" else ["-shared"]
    done = subprocess.run([options.cc, "-std=c11", "-fPIC", *flags, "-I", options.include,
                           str(source), "-o", str(library)], capture_output=True, text=True, check=False)
    return library, done.stderr if done.returncode else ""


def run(options, folder, library, *arguments, code=0):
    done = subprocess.run([options.kirimasim, *arguments, "-sv_lib", str(library.with_suffix(""))], cwd=folder,
                          capture_output=True, text=True, check=False, timeout=240)
    lines = [line for line in done.stdout.splitlines()]
    if done.returncode != code:
        return [f"exit code {done.returncode}: {done.stderr[:600]}"]
    if code:
        lines += [line[line.index("error:"):].split(" [")[0] for line in done.stderr.splitlines() if "error:" in line]
    return lines


def judge(options, name, sv, c, want, code):
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / "top.sv").write_text(sv, encoding="utf-8")
        library, error = compile_library(options, folder, c)
        if error:
            return [f"{name}: C: {error[:800]}\n{c}"]
        bad = []
        for arguments in (["--tier=vm", "top.sv"], ["--tier=native", "top.sv"]):
            got = run(options, folder, library, *arguments, code=code)
            if got != want:
                where = next((k for k, (a, b) in enumerate(itertools.zip_longest(got, want)) if a != b), 0)
                bad.append(f"{name} {arguments[0]}: line {where + 1} is {got[where:where + 2]}, "
                           f"not {want[where:where + 2]}\n{sv}")
                break
        if not bad and not code:
            saved = subprocess.run([options.kirimasim, "--dump-sir=1", "top.sv"], cwd=folder,
                                   capture_output=True, text=True, check=True).stdout
            (folder / "saved.sir").write_text(saved, encoding="utf-8")
            if run(options, folder, library, "--load-sir=saved.sir") != want:
                bad.append(f"{name}: the saved SIR runs another way")
        return bad


def forged(options):
    """Saved SIR whose signature does not fit its operands (SIR_SPEC.md)."""
    text = '''module top;
  typedef struct { struct { int a; byte b; } p[2]; logic [4:0] v; } all_t;
  import "DPI-C" function void take(input all_t i, output all_t o[2]);
  all_t i, o[2];
  initial take(i, o);
endmodule
'''
    bad = []
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / "top.sv").write_text(text, encoding="utf-8")
        saved = subprocess.run([options.kirimasim, "--dump-sir=1", "top.sv"], cwd=folder,
                               capture_output=True, text=True, check=True).stdout
        signature = '"vi([(ic)L)w([(ic)L)"'
        if saved.count(signature) != 1:
            return ["forged: the signature is not there"]
        for other, message in (("vi([(ic)B)w([(ic)L)", "invalid DPI structure frame"),
                               ("vi((ic)L)w([(ic)L)", "invalid DPI structure frame"),
                               ("vi([(ic)L)w([(ih)L)", "invalid DPI fixed array frame"),
                               ("vi([(ic)L)o([(ic)L)", "invalid DPI structure frame"),
                               ("vi([(ic)L)w([i[[cL)", "invalid DPI fixed array frame"),
                               ("vr([(ic)L)w([(ic)L)", "invalid DPI fixed array frame"),
                               ("vi([(ic)Lw([(ic)L)", "invalid DPI function signature or result"),
                               ("vi([(ic)L[)w([(ic)L)", "invalid DPI function signature or result"),
                               ("vi([(ic)()L)w([(ic)L)", "invalid DPI function signature or result"),
                               ("vi([(ic)Q)w([(ic)L)", "invalid DPI function signature or result"),
                               ("vi([(ic)LL)w([(ic)L)", "invalid DPI arity")):
            (folder / "f.sir").write_text(saved.replace(signature, f'"{other}"'), encoding="utf-8")
            done = subprocess.run([options.kirimasim, "--load-sir=f.sir"], cwd=folder,
                                  capture_output=True, text=True, check=False)
            if done.returncode != 2 or message not in done.stderr:
                bad.append(f"forged {other}: {done.returncode} {done.stderr[:300]}")
        # A member with more dimensions than the first, and an array of three
        # elements beside one of two.
        (folder / "top.sv").write_text(text.replace(
            "struct { int a; byte b; } p[2]; logic [4:0] v;",
            "logic [4:0] v; struct { int a; byte b; } p[2];"), encoding="utf-8")
        saved = subprocess.run([options.kirimasim, "--dump-sir=1", "top.sv"], cwd=folder,
                               capture_output=True, text=True, check=True).stdout
        pair = "dims=[dimension{left=0;right=1;},dimension{left=0;right=1;}]"
        at = saved.rfind(pair)
        if '"vi(L[(ic))w(L[(ic))"' not in saved or at < 0:
            return ["forged: the frames are not there"]
        for name, new in (("rank", saved.replace("w(L[(ic))", "w(L(ic))")),
                          ("size", saved[:at] + pair.replace("right=1", "right=2", 1) + saved[at + len(pair):])):
            (folder / "f.sir").write_text(new, encoding="utf-8")
            done = subprocess.run([options.kirimasim, "--load-sir=f.sir"], cwd=folder,
                                  capture_output=True, text=True, check=False)
            if done.returncode != 2 or "invalid DPI fixed array frame" not in done.stderr:
                bad.append(f"forged {name}: {done.returncode} {done.stderr[:300]}")
        # Vectors of any width, and frames that a formal cannot have.
        (folder / "values.sv").write_text('''module top;
  export "DPI-C" function g;
  import "DPI-C" context function void f(input bit [7:0] a[2], inout int b, input bit [6:0] c);
  function automatic void g(input logic [8:0] x); endfunction
  bit [7:0] a[2]; int b;
  initial f(a, b, 7'd1);
endmodule
''', encoding="utf-8")
        saved = subprocess.run([options.kirimasim, "--dump-sir=1", "values.sv"], cwd=folder,
                               capture_output=True, text=True, check=True).stdout
        whole = '"vrBmiiB"'
        for old, new, message in (
                (whole, '"vrPmiiB"', "invalid DPI argument signature"),
                (whole, '"vrBmiiP"', "invalid DPI argument signature"),
                (whole, '"vrBuiiB"', "invalid DPI fixed array frame"),
                (whole, '"vrBMiiB"', "invalid DPI open array frame"),
                (whole, '"vIQmiiB"', "invalid DPI open array frame"),
                (whole, '"vIPmiiB"', "unresolved DPI-C function 'f'"),
                ("readonly=false", "readonly=true", "invalid DPI output or inout frame"),
                ('dpiSignature="viL"', 'dpiSignature="viQ"', "invalid or conflicting scoped DPI export"),
                ('dpiSignature="viL"', 'dpiSignature="vIL"', "invalid or conflicting scoped DPI export")):
            (folder / "f.sir").write_text(saved.replace(old, new), encoding="utf-8")
            done = subprocess.run([options.kirimasim, "--load-sir=f.sir"], cwd=folder,
                                  capture_output=True, text=True, check=False)
            if old not in saved or done.returncode != 2 or message not in done.stderr:
                bad.append(f"forged {new}: {done.returncode} {done.stderr[:300]}")
        for one, other in (("int a[2];", "int a[3];"), ("bit [4:0] a;", "bit [5:0] a;"),
                           ("struct { byte b[2]; } a[2];", "struct { byte b[1]; } a[2];")):
            two = "".join(f'''module m{k}; typedef struct {{ {members} }} t; t x;
  import "DPI-C" function void f{k}(input t x);
  initial f{k}(x);
endmodule
''' for k, members in enumerate((one, other)))
            (folder / "two.sv").write_text(two, encoding="utf-8")
            saved = subprocess.run([options.kirimasim, "--dump-sir=1", "two.sv"], cwd=folder,
                                   capture_output=True, text=True, check=True).stdout
            (folder / "f.sir").write_text(saved.replace('text="f1"', 'text="f0"'), encoding="utf-8")
            done = subprocess.run([options.kirimasim, "--load-sir=f.sir"], cwd=folder,
                                  capture_output=True, text=True, check=False)
            if done.returncode != 2 or "conflicting DPI signatures" not in done.stderr:
                bad.append(f"forged {one} {other}: {done.returncode} {done.stderr[:300]}")
    return bad


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--include", required=True)
    parser.add_argument("--cc", default="cc")
    parser.add_argument("--seeds", type=int, default=4)
    parser.add_argument("--first-seed", type=int, default=0)
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--only", default="")
    options = parser.parse_args()
    options.kirimasim = str(Path(options.kirimasim).resolve())
    options.include = str(Path(options.include).resolve())
    cases = []
    for shape, seed in itertools.product(SHAPES, range(options.first_seed, options.first_seed + options.seeds)):
        case = Case(random.Random(f"{shape} {seed}"), shape)
        cases.append((f"{shape} {seed}", *program(case), 0))
    cases = [case for case in cases + FIXED if options.only in case[0]]
    with ThreadPoolExecutor(options.jobs) as pool:
        bad = [line for found in pool.map(lambda case: judge(options, *case), cases) for line in found]
    if not options.only:
        bad += forged(options)
    print("\n".join(bad + [f"{len(cases)} cases, {len(bad)} failed"]))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
