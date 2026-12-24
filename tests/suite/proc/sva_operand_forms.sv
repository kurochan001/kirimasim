/*
:name: sva_operand_forms
:description: casts of the sign, ranges of inside and constant strings of a match item's call are operands of a property
:tags: proc assert
:type: simulation
:lrm: 1800-2023 11.4.13 11.7 16.6 16.11
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_operand_forms.expected
*/
module top;
  bit clk;
  logic [3:0] v;
  int t;
  localparam string Tag = "param";
  function automatic void note(string what, int n);
    $display("%0d %s %0d", t, what, n);
  endfunction
  assert property (@(posedge clk) $signed(v) > 0) $display("%0d positive", t); else;
  assert property (@(posedge clk) $unsigned($signed(v)) >= 12) $display("%0d large", t); else;
  assert property (@(posedge clk) v inside {[2:5], [9:$]}) $display("%0d inside", t); else;
  cover property (@(posedge clk) (v == 3, note("literal", v)) ##1 (1, note(Tag, v)));
  initial begin
    static logic [3:0] seen [4] = '{3, 6, 9, 14};
    foreach (seen[i]) begin
      #5 v = seen[i];
      #5 t = i; clk = 1;
      #5 clk = 0;
    end
  end
endmodule
