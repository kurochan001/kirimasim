/*
:name: coverage_type_merged_3_individual_shared
:description: Aggregate instance and type coverage counts
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.8 19.11.3
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_coverage_type_matrix.py@1
:top_module: top
:expected_stdout: @coverage_type_merged_3_individual_shared.expected
*/
module top;
  bit [1:0] datum;
  bit lane;
  covergroup measured;
    type_option.merge_instances = 1; option.get_inst_coverage = 1; option.per_instance = 1;
    option.weight = 7;
    cp: coverpoint datum {
      bins values[] = {0, 1, 2};
      option.weight = 2; option.at_least = 3;
    }
    lanes: coverpoint lane {option.weight = 3;}
    pairs: cross cp, lanes {option.weight = 1;}
  endgroup
  covergroup independent;
    type_option.merge_instances = 1; option.get_inst_coverage = 1; option.per_instance = 1;
    option.weight = 7;
    cp: coverpoint datum {
      bins values[] = {0, 1, 2};
      option.weight = 2; option.at_least = 3;
    }
    lanes: coverpoint lane {option.weight = 3;}
    pairs: cross cp, lanes {option.weight = 1;}
  endgroup
  measured first, second, missing;
  independent other;
  int n, total;
  real pct;
  function automatic measured make();
    measured instance_value; instance_value = new; return instance_value;
  endfunction
  initial begin
    n = -1; total = -1;
    pct = measured::get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = missing.cp.get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    first = make();
    other = new;
    second = make();
    datum = 0; lane = 1; first.sample();
    datum = 0; lane = 1; first.sample();
    datum = 3; lane = 0; first.sample();
    datum = 1; lane = 0; second.sample();
    datum = 2; lane = 0; second.sample();
    datum = 1; lane = 1; other.sample();
    datum = 1; lane = 1; other.sample();
    datum = 2; lane = 1; other.sample();
    datum = 0; lane = 1; second.sample();
    datum = 1; lane = 0; first.sample();
    n = -1; total = -1;
    pct = first.get_inst_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = first.cp.get_inst_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = second.get_inst_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = second.cp.get_inst_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = other.get_inst_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = other.cp.get_inst_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = measured::get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = measured::cp::get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = measured::pairs::get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = first.get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = first.cp.get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = first.pairs.get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = missing.get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = missing.cp.get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = missing.pairs.get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = independent::get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
    n = -1; total = -1;
    pct = other.pairs.get_coverage(n, total);
    $display("%0d/%0d %.3f", n, total, pct);
  end
endmodule
