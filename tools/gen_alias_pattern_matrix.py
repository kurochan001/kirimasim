#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate aliases whose members are assignment patterns of nets (10.11, #206).

  tools/gen_alias_pattern_matrix.py           # writes the files
  tools/gen_alias_pattern_matrix.py --check   # exit 1 if a file differs

A member of an alias statement is a net_lvalue (10.11, A.8.5), and a
net_lvalue may be a typed assignment pattern of net_lvalues, positional
only on the left-hand side (10.9): the pattern names its elements' bits in
order, the first element the most significant, as a concatenation of them
does. Every name of a bit then reads the resolution of the drivers of all
its names. Upstream slang (ee345d42) bound alias members as rvalues and
silently dropped a member that is a pattern or holds one; the slang fork
patch "Bind net alias members as lvalues" binds them as lvalues, so the
member stays and slang checks its nets as it checks those of a
concatenation.

Axes: the form of the pattern (SHAPES: a structure, a packed array of
either direction, a vector of single bits, part-selects as elements, a
pattern in a concatenation, a pattern in a pattern, a pattern in the
middle of a chain, two patterns, a type from a package; on either side of
the alias, with drivers on both sides) x the container (the module, an
if-generate block, two iterations of a loop-generate block, a module the
top instantiates; the type declarations sit with the nets). Each design
prints every net in binary. The same patterns also connect to an inout
port (23.3.3) in place of an alias, where the shape allows: the port
joins the bits of its connection one by one as an alias does, and both
come to Lowerer::staticNetBits through netLvalueParts in src/front. Then the illegal neighbours (ERRORS): the
checks that slang now makes on the nets of a pattern (width, a variable,
a hierarchical name, a common net type, the same bits aliased twice, a
net aliased to itself, a constant, a replicated pattern), all accepted
silently before, and the forms rejected before and after (a keyed
pattern, a pattern with no type).

The expected values come from the bit model below (union of the bits a
statement joins, one driver per joined bit or none for z), never from the
simulator.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "nets"
VERSION = 1
PREFIX = "alias_pattern"
LRM = "1800-2023 10.11 10.9 A.8.5"

PAIR = "typedef struct packed { logic [3:0] hi, lo; } pair_t;"
DUO = "typedef struct packed { logic [1:0] hi, lo; } duo_t;"
INNER = "typedef struct packed { logic [1:0] x, y; } in_t;"
OUTER = "typedef struct packed { in_t hi; logic [3:0] lo; } out_t;"
PACKAGE = "package pk;\n  " + PAIR + "\nendpackage\n"

# Each shape: (types, nets {name: width}, alias statements, drivers, the
# nets printed, a package to put before the design). An alias statement
# is a list of members; a member is (text, bits), its bits from the most
# significant. A driver is (target text, bits, value).


def whole(net, width):
    return net, [(net, i) for i in reversed(range(width))]


def select(net, msb, lsb):
    text = f"{net}[{msb}]" if msb == lsb else f"{net}[{msb}:{lsb}]"
    return text, [(net, i) for i in range(msb, lsb - 1, -1)]


def joined(open_text, close_text, *members):
    bits = [b for _, member in members for b in member]
    return open_text + ", ".join(text for text, _ in members) + close_text, bits


def pattern(type_name, *members):
    return joined(type_name + "'{", "}", *members)


def concat(*members):
    return joined("{", "}", *members)


def drive(member, value):
    text, bits = member
    assert len(bits) == len(value)
    return text, bits, value


def shape(nets, statements, drivers, printed, types=(PAIR,), package=""):
    return {"types": list(types), "nets": nets, "statements": statements, "drivers": drivers,
            "printed": printed, "package": package}


def nets_of(**widths):
    return widths


