#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of randsequence and shuffle of TEST_SUITE.md
("P16 M7 matrix") in tests/suite/proc/.

  tools/gen_randsequence_matrix.py           # writes the files
  tools/gen_randsequence_matrix.py --check   # exit 1 if a file differs

The rules (18.17, 7.12.2, SYSTEM_TASKS.md 13.3) are written a second time
here, as a walk over the tree of a grammar with a SplitMix64 of its own
(Model). The simulator makes jumps and calls from the same grammars.

randsequence_<group>_<place>. Each group of grammars (GROUPS) in each kind of
procedure (PLACES). A line gives the trace of one run with one seed, the
weights evaluated, the variables, the time taken, and the next random number,
which shows how many numbers the statement drew.

randsequence_types. A production that generates itself and uses a variable of
the enclosing task, for each kind of type, and the same types as arguments.

randsequence_join_counts. How often rand join gives each order, over many
seeds and for several biases. The generator also compares the counts with the
probabilities of SYSTEM_TASKS.md 13.3, worked out by hand (TABLE).

randsequence_around. What is around a statement: an always_comb procedure
that a production reads for and ends, a function's result, a final procedure,
and instances with parameters.

randsequence_refused_*. The values that are not allowed, at run time.

shuffle_matrix. shuffle on each kind of array, element and size.

A person checks the expected outputs once for all the tests made from them
(TEST_SUITE.md, "Sampling by people").
"""

from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1
SEEDS = 6
MASK = (1 << 64) - 1


class Rng:
    """SplitMix64 (SYSTEM_TASKS.md 13.1), after void'($urandom(seed))."""

    def __init__(self, seed):
        self.state = seed & 0xffffffff
        self.urandom()

    def urandom(self):
        self.state = (self.state + 0x9e3779b97f4a7c15) & MASK
        z = self.state
        z = ((z ^ (z >> 30)) * 0xbf58476d1ce4e5b9) & MASK
        z = ((z ^ (z >> 27)) * 0x94d049bb133111eb) & MASK
        return (z ^ (z >> 31)) >> 32

    def upto(self, last):
        """$urandom_range(last)."""
        return (self.urandom() * (last + 1)) >> 32


# The grammar: its text (sv) and its meaning (Model, ev, run).

class Break(Exception):
    pass


class Continue(Exception):
    pass


class Return(Exception):
    pass


class Cell:
    def __init__(self, v):
        self.v = v


class Env:
    def __init__(self, outer, cells=None):
        self.outer, self.cells = outer, cells if cells is not None else {}

    def find(self, name):
        e = self
        while name not in e.cells:
            e = e.outer
        return e.cells[name]


DEFAULT = {"int": 0, "byte": 0, "string": "", "real": 0.0}


def fit(type_, v):
    if type_ == "byte":
        return ((int(v) + 128) & 255) - 128
    return int(v) if type_ == "int" else v


class X:
    """An expression: its text and a function of the model and the names."""

    def __init__(self, sv, ev, fmt="%0d"):
        self.sv, self.ev, self.fmt = sv, ev, fmt


def num(n):
    return X(str(n), lambda m, e: n)


def var(name, fmt="%0d"):
    return X(name, lambda m, e: e.find(name).v, fmt)


def element(name, i, fmt="%0d"):
    return X(f"{name}[{i}]", lambda m, e: e.find(name).v[i], fmt)


def op(a, o, b):
    f = {"+": lambda p, q: p + q, "-": lambda p, q: p - q, "*": lambda p, q: p * q,
         "<": lambda p, q: int(p < q), ">": lambda p, q: int(p > q), "==": lambda p, q: int(p == q),
         "/": lambda p, q: p / q, "%": lambda p, q: p % q}[o]
    a, b = expr(a), expr(b)
    return X(f"{a.sv} {o} {b.sv}", lambda m, e: f(a.ev(m, e), b.ev(m, e)), a.fmt)


def expr(v):
    return v if isinstance(v, X) else var(v) if isinstance(v, str) else num(v)


def counted(v):
    """A weight whose evaluation shows in the list of evaluations."""
    v = expr(v)

    def ev(m, e):
        n = v.ev(m, e)
        m.order += str(n)
        return n
    return X(f"shared::w({v.sv})", ev)


TIME = X("$time - t0", lambda m, e: m.now)
UNKNOWN = X("u", lambda m, e: 0)  # a variable of x bits, as a weight or a count


# Statements: (text, meaning).

def log(*parts):
    parts = [p if isinstance(p, X) else X(f'"{p}"', lambda m, e, p=p: p, None) for p in parts]
    text = ", ".join(p.sv if p.fmt is None else f'$sformatf("{p.fmt}", {p.sv})' for p in parts)

    def run(m, e):
        for p in parts:
            v = p.ev(m, e)
            e.find("log").v += f"{v:.2f}" if p.fmt == "%0.2f" else str(v)
    return f"log = {{log, {text}}};", run


def let(name, v):
    v = expr(v)

    def run(m, e):
        e.find(name).v = v.ev(m, e)
    return f"{name} = {v.sv};", run


def local(type_, name, v, static=False):
    v = expr(v)

    def run(m, e):
        if static:
            e.cells[name] = m.statics.setdefault((m.cell, name), Cell(v.ev(m, e)))
        else:
            e.cells[name] = Cell(fit(type_, v.ev(m, e)))
    return (f"static {type_} {name} = {v.sv};" if static else f"{type_} {name} = {v.sv};"), run


def when(c, *body):
    c = expr(c)

    def run(m, e):
        if c.ev(m, e):
            m.block(body, e)
    return f"if ({c.sv}) begin {' '.join(t for t, _ in body)} end", run


def loop(name, n, *body):
    def run(m, e):
        for i in range(n):
            try:
                m.block(body, Env(e, {name: Cell(i)}))
            except Continue:
                continue
            except Break:
                break
    return (f"for (int {name} = 0; {name} < {n}; {name}++) begin "
            f"{' '.join(t for t, _ in body)} end"), run


def leave(kind):
    def run(m, e):
        raise kind
    return f"{kind.__name__.lower()};", run


BREAK, CONTINUE, RETURN = leave(Break), leave(Continue), leave(Return)


def give(v):
    v = expr(v)

    def run(m, e):
        m.results[-1](v.ev(m, e))
        raise Return
    return f"return {v.sv};", run


def delay(n):
    n = expr(n)

    def run(m, e):
        m.now += n.ev(m, e)
    return f"#({n.sv});", run


def nested(grammar):
    return grammar.sv(), lambda m, e: m.statement(grammar, e)


def raw(text, run):
    return text, run


class Use:
    """A production named in a rule, with its arguments."""

    def __init__(self, name, *args, **named):
        self.name = name
        self.args = [expr(a) if a is not None else None for a in args]
        self.named = {k: expr(v) for k, v in named.items()}

    def sv(self):
        parts = [a.sv if a is not None else "" for a in self.args]
        parts += [f".{k}({v.sv})" for k, v in self.named.items()]
        return self.name + (f"({', '.join(parts)})" if parts else "")

    def uses(self):
        return [self]


def item(v):
    return Use(v) if isinstance(v, str) else v


class Code:
    def __init__(self, *body):
        self.body = body

    def sv(self):
        return "{ " + (" ".join(t for t, _ in self.body) or ";") + " }"

    def uses(self):
        return []


