#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of forces on nets that ports connect
(TEST_SUITE.md, "Mechanism matrix").

  tools/gen_forced_port_matrix.py           # writes the files
  tools/gen_forced_port_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 10.6.2, 23.3.3, 23.3.3.1; SCHEDULER_SPEC.md 14.4): a
force overrides every driver of the net that it names until a release. An
input or output port carries the value of one net to another, so a force
shows on the nets after the named one and not on those before it. A port
whose receiving net has another driver, and an inout port, make their nets
one, which a force overrides under every name.

The axes: the way the nets are connected x what the net is, and the places
of the force statement. Each design forces each name in turn, changes the
driver under the force, releases the name, and then forces the first and the
last name together. All are simulation tests in tests/suite/ports/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "ports"
PREFIX = "forced_ports_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# What a net is: the description, the type before the name, the dimensions
# after it, its elements (the select and the bits of four), and the parts to
# force: the select after the name and the first and last bit of four.
NETS = {
    "scalar": ("a scalar", "wire", "", [("", 0, 1)], ("", 0, 1)),
    "vector": ("a vector", "wire [3:0]", "", [("", 0, 4)], ("", 0, 4)),
    "signed": ("a signed vector whose indices rise", "wire signed [0:3]", "", [("", 0, 4)],
               ("", 0, 4)),
    "bits": ("a vector, some of its bits forced", "wire [3:0]", "", [("", 0, 4)], ("[2:1]", 1, 3)),
    "structure": ("a packed structure", "wire pair_t", "", [("", 0, 4)], ("", 0, 4)),
    "member": ("a packed structure, a member of it forced", "wire pair_t", "", [("", 0, 4)],
               (".hi", 0, 2)),
    "element": ("an array of nets, an element of it forced", "wire [1:0]", "[2]",
                [("[0]", 0, 2), ("[1]", 2, 4)], ("[1]", 2, 4)),
    "resolved": ("a vector of kind wand", "wand [3:0]", "", [("", 0, 4)], ("", 0, 4)),
    "pulled": ("a vector of kind tri1", "tri1 [3:0]", "", [("", 0, 4)], ("", 0, 4)),
}


def assigns(net, target, value):
    """Continuous assignments of four bits (or one) to a net, by element."""
    return [f"assign {target}{sel} = {value(sel, first, last)};"
            for sel, first, last in NETS[net][3]]


def bits_of_d(net):
    return lambda sel, first, last: ("top.d[0]" if net == "scalar"
                                     else "top.d" if last - first == 4
                                     else f"top.d[{3 - first}:{4 - last}]")


