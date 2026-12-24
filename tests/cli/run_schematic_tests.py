#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""P14 M1, CLI 2.9 and INTROSPECTION_SPEC 5. The expected graphs are written by hand."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile

EXE = Path(sys.argv[1]).resolve()


def run(source, *options, code=0):
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "t.sv").write_text(source, encoding="utf-8")
        result = subprocess.run([EXE, "inspect", *options, "t.sv"], cwd=tmp, capture_output=True,
                                text=True, timeout=60)
    assert result.returncode == code, (options, result.returncode, result.stderr)
    if code:
        assert not result.stdout and result.stderr
    return result


def inspect(source, *options):
    """The document, after the checks that every graph has to pass."""
    doc = json.loads(run(source, "--schematic", "--format=json", *(options or ["--depth=all"])).stdout)
    used = [row["graph"] for row in doc["instances"]]
    assert list(dict.fromkeys(used)) == list(range(len(doc["graphs"])))
    lines = source.encode().split(b"\n")
    for graph in doc["graphs"]:
        for node in graph["nodes"]:
            place = node["location"]
            text = lines[place["line"] - 1][place["column"] - 1:].decode()
            if node["kind"] in ("port", "interface", "instance", "signal", "net") and "`" not in text:
                last = node["name"].replace("::", ".").split(".")[-1].split("[")[0]
                assert text.startswith(last), (node, text)
        for edge in graph["edges"]:
            assert max(edge["from"], edge["to"]) < len(graph["nodes"]) and edge["signal"]
    return doc


def picture(doc, path):
    """The nodes and edges of an instance as short texts."""
    graph = doc["graphs"][next(r["graph"] for r in doc["instances"] if r["path"] == path)]
    nodes, edges = [], []
    for n in graph["nodes"]:
        extra = [n[k] for k in ("direction", "definition", "value") if k in n]
        nodes.append(" ".join([n["kind"], n["name"], *extra, *["incomplete"] * n.get("incomplete", False)]))

    def end(edge, side):
        # An output port often has the name of the node that drives it.
        node, pin = graph["nodes"][edge[side]], edge.get(side + "Pin")
        mark = ":" if side == "to" and node["kind"] == "port" else ""
        return mark + node["name"] + ("/" + pin if pin else "")

    for e in graph["edges"]:
        width = f" {e['width']}" if "width" in e else ""
        edges.append(f"{end(e, 'from')} > {end(e, 'to')}: {e['signal']}{e.get('select', '')}{width}")
    assert len({json.dumps(e) for e in graph["edges"]}) == len(edges)
    return nodes, set(edges), graph["omitted"]


def expect(doc, path, nodes, edges, omitted=None):
    lines = lambda text: [line.strip() for line in text.strip().splitlines()]
    got = picture(doc, path)
    assert got[0] == lines(nodes), (path, got[0])
    want = set(lines(edges)) if edges.strip() else set()
    assert got[1] == want, (path, "missing", want - got[1], "extra", got[1] - want)
    assert got[2] == (omitted or {}), (path, got[2])


def processes():
    # 9.2.2 and 10.3. One node per place that a process writes.
    doc = inspect("""
module top(input logic clk, en, input logic [3:0] a, b, output logic [3:0] q, r, s, u, output logic v);
  logic [3:0] n;
  assign n = a ^ b;
  always_ff @(posedge clk) if (en) q <= n;
  always_comb begin r = a; if (en) r = q; end
  always_latch if (en) s = a;
  always @* if (en) u = b;
  assign v = 1'b1;
  logic [3:0] old, kept, both, two;
  always @(a or b or en) old = en ? a : b;
  always @(a or en) if (en) kept = a;
  always @(posedge clk or negedge en) if (!en) both <= 0; else both <= both + a;
  always @(posedge clk) begin two <= a; @(posedge clk); two <= b; end
  always @(posedge clk) if (en) $display("%0d", q);
  initial n[0] = 1'b0;
  final $display("%0d", q);
endmodule
""".replace("  initial n[0] = 1'b0;\n", "  int k = 3;\n  initial k = 4;\n"))
    expect(doc, "top", """
        port clk input
        port en input
        port a input
        port b input
        port q output
        port r output
        port s output
        port u output
        port v output
        assign n
        register q
        comb r
        latch s
        latch u
        assign v 1'h1
        comb old
        latch kept
        register both
        process two
    """, """
        a > n: a 4
        b > n: b 4
        n > q: n 4
        en > q: en 1
        clk > q/event: clk 1
        a > r: a 4
        q > r: q 4
        en > r: en 1
        a > s: a 4
        en > s: en 1
        b > u: b 4
        en > u: en 1
        q > :q: q 4
        r > :r: r 4
        s > :s: s 4
        u > :u: u 4
        v > :v: v 1
        a > old: a 4
        b > old: b 4
        en > old: en 1
        a > kept: a 4
        en > kept: en 1
        a > both: a 4
        en > both: en 1
        both > both: both 4
        clk > both/event: clk 1
        en > both/event: en 1
        a > two: a 4
        b > two: b 4
        clk > two: clk 1
    """, {"declaration": 1, "initial": 1, "final": 1, "no_output": 1})


