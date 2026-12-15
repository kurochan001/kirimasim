/*
:name: random_constraint_countones_64_eq_value_direct_logic_inline
:description: Constraint countones 64 eq value direct logic inline
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5 18.7 20.9
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_constraint_function_matrix.py@2
:top_module: top
:expected_stdout: @random_constraint_countones_64_eq_value_direct_logic_inline.expected
*/
class packet;
  rand logic [7:0] a;
endclass
module top;
  packet p = new;
  initial begin
    bit ok;
    logic [63:0] value;
    static int count = 0;
    ok = p.randomize() with {
      a[0] == 1'b1;
      $countones({56'h80000000000003, a}) == 7;
    };
    value = {56'h80000000000003, p.a};
    foreach (value[i]) count += value[i] === 1'b1;
    $display("%0d", ok && count == 7);
  end
endmodule
