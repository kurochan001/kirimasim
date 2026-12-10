/*
:name: random_array_inline_indexed_fixed_alias
:description: Random array inline indexed fixed alias
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1 18.7
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_inline_indexed_fixed_alias.expected
*/
class packet;
  packet refs[4:2];
  rand bit [2:0] x;
  rand bit [2:0] selected[2];
endclass
module top;
  packet o = new;
  packet first_ref;
  packet other = new;
  initial begin
    bit ok;
    first_ref = o;
    o.x = 0;
    other.x = 6;
    o.refs[4] = first_ref;
    o.refs[3] = other;
    ok = o.randomize() with {
      selected[0] == 3;
      selected[1] == 6;
      foreach (refs[i]) {
        if (i == 4) selected[0] == refs[i].x;
        if (i == 3) selected[1] == refs[i].x;
      }
    };
    ok &= o.x == 3;
    $display("%0d", ok && other.x == 6);
  end
endmodule
