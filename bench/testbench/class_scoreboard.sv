// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// A class-based test bench without a library: a generator, a driver, a
// monitor, a reference model and a scoreboard, joined by mailboxes, around a
// memory with a pipeline of two stages. +items=<n> sets the length.
`timescale 1ns/1ns

interface mem_if (input logic clk);
  logic        valid, write;
  logic [11:0] addr;
  logic [31:0] wdata;
  logic        done;
  logic [31:0] rdata;
endinterface

module memory (mem_if bus);
  logic [31:0] cells [4096] = '{default: 0};
  logic        valid_q;
  logic [11:0] addr_q;
  always_ff @(posedge bus.clk) begin
    valid_q  <= bus.valid;
    addr_q   <= bus.addr;
    if (bus.valid && bus.write) cells[bus.addr] <= bus.wdata;
    bus.done  <= valid_q;
    bus.rdata <= cells[addr_q];
  end
endmodule

package bench_pkg;
  virtual class item;
    static int made;
    int id;
    function new(); id = made++; endfunction
    pure virtual function string kind();
    virtual function bit same(item other); return other != null && kind() == other.kind(); endfunction
  endclass

  class access extends item;
    bit        write;
    bit [11:0] addr;
    bit [31:0] data;
    function string kind(); return write ? "write" : "read"; endfunction
    function bit same(item other);
      access a;
      if (!super.same(other) || !$cast(a, other)) return 0;
      return a.addr == addr && a.data == data;
    endfunction
    function access copy();
      copy = new;
      copy.write = write;
      copy.addr = addr;
      copy.data = data;
    endfunction
  endclass

  virtual class component;
    string name;
    int unsigned handled;
    function new(string name); this.name = name; endfunction
    pure virtual task run();
    virtual function void report();
      $display("%s %0d", name, handled);
    endfunction
  endclass

  class generator extends component;
    mailbox #(access) out;
    int unsigned items, state;
    function new(string name, mailbox #(access) out, int unsigned items);
      super.new(name);
      this.out = out;
      this.items = items;
      state = 32'h2545F491;
    endfunction
    function int unsigned next();
      state ^= state << 13;
      state ^= state >> 17;
      state ^= state << 5;
      return state;
    endfunction
    task run();
      repeat (items) begin
        access a = new;
        a.write = next() % 3 == 0;
        a.addr = next();
        a.data = next();
        out.put(a);
        ++handled;
      end
    endtask
  endclass

  class driver extends component;
    virtual mem_if bus;
    mailbox #(access) in;
    function new(string name, virtual mem_if bus, mailbox #(access) in);
      super.new(name);
      this.bus = bus;
      this.in = in;
    endfunction
    task run();
      access a;
      bus.valid <= 0;
      forever begin
        in.get(a);
        @(posedge bus.clk);
        bus.valid <= 1;
        bus.write <= a.write;
        bus.addr  <= a.addr;
        bus.wdata <= a.data;
        @(posedge bus.clk);
        bus.valid <= 0;
        ++handled;
      end
    endtask
  endclass

  class monitor extends component;
    virtual mem_if bus;
    mailbox #(access) out;
    access waiting[$];
    function new(string name, virtual mem_if bus, mailbox #(access) out);
      super.new(name);
      this.bus = bus;
      this.out = out;
    endfunction
    task run();
      forever begin
        @(posedge bus.clk);
        if (bus.done === 1 && waiting.size() != 0) begin
          access a = waiting.pop_front();
          if (!a.write) a.data = bus.rdata;
          out.put(a);
          ++handled;
        end
        if (bus.valid === 1) begin
          access a = new;
          a.write = bus.write;
          a.addr = bus.addr;
          a.data = bus.wdata;
          waiting.push_back(a);
        end
      end
    endtask
  endclass

  class model;
    int unsigned stored [bit [11:0]];
    function void apply(access a);
      if (a.write) stored[a.addr] = a.data;
      else a.data = stored.exists(a.addr) ? stored[a.addr] : 0;
    endfunction
  endclass

  class scoreboard extends component;
    mailbox #(access) seen;
    access expected[$];
    model ref_model;
    int unsigned per_kind [string];
    int unsigned wrong, sum;
    function new(string name, mailbox #(access) seen);
      super.new(name);
      this.seen = seen;
      ref_model = new;
    endfunction
    function void expect_item(access a);
      access e = a.copy();
      ref_model.apply(e);
      expected.push_back(e);
    endfunction
    task run();
      access a, e;
      forever begin
        seen.get(a);
        e = expected.pop_front();
        if (!e.same(a)) begin
          ++wrong;
          $display("%s: %s %h: %h is not %h", name, a.kind(), a.addr, a.data, e.data);
        end
        per_kind[a.kind()]++;
        sum = {sum[30:0], sum[31]} ^ a.data;
        ++handled;
      end
    endtask
    function void report();
      super.report();
      foreach (per_kind[k]) $display("  %s %0d", k, per_kind[k]);
      $display("  wrong %0d, sum %h", wrong, sum);
    endfunction
  endclass
endpackage

module top;
  import bench_pkg::*;
  logic clk = 0;
  always #5 clk = ~clk;
  mem_if bus (clk);
  memory dut (bus);

  initial begin
    automatic int unsigned items = 1000;
    automatic mailbox #(access) made = new(4), sent = new(4), seen = new;
    component all[$];
    generator gen;
    driver drv;
    monitor mon;
    scoreboard sb;
    void'($value$plusargs("items=%d", items));
    gen = new("generator", made, items);
    drv = new("driver", bus, sent);
    mon = new("monitor", bus, seen);
    sb = new("scoreboard", seen);
    all = '{gen, drv, mon, sb};
    foreach (all[i]) begin
      automatic component c = all[i];
      fork c.run(); join_none
    end
    fork
      forever begin
        access a;
        made.get(a);
        sb.expect_item(a);
        sent.put(a);
      end
    join_none
    wait (sb.handled == items);
    foreach (all[i]) all[i].report();
    $finish(0);
  end
endmodule