class If:
    def __init__(self, c, yes, no=None):
        self.c, self.yes, self.no = expr(c), item(yes), item(no) if no else None

    def sv(self):
        return f"if ({self.c.sv}) {self.yes.sv()}" + (f" else {self.no.sv()}" if self.no else "")

    def uses(self):
        return [self.yes] + ([self.no] if self.no else [])


class Case:
    """arms: (values, item), with None as the values of the default."""

    def __init__(self, v, *arms):
        self.v = expr(v)
        self.arms = [(None if vs is None else [expr(a) for a in vs], item(i)) for vs, i in arms]

    def sv(self):
        arms = [("default" if vs is None else ", ".join(a.sv for a in vs)) + f": {i.sv()};"
                for vs, i in self.arms]
        return f"case ({self.v.sv}) {' '.join(arms)} endcase"

    def uses(self):
        return [i for _, i in self.arms]


class Repeat:
    def __init__(self, n, what):
        self.n, self.what = expr(n), item(what)

    def sv(self):
        return f"repeat ({self.n.sv}) {self.what.sv()}"

    def uses(self):
        return [self.what]


class Rule:
    """join: False, True without a bias, or the bias. tail: the code after the weight."""

    def __init__(self, *items, w=None, join=False, tail=None):
        self.items = [item(i) for i in items]
        self.w = expr(w) if w is not None else None
        self.join = join if isinstance(join, (bool, X)) else X(repr(join), lambda m, e: join)
        self.tail = tail

    def sv(self):
        bias = f" ({self.join.sv})" if isinstance(self.join, X) else ""
        text = (f"rand join{bias} " if self.join else "") + " ".join(i.sv() for i in self.items)
        if self.w is not None:
            text += f" := ({self.w.sv})" + (f" {self.tail.sv()}" if self.tail else "")
        return text

    def uses(self):
        return [u for i in self.items for u in i.uses()]


class Production:
    """formals: (direction, type, name, default or None)."""

    def __init__(self, name, *rules, formals=(), gives=None):
        self.name, self.formals, self.gives = name, formals, gives
        self.rules = [r if isinstance(r, Rule) else Rule(*(r if isinstance(r, tuple) else (r,)))
                      for r in rules]

    def sv(self):
        formals = [f"{d} {t} {n}" + (f" = {v}" if v is not None else "")
                   for d, t, n, v in self.formals]
        return ((f"{self.gives} " if self.gives else "") + self.name +
                (f"({', '.join(formals)})" if formals else "") + " : " +
                " | ".join(r.sv() for r in self.rules) + ";")


class Grammar:
    def __init__(self, *productions, start=None):
        self.productions = productions
        self.start = start

    def sv(self):
        return (f"randsequence({self.start or ''}) " + " ".join(p.sv() for p in self.productions) +
                " endsequence")


class Scope:
    """A statement being run: its productions, and the names around it."""

    def __init__(self, grammar, env, outer):
        self.rows = {p.name: p for p in grammar.productions}
        self.env, self.outer = env, outer

    def find(self, name):
        s = self
        while name not in s.rows:
            s = s.outer
        return s.rows[name], s


class Model:
    def __init__(self, seed, cell=None, statics=None):
        self.rng = Rng(seed)
        self.now = 0
        self.order = ""
        self.results = []   # where the value of each production goes
        self.scopes = []    # the scopes that code blocks stand in
        self.cell, self.statics = cell, statics if statics is not None else {}

    def block(self, body, env):
        inner = Env(env)
        for _, run in body:
            run(self, inner)

    def statement(self, grammar, env):
        scope = Scope(grammar, env, self.scopes[-1] if self.scopes else None)
        first = scope.rows[grammar.start] if grammar.start else grammar.productions[0]
        try:
            self.production(first, scope, [], {}, env, lambda v: None)
        except Break:
            pass

    def bind(self, p, args, named, env):
        """The names of the arguments, and what to do with them at the end."""
        cells, after = {}, []
        for i, (direction, type_, name, default) in enumerate(p.formals):
            actual = named.get(name, args[i] if i < len(args) else None)
            if direction in ("ref", "const ref"):
                cells[name] = env.find(actual.sv)
                continue
            cells[name] = Cell(DEFAULT[type_])
            if direction in ("input", "inout"):
                cells[name].v = fit(type_, default if actual is None else actual.ev(self, env))
            if direction in ("output", "inout"):
                after.append((env.find(actual.sv), cells[name]))
        return cells, after

    def production(self, p, scope, args, named, env, result):
        cells, after = self.bind(p, args, named, env)
        inner = Env(scope.env, cells)
        rule = self.choose(p, inner)
        self.results.append(lambda v: result(fit(p.gives, v)))
        try:
            if rule is not None:
                self.rule(rule, scope, inner)
        except Return:
            pass
        finally:
            self.results.pop()
        for outer, mine in after:
            outer.v = mine.v

    def choose(self, p, env):
        if len(p.rules) == 1:
            return p.rules[0]
        sums, total = [], 0
        for r in p.rules:
            total += 1 if r.w is None else r.w.ev(self, env)
            sums.append(total)
        if total == 0:
            return None
        n = self.rng.upto(total - 1)
        return next(r for r, s in zip(p.rules, sums) if n < s)

    def values(self, rule, scope, env):
        """The names that hold the values of the productions of a rule, and
        for each use the function that stores its value."""
        cells, store = {}, {}
        for u in rule.uses():
            p, _ = scope.find(u.name)
            if p.gives is None:
                store[id(u)] = lambda v: None
                continue
            same = [w for w in rule.uses() if w.name == u.name]
            if len(same) == 1:
                cell = cells[u.name] = Cell(DEFAULT[p.gives])

                def put(v, cell=cell):
                    cell.v = v
            else:
                cell = cells.setdefault(u.name, Cell([None] + [DEFAULT[p.gives]] * len(same)))

                def put(v, cell=cell, at=1 + same.index(u)):
                    cell.v[at] = v
            store[id(u)] = put
        return Env(env, cells), store

    def rule(self, rule, scope, env):
        env, store = self.values(rule, scope, env)
        if rule.join:
            self.interleave(rule, scope, env, store)
        else:
            for i in rule.items:
                self.item(i, scope, env, store)
        if rule.tail:
            self.code(rule.tail, scope, env)

    def code(self, c, scope, env):
        self.scopes.append(scope)
        try:
            self.block(c.body, env)
        finally:
            self.scopes.pop()

    def item(self, i, scope, env, store):
        if isinstance(i, Code):
            self.code(i, scope, env)
        elif isinstance(i, Use):
            p, where = scope.find(i.name)
            self.production(p, where, i.args, i.named, env, store[id(i)])
        elif isinstance(i, If):
            chosen = i.yes if i.c.ev(self, env) else i.no
            if chosen:
                self.item(chosen, scope, env, store)
        elif isinstance(i, Repeat):
            for _ in range(i.n.ev(self, env)):
                self.item(i.what, scope, env, store)
        else:
            v = i.v.ev(self, env)
            chosen = next((w for vs, w in i.arms if vs and v in [a.ev(self, env) for a in vs]),
                          next((w for vs, w in i.arms if vs is None), None))
            if chosen:
                self.item(chosen, scope, env, store)

    def interleave(self, rule, scope, env, store):
        bias = rule.join.ev(self, env) if isinstance(rule.join, X) else 0.5
        strands = []
        for u in rule.items:
            p, where = scope.find(u.name)
            cells, after = self.bind(p, u.args, u.named, env)
            inner = Env(where.env, cells)
            chosen = self.choose(p, inner)
            steps, names = [], (inner, {})
            if chosen is not None:
                if chosen.join:
                    steps = [None]
                else:
                    names = self.values(chosen, where, inner)
                    for i in chosen.items:
                        if steps and (isinstance(i, Code) or
                                      all(isinstance(s, Code) for s in steps[-1])):
                            steps[-1].append(i)
                        else:
                            steps.append([i])
            put = store[id(u)]
            strands.append({"p": p, "rule": chosen, "scope": where, "steps": steps, "after": after,
                            "env": names[0], "store": names[1], "put": put})
            if not steps:
                self.finish(strands[-1])
        while True:
            live = [s for s in strands if s["steps"]]
            if not live:
                return
            s = self.pick(live, bias)
            step = s["steps"].pop(0)
            self.results.append(lambda v, s=s: s["put"](fit(s["p"].gives, v)))
            try:
                if step is None:
                    self.rule(s["rule"], s["scope"], s["env"])
                else:
                    for i in step:
                        self.item(i, s["scope"], s["env"], s["store"])
                    if not s["steps"] and s["rule"].tail:
                        self.code(s["rule"].tail, s["scope"], s["env"])
            except Return:
                s["steps"] = []
            finally:
                self.results.pop()
            if not s["steps"]:
                self.finish(s)

    def finish(self, s):
        for outer, mine in s["after"]:
            outer.v = mine.v

    def pick(self, live, bias):
        lengths = [len(s["steps"]) for s in live]
        best = min(lengths) if bias < 0.5 else max(lengths)
        group = [s for s, n in zip(live, lengths) if n == best]
        if bias != 0.5 and len(group) != len(live):
            if bias in (0.0, 1.0):
                live = group
            elif self.rng.urandom() < math.floor(abs(2 * bias - 1) * 4294967296.0):
                live = group
        return live[self.rng.upto(len(live) - 1)] if len(live) > 1 else live[0]


