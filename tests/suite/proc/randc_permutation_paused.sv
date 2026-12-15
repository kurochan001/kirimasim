/*
:name: randc_permutation_paused
:description: Cyclic randomization paused
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4.2 18.6.3 8.12
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_randc_matrix.py@2
:top_module: top
:expected_stdout: @randc_permutation_paused.expected
*/
class bag;
  randc bit [2:0] value;
endclass
module top;
  bag q = new;
  initial begin
    static bit ok = 1;
    bit [255:0] seen;
    repeat (3) begin
      seen = '0;
      repeat (8) begin
        if (!q.randomize() || $isunknown(q.value) || !(1'b1) || seen[q.value]) ok = 0;
        seen[q.value] = 1;
        if ($countones(seen) == 3) begin
          bit [2:0] before_pause;
          before_pause = q.value;
          q.value.rand_mode(0);
          if (!q.randomize() || q.value != before_pause) ok = 0;
          q.value.rand_mode(1);
        end
      end
      if ($countones(seen) != 8) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
