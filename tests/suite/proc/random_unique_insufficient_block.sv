/*
:name: random_unique_insufficient_block
:description: Integral uniqueness insufficient block
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5.4 18.6.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_unique_matrix.py@2
:top_module: top
:expected_stdout: @random_unique_insufficient_block.expected
*/
class sample;
  rand bit a, b, c;
  constraint distinct_values { unique {a, b, c}; }
endclass
module top;
  sample o = new;
  initial begin
    static bit ok = 1;
    o.a = 1;
    repeat (8) begin
      if (!((o.randomize()) == 0)) ok = 0;
      if (!(o.a == 1)) ok = 0;
      if (!(o.b == 0)) ok = 0;
      if (!(o.c == 0)) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
