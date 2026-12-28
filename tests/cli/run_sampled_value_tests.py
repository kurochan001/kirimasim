#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Test sampled operands, clock history and the serialized bindings (16.5.1, 16.9.3)."""
import argparse
import itertools
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import bounded_run  # noqa: E402


def gated_cases():
    # A false, unknown or high-impedance gate does not shift history
    # (16.9.3). The current edge never contributes to its own $past.
    for depth in (1, 2, 4):
        shifts = []
        steps = []
        for tick, gate in enumerate('01x01z1010011'):
            value = 2 * tick + 1
            expected = shifts[-depth] if len(shifts) >= depth else 41
            steps.append(f"    d={value}; want={expected}; valid=1'b{gate}; #1 clk=1; #1 clk=0;")
            if gate == '1':
                shifts.append(value)
        yield f'concurrent_gate_{depth}', f"""
module top;
  bit clk;
  logic valid;
  int d=41, want, matched;
  assert property (@(posedge clk) $past(d,{depth},valid) == want)
    matched++; else $fatal(1,"wrong history");
  initial begin
{chr(10).join(steps)}
    if (matched != {len(steps)}) $fatal(1,"missing attempts");
    $display("ok");
  end
endmodule""", None


def sampled_unary_cases():
    # Check against Python integers, not against a second call to the
    # same sampled-value function. Change d again in Active on each edge.
    for width in (1, 8, 65, 129):
        mask = (1 << width) - 1
        previous = 0
        steps = []
        for i in (0, 1, 1, 0, mask, mask - 1, 0, 1 << (width - 1)):
            v = i & mask
            checks = [not previous, not (v & 1 and not previous & 1),
                      not (previous & 1 and not v & 1), previous != v,
                      previous == v, not v, bool(previous)]
            expect = ''.join('1' if check else '0' for check in checks)
            steps.append(f"    d={width}'h{v:x}; want=7'b{expect}; "
                         f"inv={width}'h{previous ^ mask:x}; neg={width}'h{(-previous) & mask:x}; "
                         "#1 clk=1; #1 clk=0;")
            previous = v
        yield f'unary_samples_{width}', f"""
module top;
  bit clk;
  bit [{width-1}:0] d, inv, neg;
  bit [6:0] want;
  int matched;
  always @(posedge clk) d = ~d;
  assert property (@(posedge clk)
    ({{!($past(d)), !$rose(d), !$fell(d), !$stable(d), !$changed(d),
       !$sampled(d), |$past(d)}} == want) &&
    (~$past(d) == inv) && (-$past(d) == neg))
      matched++; else $fatal(1,"wrong sampled operand");
  initial begin
{chr(10).join(steps)}
    if (matched != {len(steps)}) $fatal(1,"missing attempts");
    $display("ok");
  end
endmodule""", None


