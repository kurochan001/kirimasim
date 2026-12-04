/*
:name: covergroup_sampling_class_explicit_logic
:description: explicit covergroup samples in a class
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 19.5 19.7
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_covergroup_sampling_matrix.py@1
:top_module: top
:expected_stdout: @covergroup_sampling_class_explicit_logic.expected
*/
class box;
  logic clk, gate;
  logic signed [2:0] datum;
  covergroup measure;
    option.per_instance = 1;
    type_option.strobe = 0;
    band: coverpoint datum iff (gate) {
      option.at_least = 2;
      bins negative = {[-4:-1]};
      bins zero = {0};
      bins positive = {[1:3]};
    }
  endgroup
  function new(); clk = 0; measure = new; endfunction
  task exercise();
    int hit, total;
    real ratio;
    gate = 1;
    datum = -3; measure.sample(); datum = 0; measure.sample();
    ratio = measure.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    datum = 1; measure.sample(); datum = -1; measure.sample();
    ratio = measure.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    measure.stop();
    datum = 0; measure.sample(); datum = 2; measure.sample();
    measure.start();
    gate = 1'bx;
    datum = 0; measure.sample(); datum = 2; measure.sample();
    ratio = measure.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    gate = 1;
    datum = 0; measure.sample(); datum = 3'bx01; measure.sample();
    ratio = measure.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    datum = 3; measure.sample(); datum = -4; measure.sample();
    ratio = measure.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
  endtask
endclass
module top;
  box instance_box;
  initial begin instance_box = new; instance_box.exercise(); end
endmodule
