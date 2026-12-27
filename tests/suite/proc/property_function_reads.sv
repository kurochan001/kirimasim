/*
:name: property_function_reads
:description: functions that a property calls read variables of a module, a package and an interface as they are now
:tags: proc assertion
:type: simulation
:lrm: 1800-2023 16.5.1 16.6
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @property_function_reads.expected
*/
`timescale 1ns/1ns
package cfg; int limit = 2; endpackage
interface bus; logic en = 0; endinterface
module top;
  bit clk; always #5 clk = !clk;
  int n, m[3], hits; bus b();
  typedef enum {IDLE, RUN} state_t; state_t state;
  // Functions that read variables as they are when they run.
  function automatic bit inlimit(int v); return v < cfg::limit + m[1]; endfunction
  function automatic bit running(); if (state == RUN) return b.en; return 0; endfunction
  function automatic int sum(int v); int t = 0; foreach (m[i]) t += m[i]; return t + v; endfunction
  string seen[4];
  a: cover property (@(posedge clk) inlimit(n)) seen[0] = {seen[0], $sformatf(" %0t", $time)};
  c: cover property (@(posedge clk) running()) seen[1] = {seen[1], $sformatf(" %0t", $time)};
  d: cover property (@(posedge clk) sum(n) == 7) seen[2] = {seen[2], $sformatf(" %0t", $time)};
  e: cover property (@(posedge clk) disable iff (running()) 1) seen[3] = {seen[3], $sformatf(" %0t", $time)};
  always @(posedge clk) begin
    n <= n + 1;
    if (n == 1) begin state <= RUN; b.en <= 1; end
    if (n == 3) cfg::limit <= 9;
    if (n == 4) begin b.en = 0; m[1] <= 2; end
  end
  initial #62 begin foreach (seen[i]) $display("%0d:%s", i, seen[i]); $finish; end
endmodule
