/*
:name: covergroup_strobe_plain_clock
:description: a strobed covergroup of plain variables on a plain clock samples once, at the end of the step
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 19.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_strobe_plain_clock.expected
*/
module top;
  bit clk;
  bit [2:0] seen;
  covergroup late @(posedge clk);
    type_option.strobe = 1;
    point: coverpoint seen {bins b[] = {[0 : 7]};}
  endgroup
  covergroup now @(posedge clk);
    point: coverpoint seen {bins b[] = {[0 : 7]};}
  endgroup
  late strobed = new;
  now plain = new;
  int covered, total;
  initial begin
    #1 seen = 1; clk = 1; #0 seen = 2; #0 clk = 0; #0 seen = 3; clk = 1; #0 seen = 4;
    #1 seen = 5; clk = 0;
    #1;
    // At 1 the plain covergroup took 1 and 3, the strobed one 4.
    void'(plain.point.get_inst_coverage(covered, total));
    $display("%0d of %0d", covered, total);
    void'(strobed.point.get_inst_coverage(covered, total));
    $display("%0d of %0d", covered, total);
  end
endmodule
