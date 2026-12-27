/*
:name: enclosed_struct_in_defaults
:description: Containers of structures in other types: declared defaults of members, in every place and by every way to begin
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
:expected_stdout: @enclosed_struct_in_defaults.expected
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
  typedef struct { int k = 4; item_t c[$] = '{'{1, "a"}, '{2, "b"}}; item_t m[string]; } own_t;
  typedef struct { own_t p[2]; item_t w[1:0][] = '{'{'{3, "c"}}, '{}}; } whole_t;
  function automatic own_t twice(int k); twice.k = k; twice.c = {twice.c, twice.c}; endfunction
  class box;
    own_t p, q[2];
    whole_t w;
    static own_t s;
    const own_t r = twice(9);
  endclass
  own_t mp, mq[2];
  whole_t mw;
  box o = new;
  function own_t static_result(); endfunction
  function automatic whole_t result(); endfunction
  task automatic local_ones();
    own_t p, q[2];
    whole_t w;
    $display("%p", p); $display("%p", q); $display("%p", w);
    p.c.push_back('{7, "z"}); q[1].c.delete();
    $display("%0d %0d %0d", p.c.size(), q[0].c.size(), q[1].c.size());
  endtask
  initial begin
    $display("%p", o.p); $display("%p", o.q); $display("%p", o.w);
    $display("%p", box::s); $display("%0d %0d %s", o.r.k, o.r.c.size(), o.r.c[3].s);
    $display("%p", mp); $display("%p", mq); $display("%p", mw);
    $display("%p", static_result()); $display("%p", result());
    repeat (2) local_ones();
    begin
      automatic own_t x = '{1, '{}, '{"q": '{5, "v"}}};
      automatic box n = new o;
      $display("%p", x);
      n.p.c.push_back('{8, "y"});
      $display("%0d %0d", n.p.c.size(), o.p.c.size());
    end
  end
endmodule
