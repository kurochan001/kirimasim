# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generated functions (13.4, 13.5): locals, loops, wide values and outputs.

The group `matrix` calls each form of function from each place: combinational
and clocked processes, continuous assignments, loops, processes that run
alone and other functions. The group `random` makes designs whose functions
have random arguments, locals, loops, parts at run-time places and calls of
one another. Every design runs on the VM, natively, with --tier-check and
without level functions, in both state modes, with X and Z among its inputs.
The group `ordinary` holds what decides whether a function is generated.
CODEGEN_SPEC "Functions" gives the rules."""

import argparse
import random
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from run_native_body_tests import Random, tiers

COMMON = """
  typedef struct packed {
    int unsigned rows; logic [3:0][19:0] first; logic [1:0][3:0] at; logic signed [7:0] step; logic [99:0] rest;
  } config_t;
  localparam config_t C = '{3, {20'h1x2z3, 20'habcde, 20'h5a5a5, 20'h0f0f0}, {4'd6, 4'd1}, -8'sd3, {25{4'b1x01}}};
  localparam config_t D = '{0, '1, '0, 8'sd1, {25{4'b0110}}};
  typedef struct packed { config_t first, second; } pair_t;
  localparam pair_t P = '{C, D};
"""

# name: the function, and how it is called with the 64-bit value V and the
# integer N. Each returns at most 64 bits.
FORMS = {
    "narrow": ("function automatic logic [7:0] f(logic [7:0] a, b); return a + b; endfunction", "f({V}[7:0], 8'({N}))"),
    "named result": ("function automatic logic [7:0] f(logic [7:0] a); f = ~a; f[2:1] = a[7:6]; endfunction", "f({V}[7:0])"),
    "result left out": ("function automatic logic [7:0] f(logic [7:0] a); if (a[0]) f = a; endfunction", "f({V}[7:0])"),
    "two-state result left out": ("function automatic bit [7:0] f(logic [7:0] a); if (a[0]) f = a; endfunction", "f({V}[7:0])"),
    "local left out": ("function automatic logic [7:0] f(logic [7:0] a); logic [7:0] t; bit [7:0] u; if (a[0]) t[3:0] = a[7:4]; "
                       "if (a[1]) u[6:2] = a[4:0]; return t ^ u; endfunction", "f({V}[7:0])"),
    "changed argument": ("function automatic logic signed [15:0] f(logic signed [15:0] a, int n); a[n +: 3] = a[2:0]; a = a >>> 1; "
                         "return a; endfunction", "f({V}[15:0], {N})"),
    "loop": ("function automatic int f(logic [31:0] a); int n = 0; for (int i = 0; i < 32; i++) if (a[i]) n++; return n; endfunction",
             "f({V}[31:0])"),
    "return from a loop": ("function automatic logic [5:0] f(logic [63:0] a); for (int i = 0; i < 64; i++) if (a[i]) return 6'(i); "
                           "return '1; endfunction", "f({V})"),
    "break and continue": ("function automatic logic [15:0] f(logic [15:0] a); f = 0; for (int i = 15; i >= 0; i--) begin "
                           "if (a[i] === 1'bx) break; if (!a[i]) continue; f[15 - i] = 1; end endfunction", "f({V}[15:0])"),
    "nested loops": ("function automatic logic [15:0] f(logic [15:0] a); for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) "
                     "f[4 * i + j] = a[4 * j + i]; endfunction", "f({V}[15:0])"),
    "wide argument": ("function automatic logic [7:0] f(logic [130:0] a, int n); return a[n * 3 +: 8] ^ a[130:123]; endfunction",
                      "f({{3'b1x0, {V}, ~{V}}}, {N})"),
    "wide sum": ("function automatic logic [64:0] f(logic [63:0] a, b); return a + b; endfunction", "64'(f({V}, ~{V} + {N}) >> 1)"),
    "changed wide argument": ("function automatic logic [99:0] f(logic [99:0] a, int n); a[n +: 9] = 9'h15x; a[99:80] = a[19:0]; "
                              "return a; endfunction", "64'(f({{36'h9x3, {V}}}, {N}) >> 30)"),
    "wide local": ("function automatic logic [63:0] f(logic [63:0] a, int n); logic [129:0] t; t[n +: 64] = a; t[129:120] = 10'h2a5; "
                   "t[128:60] ^= {69{a[3]}}; return t[100:37]; endfunction", "f({V}, {N})"),
    "wide two-state local": ("function automatic logic [63:0] f(logic [63:0] a, int n); bit [129:0] t; t[n +: 64] = a; "
                             "t[n * 9] = 1; return t[100:37]; endfunction", "f({V}, {N})"),
    "member as bound": ("function automatic logic [19:0] f(config_t c, logic [19:0] a); logic [15:0] hit = 0; "
                        "for (int unsigned k = 0; k < c.rows; k++) hit[k] = c.first[k] == a; return {|hit, 3'(c.step), hit}; endfunction",
                        "{{f(C, {V}[19:0]), f(D, {V}[19:0])}}"),
    "member as place": ("function automatic logic [7:0] f(config_t c, logic [15:0] a, logic n); return a[c.at[n] +: 8] ^ 8'(c.rest); endfunction",
                        "f(C, {V}[15:0], {V}[0])"),
    "constant passed on": ("function automatic logic g(config_t c, logic [19:0] a); for (int unsigned k = 0; k < c.rows; k++) "
                           "if (c.first[k] === a) return 1; return 0; endfunction\n"
                           "  function automatic logic [2:0] f(config_t c, pair_t p, logic [19:0] a); "
                           "return {g(c, a), g(p.first, a), g(p.second, a)}; endfunction", "f(D, P, {{16'h0f0f, {V}[3:0]}})"),
    "changed constant": ("function automatic logic [19:0] f(config_t c, int n); c.first[n % 4] = 20'h77; return c.first[1] ^ c.first[2]; endfunction",
                         "f(C, {N}) ^ {V}[19:0]"),
    "constant and signal": ("function automatic logic [7:0] f(config_t c, int n); return c[n * 5 +: 8]; endfunction",
                            "f({V}[1] ? C : D, {N}) ^ f(C, {N})"),
    "calls in arguments": ("function automatic logic [7:0] g(logic [7:0] a); return {a[3:0], a[7:4]}; endfunction\n"
                           "  function automatic logic [7:0] f(logic [7:0] a, b); return g(a) - g(g(b) ^ a); endfunction",
                           "f(g({V}[7:0]), g({V}[15:8]))"),
    "shifts and order": ("function automatic logic [7:0] f(logic signed [99:0] a, int n); logic signed [99:0] t = a >>> n; "
                         "return {t < a, t[70], |(a << n), ^t, &a, a >= 0, t == a, !t}; endfunction", "f({{{V}[35:0], {V}}}, {N})"),
    "division": ("function automatic logic [63:0] f(logic [99:0] a, logic [3:0] n); logic [99:0] t = a / (n == 0 ? 100'd7 : {48'h0, a[99:48]}); "
                 "return t[63:0] ^ 64'((a % {n, 30'h1}) >> 9) ^ 64'(a % {60'h0, n, 36'h0}); endfunction", "f({{36'h935bd0a71, {V}}}, 4'({N}))"),
    "division with equal words": ("function automatic logic [63:0] f(logic [63:0] a); logic [191:0] t = {64'd2, a, 64'd3} % {64'd1, a, 64'd7}; "
                                  "return t[191:128] ^ t[127:64] ^ t[63:0]; endfunction", "f({V})"),
    "signed division": ("function automatic logic [63:0] f(logic signed [129:0] a, b, logic up); logic signed [129:0] t = up ? {1'b1, 129'b0} : a; "
                        "return 64'(t / b) ^ 64'((t % b) >>> 5) ^ 64'(-t / -129'sd3) ^ 64'(t % 130'sd1099511627776) ^ 64'(a / 130'sd1); endfunction",
                        "f({{{V}[1:0], {V}, ~{V}}}, {V}[2] ? -130'sd1 : $signed({{{V}[40:0], 9'h1}}), &{V}[1:0])"),
    "bit counts": ("function automatic logic [31:0] f(logic [99:0] a, logic b); return {5'($countones(a)), 5'($countbits(a, 'x, 'z)), 7'($countbits(a, b)), "
                   "7'($countbits(a[69:6], '0, b, '1)), $isunknown(a), $onehot(a[99:64]), $onehot0(a[70:60]), $onehot0(a), 4'($countbits(b, 1'bx))}; endfunction",
                   "f({{{V}[35:0], {V}}}, {V}[4])"),
    "code after a return": ("function automatic logic [7:0] f(logic [7:0] a); if (a[7]) return 1; if (a[6]) begin f = 2; return f; end "
                            "f = a; return ~f; endfunction", "f({V}[7:0])"),
}
# Those whose result comes back in locals of the caller.
OUTPUTS = {
    "outputs": ("function automatic void f(output logic [7:0] x, output bit [7:0] y, input logic [15:0] a); if (a[0]) x = a[15:8]; "
                "y = a[7:0]; y[0] = 0; endfunction", "logic [7:0] p; bit [7:0] q;", "f(p, q, {V}[15:0]);", "{{p, q}}"),
    "inout": ("function automatic void f(inout logic [15:0] x, input int n); x[n % 16] = 1; x = {{x[7:0], x[15:8]}}; endfunction",
              "logic [15:0] p;", "p = {V}[15:0]; f(p, {N}); f(p, {N} + 1);", "p"),
    "result and output": ("function automatic logic [7:0] f(output logic [7:0] x, input logic [7:0] a); x = a + 1; return x ^ a; endfunction",
                          "logic [7:0] p, q;", "q = f(p, {V}[7:0]);", "{{p, q}}"),
    "task": ("task automatic f(output logic [7:0] x, input logic [7:0] a); for (int i = 0; i < 8; i++) x[i] = a[7 - i]; endtask",
             "logic [7:0] p;", "f(p, {V}[7:0]);", "p"),
    "outputs of a nested call": ("function automatic void g(output logic [7:0] x, input logic [7:0] a); x = a ^ 8'h3c; endfunction\n"
                                 "  function automatic logic [7:0] f(logic [7:0] a); logic [7:0] t; g(t, a); g(a, t + 1); return a; endfunction",
                                 "logic [7:0] p;", "p = f({V}[7:0]);", "p"),
    "wide output of a nested call": ("function automatic void g(output logic [99:0] x, inout logic [99:0] y, input logic [63:0] a); "
                                     "x[70:7] = a; y = {{y[49:0], y[99:50]}}; endfunction\n"
                                     "  function automatic logic [63:0] f(logic [63:0] a); logic [99:0] t, u = {{36'h5, a}}; g(t, u, a); "
                                     "g(u, t, ~a); return t[63:0] ^ u[99:36]; endfunction",
                                     "logic [63:0] p;", "p = f({V});", "p"),
}


def callers(name):
    """The processes that call a form. o0 to o4 are 64-bit outputs."""
    if name in FORMS:
        text, call = FORMS[name]
        at = lambda v, n: call.format(V=v, N=n)  # noqa: E731
        return text, [f"always_comb o0 = {at('in', 'n')};",
                      f"always_ff @(posedge ck) o1 <= {at('in', 'k')};",
                      f"assign o2 = {at('in', '3')};",
                      "always_comb begin o3 = 0; for (int i = 0; i < 4; i++) begin automatic logic [63:0] v = in >> i; "
                      f"o3 = {{o3[47:0], 16'({at('v', 'i')})}}; end end",
                      f"always @(in or n) if (n > 2) o4 = {at('in', 'n')}; else o4 = 64'({at('in', '1')}) ^ 5;"]
    text, declaration, call, result = OUTPUTS[name]
    text, result = text.replace("{{", "{").replace("}}", "}"), result.replace("{{", "{").replace("}}", "}")
    at = lambda v, n: call.format(V=v, N=n)  # noqa: E731
    return text, [f"always_comb begin automatic {declaration.replace('; ', '; automatic ')} {at('in', 'n')} o0 = {result}; end",
                  f"always_ff @(posedge ck) begin automatic {declaration.replace('; ', '; automatic ')} {at('in', 'k')} o1 <= {result}; end",
                  "always_comb begin o2 = 0; for (int i = 0; i < 4; i++) begin automatic logic [63:0] v = in >> i; "
                  f"automatic {declaration.replace('; ', '; automatic ')} {at('v', 'i')} o2 = {{o2[47:0], 16'({result})}}; end end"]


def module(functions, processes):
    lines = ["module top;", "  logic ck = 0;", "  logic [63:0] raw = 0, in, o0, o1, o2, o3, o4;", "  int place = 0, n, k = 0;",
             # They join the processes in one island.
             "  assign in = raw;", "  assign n = place;", COMMON, "  " + functions, *("  " + text for text in processes),
             # Enough other members for the functions of both kinds.
             "  logic [3:0] a [5];",
             "  for (genvar i = 0; i < 5; i++) begin : more logic [3:0] s; always_ff @(posedge ck) s <= in[i +: 4]; "
             "always_comb a[i] = ~s; end",
             "  initial begin",
             "    for (int i = 0; i < 24; i++) begin",
             "      #1 raw = 64'h9e3779b97f4a7c15 * 64'(i * i);",
             "      if (i % 3 == 1) raw[i * 2] = 1'bx;",
             "      if (i % 5 == 4) raw[7:4] = 4'bz01x;",
             "      if (i > 20) raw = i[0] ? '1 : '0;",
             "      place = (i * 7) % 90 - 5; k = i % 4;",
             "      #1 ck = 1; #1 ck = 0;",
             "      $display(\"%h %h %h %h %h %h %h\", in, o0, o1, o2, o3, o4, a[4]);",
             "    end", "  end", "endmodule", ""]
    return "\n".join(lines)


def form(row):
    return row["rejection"] or ("level" if row["fused_evals"] else "alone" if row["native_calls"] else "none")


def matrix(exe, work):
    def one(item):
        n, name = item
        place = work / f"form-{n}"
        place.mkdir()
        (place / "model.sv").write_text(module(*callers(name)))
        wrong = []
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            own = [row for row in rows if row["name"].startswith(("top.always", "top.assign"))
                   and row["name"] not in ("top.assign0", "top.assign1")]
            assert len(own) == len(callers(name)[1]), (name, [row["name"] for row in own])
            # A level function takes no process with a list of signals (always0).
            wrong += [(name, state, row["name"], form(row)) for row in own
                      if form(row) != ("alone" if row["name"] == "top.always0" else "level")]
        return wrong
    names = [*FORMS, *OUTPUTS]
    with ThreadPoolExecutor(3) as pool:
        wrong = [w for found in pool.map(one, enumerate(names)) for w in found]
    assert not wrong, wrong
    print(f"matrix: {len(names)} functions")


class Functions(Random):
    """Random functions. Within one, `names` are its arguments and locals."""

    def __init__(self, seed):
        super().__init__(seed)
        self.names = None
        self.made = []  # (name, result width, argument widths and directions)
        self.calling = False

    def index(self):
        if self.names is None:
            return super().index()
        return self.r.choice(("n", "n", "i0", str(self.r.randrange(70)), "-1", "n + 60"))

    def leaf(self, width):
        # A call within the arguments of a call would soon make too many steps.
        if self.made and not self.calling and self.r.random() < 0.15:
            inner = [f for f in self.made if all(d == "input" for _, d in f[2])]
            if inner:
                return self.call(self.r.choice(inner), width)
        if self.names is None or self.r.random() < 0.15:
            return super().leaf(width) if self.names is None else self.bits(width)
        name, own = self.r.choice(list(self.names.items()))
        if own == width:
            return name
        if own > width:
            if self.r.random() < 0.5:
                return f"{name}[{self.index()} +: {width}]"
            return f"{name}[{(low := self.r.randrange(own - width + 1)) + width - 1}:{low}]"
        return f"{width}'({name})"

    def call(self, function, width, outputs=()):
        name, own, params = function
        outputs = iter(outputs)
        self.calling = True
        args = [self.value(w, 0) if d == "input" else next(outputs) for w, d in params]
        self.calling = False
        text = f"{name}({', '.join([*args, self.r.choice(('n', 'k', '7')) if self.names is None else 'n'])})"
        return text if own == width or not own else f"{width}'({text})"

    def body(self, depth, locals_):
        """One statement of a function."""
        kind = self.r.random()
        name = self.r.choice(locals_)
        width = self.names[name]
        if kind < 0.35:
            return f"{name} = {self.value(width)};"
        if kind < 0.6:
            n = self.r.randrange(1, width + 1)
            return f"{name}[{self.index()} +: {n}] = {self.value(n)};"
        if kind < 0.7:
            return f"if ({self.leaf(1)}) {self.body(depth, locals_)} else {self.body(depth, locals_)}"
        if kind < 0.75:
            return f"if ({self.leaf(1)}) return{f' {self.value(self.result, 1)}' if self.result else ''};"
        if kind < 0.9 and depth < 2:
            inner = self.r.choice((f"if ({self.leaf(1)}) break;", f"if ({self.leaf(1)}) continue;", ""))
            return (f"for (int i{depth + 1} = {self.r.randrange(3)}; i{depth + 1} < {self.r.randrange(2, 6)}; i{depth + 1}++) begin "
                    f"{self.body(depth + 1, locals_)} {inner} {self.body(depth + 1, locals_)} end")
        out = [f for f in self.made if any(d != "input" for _, d in f[2])]
        if not out:
            return f"{name} = ~{name};"
        chosen = self.r.choice(out)
        # An output needs a local of its own type.
        extra = [f"q{w}" for w, d in chosen[2] if d != "input"]
        return (f"begin logic [{chosen[1] - 1 if chosen[1] else 0}:0] r_; "
                + " ".join(f"logic [{w - 1}:0] q{j}_ = {self.value(w, 0)};" for j, (w, d) in enumerate(chosen[2]) if d != "input")
                + (" r_ = " if chosen[1] else " ")
                + self.call(chosen, chosen[1], [f"q{j}_" for j, (_, d) in enumerate(chosen[2]) if d != "input"]) + "; "
                + f"{name} = {width}'({{r_, " + ", ".join(f"q{j}_" for j, (_, d) in enumerate(chosen[2]) if d != "input") + "}); end") \
            if extra else ""

    def function(self, number):
        r = self.r
        width = lambda: r.choice((1, 7, 32, 63, 64, 65, 100, 128, 150))  # noqa: E731
        params = [(width(), r.choice(("input", "input", "input", "output", "inout"))) for _ in range(r.randrange(1, 4))]
        own = {f"v{i}": width() for i in range(r.randrange(1, 3))}
        self.result = width() if r.random() < 0.8 or all(d == "input" for _, d in params) else 0
        self.names = {f"p{i}": w for i, (w, _) in enumerate(params)} | own
        two = {name for name in self.names if r.random() < 0.2 and not name.startswith("p")}
        head = f"function automatic {f'logic [{self.result - 1}:0]' if self.result else 'void'} f{number}(" + ", ".join(
            [*(f"{d} logic{r.choice(('', '', ' signed'))} [{w - 1}:0] p{i}" for i, (w, d) in enumerate(params)), "input int n"]) + ");"
        lines = [head, "    int i0 = 1;"]
        for name, w in own.items():
            first = "" if r.random() < 0.3 else f" = {self.bits(w)}"
            lines.append(f"    {'bit' if name in two else 'logic'} [{w - 1}:0] {name}{first};")
        lines += ["    " + self.body(0, list(self.names)) for _ in range(r.randrange(2, 6))]
        if self.result:
            lines.append(f"    return {self.value(self.result, 1)};")
        lines.append("  endfunction")
        self.made.append((f"f{number}", self.result, params))
        self.names = None
        return "\n  ".join(lines)

    def design(self):
        functions = [self.function(i) for i in range(self.r.randrange(2, 5))]
        lines = super().design().split("\n")
        # The functions call one another and the processes call them.
        return "\n".join(lines[:6] + ["  " + text for text in functions] + lines[6:])


def randoms(exe, work, seeds):
    def one(seed):
        place = work / f"functions-{seed}"
        place.mkdir()
        (place / "model.sv").write_text(Functions(seed).design())
        done = kept = 0
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            for row in rows:
                if "always" in row["name"]:
                    # A few functions run too many steps.
                    call = (row["rejection"] or "").startswith("call ")
                    assert row["generation"] == "available" or call, (seed, state, row["name"], row["rejection"])
                    kept += call
                    done += not call
        return done, kept
    with ThreadPoolExecutor(3) as pool:
        found = list(pool.map(one, seeds))
    done, kept = (sum(counts) for counts in zip(*found))
    assert kept * 20 <= done, (done, kept)
    print(f"random: {len(found)} designs, {done} bodies in generated code, {kept} in the VM")


MANY = " ".join(["t = {t[62:0], ^t[9:0]};"] * 400)
KEPT = {
    # name: declarations, the process, how it runs
    "static function": ("function logic [63:0] f(logic [63:0] a); return ~a; endfunction", "always_comb o0 = f(in);", "side-effect-call"),
    "signal in the function": ("logic [63:0] s; assign s = ~in;\n  function automatic logic [63:0] f(logic [63:0] a); return a ^ s; endfunction",
                               "always_comb o0 = f(in);", "call top.f"),
    "store in the function": ("function automatic void f(logic [63:0] a); o0 = ~a; endfunction", "always_comb f(in);", "side-effect-call"),
    "function that calls itself": ("function automatic logic [63:0] f(logic [63:0] a, int n); return n == 0 ? a : f(~a, n - 1); endfunction",
                                   "always_comb o0 = f(in, 3);", "call top.f"),
    "functions that call each other": ("function automatic logic [63:0] g(logic [63:0] a, int n); return n == 0 ? a : f(~a, n - 1); endfunction\n"
                                       "  function automatic logic [63:0] f(logic [63:0] a, int n); return n == 0 ? a : g(a, n - 1); endfunction",
                                       "always_comb o0 = f(in, 3);", "call top.f"),
    "bound of an argument": ("function automatic logic [63:0] f(logic [63:0] a, int n); f = 0; for (int i = 0; i < n; i++) f[i] = a[63 - i]; endfunction",
                             "always_comb o0 = f(in, 9);", "call top.f"),
    "array argument": ("logic [7:0] m [2]; assign m[0] = in[7:0], m[1] = in[15:8];\n"
                       "  function automatic logic [7:0] f(logic [7:0] a [2]); return a[0] + a[1]; endfunction", "always_comb o0 = f(m);", "call top.f"),
    "array local": ("function automatic logic [7:0] f(logic [15:0] a); logic [7:0] m [2]; {m[0], m[1]} = a; return m[a[0]]; endfunction",
                    "always_comb o0 = f(in[15:0]);", "call top.f"),
    "real": ("function automatic logic [7:0] f(logic [5:0] a); return 8'(int'(real'(a) * 2.5)); endfunction", "always_comb o0 = f(in[5:0]);", "call top.f"),
    "ref argument": ("function automatic void f(ref logic [63:0] a); a = ~a; endfunction",
                     "always_comb begin automatic logic [63:0] v = in; f(v); o0 = v; end", "side-effect-call"),
    "output to a signal": ("function automatic void f(output logic [63:0] x, input logic [63:0] a); x = ~a; endfunction",
                           "always_comb f(o0, in);", "side-effect-call"),
    "wide local of the caller": ("function automatic void f(output logic [99:0] x, input logic [63:0] a); x = {a, 36'h5}; endfunction",
                                 "always_comb begin automatic logic [99:0] v; f(v, in); o0 = v[90:27]; end", "process-frame"),
    "counter as an output": ("function automatic void f(output int x, input int a); x = a + 1; endfunction",
                             "always_comb begin o0 = in; for (int i = 0; i < 9; i++) begin o0[i] = ~in[i]; f(i, i); end end", "process-frame"),
    "power above 64 bits": ("function automatic logic [99:0] f(logic [99:0] a); return a ** a[1:0]; endfunction", "always_comb o0 = f(in);", "call top.f"),
    "division above 4,096 bits": ("function automatic logic [4096:0] f(logic [4096:0] a); return a / 7; endfunction", "always_comb o0 = f(in);", "call top.f"),
    "time in the function": ("function automatic logic [63:0] f(logic [63:0] a); return a ^ $time; endfunction", "always_comb o0 = f(in);", "side-effect-call system-task"),
    "long function": (f"function automatic logic [63:0] f(logic [63:0] t); {MANY} return t; endfunction", "always_comb o0 = f(in);", "level"),
    "too long a function": (f"function automatic logic [63:0] f(logic [63:0] t); {MANY} {MANY} return t; endfunction",
                            "always_comb o0 = f(in);", "call top.f"),
    "too many steps": ("function automatic logic [63:0] f(logic [63:0] t); for (int i = 0; i < 90; i++) for (int j = 0; j < 90; j++) "
                       "t = {t[62:0], t[63] ^ t[3]}; return t; endfunction", "always_comb o0 = f(in);", "call top.f"),
    "too many steps of the caller": ("function automatic logic [63:0] f(logic [63:0] t); for (int i = 0; i < 60; i++) for (int j = 0; j < 60; j++) "
                                     "t = {t[62:0], t[63] ^ t[3]}; return t; endfunction",
                                     "always_comb begin o0 = in; for (int i = 0; i < 3; i++) o0 = f(o0); end", "alone"),
    "too many steps of a nested call": ("function automatic logic [63:0] g(logic [63:0] t); for (int i = 0; i < 60; i++) "
                                        "for (int j = 0; j < 60; j++) t = {t[62:0], t[63] ^ t[3]}; return t; endfunction\n"
                                        "  function automatic logic [63:0] f(logic [63:0] t); return g(~g(t)) ^ g(t); endfunction",
                                        "always_comb o0 = f(in);", "call top.f"),
    "static task": ("task f(output logic [63:0] x, input logic [63:0] a); x = ~a; endtask",
                    "always_comb begin automatic logic [63:0] v; f(v, in); o0 = v; end", "side-effect-call"),
    "waiting caller": ("function automatic logic [63:0] f(logic [63:0] a); return ~a; endfunction",
                       "always begin #1 o0 = f(in); @(in); end", "alone"),
}


def ordinary(exe, work):
    wrong = []

    def one(item):
        n, (name, (functions, process, expected)) = item
        place = work / f"kept-{n}"
        place.mkdir()
        (place / "model.sv").write_text(module(functions, [f"if (1) begin : own {process} end"]))
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            row = next(row for row in rows if row["name"].startswith("top.own.always"))
            found = " ".join(row["exclusions"]) if form(row) == "none" else form(row) + " and VM" * bool(row["vm_segments"])
            if found != expected:
                wrong.append((name, state, found))
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(one, enumerate(KEPT.items())))
    assert not wrong, wrong
    print(f"ordinary: {len(KEPT)} functions")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--group", choices=("matrix", "random", "ordinary"))
    parser.add_argument("--first", type=int, default=0)
    parser.add_argument("--count", type=int, default=30)
    args = parser.parse_args()
    exe = str(Path(args.kirimasim).resolve())
    with tempfile.TemporaryDirectory() as root:
        work = Path(root)
        if args.group in (None, "matrix"):
            matrix(exe, work)
        if args.group in (None, "random"):
            randoms(exe, work, range(args.first, args.first + args.count))
        if args.group in (None, "ordinary"):
            ordinary(exe, work)


if __name__ == "__main__":
    main()
