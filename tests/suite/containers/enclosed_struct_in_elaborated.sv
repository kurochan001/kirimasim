/*
:name: enclosed_struct_in_elaborated
:description: Containers of structures in other types: parameters, constant functions, ports, generate blocks and packages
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
:expected_stdout: @enclosed_struct_in_elaborated.expected
*/
package kinds;
  typedef struct { int n; string s; } item_t;
  typedef item_t list_t[$];
  typedef struct { int k; list_t c; } part_t;
  typedef list_t rows_t[2];
  function automatic item_t mk(int n); return '{n, $sformatf("s%0d", n)}; endfunction
endpackage
import kinds::*;
package store; import kinds::*; part_t p = '{1, '{mk(2)}}; rows_t r; endpackage
interface bus; part_t p; rows_t r; endinterface
module fixed #(part_t P = '{3, '{'{1, "a"}}}) ();
  part_t v = P;
  initial #1 $display("fixed %p %0d", v, P.c.size());
endmodule
module joined(ref part_t p, ref rows_t r);
  initial begin #2 p.c.push_back(mk(7)); r[1].push_back(mk(8)); end
endmodule
module top;
  function automatic int total(int n);
    part_t p[2];
    for (int i = 0; i < n; i++) p[i % 2].c.push_back(mk(i));
    return 10 * p[0].c.size() + p[1].c[$].n;
  endfunction
  localparam int L = total(5);
  localparam part_t R = '{8, '{'{1, "a"}, '{2, "b"}}};
  part_t a = '{5, '{}};
  rows_t b = '{R.c, '{}};
  bus i();
  virtual bus v = i;
  fixed f();
  fixed #('{4, '{'{2, "b"}, '{3, "c"}}}) g();
  joined j(a, b);
  for (genvar n = 0; n < 2; n++) begin : made
    part_t p;
    initial begin p.k = n; p.c.push_back(mk(n + 5)); #3 $display("made %p", p); end
  end
  initial begin
    $display("%0d %0d %p", L, total(4), R);
    v.p.k = 2; v.p.c.push_back(mk(1)); v.r[1].push_back(mk(2)); v.r[1][0].s = {v.r[1][0].s, "x"};
    $display("%p %p %0d", i.p, i.r, v.p.c[0].n);
    foreach (v.r[x, y]) $display("%0d %0d %s", x, y, v.r[x][y].s);
    store::p.c.push_back(mk(3)); store::r[1] = store::p.c;
    $display("%p %0d %s", store::p, store::r[0].size(), store::r[1][1].s);
    $display("%0d", made[1].p.c.size());
    #2 #0 $display("%p %p", a, b);
  end
endmodule
