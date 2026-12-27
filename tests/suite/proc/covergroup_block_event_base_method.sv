/*
:name: covergroup_block_event_base_method
:description: an embedded covergroup names methods of its class and its base, for its own object
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 19.4
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_block_event_base_method.expected
*/
module top;
  class base;
    int v;
    virtual task go(int n);
      v = n;
      #1;
      v = n + 1;
    endtask
    function void poke(int n);
      v = n;
    endfunction
    static function void count();
    endfunction
  endclass
  class item extends base;
    covergroup seen @@(begin run or end poke or end super_go);
      point: coverpoint v {bins b[] = {[0 : 7]};}
    endgroup
    covergroup counted @@(end count);
      point: coverpoint v {bins b[] = {[0 : 7]};}
    endgroup
    function new;
      seen = new;
      counted = new;
    endfunction
    task run;
      v = v + 1;
    endtask
    task super_go(int n);
      super.go(n);
    endtask
    virtual task go(int n);
      super_go(n);
      v = 7;
    endtask
  endclass
  item a = new, b = new;
  function void show;
    $display("%0.1f %0.1f %0.1f %0.1f", a.seen.get_inst_coverage(), b.seen.get_inst_coverage(),
             a.counted.get_inst_coverage(), b.counted.get_inst_coverage());
  endfunction
  initial begin
    a.v = 3;
    a.run();
    show();
    b.poke(1);
    b.poke(2);
    show();
    a.go(4);
    show();
    // A static method has no object: both take a sample.
    base::count();
    show();
  end
endmodule
