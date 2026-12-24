/*
:name: checker_names
:description: the scope of a checker instance in %m, and $assertoff on an instance that holds checkers
:tags: proc
:type: simulation
:lrm: 1800-2023 17.3 20.11 21.2.1.6
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @checker_names.expected
*/
// The three instances get their events at different times. An assertion in a
// checker belongs to every scope around the checker.
checker watch(bit x, bit clk);
  always_comb if (x) $display("%0t %m", $time);
  outside: assert property (@(posedge clk) x) $display("%0t %m", $time);
  if (1) begin : inner
    assert property (@(posedge clk) x) $display("%0t %m", $time);
  end
endchecker
module child(input bit x, clk);
  watch w(x, clk);
endmodule
module top;
  bit [2:0] clk, x;
  child c(x[0], clk[0]);
  for (genvar i = 0; i < 2; i++) begin : g
    watch w(x[i + 1], clk[i + 1]);
  end
  initial begin
    for (int i = 0; i < 3; i++) begin
      #5 x[i] = 1;
      #5 clk[i] = 1;
      #5 clk[i] = 0;
    end
    $assertoff(0, top.c);
    for (int i = 0; i < 2; i++) begin
      #5 clk[i] = 1;
      #5 clk[i] = 0;
    end
    $assertoff(0, top);
    #5 clk = 7;
    #5 $finish;
  end
endmodule
