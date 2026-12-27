/*
:name: memory_file_sizes
:description: the number of words in the file against that of a memory without elements and of an associative array
:tags: proc
:type: simulation
:lrm: 1800-2023 21.4 21.4.1
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @memory_file_sizes.expected
:expected_stderr: @memory_file_sizes.stderr
*/
module top;
  logic [7:0] d[], q[$], a[bit [1:0]], b[int], rows[int][0:1];
  int fd;
  initial begin
    fd = $fopen("in.mem", "w"); $fdisplay(fd, "11 22 33 44 55"); $fclose(fd);
    $readmemh("in.mem", d);
    $readmemh("in.mem", q, 0, 4);
    $display("%0d %0d", d.size(), q.size());
    $readmemh("in.mem", a);
    $display("%p", a);
    $readmemh("in.mem", b);
    $readmemh("in.mem", b, 10);
    $readmemh("in.mem", b, 20, 22);
    $display("%p", b);
    $readmemh("in.mem", rows, 3);
    $display("%p", rows);
    $writememh("out.mem", d); fd = $fopen("out.mem", "r"); $display("%0d", $fgetc(fd)); $fclose(fd);
  end
endmodule
