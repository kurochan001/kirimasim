/*
:name: randc_permutation_enum
:description: Cyclic randomization enum
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4.2 18.6.3 8.12
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_randc_matrix.py@2
:top_module: top
:expected_stdout: @randc_permutation_enum.expected
*/
class bag;
  typedef enum logic signed [2:0] {a=-3, b=1, c=3} sample; randc sample value;
endclass
module top;
  bag q = new;
  initial begin
    static bit ok = 1;
    bit [255:0] seen;
    repeat (3) begin
      seen = '0;
      repeat (3) begin
        if (!q.randomize() || $isunknown(q.value) || !(q.value inside {q.a, q.b, q.c}) || seen[$unsigned(q.value)]) ok = 0;
        seen[$unsigned(q.value)] = 1;
      end
      if ($countones(seen) != 3) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
