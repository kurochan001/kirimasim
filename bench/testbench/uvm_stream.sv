// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// A UVM test bench of the usual shape: a sequence of random items, a driver,
// a monitor on each side, analysis ports, a scoreboard with a reference model
// and a subscriber that counts coverage, around a stage that adds, masks or
// shifts. +items=<n> sets the length. Needs uvm-core with UVM_NO_DPI.
`timescale 1ns/1ns

interface stream_if (input logic clk);
  logic        valid, ready;
  logic [1:0]  op;
  logic [31:0] a, b;
  logic        out_valid;
  logic [31:0] out;
endinterface

module stage (stream_if bus);
  logic [1:0] pause = 0;
  assign bus.ready = pause != 2'd3;
  always_ff @(posedge bus.clk) begin
    pause         <= pause + 2'd1;
    bus.out_valid <= bus.valid && bus.ready;
    unique case (bus.op)
      2'd0: bus.out <= bus.a + bus.b;
      2'd1: bus.out <= bus.a & bus.b;
      2'd2: bus.out <= bus.a ^ bus.b;
      2'd3: bus.out <= bus.a << bus.b[4:0];
    endcase
  end
endmodule

package stream_pkg;
  import uvm_pkg::*;
  `include "uvm_macros.svh"

  class stream_item extends uvm_sequence_item;
    rand bit [1:0]  op;
    rand bit [31:0] a, b;
    rand int        gap;
    constraint few_gaps { gap inside {[0:3]}; gap dist {0 := 6, [1:3] := 1}; }
    constraint shifts { op == 3 -> b < 32; }
    `uvm_object_utils_begin(stream_item)
      `uvm_field_int(op, UVM_ALL_ON)
      `uvm_field_int(a, UVM_ALL_ON)
      `uvm_field_int(b, UVM_ALL_ON)
      `uvm_field_int(gap, UVM_ALL_ON | UVM_NOCOMPARE)
    `uvm_object_utils_end
    function new(string name = "stream_item");
      super.new(name);
    endfunction
  endclass

  class result_item extends uvm_sequence_item;
    bit [31:0] value;
    `uvm_object_utils(result_item)
    function new(string name = "result_item");
      super.new(name);
    endfunction
  endclass

  class stream_sequence extends uvm_sequence #(stream_item);
    int unsigned items = 100;
    `uvm_object_utils(stream_sequence)
    function new(string name = "stream_sequence");
      super.new(name);
    endfunction
    task body();
      repeat (items) begin
        stream_item item = stream_item::type_id::create("item");
        start_item(item);
        if (!item.randomize()) `uvm_error("SEQ", "randomize failed")
        finish_item(item);
      end
    endtask
  endclass

  class stream_driver extends uvm_driver #(stream_item);
    virtual stream_if bus;
    `uvm_component_utils(stream_driver)
    function new(string name, uvm_component parent);
      super.new(name, parent);
    endfunction
    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      if (!uvm_config_db#(virtual stream_if)::get(this, "", "bus", bus))
        `uvm_fatal("DRV", "no interface")
    endfunction
    task run_phase(uvm_phase phase);
      bus.valid <= 0;
      forever begin
        seq_item_port.get_next_item(req);
        repeat (req.gap) @(posedge bus.clk);
        bus.valid <= 1;
        bus.op    <= req.op;
        bus.a     <= req.a;
        bus.b     <= req.b;
        do @(posedge bus.clk); while (!bus.ready);
        bus.valid <= 0;
        seq_item_port.item_done();
      end
    endtask
  endclass

  class stream_monitor extends uvm_monitor;
    virtual stream_if bus;
    uvm_analysis_port #(stream_item) requests;
    uvm_analysis_port #(result_item) results;
    `uvm_component_utils(stream_monitor)
    function new(string name, uvm_component parent);
      super.new(name, parent);
    endfunction
    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      requests = new("requests", this);
      results = new("results", this);
      if (!uvm_config_db#(virtual stream_if)::get(this, "", "bus", bus))
        `uvm_fatal("MON", "no interface")
    endfunction
    task run_phase(uvm_phase phase);
      forever begin
        @(posedge bus.clk);
        if (bus.out_valid) begin
          result_item seen = result_item::type_id::create("seen");
          seen.value = bus.out;
          results.write(seen);
        end
        if (bus.valid && bus.ready) begin
          stream_item seen = stream_item::type_id::create("seen");
          seen.op = bus.op;
          seen.a = bus.a;
          seen.b = bus.b;
          requests.write(seen);
        end
      end
    endtask
  endclass

  `uvm_analysis_imp_decl(_request)
  `uvm_analysis_imp_decl(_result)

  class stream_scoreboard extends uvm_scoreboard;
    uvm_analysis_imp_request #(stream_item, stream_scoreboard) requests;
    uvm_analysis_imp_result #(result_item, stream_scoreboard) results;
    bit [31:0] expected[$];
    int unsigned matched, wrong;
    bit [31:0] sum;
    `uvm_component_utils(stream_scoreboard)
    function new(string name, uvm_component parent);
      super.new(name, parent);
    endfunction
    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      requests = new("requests", this);
      results = new("results", this);
    endfunction
    function void write_request(stream_item t);
      case (t.op)
        0: expected.push_back(t.a + t.b);
        1: expected.push_back(t.a & t.b);
        2: expected.push_back(t.a ^ t.b);
        3: expected.push_back(t.a << t.b[4:0]);
      endcase
    endfunction
    function void write_result(result_item t);
      if (expected.size() == 0 || expected.pop_front() != t.value) wrong++;
      else matched++;
      sum = {sum[30:0], sum[31]} ^ t.value;
    endfunction
    function void report_phase(uvm_phase phase);
      `uvm_info("SCB", $sformatf("matched %0d, wrong %0d, sum %h", matched, wrong, sum), UVM_NONE)
    endfunction
  endclass

  class stream_coverage extends uvm_subscriber #(stream_item);
    stream_item seen;
    covergroup cg;
      op: coverpoint seen.op;
      low: coverpoint seen.a[3:0];
      both: cross op, low;
    endgroup
    `uvm_component_utils(stream_coverage)
    function new(string name, uvm_component parent);
      super.new(name, parent);
      cg = new;
    endfunction
    function void write(stream_item t);
      seen = t;
      cg.sample();
    endfunction
    function void report_phase(uvm_phase phase);
      `uvm_info("COV", $sformatf("coverage %.2f", cg.get_inst_coverage()), UVM_NONE)
    endfunction
  endclass

  class stream_env extends uvm_env;
    uvm_sequencer #(stream_item) sequencer;
    stream_driver driver;
    stream_monitor monitor;
    stream_scoreboard scoreboard;
    stream_coverage coverage;
    `uvm_component_utils(stream_env)
    function new(string name, uvm_component parent);
      super.new(name, parent);
    endfunction
    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      sequencer = new("sequencer", this);
      driver = stream_driver::type_id::create("driver", this);
      monitor = stream_monitor::type_id::create("monitor", this);
      scoreboard = stream_scoreboard::type_id::create("scoreboard", this);
      coverage = stream_coverage::type_id::create("coverage", this);
    endfunction
    function void connect_phase(uvm_phase phase);
      driver.seq_item_port.connect(sequencer.seq_item_export);
      monitor.requests.connect(scoreboard.requests);
      monitor.requests.connect(coverage.analysis_export);
      monitor.results.connect(scoreboard.results);
    endfunction
  endclass

  class stream_test extends uvm_test;
    stream_env env;
    `uvm_component_utils(stream_test)
    function new(string name, uvm_component parent);
      super.new(name, parent);
    endfunction
    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      env = stream_env::type_id::create("env", this);
    endfunction
    task run_phase(uvm_phase phase);
      stream_sequence sequence_ = stream_sequence::type_id::create("sequence_");
      void'($value$plusargs("items=%d", sequence_.items));
      phase.raise_objection(this);
      sequence_.start(env.sequencer);
      #100;
      phase.drop_objection(this);
    endtask
  endclass
endpackage

module uvm_stream;
  import uvm_pkg::*;
  import stream_pkg::*;
  logic clk = 0;
  always #5 clk = !clk;
  stream_if bus (clk);
  stage dut (bus);
  initial begin
    uvm_config_db#(virtual stream_if)::set(null, "*", "bus", bus);
    run_test("stream_test");
  end
endmodule
