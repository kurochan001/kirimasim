/*
:name: memory_file_slice_finish
:description: the finish address 1 is outside the slice m[1][5:2]
:tags: proc
:type: elaboration
:lrm: 1800-2023 21.4 21.5
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:should_fail_because: the finish address 1 is outside the slice m[1][5:2]
:expected_error: 17:47: error: address 1 of $writememh is outside the slice (21.4)
*/
module top;
  logic [7:0] m[2][7:0];
  initial $writememh("out.mem", m[1][5:2], 5, 1);
endmodule
