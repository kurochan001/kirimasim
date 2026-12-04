/*
:name: covergroup_options_class_list_argument
:description: a covergroup of a class sampled by its list event with a constructor argument, with instance options written after the construction and a point stopped
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 19.5 19.6 19.7 19.8 19.9
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_covergroup_options_matrix.py@1
:top_module: top
:expected_stdout: @covergroup_options_class_list_argument.expected
*/
class box;
  bit clk;
  event ev;
  bit [1:0] d;
  int n;
  covergroup g(int lo) @(posedge clk or ev);
    p: coverpoint d { bins b[] = {[lo:3]}; }
    q: coverpoint d[0] { option.weight = lo + 1; bins z = {0}; bins o = {1}; }
    x: cross p, q;
  endgroup
  task fire(bit [1:0] v);
    d = v;
    if (n % 2) -> ev; else begin clk = 1; clk = 0; end n++;
  endtask
  task show();
    int pc, pt, qc, qt, xc, xt;
    real r;
    r = g.p.get_inst_coverage(pc, pt);
    r = g.q.get_inst_coverage(qc, qt);
    r = g.x.get_inst_coverage(xc, xt);
    $display("%0d/%0d %0d/%0d %0d/%0d %.2f", pc, pt, qc, qt, xc, xt, g.get_inst_coverage());
  endtask
  task run();
    fire(0);
    fire(1);
    show();
    g.p.option.at_least = 2;
    show();
    fire(1);
    show();
    g.q.stop();
    fire(2);
    g.q.start();
    fire(3);
    show();
    g.x.option.weight = 0;
    show();
    g.set_inst_name("first");
    $display("%s", g.option.name);
  endtask
  function new(); g = new(1); endfunction
endclass
module top;
  box b;
  initial begin b = new; b.run(); end
endmodule