def not_followed():
    # A loop, a wait or a task that writes: each place has all that is read.
    doc = inspect("""
module top(input logic clk, input logic [3:0] a, b, output logic [3:0] x, y, z, w);
  always_comb begin x = 0; y = b; for (int i = 0; i < 4; ++i) if (a[i]) x = x + 1; end
  always begin @(posedge clk); z = a; #1; z = b; end
  task give(output logic [3:0] o); o = a; endtask
  always_comb give(w);
  logic [3:0] deep, twice;
  function void put(input logic [3:0] i); deep = i; endfunction
  task outer; put(b); twice[1:0] = a[1:0]; endtask
  always_ff @(posedge clk) begin outer; twice[3:2] <= a[3:2]; end
endmodule
""")
    nodes, edges, _ = picture(doc, "top")
    assert [n for n in nodes if not n.startswith("port")][:2] == ["comb x", "comb y"]
    assert {"process z", "comb w", "register deep", "register twice[1:0]", "register twice[3:2]"} <= {*nodes}
    for edge in ("a > x: a 4", "b > x: b 4", "a > y: a 4", "b > y: b 4", "a > z: a 4", "b > z: b 4",
                 "clk > z: clk 1", "a > w: a 4"):
        assert any(e.startswith(edge.rsplit(":", 1)[0]) for e in edges), (edge, edges)


def selections():
    # 7.4, 11.5. Numbers follow the declaration, also for ascending ranges.
    doc = inspect("""
module top(input logic clk, input logic [15:8] d, input logic [0:7] up, input logic [1:0] i,
           output logic [15:8] q, output logic [7:0] m, output logic one);
  logic [7:0] mem [4:1][0:1];
  typedef struct packed { logic [2:0] tag; logic ok; } item_t;
  item_t item;
  assign q[15:12] = d[11:8];
  assign q[11:8] = up[0:3];
  assign one = up[7];
  assign item.tag = up[1:3];
  always_ff @(posedge clk) begin mem[3][1] <= {d[15:12], item}; mem[i][0] <= q; end
  assign m = mem[4][0];
endmodule
""")
    _, edges, _ = picture(doc, "top")
    assert edges == {
        "d > q[15:12]: d[11:8] 4", "up > q[11:8]: up[0:3] 4", "up > one: up[7] 1",
        "up > item[3:1]: up[1:3] 3", "d > mem: d[15:12] 4", "item[3:1] > mem: item[3:1] 3",
        "q[15:12] > mem: q[15:12] 4", "q[11:8] > mem: q[11:8] 4", "i > mem: i 2",
        "clk > mem/event: clk 1", "mem > m: mem[4][0] 8", "q[15:12] > :q: q[15:12] 4",
        "q[11:8] > :q: q[11:8] 4", "m > :m: m 8", "one > :one: one 1"}, edges


def ports_and_nets():
    # 23.2.2.1, 23.3.3, 25.5 and 6.5–6.6. Connections are lines, not nodes.
    doc = inspect("""
interface chan(input logic clk);
  logic [3:0] data;
  logic ready;
  modport src(output data, input ready);
  modport dst(input data, clk, output ready);
endinterface
module split(.view(bus[3:2]), , .out(q));
  input [3:0] bus;
  output q;
  assign q = ^bus[3:2];
endmodule
module producer(chan.src c, input logic [3:0] v);
  assign c.data = v & {4{c.ready}};
endmodule
module consumer(chan.dst c, output logic [3:0] w);
  always_ff @(posedge c.clk) w <= c.data;
  assign c.ready = w[0];
endmodule
module drive(input logic a, output wire o);
  assign o = a;
endmodule
package pk; int shared = 3; endpackage
module top(input logic clk, input logic [3:0] v, output logic [3:0] w, output logic q, output wire m);
  chan ch(.clk(clk));
  producer p(.c(ch), .v(v));
  consumer k(.c(ch), .w(w));
  split s(v[3:2], , q);
  drive d0(v[0] & v[1], m);
  drive d1(1'b1, m);
  assign m = pk::shared[0];
endmodule
""")
    expect(doc, "top", """
        port clk input
        port v input
        port w output
        port q output
        port m output
        instance ch chan
        instance p producer
        instance k consumer
        instance s split
        instance d0 drive
        instance d1 drive
        assign d0.a
        assign d1.a 1'h1
        assign m
        net m
        signal pk::shared
    """, """
        ch > p/c: ch
        ch > k/c: ch
        clk > ch/clk: clk 1
        v > p/v: v 4
        k/w > :w: w 4
        v > s/view: v[3:2] 2
        s/out > :q: q 1
        v > d0.a: v[0] 1
        v > d0.a: v[1] 1
        d0.a > d0/a: d0.a 1
        d1.a > d1/a: d1.a 1
        pk::shared > m: pk::shared[0] 1
        d0/o > m: m 1
        d1/o > m: m 1
        m > m: m 1
        m > :m: m 1
    """)
    expect(doc, "top.p", """
        interface c
        port v input
        assign c.data
    """, """
        v > c.data: v 4
        c/ready > c.data: c.ready 1
        c.data > c/data: c.data 4
    """)
    expect(doc, "top.k", """
        interface c
        port w output
        register w
        assign c.ready
    """, """
        c/data > w: c.data 4
        c/clk > w/event: c.clk 1
        w > :w: w 4
        w > c.ready: w[0] 1
        c.ready > c/ready: c.ready 1
    """)
    expect(doc, "top.s", """
        port view input
        port out output
        assign q
    """, """
        view > q: bus[3:2] 2
        q > :out: q 1
    """)
    # Both drivers of m end at the port of their own module.
    expect(doc, "top.d0", "port a input\nport o output\nassign o", "a > o: a 1\no > :o: o 1")
    rows = {row["path"]: row["graph"] for row in doc["instances"]}
    assert rows["top.d0"] == rows["top.d1"]


