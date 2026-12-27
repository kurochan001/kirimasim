/*
:name: covergroup_strobe_stop
:description: a strobed covergroup reads its guards and stop() at the end of the time step
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 19.7.1 19.8
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_strobe_stop.expected
*/
module top;
  bit clk, use_it;
  int v;
  covergroup watch(int limit) @(posedge clk);
    type_option.strobe = 1;
    low: coverpoint v iff (use_it) {bins b[] = {[0 : 3]};}
    high: coverpoint v > limit {bins yes = {1};}
  endgroup
  watch one = new(2), two = new(5);
  function void show;
    $display("%0.1f %0.1f %0.1f %0.1f", one.low.get_inst_coverage(), one.high.get_inst_coverage(),
             two.low.get_inst_coverage(), two.high.get_inst_coverage());
  endfunction
  initial begin
    v = 1;
    clk = 1;
    use_it = 1;
    #1 show();
    clk = 0;
    #1 clk = 1;
    v = 3;
    two.stop();
    #1 show();
    two.start();
    clk = 0;
    #1 clk = 1;
    v = 9;
    use_it = 0;
    #1 show();
  end
endmodule
