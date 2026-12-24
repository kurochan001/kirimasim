/*
:name: pattern_case_wildcards
:description: casez ignores z and casex also x, in the tag, in constants and in nested members of a pattern
:tags: values
:type: simulation
:lrm: 1800-2023 12.5.1, 12.6.1
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @pattern_case_wildcards.expected
*/
typedef union tagged packed { logic [3:0] A; logic [3:0] B; } item_t;  // 5 bits: the tag, 4 bits
module top;
  item_t it;
  function automatic string plain(item_t v);
    case (v) matches
      tagged A 4'b10zz: return "A 10zz";
      tagged A .n: return $sformatf("A %b", n);
      tagged B .n: return $sformatf("B %b", n);
      default: return "nothing";
    endcase
  endfunction
  function automatic string z(item_t v);
    casez (v) matches
      tagged A 4'b10zz: return "A 10zz";
      tagged A .n: return $sformatf("A %b", n);
      tagged B .n: return $sformatf("B %b", n);
      default: return "nothing";
    endcase
  endfunction
  function automatic string x(item_t v);
    casex (v) matches
      tagged A 4'b10xx: return "A 10xx";
      tagged A .n: return $sformatf("A %b", n);
      tagged B .n: return $sformatf("B %b", n);
      default: return "nothing";
    endcase
  endfunction
  task show(logic [4:0] bits);
    it = item_t'(bits);
    $display("%b: %s, %s, %s", bits, plain(it), z(it), x(it));
  endtask
  initial begin
    show(5'b0_1011);
    show(5'b0_0111);
    show(5'b0_10zz);
    show(5'b0_1x01);
    show(5'b1_10z1);
    show(5'bz_1000);
    show(5'bx_0100);
  end
endmodule