BODY = {
    "module": "always_ff @(posedge clk) y <= a + b;",
    "generate": "if (1) begin : g always_ff @(posedge clk) y <= a + b; end",
    "function": "always_ff @(posedge clk) y <= calc::add(a, b);",
    "task": "task work; y <= a + b; endtask always_ff @(posedge clk) work;",
    "class": "class adder; function logic [3:0] sum(input logic [3:0] p); return p + b; "
             "endfunction endclass adder x = new; always_ff @(posedge clk) y <= x.sum(a);",
    "interface": "always_ff @(posedge u.clk) u.y <= u.a + u.b;",
}
CONNECT = {"name": ".clk(clk), .a(a), .b(b), .y(y)", "order": "clk, a, b, y", "wildcard": ".*"}


def containers():
    # The same register behind every kind of container and connection.
    for body, text in BODY.items():
        for way, ports in CONNECT.items():
            if body == "interface":
                bind = {"name": ".u(u)", "order": "u", "wildcard": ".*"}[way]
                source = f"""
interface bus(input logic clk);
  logic [3:0] a, b, y;
  modport unit(input a, b, clk, output y);
endinterface
module leaf(bus.unit u);
  {text}
endmodule
module top(input logic clk, input logic [3:0] a, b, output logic [3:0] y);
  bus u(clk);
  assign u.a = a, u.b = b, y = u.y;
  leaf l({bind});
endmodule
"""
                doc = inspect(source)
                expect(doc, "top.l", "interface u\nregister u.y", """
                    u/a > u.y: u.a 4
                    u/b > u.y: u.b 4
                    u/clk > u.y/event: u.clk 1
                    u.y > u/y: u.y 4
                """)
                edges = picture(doc, "top")[1]
                assert {"u > l/u: u", "u/y > y: u.y 4", "u.a > u/a: u.a 4"} <= edges, edges
                continue
            source = f"""
package calc;
  function automatic logic [3:0] add(input logic [3:0] a, b); return a + b; endfunction
endpackage
module leaf(input logic clk, input logic [3:0] a, b, output logic [3:0] y);
  {text}
endmodule
module top(input logic clk, input logic [3:0] a, b, output logic [3:0] y);
  leaf l({ports});
endmodule
"""
            doc = inspect(source)
            expect(doc, "top", """
                port clk input
                port a input
                port b input
                port y output
                instance l leaf
            """, """
                clk > l/clk: clk 1
                a > l/a: a 4
                b > l/b: b 4
                l/y > :y: y 4
            """)
            nodes, edges, _ = picture(doc, "top.l")
            assert {"a > y: a 4", "b > y: b 4", "clk > y/event: clk 1", "y > :y: y 4"} <= edges, (body, way, nodes, edges)
            mark = " incomplete" if body == "class" else ""
            assert "register y" + mark in nodes, (body, nodes)


def made_by_lowering():
    # A primitive with a state, a gate with strengths and a clocking block use
    # slots of their own. None of them is shown.
    doc = inspect("""
primitive flop(q, clk, d);
  output q; reg q; input clk, d;
  table (01) 0 : ? : 0; (01) 1 : ? : 1; (0x) ? : ? : -; (?0) ? : ? : -; ? (??) : ? : -; endtable
endprimitive
module top(input wire clk, d, en, output wire q, output wire t, output logic s);
  flop f(q, clk, d);
  bufif1 (strong1, weak0) g(t, d, en);
  pullup p(t);
  struct packed { logic a; logic b; } pair;
  assign pair = {d, en};
  assign s = pair.b;
endmodule
""")
    nodes, edges, _ = picture(doc, "top")
    assert not any("$" in text for text in [*nodes, *edges]), (nodes, edges)
    assert "clk > q: clk 1" in edges and "d > q: d 1" in edges
    assert "pair > s: pair[0] 1" in edges


