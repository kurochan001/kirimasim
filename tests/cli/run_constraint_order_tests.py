#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check solve-before block ownership, active graph cycles, and legacy format-1 pairs."""
import argparse
import itertools
from pathlib import Path
import re
import subprocess
import tempfile


MODES = ("absent", "on", "disabled", "override", "inherited", "re_enabled", "inline", "other_disabled")


def distribution(mode):
    edge = "solve a before b;"
    base = "" if mode in ("absent", "inline") else edge
    derived = "constraint ordering { }" if mode == "override" else ""
    setup = {"disabled": "o.ordering.constraint_mode(0);",
             "re_enabled": "o.ordering.constraint_mode(0); o.ordering.constraint_mode(1);",
             "other_disabled": "o.other.constraint_mode(0);"}.get(mode, "")
    inline = " with {" + edge + "}" if mode == "inline" else ""
    return f"""class parent;
  rand bit a,b;
  constraint legal {{ a -> b; }}
  constraint ordering {{ {base} }}
  constraint other {{ }}
endclass
class child extends parent; {derived} endclass
module top;
  child o=new;
  int seed, count, draws;
  initial begin
    if (!$value$plusargs("object_seed=%d",seed)) seed=1;
    if (!$value$plusargs("draws=%d",draws)) draws=1024;
    o.srandom(seed); {setup}
    repeat (draws) begin
      if (!o.randomize(){inline} || (o.a && !o.b)) $fatal(1,"illegal pair");
      count+=o.a;
    end
    $display("ones %0d",count);
  end
endmodule
"""


def cyclic_case(form, cycle=True):
    end = "c before a" if cycle else "a before c"
    edges = f"solve a before b; solve b before c; solve {end};"
    base = derived = setup = inline = ""
    call = "o.randomize()"
    if form == "self":
        base = "constraint p { solve a before " + ("a" if cycle else "b") + "; }"
    elif form == "named":
        base = "constraint p {" + edges + "}"
    elif form in ("split", "inherited"):
        base = "constraint p { solve a before b; } constraint q { solve b before c; }"
        last = "constraint r { solve " + end + "; }"
        if form == "inherited":
            derived = last
        else:
            base += last
    elif form in ("inline", "std"):
        inline = " with {" + edges + "}"
        if form == "std":
            call = "std::randomize(a,b,c)"
    elif form in ("combined", "disabled", "hidden"):
        base = "constraint p { solve a before b; solve b before c; }"
        inline = " with { solve " + end + "; }"
        if form == "disabled":
            setup = "o.p.constraint_mode(0);"
        if form == "hidden":
            derived = "constraint p { }"
    return f"""class parent;
  rand bit [1:0] a,b,c;
  {base}
endclass
class child extends parent; {derived} endclass
module top; child o=new; bit [1:0] a,b,c;
 initial begin {setup} if (!({call}{inline})) $fatal; $display("chosen"); end
endmodule
"""


ALIAS = """class leaf; rand bit [1:0] a; endclass
class container;
  rand leaf left, right;
  constraint ordering { solve left.a before right.a; }
endclass
module top;
  container o=new;
  initial begin
    o.left=new; o.right=new;
    if ($test$plusargs("alias")) o.right=o.left;
    if ($test$plusargs("disabled")) o.ordering.constraint_mode(0);
    if (!o.randomize()) $fatal;
    $display("chosen");
  end
endmodule
"""


def legacy_set_order(dumped):
    match = re.search(r'(constraintBlock\{name="ordering";modeBit=\d+;items=\[\];)orders=(\[[^\]]+\]);}', dumped)
    assert match
    result = dumped[:match.start()] + match[1] + "}" + dumped[match.end():]
    dest = result.index("];orders=[];domains=", match.start())
    return result[:dest] + result[dest:].replace("];orders=[];", "];orders=" + match[2] + ";", 1)