# The grammars. x and y start as seed % 4 and seed % 3, z as 0, u as x bits.

def prod(name, *rules, **more):
    return Production(name, *rules, **more)


def say(name, *more):
    """A production that logs its name."""
    return prod(name, Code(log(name), *more))


A, B, C, D = say("a"), say("b"), say("c"), say("d")
TIMES2 = op("z", "+", 1)

ITEMS = {
    "sequence": Grammar(prod("main", ("a", Code(log("-")), "b", "a", Code(log("."))), ), A, B),
    "empty": Grammar(prod("main", (Code(), "a", Code())), A),
    "start": Grammar(A, prod("main", ("b", "b")), B, start="main"),
    "if_else": Grammar(prod("main", (If(op("x", ">", 1), "a", "b"), If(op("y", "==", 0), "b", "a"))),
                       A, B),
    "if_only": Grammar(prod("main", (If(op("x", "==", 1), "a"), "b")), A, B),
    "case_default": Grammar(prod("main", Case("x", ([0, 3], "a"), (None, "c"), (["y"], "b"))),
                            A, B, C),
    "case_no_default": Grammar(prod("main", (Case(op("x", "+", "y"), ([1, 4], "a"), ([2], "b")),
                                             "c")), A, B, C),
    "repeat": Grammar(prod("main", (Repeat(0, "a"), Repeat(1, "b"), Repeat("x", "a"),
                                    Repeat(op("x", "*", 2), "c"), Repeat(UNKNOWN, "b"))), A, B, C),
    "in_items": Grammar(prod("main", (Repeat(2, "p"), If("y", "p", "q"))),
                        prod("p", (Case("y", ([1], "q"), (None, "a")), Repeat("y", "b"))),
                        prod("q", "a", "b", "c"), A, B, C),
    "shared": Grammar(prod("main", ("p", "q", "p")), prod("p", ("c", "c"), "a"),
                      prod("q", "c", "p"), A, C),
    "break_deep": Grammar(prod("main", ("p", "d")), prod("p", (Repeat(4, "q"), "b")),
                          prod("q", Code(let("z", TIMES2), log("q"),
                                         when(op("z", ">", "x"), BREAK), log("."))), B, D),
    "break_shared": Grammar(prod("main", ("q", "a", "q", "a", "q")),
                            prod("q", (Code(let("z", TIMES2), when(op("z", ">", "y"), BREAK),
                                            log("q")), "b")), A, B),
    "break_loop": Grammar(prod("main", (Code(loop("i", 4, when(op("i", "==", 1), CONTINUE),
                                                  when(op("i", ">", "x"), BREAK), log(var("i")))),
                                        "a")), A),
    "return": Grammar(prod("main", ("p", "q", "p")),
                      prod("p", (Code(log("p"), when(op("x", "<", 2), RETURN), log("P")), "a")),
                      prod("q", (Code(loop("i", 3, log(var("i")), when(op("i", "==", "y"),
                                                                       RETURN))), "b")), A, B),
    "return_choice": Grammar(prod("main", (Repeat(3, "p"), "b")),
                             prod("p", ("a", Code(RETURN), "c"), ("c", Code(log("r"))),
                                  Code(when(op("x", ">", 0), RETURN), log("n"))), A, B, C),
    "nested": Grammar(
        prod("main", ("p", "a", "p")),
        prod("p", Code(log("<"), nested(Grammar(prod("in", ("c", "a", Code(when("y", BREAK)), "c")),
                                                say("c", log("i")))), log(">"))), A),
    "nested_choice": Grammar(
        prod("main", ("p", "a", "p")),
        prod("p", Code(nested(Grammar(prod("in", "a", "c", ("b", "a")), C)), log("|"))), A, B),
    "in_loop": Grammar(prod("main", Code(loop("i", 3, when(op("i", "==", "y"), CONTINUE), nested(
        Grammar(prod("in", "a", "b", Code(BREAK)))), log(var("i"))))), A, B),
    "static_local": Grammar(prod("main", ("p", "p")),
                            prod("p", Code(local("int", "n", 0, static=True), local("int", "k", 5),
                                           let("n", op("n", "+", 1)), let("k", op("k", "+", "n")),
                                           log(var("n"), ":", var("k"), " ")))),
}

WEIGHTS = {
    "none": Grammar(prod("main", (Repeat(4, "p"),)), prod("p", "a", "b", "c"), A, B, C),
    "constant": Grammar(prod("main", (Repeat(6, "p"),)),
                        prod("p", Rule("a", w=1), Rule("b", w=0), Rule("c", w=3)), A, B, C),
    "sum_zero": Grammar(prod("main", ("p", "a")), prod("p", Rule("b", w=0), Rule("c", w=0)),
                        A, B, C),
    "one_rule": Grammar(prod("main", ("p", "a")), prod("p", Rule("b", w=counted("x"))), A, B),
    "run_time": Grammar(prod("main", (Repeat(4, "p"), "c")),
                        prod("p", Rule("a", w="x"), Rule("b", w="y")), A, B, C),
    "evaluated": Grammar(prod("main", ("p", "p")),
                         prod("p", Rule("a", w=counted("x")), "b", Rule("c", w=counted("y")),
                              Rule("d", w=2)), A, B, C, D),
    "changing": Grammar(prod("main", (Repeat(5, "p"),)),
                        prod("p", Rule("a", w="z"), Rule(("b"), w=op(3, "-", "z"))),
                        say("a", when(op("z", ">", 0), let("z", op("z", "-", 1)))),
                        say("b", let("z", TIMES2))),
    "unknown": Grammar(prod("main", (Repeat(3, "p"),)),
                       prod("p", Rule("a", w=UNKNOWN), Rule("b", w=2), Rule("c", w="x")), A, B, C),
    "full_width": Grammar(prod("main", (Repeat(4, "p"),)),
                          prod("p", Rule("a", w=X("32'h80000000", lambda m, e: 0x80000000)),
                               Rule("b", w=X("32'h7ffffffe", lambda m, e: 0x7ffffffe)), "c"),
                          A, B, C),
    "full_width_run_time": Grammar(
        prod("main", (Repeat(4, "p"),)),
        prod("p", Rule("a", w=X("32'h7ffffffc + x", lambda m, e: 0x7ffffffc + e.find("x").v)),
             Rule("b", w=X("32'h80000000", lambda m, e: 0x80000000))), A, B),
    "tail": Grammar(prod("main", (Repeat(3, "p"),)),
                    prod("p", Rule("a", w=1, tail=Code(log("1"))),
                         Rule("b", w=2, tail=Code(when("x", RETURN), log("2")))), A, B),
}

