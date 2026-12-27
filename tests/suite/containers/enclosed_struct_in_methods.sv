/*
:name: enclosed_struct_in_methods
:description: Containers of structures in other types: array methods, concatenations and patterns of what holds such containers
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
:expected_stdout: @enclosed_struct_in_methods.expected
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
  part_t p[$], r[$];
  rows_t w;
  list_t q;
  int n[$];
  initial begin
    q = {q, mk(1), mk(2)};
    p = '{'{1, q}, '{2, '{}}, '{3, '{q[1]}}};
    p = {p, part_t'{4, q}};
    $display("%p", p);
    r = p.find with (item.c.size() == 2);
    $display("%0d %0d %0d", r.size(), r[0].k, r[1].k);
    n = p.find_index with (item.c.size() == 0); $display("%p", n);
    $display("%0d %0d", p.sum with (item.c.size()), p[0].c.sum with (item.n));
    n = p.map with (item.c.size() * item.k); $display("%p", n);
    w[0] = p[0].c.find with (item.s == "s2");
    w[1] = {w[0], p[0].c[0]};
    $display("%p", w);
    foreach (p[i]) foreach (p[i].c[j]) $write("%0d%0d ", i, j);
    foreach (w[i, j]) $write("%0d%0d ", i, j);
    $display("");
    void'(p.pop_front()); p.insert(1, r[1]); p.delete(0);
    $display("%0d %0d %0d", p.size(), p[0].k, p[0].c[1].n);
    $display("%0d %0d %0d", w[0] == q, r[0].c == q, r[0] != r[1]);
  end
endmodule