def sampled_function_cases():
    # Procedural writes on the edge must not change the arguments. Include
    # a call through another function and an argument from a previous edge.
    for width in (1, 4, 32, 65, 129):
        steps = []
        previous = 0
        for n in (0, 1, 3, 7, (1 << width) - 1, 1 << (width - 1)):
            bits = n & ((1 << width) - 1)
            count = bits.bit_count()
            steps.append(f"    d={width}'h{bits:x}; want={count}; prior={previous}; "
                         "#1 clk=1; #1 clk=0;")
            previous = count
        yield f'predicate_calls_{width}', f"""
module top;
  bit clk;
  bit [{width - 1}:0] d;
  int want, prior, n;
  function automatic int ones(input bit [{width - 1}:0] word);
    return $countones(word);
  endfunction
  function automatic bit odd(input bit [{width - 1}:0] word);
    int c = ones(word);
    return c[0];
  endfunction
  always @(posedge clk) d = ~d;
  assert property (@(posedge clk)
    !odd('0) && odd(d) == want[0] && $countones(d) == want &&
    $countbits(d, 1'b0) == {width}-want && ones($past(d)) == prior)
      n++; else $fatal(1,"sampled argument");
  initial begin
{chr(10).join(steps)}
    if (n!={len(steps)}) $fatal(1,"attempts");
    $display("ok");
  end
endmodule""", None
    yield 'predicate_four_state', """
module top;
  bit clk;
  logic [7:0] d;
  int n;
  function automatic bit mixed(logic [7:0] a);
    return $countbits(a,1'bx,1'bz)==3 && $countones(a)==2;
  endfunction
  always @(posedge clk) d='1;
  assert property (@(posedge clk) mixed(d)) n++; else $fatal(1,"mixed");
  initial begin
    d=8'b0x1z_010x; #1 clk=1; #1;
    if (n!=1) $fatal(1,"attempts");
    $display("ok");
  end
endmodule""", None
    yield 'predicate_live_read', """
module top;
  bit clk, d, other; int n;
  function automatic bit live(bit value); return value ^ other; endfunction
  function automatic bit wrap(bit value); return live(value); endfunction
  assert property (@(posedge clk) wrap(d)) n++; else $fatal(1, "live");
  // The argument is the sample, what the body reads is not.
  always @(posedge clk) begin d <= 1; other <= !d; end
  initial begin
    repeat (4) begin #1 clk=1; #1 clk=0; other = 0; end
    if (n!=4) $fatal(1,"attempts");
    $display("ok");
  end
endmodule""", None
    yield 'predicate_real_local', """
module top;
  bit clk, d;
  int n;
  function automatic bit half(bit value); real r = value; return r > 0.5; endfunction
  function automatic bit wrap(bit value); return half(value); endfunction
  assert property (@(posedge clk) wrap(d) == $sampled(d)) n++; else $fatal(1, "real local");
  always @(posedge clk) d <= !d;
  initial begin repeat (4) begin #1 clk=1; #1 clk=0; end
    if (n!=4) $fatal(1,"attempts"); $display("ok"); end
endmodule""", None
    yield 'predicate_string_local', """
module top;
  bit clk, d;
  function automatic bit half(bit value); string s = "x"; return s.len() == value; endfunction
  function automatic bit wrap(bit value); return half(value); endfunction
  assert property (@(posedge clk) wrap(d));
endmodule""", 'sampled function outside the pure subset'


def sampled_index_cases():
    # Array and selectors change on the same edge in Active. Compute three
    # independent expected values from the values driven before that edge.
    for width in (1, 8, 65, 129):
        for reverse in (False, True):
            outer = (1, -1) if reverse else (-1, 1)
            inner = (3, 4) if reverse else (4, 3)
            rows = list(range(-1, 2))[::(-1 if reverse else 1)]
            cols = [inner[0], inner[1]]
            mask = (1 << width) - 1

            def literal(x):
                return f"{width}'h{x & mask:x}"

            def value(tick, i, j):
                x = (3 * i + j + tick) & mask
                return (x ^ (((tick + j) & 1) << (width - 1))) & mask

            def array(tick):
                return "'{" + ','.join("'{" + ','.join(literal(value(tick, i, j))
                                                        for j in cols) + '}' for i in rows) + '}'

            steps = []
            history = [value(0, 1, 3)] * 2
            for tick in range(1, 9):
                i, j = rows[tick % len(rows)], cols[tick % len(cols)]
                current = value(tick, i, j)
                steps.append(f'    m={array(tick)}; i={i}; j={j}; now={literal(current)}; '
                             f'last={literal(history[-1])}; older={literal(history[-2])}; '
                             '#1 clk=1; #1 clk=0;')
                history.append(current)
            yield f'index_{width}_{reverse}', f"""
module top;
  bit clk;
  int i=1, j=3, matches_seen;
  logic [{width-1}:0] m[{outer[0]}:{outer[1]}][{inner[0]}:{inner[1]}]={array(0)};
  logic [{width-1}:0] now, last, older;
  always @(posedge clk) begin
    m[i][j] = ~m[i][j]; i = 5; j = -2;
  end
  assert property (@(posedge clk) (m[i][j] === now) && ($sampled(m[i][j]) === now) &&
                   ($past(m[i][j]) === last) && ($past(m[i][j],2) === older))
    matches_seen++; else $fatal(1,"index history");
  initial begin
{chr(10).join(steps)}
    if (matches_seen!={len(steps)}) $fatal(1,"attempts");
    $display("ok");
  end
endmodule""", None
    yield 'packed_sampled_index', """
module top;
  bit clk;
  bit [1:0] sel;
  bit [0:3] data;
  int hits;
  always @(posedge clk) begin sel = 1; data = 0; end
  cover property (@(posedge clk) data[sel]) hits++;
  initial begin
    data=4'b0010; sel=2; #1 clk=1; #1 clk=0;
    data=4'b0001; sel=3; #1 clk=1; #1;
    if (hits!=2) $fatal(1,"packed");
    $display("ok");
  end
endmodule""", None
    yield 'invalid_sampled_index', """
module top;
  bit clk;
  logic [2:0] s;
  logic [64:0] data[4:2];
  bit [7:0] mask[4:2];
  int n;
  assert property (@(posedge clk) data[s] === 'x && mask[s] == 0)
    n++; else $fatal(1,"bad index");
  initial begin
    data='{default:'1}; mask='{default:'1};
    s=0; #1 clk=1; #1 clk=0;
    s=3'bx10; #1 clk=1; #1 clk=0;
    s='z; #1 clk=1; #1;
    if (n!=3) $fatal(1,"attempts");
    $display("ok");
  end
endmodule""", None