def choices():
    # 12.4, 12.5: a variable holds its value when some known value of the
    # conditions reaches no write. Each pair is a complete and an incomplete one.
    pairs = {
        "if": ("if (s[0]) y = a; else y = b;", "if (s[0]) y = a;"),
        "chain": ("if (s == 0) y = a; else if (s == 1) y = b; else if (s == 2) y = 0; else if (s == 3) y = 1;",
                  "if (s == 0) y = a; else if (s == 1) y = b; else if (s == 2) y = 0;"),
        "case": ("case (s) 0: y = a; 1: y = b; 2, 3: y = 0; endcase", "case (s) 0: y = a; 1: y = b; 2: y = 0; endcase"),
        "unique": ("unique case (s) 0: y = a; 1: y = b; 2: y = 0; 3: y = 1; endcase",
                   "unique case (s) 0: y = a; 1: y = b; 3: y = 1; endcase"),
        "casez": ("casez (s) 2'b1?: y = a; 2'b?1: y = b; 2'b00: y = 0; endcase",
                  "casez (s) 2'b1?: y = a; 2'b?1: y = b; endcase"),
        "casex": ("casex (s) 2'b0x: y = a; 2'b1x: y = b; endcase", "casex (s) 2'b0x: y = a; 2'b11: y = b; endcase"),
        "nested": ("case (s[1]) 0: if (s[0]) y = a; else y = b; 1: y = 0; endcase",
                   "case (s[1]) 0: if (s[0]) y = a; 1: y = 0; endcase"),
        "parts": ("y[3:1] = a[3:1]; if (s[0]) y[0] = 0; else y[0] = b[0]; y[2] = b[2];",
                  "y[3:1] = a[3:1]; if (s[0]) y[1:0] = 0;"),
        "loop": ("for (int i = 0; i < 4; ++i) y[i] = a[3 - i] & b[i];",
                 "for (int i = 0; i < 4; ++i) if (a[i]) y[i] = b[i];"),
        "call": ("y = a; if (s[0]) y = pick(b);", "if (s[0]) y = pick(b); else if (s[1]) y = a;"),
    }
    for name, texts in pairs.items():
        for kind, text in zip(("comb", "latch"), texts):
            doc = inspect(f"""
module top(input logic [1:0] s, input logic [3:0] a, b, output logic [3:0] y);
  function automatic logic [3:0] pick(input logic [3:0] x); return x[3] ? x : 1; endfunction
  always @* begin {text} end
endmodule
""")
            kinds = {n.split()[0] for n in picture(doc, "top")[0] if not n.startswith("port")}
            assert kinds == {kind}, (name, kind, picture(doc, "top"))


def kept_variables():
    # 6.21, 13.4.2: a variable of a block or of a static subroutine is a node
    # only when something can read what an earlier run left in it.
    places = {
        "block": "always @(posedge clk) begin : p logic [3:0] t; {} y <= t; end",
        "function": "function static logic [3:0] f(input logic [3:0] i); logic [3:0] t; {} return t; endfunction "
                    "always @(posedge clk) y <= f(a);",
        "task": "task static w(input logic [3:0] i, output logic [3:0] o); logic [3:0] t; {} o = t; endtask "
                "logic [3:0] r; always @(posedge clk) begin w(a, r); y <= r; end",
        "loop": "always @(posedge clk) begin : p integer k; logic [3:0] t; "
                "for (k = 0; k < 4; k = k + 1) t[k] = a[3 - k]; {} y <= t; end",
    }
    bodies = {"t = a ^ 4'h5;": False, "t = t + a;": True, "if (a[0]) t = a;": True,
              "if (a[0]) t = a; else t = 0;": False, "t[1:0] = a[1:0]; t[3:2] = 0;": False,
              "t[1:0] = a[1:0];": True}
    for place, text in places.items():
        for body, keeps in bodies.items():
            doc = inspect(f"module top(input logic clk, input logic [3:0] a, output logic [3:0] y); {text.format(body)} endmodule")
            nodes, edges, _ = picture(doc, "top")
            shown = [n for n in nodes if n.split()[1].split("[")[0].endswith(".t")]
            assert bool(shown) == (keeps and place != "loop"), (place, body, nodes)
            assert not any(".k" in n or ".i" in n or ".o" in n for n in nodes), (place, body, nodes)
            assert any(e.startswith("a > y: a") for e in edges), (place, body, edges)


