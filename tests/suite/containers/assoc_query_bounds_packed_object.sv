/*
:name: assoc_query_bounds_packed_object
:description: numeric associative bounds for packed keys in object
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
:expected_stdout: @assoc_query_bounds_packed_object.expected
*/
package bounds_types;
  typedef struct packed signed { logic [3:0] upper, lower; } key_t;
endpackage
module top;
  class storage; int values[bounds_types::key_t]; endclass storage holder = new;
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
          holder.values[8'd7] = 42;
          count = 1; lowest = 32'h00000007; highest = 32'h00000007;
        end
        2: begin
          holder.values[-8'd42] = 42;
          count = 2; lowest = 32'hffffffd6; highest = 32'h00000007;
        end
        3: begin
          holder.values[-8'd3] = 42;
          count = 3; lowest = 32'hffffffd6; highest = 32'h00000007;
        end
        4: begin
          holder.values.delete(-8'd42);
          count = 2; lowest = 32'hfffffffd; highest = 32'h00000007;
        end
        5: begin
          holder.values.delete();
          count = 0; lowest = 'x; highest = 'x;
        end
      endcase
      if (integer'($left(holder.values)) !== 0) $fatal(1, "implicit left stage %0d", stage);
      if (integer'($right(holder.values)) !== 32'h0000007f) $fatal(1, "implicit right stage %0d", stage);
      if (count == 0 ? $low(holder.values) !== 'x : integer'($low(holder.values)) !== lowest) $fatal(1, "implicit low stage %0d", stage);
      if (count == 0 ? $high(holder.values) !== 'x : integer'($high(holder.values)) !== highest) $fatal(1, "implicit high stage %0d", stage);
      if (integer'($size(holder.values)) !== count) $fatal(1, "implicit size stage %0d", stage);
      if (integer'($increment(holder.values)) !== -1) $fatal(1, "implicit increment stage %0d", stage);
      if (integer'($left(holder.values, 1)) !== 0) $fatal(1, "literal left stage %0d", stage);
      if (integer'($right(holder.values, 1)) !== 32'h0000007f) $fatal(1, "literal right stage %0d", stage);
      if (count == 0 ? $low(holder.values, 1) !== 'x : integer'($low(holder.values, 1)) !== lowest) $fatal(1, "literal low stage %0d", stage);
      if (count == 0 ? $high(holder.values, 1) !== 'x : integer'($high(holder.values, 1)) !== highest) $fatal(1, "literal high stage %0d", stage);
      if (integer'($size(holder.values, 1)) !== count) $fatal(1, "literal size stage %0d", stage);
      if (integer'($increment(holder.values, 1)) !== -1) $fatal(1, "literal increment stage %0d", stage);
      if (integer'($left(holder.values, dim)) !== 0) $fatal(1, "variable left stage %0d", stage);
      if (integer'($right(holder.values, dim)) !== 32'h0000007f) $fatal(1, "variable right stage %0d", stage);
      if (count == 0 ? $low(holder.values, dim) !== 'x : integer'($low(holder.values, dim)) !== lowest) $fatal(1, "variable low stage %0d", stage);
      if (count == 0 ? $high(holder.values, dim) !== 'x : integer'($high(holder.values, dim)) !== highest) $fatal(1, "variable high stage %0d", stage);
      if (integer'($size(holder.values, dim)) !== count) $fatal(1, "variable size stage %0d", stage);
      if (integer'($increment(holder.values, dim)) !== -1) $fatal(1, "variable increment stage %0d", stage);
    end
    $display("bounds passed");
  end
endmodule
