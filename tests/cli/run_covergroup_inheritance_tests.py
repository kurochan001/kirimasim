#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""What covergroups that extend one of a base class do beyond the generated
matrix (IEEE 1800-2023 19.4.1; ASSERTION_COVERAGE_SPEC.md, "Covergroups that
extend others"): classes with parameters, three levels, arguments of new,
guards, objects without an instance, a second construction, the base point that
only a cross reads, type options, merged types, and the coverage file. In both
tiers, from the source and from SIR.
"""

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

NEW = "function new(); g = new; endfunction"
BASE = f"""class base; bit [1:0] v; covergroup g; v: coverpoint v; endgroup
    {NEW} endclass
  """
DERIVED = """class derived extends base; bit e; covergroup extends g; e: coverpoint e; endgroup endclass
  """
# Name: the design, its exit code, its output, a text on standard error.
CASES = {
    "parameters": ("""class base #(int W = 2); bit [W-1:0] v; covergroup g; v: coverpoint v; endgroup
    function new(); g = new; endfunction endclass
  class derived #(int W = 2) extends base #(W); bit e;
    covergroup extends g; e: coverpoint e; ve: cross v, e; endgroup endclass
  base #(3) a; derived #(3) b; derived #(1) c; base #(1) h;
  initial begin a = new; b = new; c = new; h = c;
    b.v = 5; b.g.sample(); a.g.sample(); h.g.sample(); c.v = 1; h.g.sample();
    $display("%.2f %.2f %.2f", a.g.get_inst_coverage(), b.g.get_inst_coverage(),
             c.g.get_inst_coverage()); end""", 0, ["12.50 22.92 66.67"], ""),
    # Constant and other actuals, a ref one, an unnamed point, options of three
    # levels, and crosses that override one and cross what a class overrides.
    "levels": ("""bit clk; int t = 7;
  class base; bit [1:0] x, y;
    covergroup g (int hi, ref int r, input int goal) @(posedge clk);
      type_option.weight = 3; type_option.comment = "base"; option.goal = goal;
      x: coverpoint x { bins low[] = {[0:hi]}; }
      coverpoint x ^ y;
      y: coverpoint y;
      xy: cross x, y;
      r: coverpoint r { bins seven = {7}; bins other = default; }
    endgroup
    function new(int n); g = new(2, t, n + 50); endfunction
  endclass
  class mid extends base;
    covergroup extends g;
      type_option.comment = "mid";
      xy: cross x, y { ignore_bins i = binsof(y) intersect {0}; }
      x: coverpoint x { bins all[] = {[0:3]}; }
    endgroup
    function new(int n); super.new(n); endfunction
  endclass
  class last extends mid; bit z;
    covergroup extends g;
      option.at_least = 2;
      z: coverpoint z;
      y: coverpoint y { bins one = {1}; }
      xyz: cross x, y, z;
    endgroup
    function new(); super.new(1); endfunction
  endclass
  class plain extends mid; function new(); super.new(2); endfunction endclass
  base h[4]; last l; plain p; mid m; int c, n;
  initial begin
    h[0] = new(1); m = new(1); h[1] = m; l = new; h[2] = l; p = new; h[3] = p;
    foreach (h[i]) begin h[i].x = i; h[i].y = 1; end
    repeat (2) begin #1 clk = 1; #1 clk = 0; end
    foreach (h[i]) begin
      $write("%0d %.2f x %.2f y %.2f xy %.2f r %.2f goal %0d", i, h[i].g.get_inst_coverage(),
             h[i].g.x.get_inst_coverage(), h[i].g.y.get_inst_coverage(),
             h[i].g.xy.get_inst_coverage(), h[i].g.r.get_inst_coverage(), h[i].g.option.goal);
      void'(h[i].g.get_coverage(c, n));
      $display(" type %.2f %0d/%0d %0d %s", h[i].g.get_coverage(), c, n,
               h[i].g.type_option.weight, h[i].g.type_option.comment);
    end
    h[1].g.type_option.weight = 5;
    foreach (h[i]) $write("%0d ", h[i].g.type_option.weight);
    $display("z %.2f xyz %.2f", l.g.z.get_inst_coverage(), l.g.xyz.get_inst_coverage());
  end""", 0, ["0 38.33 x 33.33 y 25.00 xy 8.33 r 100.00 goal 51 type 38.33 5/24 3 base",
              "1 36.67 x 25.00 y 25.00 xy 8.33 r 100.00 goal 51 type 36.67 10/50 3 mid",
              "2 45.83 x 25.00 y 100.00 xy 8.33 r 100.00 goal 51 type 45.83 7/32 3 mid",
              "3 36.67 x 25.00 y 25.00 xy 8.33 r 100.00 goal 52 type 36.67 10/50 3 mid",
              "3 5 3 5 z 50.00 xyz 12.50"], ""),
    "guards": ("""bit clk;
  class base; bit [1:0] v; bit on = 1;
    covergroup g @(posedge clk iff on); v: coverpoint v; endgroup
    function new(); g = new; endfunction endclass
  class derived extends base; bit e;
    covergroup extends g; e: coverpoint e iff (v == 1); endgroup endclass
  base a; derived b;
  initial begin a = new; b = new;
    repeat (4) begin #1 clk = 1; #1 clk = 0; a.v++; b.v++; b.e = !b.e; a.on = a.v < 2; end
    $display("%.2f %.2f %.2f %.2f", a.g.get_inst_coverage(), b.g.get_inst_coverage(),
             b.g.v.get_inst_coverage(), b.g.e.get_inst_coverage()); end""",
               0, ["50.00 75.00 100.00 50.00"], ""),
    "sample_arguments": ("""class base;
    covergroup g with function sample(int x, string s, bit [1:0] k);
      x: coverpoint x { bins one = {1}; bins two = {2}; }
      k: coverpoint k iff (s == "yes"); endgroup
    function new(); g = new; endfunction
    function void go(int x, string s, bit [1:0] k); g.sample(x, s, k); endfunction endclass
  class derived extends base;
    covergroup extends g; big: coverpoint (x > 1) iff (s == "yes"); endgroup endclass
  base h; derived b;
  initial begin b = new; h = b;
    h.go(1, "yes", 2); h.g.sample(2, "no", 3); b.g.sample(.s("yes"), .k(0), .x(9));
    $display("%.2f %.2f %.2f %.2f", h.g.get_inst_coverage(), b.g.x.get_inst_coverage(),
             b.g.k.get_inst_coverage(), b.g.big.get_inst_coverage()); end""",
                         0, ["83.33 100.00 50.00 100.00"], ""),
    # The constructor of the derived class constructs the instance again.
    "constructed_twice": (f"""class base; bit [1:0] v; covergroup g; v: coverpoint v; endgroup
    function new(); g = new; g.sample(); endfunction endclass
  class derived extends base; bit e; covergroup extends g; e: coverpoint e; endgroup
    function new(); super.new(); g = new; e = 1; g.sample(); endfunction endclass
  derived b; base h;
  initial begin b = new; h = b; h.v = 2; h.g.sample();
    $display("%.2f %.2f", b.g.get_inst_coverage(), b.g.get_coverage()); end""",
                          0, ["50.00 43.75"], ""),
    "constructed_below": ("""class base; bit [1:0] v; covergroup g; v: coverpoint v; endgroup endclass
  class derived extends base; bit e; covergroup extends g; e: coverpoint e; endgroup
    function new(); g = new; endfunction endclass
  derived b; base h;
  initial begin b = new; h = b; h.g.sample(); $display("%.2f", h.g.get_inst_coverage()); end""",
                          0, ["37.50"], ""),
    # Without an instance the class of the object still gives the type.
    "no_instance": ("""class base; bit [1:0] v; covergroup g; v: coverpoint v; endgroup endclass
  class derived extends base; covergroup extends g; type_option.weight = 0; endgroup endclass
  base a, h; derived b;
  initial begin a = new; b = new; h = b;
    $display("%.2f %.2f %0d %0d", a.g.get_coverage(), h.g.get_coverage(),
             a.g.type_option.weight, h.g.type_option.weight); end""", 0, ["0.00 0.00 1 0"], ""),
    "null_object": (BASE + DERIVED + """base h;
  initial begin h.g.sample(); $display("no"); end""", 2, [], "null"),
    # A class that inherits the covergroup, and one that extends it by nothing.
    "types": (BASE + """class derived extends base; covergroup extends g; endgroup endclass
  class other extends base; bit [2:0] z; endclass
  base a; derived b; other c;
  initial begin a = new; b = new; c = new;
    b.g.sample(); a.g.sample(); a.v = 1; a.g.sample(); c.g.sample();
    $display("%.2f %.2f %.2f %.2f %.2f", a.g.get_inst_coverage(), b.g.get_inst_coverage(),
             a.g.get_coverage(), b.g.get_coverage(), c.g.get_coverage()); end""",
              0, ["50.00 25.00 37.50 25.00 37.50"], ""),
    "overall": (BASE + """class derived extends base;
    covergroup extends g; type_option.weight = 3; endgroup endclass
  base a; derived b;
  initial begin a = new; b = new; repeat (4) begin b.g.sample(); b.v++; end a.g.sample();
    $display("%.2f", $get_coverage()); end""", 0, ["81.25"], ""),
    "merged": ("""class base; bit [1:0] v;
    covergroup g; type_option.merge_instances = 1; v: coverpoint v; endgroup
    function new(); g = new; endfunction endclass
  """ + DERIVED + """base a; derived b, c;
  initial begin a = new; b = new; c = new; c.v = 1; c.e = 1;
    b.g.sample(); c.g.sample(); a.g.sample();
    $display("%.2f %.2f %.2f", a.g.get_coverage(), b.g.get_coverage(), c.g.v.get_coverage()); end""",
               0, ["25.00 75.00 50.00"], ""),
    # The point that only the base cross reads is not in a merged type either.
    "merged_overridden": (f"""class base; bit [1:0] v; bit w;
    covergroup g; type_option.merge_instances = 1; v: coverpoint v; w: coverpoint w;
      vw: cross v, w; endgroup
    {NEW} endclass
  class derived extends base;
    covergroup extends g; v: coverpoint v {{ bins all = {{[0:3]}}; }} endgroup endclass
  derived b = new, c = new;
  initial begin b.g.sample(); c.v = 1; c.g.sample(); $display("%.2f", b.g.get_coverage()); end""",
                          0, ["58.33"], ""),
    "stopped": (f"""class base; bit [1:0] v; covergroup g; v: coverpoint v; endgroup
    {NEW} function void off(); g.stop(); endfunction endclass
  class derived extends base; bit e; covergroup extends g; e: coverpoint e; endgroup
    function void pause(); g.e.stop(); endfunction endclass
  base h; derived b;
  initial begin b = new; h = b;
    b.pause(); h.g.sample(); $display("%.2f", h.g.get_inst_coverage());
    h.off(); h.v = 1; h.g.sample(); $display("%.2f", h.g.get_inst_coverage());
    h.g.start(); h.g.sample(); $display("%.2f", h.g.get_inst_coverage());
    h.g.set_inst_name("me"); $display("%s", b.g.option.name); end""",
                0, ["12.50", "12.50", "25.00", "me"], ""),
    "super_and_virtual": (f"""class base; bit [1:0] v; covergroup g; v: coverpoint v; endgroup
    {NEW} virtual function void take(); g.sample(); endfunction endclass
  class derived extends base; bit e; covergroup extends g; e: coverpoint e; endgroup
    virtual function void take();
      super.take(); v = 1; this.g.sample(); e = 1; v = 2; super.g.sample(); endfunction endclass
  base h; derived b;
  initial begin b = new; h = b; h.take(); $display("%.2f", h.g.get_inst_coverage()); end""",
                          0, ["87.50"], ""),
    "item_options": ("""class base; bit [1:0] v;
    covergroup g; v: coverpoint v { type_option.weight = 2; option.weight = 7; } endgroup
    function new(); g = new; endfunction endclass
  class derived extends base; covergroup extends g;
      v: coverpoint v { type_option.weight = 5; type_option.comment = "d"; option.weight = 9; }
    endgroup endclass
  base a, h; derived b;
  initial begin a = new; b = new; h = b;
    $display("%0d %0d %s %0d %0d", a.g.v.type_option.weight, h.g.v.type_option.weight,
             h.g.v.type_option.comment, a.g.v.option.weight, h.g.v.option.weight);
    h.g.v.type_option.weight = 6;
    $display("%0d %0d %0d", a.g.v.type_option.weight, h.g.v.type_option.weight,
             b.g.v.type_option.weight); end""", 0, ["2 5 d 7 9", "2 6 6"], ""),
    "real_interval": ("""class base; real r;
    covergroup g; type_option.real_interval = 0.5; r: coverpoint r { bins b[] = {[0.0:2.0]}; }
    endgroup
    function new(); g = new; endfunction endclass
  class derived extends base;
    covergroup extends g; type_option.real_interval = 1.0; endgroup endclass
  base a, h; derived b; int c, n, m;
  initial begin a = new; b = new; h = b;
    void'(a.g.get_inst_coverage(c, n)); void'(h.g.get_inst_coverage(c, m));
    $display("%.1f %.1f %0d %0d", a.g.type_option.real_interval, h.g.type_option.real_interval,
             n, m); end""", 0, ["0.5 1.0 4 2"], ""),
    # A point does not override a cross, nor a cross a point.
    "point_named_as_cross": (f"""class base; bit [1:0] v; bit w;
    covergroup g; v: coverpoint v; w: coverpoint w; x: cross v, w; endgroup
    {NEW} endclass
  class derived extends base; bit e; covergroup extends g; x: coverpoint e; endgroup endclass
  base h; derived b; int c, n;
  initial begin b = new; h = b; h.g.sample(); void'(h.g.get_inst_coverage(c, n));
    $display("%.2f %.2f %0d/%0d", h.g.x.get_inst_coverage(), b.g.x.get_inst_coverage(), c, n);
  end""", 0, ["12.50 50.00 4/16"], ""),
    # What the overridden point calls illegal is legal in the derived
    # covergroup; its cross still leaves it out.
    "overridden_illegal": (f"""class base; bit [1:0] v; bit w;
    covergroup g; v: coverpoint v {{ illegal_bins bad = {{3}}; bins ok[] = {{[0:2]}};
        illegal_bins back = (2 => 0); illegal_bins others = default; }}
      w: coverpoint w; vw: cross v, w; endgroup
    {NEW} endclass
  class derived extends base; covergroup extends g; v: coverpoint v; endgroup endclass
  base a; derived b;
  initial begin a = new; b = new;
    b.v = 3; b.g.sample(); b.v = 2; b.g.sample(); b.v = 0; b.w = 1; b.g.sample();
    $display("%.2f %.2f %.2f", b.g.get_inst_coverage(), b.g.v.get_inst_coverage(),
             b.g.vw.get_inst_coverage());
    a.v = 3; a.g.sample(); $display("no"); end""",
                           2, ["69.44 75.00 33.33"], "illegal coverage bin 'bad' matched"),
    # The same for the values that no bin of the overridden point names.
    "overridden_illegal_default": (f"""class base; bit [1:0] v; bit w;
    covergroup g; v: coverpoint v {{ bins ok[] = {{[0:1]}}; illegal_bins others = default; }}
      w: coverpoint w; vw: cross v, w; endgroup
    {NEW} endclass
  class derived extends base; covergroup extends g; v: coverpoint v; endgroup endclass
  base a; derived b;
  initial begin a = new; b = new;
    b.v = 2; b.g.sample(); b.v = 1; b.w = 1; b.g.sample();
    $display("%.2f %.2f %.2f", b.g.get_inst_coverage(), b.g.v.get_inst_coverage(),
             b.g.vw.get_inst_coverage());
    a.v = 2; a.g.sample(); $display("no"); end""",
                                   2, ["58.33 50.00 25.00"], "'others'"),
    # An option of the overridden point is not evaluated in the derived one.
    "overridden_option": ("""class base; bit [1:0] v; bit w;
    covergroup g(int n); v: coverpoint v { option.weight = n; } w: coverpoint w; vw: cross v, w;
    endgroup
    function new(int n); g = new(n); endfunction endclass
  class derived extends base; covergroup extends g; v: coverpoint v; endgroup
    function new(int n); super.new(n); endfunction endclass
  int minus = -1; base a; derived b;
  initial begin b = new(minus); b.g.sample(); $display("%.2f", b.g.get_inst_coverage());
    a = new(minus); $display("no"); end""", 2, ["29.17"], "weight"),
    "package": ("""import p::*;
  class derived extends base; bit e;
    covergroup extends g; e: coverpoint e; ev: cross e, v; endgroup endclass
  base h; derived b;
  initial begin b = new; h = b; h.g.sample(); $display("%.2f", h.g.get_inst_coverage()); end""",
                0, ["29.17"], ""),
}
PACKAGE = f"package p;\n  {BASE}\nendpackage\n"
# A point that a derived covergroup overrides and a cross of the base reads.
OVERRIDDEN = f"""module top;
  class base; bit [1:0] v; bit w;
    covergroup g; v: coverpoint v; w: coverpoint w; vw: cross v, w; endgroup
    {NEW} endclass
  class derived extends base;
    covergroup extends g; v: coverpoint v {{ bins all = {{[0:3]}}; }} endgroup endclass
  derived b = new;
  initial b.g.sample();
endmodule
"""
# A base whose declaration breaks a rule is reported once, also when only the
# derived class uses it. The placeholder stands for what constructs the base.
WRONG_BASE = """module top;
  {virtual}class base #(int W = 2); bit [W-1:0] v; int n;
    covergroup g(ref int m); v: coverpoint v {{ bins b[] = {{[0:m]}}; }} endgroup {new}
  endclass
  class derived extends base #(3);
    covergroup extends g; {point}: coverpoint v; endgroup
    static function int one(); return 1; endfunction endclass
  {use}
endmodule
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("kirimasim", type=lambda p: str(Path(p).resolve()))
    exe = ap.parse_args().kirimasim
    bad, count = [], 0
    with tempfile.TemporaryDirectory() as folder:
        def run(*args):
            return subprocess.run([exe, *args], cwd=folder, capture_output=True, text=True,
                                  timeout=120, check=False)

        def check(what, holds):
            nonlocal count
            count += 1
            if not holds:
                bad.append(what)
        write = lambda name, text: (Path(folder) / name).write_text(text)
        for name, (text, code, lines, error) in CASES.items():
            write("x.sv", (PACKAGE if name == "package" else "")
                  + f"module top;\n  {text}\nendmodule\n")
            models = ["x.sv"]
            dump = run("--dump-sir=1", "x.sv")
            if dump.returncode == 0:
                write("x.sir", dump.stdout)
                models.append("--load-sir=x.sir")
            for tier in ("vm", "native"):
                for model in models:
                    ran = run(f"--tier={tier}", model)
                    check(f"{name} {tier} {model}: exit code {ran.returncode}, "
                          f"{ran.stdout.splitlines()} {ran.stderr[-300:]}",
                          ran.returncode == code and ran.stdout.splitlines() == lines
                          and error in ran.stderr)
        for point in ("v", "w"):
            for what, parts in (
                    ("constructed", {"virtual": "", "new": "function new(); g = new(n); endfunction",
                                     "use": "derived d = new; initial d.g.sample();"}),
                    ("not constructed", {"virtual": "virtual ", "new": "",
                                         "use": "derived d = new; initial $display(1);"}),
                    ("only static", {"virtual": "virtual ", "new": "",
                                     "use": "initial $display(derived::one());"})):
                write("x.sv", WRONG_BASE.format(point=point, **parts))
                ran = run("x.sv")
                check(f"wrong base, {what}, {point}: exit code {ran.returncode} "
                      f"{ran.stderr[-300:]}",
                      ran.returncode == 2 and ran.stderr.count("error:") == 1
                      and "reads a ref argument" in ran.stderr)
        # The coverage file has the items of the covergroup and no other.
        write("y.sv", OVERRIDDEN)
        ran = run("--coverage=y.json", "y.sv")
        file = json.loads((Path(folder) / "y.json").read_text())
        points = [(p["point"], p["label"], p["bins"]) for p in file["points"]]
        check(f"coverage file: {file['instances']} {points} {ran.stderr[-200:]}",
              [(i["type"], i["items"]) for i in file["instances"]] == [("top.derived::g", 3)]
              and sorted(set(points)) == [(0, "v", 1), (1, "w", 2), (2, "vw", 8)])
        # Its record marks the point that only the cross reads.
        dump = run("--dump-sir=1", "y.sv").stdout
        mark = 'text{text="only in crosses";}'
        check(f"{dump.count(mark)} points are only in crosses", dump.count(mark) == 1)
        # The record of the point follows the one of the cross.
        after_cross = dump.index('text{text="v";}', dump.index('text{text="vw";}'))
        for what, text, error in (
                ("a cross", f"{dump[:after_cross]}{mark},{dump[after_cross:]}",
                 "only a point can be only in crosses"),
                ("twice", dump.replace(mark, f"{mark},{mark}"), "coverage")):
            write("z.sir", text)
            ran = run("--load-sir=z.sir")
            check(f"marked {what}: exit code {ran.returncode} {ran.stderr[-300:]}",
                  ran.returncode == 2 and error in ran.stderr)
        # A covergroup that no class extends needs no virtual method.
        write("y.sv", f"module top;\n  {BASE}base a = new;\n  initial a.g.sample();\nendmodule\n")
        check("methods for a covergroup that nothing extends",
              "$covergroup" not in run("--dump-sir=1", "y.sv").stdout)
    for line in bad:
        print(line, file=sys.stderr)
    print(f"covergroups that extend others: {count} runs, {len(bad)} failed")
    return int(bool(bad))


if __name__ == "__main__":
    sys.exit(main())