ADD = prod("add", Code(give(op("p", "+", "q"))), gives="int",
           formals=(("input", "int", "p", None), ("input", "int", "q", 10)))
VALUES = {
    "input": Grammar(prod("main", (Use("p", "x"), Use("p", op("x", "+", 1), 7), Use("p", q=3, p="y"))),
                     prod("p", Code(log("(", var("p"), ",", var("q"), ")"), let("p", 0)),
                          formals=(("input", "int", "p", None), ("input", "int", "q", 10)))),
    "once": Grammar(prod("main", (Use("p", op("x", "*", 2), "y"), "a")),
                    prod("p", (Code(let("q", op("q", "+", "p"))), Use("r", "q"), Code(log(var("p")))),
                         formals=(("input", "int", "p", None), ("input", "int", "q", None))),
                    prod("r", Code(log("[", var("q"), "]")), formals=(("input", "byte", "q", None),)),
                    A),
    "output": Grammar(prod("main", (Use("p", "x", "y"), Use("p", "z", "x"))),
                      prod("p", (Code(let("p", op("q", "+", 5))), Use("r", "q"), Code(log(var("q")))),
                           formals=(("output", "int", "p", None), ("inout", "int", "q", None))),
                      prod("r", (Code(let("q", op("q", "*", 2)), when(op("q", ">", 6), RETURN)), "a"),
                           formals=(("inout", "int", "q", None),)), A),
    "ref": Grammar(prod("main", (Use("p", "x"), Use("p", "z"))),
                   prod("p", (Code(let("r", op("r", "+", 1)), log(var("x"), var("z"))), Use("q", "r")),
                        formals=(("ref", "int", "r", None),)),
                   prod("q", Code(let("z", op("z", "+", 10)), log(var("s"))),
                        formals=(("const ref", "int", "s", None),))),
    "result": Grammar(prod("main", (Use("add", "x"), Code(log(var("add"))), "p")),
                      prod("p", (Use("add", 1, 2), Use("add", "y"), Use("add", 5),
                                 Code(log(" ", element("add", 1), " ", element("add", 2), " ",
                                          element("add", 3))))), ADD),
    "not_taken": Grammar(prod("main", (Repeat(2, "p"),)),
                         prod("p", (If(op("z", "==", 0), Use("add", "x")),
                                    Code(log(var("add"), " "), let("z", TIMES2)))), ADD),
    "arms": Grammar(prod("main", (Case("x", ([0], Use("add", 1)), (None, Use("add", 2)),
                                       ([2], Use("add", 3))),
                                  Code(log(element("add", 1), " ", element("add", 2), " ",
                                           element("add", 3))))), ADD),
    "repeated": Grammar(prod("main", (Repeat("x", "p"), Code(log(var("p"))))),
                        prod("p", Code(let("z", TIMES2), give(op("z", "*", 3))), gives="int")),
    "no_return": Grammar(prod("main", ("p", "p", Code(log(element("p", 1), element("p", 2))))),
                         prod("p", Code(let("z", TIMES2), when(op("z", "==", "y"), give(7)),
                                        log(".")), gives="int")),
    "types": Grammar(
        prod("main", ("s", "r", "b", Code(log(var("s", "%s"), " ", var("r", "%0.2f"), " ", var("b"))))),
        prod("s", Code(give(X('{log, "!"}', lambda m, e: e.find("log").v + "!"))),
             Code(give(X('"other"', lambda m, e: "other"))), gives="string"),
        prod("r", Code(give(X("x / 4.0", lambda m, e: e.find("x").v / 4.0))), gives="real"),
        prod("b", Code(give(op("x", "+", 300))), gives="byte")),
    "start": Grammar(prod("main", (Code(log(var("k"))), Use("add", "k"), Code(log("=", var("add")),
                                                                              give("add"))),
                          gives="int", formals=(("input", "int", "k", 4),)), ADD),
    "chained": Grammar(prod("main", ("p", Code(log(var("p"))))),
                       prod("p", ("q", "q", Code(give(op(element("q", 1), "*", element("q", 2))))),
                            gives="int"),
                       prod("q", (Use("add", "x"), Code(give(op("add", "-", 8)))), Code(give(3)),
                            gives="int"), ADD),
    "break": Grammar(prod("main", (Use("p", "x"), "a")),
                     prod("p", (Code(let("z", "n"), when(op("n", "==", 3), BREAK)), "a"),
                          formals=(("input", "int", "n", None),)), A),
    "nested_scope": Grammar(
        prod("main", (Use("p", 2), Use("p", "x"))),
        prod("p", Code(nested(Grammar(prod("in", (Use("q", op("n", "+", 1)), Use("q", "n"))),
                                      prod("q", Code(log(var("n"), var("k"), " "), let("n", "k")),
                                           formals=(("input", "int", "k", None),)))),
                       log(var("n"), ";")), formals=(("input", "int", "n", None),))),
}

