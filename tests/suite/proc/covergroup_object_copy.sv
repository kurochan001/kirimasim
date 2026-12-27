/*
:name: covergroup_object_copy
:description: a shallow copy has no instance of an embedded covergroup and shares none
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 8.12 19.4
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_object_copy.expected
*/
module top;
  covergroup shared with function sample (int value);
    point: coverpoint value {bins b[] = {[0 : 3]};}
  endgroup
  class item;
    int v;
    shared other;
    covergroup own;
      point: coverpoint v {bins b[] = {[0 : 3]};}
    endgroup
    function new;
      own = new;
      other = new;
    endfunction
    function void run(int value);
      v = value;
      if (own != null) own.sample();
      other.sample(value);
    endfunction
  endclass
  // The instance of a derived covergroup is that of the object too.
  class more extends item;
    covergroup extends own;
      extra: coverpoint v {bins b[] = {[0 : 3]};}
    endgroup
  endclass
  item a, b, c;
  more m;
  initial begin
    a = new;
    a.run(1);
    b = new a;
    // The handle of a covergroup of the module is copied, and that of the
    // embedded one is not.
    $display("%b %b %b", a.own == null, b.own == null, b.other == null);
    b.run(2);
    $display("%0.1f %0.1f", a.own.get_inst_coverage(), a.other.get_inst_coverage());
    a.run(3);
    $display("%0.1f %0.1f", a.own.get_inst_coverage(), a.other.get_inst_coverage());
    m = new;
    c = new m;
    $display("%b %b", m.own == null, c.own == null);
  end
endmodule
