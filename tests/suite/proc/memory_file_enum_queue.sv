/*
:name: memory_file_enum_queue
:description: a queue of an enumerated type takes the values of its items only
:tags: proc
:type: simulation
:lrm: 1800-2023 21.4.1 21.4.2
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @memory_file_enum_queue.expected
:expected_exit: 2
:expected_stderr: @memory_file_enum_queue.stderr
*/
module top;
  typedef enum logic [3:0] {A = 1, B = 5} e_t;
  e_t q[$];
  int fd;
  initial begin
    fd = $fopen("in.mem", "w");
    $fdisplay(fd, "5 1 7 5");
    $fclose(fd);
    repeat (4) q.push_back(A);
    $readmemh("in.mem", q);
  end
  final $display("%p", q);
endmodule
