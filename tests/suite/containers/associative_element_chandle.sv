/*
:name: associative_element_chandle
:description: associative arrays of chandles: entries, copies between arrays, foreach, deletion and a locator method
:tags: containers
:type: simulation
:lrm: 1800-2023 6.14, 7.8, 7.9, 7.12.1
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @associative_element_chandle.expected
*/
module top;
  class holder;
    chandle p[string];
  endclass
  chandle m[int], one, found[$];
  holder o = new;
  int nulls;
  initial begin
    $display("%0d %0d", m.size(), m.exists(3));
    m[2] = null;
    m[5] = one;
    o.p["a"] = m[5];
    $display("%0d %b %0d %b", m.size(), m[2] == null, o.p.size(), o.p["a"] == null);
    foreach (m[k]) if (m[k] == null) nulls++;
    found = m.find with (item == null);
    m.delete(2);
    $display("%0d %0d %0d", nulls, found.size(), m.size());
    $finish(0);
  end
endmodule
