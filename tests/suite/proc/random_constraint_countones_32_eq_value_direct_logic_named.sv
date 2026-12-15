/*
:name: random_constraint_countones_32_eq_value_direct_logic_named
:description: Constraint countones 32 eq value direct logic named
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5 18.7 20.9
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_constraint_function_matrix.py@2
:top_module: top
:expected_stdout: @random_constraint_countones_32_eq_value_direct_logic_named.expected
*/
class packet;
  rand logic [7:0] a;
  constraint count {
    a[0] == 1'b1;
    $countones({24'h800003, a}) == 7;
  }
endclass
module top;
  packet p = new;
  initial begin
    bit ok;
    logic [31:0] value;
    static int count = 0;
    ok = p.randomize();
    value = {24'h800003, p.a};
    foreach (value[i]) count += value[i] === 1'b1;
    $display("%0d", ok && count == 7);
  end
endmodule
