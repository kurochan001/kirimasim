/*
:name: random_unique_dynamic_0_inline
:description: Integral uniqueness dynamic 0 inline
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5.4 18.6.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_unique_matrix.py@2
:top_module: top
:expected_stdout: @random_unique_dynamic_0_inline.expected
*/
class sample;
  rand bit [1:0] a[]; rand bit [1:0] b;
endclass
module top;
  sample o = new;
  initial begin
    static bit ok = 1;
    repeat (8) begin
      if (!((o.randomize() with { a.size() == 0; unique {a, b}; }) == 1)) ok = 0;
      if (!(o.a.size() == 0)) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
