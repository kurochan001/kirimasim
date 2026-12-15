/*
:name: random_constraint_countones_64_eq_xor_alias_logic_inline
:description: Constraint countones 64 eq xor alias logic inline
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5 18.7 20.9
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_constraint_function_matrix.py@2
:top_module: top
:expected_stdout: @random_constraint_countones_64_eq_xor_alias_logic_inline.expected
*/
class packet;
  rand logic [7:0] a;
  rand logic [3:0] b;
endclass
module top;
  packet p = new;
  packet alias_handle;
  initial begin
    bit ok;
    logic [63:0] value;
    static int count = 0;
    alias_handle = p;
    ok = p.randomize() with {
      alias_handle.a[0] == 1'b1;
      alias_handle.b[0] == 1'b0;
      $countones({56'h80000000000003, alias_handle.a ^ alias_handle.b}) == 7;
    };
    value = {56'h80000000000003, p.a ^ p.b};
    foreach (value[i]) count += value[i] === 1'b1;
    $display("%0d", ok && count == 7);
  end
endmodule
