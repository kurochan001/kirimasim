/*
:name: covergroup_block_event_names
:description: block events name subroutines of packages, instances, interfaces and generic classes
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 25.7.4
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_block_event_names.expected
*/
package work;
  int v;
  function void step();
    v = v + 1;
  endfunction
endpackage

interface chan;
  int x;
  extern task put(int v);
endinterface

module driver (
    chan c
);
  task c.put(int v);
    c.x = v;
  endtask
endmodule

module leaf;
  int v;
  task go;
    v = 3;
  endtask
endmodule

class counter #(
    int N = 1
);
  int v;
  covergroup seen @@(end step);
    point: coverpoint v {bins b[] = {[0 : 7]};}
  endgroup
  function new;
    seen = new;
  endfunction
  virtual function void step();
    v += N;
  endfunction
endclass

// The method of the base runs through super; the overriding one is another.
class twice extends counter #(2);
  function void step();
    super.step();
    v++;
  endfunction
endclass

module top;
  chan c ();
  driver d (c);
  leaf l ();
  covergroup of_package @@(begin work::step);
    point: coverpoint work::v {bins b[] = {[0 : 3]};}
  endgroup
  covergroup of_instance @@(end l.go);
    point: coverpoint l.v {bins b[] = {[0 : 3]};}
  endgroup
  covergroup of_interface @@(end c.put);
    point: coverpoint c.x {bins b[] = {[0 : 3]};}
  endgroup
  of_package p = new;
  of_instance i = new;
  of_interface f = new;
  counter #(3) a = new;
  twice t = new;
  initial begin
    work::v = 2;
    work::step();
    work::step();
    $display("%0.1f", p.get_inst_coverage());
    l.go;
    $display("%0.1f", i.get_inst_coverage());
    c.put(1);
    $display("%0.1f", f.get_inst_coverage());
    a.step();
    t.step();
    t.step();
    $display("%0.1f %0.1f %0d", a.seen.get_inst_coverage(), t.seen.get_inst_coverage(), t.v);
  end
endmodule