def constant_conditions():
    # 6.20, 11.4.11: code that a constant switches off gives no node and no line.
    for on, text in ((1, "if (ON) {} else begin {} end"), (0, "if (!ON) {} else begin {} end"),
                     (1, "case (ON) 1: {} default: begin {} end endcase"),
                     (2, "if (ON == 2 && !OFF) {} else begin {} end")):
        for writes in ("x = a;", "begin : l for (int i = 0; i < 4; ++i) x[i] = a[i]; end"):
            doc = inspect(f"""
module top(input logic [3:0] a, b, output logic [3:0] x, y);
  localparam ON = {on}, OFF = 0;
  always_comb begin {text.format(writes, "x = b; y = b;")} end
endmodule
""")
            nodes, edges, _ = picture(doc, "top")
            # Nothing drives y, and its port shows that.
            assert [n for n in nodes if not n.startswith("port")] == ["comb x", "signal y"], (text, writes, nodes)
            assert not any(e.startswith("b ") for e in edges) and any(e.startswith("a > x") for e in edges)
    doc = inspect("""
module top(output logic [3:0] y, output logic z);
  localparam struct packed { logic v; logic [3:0] f; logic [2:0] g; } C = '{1, 4'h9, 3'h2};
  assign y = C.f;
  assign z = C[0];
endmodule
""")
    assert picture(doc, "top")[0][2:] == ["assign y 4'h9", "assign z 1'h0"], picture(doc, "top")


def parts():
    # Writes that meet share a node for all that lies between their ends.
    doc = inspect("""
module top(input logic clk, s, input logic [7:0] a, b, output logic [2:0][7:0] y, output logic [15:0] z);
  assign y[0] = a;
  always_comb begin y[2] = b; y[2][3] &= s; if (s) y[2][5:4] = a[1:0]; end
  assign y[1] = y[2];
  always_ff @(posedge clk) begin z[7:0] <= a; z[11:4] <= b; z[15] <= s; end
endmodule
""")
    nodes, edges, _ = picture(doc, "top")
    assert nodes[6:] == ["assign y[7:0]", "comb y[23:16]", "assign y[15:8]", "register z[11:0]", "register z[15]"], nodes
    assert "y[23:16] > y[15:8]: y[23:16] 8" in edges and "s > z[15]: s 1" in edges
    assert not any(e.startswith(("y[7:0] > y[15:8]", "b > z[15]:", "y[23:16] > y[23:16]")) for e in edges), edges


def events():
    # 9.4.2: what an event list waits for, with its `iff` and its expressions.
    for clocking, pins in {
            "posedge clk": {"clk"}, "posedge clk iff en": {"clk", "en"}, "posedge (clk & en)": set(),
            "posedge clk or negedge rst": {"clk", "rst"}, "a or b": {"b"}, "clk or a iff en": {"clk", "en"}}.items():
        doc = inspect(f"""
module top(input logic clk, rst, en, input logic [3:0] a, b, output logic [3:0] y);
  always @({clocking}) y <= a;
endmodule
""")
        nodes, edges, _ = picture(doc, "top")
        assert {e.split(" > ")[0] for e in edges if "> y/event" in e} == pins, (clocking, edges)
        # SIR gives an event of an expression a wait.
        kind = "comb" if "edge" not in clocking else "process" if "&" in clocking else "register"
        assert f"{kind} y" in nodes, (clocking, nodes)
    doc = inspect("""
module top(input logic clk, rst, input logic [3:0] a, output logic [3:0] y);
  always @(posedge clk) y <= @(posedge rst) a;
endmodule
""")
    assert any(e.startswith("rst > y") for e in picture(doc, "top")[1]), picture(doc, "top")


def one_net():
    # 23.3.3, 28.16, 30.4, 32: strengths, delays and annotation split a net into
    # several slots. The lines are the same as without them.
    ways = {
        "plain": ("", "", ""), "path": ("specify (p, q *> r) = 2; endspecify", "", ""),
        "strength": ("", "", "pullup u0(n[3]);"), "delay": ("", "#2", ""),
        "annotated": ("", "", 'initial $sdf_annotate("none.sdf");'),
        "all": ("specify (p, q *> r) = 2; endspecify", "#2", 'pullup u0(n[3]); initial $sdf_annotate("none.sdf");')}
    for kind in ("wire", "logic"):
        for name, (cell, delay, more) in ways.items():
            for port in ("wire", "logic"):
                doc = inspect(f"""
`timescale 1ns/1ns
module cell_(input wire p, q, output {port} r); assign r = p & q; {cell} endmodule
module top(input wire [3:0] a, output wire [1:0] y, output wire z);
  {"wire" if "u0" in more else kind} [3:0] n;
  {more}
  cell_ c0(a[0], a[1], n[0]);
  cell_ c1(n[0], a[2], n[1]);
  cell_ c2(n[1] ^ a[3], n[0], y[1]);
  wire {delay} d;
  assign d = n[1], z = d, y[0] = n[0];
endmodule
""")
                nodes, edges, omitted = picture(doc, "top")
                pulled = ["assign n[3] 1'h1"] * ("u0" in more)
                assert sorted(nodes[3:]) == sorted(["instance c0 cell_", "instance c1 cell_", "instance c2 cell_",
                                                    "assign c2.p", "assign d", "assign z", "assign y[0]", *pulled]), (name, nodes)
                assert {e.rsplit(" ", 1)[0] for e in edges} == {
                    "a > c0/p: a[0]", "a > c0/q: a[1]", "c0/r > c1/p: n[0]", "a > c1/q: a[2]", "c1/r > c2.p: n[1]",
                    "a > c2.p: a[3]", "c2.p > c2/p: c2.p", "c0/r > c2/q: n[0]", "c1/r > d: n[1]", "d > z: d",
                    "c0/r > y[0]: n[0]", "z > :z: z", "y[0] > :y: y[0]", "c2/r > :y: y[1]"}, (kind, name, port, edges)
                assert set(omitted) == {"initial"} & {*(["initial"] if "$sdf" in more else [])}, (name, omitted)
                expect(doc, "top.c0", "port p input\nport q input\nport r output\nassign r",
                       "p > r: p 1\nq > r: q 1\nr > :r: r 1")


