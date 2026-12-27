#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""What the names in a source lead to in VPI (IEEE 1800-2023 clause 37): types that a type
parameter names, in modules, definitions of classes and their specializations (37.25, detail
11, and 37.32); the constants of enumerations and their types (37.25); interfaces and
modports as expressions (37.15, 37.29); and the text of arrays (37.16, 37.59)."""
import sys

import vpi_designs

# What a type parameter can be given, and the typespec of it.
BITS = "vpiLogicTypespec {} [of vpiLogicTypespec -]"
GIVEN = {"int": "vpiIntTypespec -", "byte": "vpiByteTypespec -", "string": "vpiStringTypespec -",
         "logic [3:0]": BITS.format("-"), "word": BITS.format("word"),
         "en": "vpiEnumTypespec en"}
BODY = """  typedef T named;
  T one; T list[2]; T queue[$]; T keyed[string]; T by_type[T]; struct { T in; int n; } held;
  U again; named called; int plain;
"""


def described(where, given, of_u=None):
    """The lines of the variables of BODY when T has the typespec `given`."""
    array = "vpiArrayTypespec -"
    kind, _, parts = given.split(maxsplit=2) if "[" in given else (*given.split(), "")
    renamed = f"{kind} named [names {given}]" + (f" {parts}" if parts else "")
    return [f"{where} one: {given}", f"{where} list: {array} [of {given}]",
            f"{where} queue: {array} [of {given}]",
            f"{where} keyed: {array} [by vpiStringTypespec -] [of {given}]",
            f"{where} by_type: {array} [by {given}] [of {given}]",
            f"{where} held: vpiStructTypespec - [has {given}] [has vpiIntTypespec -]",
            f"{where} again: {of_u or given}", f"{where} called: {renamed}",
            f"{where} plain: vpiIntTypespec -"]


def parameters():
    types = list(GIVEN)
    # Two names of one type make one specialization, which has the first of them.
    kinds = [name for name in types if name != "word"]
    children = "".join(f"  child #(.T({name})) u{i}();\n" for i, name in enumerate(types))
    boxes = "".join(f"  box #({name}) b{i};\n" for i, name in enumerate(types))
    names = ["top.usual", *(f"top.u{i}" for i in range(len(types))), "top.box", "top.mail"]
    text = f"""package shared; typedef enum {{ A, B }} en; typedef logic [3:0] word; endpackage
import shared::*;
module child #(type T = int, type U = T);
{BODY}endmodule
module top;
  class box #(type T = int, type U = T);
{BODY}  endclass
  class mail #(type T = int) extends box #(T, byte); T own; endclass
  child usual();
{children}{boxes}  box usual_box; mail #(string) m;
  initial $types({', '.join(f'"{name}"' for name in names)});
endmodule
"""
    lines = described("top.usual", GIVEN["int"])
    for i, name in enumerate(types):
        lines += described(f"top.u{i}", GIVEN[name])
    lines += described("top.box", "vpiTypeParameter T", "vpiTypeParameter U")
    values = {"en": "shared::en", "logic [3:0]": "logic[3:0]"}
    made = {f"box#({values.get(n, n)},{values.get(n, n)})": described("", GIVEN[n]) for n in kinds}
    made["box#(string,byte)"] = described("", GIVEN["string"], GIVEN["byte"])
    for name in sorted(made):
        lines += [name + line for line in made[name]]
    lines += ["top.mail own: vpiTypeParameter T", "mail#(string) own: vpiStringTypespec -"]
    return text, lines


# Where an enumeration can be declared, and the full name of the place.
PLACES = {"top.inner": "module inner; {} endmodule", "shared": "package shared; {} endpackage",
          "top.bus": "interface bus_if; {} endinterface",
          "top.block": "if (1) begin : block {} end", "top.box": "class box; {} endclass",
          "$unit": "{}"}
ENUMS = """typedef enum byte {{ {0}A = 1, {0}B = 5 }} {0}en;
 typedef {0}en {0}again;
 typedef enum {{ {0}C, {0}D }} {0}alone;
 {1}{0}en {0}direct; {1}{0}again {0}second; {1}enum {{ {0}E, {0}F }} {0}unnamed; {1}{0}alone {0}list[2];
"""


def enumerations():
    """The first constant of each place is used before anything has its type."""
    parts = {}
    for i, (place, form) in enumerate(PLACES.items()):
        static = "static " if place == "top.box" else ""
        parts[place] = form.format(ENUMS.format(f"p{i}_", static))
    order = list(PLACES)
    used = f"p{order.index('$unit')}_A * shared::p{order.index('shared')}_A"
    text = f"""{parts['$unit']}{parts['shared']}
