/*
:name: coverage_auto_default_eight_explicit
:description: Automatic coverage bin boundaries for default_eight_explicit
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.5.3 19.7
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_coverage_bins_matrix.py@1
:top_module: top
:expected_stdout: @coverage_auto_default_eight_explicit.expected
*/
module top;
  logic [7:0] datum;
  bit clk;
  covergroup measured;
    option.per_instance = 1;
    band: coverpoint datum { option.at_least = 2; }
  endgroup
  measured g;
  initial begin
    int n, total; real r;
    g = new;
    datum = 8'h0; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 8'h3; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 8'h80; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 8'h83; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 8'hfc; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 8'hff; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 'x; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 'z; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 8'h0; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 8'hff; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
  end
endmodule