W8A4B4 = nets_of(w=8, a=4, b=4)
SHAPES = {
    "struct_right": shape(
        W8A4B4, [[whole("w", 8), pattern("pair_t", whole("a", 4), whole("b", 4))]],
        [drive(whole("a", 4), "1010"), drive(select("w", 3, 0), "0011")], "wab"),
    "struct_left": shape(
        W8A4B4, [[pattern("pair_t", whole("a", 4), whole("b", 4)), whole("w", 8)]],
        [drive(select("w", 7, 4), "0101"), drive(whole("b", 4), "1100")], "wab"),
    "packed_array": shape(
        W8A4B4, [[whole("w", 8), pattern("arr_t", whole("a", 4), whole("b", 4))]],
        [drive(whole("a", 4), "0101"), drive(select("w", 3, 0), "1100")], "wab",
        types=("typedef logic [1:0][3:0] arr_t;",)),
    "ascending_array": shape(
        W8A4B4, [[whole("w", 8), pattern("asc_t", whole("a", 4), whole("b", 4))]],
        [drive(select("w", 7, 4), "1001"), drive(whole("b", 4), "0110")], "wab",
        types=("typedef logic [0:1][3:0] asc_t;",)),
    "single_bits": shape(
        nets_of(n=4, p=1, q=1, r=1, s=1),
        [[whole("n", 4), pattern("nib_t", whole("p", 1), whole("q", 1), whole("r", 1),
                                 whole("s", 1))]],
        [drive(whole("p", 1), "1"), drive(select("n", 2, 2), "0")], "npqrs",
        types=("typedef logic [3:0] nib_t;",)),
    "selects": shape(
        nets_of(w=8, s=8),
        [[whole("w", 8), pattern("pair_t", select("s", 3, 0), select("s", 7, 4))]],
        [drive(whole("s", 8), "00111010")], "ws"),
    "in_concat": shape(
        nets_of(w=8, p=2, r=2, n=4),
        [[whole("w", 8), concat(pattern("duo_t", whole("p", 2), whole("r", 2)), whole("n", 4))]],
        [drive(whole("p", 2), "10"), drive(select("w", 5, 4), "01"), drive(whole("n", 4), "1111")],
        "wprn", types=(DUO,)),
    "in_pattern": shape(
        nets_of(w=8, p=2, q=2, r=4),
        [[pattern("out_t", pattern("in_t", whole("p", 2), whole("q", 2)), whole("r", 4)),
          whole("w", 8)]],
        [drive(select("w", 7, 4), "1001"), drive(whole("r", 4), "0110")], "wpqr",
        types=(INNER, OUTER)),
    "chain_middle": shape(
        nets_of(w=8, a=4, b=4, s=8),
        [[whole("w", 8), pattern("pair_t", whole("a", 4), whole("b", 4)),
          concat(select("s", 3, 0), select("s", 7, 4))]],
        [drive(whole("a", 4), "1010"), drive(select("s", 7, 4), "0011")], "wabs"),
    "two_patterns": shape(
        nets_of(a=4, b=4, c=4, d=4),
        [[pattern("pair_t", whole("a", 4), whole("b", 4)),
          pattern("pair_t", whole("c", 4), whole("d", 4))]],
        [drive(whole("a", 4), "0001"), drive(whole("d", 4), "0010")], "abcd"),
    "package_type": shape(
        W8A4B4, [[whole("w", 8), pattern("pk::pair_t", whole("a", 4), whole("b", 4))]],
        [drive(whole("a", 4), "0110"), drive(select("w", 3, 0), "1001")], "wab",
        types=(), package=PACKAGE),
}
# Each container: how the body is placed, and the hierarchical prefixes of
# the copies of the body that the top prints.
CONTAINERS = ("module", "generate_if", "generate_for", "child")


def evaluate(s):
    """The value of every bit of the printed nets, from the most
    significant: the joined bits share their drivers."""
    parent = {}

    def find(b):
        parent.setdefault(b, b)
        while parent[b] != b:
            parent[b] = parent[parent[b]]
            b = parent[b]
        return b

    for statement in s["statements"]:
        widths = {len(bits) for _, bits in statement}
        assert len(widths) == 1, statement
        for _, bits in statement[1:]:
            for x, y in zip(statement[0][1], bits):
                parent[find(x)] = find(y)
    values = {}
    for _, bits, value in s["drivers"]:
        for b, v in zip(bits, value):
            values.setdefault(find(b), set()).add(v)

    def bit(b):
        got = values.get(find(b), set())
        return "z" if not got else (next(iter(got)) if len(got) == 1 else "x")

    return {net: "".join(bit((net, i)) for i in reversed(range(width)))
            for net, width in s["nets"].items()}


def body(s, indent):
    pad = " " * indent
    lines = [pad + t for t in s["types"]]
    for net, width in s["nets"].items():
        lines.append(pad + (f"wire {net};" if width == 1 else f"wire [{width - 1}:0] {net};"))
    for statement in s["statements"]:
        lines.append(pad + "alias " + " = ".join(text for text, _ in statement) + ";")
    for target, _, value in s["drivers"]:
        lines.append(pad + f"assign {target} = {len(value)}'b{value};")
    return lines


