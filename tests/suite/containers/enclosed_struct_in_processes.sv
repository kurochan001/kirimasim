/*
:name: enclosed_struct_in_processes
:description: Containers of structures in other types: waits, forks, $monitor, $strobe, assertions and coverage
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
:expected_stdout: @enclosed_struct_in_processes.expected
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
  part_t a[2], p;
  bit k;
  covergroup cg; coverpoint a[1].c.size() { bins one = {1}; bins two = {2}; bins three = {3}; }
  endgroup
  cg c = new;
  assert property (@(posedge k) p.c.size() == 2) $display("two then"); else $display("not two");
  task automatic held();
    part_t w[2];
    w[0].c.push_back(mk(1));
    fork begin #1 w[1].c.push_back(w[0].c[0]); w[1].c[0].n++; $display("%p", w); end join_none
    #2 $display("%0d", w[1].c.size());
  endtask
  initial begin
    #10 wait (a[1].c.size() == 2);
    $display("two at %0t", $time);
  end
  initial begin
    held();
    $strobe("strobe %p", a[0]); a[0].c.push_back(mk(3));
    #1 $monitor("%0t %p", $time, a[1]);
    #1 k = 1;
    #10 a[1].c.push_back(mk(1)); c.sample();
    #1 a[1].k = 5;
    #1 a[1].c.push_back(mk(2)); p.c = a[1].c; k = 0; c.sample();
    #1 a[1].c[0].n = 9; k = 1;
    #1 $display("%0.2f", c.get_inst_coverage());
    $finish;
  end
endmodule