module first; initial if ({used} != 1) $display("no"); endmodule
{parts['top.inner']}
{parts['top.bus']}
module top;
  first f(); inner inner(); bus_if bus();
  {parts['top.block']}
  {parts['top.box']}
  initial begin
    $display("%0d", box::p{order.index('top.box')}_A);
    $constants(CALLS);
  end
endmodule
"""
    names, lines = [], ["1"]
    for i, place in enumerate(PLACES):
        joint = "::" if place in ("shared", "top.box") else "." if place != "$unit" else ""
        where = place + joint if place != "$unit" else "$unit::"
        p = f"p{i}_"
        en, alone = f"vpiEnumTypespec {p}en", f"vpiEnumTypespec {p}alone"
        for variable, listed, back, letters in (
                ("direct", en, en, "AB"),
                ("second", f"vpiEnumTypespec {p}again [names {en}]", en, "AB"),
                ("unnamed", "vpiEnumTypespec -", "vpiEnumTypespec -", "EF"),
                ("list", alone, alone, "CD")):
            name = f"{where}{p}{variable}"
            names.append(f'"{name}"' if place != "$unit" else f"{p}{variable}")
            same = "same" if listed == back else "other"
            lines += [f"{name}: {listed}"]
            lines += [f"  {p}{letter} {back} {same} same" for letter in letters]
    return text.replace("CALLS", ", ".join(names)), lines


INTERFACES = """interface bus_if; logic d; modport r(input d); modport w(output d); endinterface
module holder; bus_if inner(); endmodule
module user(bus_if port, bus_if.r limited, bus_if row[2]);
  virtual bus_if whole; virtual bus_if.r view;
  task assigns; whole = port; view = port.r; view = port; view = limited; whole = row[1]; endtask
  initial assigns();
endmodule
module top;
  bus_if bus(), many[1:0](); holder below();
  virtual bus_if whole, other; virtual bus_if.r view; virtual bus_if.w writer;
  user u(bus, bus, many);
  class box; virtual bus_if.r view; task assigns; view = bus.r; view = bus; endtask endclass
  task assigns;
    whole = bus; view = bus; view = bus.r; view = (bus.r); writer = bus.w;
    whole = many[1]; view = many[0].r; whole = below.inner; writer = top.below.inner.w;
    whole = null; view = null; other = whole; view = whole;
  endtask
  initial begin assigns(); $rights("top.assigns", "top.box::assigns", "top.u.assigns"); end
endmodule
"""


def interfaces():
    whole, view = "vpiInterface top.{}", "vpiModport top.{}"
    rows = [("whole", whole, "bus"), ("view", whole, "bus"), ("view", view, "bus.r"),
            ("view", view, "bus.r"), ("writer", view, "bus.w"), ("whole", whole, "many[1]"),
            ("view", view, "many[0].r"), ("whole", whole, "below.inner"),
            ("writer", view, "below.inner.w"), ("whole", "vpiConstant", ""),
            ("view", "vpiConstant", ""), ("other", "vpiVirtualInterfaceVar top.{}", "whole"),
            ("view", "vpiVirtualInterfaceVar top.{}", "whole"), ("view", view, "bus.r"),
            ("view", whole, "bus")]
    lines = [f"{left} = {form.format(name)}" for left, form, name in rows]
    for left, name, form, actual in (("whole", "port", whole, "bus"), ("view", "port.r", view, "bus.r"),
                                     ("view", "port", whole, "bus"), ("view", "limited", view, "bus.r"),
                                     ("whole", "row[1]", whole, "many[0]")):
        lines.append(f"{left} = vpiRefObj {name} of {form.format(actual)}")
    return INTERFACES, lines


TEXTS = {"n": "vpiNet n", "v": "vpiReg v", "nets": "vpiNetArray nets", "nets[1]": "vpiNetArray nets[1]",
         "nets[1][0]": "vpiNet nets[1][0]", "vars": "vpiRegArray vars", "vars[2]": "vpiReg vars[2]",
         "queue": "vpiRegArray queue", "held": "vpiStructVar held", "held.in": "vpiRegArray held.in",
         "joined": "vpiStructNet joined", "joined.in": "vpiNetArray joined.in",
         "joined.in[1]": "vpiNet joined.in[1]", "ints": "vpiNetArray ints"}


def texts():
    return f"""module top;
  typedef struct {{ logic [3:0] in[2]; integer k; }} shape;
  wire n; logic v; wire nets[1:0][0:1]; logic [3:0] vars[4]; int queue[$];
  shape held; wire shape joined; wire integer ints[2];
  initial $texts({', '.join(f'"top.{name}"' for name in TEXTS)});
endmodule
""", [f"top.{name}: {text}" for name, text in TEXTS.items()]


if __name__ == "__main__":
    sys.exit(vpi_designs.main(__doc__, "type_relations", {
        "parameters": parameters(), "enumerations": enumerations(), "interfaces": interfaces(),
        "texts": texts()}))