def test(tag, container):
    s = SHAPES[tag]
    name = f"{PREFIX}_{tag}_{container}"
    values = evaluate(s)
    printed = list(s["printed"])
    fourstate = "yes" if any("z" in values[n] or "x" in values[n] for n in printed) else "no"
    fmt = " ".join(f"{n}=%b" for n in printed)
    if container == "generate_for":
        places = [("g[0]", "g[0]."), ("g[1]", "g[1].")]
    else:
        places = [{"module": ("top", ""), "generate_if": ("g", "g."),
                   "child": ("u", "u.")}[container]]
    lines = ["/*", f":name: {name}",
             f":description: an alias member written as a typed assignment pattern of nets "
             f"({tag.replace('_', ' ')}), in {container.replace('_', ' ')}, joins the bits of "
             "its elements in order",
             ":tags: nets", ":type: simulation", f":lrm: {LRM}", ":oracle: spec",
             ":spec_check: ai", f":fourstate: {fourstate}", ":nondeterministic: no",
             ":issue: 206", f":generator: gen_alias_pattern_matrix.py@{VERSION}",
             ":top_module: top", f":expected_stdout: @{name}.expected",
             f":expected_stderr: @{name}.stderr", "*/",
             "// Generated by tools/gen_alias_pattern_matrix.py; change the generator, not "
             "this file."]
    if s["package"]:
        lines += s["package"].rstrip("\n").split("\n")
    if container == "child":
        lines += ["module holder;"] + body(s, 2) + ["endmodule"]
    lines += ["module top;"]
    if container == "module":
        lines += body(s, 2)
    elif container == "generate_if":
        lines += ["  if (1) begin : g"] + body(s, 4) + ["  end"]
    elif container == "generate_for":
        lines += ["  for (genvar i = 0; i < 2; i++) begin : g"] + body(s, 4) + ["  end"]
    else:
        lines += ["  holder u();"]
    lines += ["  initial begin", "    #1;"]
    expected = []
    for label, prefix in places:
        args = ", ".join(prefix + n for n in printed)
        lines.append(f'    $display("{label}: {fmt}", {args});')
        expected.append(f"{label}: " + " ".join(f"{n}={values[n]}" for n in printed))
    lines += ["  end", "endmodule"]
    return {name + ".sv": "\n".join(lines) + "\n",
            name + ".expected": "\n".join(expected) + "\n", name + ".stderr": ""}


def port_test(tag):
    """The same pattern as the connection of an inout port (23.3.3), whose
    net inside takes the place of the alias's whole net: the port joins
    the bits of its connection one by one as the alias does. Only for a
    shape of one alias with a whole net on one side; None otherwise."""
    s = SHAPES[tag]
    if len(s["statements"]) != 1 or len(s["statements"][0]) != 2:
        return None
    statement = s["statements"][0]
    inside = [text for text, _ in statement if text in s["nets"]]
    if len(inside) != 1:
        return None
    port = inside[0]
    connection = next(text for text, _ in statement if text != port)
    width = s["nets"][port]
    name = f"{PREFIX}_{tag}_inout_port"
    values = evaluate(s)
    printed = list(s["printed"])
    fourstate = "yes" if any("z" in values[n] or "x" in values[n] for n in printed) else "no"

    def mine(target):
        return target == port or target.startswith(port + "[")

    lines = ["/*", f":name: {name}",
             f":description: a typed assignment pattern of nets ({tag.replace('_', ' ')}) "
             "connected to an inout port joins the bits of its elements to the port's in order",
             ":tags: nets ports", ":type: simulation", f":lrm: {LRM} 23.3.3", ":oracle: spec",
             ":spec_check: ai", f":fourstate: {fourstate}", ":nondeterministic: no",
             ":issue: 206", f":generator: gen_alias_pattern_matrix.py@{VERSION}",
             ":top_module: top", f":expected_stdout: @{name}.expected",
             f":expected_stderr: @{name}.stderr", "*/",
             "// Generated by tools/gen_alias_pattern_matrix.py; change the generator, not "
             "this file."]
    if s["package"]:
        lines += s["package"].rstrip("\n").split("\n")
    lines.append(f"module leaf(inout wire [{width - 1}:0] io);")
    for target, _, value in s["drivers"]:
        if mine(target):
            lines.append(f"  assign io{target[len(port):]} = {len(value)}'b{value};")
    lines += ["endmodule", "module top;"]
    lines += ["  " + t for t in s["types"]]
    for net, w in s["nets"].items():
        if net != port:
            lines.append("  " + (f"wire {net};" if w == 1 else f"wire [{w - 1}:0] {net};"))
    lines.append(f"  leaf u(.io({connection}));")
    for target, _, value in s["drivers"]:
        if not mine(target):
            lines.append(f"  assign {target} = {len(value)}'b{value};")
    fmt = " ".join(f"{n}=%b" for n in printed)
    args = ", ".join("u.io" if n == port else n for n in printed)
    lines += ["  initial begin", "    #1;", f'    $display("top: {fmt}", {args});', "  end",
              "endmodule"]
    expected = "top: " + " ".join(f"{n}={values[n]}" for n in printed) + "\n"
    return {name + ".sv": "\n".join(lines) + "\n", name + ".expected": expected,
            name + ".stderr": ""}


