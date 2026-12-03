/*
:name: process_class_final_generate_identity
:description: the final caller shares its identity across generate bodies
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
:expected_stdout: @process_class_final_generate_identity.expected
*/
package state_pkg;
  process saved, initial_process;
  int visits;
  int unsigned first;
  string saved_state;
  function automatic void visit();
    process current = process::self();
    if (visits == 0) saved = current;
    else $display("ok %0d", saved != null && saved == current &&
                   current != initial_process && saved.status() == process::RUNNING);
    visits++;
  endfunction
endpackage
module top;
  initial state_pkg::initial_process = process::self();
  for (genvar i=0; i<2; i++) begin : g
    final state_pkg::visit();
  end
endmodule
