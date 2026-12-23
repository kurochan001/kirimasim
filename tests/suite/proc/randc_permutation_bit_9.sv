/*
:name: randc_permutation_bit_9
:description: Cyclic randomization bit 9
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4.2 18.6.3 8.12
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_randc_matrix.py@2
:top_module: top
:expected_stdout: @randc_permutation_bit_9.expected
*/
class bag;
  randc bit [8:0] value;
endclass
module top;
  bag q = new;
  bit ok = 1;
  task automatic period(bag o, int draws);
    bit seen[int];
    repeat (draws) begin
      if (!o.randomize() || !(1'b1) || seen.exists(int'(o.value))) ok = 0;
      seen[int'(o.value)] = 1;
    end
    if (seen.num() != draws) ok = 0;
  endtask
  initial begin
    period(q, 512);
    period(q, 512);
    $display("%0d", ok);
  end
endmodule