def check(exe, root):
    def run(*args):
        return subprocess.run([exe, "--cache-dir=cache", *map(str, args)], cwd=root,
                              text=True, capture_output=True, timeout=60)

    values = {}
    legacy = root / "legacy.sir"
    for mode in MODES:
        source = root/(mode+".sv")
        source.write_text(distribution(mode))
        dump = run("--dump-sir=1", source)
        assert dump.returncode == 0, dump.stderr
        sir = source.with_suffix(".sir")
        sir.write_text(dump.stdout)
        for tier, seed in itertools.product(("vm", "native"), (1, 73)):
            observed = []
            for design in (source, "--load-sir="+str(sir)):
                r = run("--tier="+tier, design, "+object_seed="+str(seed))
                assert r.returncode == 0, r.stderr
                observed.append(int(r.stdout.strip().split()[1]))
            assert observed[0] == observed[1]
            values[mode,tier,seed] = observed[0]
            probability = 1/3 if mode in ("absent", "disabled", "override") else 1/2
            assert abs(observed[0]/1024-probability) < 0.065, (mode, tier, seed, observed)
        if mode == "disabled":
            legacy.write_text(legacy_set_order(dump.stdout))
            r = run("--dump-sir=1", "--load-sir="+str(legacy))
            assert r.returncode == 0 and r.stdout == legacy.read_text()
    for tier, seed in itertools.product(("vm", "native"), (1, 73)):
        for mode in MODES:
            baseline = "absent" if mode in ("absent", "disabled", "override") else "on"
            assert values[mode,tier,seed] == values[baseline,"vm",seed], (mode,tier,seed)
        r = run("--tier="+tier, "--load-sir="+str(legacy), "+object_seed="+str(seed))
        assert r.returncode == 0 and r.stdout == f"ones {values['on',tier,seed]}\n", r.stderr

    for form, cycle in itertools.product(("self","named","split","inherited","inline","std",
                                           "combined","disabled","hidden"), (False, True)):
        source = root/(form+".sv")
        source.write_text(cyclic_case(form, cycle))
        invalid = cycle and form not in ("disabled", "hidden")
        for tier in ("vm","native"):
            r = run("--tier="+tier, source)
            if invalid:
                assert r.returncode == 2 and "circular" in r.stderr.lower() and not r.stdout, (form,r.stdout,r.stderr)
            else:
                assert r.returncode == 0 and r.stdout == "chosen\n", (form,r.stderr)
        if form in ("named", "split", "inherited"):
            parsed = run("parse", source)
            assert parsed.returncode == (2 if cycle else 0) and not parsed.stdout, parsed.stderr
            if cycle:
                assert re.search(r"\.sv:\d+:\d+: error: circular dependency", parsed.stderr), parsed.stderr
        if form in ("combined","disabled","hidden"):
            dump = run("--dump-sir=1", source)
            assert dump.returncode == 0, (form,dump.stderr)
            sir = source.with_suffix(".sir")
            sir.write_text(dump.stdout)
            r = run("--tier=native", "--load-sir="+str(sir))
            assert (r.returncode, r.stdout) == ((2, "") if invalid else (0, "chosen\n"))
            if invalid:
                assert "circular solve-before ordering" in r.stderr

    source = root / "aliases.sv"
    source.write_text(ALIAS)
    dump = run("--dump-sir=1", source)
    assert dump.returncode == 0, dump.stderr
    sir = source.with_suffix(".sir")
    sir.write_text(dump.stdout)
    for tier, design in itertools.product(("vm", "native"), (source, "--load-sir=" + str(sir))):
        for options in ((), ("+alias",), ("+alias", "+disabled")):
            r = run("--tier=" + tier, design, *options)
            if options == ("+alias",):
                assert r.returncode == 2 and "circular solve-before ordering" in r.stderr, r.stderr
                assert not r.stdout
            else:
                assert r.returncode == 0 and r.stdout == "chosen\n", r.stderr


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(args.kirimasim.resolve(), Path(tmp))
