/*
:name: enclosed_struct_in_created
:description: Containers of structures in other types: a write of a member creates the entries of all the arrays around it
:tags: 7.6
:type: simulation
:lrm: 7.2 7.4 7.5 7.6 7.8 7.10 13.5
:issue: 299
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_enclosed_struct_container_matrix.py@1
:top_module: top
:expected_stdout: @enclosed_struct_in_created.expected
*/
package kinds;
  typedef struct { int n; string s; } item_t;
  typedef item_t list_t[$];
  typedef struct { int k; list_t c; } part_t;
  typedef list_t rows_t[2];
  function automatic item_t mk(int n); return '{n, $sformatf("s%0d", n)}; endfunction
endpackage
import kinds::*;
module top;
  typedef struct { int v; string s; } leaf_t;
  typedef struct { string t; leaf_t m[string]; int n; leaf_t q[$]; } mid_t;
  typedef struct { int a; mid_t w[int]; string z; } deep_t;
  mid_t one[string], two[string][int];
  deep_t three[string];
  typedef struct { mid_t a, b; } pair_t;
  class box; pair_t p[string]; endclass
  box o = new;
  function automatic void shown(string what, mid_t v);
    $display("%s %0d <%s> %0d %0d", what, v.n, v.t, v.m.num(), v.q.size());
  endfunction
  function automatic void put(ref int v); v = 5; endfunction
  task automatic inside_task();
    mid_t y[int][string];
    y[2]["b"].m["c"].s = "d"; y[2]["b"].m["c"].v++; y[2]["a"].q.push_back('{1, "e"});
    $display("%0d %0d %0d %p", y.num(), y[2].num(), y.exists(1), y);
  endtask
  initial begin
    one["x"].m["y"].v = 1;
    shown("member", one["x"]); $display("%0d %p", one.num(), one);
    one["z"].q.push_back('{2, "f"});
    shown("queue", one["z"]); $display("%0d %0d", one.num(), one["z"].m.exists("y"));
    put(one["r"].m["y"].v);
    shown("ref", one["r"]); $display("%0d %p", one.num(), one["r"].m);
    two["x"][3].m["y"].s = "g";
    shown("two keys", two["x"][3]); $display("%0d %0d %p", two.num(), two["x"].num(), two);
    two["x"][3].m["w"].v = 4;
    shown("again", two["x"][3]); $display("%0d %p", two["x"].num(), two["x"][3].m);
    three["x"].w[1].m["y"].v = 6;
    shown("three deep", three["x"].w[1]);
    $display("%0d %0d <%s> %p", three.num(), three["x"].a, three["x"].z, three);
    three["x"].w[2].m["y"].v = 7; three["u"].w[2].n = 8;
    $display("%0d %0d %0d %0d", three.num(), three["x"].w.num(), three["u"].w.num(),
             three["u"].w[2].m.num());
    o.p["x"].b.m["y"].v = 9;
    shown("property", o.p["x"].b); shown("beside", o.p["x"].a);
    $display("%0d %p", o.p.num(), o.p["x"].b.m);
    inside_task();
  end
endmodule
