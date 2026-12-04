/*
:name: assert_control_deferred_assert_lock
:description: the assertion control tasks on a deferred assert (lock)
:tags: proc assert
:type: simulation
:lrm: 1800-2023 20.11 16.14.8 12.4.2
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_assertion_control_matrix.py@1
:top_module: top
:expected_stdout: @assert_control_deferred_assert_lock.expected
:expected_stderr: @assert_control_deferred_assert_lock.stderr
*/
module leaf #(int K = 0) (input bit clk, a, b);
  int passes, fails, n;
  function void hit(bit pass);
    if (pass) passes++;
    else fails++;
  endfunction
  always @(posedge clk) begin
    s: assert #0 (a) hit(1); else hit(0);
  end
endmodule

module mid #(int K = 0) (input bit clk, a, b);
  int passes, fails, n;
  function void hit(bit pass);
    if (pass) passes++;
    else fails++;
  endfunction
  always @(posedge clk) begin
    s: assert #0 (a) hit(1); else hit(0);
  end
  leaf #(K + 1) w(clk, a, b);
endmodule

module top;
  bit clk, a, b;
  mid #(1) u1(clk, a, b);
  mid #(3) u2(clk, a, b);
  initial begin
    automatic bit [1:0] trace [12] = '{2'b11, 2'b01, 2'b10, 2'b11, 2'b01, 2'b00, 2'b11, 2'b01, 2'b11, 2'b10, 2'b01, 2'b11};
    foreach (trace[i]) begin
      {a, b} = trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("top.u1.s %0d %0d", u1.passes, u1.fails);
    $display("top.u1.w.s %0d %0d", u1.w.passes, u1.w.fails);
    $display("top.u2.s %0d %0d", u2.passes, u2.fails);
    $display("top.u2.w.s %0d %0d", u2.w.passes, u2.w.fails);
  end
  initial begin
    #22 $assertcontrol(1, 255, 7, 0, top.u1);
    #10 $assertcontrol(4);
    #30 $assertcontrol(2, 255, 7, 0, top.u1);
    #10 $assertcontrol(4);
    #20 $assertcontrol(3);
  end
endmodule
