/*
:name: sampled_containers
:description: elements, sizes and keys of the samples of containers in properties and procedures
:tags: proc assertion
:type: simulation
:lrm: 1800-2023 16.5.1 16.9.3 7.8 7.10
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @sampled_containers.expected
*/
`timescale 1ns/1ns
module top;
  bit clk; always #5 clk = !clk;
  int q[$], d[], a[int]; byte n; logic [7:0] m[4]; logic [3:0] p = 4'b1010;
  string log[4];
  function automatic int twice(int v); return 2 * v; endfunction
  // In a property: elements, sizes and keys of the samples.
  c1: cover property (@(posedge clk) q[0] == 7) log[0] = {log[0], $sformatf(" %0t", $time)};
  c2: cover property (@(posedge clk) $size(q) == n && q.size() == n) log[1] = {log[1], $sformatf(" %0t", $time)};
  c3: cover property (@(posedge clk) a.exists(3) && a[3] == 9 && a.num() == 1) log[2] = {log[2], $sformatf(" %0t", $time)};
  c4: cover property (@(posedge clk) d[n] == 5 && $past(q[$]) == 8) log[3] = {log[3], $sformatf(" %0t", $time)};
  // In a procedure.
  always @(posedge clk) begin
    automatic int i = n;
    n <= n + 1;
    q.push_front(6 + n); q.push_back(8);
    if (n == 1) a[3] = 9;
    if (n == 3) a.delete(3);
    d = new[n + 1](d); d[n] = 5; m[n[1:0]] = n;
    #1 $display("%0t: q0 %0d %0d past %0d size %0d %0d twice %0d %0d past m %0d %0d i %0d %0d", $time, $sampled(q[0]), q[0],
      $past(q[0], 1, , @(posedge clk)), $sampled(q.size()), $sampled($size(d)), $sampled(twice(n)), $past(twice(n), 1, , @(posedge clk)),
      $sampled(m[i]), $past(m[n[1:0]], 1, , @(posedge clk)), $sampled(i), $past(p[i], 1, , @(posedge clk)));
    if ($sampled(a.exists(3)) != $sampled(const'(a.exists(3))))
      $display("  key 3 %0d now %0d", $sampled(a.exists(3)), a.exists(3));
  end
  initial begin
    #48 foreach (log[k]) $display("c%0d%s", k + 1, log[k]);
    $finish;
  end
endmodule
