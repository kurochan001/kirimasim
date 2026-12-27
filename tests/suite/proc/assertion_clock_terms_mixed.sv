/*
:name: assertion_clock_terms_mixed
:description: clocks of properties and clocking blocks by expressions, elements, events and lists
:tags: proc assertion
:type: simulation
:lrm: 1800-2023 9.4.2 14.3 16.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @assertion_clock_terms_mixed.expected
*/
`timescale 1ns/1ns
module top;
  logic a = 0, b = 0, en = 1, d = 0; event ev, evs[2]; logic [1:0] w[2];
  int n[8];
  clocking cb @(posedge (a ^ b)); input d; endclocking
  clocking ce @(ev); input d; endclocking
  clocking cl @(ev or posedge a); default input #2; input d; endclocking
  p0: cover property (@(posedge (a ^ b)) d) n[0]++;
  p1: cover property (@(ev iff en) d) n[1]++;
  p2: cover property (@(ev or negedge a) d) n[2]++;
  p3: cover property (@(evs[1]) d) n[3]++;
  p4: cover property (@(posedge w[1][0]) d ##1 !d) n[4]++;
  p5: cover property (@(cb or ev) d) n[5]++;
  p6: cover property (@(ce) d) n[6]++;
  p7: cover property (@(a + b) d) n[7]++;
  always @(cb) $display("%0t cb %b", $time, cb.d);
  always @(ce) $display("%0t ce %b", $time, ce.d);
  always @(cl) $display("%0t cl %b", $time, cl.d);
  initial begin
    w[1] = 0;
    #5 d = 1; a = 1;            // xor up: d sampled 0
    #5 b = 1;                   // xor down
    #5 b = 0; d = 0;            // xor up: d 1
    #5 -> ev; -> evs[1]; w[1] = 1;
    #5 d = 1;
    #5 -> ev; d = 0; -> evs[1];
    #5 d = 1;
    #1 en = 0; w[1] = 0;
    #4 -> ev; w[1] = 1; a = 0;
    #5 d = 0;
    #5 w[1] = 0;
    #5 w[1] = 1;
    #1 $display("%p", n);
  end
endmodule
