/*
:name: random_unique_dynamic_3_block
:description: Integral uniqueness dynamic 3 block
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5.4 18.6.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_unique_matrix.py@2
:top_module: top
:expected_stdout: @random_unique_dynamic_3_block.expected
*/
class sample;
  rand bit [1:0] a[]; rand bit [1:0] b;
  constraint distinct_values { a.size() == 3; unique {a, b}; }
endclass
module top;
  sample o = new;
  initial begin
    static bit ok = 1;
    repeat (8) begin
      if (!((o.randomize()) == 1)) ok = 0;
      if (!(o.a.size() == 3)) ok = 0;
      if (!(o.a[0] != o.a[1])) ok = 0;
      if (!(o.a[0] != o.a[2])) ok = 0;
      if (!(o.a[0] != o.b)) ok = 0;
      if (!(o.a[1] != o.a[2])) ok = 0;
      if (!(o.a[1] != o.b)) ok = 0;
      if (!(o.a[2] != o.b)) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
