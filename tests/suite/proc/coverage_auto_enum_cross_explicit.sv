/*
:name: coverage_auto_enum_cross_explicit
:description: Automatic coverage bin boundaries for enum_cross_explicit
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.5.3 19.7
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_coverage_bins_matrix.py@1
:top_module: top
:expected_stdout: @coverage_auto_enum_cross_explicit.expected
*/
module top;
  typedef enum logic signed [3:0] {orange=5, teal=-2, violet=2} paint;
  paint color;
  bit clk, lane;
  covergroup measured;
    option.per_instance = 1;
    colors: coverpoint color { option.auto_bin_max = 1; }
    lanes: coverpoint lane;
    both: cross colors, lanes;
  endgroup
  measured g;
  initial begin
    int a,b,c,d,e,f; real r;
    g = new;
    color = orange; lane = 0; g.sample();
    r = g.colors.get_inst_coverage(a,b); r = g.lanes.get_inst_coverage(c,d);
    r = g.both.get_inst_coverage(e,f); $display("%0d/%0d %0d/%0d %0d/%0d",a,b,c,d,e,f);
    color = teal; lane = 1; g.sample();
    r = g.colors.get_inst_coverage(a,b); r = g.lanes.get_inst_coverage(c,d);
    r = g.both.get_inst_coverage(e,f); $display("%0d/%0d %0d/%0d %0d/%0d",a,b,c,d,e,f);
    color = paint'(8); lane = 0; g.sample();
    r = g.colors.get_inst_coverage(a,b); r = g.lanes.get_inst_coverage(c,d);
    r = g.both.get_inst_coverage(e,f); $display("%0d/%0d %0d/%0d %0d/%0d",a,b,c,d,e,f);
    color = paint'(4'bx010); lane = 1; g.sample();
    r = g.colors.get_inst_coverage(a,b); r = g.lanes.get_inst_coverage(c,d);
    r = g.both.get_inst_coverage(e,f); $display("%0d/%0d %0d/%0d %0d/%0d",a,b,c,d,e,f);
    color = violet; lane = 0; g.sample();
    r = g.colors.get_inst_coverage(a,b); r = g.lanes.get_inst_coverage(c,d);
    r = g.both.get_inst_coverage(e,f); $display("%0d/%0d %0d/%0d %0d/%0d",a,b,c,d,e,f);
    color = teal; lane = 0; g.sample();
    r = g.colors.get_inst_coverage(a,b); r = g.lanes.get_inst_coverage(c,d);
    r = g.both.get_inst_coverage(e,f); $display("%0d/%0d %0d/%0d %0d/%0d",a,b,c,d,e,f);
  end
endmodule
