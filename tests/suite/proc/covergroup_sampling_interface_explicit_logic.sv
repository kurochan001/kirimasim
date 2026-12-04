/*
:name: covergroup_sampling_interface_explicit_logic
:description: explicit covergroup samples in a interface
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 19.5 19.7
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_covergroup_sampling_matrix.py@1
:top_module: top
:expected_stdout: @covergroup_sampling_interface_explicit_logic.expected
*/
interface bus;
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
  measure instance_group;
  task exercise();
    int hit, total;
    real ratio;
    gate = 1;
    datum = -3; instance_group.sample(); datum = 0; instance_group.sample();
    ratio = instance_group.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    datum = 1; instance_group.sample(); datum = -1; instance_group.sample();
    ratio = instance_group.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    instance_group.stop();
    datum = 0; instance_group.sample(); datum = 2; instance_group.sample();
    instance_group.start();
    gate = 1'bx;
    datum = 0; instance_group.sample(); datum = 2; instance_group.sample();
    ratio = instance_group.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    gate = 1;
    datum = 0; instance_group.sample(); datum = 3'bx01; instance_group.sample();
    ratio = instance_group.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    datum = 3; instance_group.sample(); datum = -4; instance_group.sample();
    ratio = instance_group.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
  endtask
  initial begin
    clk = 0; instance_group = new; exercise();
  end
endinterface
module top; bus b(); endmodule