def sampled_member_cases():
    # 7.2, 16.5.1, 16.6, 16.9.3. Both members change in Active. Sample
    # the selected element and its index together, also in the history.
    for scope in ("", "g."):
        for shape, dims, index in (("single", "", ""), ("fixed", "[2:1]", "[1]"),
                                   ("variable", "[2:1]", "[i]")):
            member = f"{scope}pair{index}"
            declaration = f"pair_t pair{dims};"
            if scope:
                declaration = f"if (1) begin : g {declaration} end"
            yield f"member_{shape}_{'generate' if scope else 'module'}", f"""
module top;
  typedef struct {{ logic a; logic b; }} pair_t;
  {declaration}
  int i, hits;
  bit clk, want;
  logic prev;
  always @(posedge clk) begin
    {member}.a = want; {member}.b = !want; i = 0;
  end
  assert property (@(posedge clk)
    {member}.b === want && $sampled({member}.a) === !want &&
    $past({member}.b) === prev && $past({member}.a) === !prev)
    hits++; else $fatal(1,"member history");
  initial begin
    for (int t=0; t<4; t++) begin
      i = 1 + t%2; want = t%2;
      {member}.a = !want; {member}.b = want;
      #1 clk=1; #1 clk=0; prev=want;
    end
    if (hits!=4) $fatal(1,"attempts");
    $display("ok");
  end
endmodule""", None
    # The outer index, the member index and the selected bits all have
    # a history. The declaration, when present, overrides member defaults.
    rows = "'{'{0, '{'{7,8}, 0}}, '{1, '{'{-5,6}, 1}}}"
    for source, init, first in (("default", "", -4), ("declaration", f" = {rows}", -5)):
        yield f"member_initial_{source}", f"""
module top;
  typedef struct {{ logic signed [64:0] lane[2:1] = '{{-4,3}}; bit spare; }} data_t;
  typedef struct {{ bit tag; data_t data; }} row_t;
  row_t bank[0:1]{init};
  bit clk;
  int i=1, j=2, hits;
  int want, prev={first}, older={first};
  always @(posedge clk) begin
    bank[i].data.lane[j] = 0; i = 3; j = 0;
  end
  assert property (@(posedge clk)
    bank[i].data.lane[j] === want && bank[i].data.lane[j][64] === want[31] &&
    $past(bank[i].data.lane[j]) === prev && $past(bank[i].data.lane[j],2) === older)
    hits++; else $fatal(1,"nested history");
  initial begin
    for (int t=0; t<6; t++) begin
      i = t%2; j = 1 + t/2%2; want = i ? -10-t : 10+t;
      bank[i].data.lane[j] = want;
      #1 clk=1; #1 clk=0; older=prev; prev=want;
    end
    if (hits!=6) $fatal(1,"attempts");
    $display("ok");
  end
endmodule""", None
    # The predicate reads Preponed values. The disable condition and
    # the action see the updates made in NBA (16.12, 16.14, 16.15).
    yield "member_regions", """
module top;
  typedef struct { bit stop; logic ready; bit [1:0] pos; } state_t;
  state_t state;
  bit clk, data[1:0];
  int hits;
  always @(posedge clk) begin state.ready <= 1; state.pos <= 3; end
  property check_ready(v);
    @(posedge clk) disable iff (state.stop) v && $rose(state.ready) && data[state.pos];
  endproperty
  assert property (check_ready(state.ready)) begin
    if (state.pos!=3) $fatal(1,"action");
    hits++;
  end else $fatal(1,"predicate");
  initial begin
    state.ready=0;
    #1 clk=1; state.stop<=1;
    #1 clk=0; state.stop=0; state.pos=1; data[1]=1;
    #1 clk=1;
    #1 if (hits!=1) $fatal(1,"attempts");
    $display("ok");
  end
endmodule""", None
    yield "member_invalid_index", """
module top;
  typedef struct { bit present; logic [7:0] mask; } row_t;
  row_t rows[1:0];
  logic [1:0] i;
  bit clk;
  int hits;
  assert property (@(posedge clk) rows[i].present === 0 && rows[i].mask === 'x)
    hits++; else $fatal(1,"index");
  initial begin
    rows='{'{1,'1},'{1,'1}};
    i=3; #1 clk=1; #1 clk=0;
    i='x; #1 clk=1; #1 clk=0;
    i='z; #1 clk=1; #1;
    if (hits!=3) $fatal(1,"attempts");
    $display("ok");
  end
endmodule""", None
    for name, dims, expr, reason in (
            ("dynamic", "[]", "r[0].flag", "a sampled container of this type"),
            ("whole", "", "r === s", "nonintegral sampled operand"),
            ("string", "", "r.tag == \"a\"", "nonintegral sampled operand")):
        yield f"member_refuse_{name}", f"""
module top;
  typedef struct {{ bit flag; string tag; }} rec_t;
  rec_t r{dims}, s;
  bit clk;
  assert property (@(posedge clk) {expr});
endmodule""", reason