DOWN = (("input", "int", "n", None),)
RECURSION = {
    "direct": Grammar(prod("main", ("p", "a")),
                      prod("p", (Code(let("z", TIMES2), log("<")), If(op("z", "<", op("x", "+", 2)),
                                                                     "p"), Code(log(">")))), A),
    "mutual": Grammar(prod("main", (Use("p", op("x", "+", "y")), Use("q", 2))),
                      prod("p", (Code(log("p", var("n"))), If("n", Use("q", op("n", "-", 1)))),
                           formals=DOWN),
                      prod("q", (Code(log("q", var("n"))), If("n", Use("p", op("n", "-", 1)), "a")),
                           formals=DOWN), A),
    "value": Grammar(prod("main", (Use("f", op("x", "+", 2)), Code(log(var("f"))))),
                     prod("f", Rule(If(op("n", ">", 1), Use("f", op("n", "-", 1))),
                                    Code(when(op("n", "<", 2), give(1)), give(op("f", "*", "n"))))
                          , gives="int", formals=DOWN)),
    "break": Grammar(prod("main", (Use("p", 5), "a")),
                     prod("p", (Code(log(var("n")), when(op("n", "==", "x"), BREAK)),
                                If(op("n", ">", 0), Use("p", op("n", "-", 1))), Code(log(")"))),
                          formals=DOWN), A),
    "return": Grammar(prod("main", (Use("p", 4), "a")),
                      prod("p", (Code(log(var("n")), when(op("n", "==", "y"), RETURN)),
                                 If(op("n", ">", 0), Use("p", op("n", "-", 1))), Code(log(")"))),
                           formals=DOWN), A),
    "random": Grammar(prod("main", ("e", Code(log(";")), "e")),
                      prod("e", Rule("t", w=3), Rule("t", Code(log("+")), "e", w=2)),
                      prod("t", Rule("a", w=3), Rule("b", w=3), Rule(Code(log("(")), "e", Code(log(")")),
                                                                     w=1)), A, B),
    "locals": Grammar(prod("main", ("p", "p")),
                      prod("p", Code(local("int", "k", "z"), let("z", TIMES2), when(
                          op("z", "<", op("x", "+", 3)), nested(Grammar(prod("in", "p")))),
                          log(var("k"), " ")))),
    "outputs": Grammar(prod("main", (Use("p", 3, "x", "z"),)),
                       prod("p", (Code(let("t", op("t", "+", "n"))), If(op("n", ">", 1), Use(
                           "p", op("n", "-", 1), "o", "t")), Code(log(var("o"), ",", var("t"), " "),
                                                                  let("o", op("o", "+", "n")))),
                            formals=(("input", "int", "n", None), ("output", "int", "o", None),
                                     ("inout", "int", "t", None)))),
    "ref": Grammar(prod("main", (Use("p", 3, "x"), Use("p", 2, "z"))),
                   prod("p", (Code(let("r", op("r", "+", "n"))), If(op("n", ">", 1), Use(
                       "p", op("n", "-", 1), "r")), Code(log(var("r"), " "))),
                        formals=(("input", "int", "n", None), ("ref", "int", "r", None)))),
    "around": Grammar(
        prod("main", (Use("p", "x"), Use("p", 1))),
        prod("p", Code(local("int", "k", 2), nested(Grammar(
            prod("in", (Use("q", "k"), "a")),
            prod("q", (Code(let("n", op("n", "+", "m")), let("k", op("k", "+", 1))),
                       If("m", Use("q", op("m", "-", 1)))), formals=(("input", "int", "m", None),)))),
                       log(var("n"), ":", var("k"), " ")), formals=DOWN), A),
    "repeat": Grammar(prod("main", (Use("p", 3),)),
                      prod("p", (Code(log(var("n"))), Repeat(op("n", "-", 1), Use("p", op("n", "-", 1)))),
                           Rule(Code(log("_")), w=1), formals=DOWN)),
}


def abc(name, n, *more):
    """A production that has n items, each a production that logs a letter."""
    return [prod(name, tuple(f"{name}{i}" for i in range(1, n + 1)) + more),
            *[prod(f"{name}{i}", Code(log(f"{name}{i}"))) for i in range(1, n + 1)]]


def join(*names, bias=True, tail=None):
    if tail:
        return Rule(*names, join=bias, w=1, tail=tail)
    return Rule(*names, join=bias)


RUN_TIME = X("x / 3.0", lambda m, e: e.find("x").v / 3.0)
HALF = X("y / 2.0", lambda m, e: e.find("y").v / 2.0)
JOIN = {
    "two": Grammar(prod("main", join("a", "b")), *abc("a", 2), *abc("b", 2)),
    "three": Grammar(prod("main", (Repeat(2, "j"),)), prod("j", join("a", "b", "c")), *abc("a", 3),
                     *abc("b", 1), *abc("c", 2)),
    **{f"bias_{str(b).replace('.', '_')}": Grammar(
        prod("main", (Repeat(2, "j"),)), prod("j", join("a", "b", "c", bias=b)), *abc("a", 3),
        *abc("b", 2), *abc("c", 4)) for b in (0.0, 0.25, 0.5, 0.8, 1.0)},
    "bias_integer": Grammar(prod("main", join("a", "b", bias=1)), *abc("a", 3), *abc("b", 2)),
    "bias_run_time": Grammar(prod("main", join("a", "b", "c", bias=RUN_TIME)), *abc("a", 3),
                             *abc("b", 2), *abc("c", 4)),
    "bias_named_run_time": Grammar(prod("main", join("a", "b", bias=HALF)), *abc("a", 3),
                                   *abc("b", 4)),
    "kinds": Grammar(prod("main", join("p", "q", "a", bias=0.25)),
                     prod("p", (Repeat(3, "c"), If("x", "c", "d"), Case("y", ([1], "c"), (None, "d")))),
                     prod("q", ("d", Repeat(0, "c"))), *abc("a", 2), C, D),
    "code": Grammar(prod("main", join("p", "q", "r", bias=0.0)),
                    prod("p", (Code(log("<")), Code(log("<")), "c", Code(log("-")), "c", Code(log(">")))),
                    prod("q", (Code(log("1")), Code(log("2")))),
                    prod("r", Rule("d", "d", "d", w=1, tail=Code(log("]")))), C, D),
    "choice": Grammar(prod("main", join("p", "q", "p")),
                      prod("p", Rule("a", w="x"), Rule("b", "b", w=1), Rule("c", "d", "c", w="y")),
                      prod("q", Rule("a", w="z"), Rule("b", w="z")), A, B, C, D),
    "leave": Grammar(prod("main", (Repeat(2, "j"), "d")), prod("j", join("p", "q")),
                     prod("p", ("a", Code(when(op("x", ">", 1), RETURN)), "a", "a")),
                     prod("q", ("b", Code(let("z", TIMES2), when(op("z", "==", 3), BREAK)), "b")),
                     A, B, D),
    "values": Grammar(prod("main", (join("f", "g", "f", bias=0.0, tail=Code(
        log(" ", element("f", 1), " ", element("f", 2), " ", var("g")))))),
                      prod("f", ("a", Code(let("z", TIMES2)), "a", Code(give("z"))), gives="int"),
                      prod("g", ("h", "b", Code(give(op("h", "+", 100)))), gives="int"),
                      prod("h", Code(let("z", op("z", "+", 5)), give("z")), gives="int"), A, B),
    "arguments": Grammar(prod("main", join(Use("p", "x", "y"), Use("p", 7, "z"))),
                         prod("p", ("a", Code(log(var("n")), let("t", op("t", "+", "n"))), "a",
                                    Code(let("n", op("n", "+", 1)), log(var("n")))),
                              Rule("b", w=2),
                              formals=(("input", "int", "n", None), ("inout", "int", "t", None))),
                         A, B),
    "inside": Grammar(prod("main", join("j", "a", bias=0.25)), prod("j", join("b", "c")),
                      *abc("a", 3), *abc("b", 2), *abc("c", 2)),
    "recursive": Grammar(prod("main", Use("p", 2)),
                         prod("p", join("a", Use("q", "n")), formals=DOWN),
                         prod("q", (Code(log(var("n"))), If("n", Use("p", op("n", "-", 1))), "b"),
                              formals=DOWN), *abc("a", 2), B),
    "shared": Grammar(prod("main", ("j", "b", "j")), prod("j", join("a", "c", bias=1.0)), *abc("a", 2),
                      B, prod("c", ("b", "b", "b"))),
}


