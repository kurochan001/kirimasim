/*
:name: enclosed_struct_in_randomized
:description: Containers of structures in other types: randomize() leaves such members, which are not random, as they are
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
:expected_stdout: @enclosed_struct_in_randomized.expected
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
  typedef struct { rand bit [3:0] k; list_t c; int n; rand bit [3:0] j[2]; } draw_t;
  class box;
    rand draw_t p, q[2];
    list_t beside[2];
    constraint values { p.k == 5; p.j[1] > 14; foreach (q[i]) q[i].k == i + 7; }
  endclass
  box o = new;
  initial begin
    o.p.c = '{mk(1), mk(2)}; o.p.n = 3; o.q[1].c = '{mk(4)}; o.q[1].n = 6; o.beside[1] = '{mk(5)};
    repeat (3) $display("%0d", o.randomize());
    $display("%0d %p %0d %0d", o.p.k, o.p.c, o.p.n, o.p.j[1]);
    $display("%0d %p %0d", o.q[0].k, o.q[0].c, o.q[0].n);
    $display("%0d %p %0d %p", o.q[1].k, o.q[1].c, o.q[1].n, o.beside);
  end
endmodule
