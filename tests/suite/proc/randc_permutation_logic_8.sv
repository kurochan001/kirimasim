/*
:name: randc_permutation_logic_8
:description: Cyclic randomization logic 8
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4.2 18.6.3 8.12
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_randc_matrix.py@2
:top_module: top
:expected_stdout: @randc_permutation_logic_8.expected
*/
class bag;
  randc logic [7:0] value;
endclass
module top;
  bag q = new;
  initial begin
    static bit ok = 1;
    bit [255:0] seen;
    repeat (3) begin
      seen = '0;
      repeat (256) begin
        if (!q.randomize() || $isunknown(q.value) || !(1'b1) || seen[q.value]) ok = 0;
        seen[q.value] = 1;
      end
      if ($countones(seen) != 256) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
