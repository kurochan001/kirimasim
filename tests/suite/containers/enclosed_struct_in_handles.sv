/*
:name: enclosed_struct_in_handles
:description: Containers of structures in other types: objects in such containers, in copies and through many collections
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
:expected_stdout: @enclosed_struct_in_handles.expected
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
  class box;
    int v; rows_t r;
    function new(int x); v = x; r[1].push_back(mk(x)); endfunction
  endclass
  typedef struct { box h; } cell_t;
  typedef struct { cell_t q[$]; cell_t m[int]; } hold_t;
  hold_t g[2];
  box b;
  int sum;
  initial begin
    for (int i = 0; i < 3000; ++i) begin
      b = new(i);
      g[i % 2].q.push_back('{b});
      g[1 - i % 2].m[i % 7].h = b;
      if (g[i % 2].q.size() > 20) void'(g[i % 2].q.pop_front());
    end
    foreach (g[i]) begin
      foreach (g[i].q[j]) sum += g[i].q[j].h.v + g[i].q[j].h.r[1][0].n;
      $display("%0d %0d %0d %s", sum, g[i].q.size(), g[i].m.num(), g[i].m[3].h.r[1][0].s);
    end
    b = new g[1].q[0].h; b.r[1][0].n = -1; b.r[0].push_back(mk(4));
    $display("%0d %0d %0d", g[1].q[0].h.r[1][0].n, g[1].q[0].h.r[0].size(), b.r[0].size());
  end
endmodule
