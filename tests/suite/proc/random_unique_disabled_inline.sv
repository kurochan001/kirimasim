/*
:name: random_unique_disabled_inline
:description: Integral uniqueness disabled inline
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5.4 18.6.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_unique_matrix.py@2
:top_module: top
:expected_stdout: @random_unique_disabled_inline.expected
*/
class sample;
  rand bit [1:0] a, b, c;
endclass
module top;
  sample o = new;
  initial begin
    static bit ok = 1;
    o.b = 1;
    o.b.rand_mode(0);
    o.c = 2;
    o.c.rand_mode(0);
    repeat (8) begin
      if (!((o.randomize() with { unique {a, b, c}; }) == 1)) ok = 0;
      if (!(o.b == 1)) ok = 0;
      if (!(o.c == 2)) ok = 0;
      if (!(o.a != o.b)) ok = 0;
      if (!(o.a != o.c)) ok = 0;
      if (!(o.b != o.c)) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