WAITS = {
    "delay": Grammar(prod("main", ("a", "p", "a")), prod("p", Code(delay("x"), log(TIME))), A),
    "shared": Grammar(prod("main", ("p", "p", "q")), prod("p", Code(log(TIME), delay(2))),
                      prod("q", "p", ("p", "a")), A),
    "local": Grammar(prod("main", ("p", "p")),
                     prod("p", Code(local("int", "k", op("x", "+", "z")), let("z", TIMES2), delay(3),
                                    log(var("k"), "@", TIME, " ")))),
    "task": Grammar(prod("main", ("p", "a")), prod("p", Code(raw(
        "shared::pause(y + 1);", lambda m, e: delay(op("y", "+", 1))[1](m, e)), log(TIME))), A),
    "recursive": Grammar(prod("main", (Use("p", 3), Code(log("=", TIME)))),
                         prod("p", (Code(log(var("n")), delay("n")), If("n", Use("p", op("n", "-", 1))),
                                    Code(log(TIME, " "), let("z", op("z", "+", "n")))), formals=DOWN)),
    "join": Grammar(prod("main", join("p", "q")),
                    prod("p", (Code(delay(1)), "a", Code(delay(2), log(TIME)), "a", Code(log(TIME)))),
                    prod("q", ("b", Code(delay(5)), "b")), A, B),
    "break": Grammar(prod("main", ("p", "p", "p")),
                     prod("p", Code(let("z", TIMES2), delay(2), when(op("z", ">", "x"), BREAK),
                                    log(TIME, " ")))),
    "nested": Grammar(prod("main", ("p", "a")),
                      prod("p", Code(nested(Grammar(prod("in", ("q", "q")), prod(
                          "q", Code(delay("y"), log(TIME))))), log("|"))), A),
}

GROUPS = {"items": ITEMS, "weights": WEIGHTS, "values": VALUES, "recursion": RECURSION, "join": JOIN,
          "waits": WAITS}
SAYS = {
    "items": "the items of a rule: productions, code blocks, if, case and repeat, with break and "
             "return",
    "weights": "weights: none, constant, zero, computed at run time, and a sum of 32 bits",
    "values": "arguments of each direction and the values that productions return",
    "recursion": "productions that generate themselves",
    "join": "rand join with each bias, kind of item and way to leave",
    "waits": "code blocks that wait",
}


def rows_of(group):
    """The statements that run each grammar with each seed, and the output."""
    body, exp = [], []
    for name, g in GROUPS[group].items():
        body += [f"for (int seed = 1; seed <= {SEEDS}; seed++) begin",
                 "  log = \"\"; shared::order = \"\"; x = seed % 4; y = seed % 3; z = 0; u = 'x;",
                 "  t0 = $time; void'($urandom(seed));",
                 f"  randsequence({g.start or ''})",
                 *[f"    {p.sv()}" for p in g.productions], "  endsequence",
                 f'  $display("{name} %0d: %s/%s %0d %0d %0d %0d %0h", seed, log, shared::order, '
                 "x, y, z, $time - t0, $urandom);", "end"]
        statics = {}
        for seed in range(1, SEEDS + 1):
            m = Model(seed, name, statics)
            env = Env(None, {"log": Cell(""), "x": Cell(seed % 4), "y": Cell(seed % 3),
                             "z": Cell(0)})
            m.statement(g, env)
            x, y, z = (env.find(v).v for v in "xyz")
            exp.append(f"{name} {seed}: {env.find('log').v}/{m.order} {x} {y} {z} {m.now} "
                       f"{m.rng.urandom():x}")
    return body, exp


NAMES = ["string log;", "int x, y, z;", "logic [3:0] u;", "longint t0;"]
SHARED = ["package shared;", "  string order;", "  function automatic int w(int n);",
          '    order = {order, $sformatf("%0d", n)};', "    return n;", "  endfunction",
          "  task automatic pause(int n);", "    #n;", "  endtask", "endpackage"]


def indent(n, rows):
    return [" " * n + r for r in rows]


def place(name, body):
    """The statements in one kind of procedure, with the variables that fit it."""
    own = ["automatic " + n for n in NAMES]
    if name == "module":
        return ["module top;", *indent(2, NAMES), "  initial begin", *indent(4, body), "  end",
                "endmodule"]
    if name == "program":
        return ["program test;", *indent(2, NAMES), "  initial begin", *indent(4, body), "  end",
                "endprogram", "module top;", "  test t();", "endmodule"]
    if name == "class":
        return ["class worker;", *indent(2, NAMES), "  task go();", *indent(4, body), "  endtask",
                "endclass", "module top;", "  initial begin", "    automatic worker o = new;",
                "    o.go();", "  end", "endmodule"]
    if name == "fork":
        return ["module top;", "  initial begin", *indent(4, own), "    fork", "      begin",
                *indent(8, body), "      end", "    join", "  end", "endmodule"]
    kind, end = (("function automatic void", "endfunction") if name == "function" else
                 ("task automatic", "endtask"))
    return ["module top;", f"  {kind} go();", *indent(4, NAMES), *indent(4, body), f"  {end}",
            "  initial go();", "endmodule"]


PLACES = ("module", "class", "task", "function", "program", "fork")


def header(name, text, lrm, extra=()):
    return ["/*", f":name: {name}", f":description: {text}", ":tags: randsequence random",
            ":type: simulation", f":lrm: {lrm}", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_randsequence_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", *extra, "*/",
            "// Generated by tools/gen_randsequence_matrix.py; change the generator, not this file."]


def test(name, text, rows, exp, lrm="1800-2023 18.17", extra=()):
    sv = [*header(name, text, lrm, extra), "`timescale 1ns/1ns", *rows, ""]
    return {f"{name}.sv": "\n".join(sv), f"{name}.expected": "".join(e + "\n" for e in exp)}


# The types that a production can use from around it, or take as arguments:
# the declaration, its first value, what a run with n does, how it prints,
# and what it prints after the runs with 3, 2, 1 and 0.
TYPES = {
    "packed": ("logic [39:0] v;", "v = 1;", "v = v * 3 + n;", '"%0d", v', "183"),
    "real": ("real v;", "v = 0.5;", "v = v + n / 2.0;", '"%0.1f", v', "3.5"),
    "string": ("string v;", 'v = "<";', 'v = {v, $sformatf("%0d", n)};', '"%s", v', "<3210"),
    "fixed_array": ("int v[2:0];", "v = '{1, 2, 3};", "v[n % 3] += n;", '"%p", v', "'{3, 3, 6}"),
    "structure": ("pair v;", "v = '{4, \"s\"};", 'v.i += n; v.s = {v.s, "+"};', '"%0d %s", v.i, v.s',
                  "10 s++++"),
    "structure_array": ("pair v[2];", "v[0] = '{1, \"a\"}; v[1] = '{2, \"b\"};",
                        'v[n % 2].i += n; v[n % 2].s = {v[n % 2].s, "."};',
                        '"%0d%s %0d%s", v[0].i, v[0].s, v[1].i, v[1].s', "3a.. 6b.."),
    "dynamic_array": ("int v[];", "v = new[4];", "v[n] = 10 + n;", '"%p", v', "'{10, 11, 12, 13}"),
    "queue": ("int v[$];", "v = {9};", "v.push_front(n);", '"%p", v', "'{0, 1, 2, 3, 9}"),
    "associative_array": ("int v[string];", 'v["n"] = 0;',
                          'v["n"] += n; v[$sformatf("k%0d", n)] = n;', '"%0d %0d %0d", v["n"], '
                          'v.num(), v["k2"]', "6 5 2"),
    "class_handle": ("box v;", "v = new(0);", "if (n == 1) v = new(v.n + 50); v.n += n;",
                     '"%0d", v.n', "56"),
    "event": ("event v, w;", "v = w;", "if (n == 2) v = null;", '"%0d", v == null', "1"),
    "enumeration": ("color v;", "v = RED;", "v = v.next();", '"%s", v.name()', "BLUE"),
    "structure_queue": ("pair v[$];", "v.delete();", 'v.push_back(\'{n, "q"});',
                        '"%0d %0d %s", v.size(), v[1].i, v[3].s', "4 2 q"),
}


