/*
:name: tagged_union_dynamic_members
:description: members of string, queue, dynamic array, real, class and structure types, which only tagged unions can have
:tags: values
:type: simulation
:lrm: 1800-2023 7.3.1, 7.3.2, 11.9
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @tagged_union_dynamic_members.expected
*/
class cell_t;
  int v;
  function new(int v); this.v = v; endfunction
endclass
module top;
  typedef struct { string name; int counts[2]; } named_t;
  typedef union tagged {
    void Empty; string Text; int List[$]; byte Bytes[]; real Real; cell_t Cell; named_t Named;
  } any_t;
  any_t a, b;
  function automatic string describe(any_t v);
    case (v) matches
      tagged Empty: return "empty";
      tagged Text .s: return {"text ", s};
      tagged List .q: return $sformatf("list of %0d, last %0d", q.size(), q[$]);
      tagged Bytes .d: return $sformatf("%0d bytes", d.size());
      tagged Real .r: return $sformatf("real %g", r);
      tagged Cell .c &&& c == null: return "no cell";
      tagged Cell .c: return $sformatf("cell %0d", c.v);
      tagged Named '{name: .n, counts: .k}: return $sformatf("%s %0d %0d", n, k[0], k[1]);
      default: return "undefined";
    endcase
  endfunction
  initial begin
    $display("%s", describe(a));
    a = tagged Text "one"; $display("%s", describe(a));
    a.Text = {a.Text, " two"}; $display("%s", describe(a));
    a = tagged List '{1, 2, 3}; $display("%s", describe(a));
    b = a;
    b.List.push_back(9);
    $display("%s; %s; %0d", describe(a), describe(b), a == b);
    void'(b.List.pop_back());
    $display("%0d", a == b);
    a = tagged Bytes '{0, 0, 0}; $display("%s", describe(a));
    a.Bytes[1] = 8; $display("%0d", a.Bytes[1]);
    a = tagged Real 0.25; $display("%s", describe(a));
    a = tagged Cell null; $display("%s", describe(a));
    b = tagged Cell null;
    $display("%0d", a == b);
    begin
      automatic cell_t c = new(6);
      a = tagged Cell c;
    end
    $display("%s, %0d", describe(a), a == b);
    b = a;
    b.Cell.v = 7;
    $display("%s, %0d", describe(a), a == b);
    a = tagged Named '{"n", '{4, 5}}; $display("%s", describe(a));
    a.Named.counts[1]++; $display("%0d", a.Named.counts[1]);
    a = tagged Empty;
    $display("%s", describe(a));
    // Nothing is left of what the members held.
    b = tagged Empty;
    $display("%0d", a == b);
  end
endmodule
