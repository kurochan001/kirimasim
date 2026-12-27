#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Compares what random programs print (TEST_SUITE.md, "Random programs").

  tools/random_programs.py --kirimasim K [--first N] [--count N]
  tools/random_programs.py --kirimasim K --iverilog I ...   # with Icarus too
  tools/random_programs.py --print SEED [--for-icarus]      # one program
  tools/random_programs.py --print-objects SEED            # its object companion

A seed gives one RTL program, the same on every machine. It has no race and
evaluates nothing with an effect inside an expression, so the standard gives
it one answer: a process writes only variables that no other process uses at
that time, and the registers change on a clock edge at which nothing else
does. It prints every variable after each step.

Each seed also exercises classes, dynamic containers and strings in a
separate program. Both programs must print the same on the VM, with
--tier=native and from saved SIR. A crash, an internal error and
"unsupported" fail too, as the generators use only what kirimasim has.
The object program has an independent Python model. With --iverilog,
Icarus must match the RTL program. Icarus is only run.

Where Icarus is known to refuse a form or to differ from the standard, it
gets another spelling of the same meaning, and kirimasim runs that spelling
too and must print the same. The spellings (`other`):

- a part of a member of a packed structure at a computed place (11.5.1):
  a shift and a cast. Icarus refuses it.
- always_comb with one assignment (9.2.2.2): a continuous assignment, as
  the expression reads nothing but its names. Icarus refuses some selects.
- a continuous assignment with a division (11.4.3): always_comb. In a
  continuous assignment Icarus gives 0 for a value of more than 64 bits with
  its highest bit set, divided by 1; in a procedure it divides correctly.
- compound assignments and ++ (11.4.1, 11.4.2): the assignment written out.
- unary plus (11.4.3): two unary minus signs.

