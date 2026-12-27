/*
:name: memory_file_slice_start
:description: the start address 7 is outside the slice m[2:5]
:tags: proc
:type: elaboration
:lrm: 1800-2023 21.4
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:should_fail_because: the start address 7 is outside the slice m[2:5]
:expected_error: 17:39: error: address 7 of $readmemh is outside the slice (21.4)
*/
module top;
  logic [7:0] m[8];
  initial $readmemh("in.mem", m[2:5], 7);
endmodule
