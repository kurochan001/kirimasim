/*
:name: assertion_clock_terms_instances
:description: clocks by expressions in two instances, in one of two clocks, as a formal argument and with a history
:tags: proc assertion
:type: simulation
:lrm: 1800-2023 14.12 16.9.3 16.13 16.16
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @assertion_clock_terms_instances.expected
*/
`timescale 1ns/1ns
module leaf(input logic a, b);
  event ev;
  sequence both; @(posedge a) 1 ##1 b; endsequence
  int n[4];
  default clocking dc @(posedge (a & b)); endclocking
  p0: cover property (a) n[0]++;
  p1: cover property (@(both) 1) n[1]++;
  // Two clocks, one of them an expression.
  p2: cover property (@(posedge a) 1 |=> @(posedge (a & b)) 1) n[2]++;
  property pp(event c); @(c) b; endproperty
  p3: cover property (pp(posedge (a ^ b))) n[3]++;
endmodule
module top;
  logic a = 0, b = 0; int k, m;
  leaf l(a, b);
  leaf r(b, a);
  event e; class holder; event ev; endclass
  // An event variable assigned later.
  event f;
  p4: cover property (@(e iff k > 1) 1) m++;
  int past_ok;
  p5: assert property (@(posedge (a | b)) $time > 5 |-> $past(k) < k) past_ok++; else $display("%0t past %0d now %0d", $time, $past(k), $sampled(k));
  always #5 k++;
  initial begin
    repeat (4) begin
      #5 a = 1; #1 b = 1; #1 a = 0; -> e; #1 b = 0;
    end
    #1 $display("%p %p %0d %0d", l.n, r.n, m, past_ok);
    $finish;
  end
endmodule
