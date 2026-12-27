/*
:name: sampled_values_now
:description: const casts, automatic variables and the end point of a sequence are sampled as they are now
:tags: proc assertion
:type: simulation
:lrm: 1800-2023 16.5.1 16.9.3 16.13.6
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @sampled_values_now.expected
*/
`timescale 1ns/1ns
// Const casts and automatic variables are what they are now (16.5.1).
module top;
  bit clk; int k; int q[$]; string seen[5];
  function automatic void note(int i, string s); seen[i] = {seen[i], " ", s}; endfunction
  a: assert property (@(posedge clk) const'(k) == k) note(0, $sformatf("P%0d,%0d,%0d", $sampled(k), $sampled(const'(k)), $past(const'(k))));
    else note(0, $sformatf("F%0d,%0d,%0d", $sampled(k), $sampled(const'(k)), $past(const'(k))));
  // Two ticks: the cast is read at the tick of its Boolean.
  b: cover property (@(posedge clk) k == 0 ##1 const'(k + 1) == 4) note(1, $sformatf("%0t", $time));
  c: cover property (@(posedge clk) const'(q.size()) > q.size()) note(2, $sformatf("%0t", $time));
  sequence s; @(posedge clk) k == 3; endsequence
  d: cover property (@(posedge clk) $sampled(s.triggered)) note(3, $sformatf("%0t", $time));
  always @(posedge clk) begin
    automatic int i = k + 1;
    q.push_back(k);
    note(4, $sformatf("%0d,%0d,%0b,%0d", $sampled(i), $past(i), $changed(i), $past(k + i)));
  end
  initial begin
    #5 clk = 1; #5 clk = 0; #5 k = 3; clk = 1; #5 clk = 0; #5 k = 4; clk = 1;
    #1 foreach (seen[i]) $display("%0d:%s", i, seen[i]);
    $finish;
  end
endmodule