# How nets are connected: the description, the modules and the body of top,
# the names from the driver on, and for each the name before it (none for a
# net with a driver of its own, `~name` for one that inverts another) or the
# names that are one net with it.
def shapes(net):
    kind, dims = NETS[net][1], NETS[net][2]

    def port(direction, name):
        return f"{direction} {kind} {name}{' ' + dims if dims else ''}"

    d = bits_of_d(net)
    decl = lambda name: f"{kind} {name}{' ' + dims if dims else ''};"
    invert = assigns(net, "o", lambda sel, *_: f"~i{sel}")
    quiet = assigns(net, "i", lambda sel, first, last: f"{last - first}'bz")
    half = lambda which: assigns(net, "o", lambda *at: f"top.d[0] == {which} ? {d(*at)} : 'z")
    return {
        "through": (
            "through two levels of input and output ports",
            [f"module leaf({port('input', 'i')}, {port('output', 'o')});", *invert, "endmodule",
             f"module mid({port('input', 'i')}, {port('output', 'o')});",
             "leaf l(.i(i), .o(o));", "endmodule"],
            [decl("w"), decl("y"), *assigns(net, "w", d), "mid m(.i(w), .o(y));"],
            [("w", None), ("m.i", "w"), ("m.l.i", "m.i"), ("m.l.o", "~m.l.i"), ("m.o", "m.l.o"),
             ("y", "m.o")], []),
        "fan_out": (
            "to two instances, one of which passes it to a third",
            [f"module leaf({port('input', 'i')});", "endmodule",
             f"module mid({port('input', 'i')});", "leaf l(i);", "endmodule"],
            [decl("w"), *assigns(net, "w", d), "leaf a(w);", "mid b(w);"],
            [("w", None), ("a.i", "w"), ("b.i", "w"), ("b.l.i", "b.i")], []),
        "inout": (
            "by inout ports",
            [f"module leaf({port('inout', 'p')});", "endmodule",
             f"module mid({port('inout', 'p')});", "leaf l(p);", "endmodule"],
            [decl("w"), *assigns(net, "w", d), "mid m(w);"],
            [("w", None), ("m.p", None), ("m.l.p", None)], ["w", "m.p", "m.l.p"]),
        "driven_input": (
            "by an input port with a driver behind it",
            [f"module leaf({port('input', 'i')});", *quiet, "endmodule",
             f"module mid({port('input', 'i')});", "leaf l(i);", "endmodule"],
            [decl("w"), *assigns(net, "w", d), "mid m(w);"],
            [("w", None), ("m.i", None), ("m.l.i", None)], ["w", "m.i", "m.l.i"]),
        "two_outputs": (
            "by two output ports to one net",
            [f"module one({port('output', 'o')});", *half(0), "endmodule",
             f"module two({port('output', 'o')});", *half(1), "endmodule",
             f"module mid({port('input', 'i')});", "endmodule"],
            [decl("w"), "one a(w);", "two b(w);", "mid m(w);"],
            [("w", None), ("a.o", None), ("b.o", None), ("m.i", "w")], ["w", "a.o", "b.o"]),
        "interfaces": (
            "to the input ports of two interfaces",
            [f"interface bus({port('input', 'i')});", "endinterface"],
            [decl("w"), *assigns(net, "w", d), "bus a(w);", "bus b(w);"],
            [("w", None), ("a.i", "w"), ("b.i", "w")], []),
    }


SHAPES = {name: shape[0] for name, shape in shapes("vector").items()}

# Where the force statement is: declarations of the module, and the
# statements that run it and the release.
PLACES = {
    "task": ("a task", ["task automatic hold(int n); if (n == 0) begin FORCE end "
                        "else begin RELEASE end endtask"], "hold(0);", "hold(1);"),
    "function": ("a function", ["function void hold(); FORCE endfunction",
                                "function void drop(); RELEASE endfunction"], "hold();", "drop();"),
    "method": ("a method of a class",
               ["class holder; task hold(); FORCE endtask task drop(); RELEASE endtask endclass",
                "holder h = new;"], "h.hold();", "h.drop();"),
    "fork": ("a branch of a fork", [], "fork begin FORCE end join", "fork begin RELEASE end join"),
    "always": ("an always procedure",
               ["bit on = 0;", "always @(on) if (on) begin FORCE end else begin RELEASE end"],
               "on = 1;", "on = 0;"),
    "generate": ("a generate block",
                 ["bit on = 0;", "if (1) begin : g always @(on) if (on) begin FORCE end "
                                 "else begin RELEASE end end"], "on = 1;", "on = 0;"),
    "module": ("another module", ["holder h();"], "h.hold();", "h.drop();"),
    # Through a virtual interface, in the shape "interfaces" alone.
    "virtual": ("a task that names the interface by a handle",
                ["virtual bus v = b;", "task hold(); FORCE endtask", "task drop(); RELEASE endtask"],
                "hold();", "drop();"),
}


class Model:
    """The values of the nets of one design, as strings of four bits."""

    def __init__(self, names, joined, pulled=False):
        self.names = names
        self.pulled = pulled
        self.joined = joined
        self.forced = {}
        self.driver = "0000"

    def key(self, name):
        return self.joined[0] if name in self.joined else name

    def value(self, name):
        before = dict(self.names)[self.key(name)]
        if before is None:
            bits = self.driver
        elif before.startswith("~"):
            bits = "".join({"0": "1", "1": "0"}.get(b, "x") for b in self.value(before[1:]))
        else:
            bits = self.value(before)
        if self.pulled:  # Where nothing drives a tri1 net it is 1 (6.6.4).
            bits = bits.replace("z", "1")
        first, held = self.forced.get(self.key(name), (0, ""))
        return bits[:first] + held + bits[first + len(held):]


