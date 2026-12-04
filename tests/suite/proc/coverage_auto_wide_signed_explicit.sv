/*
:name: coverage_auto_wide_signed_explicit
:description: Automatic coverage bin boundaries for wide_signed_explicit
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.5.3 19.7
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_coverage_bins_matrix.py@1
:top_module: top
:expected_stdout: @coverage_auto_wide_signed_explicit.expected
*/
module top;
  logic signed [64:0] datum;
  bit clk;
  covergroup measured;
    option.per_instance = 1;
    option.auto_bin_max = 5;
    band: coverpoint datum { option.at_least = 2; }
  endgroup
  measured g;
  initial begin
    int n, total; real r;
    g = new;
    datum = 65'h10000000000000000; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 65'h16666666666666665; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 65'h1cccccccccccccccc; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 65'h3333333333333331; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 65'h9999999999999998; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 65'hffffffffffffffff; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 'x; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 'z; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 65'h10000000000000000; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
    datum = 65'hffffffffffffffff; g.sample();
    r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);
  end
endmodule