def types():
    tasks, body, exp = [], [], []
    for name, (decl, first, step, show, result) in TYPES.items():
        declared = decl.split(" v", 1)
        formal = f"ref {declared[0]} v" + declared[1].split(",")[0].rstrip(";")
        for form in ("around", "argument", "wait"):
            if form == "around":
                main, p, again = "p(3)", "p(int n)", "p(n - 1)"
            elif form == "argument":
                main, p, again = "p(v, 3)", f"p({formal}, input int n)", "p(v, n - 1)"
            else:
                main, p, again = "p(3)", "p(int n)", "p(n - 1)"
            pause = "#1; " if form == "wait" else ""
            tasks += [f"  task automatic {name}_{form}();", f"    {decl}", f"    {first}",
                      "    randsequence(main)", f"      main : {main};",
                      f"      {p} : {{ {pause}{step} }} if (n > 0) {again};", "    endsequence",
                      f'    $display("{name} {form}: {show[1:]});',
                      "  endtask"]
            body.append(f"    {name}_{form}();")
            exp.append(f"{name} {form}: {result}")
    rows = ["typedef struct { int i; string s; } pair;", "typedef enum { RED, BLUE, GREEN } color;",
            "class box;", "  int n;", "  function new(int n); this.n = n; endfunction", "endclass",
            "module top;", *tasks, "  initial begin", *body, "  end", "endmodule"]
    return test("randsequence_types", "a production that generates itself and changes a variable of "
                "each kind of type, from around the statement and as a ref argument", rows, exp)


# Each order of "rand join a b" with two items each, and its probability.
TABLE = {
    0.0: {"1234": 1 / 2, "3412": 1 / 2},
    0.5: {"1234": 1 / 4, "3412": 1 / 4, "1324": 1 / 8, "1342": 1 / 8, "3124": 1 / 8, "3142": 1 / 8},
    1.0: {"1324": 1 / 4, "1342": 1 / 4, "3124": 1 / 4, "3142": 1 / 4},
}
# Between the named biases: |2b - 1| of the runs of a step keep to the
# shortest or the longest. After the first item one sequence has one item left
# and the other two.
TABLE[0.25] = {k: (0.5 * TABLE[0.0].get(k, 0) + 0.5 * p) for k, p in TABLE[0.5].items()}
TABLE[0.75] = {k: (0.5 * TABLE[1.0].get(k, 0) + 0.5 * p) for k, p in TABLE[0.5].items()}
RUNS = 4000


def join_counts():
    exp = []
    for bias, table in sorted(TABLE.items()):
        g = Grammar(prod("main", join("p", "q", bias=bias)), prod("p", ("a", "b")),
                    prod("q", ("c", "d")),
                    *[prod(n, Code(log(str(i)))) for i, n in enumerate("abcd", 1)])
        counts = {}
        for seed in range(1, RUNS + 1):
            m, env = Model(seed), Env(None, {"log": Cell("")})
            m.statement(g, env)
            counts[env.find("log").v] = counts.get(env.find("log").v, 0) + 1
        for order in sorted(set(counts) | set(table)):
            p = table.get(order, 0)
            # Six standard deviations, so that only a wrong rule is outside.
            if abs(counts.get(order, 0) - RUNS * p) > 6 * math.sqrt(RUNS * p * (1 - p)):
                sys.exit(f"gen_randsequence_matrix: bias {bias}: {order} came {counts.get(order, 0)} "
                         f"times of {RUNS}, against a probability of {p}")
        exp += [f"{bias:.2f} {k}: {v}" for k, v in sorted(counts.items())]
    rows = ["module top;", "  real bias;", "  string log;", "  int count[string];", "  initial begin",
            "    for (int k = 0; k < 5; k++) begin", "      bias = k / 4.0;", "      count.delete();",
            f"      for (int seed = 1; seed <= {RUNS}; seed++) begin", "        log = \"\";",
            "        void'($urandom(seed));", "        randsequence(main)",
            "          main : rand join (bias) p q;", "          p : a b; q : c d;",
            *[f'          {n} : {{ log = {{log, "{i}"}}; }};' for i, n in enumerate("abcd", 1)],
            "        endsequence", "        count[log]++;", "      end",
            "      foreach (count[order]) $display(\"%0.2f %s: %0d\", bias, order, count[order]);",
            "    end", "  end", "endmodule"]
    return test("randsequence_join_counts", f"how often rand join gives each order over {RUNS} "
                "seeds, for five biases", rows, exp)


def around():
    # A process runs its productions, so always_comb is sensitive to what
    # every production that it can generate reads (9.2.2.2.1).
    def chosen(a, b):
        return a + 10 if a == 1 else b

    def until(a, b):
        # r(3) adds b and goes on with r(2), until its argument is a.
        n = a
        for k in (3, 2, 1, 0):
            n += b
            if k == a:
                return n

    rows = ["module shifts #(int W = 4) ();", "  logic [W-1:0] last;", "  int runs;", "  initial begin",
            "    automatic logic [W-1:0] v = '1;", "    randsequence(main)",
            '      main : p(v) { $display("%m %0d %b %0d", W, last, runs); };',
            "      p(logic [W-1:0] q) : { last = q; runs++; } if (q > 3) p(q >> 1);",
            "    endsequence", "  end", "endmodule", "module top;",
            "  logic [1:0] a = 1, b = 2;", "  int n, m;", "  shifts #(3) three ();",
            "  shifts #(9) nine ();", "  shifts four ();", "  always_comb begin", "    n = 0;",
            "    randsequence(main)", "      main : if (a == 1) p else q;",
            "      p : { n = a + 10; };", "      q : r(b);",
            "      r(int k) : { n = k; } if (k > 5) r(k - 1);", "    endsequence", "  end",
            "  always_comb begin : sums", "    m = a;", "    randsequence(main)", "      main : r(3);",
            "      r(int k) : { m += b; if (k == a) disable sums; } r(k - 1);", "    endsequence",
            "  end", "  function automatic int total(int d);", "    randsequence(main)",
            "      main : s(d);", "      s(int k) : { total += k; } if (k > 0) s(k - 1);",
            "    endsequence", "  endfunction", "  initial begin"]
    exp = []
    for width in (3, 9, 4):
        v, runs = (1 << width) - 1, 1
        while v > 3:
            v, runs = v >> 1, runs + 1
        name = {3: "three", 9: "nine", 4: "four"}[width]
        exp.append(f"top.{name} {width} {v:0{width}b} {runs}")
    for a, b in ((1, 2), (2, 2), (2, 3), (1, 3), (3, 3), (3, 1)):
        rows += [f"    #1 a = {a}; b = {b};",
                 '    #1 $display("%0d %0d: %0d %0d", a, b, n, m);']
        exp.append(f"{a} {b}: {chosen(a, b)} {until(a, b)}")
    rows += ['    $display("%0d", total(4));', "  end", "  final", "    randsequence(main)",
             "      main : z(2);", '      z(int k) : { $display("final %0d", k); } if (k > 0) z(k - 1);',
             "    endsequence", "endmodule"]
    exp += [str(sum(range(5))), "final 2", "final 1", "final 0"]
    return test("randsequence_around", "what is around a randsequence: always_comb, a function, a "
                "final procedure and instances with parameters", rows, exp,
                lrm="1800-2023 18.17 9.2.2.2 9.2.3 9.6.2 6.22")


