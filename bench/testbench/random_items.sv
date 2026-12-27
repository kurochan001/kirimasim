// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Random stimuli: ten kinds of transactions with the constraints that test
// benches write most, each randomized in turn. +rounds=<n> sets the length.
`timescale 1ns/1ns

package items_pkg;
  virtual class item;
    pure virtual function int unsigned key();
  endclass

  class aligned extends item;  // An aligned address in one of two windows.
    rand bit [31:0] addr;
    rand bit [1:0] size;
    constraint window { addr inside {[32'h1000:32'h1FFF], [32'h8000_0000:32'h8000_FFFF]}; }
    constraint align { size == 1 -> addr[0] == 0; size >= 2 -> addr[1:0] == 0; }
    function int unsigned key(); return addr ^ size; endfunction
  endclass

  class weighted extends item;  // Distributions of an opcode and a delay.
    typedef enum {READ, WRITE, ATOMIC, IDLE} op_t;
    rand op_t op;
    rand int unsigned delay;
    constraint mix { op dist {READ := 5, WRITE := 3, ATOMIC := 1, IDLE :/ 1}; }
    constraint wait_time { delay dist {0 := 6, [1:7] :/ 3, [8:63] :/ 1}; }
    function int unsigned key(); return {op, delay[15:0]}; endfunction
  endclass

  class packet extends item;  // A payload whose length is a field.
    rand bit [7:0] length;
    rand byte unsigned data[];
    constraint sizes { length inside {[4:32]}; data.size() == length; }
    constraint first { data[0] == length; }
    function int unsigned key(); return data.sum() with (int'(item)) + length; endfunction
  endclass

  class burst extends item;  // A burst that stays in its 4 KiB page.
    rand bit [31:0] addr;
    rand bit [7:0] beats;
    rand bit [2:0] size;
    constraint small_size { size <= 3; beats inside {1, 2, 4, 8, 16}; }
    constraint page { (addr % 4096) + (beats << size) <= 4096; }
    constraint align { (addr % (1 << size)) == 0; }
    function int unsigned key(); return addr + beats + size; endfunction
  endclass

  class ordered extends item;  // Growing times, one relation per element.
    rand int unsigned at[8];
    constraint bounds { foreach (at[i]) at[i] < 1000; }
    constraint grow { foreach (at[i]) if (i > 0) at[i] > at[i - 1]; }
    function int unsigned key(); return at[0] * 3 + at[7]; endfunction
  endclass

  class different extends item;  // Four different identifiers.
    rand bit [3:0] id[4];
    constraint all_different { unique {id}; }
    function int unsigned key(); return {id[0], id[1], id[2], id[3]}; endfunction
  endclass

  class cyclic extends item;  // Each identifier once before one comes again.
    randc bit [4:0] id;
    rand bit [15:0] data;
    function int unsigned key(); return {id, data}; endfunction
  endclass

  class header;
    rand bit [3:0] version, kind;
    constraint known { version inside {4, 6}; }
  endclass

  class nested extends item;  // An object in an object, with a relation.
    rand header h;
    rand bit [15:0] length;
    constraint by_version { h.version == 4 -> length <= 1500; h.version == 6 -> length >= 1280; }
    function new(); h = new; endfunction
    function int unsigned key(); return {h.version, h.kind, length}; endfunction
  endclass

  class chosen extends item;  // Fields that depend on a mode, solved first.
    typedef enum {OFF, SLOW, FAST} mode_t;
    rand mode_t mode;
    rand bit [9:0] rate;
    rand bit irq;
    constraint by_mode {
      if (mode == OFF) { rate == 0; irq == 0; }
      else if (mode == SLOW) rate inside {[1:100]};
      else rate inside {[500:1000]};
    }
    constraint order { solve mode before rate, irq; }
    function int unsigned key(); return {mode, rate, irq}; endfunction
  endclass

  class shaped extends item;  // Constrained at the call, on state of the test.
    rand bit [31:0] addr;
    rand bit [31:0] data;
    rand bit write;
    constraint usual { soft write == 0; addr[1:0] == 0; }
    function int unsigned key(); return addr ^ data ^ write; endfunction
  endclass
endpackage

module top;
  import items_pkg::*;
  initial begin
    automatic int unsigned rounds = 100, sum = 0, failed = 0;
    automatic aligned a = new;
    automatic weighted w = new;
    automatic packet p = new;
    automatic burst b = new;
    automatic ordered o = new;
    automatic different d = new;
    automatic cyclic c = new;
    automatic nested n = new;
    automatic chosen m = new;
    automatic shaped s = new;
    automatic bit [31:0] base = 32'h4000;
    automatic item all[$] = '{a, w, p, b, o, d, c, n, m, s};
    void'($value$plusargs("rounds=%d", rounds));
    repeat (rounds) begin
      failed += !a.randomize();
      failed += !w.randomize();
      failed += !p.randomize();
      failed += !b.randomize();
      failed += !o.randomize();
      failed += !d.randomize();
      failed += !c.randomize();
      failed += !n.randomize();
      failed += !m.randomize();
      failed += !s.randomize() with { addr inside {[base:base + 255]}; write == 1; };
      base += 256;
      foreach (all[i]) sum = {sum[30:0], sum[31]} ^ all[i].key();
    end
    $display("failed %0d, sum %h", failed, sum);
    $finish(0);
  end
endmodule
