/*
:name: sva_recursive_places
:description: recursive properties of a package, an interface, a clocking block and a checker, used from a procedure, an expect and a generate loop
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.12.17 16.14.6 16.17 17.3 F.7
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_recursive_places.expected
*/
package lib;
  property hold(p); p and (1'b1 |=> hold(p)); endproperty
  // Each instance has its own count.
  property bounded(p, local input int left);
    p or (left > 0 and (1'b1 |=> bounded(p, left - 1)));
  endproperty
endpackage

interface bus(input bit clk);
  bit ready;
  property stays; ready and (1'b1 |=> stays); endproperty
endinterface

checker watch(event clk, logic start, logic p, string name);
  property on; p and (1'b1 |=> on); endproperty
  check: assert property (@clk start |-> on) else $display("%0d %s", top.t, name);
endchecker

module top;
  import lib::*;
  bit clk, go, a = 1;
  bit [1:0] each = 2'b11;
  int t;
  // The ticks are at 10, 20, 30 and so on; what changes changes at 5, 15, 25.
  always #5 begin
    t += 5;
    clk = t % 10 == 0;
  end
  bus b(clk);
  clocking cb @(posedge clk);
    property low; !go and (1'b1 |=> low); endproperty
  endclocking
  watch w(posedge clk, go, a, "checker");
  always @(posedge clk) begin
    automatic int k = t;
    if (go) begin
      kept: assert property (hold(a || k == 30)) else $display("%0d kept %0d", t, k);
      soon: assert property (bounded(!a, k / 10)) $display("%0d soon %0d", t, k);
        else $display("%0d late %0d", t, k);
    end
  end
  for (genvar i = 0; i < 2; i++) begin : loop
    one: assert property (@(posedge clk) go |=> hold(each[i])) else $display("%0d loop %0d", t, i);
  end
  ready: assert property (@(posedge clk) go |=> b.stays) else $display("%0d bus", t);
  quiet: assert property (@(posedge clk) $fell(go) |-> cb.low) else $display("%0d go again", t);
  initial begin
    expect (@(posedge clk) hold(!go)) else $display("%0d went", t);
  end
  initial begin
    b.ready = 1;
    wait (t == 15) go = 1;
    wait (t == 35) go = 0;
    wait (t == 45) each = 2'b01;
    wait (t == 55) a = 0;
    wait (t == 65) begin a = 1; each = 2'b10; end
    wait (t == 75) b.ready = 0;
    wait (t == 85) go = 1;
    wait (t == 95) go = 0;
    wait (t == 125) $finish(0);
  end
endmodule
