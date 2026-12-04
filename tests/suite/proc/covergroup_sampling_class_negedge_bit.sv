/*
:name: covergroup_sampling_class_negedge_bit
:description: negedge covergroup samples in a class
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 19.5 19.7
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_covergroup_sampling_matrix.py@1
:top_module: top
:expected_stdout: @covergroup_sampling_class_negedge_bit.expected
*/
class box;
  bit clk, gate;
  bit signed [2:0] datum;
  covergroup measure @(negedge clk);
    option.per_instance = 1;
    type_option.strobe = 0;
    band: coverpoint datum iff (gate) {
      option.at_least = 2;
      bins negative = {[-4:-1]};
      bins zero = {0};
      bins positive = {[1:3]};
    }
  endgroup
  function new(); clk = 1; measure = new; endfunction
  task exercise();
    int hit, total;
    real ratio;
    gate = 1;
    datum = -3; clk = 0; clk = 1; datum = 0; clk = 0; clk = 1;
    ratio = measure.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    datum = 1; clk = 0; clk = 1; datum = -1; clk = 0; clk = 1;
    ratio = measure.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    measure.stop();
    datum = 0; clk = 0; clk = 1; datum = 2; clk = 0; clk = 1;
    measure.start();
    gate = 0;
    datum = 0; clk = 0; clk = 1; datum = 2; clk = 0; clk = 1;
    ratio = measure.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    gate = 1;
    datum = 0; clk = 0; clk = 1; datum = -2; clk = 0; clk = 1;
    ratio = measure.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    datum = 3; clk = 0; clk = 1; datum = -4; clk = 0; clk = 1;
    ratio = measure.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
  endtask
endclass
module top;
  box instance_box;
  initial begin instance_box = new; instance_box.exercise(); end
endmodule