def nets_through_levels():
    # The same through a level of hierarchy, where a net reaches the ports in
    # parts, in concatenations and both ways.
    ways = {
        "plain": ("", "", ""), "path": ("specify (i, en *> y) = 1; endspecify", "", ""),
        "strength": ("", "(pull0, pull1)", ""), "annotated": ("", "", 'initial $sdf_annotate("none.sdf");'),
        "both": ("specify (i, en *> y) = 1; endspecify", "(pull0, pull1)", 'initial $sdf_annotate("none.sdf");')}
    seen = {}
    for name, (cell, strength, more) in ways.items():
        doc = inspect(f"""
`timescale 1ns/1ns
module buf_(input wire i, en, output wire y); assign {strength} y = en ? i : 1'bz; {cell} endmodule
module io(inout wire p, input wire i, en, output wire q); buf_ b(i, en, p); assign q = p; endmodule
module two(input wire [1:0] a, b, output wire [1:0] y); buf_ l(a[0], b[1], y[0]), h(a[1], b[0], y[1]); endmodule
module mid(input wire [3:0] a, input wire en, inout wire [1:0] bus, output wire [2:0] y);
  wire [3:0] n;
  io u0(bus[0], a[0], en, n[0]);
  io u1(bus[0], a[1], en, n[1]);
  io u2(bus[1], a[2], en, );
  two t0({{n[0], a[3]}}, n[1:0], n[3:2]);
  two t1({{n[2], 1'b1}}, {{n[2], n[3]}}, y[1:0]);
  buf_ w0(n[0], en, y[2]), w1(n[1], a[0], y[2]);
endmodule
module top(input wire [7:0] a, inout wire [3:0] bus, output wire [5:0] y);
  mid m0(a[3:0], a[4], bus[2:1], y[2:0]);
  mid m1({{a[7:5], a[0]}}, a[1], {{bus[3], bus[0]}}, y[5:3]);
  {more}
endmodule
""")
        for graph in doc["graphs"]:
            for node in graph["nodes"]:
                node["location"].pop("column")
            graph["omitted"].pop("initial", None)
        seen[name] = {row["path"]: doc["graphs"][row["graph"]] for row in doc["instances"]}
        assert seen[name] == seen["plain"], (name, [p for p in seen[name] if seen[name][p] != seen["plain"][p]])
        assert seen[name]["top.m0"] == seen[name]["top.m1"]
    nodes, edges, _ = picture(doc, "top.m0")
    assert nodes[4:] == ["instance u0 io", "instance u1 io", "instance u2 io", "instance t0 two", "instance t1 two",
                         "instance w0 buf_", "instance w1 buf_", "assign t1.a[0] 1'h1", "net bus[0]", "net y[2]"], nodes
    assert edges == {
        "a > u0/i: a[0] 1", "a > u1/i: a[1] 1", "a > u2/i: a[2] 1", "a > t0/a: a[3] 1", "a > w1/en: a[0] 1",
        "en > u0/en: en 1", "en > u1/en: en 1", "en > u2/en: en 1", "en > w0/en: en 1",
        "u0/p > bus[0]: bus[0] 1", "u1/p > bus[0]: bus[0] 1", "bus[0] > u0/p: bus[0] 1", "bus[0] > u1/p: bus[0] 1",
        "bus[0] > :bus: bus[0] 1", "bus > bus[0]: bus[0] 1", "bus > u2/p: bus[1] 1",
        "u2/p > :bus: bus[1] 1", "u0/q > t0/a: n[0] 1", "u0/q > t0/b: n[0] 1", "u1/q > t0/b: n[1] 1",
        "t0/y > t1/a: n[2] 1", "t0/y > t1/b: n[2] 1", "t0/y > t1/b: n[3] 1", "t1.a[0] > t1/a: t1.a[0] 1",
        "u0/q > w0/i: n[0] 1", "u1/q > w1/i: n[1] 1", "w0/y > y[2]: y[2] 1", "w1/y > y[2]: y[2] 1",
        "y[2] > :y: y[2] 1", "t1/y > :y: y[1:0] 2"}, sorted(edges)


