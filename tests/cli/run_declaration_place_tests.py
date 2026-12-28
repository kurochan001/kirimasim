#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Two checks of declarations that `kirimasim parse` and a run both make.

constants   the place in a class constructor of the instance constants that the bins of an
            embedded covergroup read (IEEE 1800-2023 19.5, 8.19)
imports     a modport that imports by its name a subroutine of another module (25.7)

A design has `/*!*/` before each place that an error names, and no error elsewhere."""
import argparse
import concurrent.futures
import re
import subprocess
import sys
import tempfile
from pathlib import Path

# What a constructor does, by how the assignment of K and the construction are placed.
BODIES = {
    # Before the construction.
    "before": "K = 3; cg = new;",
    "before_this": "this.K = 3; this.cg = new;",
    "before_if": "if (on) K = 1; else K = 2; cg = new;",
    "before_loop": "repeat (1) K = 3; cg = new;",
    "before_block": "begin K = 3; end begin cg = new; end",
    "then_loop": "K = 3; repeat (1) cg = new;",
    "own_loops": "repeat (1) K = 3; repeat (1) cg = new;",
    # Only one of the two arms runs.
    "each_arm": "if (on) begin K = 1; cg = new; end else begin K = 2; cg = new; end",
    "each_item": "case (on) 0: begin K = 1; cg = new; end default: begin K = 3; cg = new; end "
                 "endcase",
    "each_weight": "randcase 1: begin K = 1; cg = new; end 2: begin K = 3; cg = new; end endcase",
    # No bin reads L.
    "other": "K = 3; cg = new; L = 4;",
    "other_loop": "K = 3; repeat (1) begin L = 4; cg = new; end",
    # After it.
    "after": "cg = new; /*!*/K = 3;",
    "after_this": "this.cg = new; /*!*/this.K = 3;",
    "after_each": "cg = new; if (on) /*!*/K = 1; else /*!*/K = 2;",
    "after_if": "if (on) cg = new; /*!*/K = 3;",
    "after_loop": "cg = new; repeat (1) /*!*/K = 3;",
    "after_block": "begin cg = new; end begin /*!*/K = 3; end",
    "after_together": "cg = new; /*!*/{K, L} = 64'h3;",
    "after_inside": "if (on) begin cg = new; /*!*/K = 1; end else begin K = 2; cg = new; end",
    # In one loop or one fork-join_none, in either order.
    "repeat": "repeat (1) begin /*!*/K = 3; cg = new; end",
    "repeat_after": "repeat (1) begin cg = new; /*!*/K = 3; end",
    "for": "for (int i = 0; i < 1; i++) begin /*!*/K = 3; cg = new; end",
    "foreach": "foreach (one[i]) begin /*!*/K = 3; cg = new; end",
    "while": "while (cg == null) begin /*!*/K = 3; cg = new; end",
    "do": "do begin /*!*/K = 3; cg = new; end while (0);",
    "forever": "forever begin /*!*/K = 3; cg = new; break; end",
    "loop_arms": "repeat (1) if (on) /*!*/K = 3; else cg = new;",
    "loop_inner": "repeat (1) begin repeat (1) /*!*/K = 3; if (on) cg = new; end",
    "join_none": "fork begin /*!*/K = 3; cg = new; end join_none",
    "join_none_arms": "fork /*!*/K = 3; cg = new; join_none",
}
# Where the covergroup reads K, whether that is an expression of a bin, and the coverage of
# the samples 3 and 1 with K = 3.
READS = {
    "value": ("coverpoint data { bins b = {K}; }", True, "100.0"),
    "low": ("coverpoint data { bins b = {[K:9]}; }", True, "100.0"),
    "high": ("coverpoint data { ignore_bins b = {[0:K + 1]}; }", True, "0.0"),
    "size": ("coverpoint data { bins b[K] = {[0:7]}; }", True, "66.7"),
    "with": ("coverpoint data { bins b[] = {[0:7]} with (item < K); }", True, "33.3"),
    "transition": ("coverpoint data { bins b = (K => 1); }", True, "100.0"),
    "times": ("coverpoint data { bins b = (1 [* K]); }", True, "0.0"),
    # 2 of 4 bins, 1 of 2, and 2 of 7: c and the 6 that it leaves.
    "select": ("p: coverpoint data { bins b[] = {[0:3]}; } q: coverpoint on; "
               "cross p, q { bins c = binsof(p) intersect {K}; }", True, "42.9"),
    "select_with": ("p: coverpoint data { bins b[] = {[0:3]}; } q: coverpoint on; "
                    "cross p, q { bins c = binsof(p) with (p < K); }", True, "55.6"),
    "sampled": ("coverpoint data + K { bins b = {4}; }", False, "100.0"),
    "iff": ("coverpoint data { bins b = {3} iff (K > 1); }", False, "100.0"),
    "none": ("coverpoint data { bins b = {3}; }", False, "100.0"),
}
# Where the class is, and how its constructor is written.
CLASSES = {
    "module": ("module top; {klass} {use} endmodule", "holder", False),
    "package": ("package p; {klass} endpackage module top; import p::*; {use} endmodule", "holder",
                False),
    "parameterized": ("module top; {klass} {use} endmodule", "holder #(byte)", False),
    "extern": ("module top; {klass} {use} endmodule", "holder", True),
    "derived": ("module top; class base; int below; endclass {klass} {use} endmodule", "holder",
                False),
}


def holder(body, reads="value", place="module", through=""):
    """`through` is what the covergroup writes before the name of the constant (8.11)."""
    points = re.sub(r"\bK\b", f"{through}K", READS[reads][0])
    around, name, outside = CLASSES[place]
    body = f"int one[1]; {'super.new(); ' if place == 'derived' else ''}{body}"
    constructor = ("extern function new(bit on);" if outside
                   else f"function new(bit on); {body} endfunction")
    heading = {"parameterized": "class holder #(type T = int);",
               "derived": "class holder extends base;"}.get(place, "class holder;")
    klass = (f"{heading} const int K; const int L; const int never = 5; int data; bit on;\n"
             f"covergroup cg; option.per_instance = 1; {points} endgroup\n{constructor} endclass\n")
    if outside:
        klass += f"function holder::new(bit on); {body} endfunction\n"
    return around.format(klass=klass, use=f"\ninitial begin automatic {name} h = new(1); #1 "
                                          "h.data = 3; h.cg.sample(); h.data = 1; h.cg.sample(); "
                                          '$display("%0.1f", h.cg.get_inst_coverage()); end')


def constants():
    """The designs with the clause that an error names, and what a run without one prints."""
    designs = {f"body {name}": (holder(body), "19.5", "100.0") for name, body in BODIES.items()}
    for reads, (_, counted, covered) in READS.items():
        for name in ("before", "after", "repeat"):
            for through in ("", "this."):
                text = holder(BODIES[name], reads, through=through)
                designs[f"{through}{reads} {name}"] = (
                    text if counted else text.replace("/*!*/", ""), "19.5", covered)
    for place in CLASSES:
        for name in ("before", "after", "repeat"):
            designs[f"{place} {name}"] = (holder(BODIES[name], place=place), "19.5", "100.0")
    # Two covergroups with a constant of their own each.
    two = """module top;
