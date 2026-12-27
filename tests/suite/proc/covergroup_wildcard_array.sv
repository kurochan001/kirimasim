/*
:name: covergroup_wildcard_array
:description: a wildcard bin resolves the elements of an array as the values of a list
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.5.1.2 19.5.4 19.5.7
:issue: 440
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_wildcard_array.expected
*/
module top;
  // Of four bits: none of the first, 2 and 3, and 4 (not 20).
  localparam logic [5:0] SET[3] = '{6'b01x011, 6'b00001x, 6'b0x0100};
  // -2 and -1, 1, and nothing of 8 to 11.
  localparam logic signed [5:0] SIGNED[3] = '{6'sb11111x, 6'sb000001, 6'sb0010xx};
  bit [3:0] x;
  bit signed [3:0] s;
  covergroup by_list;
    u: coverpoint x { wildcard bins w[] = {6'b01x011, 6'b00001x, 6'b0x0100}; }
    v: coverpoint s { wildcard bins w[] = {6'sb11111x, 6'sb000001, 6'sb0010xx}; }
  endgroup
  covergroup by_array;
    u: coverpoint x { wildcard bins w[] = SET; }
    v: coverpoint s { wildcard bins w[] = SIGNED; }
  endgroup
  by_list l = new;
  by_array a = new;
  int covered, total, last[4];
  initial begin
    for (int i = 0; i < 16; ++i) begin
      x = 4'(i);
      s = 4'(i - 8);
      l.sample();
      a.sample();
      void'(l.u.get_inst_coverage(covered, total));
      if (covered > last[0]) $display("list %0d", x);
      last[0] = covered;
      void'(a.u.get_inst_coverage(covered, total));
      if (covered > last[1]) $display("array %0d", x);
      last[1] = covered;
      void'(l.v.get_inst_coverage(covered, total));
      if (covered > last[2]) $display("signed list %0d", s);
      last[2] = covered;
      void'(a.v.get_inst_coverage(covered, total));
      if (covered > last[3]) $display("signed array %0d", s);
      last[3] = covered;
    end
    void'(a.u.get_inst_coverage(covered, total));
    $display("bins %0d", total);
    void'(a.v.get_inst_coverage(covered, total));
    $display("signed bins %0d", total);
  end
endmodule
