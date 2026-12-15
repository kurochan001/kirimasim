/*
:name: randc_permutation_subset
:description: Cyclic randomization subset
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4.2 18.6.3 8.12
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_randc_matrix.py@2
:top_module: top
:expected_stdout: @randc_permutation_subset.expected
*/
class bag;
  randc bit [3:0] value; constraint within_set {value inside {2, 4, 9};}
endclass
module top;
  bag q = new;
  initial begin
    static bit ok = 1;
    bit [255:0] seen;
    repeat (3) begin
      seen = '0;
      repeat (3) begin
        if (!q.randomize() || $isunknown(q.value) || !(q.value inside {2, 4, 9}) || seen[q.value]) ok = 0;
        seen[q.value] = 1;
      end
      if ($countones(seen) != 3) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
