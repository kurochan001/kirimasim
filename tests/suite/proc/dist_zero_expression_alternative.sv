/*
:name: dist_zero_expression_alternative
:description: A wide expression distribution keeps only alternatives with positive weight
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @dist_zero_expression_alternative.expected
*/
module top;
  class selector;
    rand bit [36:0] key;
    bit [7:0] excluded;
    constraint values { key inside {37'h1_0000_0080, 37'h1_0000_0081}; }
    constraint weights {
      (key ^ 37'h21) dist {
        [37'h1_0000_00a0:37'h1_0000_00a1] :/ excluded,
        37'h1_0000_00a1 := 5
      };
    }
  endclass
  initial begin
    static selector item = new;
    static bit ok = 1;
    repeat (32) begin
      if (!item.randomize() || item.key != 37'h1_0000_0080) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
