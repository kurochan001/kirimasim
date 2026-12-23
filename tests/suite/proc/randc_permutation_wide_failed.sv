/*
:name: randc_permutation_wide_failed
:description: Cyclic randomization wide failed
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4.2 18.6.3 8.12
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_randc_matrix.py@2
:top_module: top
:expected_stdout: @randc_permutation_wide_failed.expected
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
    period(q, 0);
    begin
      static bit seen[int];
      repeat (512) begin
        automatic bit [8:0] held;
        ok &= 1'(q.randomize()); seen[int'(q.value)] = 1; held = q.value;
        if (q.randomize() with { value == 3; value == 4; } || q.value != held) ok = 0;
      end
      if (seen.num() != 512) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