class holder; const int A, B; int data;
covergroup first; coverpoint data { bins b = {A}; } endgroup
covergroup second; coverpoint data { bins b = {B}; } endgroup
function new(); %s endfunction endclass
initial begin automatic holder h = new; $display("made"); end
endmodule
"""
    designs["two in turn"] = (two % "A = 1; first = new; B = 2; second = new;", "19.5", "made")
    designs["two crossed"] = (two % "B = 2; second = new; first = new; /*!*/A = 1;", "19.5",
                              "made")
    return designs


def imports():
    """`by` is how the modport imports the method, `made` what gives it."""
    designs = {}
    for kind, prototype, call in (("task", "task go(input int n)", "bus.go(7);"),
                                  ("function", "function int go(input int n)",
                                   "$display(\"%0d\", bus.go(7));")):
        body = (f'{prototype}; $display("got %0d", n);'
                f"{' return n;' if kind == 'function' else ''} end{kind}")
        for made in ("own", "extern", "export"):
            for by in ("name", "prototype", "list"):
                inside = {"own": body, "extern": f"extern {prototype};", "export": ""}[made]
                given = "modport give(export go);" if made == "extern" else \
                    f"modport give(export {prototype});" if made == "export" else ""
                mark = "" if made == "own" else "/*!*/"
                taken = {"name": f"import {mark}go", "prototype": f"import {prototype}",
                         "list": f"input d, import {mark}go, more"}[by]
                giver = "" if made == "own" else \
                    f"module giver(link.give bus); {body.replace(' go(', ' bus.go(')} endmodule"
                designs[f"{kind} {made} {by}"] = (f"""interface link; logic d; {inside}
task more; endtask {given}
modport take({taken}); endinterface
{giver}
module taker(link.take bus); initial {call} endmodule
module top; link l(); {'' if made == 'own' else 'giver g(l);'} taker t(l); endmodule
""", "25.7", "got 7" if kind == "task" else "got 7\n7")
    designs["forkjoin"] = ("""interface link; extern forkjoin task go();
modport give(export go); modport take(import /*!*/go); endinterface
module giver(link.give bus); task bus.go(); endtask endmodule
module top; link l(); giver a(l), b(l); initial l.go(); endmodule
""", "25.7", "")
    designs["array"] = ("""interface link; extern task go(int n); modport give(export go);
modport take(import /*!*/go); endinterface
module giver(link.give bus); task bus.go(int n); endtask endmodule
module top; link l[2](); giver g[2](l); endmodule
""", "25.7", "")
    return designs


def wanted(text):
    """The text without its marks, and the places of these as `line:column`."""
    places = []
    while (at := text.find("/*!*/")) >= 0:
        before = text[:at]
        places.append(f"{before.count(chr(10)) + 1}:{at - before.rfind(chr(10))}")
        text = before + text[at + 5:]
    return text, places


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    designs = {**constants(), **imports()}
    with tempfile.TemporaryDirectory(prefix="declaration places ") as tmp:

        def judge(item):
            number, (name, (marked, clause, printed)) = item
            text, places = wanted(marked)
            source = Path(tmp) / f"d{number}.sv"
            source.write_text(text)
            wrong = []
            for command in (["parse"], []):
                ran = subprocess.run([exe, *command, source.name], cwd=tmp, capture_output=True,
                                     text=True, timeout=120)
                errors = re.findall(r"^d\d+\.sv:(\d+:\d+): error: (.*)$", ran.stderr, re.M)
                if ran.returncode != (2 if places else 0) or sorted(
                        at for at, _ in errors) != sorted(places) or any(
                            f"(IEEE 1800-2023 {clause})" not in said for _, said in errors) or (
                                not places and not command and ran.stdout.strip() != printed):
                    wrong.append(f"{name}: {' '.join(command) or 'run'} gives {ran.returncode}, "
                                 f"{ran.stdout.strip()!r}, errors {errors[:3]}, expected "
                                 f"{places or repr(printed)}")
            return wrong

        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            failed = [row for rows in pool.map(judge, enumerate(designs.items())) for row in rows]
    for row in failed:
        print(row)
    print(f"declaration places: {len(designs)} designs, {len(failed)} runs failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
