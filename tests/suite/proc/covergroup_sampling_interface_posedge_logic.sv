/*
:name: covergroup_sampling_interface_posedge_logic
:description: posedge covergroup samples in a interface
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 19.5 19.7
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_covergroup_sampling_matrix.py@1
:top_module: top
:expected_stdout: @covergroup_sampling_interface_posedge_logic.expected
*/
interface bus;
  logic clk, gate;
  logic signed [2:0] datum;
  covergroup measure @(posedge clk);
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
    datum = -3; clk = 1'bz; datum = 0; clk = 1; clk = 0;
    ratio = instance_group.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    datum = 1; clk = 1'bz; datum = -1; clk = 1; clk = 0;
    ratio = instance_group.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    instance_group.stop();
    datum = 0; clk = 1'bz; datum = 2; clk = 1; clk = 0;
    instance_group.start();
    gate = 1'bx;
    datum = 0; clk = 1'bz; datum = 2; clk = 1; clk = 0;
    ratio = instance_group.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    gate = 1;
    datum = 0; clk = 1'bz; datum = 3'bx01; clk = 1; clk = 0;
    ratio = instance_group.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
    datum = 3; clk = 1'bz; datum = -4; clk = 1; clk = 0;
    ratio = instance_group.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);
  endtask
  initial begin
    clk = 0; instance_group = new; exercise();
  end
endinterface
module top; bus b(); endmodule
