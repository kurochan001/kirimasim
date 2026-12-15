/*
:name: random_unique_ascending_block
:description: Integral uniqueness ascending block
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5.4 18.6.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_unique_matrix.py@2
:top_module: top
:expected_stdout: @random_unique_ascending_block.expected
*/
class sample;
  rand bit [1:0] a[-3:0];
  constraint distinct_values { unique {a[-3:-1]}; a[0] == a[-3]; }
endclass
module top;
  sample o = new;
  initial begin
    static bit ok = 1;
    repeat (8) begin
      if (!((o.randomize()) == 1)) ok = 0;
      if (!(o.a[0] == o.a[-3])) ok = 0;
      if (!(o.a[-3] != o.a[-2])) ok = 0;
      if (!(o.a[-3] != o.a[-1])) ok = 0;
      if (!(o.a[-2] != o.a[-1])) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
