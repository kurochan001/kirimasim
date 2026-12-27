/*
:name: enclosed_struct_in_streams
:description: Containers of structures in other types: bit-streams, $bits, formatting and scanning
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
:expected_stdout: @enclosed_struct_in_streams.expected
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
  typedef struct { byte a; byte b; } pair_t;
  typedef struct { byte n; pair_t c[$]; } flat_t;
  flat_t f, g[2];
  bit [7:0] b[$], d[];
  part_t p;
  string s;
  int n;
  initial begin
    d = '{1, 2, 3, 4, 5};
    f = flat_t'(d);
    $display("%p %0d", f, $bits(f));
    g[1] = f; g[1].c.push_back('{6, 7});
    b = {>>{g}};
    $display("%p", b);
    b = {<<8{g[1]}};
    $display("%p", b);
    p.k = 1; p.c.push_back(mk(1)); p.c.push_back(mk(2));
    s = $sformatf("%p|%0p", p, p.c); $display("%s", s);
    n = $sscanf("12 ab", "%d %s", p.c[1].n, p.c[0].s);
    $display("%0d %p", n, p);
  end
endmodule
