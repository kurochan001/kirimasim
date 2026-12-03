/*
:name: assoc_query_bounds_s70_selected
:description: numeric associative bounds for s70 keys in selected
:tags: arrays associative
:type: simulation
:lrm: 1800-2023 7.8.4 20.7
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:issue: 151
:generator: gen_associative_query_matrix.py@1
:top_module: top
:expected_stdout: @assoc_query_bounds_s70_selected.expected
*/
module top;
  typedef int row_t[logic signed [69:0]]; row_t rows[2]; int which = 1;
  initial begin
    int dim, count;
    integer lowest, highest;
    dim = 1;
    for (int stage = 0; stage < 6; stage++) begin
      case (stage)
        0: begin
          count = 0; lowest = 'x; highest = 'x;
        end
        1: begin
          rows[which][70'd5] = 42;
          count = 1; lowest = 32'h00000005; highest = 32'h00000005;
        end
        2: begin
          rows[which][-70'd36893488147419103215] = 42;
          count = 2; lowest = 32'h00000011; highest = 32'h00000005;
        end
        3: begin
          rows[which][-70'd11] = 42;
          count = 3; lowest = 32'h00000011; highest = 32'h00000005;
        end
        4: begin
          rows[which].delete(-70'd36893488147419103215);
          count = 2; lowest = 32'hfffffff5; highest = 32'h00000005;
        end
        5: begin
          rows[which].delete();
          count = 0; lowest = 'x; highest = 'x;
        end
      endcase
      if (integer'($left(rows[which])) !== 0) $fatal(1, "implicit left stage %0d", stage);
      if (integer'($right(rows[which])) !== 32'hffffffff) $fatal(1, "implicit right stage %0d", stage);
      if (count == 0 ? $low(rows[which]) !== 'x : integer'($low(rows[which])) !== lowest) $fatal(1, "implicit low stage %0d", stage);
      if (count == 0 ? $high(rows[which]) !== 'x : integer'($high(rows[which])) !== highest) $fatal(1, "implicit high stage %0d", stage);
      if (integer'($size(rows[which])) !== count) $fatal(1, "implicit size stage %0d", stage);
      if (integer'($increment(rows[which])) !== -1) $fatal(1, "implicit increment stage %0d", stage);
      if (integer'($left(rows[which], 1)) !== 0) $fatal(1, "literal left stage %0d", stage);
      if (integer'($right(rows[which], 1)) !== 32'hffffffff) $fatal(1, "literal right stage %0d", stage);
      if (count == 0 ? $low(rows[which], 1) !== 'x : integer'($low(rows[which], 1)) !== lowest) $fatal(1, "literal low stage %0d", stage);
      if (count == 0 ? $high(rows[which], 1) !== 'x : integer'($high(rows[which], 1)) !== highest) $fatal(1, "literal high stage %0d", stage);
      if (integer'($size(rows[which], 1)) !== count) $fatal(1, "literal size stage %0d", stage);
      if (integer'($increment(rows[which], 1)) !== -1) $fatal(1, "literal increment stage %0d", stage);
      if (integer'($left(rows[which], dim)) !== 0) $fatal(1, "variable left stage %0d", stage);
      if (integer'($right(rows[which], dim)) !== 32'hffffffff) $fatal(1, "variable right stage %0d", stage);
      if (count == 0 ? $low(rows[which], dim) !== 'x : integer'($low(rows[which], dim)) !== lowest) $fatal(1, "variable low stage %0d", stage);
      if (count == 0 ? $high(rows[which], dim) !== 'x : integer'($high(rows[which], dim)) !== highest) $fatal(1, "variable high stage %0d", stage);
      if (integer'($size(rows[which], dim)) !== count) $fatal(1, "variable size stage %0d", stage);
      if (integer'($increment(rows[which], dim)) !== -1) $fatal(1, "variable increment stage %0d", stage);
    end
    $display("bounds passed");
  end
endmodule
