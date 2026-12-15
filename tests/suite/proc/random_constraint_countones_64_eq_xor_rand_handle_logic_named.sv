/*
:name: random_constraint_countones_64_eq_xor_rand_handle_logic_named
:description: Constraint countones 64 eq xor rand handle logic named
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5 18.7 20.9
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_constraint_function_matrix.py@2
:top_module: top
:expected_stdout: @random_constraint_countones_64_eq_xor_rand_handle_logic_named.expected
*/
class value_holder;
  rand logic [7:0] a;
  rand logic [3:0] b;
endclass
class packet;
  rand value_holder child;
  function new(); child = new; endfunction
  constraint count {
    child.a[0] == 1'b1;
    child.b[0] == 1'b0;
    $countones({56'h80000000000003, child.a ^ child.b}) == 7;
  }
endclass
module top;
  packet p = new;
  initial begin
    bit ok;
    logic [63:0] value;
    static int count = 0;
    ok = p.randomize();
    value = {56'h80000000000003, p.child.a ^ p.child.b};
    foreach (value[i]) count += value[i] === 1'b1;
    $display("%0d", ok && count == 7);
  end
endmodule
