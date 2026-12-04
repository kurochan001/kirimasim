/*
:name: concurrent_property_chain_disable_logic
:description: chain concurrent property attempts and actions
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.5.1 16.12.7 16.14
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_concurrent_property_matrix.py@1
:top_module: top
:expected_stdout: @concurrent_property_chain_disable_logic.expected
*/
module top;
  bit clk, rst, observed_reset;
  int live_data;
  logic req, valid, ack;
  int passes, failures, covers, sum;
  always @(posedge clk) rst <= observed_reset;
  a: assert property (@(posedge clk) disable iff (rst) req |-> valid |-> ack) begin passes++; sum += live_data; end
    else failures++;
  c: cover property (@(posedge clk) disable iff (rst) req |-> valid |-> ack) covers++;
  initial begin
    req = 1'b0; valid = 1'b1; ack = 1'b0;
    rst = 0; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 1; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    req = 1'b1; valid = 1'b1; ack = 1'b0;
    rst = 0; observed_reset = 1; live_data = 0;
    #2 clk = 1; live_data = 2; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    req = 1'b1; valid = 1'b1; ack = 1'b1;
    rst = 0; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 3; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    req = 1'b1; valid = 1'b0; ack = 1'b0;
    rst = 0; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 4; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    rst = 1; rst = 0;
    req = 1'b0; valid = 1'b1; ack = 1'b1;
    rst = 0; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 5; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    req = 1'b1; valid = 1'b1; ack = 1'b1;
    rst = 1; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 6; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    req = 1'b0; valid = 1'b1; ack = 1'b0;
    rst = 0; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 7; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    req = 1'b1; valid = 1'b0; ack = 1'b1;
    rst = 0; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 8; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    rst = 1; rst = 0;
    req = 1'b0; valid = 1'b1; ack = 1'b1;
    rst = 0; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 9; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    req = 1'bx; valid = 1'b1; ack = 1'bz;
    rst = 0; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 10; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    req = 1'b1; valid = 1'bz; ack = 1'bx;
    rst = 0; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 11; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
    req = 1'b1; valid = 1'b1; ack = 1'b1;
    rst = 0; observed_reset = 0; live_data = 0;
    #2 clk = 1; live_data = 12; ack = ~ack;
    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);
    clk = 0;
  end
endmodule