def meeting_drivers():
    # 6.5, 6.6.1, 28.7: drivers that share a bit meet in one node, whatever drives.
    drivers = {"assign": "assign n = a[{0}];", "bufif1": "bufif1 (n, a[{0}], g);", "nmos": "nmos (n, a[{0}], g);",
               "cell": "cell_ c{0}(a[{0}], n);", "inout": "io c{0}(n, a[{0}]);", "pullup": "pullup (n);"}
    for one, first in drivers.items():
        for other, second in drivers.items():
            doc = inspect(f"""
module cell_(input wire a, output wire y); assign y = a; endmodule
module io(inout wire y, input wire a); assign y = a; endmodule
module top(input wire [1:0] a, input wire g, output wire y, output wire [3:0] z);
  wire n;
  {first.format(0)}
  {second.format(1)}
  assign y = n;
  assign z[1:0] = a, z[3:2] = {{2{{g}}}};
endmodule
""")
            nodes, edges, _ = picture(doc, "top")
            assert nodes[-1] == "net n" and sum(node.startswith("net") for node in nodes) == 1, (one, other, nodes)
            into = {e for e in edges if " > n: n 1" in e}
            pins = [f"c{i}/y > n: n 1" if kind in ("cell", "inout") else "n > n: n 1"
                    for i, kind in enumerate((one, other))]
            assert into == set(pins), (one, other, edges)
            assert "n > y: n 1" in edges, (one, other, edges)
    # Bits of their own have no node, and neither has a variable of two processes.
    doc = inspect("""
module top(input logic c, input logic [3:0] a, output wire [3:0] w, output reg v);
  assign w[1:0] = a[1:0]; assign w[2] = a[2]; assign w[3] = a[3];
  always @(posedge c) v <= a[0];
  always @(negedge c) v <= a[1];
endmodule
""")
    assert not [node for node in picture(doc, "top")[0] if node.startswith("net")]


def many_cells():
    # The time grows with the design, not with its square.
    n = 3000
    cells = "".join(f"  ff f{i}(clk, n[{i}], n[{i + 1}]);\n" for i in range(n))
    doc = inspect(f"""
module ff(input clk, d, output reg q); always @(posedge clk) q <= d; endmodule
module top(input clk, d, output q);
  wire [{n}:0] n;
  assign n[0] = d, q = n[{n}];
{cells}endmodule
""")
    assert len(doc["graphs"]) == 2 and len(doc["graphs"][0]["edges"]) == 2 * n + 3


def virtual_interfaces():
    # 25.9: a write can reach every instance of the interface, but reads none of them.
    doc = inspect("""
interface bus; int v; int w; endinterface
module top(input logic c, on, input int a, output int r);
  bus b1(), b2();
  virtual bus x = b1;
  always_latch if (on) x.v = a;
  always_ff @(posedge c) r <= x.w;
  always_ff @(posedge c) x.w += a;
endmodule
""")
    edges = picture(doc, "top")[1]
    into = lambda node: {e.split(" ")[0] for e in edges if f" > {node}: " in e}
    for b in ("b1", "b2"):
        assert into(f"{b}.v") == {"on", "a", "x"}, edges
        assert into(f"{b}.w") == {"a", "x", "b1.w", "b2.w"}, edges
    assert into("r") == {"x", "b1.w", "b2.w"}, edges


def sampled_values():
    # 16.9.3: a sampled value stands for what it samples, and another clock decides when.
    doc = inspect("""
module child(input logic x, output logic y); assign y = x; endmodule
module top(input logic a, b, clk, slow, en, input logic [7:0] w,
           output logic q, r, s, t, u, v, z, output logic [3:0] x);
  always_ff @(posedge clk) q <= $past(a);
  always_ff @(posedge clk) r <= $rose(b) | $past(a, 3);
  always_ff @(posedge clk) s <= $sampled(a);
  always_ff @(posedge clk) t <= $past(a, 1, en, @(posedge slow));
  always_ff @(posedge clk) u <= $past(q, 2);
  always_ff @(posedge clk) x <= $past(w[5:2], 2);
  child c($past(a, 1, , @(posedge slow)), v);
  ap: assert property (@(posedge clk) a |=> q);
  cp: cover property (@(posedge clk) a ##1 b);
  ap2: assert property (@(posedge clk) a) else z = 1;  // Writes, so it counts as SIR has it.
endmodule
""")
    nodes, edges, omitted = picture(doc, "top")
    into = lambda node: {e.split(" ")[0] for e in edges if f" > {node}: " in e}
    assert [into(name) for name in "qrstu"] == [{"a"}, {"a", "b"}, {"a"}, {"a", "en", "slow"}, {"q"}], edges
    assert into("c.x") == {"a", "slow"} and "c.x > c/x: c.x 1" in edges, edges
    assert "w > x: w[5:2] 4" in edges, edges
    assert omitted == {"no_output": 2, "initial": 1}, omitted
    assert [n for n in nodes if n.startswith("signal")] == ["signal z"], nodes
    # 16.17: an `expect` goes on as its property decides.
    doc = inspect("""
module top(input logic a, b, clk, output logic r);
  always begin
    expect (@(posedge clk) a ##1 b) r = 1; else r = 0;
    @(negedge clk);
  end
endmodule
""")
    nodes, edges, omitted = picture(doc, "top")
    assert {e.split(" ")[0] for e in edges if " > r: " in e} == {"a", "b", "clk"}, edges