# The illegal neighbours: (tag, why, declarations, the alias statements,
# the text the error points at in the last statement, its occurrence, and
# slang's message). The first statements of `twice` are legal.
ERRORS = [
    ("width", "the members have 9 and 8 bits",
     ["wire [8:0] y;", "wire [3:0] f, g;"], ["alias y = pair_t'{f, g};"], "pair_t'", 1,
     "all aliased nets must have the same width; expression has width of 8, previously "
     "seen width was 9"),
    ("variable", "an element of the pattern is a variable",
     ["wire [7:0] z;", "wire [3:0] e;", "logic [3:0] v;"], ["alias z = pair_t'{v, e};"], "v,", 1,
     "'v' is not a net and so cannot be used in a net alias statement"),
    ("hierarchical", "an element of the pattern is a hierarchical name",
     ["wire [7:0] w;", "wire [3:0] a, b;"], ["alias w = pair_t'{top.a, b};"], "top.a", 1,
     "cannot use hierarchical references in net alias statements"),
    ("net_type", "an element of the pattern is a wor net among wire nets",
     ["wire [7:0] w;", "wor [3:0] a;", "wire [3:0] b;"], ["alias w = pair_t'{a, b};"], "a,", 1,
     "all nets in a net alias statement must have a common nettype -- 'a' has nettype 'wor' "
     "but previously saw 'wire'"),
    ("twice", "the pattern and a concatenation alias the same bits twice",
     ["wire [7:0] x;", "wire [3:0] c, d;"], ["alias x = pair_t'{c, d};", "alias x = {c, d};"],
     "x", 1, "cannot specify an alias between the same bits of the same nets more than once"),
    ("self", "the pattern aliases bits of a net to themselves",
     ["wire [7:0] x;"], ["alias x = pair_t'{x[7:4], x[3:0]};"], "x[7:4]", 1,
     "cannot alias a net to itself"),
    ("constant", "an element of the pattern is a constant",
     ["wire [7:0] w;", "wire [3:0] a;"], ["alias w = pair_t'{a, 4'h1};"], "4'h1", 1,
     "expression is not assignable"),
    ("keyed", "a net_lvalue pattern is positional, never keyed",
     ["wire [7:0] w;", "wire [3:0] a, b;"], ["alias w = pair_t'{hi: a, lo: b};"], "pair_t'", 1,
     "expression is not assignable"),
    ("replicated", "a net_lvalue pattern is positional, never replicated",
     ["wire [7:0] w;", "wire [3:0] a;"], ["alias w = pair_t'{2{a}};"], "pair_t'", 1,
     "expression is not assignable"),
    ("untyped", "an alias gives a pattern no type to take",
     ["wire [7:0] w;", "wire [3:0] a, b;"], ["alias w = '{a, b};"], "'{", 1,
     "assignment pattern target type cannot be deduced in this context"),
]


def error_test(tag, why, declarations, statements, mark, occurrence, message):
    name = f"{PREFIX}_illegal_{tag}"
    head = ["/*", f":name: {name}",
            f":description: illegal: an alias with an assignment pattern member where {why}",
            ":tags: illegal nets", ":type: elaboration", f":lrm: {LRM}", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no", ":issue: 206",
            f":generator: gen_alias_pattern_matrix.py@{VERSION}",
            f":should_fail_because: {why}", None, "*/",
            "// Generated by tools/gen_alias_pattern_matrix.py; change the generator, not "
            "this file.", "module top;", "  " + PAIR]
    lines = head + ["  " + d for d in declarations] + ["  " + s for s in statements]
    lines.append("endmodule")
    line = len(lines) - 1  # the last statement, counted from 1
    text = lines[line - 1]
    at = -1
    for _ in range(occurrence):
        at = text.index(mark, at + 1)
    lines[head.index(None)] = f":expected_error: {line}:{at + 1}: error: {message}"
    return {name + ".sv": "\n".join(lines) + "\n"}


def files():
    result = {}
    for tag in SHAPES:
        for container in CONTAINERS:
            result.update(test(tag, container))
        result.update(port_test(tag) or {})
    for error in ERRORS:
        result.update(error_test(*error))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    bad = False
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"{name}: run tools/gen_alias_pattern_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
