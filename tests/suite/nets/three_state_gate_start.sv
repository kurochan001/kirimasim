/*
:name: three_state_gate_start
:description: Before its first output, a delayed three-state gate drives nothing on a bit with other drivers, and x where it is alone or in a network
:tags: nets strength gates
:type: simulation
:lrm: 1800-2023 28.6 28.12 28.16
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:issue: 390
:top_module: top
:expected_stdout: @three_state_gate_start.expected
*/
`timescale 1ns/1ns
module inner(inout wire o, input d, en);
  bufif1 #3 g(o, d, en);
endmodule

module top;
  logic d = 1, en = 0, on = 1;
  logic [1:0] dv = 3;

  // The only driver of its bit.
  wire one;           bufif1 #3 a1(one, d, en);
  wire enabled;       notif0 #3 a2(enabled, d, en);
  wire weaker;        bufif1 (pull1, highz0) #3 a3(weaker, d, en);
  wire [1:0] bits;    bufif1 #3 a4[1:0](bits, dv, en);

  // Beside other drivers.
  wire two;           bufif1 #3 b1(two, d, en), b2(two, d, en);
  wire two_on;        bufif0 #3 b3(two_on, d, on), b4(two_on, d, on);
  wire held;          bufif1 #3 b5(held, d, en);   assign (weak1, weak0) held = 1;
  wire late;          bufif1 #3 b6(late, d, en);   assign (weak1, weak0) #5 late = 1;
  wire logic_gate;    bufif1 #3 b7(logic_gate, d, en); buf #5 b8(logic_gate, d);
  wire pulled;        notif1 #3 b9(pulled, d, en); pullup(pulled);
  tri1 up;            bufif1 #3 c1(up, d, en);
  tri0 down;          bufif1 #3 c2(down, d, en);
  wire [1:0] shared;  bufif1 #3 c3[1:0](shared, dv, en), c4(shared[1], d, en);
  wand both;          bufif1 #3 c5(both, d, en), c6(both, d, en);

  // A whole net is collapsed with the port. A bit is joined to it by a network.
  wire joined;        inner p1(joined, d, en);     bufif1 #3 p2(joined, d, en);
  wire [1:0] apart;   inner p3(apart[0], d, en);   bufif1 #3 p4(apart[0], d, en);

  // Nets with switches.
  wire mos;           bufif1 #3 s1(mos, d, en);    nmos #3 s2(mos, d, en);
  wire left, right;   bufif1 #3 s3(left, d, en);   tran s4(left, right);

  task show(int t);
    $display("%0d alone    %v %v %v %v%v", t, one, enabled, weaker, bits[1], bits[0]);
    $display("%0d drivers  %v %v %v %v %v", t, two, two_on, held, late, logic_gate);
    $display("%0d implicit %v %v %v %v%v %v", t, pulled, up, down, shared[1], shared[0], both);
    $display("%0d ports    %v %v", t, joined, apart[0]);
    $display("%0d switches %v %v %v", t, mos, left, right);
  endtask
  initial begin
    #1 show(1);
    #3 show(4);
    #2 show(6);
  end
endmodule