def compound_ports():
    # 23.2.2.1: a port made of several signals is one port on both sides.
    doc = inspect("""
module child(.p({a, b[5:2]}), .q({y, z}), .c(c));
  input [1:0] a; input [7:0] b; output [2:0] y; output z; input c;
  assign y = {a, c}, z = b[3];
endmodule
module top(input [5:0] v, input c, output [3:0] w);
  child u(.p(v), .q(w), .c(c));
endmodule
""")
    expect(doc, "top.u", """
        port p input
        port q output
        port c input
        assign y
        assign z
    """, """
        p > y: a 2
        c > y: c 1
        p > z: b[3] 1
        y > :q: y 3
        z > :q: z 1
    """)
    expect(doc, "top", """
        port v input
        port c input
        port w output
        instance u child
    """, """
        v > u/p: v[5:4] 2
        v > u/p: v[3:0] 4
        c > u/c: c 1
        u/q > :w: w[3:1] 3
        u/q > :w: w[0] 1
    """)


def switches():
    # 28.7, 28.8: a MOS switch drives one way, and the others have no direction.
    doc = inspect("""
module top(input wire a, b, g, n, inout wire p, q, output wire x, y, z);
  nmos (x, a, g);
  cmos (y, a, g, n);
  bufif1 (z, a, g);
  bufif0 (z, b, g);
  tran (p, q);
  tranif1 t[1:0](p, q, g);
  if (1) begin : k rtranif0 (p, q, g); end
endmodule
""")
    nodes, edges, omitted = picture(doc, "top")
    assert nodes[9:] == ["assign x", "assign y", "assign z", "assign z", "net z"], nodes
    assert {"a > x: a 1", "g > x: g 1", "a > y: a 1", "g > y: g 1", "n > y: n 1", "a > z: a 1", "b > z: b 1",
            "g > z: g 1", "x > :x: x 1", "y > :y: y 1", "z > :z: z 1"} <= edges, edges
    assert omitted == {"switch": 4}, omitted


def selection_and_sharing():
    source = """
module cell_(input logic a, output logic y); assign y = ~a; endmodule
module wide #(parameter W = 1)(input logic [W-1:0] a, output logic y); assign y = ^a; endmodule
module top(input logic a, output logic [4:0] y);
  cell_ c0(a, y[0]);
  cell_ c1(a, y[1]);
  wide #(1) w1(a, y[2]);
  wide #(2) w2({a, a}, y[3]);
  wide #(2) w3({a, ~a}, y[4]);
endmodule
"""
    doc = inspect(source)
    graphs = {row["path"]: row["graph"] for row in doc["instances"]}
    assert graphs["top.c0"] == graphs["top.c1"] and graphs["top.w2"] == graphs["top.w3"]
    assert graphs["top.w1"] != graphs["top.w2"] and len(doc["graphs"]) == 4
    # Only the graphs of the selected instances, numbered from zero.
    part = inspect(source, "--instance=top.w2", "--instance=top.c1")
    assert [row["path"] for row in part["instances"]] == ["top.c1", "top.w2"]
    assert part["graphs"] == [doc["graphs"][graphs["top.c1"]], doc["graphs"][graphs["top.w2"]]]


def commands():
    source = "module top(input logic a, output logic y);\n  assign y = a;\nendmodule\n"
    plain = json.loads(run(source, "--format=json").stdout)
    assert "graphs" not in plain and "graph" not in plain["instances"][0]
    first = run(source, "--schematic", "--format=json").stdout
    assert first == run(source, "--schematic", "--format=json").stdout
    full = json.loads(first)
    del full["graphs"], full["instances"][0]["graph"]
    assert full == plain
    run(source, "--schematic", code=2)
    run(source, "--schematic", "--format=text", code=2)
    # Inspection accepts a design that cannot be lowered (25.9), a schematic does not.
    refused = """
interface bus; logic d; endinterface
module top(output logic y);
  bus b();
  virtual bus v = b;
  always_comb y = v.d;
endmodule
"""
    run(refused, "--format=json")
    assert "virtual interface" in run(refused, "--schematic", "--format=json", code=2).stderr
    empty = inspect("package only; int x; endpackage\n")
    assert empty["instances"] == [] and empty["graphs"] == []


if __name__ == "__main__":
    for test in (processes, not_followed, choices, kept_variables, constant_conditions, parts, events,
                 selections, ports_and_nets, one_net, nets_through_levels, meeting_drivers,
                 many_cells, sampled_values, compound_ports, switches, virtual_interfaces,
                 containers, made_by_lowering, selection_and_sharing, commands):
        test()
