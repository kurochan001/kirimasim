/*
:name: typename_virtual_interface
:description: $typename of virtual interface types: the parameter values and the modport are part of the name, so handles of one type give one string and handles of other specializations or modports give others
:tags: values interface virtual-interface
:type: simulation
:lrm: 1800-2023 20.6.1 25.9
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @typename_virtual_interface.expected
*/
// The form of the names is kirimasim's (SYSTEM_TASKS.md 8); the standard does
// not name these types. What 25.9 fixes is which types are the same.
`timescale 1ns/1ns
interface px #(parameter W = 4) (input logic clk);
  logic [W-1:0] d;
  modport m(input d);
endinterface
class Box #(type T = int);
  T v;
endclass
module top;
  logic clk;
  px #(12) a(clk);
  px b(clk);
  virtual px #(12) v12;
  virtual px v4;
  virtual px #(4) also4;
  virtual px.m vm;
  Box #(virtual px) box;
  initial begin
    $display("%s", $typename(v12));
    $display("%s", $typename(v4));
    $display("%s", $typename(vm));
    $display("same %0d", $typename(v4) == $typename(also4));
    $display("other %0d", $typename(v4) == $typename(v12));
    $display("modport %0d", $typename(v4) == $typename(vm));
    $display("%s", $typename(box.v));
  end
endmodule