def design(net, shape, place=None):
    """A program that forces each net in turn, and what it prints."""
    _, _, _, elements, (part, first, last) = NETS[net]
    width = 1 if net == "scalar" else 4
    _, modules, body, names, joined = shapes(net)[shape]
    model = Model(names, joined, net == "pulled")
    shown = ", ".join(f"{name}{sel}" for name, _ in names for sel, _, _ in elements)
    fmt = " ".join("".join("%b" for _ in elements) for _ in names)
    statements, out = [], []

    def show():
        statements.append(f'#1 $display("{fmt}", {shown});')
        out.append(" ".join(model.value(name)[:width] for name, _ in names))

    def drive(bits):
        # The least significant bit of a scalar is the only one.
        statements.append(f"d = 4'b{bits};" if width == 4 else f"d = 4'b000{bits[0]};")
        model.driver = bits

    def hold(name, bits):
        bits = bits[first:last]
        text = f"force {name}{part} = {len(bits)}'b{bits};"
        statements.append(text if place is None else PLACES[place][2])
        model.forced[model.key(name)] = (first, bits)
        return text

    def drop(name):
        text = f"release {name}{part};"
        statements.append(text if place is None else PLACES[place][3])
        model.forced.pop(model.key(name), None)
        return text

    declared, extra = [], []
    drive("0110")
    show()
    chosen = [name for name, _ in names]
    if place is not None:
        chosen = [chosen[2]]
    if place == "virtual":
        statements.append("v = b;")
    for name in chosen:
        drive("0110")
        texts = [hold(name, "1001")]
        show()
        drive("1010")
        show()
        texts.append(drop(name))
        show()
    if place is not None:
        if place == "virtual":
            texts = [text.replace(f"{chosen[0]} ", "v.i ").replace(f"{chosen[0]};", "v.i;")
                     for text in texts]
        fill = lambda text: text.replace("FORCE", texts[0]).replace("RELEASE", texts[1])
        statements = [fill(s) for s in statements]
        declared = [fill(s) for s in PLACES[place][1]]
        if place == "module":
            extra = ["module holder;", f"task hold(); {texts[0].replace('force ', 'force top.')} "
                                       "endtask",
                     f"task drop(); {texts[1].replace('release ', 'release top.')} endtask",
                     "endmodule"]
    else:
        # Two forces at once; x and z are values as any.
        hold(chosen[0], "x1z0")
        show()
        hold(chosen[-1], "0101")
        show()
        drop(chosen[0])
        show()
        drop(chosen[-1])
        show()
    types = ["typedef struct packed { logic [1:0] hi, lo; } pair_t;"] if "pair_t" in NETS[net][1] \
        else []
    lines = [*types, *modules, *extra, "module top;", *(f"  {s}" for s in
             ["logic [3:0] d = 4'b0110;", *body, *declared, "initial begin",
              *(f"  {s}" for s in statements), "end"]), "endmodule"]
    return lines, out


def files():
    out = {}
    designs = [(net, shape, None) for net, shape in itertools.product(NETS, SHAPES)]
    designs += [("vector", shape, place) for shape in ("through", "two_outputs")
                for place in PLACES if place != "virtual"]
    designs.append(("vector", "interfaces", "virtual"))
    for net, shape, place in designs:
        name = PREFIX + (f"{shape}_{net}" if place is None else f"{shape}_in_{place}")
        where = "" if place is None else f", the force in {PLACES[place][0]}"
        lines, expected = design(net, shape, place)
        text = ["/*", f":name: {name}",
                f":description: a force of {NETS[net][0]} that is connected {SHAPES[shape]}{where}",
                ":tags: ports force nets", ":type: simulation",
                ":lrm: 1800-2023 10.6.2 23.3.3 23.3.3.1", ":issue: 450", ":oracle: spec",
                ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
                f":generator: gen_forced_port_matrix.py@{VERSION}", ":top_module: top",
                f":expected_stdout: @{name}.expected", "*/",
                "// Generated by tools/gen_forced_port_matrix.py; change the generator, not this "
                "file."]
        out[f"{name}.sv"] = "\n".join(text + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")} if OUT.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(OUT / name)
        if not args.check:
            (OUT / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
