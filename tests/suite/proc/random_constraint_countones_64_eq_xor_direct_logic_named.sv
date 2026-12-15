/*
:name: random_constraint_countones_64_eq_xor_direct_logic_named
:description: Constraint countones 64 eq xor direct logic named
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5 18.7 20.9
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_constraint_function_matrix.py@2
:top_module: top
:expected_stdout: @random_constraint_countones_64_eq_xor_direct_logic_named.expected
*/
class packet;
  rand logic [7:0] a;
  rand logic [3:0] b;
  constraint count {
    a[0] == 1'b1;
    b[0] == 1'b0;
    $countones({56'h80000000000003, a ^ b}) == 7;
  }
endclass
module top;
  packet p = new;
  initial begin
    bit ok;
    logic [63:0] value;
    static int count = 0;
    ok = p.randomize();
    value = {56'h80000000000003, p.a ^ p.b};
    foreach (value[i]) count += value[i] === 1'b1;
    $display("%0d", ok && count == 7);
  end
endmodule