def cases():
    yield from sampled_member_cases()
    yield from sampled_index_cases()
    yield from sampled_function_cases()
    yield from gated_cases()
    yield from sampled_unary_cases()
    for width in [4, 65, 129]:
        for kind in ["logic", "bit"]:
            yield f"defaults_{kind}_{width}", f"""
module top;
  {kind} [{width-1}:0] d='h9;
  wire [{width-1}:0] net_value=d;
  initial begin
    d='1;
    if ($sampled(d)!==9 || $sampled(net_value)!=='x) $fatal(1,"time zero");
    #1; d='0; #0;
    if ($sampled(d)!=='1 || $sampled(net_value)!=='1 ||
        $sampled(d[{width-1} -: 2] + 1)!==4) $fatal(1,"delta");
    d<=3; @(d);
    if ($sampled(d)!=='1) $fatal(1,"NBA snapshot");
    #1; if ($sampled(d)!==3) $fatal(1,"next snapshot");
    $display("ok");
  end
endmodule""", None
    for edge, idle, active in [("posedge", 0, 1), ("negedge", 1, 0)]:
        yield f"history_{edge}", f"""
module top;
  bit clk={idle}, observe;
  logic [128:0] data=129'h1;
  int calls;
  always @({edge} clk) if (observe) begin
    calls++;
    if (!$stable(data) || $changed(data)) $fatal(1,"history despite skipped calls");
  end
  initial begin
    #1; observe=1; clk={active};
    #1; clk={idle}; data[128]=1'bx; observe=0;
    #1; clk={active};
    #1; clk={idle}; observe=1;
    #1; clk={active};
    #1; clk={idle}; data[128]=1'bz; observe=0;
    #1; clk={active};
    #0; clk={idle}; #0; clk={active}; #0;
    if (!$changed(data,@({edge} clk)) || $stable(data,@({edge} clk)))
      $fatal(1,"strictly prior tick and X/Z");
    #1;
    if (!$stable(data,@({edge} clk)) || calls!=2) $fatal(1,"between edges");
    $display("ok");
  end
endmodule""", None
    # $past(e, n) counts qualifying edges as the history above does; before n
    # edges it gives the declared value (16.9.3).
    yield "past_depth", """
module top;
  bit clk;
  int x = 7, seen[$], want[$] = '{7, 7, 7, 1, 2, 3};
  always @(posedge clk) seen.push_back($past(x, 3));
  initial begin
    for (int i = 1; i <= 5; i++) begin x = i; #1 clk = 1; #1 clk = 0; end
    x = 9; #1 x = 8; #1 clk = 1; #1;
    if (seen != want) $fatal(1, "depth");
    // Away from an edge: counted from the latest strictly earlier edge.
    if ($past(x, 3, , @(posedge clk)) !== 4 || $past(x, 1, , @(negedge clk)) !== 5)
      $fatal(1, "given clock");
    $display("ok");
  end
endmodule""", None
    # 16.9.3. A false gate leaves both histories at their defaults.
    yield "history_gate", """
module top;
  int d=6;
  bit clk, gate;
  initial begin
    d=9; #1 clk=1; #1 clk=0;
    if ($past(d, 1, gate, @(posedge clk)) != 6 ||
        $stable(d,@(posedge clk iff gate))) $fatal(1, "closed");
    gate=1; #1 clk=1; #1 clk=0;
    if ($past(d, 1, gate, @(posedge clk)) != 9 ||
        !$stable(d,@(posedge clk iff gate))) $fatal(1, "open");
    $display("ok");
  end
endmodule""", None
    yield "two_clocks", """
module top;
  bit a,b;
  int d=6;
  initial begin
    #1; a=1; b=1;
    #1; a=0; b=0; d=7;
    #1; a=1;
    #1; if (!$stable(d,@(posedge a)) || !$changed(d,@(posedge b))) $fatal;
    $display("ok");
  end
endmodule""", None
    yield "clock_bit_select_and_resolved_net", """
module top;
  bit [1:0] drivers;
  wire [1:0] clocks = drivers;
  logic [7:0] payload = 'h1;
  initial begin
    #1; drivers[0] <= 1; @(posedge clocks[0]);
    #1; drivers = 0; payload = 'h3;
    #1; drivers[1] <= 1; @(posedge clocks[1]);
    #1; if (!$changed(payload & 3, @(posedge clocks[0])) ||
            !$stable(payload & 3, @(posedge clocks[1]))) $fatal(1, "distinct clock bits");
    $display("ok");
  end
endmodule""", None
    yield "procedural_containers", """
package p; int a=23; function automatic int read_sample(); return $sampled(a); endfunction endpackage
interface iface; int d=11; task automatic check_old(); if ($sampled(d)!=11) $fatal; endtask endinterface
module top; iface link(); initial begin #1; p::a=32; link.d=13; fork link.check_old(); join
  if (p::read_sample()!=23) $fatal; $display("ok"); end endmodule""", None
    for body, reason in [
        ("static string a=\"x\"; $display($sampled(a == \"x\"));", "nonintegral sampled operand"),
        ("static string s[$]; $display($sampled(s.size()));", "a sampled container of this type"),
        ("$display($sampled(d++));", "effectful sampled operand"),
        ("$display($past(d, 1025, , @(posedge clk)));", "$past of this number of clock ticks"),
    ]:
        yield "unsupported", ("module top; int d,idx; bit clk,gate; initial begin "
                              + body + " end endmodule"), reason
    # 16.9.3: $rose and $fell ask for the least significant bit, which a real
    # does not have (6.12).
    for name, kind in itertools.product(("$rose", "$fell"), ("real", "realtime", "shortreal")):
        yield "edge_of_a_real", (f"module top; bit clk; {kind} r;\n"
                                 f"assert property (@(posedge clk) {name}(r)); endmodule"
                                 ), f"error: {name} does not take a real operand"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kirimasim", required=True)
    ap.add_argument("--roundtrip", required=True)
    args = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        for i, (name, source, reason) in enumerate(cases()):
            path = Path(tmp) / f"{name}_{i}.sv"
            path.write_text(source, encoding="utf-8")
            result = bounded_run.run([args.kirimasim, str(path)], timeout=15)
            if reason:
                stop = reason if reason.startswith("error: ") else "error: unsupported:"
                ok = (result.returncode == 2 and stop in result.stderr
                      and reason in result.stderr and not result.stdout)
            else:
                ok = result.returncode == 0 and result.stdout == "ok\n"
                if ok:
                    result = bounded_run.run([args.roundtrip, str(path)], timeout=15)
                    ok = result.returncode == 0
            if not ok:
                sys.exit(f"{path.name}: {result.returncode}\n{source}\n{result.stdout}{result.stderr}")


if __name__ == "__main__":
    main()
