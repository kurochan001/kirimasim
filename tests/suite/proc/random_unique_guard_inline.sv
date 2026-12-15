/*
:name: random_unique_guard_inline
:description: Integral uniqueness guard inline
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5.4 18.6.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_unique_matrix.py@2
:top_module: top
:expected_stdout: @random_unique_guard_inline.expected
*/
class sample;
  rand bit a, b; bit enabled;
endclass
module top;
  sample o = new;
  initial begin
    static bit ok = 1;
    repeat (8) begin
      if (!((o.randomize() with { enabled -> unique {a, b}; a == b; }) == 1)) ok = 0;
      if (!(o.a == o.b)) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
