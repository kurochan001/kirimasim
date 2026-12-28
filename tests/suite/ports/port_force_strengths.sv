/*
:name: port_force_strengths
:description: ports that a force keeps apart carry the strength of each bit, from concatenations and parts too
:tags: ports force nets strength
:type: simulation
:lrm: 1800-2023 10.6.2 23.3.3 23.3.3.1 28.11 28.13
:issue: 450
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @port_force_strengths.expected
*/
module source(output wire [1:0] o, input wire [1:0] i);
  assign (pull1, weak0) o = i;
endmodule

module sink(input wire [1:0] i);
endmodule

module top;
  logic [1:0] d = 2'b01;
  wire p, q, z;
  wire [3:0] r;

  // The ports take bits of two nets, and a part of a third.
  source u(.o({p, q}), .i(d));
  sink s(.i({q, p}));
  source v(.o(r[2:1]), .i(d));
  sink t(.i(r[2:1]));
  // A switch passes the strength of its data on (28.13).
  nmos n(z, s.i[0], 1'b1);

  task show(string after);
    $display("%s: u.o %v %v, p %v, q %v, s.i %v %v, z %v", after, u.o[1], u.o[0], p, q, s.i[1],
             s.i[0], z);
    $display("  v.o %v %v, r %v %v %v %v, t.i %v %v", v.o[1], v.o[0], r[3], r[2], r[1], r[0],
             t.i[1], t.i[0]);
  endtask

  initial begin
    #1 show("start");
    force q = 1'b0;
    force t.i[0] = 1'b0;
    #1 show("force");
    d = 2'b10;
    #1 show("change");
    release q;
    release t.i[0];
    #1 show("release");
    force r[2] = 1'bz;
    #1 show("force z");
    release r[2];
    #1 show("release");
  end
endmodule