One thing is left out: 2-state variables are read and written only at places
that exist. Elsewhere a read gives 0 (7.4.5, 11.5.1), and Icarus gives x.
"""

import argparse
import concurrent.futures
import os
import random
import re
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path
from typing import NamedTuple

from random_objects import object_program

TYPES = [("int", 32, True, True), ("byte", 8, True, True), ("shortint", 16, True, True),
         ("longint", 64, True, True), ("integer", 32, True, False)]
WIDTHS = [1, 2, 3, 4, 7, 8, 9, 15, 16, 17, 31, 32, 33, 40, 63, 64, 65, 70, 90, 128]


class Type(NamedTuple):
    text: str
    width: int
    signed: bool
    two_state: bool


class Variable(NamedTuple):
    name: str
    type: Type
    size: int = 0  # of an unpacked array; 0 for a single variable
    members: tuple = ()  # (name, width) of a packed structure


def other(text, for_icarus):
    """A place with two spellings, which text() chooses from."""
    return f"\x01{text}\x02{for_icarus}\x03"


def text(program, for_icarus=False):
    inner = re.compile("\x01([^\x01\x02\x03]*)\x02([^\x01\x02\x03]*)\x03")
    while "\x01" in program:
        program = inner.sub(lambda m: m.group(2 if for_icarus else 1), program)
    return program


class Generator:
    """Writes one program. `own` is what a statement may write, and `seen`
    what its expressions may read."""

    def __init__(self, seed):
        self.random = random.Random(seed)
        self.names = 0
        self.loops = 0
        self.functions = []  # (name, number of arguments)

    def chance(self, p):
        return self.random.random() < p

    def pick(self, *choices):
        return self.random.choice(choices)

    def name(self, letter):
        self.names += 1
        return f"{letter}{self.names}"

    def type(self):
        if self.chance(0.2):
            return Type(*self.random.choice(TYPES))
        base = self.pick("logic", "logic", "bit", "reg")
        width, signed = self.random.choice(WIDTHS), self.chance(0.4)
        return Type(f"{base}{' signed' if signed else ''} [{width - 1}:0]", width, signed,
                    base == "bit")

    def literal(self, width=0):
        width = width or self.pick(1, 4, 8, 16, 32, 33, 65)
        if self.chance(0.06):
            return f"{width}'b" + "".join(self.pick(*"01xz") for _ in range(width))
        value = self.pick(0, 1, (1 << width) - 1, 1 << (width - 1),
                          self.random.getrandbits(width), self.random.getrandbits(width))
        return f"{width}'{'s' if self.chance(0.4) else ''}h{value:x}"

    # Places and expressions.

    def place(self, seen, last, two_state):
        """A place from 0 to `last`. For a 4-state variable it may also be
        beyond, or unknown; a 2-state one is used only where it exists."""
        names = [v for v in seen if not v.size and not v.members]
        if two_state:
            names = [v for v in names if v.type.two_state]
        mask = 1
        while mask * 2 + 1 <= last:
            mask = mask * 2 + 1
        if not two_state:
            mask = self.pick(mask, mask * 2 + 1)
        if not names or last < 1 or self.chance(0.5):
            return str(self.random.randint(0, last))
        return f"({self.random.choice(names).name} & 32'h{mask:x})"

    def select(self, name, width, two_state, seen, member=False):
        """The whole of a vector, a bit or a part."""
        kind = self.random.random()
        if width > 1 and kind < 0.15:
            return f"{name}[{self.random.randrange(width)}]"
        if width > 1 and kind < 0.3:
            high = self.random.randrange(width)
            return f"{name}[{high}:{self.random.randrange(high + 1)}]"
        if width > 4 and kind < 0.4:
            size = self.random.randint(1, 4)
            low = self.place(seen, width - size, two_state or member)
            part = f"{name}[{low} +: {size}]"
            return other(part, f"{size}'($unsigned({name}) >> {low})") if member else part
        return name

    def leaf(self, seen):
        if not seen or self.chance(0.2):
            return self.literal()
        v = self.random.choice(seen)
        if v.members:
            name, width = self.random.choice(v.members)
            return self.select(f"{v.name}.{name}", width, False, seen, member=True)
        name = v.name
        if v.size:
            name += f"[{self.place(seen, v.size - 1, v.type.two_state)}]"
        return self.select(name, v.type.width, v.type.two_state, seen)

    def target(self, own, seen):
        v = self.random.choice(own)
        if v.members:
            return f"{v.name}.{self.random.choice(v.members)[0]}"
        name = v.name
        if v.size:
            name += f"[{self.place(seen, v.size - 1, v.type.two_state)}]"
        return self.select(name, v.type.width, v.type.two_state, seen)

    def expression(self, seen, depth=3):
        if depth == 0 or self.chance(0.15):
            return self.leaf(seen)

        def e():
            return self.expression(seen, depth - 1)

        def binary(*operators):
            return f"({e()} {self.pick(*operators)} {e()})"

        kind = self.random.random()
        if kind < 0.36:
            return binary("+", "-", "*", "&", "|", "^", "~^", "+", "-")
        if kind < 0.42:
            return binary("/", "%")
        if kind < 0.50:
            return f"({e()} {self.pick('<<', '>>', '<<<', '>>>')} {self.place(seen, 20, False)})"
        if kind < 0.62:
            return binary("<", "<=", ">", ">=", "==", "!=", "===", "!==")
        if kind < 0.68:
            return binary("&&", "||")
        if kind < 0.76:
            operator, x = self.pick(*"~-!&|^", "~&", "~|", "+"), e()
            return other(f"(+({x}))", f"(-(-({x})))") if operator == "+" else f"({operator}({x}))"
        if kind < 0.84:
            return f"({e()} ? {e()} : {e()})"
        if kind < 0.89:
            return f"{{{self.leaf(seen)}, {self.leaf(seen)}}}"
        if kind < 0.91:
            return f"{{{self.random.randint(1, 3)}{{{self.leaf(seen)}}}}}"
        if kind < 0.95:
            return f"{self.pick('$signed', '$unsigned')}({e()})"
        if kind < 0.97:
            return f"{self.pick(3, 8, 17, 40)}'({e()})"
        if self.functions:
            name, count = self.random.choice(self.functions)
            return f"{name}({', '.join(e() for _ in range(count))})"
        return e()

    # Declarations and statements.

    def declaration(self, letter):
        name, t, kind = self.name(letter), self.type(), self.random.random()
        if kind < 0.72 or (letter == "l" and kind < 0.85):
            return f"{t.text} {name} = {self.literal(t.width)};", Variable(name, t)
        if kind < 0.88:
            size = self.pick(2, 3, 4, 8)
            return f"{t.text} {name} [0:{size - 1}];", Variable(name, t, size)
        members, body = [], []
        for _ in range(self.random.randint(2, 3)):
            m, mt = self.name("m"), self.type()
            members.append((m, mt.width))
            body.append(f"logic{' signed' if mt.signed else ''} [{mt.width - 1}:0] {m};")
        width = sum(w for _, w in members)
        return (f"struct packed {{ {' '.join(body)} }} {name};",
                Variable(name, Type("", width, False, False), 0, tuple(members)))

    def statement(self, own, seen, depth, waits, indent):
        pad, kind = " " * indent, self.random.random()

        def inner(space=2, names=()):
            return self.block(own, [*seen, *names], depth - 1, waits, indent + space)

        if depth == 0 or kind < 0.42:
            operator = self.pick(*["="] * 6, "+=", "-=", "^=", "|=", "&=", "<<=", "*=")
            value = self.place(seen, 9, False) if operator == "<<=" else self.expression(seen)
            to = self.target(own, seen)
            if operator == "=":
                return [f"{pad}{to} = {value};"]
            return [pad + other(f"{to} {operator} {value};",
                                f"{to} = {to} {operator[:-1]} ({value});")]
        if kind < 0.48:
            to, operator = self.target(own, seen), self.pick("++", "--")
            return [pad + other(f"{to}{operator};", f"{to} = {to} {operator[0]} 1;")]
        if kind < 0.60:
            lines = [f"{pad}if ({self.expression(seen, 2)}) begin", *inner(), f"{pad}end"]
            if self.chance(0.6):
                lines += [f"{pad}else begin", *inner(), f"{pad}end"]
            return lines
        if kind < 0.68:
            lines = [f"{pad}{self.pick('case', 'casez', 'casex')} ({self.expression(seen, 1)})"]
            for _ in range(self.random.randint(1, 3)):
                lines += [f"{pad}  {self.literal(self.pick(2, 4, 8))}: begin", *inner(4),
                          f"{pad}  end"]
            return [*lines, f"{pad}  default: begin", *inner(4), f"{pad}  end", f"{pad}endcase"]
        if kind < 0.83 and self.loops < 2:
            self.loops += 1
            if kind < 0.78:
                i = self.name("i")
                head = f"for (int {i} = 0; {i} < {self.random.randint(1, 5)}; {i}++)"
                body = inner(names=[Variable(i, Type("int", 32, True, True))])
            else:
                head, body = f"repeat ({self.random.randint(1, 4)})", inner()
            self.loops -= 1
            return [f"{pad}{head} begin", *body, f"{pad}end"]
        if waits and kind < 0.89:
            return [f"{pad}#{self.random.randint(1, 3)};"]
        if waits and kind < 0.92:
            return [f"{pad}{self.target(own, seen)} = #{self.random.randint(1, 2)} "
                    f"{self.expression(seen)};"]
        shared = [v for v in own if v.name[0] == "g"]
        if waits and kind < 0.97 and len(shared) > 1 and depth > 1:
            # Each branch reads and writes variables of its own only.
            self.random.shuffle(shared)
            cut, lines = self.random.randint(1, len(shared) - 1), [f"{pad}fork"]
            for part in (shared[:cut], shared[cut:]):
                lines += [f"{pad}  begin", *self.block(part, part, depth - 1, True, indent + 4),
                          f"{pad}  end"]
            return [*lines, f"{pad}join"]
        return [f"{pad}{self.target(own, seen)} = {self.expression(seen)};"]

    def block(self, own, seen, depth, waits, indent):
        own, seen, lines = list(own), list(seen), []
        if self.chance(0.35):
            declared, v = self.declaration("l")
            if not v.size and not v.members:
                lines.append(" " * indent + declared)
                own.append(v)
                seen.append(v)
        for _ in range(self.random.randint(1, 3)):
            lines += self.statement(own, seen, depth, waits, indent)
        return lines

    # The parts of the module.

    def function(self):
        result, name, value = self.type(), self.name("f"), self.name("l")
        arguments = [Variable(self.name("a"), self.type())
                     for _ in range(self.random.randint(1, 3))]
        names = [*arguments, Variable(value, result)]
        listed = ", ".join(f"input {a.type.text} {a.name}" for a in arguments)
        lines = [f"  function automatic {result.text} {name}({listed});",
                 f"    {result.text} {value};",
                 f"    {value} = {self.expression(arguments, 2)};", "    begin",
                 *self.block(names, names, 2, False, 6), "    end", f"    return {value};",
                 "  endfunction"]
        self.functions.append((name, len(arguments)))
        return lines

    def task(self):
        name = self.name("t")
        given, result = Variable(self.name("a"), self.type()), Variable(self.name("a"), self.type())
        return name, [f"  task automatic {name}(input {given.type.text} {given.name}, "
                      f"output {result.type.text} {result.name});",
                      f"    {result.name} = {self.expression([given], 2)};", "    begin",
                      *self.block([result], [given, result], 2, True, 6), "    end", "  endtask"]

    def derived(self, shared):
        t = self.type()
        if not t.text.startswith("logic"):
            t = Type(f"logic [{t.width - 1}:0]", t.width, False, False)
        name, value = self.name("d"), self.expression(shared, 2)
        assign, comb = f"assign {name} = {value};", f"always_comb {name} = {value};"
        form = assign if self.chance(0.5) else comb
        form = other(form, comb if "/" in value or "%" in value else assign)
        return [f"  {t.text} {name};", f"  {form}"], Variable(name, t)

    def registers(self, shared, derived):
        lines, body, registers = ["  logic clk = 0;"], [], []
        for _ in range(self.random.randint(1, 3)):
            declared, v = self.declaration("r")
            lines.append("  " + declared)
            registers.append(v)
        for v in registers:
            for _ in range(self.random.randint(1, 2)):
                seen = [*registers, *shared]
                condition = f"if ({self.expression(seen, 1)}) " if self.chance(0.4) else ""
                body.append(f"    {condition}{self.target([v], seen)} <= "
                            f"{self.expression([*seen, *derived], 2)};")
        return [*lines, "  always @(posedge clk) begin", *body, "  end"], registers

    def program(self):
        lines, shared, derived, tasks = ["module top;"], [], [], []
        for _ in range(self.random.randint(4, 8)):
            declared, v = self.declaration("g")
            lines.append("  " + declared)
            shared.append(v)
        for _ in range(self.random.randint(1, 3)):
            lines += self.function()
        for _ in range(self.random.randint(1, 3)):
            more, v = self.derived(shared)
            lines += more
            derived.append(v)
        more, registers = self.registers(shared, derived)
        lines += more
        for _ in range(self.random.randint(1, 2)):
            name, more = self.task()
            lines += more
            tasks.append(name)
        shown = [name for v in (*shared, *derived, *registers)
                 for name in ([f"{v.name}[{i}]" for i in range(v.size)] if v.size else [v.name])]
        show = (f"    #1 $display(\"%0t {' '.join(['%h'] * len(shown))}\", $time, "
                f"{', '.join(shown)});")
        lines.append("  task automatic body();")
        for v in (*shared, *registers):
            if v.size:
                lines += [f"    {v.name}[{i}] = {self.literal(v.type.width)};"
                          for i in range(v.size)]
            elif v.members:
                lines.append(f"    {v.name} = {self.literal(v.type.width)};")
        lines.append(show)
        single = [v.name for v in shared if not v.size and not v.members]
        for _ in range(5):
            lines += ["    begin", *self.block(shared, shared, 3, True, 6), "    end"]
            if single and self.chance(0.5):
                lines.append(f"    {self.random.choice(tasks)}({self.expression(shared, 2)}, "
                             f"{self.random.choice(single)});")
            if self.chance(0.6):
                lines += ["    #1 clk = 1;", "    #1 clk = 0;"]
            lines.append(show)
        return "\n".join([*lines, "  endtask", "  initial begin body(); $finish; end",
                          "endmodule", ""])


def run(command, work):
    try:
        p = subprocess.run(command, cwd=work, capture_output=True, text=True, timeout=120,
                           check=False)
    except subprocess.TimeoutExpired:
        return None, "", "no end within 120 s"
    # Icarus says where $finish was called.
    shown = [line for line in p.stdout.splitlines() if "$finish called at" not in line]
    return p.returncode, "\n".join(shown) + "\n", p.stderr


def first_difference(source, expected, got):
    """The first line that differs, with the names of the values in it."""
    names = re.search(r"\$display\(\"[^\"]*\", \$time, (.*)\);", source)
    for n, (a, b) in enumerate(zip(expected.splitlines(), got.splitlines())):
        if a != b:
            if not names or len(a.split()) != len(b.split()) or a.split() == b.split():
                return f"line {n + 1}: expected {a!r}, got {b!r}"
            pairs = zip(["time", *names.group(1).split(", ")], a.split(), b.split())
            return f"line {n + 1}: " + ", ".join(f"{v} is {y}, not {x}" for v, x, y in pairs
                                                 if x != y)
    return f"{len(got.splitlines())} lines, not {len(expected.splitlines())}"


def compare(seed, kirimasim, out, source, *, expected=None, spelling=None, iverilog=None):
    """Check an RTL program against the VM or an object program against its model."""
    stem = "x" if spelling is not None else "objects"
    reference = "the VM" if spelling is not None else "the Python model"
    with tempfile.TemporaryDirectory() as work:
        def write(name, content):
            (Path(work) / name).write_text(content)

        def keep(verdict, detail):
            if out:
                out.mkdir(parents=True, exist_ok=True)
                name = str(seed) if spelling is not None else f"{seed}.objects"
                (out / f"{name}.sv").write_text(f"// {verdict}\n{source}")
                if spelling is not None:
                    (out / f"{seed}.icarus.sv").write_text(spelling)
                else:
                    (out / f"{name}.expected").write_text(expected)
            return verdict, detail

        sv, sir = f"{stem}.sv", f"{stem}.sir"
        write(sv, source)
        runs = [("--tier=vm", sv), ("--tier=native", sv), ("--load-sir=" + sir,)]
        if spelling is not None:
            write("i.sv", spelling)
            runs.append(("--tier=vm", "i.sv"))
        for options in runs:
            if options[0].startswith("--load-sir"):
                code, dumped, errors = run([kirimasim, "--dump-sir=1", sv], work)
                if code != 0:
                    return keep(f"--dump-sir=1 {sv}: exit code {code}", errors[:300])
                write(sir, dumped)
            code, shown, errors = run([kirimasim, *options], work)
            what = " ".join(options)
            if code != 0:
                lines = [line for line in errors.splitlines() if "error" in line] or [errors]
                return keep(f"{what}: exit code {code}", lines[0][:300])
            if expected is None:
                expected = shown
            elif shown != expected:
                return keep(f"{what} differs from {reference}",
                            first_difference(source, expected, shown))
        if not iverilog:
            return "same", ""
        code, _, errors = run([iverilog, "-g2012", "-o", "x.vvp", "i.sv"], work)
        if code != 0:
            return "refused", errors.splitlines()[0][:300] if errors else ""
        code, shown, errors = run([str(Path(iverilog).with_name("vvp")), "-n", "x.vvp"], work)
        if code != 0:
            return "refused", f"vvp: exit code {code} {errors[:200]}"
        if shown != expected:
            return keep("differs from Icarus", first_difference(source, shown, expected))
    return "same", ""


def judge(seed, kirimasim, iverilog, out):
    """Keep the two comparisons independent, even when Icarus refuses a program."""
    made = Generator(seed).program()
    rtl = compare(seed, kirimasim, out, text(made), spelling=text(made, True), iverilog=iverilog)
    source, expected = object_program(seed)
    return rtl, compare(seed, kirimasim, out, source, expected=expected)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kirimasim", type=lambda p: str(Path(p).resolve()))
    ap.add_argument("--iverilog", type=lambda p: str(Path(p).resolve()),
                    help="compare with Icarus too; vvp is taken from the same directory")
    ap.add_argument("--first", type=int, default=1, help="the first seed (default 1)")
    ap.add_argument("--count", type=int, default=30, help="how many seeds (default 30)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--out", type=Path, help="keep the programs that fail here")
    display = ap.add_mutually_exclusive_group()
    display.add_argument("--print", type=int, metavar="SEED", dest="seed",
                         help="print the RTL program of one seed")
    display.add_argument("--print-objects", type=int, metavar="SEED",
                         help="print the object program of one seed")
    ap.add_argument("--for-icarus", action="store_true", help="with --print: Icarus's spelling")
    args = ap.parse_args()
    if args.print_objects is not None:
        if args.for_icarus:
            ap.error("--for-icarus only applies to --print")
        sys.stdout.write(object_program(args.print_objects)[0])
        return 0
    if args.seed is not None:
        sys.stdout.write(text(Generator(args.seed).program(), args.for_icarus))
        return 0
    if not args.kirimasim:
        ap.error("--kirimasim is needed")
    count, object_failures = Counter(), 0
    seeds = range(args.first, args.first + args.count)
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        results = pool.map(lambda s: judge(s, args.kirimasim, args.iverilog, args.out), seeds)
        for seed, (rtl, objects) in zip(seeds, results):
            verdict, detail = rtl
            count[verdict if verdict in ("same", "refused") else "wrong"] += 1
            if verdict != "same":
                print(f"seed {seed}: {verdict}: {detail}")
            if objects[0] != "same":
                object_failures += 1
                print(f"object seed {seed}: {objects[0]}: {objects[1]}")
    print(f"random programs: {args.count} from seed {args.first}: {count['same']} the same, "
          f"{count['refused']} refused by Icarus, {count['wrong']} wrong")
    print(f"object programs: {args.count} from seed {args.first}: "
          f"{args.count - object_failures} match the model, {object_failures} wrong")
    if count["same"] + count["wrong"] < count["refused"]:
        print("random programs: Icarus refused most programs, so little was compared")
        return 1
    return 1 if count["wrong"] or object_failures else 0


if __name__ == "__main__":
    sys.exit(main())
