/*
:name: process_class_final_program_state
:description: the final caller shares its state across program bodies
:tags: proc process
:type: simulation
:lrm: 1800-2023 9.2.3 9.7 18.13
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_process_class_matrix.py@1
:issue: 159
:top_module: top
:expected_stdout: @process_class_final_program_state.expected
*/
package state_pkg;
  process saved, initial_process;
  int visits;
  int unsigned first;
  string saved_state;
  function automatic void visit();
    process current = process::self();
    if (visits == 0) begin
      saved = current; saved.srandom(12); first = $urandom();
      saved_state = saved.get_randstate();
    end else begin
      bit same = current.get_randstate() == saved_state;
      saved.srandom(12);
      $display("ok %0d", same && first == $urandom());
    end
    visits++;
  endfunction
endpackage
program worker; final state_pkg::visit(); endprogram
module top;
  initial state_pkg::initial_process = process::self();
  worker u();
  final state_pkg::visit();
endmodule
