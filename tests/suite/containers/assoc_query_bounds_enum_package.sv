/*
:name: assoc_query_bounds_enum_package
:description: numeric associative bounds for enum keys in package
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
:expected_stdout: @assoc_query_bounds_enum_package.expected
*/
package bounds_types;
  typedef enum logic [3:0] { E_SMALL=3, E_MID=12, E_LARGE=14 } key_t;
endpackage
package scope_pkg; int values[bounds_types::key_t]; endpackage
module top;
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
          scope_pkg::values[bounds_types::key_t'(4'd12)] = 42;
          count = 1; lowest = 32'h0000000c; highest = 32'h0000000c;
        end
        2: begin
          scope_pkg::values[bounds_types::key_t'(4'd3)] = 42;
          count = 2; lowest = 32'h00000003; highest = 32'h0000000c;
        end
        3: begin
          scope_pkg::values[bounds_types::key_t'(4'd14)] = 42;
          count = 3; lowest = 32'h00000003; highest = 32'h0000000e;
        end
        4: begin
          scope_pkg::values.delete(bounds_types::key_t'(4'd3));
          count = 2; lowest = 32'h0000000c; highest = 32'h0000000e;
        end
        5: begin
          scope_pkg::values.delete();
          count = 0; lowest = 'x; highest = 'x;
        end
      endcase
      if (integer'($left(scope_pkg::values)) !== 0) $fatal(1, "implicit left stage %0d", stage);
      if (integer'($right(scope_pkg::values)) !== 32'h0000000f) $fatal(1, "implicit right stage %0d", stage);
      if (count == 0 ? $low(scope_pkg::values) !== 'x : integer'($low(scope_pkg::values)) !== lowest) $fatal(1, "implicit low stage %0d", stage);
      if (count == 0 ? $high(scope_pkg::values) !== 'x : integer'($high(scope_pkg::values)) !== highest) $fatal(1, "implicit high stage %0d", stage);
      if (integer'($size(scope_pkg::values)) !== count) $fatal(1, "implicit size stage %0d", stage);
      if (integer'($increment(scope_pkg::values)) !== -1) $fatal(1, "implicit increment stage %0d", stage);
      if (integer'($left(scope_pkg::values, 1)) !== 0) $fatal(1, "literal left stage %0d", stage);
      if (integer'($right(scope_pkg::values, 1)) !== 32'h0000000f) $fatal(1, "literal right stage %0d", stage);
      if (count == 0 ? $low(scope_pkg::values, 1) !== 'x : integer'($low(scope_pkg::values, 1)) !== lowest) $fatal(1, "literal low stage %0d", stage);
      if (count == 0 ? $high(scope_pkg::values, 1) !== 'x : integer'($high(scope_pkg::values, 1)) !== highest) $fatal(1, "literal high stage %0d", stage);
      if (integer'($size(scope_pkg::values, 1)) !== count) $fatal(1, "literal size stage %0d", stage);
      if (integer'($increment(scope_pkg::values, 1)) !== -1) $fatal(1, "literal increment stage %0d", stage);
      if (integer'($left(scope_pkg::values, dim)) !== 0) $fatal(1, "variable left stage %0d", stage);
      if (integer'($right(scope_pkg::values, dim)) !== 32'h0000000f) $fatal(1, "variable right stage %0d", stage);
      if (count == 0 ? $low(scope_pkg::values, dim) !== 'x : integer'($low(scope_pkg::values, dim)) !== lowest) $fatal(1, "variable low stage %0d", stage);
      if (count == 0 ? $high(scope_pkg::values, dim) !== 'x : integer'($high(scope_pkg::values, dim)) !== highest) $fatal(1, "variable high stage %0d", stage);
      if (integer'($size(scope_pkg::values, dim)) !== count) $fatal(1, "variable size stage %0d", stage);
      if (integer'($increment(scope_pkg::values, dim)) !== -1) $fatal(1, "variable increment stage %0d", stage);
    end
    $display("bounds passed");
  end
endmodule