# name -> (the grammar, the line of it that the error names, its text)
REFUSED = {
    "weight": (["main : a := n | b;"], 0, "a randsequence weight is negative"),
    "sum": (["main : a := (32'hffffffff) | b := k;"], 0,
            "the weights of a randsequence production add up to more than 32 bits"),
    "wide": (["main : b | a := w;"], 0,
             "the weights of a randsequence production add up to more than 32 bits"),
    "repeat": (["main : b", "  repeat (n) a;"], 1, "the count of a randsequence repeat is negative"),
    "low": (["main : rand join (n / 4.0) a b;"], 0, "the bias of a rand join is outside 0.0 to 1.0"),
    "high": (["main : rand join (k / 2.0) a b;"], 0, "the bias of a rand join is outside 0.0 to 1.0"),
}


def refused():
    out = {}
    for name, (rules, at, text) in REFUSED.items():
        full = f"randsequence_refused_{name}"
        rows = ["module top;", "  int n = -1, k = 3;", "  bit [39:0] w = 40'h1_0000_0000;",
                "  initial begin", '    $display("before");', "    randsequence(main)",
                *indent(6, [*rules, 'a : { $write("a"); };', 'b : { $write("b"); };']),
                "    endsequence", '    $display("after");', "  end", "endmodule"]
        extra = [f":expected_stderr: @{full}.stderr", ":expected_exit: nonzero"]
        head = len(header(full, "", "", extra))
        exp = ["before"]
        files_ = test(full, f"a value that randsequence does not allow: {name}", rows, exp, extra=extra)
        if name == "repeat":  # b ran before the count was evaluated
            files_[f"{full}.expected"] = "before\nb"
        files_[f"{full}.stderr"] = f"{full}.sv:{head + 1 + 7 + at}: error: {text} [top @ 0ns]\n"
        out |= files_
    return out


# kind -> the declaration of an array of n elements, n as None for any size
ARRAYS = {
    "rising": lambda t, n: f"{t} v[{n}]",
    "falling": lambda t, n: f"{t} v[{n + 1}:2]",
    "dynamic": lambda t, n: f"{t} v[]",
    "queue": lambda t, n: f"{t} v[$]",
}
ELEMENTS = {
    "int": ("int", lambda i: str(10 + i), lambda i: str(10 + i), "%0d", "v[i]"),
    "logic": ("logic [75:0]", lambda i: f"76'h1_{i:x}x00000000_00000000",
              lambda i: f"1{i:x}x0000000000000000", "%h", "v[i]"),
    "real": ("real", lambda i: f"{i}.25", lambda i: f"{i}.25", "%0.2f", "v[i]"),
    "string": ("string", lambda i: f'"s{i}"', lambda i: f"s{i}", "%s", "v[i]"),
    "class": ("shared::box", lambda i: f"shared::make({i})", lambda i: str(i), "%0d", "v[i].n"),
}


def shuffled(rng, values):
    values = list(values)
    for i in range(len(values) - 1, 0, -1):
        j = rng.upto(i)
        values[i], values[j] = values[j], values[i]
    return values


def shuffle():
    body, exp = [], []
    for kind, declare in ARRAYS.items():
        for element_, (type_, literal, shown, fmt, read) in ELEMENTS.items():
            for n in (1, 2, 7) if kind in ("rising", "falling") else (0, 1, 2, 7):
                name = f"{kind} {element_} {n}"
                values = ", ".join(literal(i) for i in range(n))
                size = [f"v = new[{n}];"] if kind == "dynamic" else []
                # The elements are numbered from the left bound or from index 0.
                first = ("'{" if kind in ("rising", "falling") else "{") + values + "}"
                body += ["begin", f"  automatic {declare(type_, n)};", *indent(2, size),
                         f"  v = {first};" if n or kind == "queue" else "  ;",
                         "  for (int seed = 1; seed <= 3; seed++) begin", "    void'($urandom(seed));",
                         "    v.shuffle();", f'    $write("{name}:");',
                         f'    foreach (v[i]) $write(" {fmt}", {read});', '    $display(" %0h", $urandom);',
                         "  end", "end"]
                order = list(range(n))
                for seed in range(1, 4):
                    rng = Rng(seed)
                    order = shuffled(rng, order)
                    exp.append(f"{name}:" + "".join(f" {shown(i)}" for i in order) +
                               f" {rng.urandom():x}")
    # Whole rows change places, and a ref to an element stays at its place.
    body += ["begin", "  automatic int v[3][2] = '{'{1, 2}, '{3, 4}, '{5, 6}};",
             "  void'($urandom(1));", "  v.shuffle();", '  $display("rows: %p", v);',
             "  v[1].shuffle();", '  $display("row: %p", v);', "end",
             "begin", "  automatic int q[$] = {1, 2, 3, 4, 5};", "  void'($urandom(2));",
             "  held(q[0], q);", '  $display("ref: %p", q);', "end"]
    rng = Rng(1)
    rows_ = shuffled(rng, [[1, 2], [3, 4], [5, 6]])
    p = lambda v: "'{" + ", ".join(p(x) if isinstance(x, list) else str(x) for x in v) + "}"
    exp.append("rows: " + p(rows_))
    rows_[1] = shuffled(rng, rows_[1])
    exp.append("row: " + p(rows_))
    exp.append("ref: " + p([100, *shuffled(Rng(2), [1, 2, 3, 4, 5])[1:]]))
    # As a statement in a class, on a property.
    body += ["begin", "  automatic deck d = new;", "  void'($urandom(3));", "  d.mix();",
             '  $display("property: %p", d.cards);', "end"]
    exp.append("property: " + p(shuffled(Rng(3), [1, 2, 3, 4, 5, 6])))
    rows = ["package shared;", "  class box;", "    int n;",
            "    function new(int n); this.n = n; endfunction", "  endclass",
            "  function automatic box make(int n);", "    make = new(n);", "  endfunction",
            "endpackage", "class deck;", "  int cards[$] = {1, 2, 3, 4, 5, 6};",
            "  function void mix();", "    cards.shuffle();", "  endfunction", "endclass", "module top;",
            "  task automatic held(ref int r, ref int q[$]);", "    q.shuffle();", "    r = 100;",
            "  endtask", "  initial begin", *indent(4, body), "  end", "endmodule"]
    return test("shuffle_matrix", "shuffle on each kind of array, element type and size, against "
                "the exchange of SYSTEM_TASKS.md 13.3", rows, exp, lrm="1800-2023 7.12.2 18.14")


def files():
    out = {}
    for group in GROUPS:
        body, exp = rows_of(group)
        for where in PLACES:
            if where == "function" and group == "waits":
                continue
            out |= test(f"randsequence_{group}_{where}", f"randsequence in a {where}: {SAYS[group]}",
                        [*SHARED, *place(where, body)], exp)
    return out | types() | join_counts() | around() | refused() | shuffle()


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT, help="write there instead")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = args.out / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_randsequence_matrix: {name} is out of date; run "
                      "tools/gen_randsequence_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
