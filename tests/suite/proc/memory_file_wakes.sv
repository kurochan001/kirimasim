/*
:name: memory_file_wakes
:description: what waits on a memory that a file is loaded into goes on, whatever holds the memory
:tags: proc
:type: simulation
:lrm: 1800-2023 21.4 9.4.2 9.4.3
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @memory_file_wakes.expected
:expected_stderr: @memory_file_wakes.stderr
*/
`timescale 1ns/1ns
module top;
  class holder;
    logic [7:0] m[0:3];
    logic [7:0] d[];
  endclass
  holder h = new;
  logic [7:0] d[], q[$], a[int], whole[2][0:3], rows[$][0:3];
  int fd;
  initial begin wait (h.m[1] == 8'h22); $display("%0t property", $time); end
  initial begin wait (h.d[1] == 8'h22); $display("%0t dynamic array of an object", $time); end
  initial begin wait (d[1] == 8'h22); $display("%0t dynamic array", $time); end
  initial begin wait (q[1] == 8'h22); $display("%0t queue", $time); end
  initial begin wait (a.size() == 4); $display("%0t associative array", $time); end
  initial begin wait (whole[1][1] == 8'h22); $display("%0t row", $time); end
  initial begin wait (rows[0][1] == 8'h22); $display("%0t row of a queue", $time); end
  always @(whole[0][1]) $display("row 0 changed");
  initial begin
    fd = $fopen("in.mem", "w"); $fdisplay(fd, "11 22 33 44"); $fclose(fd);
    h.d = new[4]; d = new[4]; q = '{0, 0, 0, 0}; rows.push_back('{0, 0, 0, 0});
    #1 $readmemh("in.mem", h.m);
    #1 $readmemh("in.mem", h.d);
    #1 $readmemh("in.mem", d);
    #1 $readmemh("in.mem", q);
    #1 $readmemh("in.mem", a);
    #1 $readmemh("in.mem", whole[1]);
    #1 $readmemh("in.mem", rows[0]);
  end
endmodule
