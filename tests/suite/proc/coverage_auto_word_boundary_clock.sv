/*
:name: coverage_auto_word_boundary_clock
:description: Automatic coverage bin boundaries for word_boundary_clock
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.5.3 19.7
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_coverage_bins_matrix.py@1
:top_module: top
:expected_stdout: @coverage_auto_word_boundary_clock.expected
*/
module top;
  logic [63:0] datum;
  bit clk;
  covergroup measured @(posedge clk);
    option.per_instance = 1;
    option.auto_bin_max = 3;
    band: coverpoint datum { option.at_least = 2; }
  endgroup
  measured g;
  initial begin
    int n, total; real r;
    g = new;
    datum = 64'h0; clk = 1; clk = 0;
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 64'h5555555555555554; clk = 1; clk = 0;
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 64'h5555555555555555; clk = 1; clk = 0;
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 64'haaaaaaaaaaaaaaa9; clk = 1; clk = 0;
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 64'haaaaaaaaaaaaaaaa; clk = 1; clk = 0;
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 64'hffffffffffffffff; clk = 1; clk = 0;
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 'x; clk = 1; clk = 0;
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 'z; clk = 1; clk = 0;
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 64'h0; clk = 1; clk = 0;
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 64'hffffffffffffffff; clk = 1; clk = 0;
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
  end
endmodule
