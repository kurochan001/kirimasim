/*
:name: covergroup_null_handle
:description: null in the handles of covergroups, assigned, compared, chosen, passed and returned, in variables, properties and containers
:tags: coverage
:type: simulation
:lrm: 1800-2023 19.3 8.4 11.4.5 11.4.11
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:issue: 430
:top_module: top
:expected_stdout: @covergroup_null_handle.expected
*/
module top;
  bit [1:0] v;
  covergroup cg;
    v: coverpoint v;
  endgroup
  class c;
    cg own, other = null;
    covergroup g;
      coverpoint v;
    endgroup
    function new(bit make);
      own = make ? new_cg() : null;
      if (make) g = new;
    endfunction
  endclass
  cg never, made = new, cleared = null, late, q[$], byName[string], two[2];
  c without = new(0), with_one = new(1);

  function automatic cg new_cg();
    cg local_one;
    if (local_one == null) local_one = new;
    return local_one;
  endfunction
  function automatic cg pass(cg h, bit keep);
    if (!keep) return null;
    return h;
  endfunction
  function automatic string kind(cg h);
    return h == null ? "null" : h != made ? "another" : "made";
  endfunction

  initial begin
    $display("variables %s %s %s", kind(never), kind(made), kind(cleared));
    $display("operators %b%b%b%b %b%b%b%b", never == null, never != null, never === null,
             never !== null, null == made, null != made, null === made, null !== made);
    $display("handles %b%b%b", never == cleared, never == made, made === never);
    if (never) $display("wrong"); else if (made) $display("conditions");
    if (!never && !(!made)) $display("negations");
    cleared = made;
    $write("assigned %s", kind(cleared));
    cleared = null;
    $display(" %s", kind(cleared));
    cleared = made != null ? null : made;
    $display("chosen %s %s", kind(cleared), kind(1 ? made : null));
    $display("functions %s %s %s %s", kind(pass(made, 1)), kind(pass(made, 0)), kind(null),
             kind(new_cg()));
    q.push_back(made);
    q.push_back(null);
    byName["a"] = null;
    byName["b"] = made;
    two = '{null, made};
    $display("containers %s %s %s %s %s %s", kind(q[0]), kind(q[1]), kind(byName["a"]),
             kind(byName["b"]), kind(two[0]), kind(two[1]));
    $display("properties %s %s %s %b%b", kind(without.own), kind(with_one.own),
             kind(with_one.other), without.g == null, with_one.g == null);
    // Without an instance, the type still has its coverage.
    $display("coverage %.2f", never.get_coverage());
    fork
      begin
        wait (late != null);
        late.sample();
        $display("waited %0t %.2f", $time, late.get_inst_coverage());
      end
      #5 late = new;
    join
  end
endmodule
