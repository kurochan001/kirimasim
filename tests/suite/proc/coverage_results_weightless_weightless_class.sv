/*
:name: coverage_results_weightless_weightless_class
:description: $get_coverage read from a static method of a class over two covergroups, one weightless and one weightless
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.7.1 19.9 19.11
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_coverage_results_matrix.py@1
:top_module: top
:expected_stdout: @coverage_results_weightless_weightless_class.expected
*/
module top;
  bit [1:0] d;
  covergroup ca;
    type_option.weight = 0;
    p: coverpoint d { bins lo = {0}; bins hi = {1}; }
  endgroup
  ca ca_h;
  covergroup cb;
    type_option.weight = 0;
    p: coverpoint d { bins lo = {0}; bins hi = {1}; }
  endgroup
  cb cb_h;
  class probe;
    static function real read();
      return $get_coverage();
    endfunction
  endclass
  initial begin
    $display("%.2f", probe::read());
    ca_h = new;
    d = 0;
    ca_h.sample();
    d = 1;
    ca_h.sample();
    cb_h = new;
    d = 0;
    cb_h.sample();
    d = 1;
    cb_h.sample();
    $display("%.2f", probe::read());
  end
endmodule
