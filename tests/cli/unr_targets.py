# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""unr-targets against the simulator of the same build (ASSERTION_COVERAGE_SPEC, code-1 and code-2).

Each condition of a table becomes a cover property on the line of endmodule, so that no
measured position moves. In one run, the cover must succeed exactly as often as the point
that it stands for is counted. CYCLES gives the counts of one design from its stimulus."""
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

# en is 1, 1, 0, 1, 1, 0, 0, 1 and d is 0, 1, 2, 3, 0, 1, 2, 3 at the rising edges.
BENCH = """module tb;
  logic clk = 0, en = 1; logic [1:0] d = 0;
  dut u(.*);
  initial begin
    static bit [7:0] stimulus = 8'b10011011;
    for (int i = 0; i < 8; i++) begin
      en = stimulus[i]; d = 2'(i); #5 clk = 1; #5 clk = 0;
    end
    $finish;
  end
endmodule
"""
HEAD = "module dut(input logic clk, en, input logic [1:0] d);\n"
FF = "  always_ff @(posedge clk) "
DESIGNS = {
    "if": HEAD + "  logic [1:0] q = 0;\n" + FF + "begin\n    if (en) q <= d; else q <= 0;\n"
          "    if (en && q == 2'd1) q <= 2'd3;\n  end\nendmodule\n",
    "wire binding": HEAD + "  wire go = en ^ d[1], ok = go & d[0]; logic q = 0;\n" + FF +
                    "if (ok) q <= go;\nendmodule\n",
    "mask": HEAD + "  logic q = 0;\n" + FF + "if ((~d & 2'd2) == 2'd2) q <= en;\nendmodule\n",
    "default parameters": HEAD.replace("dut(", "dut #(parameter W = 2, parameter logic [W-1:0] M = 2'd1)(") +
                          "  logic q = 0;\n" + FF + "if ((d & M) == M) q <= en;\nendmodule\n",
    "nested": HEAD + "  logic a = 0, b = 0;\n" + FF + "if (en) begin\n    a <= d[0]; if (a) b <= 1'b1;\n"
              "    else if (d[1]) b <= 1'b0;\n  end\nendmodule\n",
    "case": HEAD + "  localparam logic [1:0] LAST = 2'd2;\n  logic [1:0] s = 0;\n" + FF +
            "case (s)\n    2'd0: s <= 2'd1;\n    LAST: if (en) s <= 2'd0;\n    default: s <= s + 1;\n"
            "  endcase\nendmodule\n",
    "implicit": HEAD + "  logic [1:0] s = 0;\n" + FF + "begin\n    case (d) 2'd1: s <= d; endcase\n"
                "    if (^d | en) s <= {s[0], en};\n  end\nendmodule\n",
    "enum": HEAD + "  typedef enum logic [1:0] {IDLE, RUN, DONE} state_t;\n  state_t s = IDLE, n;\n"
            "  wire go; assign go = en ? d[0] : d[1];\n  always_comb begin\n    n = s;\n"
            "    case (s) IDLE: if (go) n = RUN; RUN: n = DONE; default: n = IDLE; endcase\n  end\n" + FF +
            "begin\n    s <= n;\n    if (s == RUN) s <= DONE;\n  end\nendmodule\n",
    # The columns are bytes: the comment before the statement has six.
    "utf8": HEAD + "  logic q = 0;\n" + FF + "begin\n    /* 状態 */ if (d != 0) q <= en;\n  end\nendmodule\n",
}
# "if" by hand. q is 0, 0, 1, 0, 3, 0, 0, 0 at the edges, so en && q == 1 holds at none of them:
# q is 1 only at the third edge, where en is 0.
CYCLES = {("line", 4, ""): [8], ("branch", 4, "true"): [5], ("branch", 4, "false"): [3],
          ("line", 5, ""): [8], ("branch", 5, "true"): [0], ("branch", 5, "false"): [8]}
BODY = HEAD + "  logic [1:0] q = 0; logic x = 0;\n" + FF + "begin\n    {}\n  end\nendmodule\n"
REFUSED = {
    "anonymous input": HEAD.replace("input logic [1:0] d", "input enum logic [1:0] {A,B} d") +
                       "  logic x = 0;\n" + FF + "x <= en;\nendmodule\n",
    "blocking": BODY.format("x = en;"),
    "delay": BODY.format("x <= #1 en;"),
    "width": BODY.format("if (d == 3'd1) x <= en;"),
    "unknown": BODY.format("if (x === 1'b1) x <= en;"),
    "conditional": BODY.format("x <= en ? d[0] : d[1];"),
    "side effect": BODY.format("q <= q++;"),
    "makes x": BODY.format("q <= q / d;"),
    "casez": BODY.format("casez (d) 2'b1?: x <= en; endcase"),
    "loop": BODY.format("for (int i = 0; i < 2; i++) q[i] <= en;"),
    "macro": "`define E en\n" + BODY.format("if (en) x <= en;"),
    "two clocks": HEAD + "  logic x = 0;\n  always_ff @(posedge en) x <= d[0];\nendmodule\n",
    "latch": HEAD + "  logic x = 0, l;\n  always_comb if (en) l = d[0];\n" + FF + "x <= l;\nendmodule\n",
    "net delay": HEAD + "  wire #1 w = en; logic q = 0;\n" + FF + "if (w) q <= en;\nendmodule\n",
    "net strength": HEAD + "  wire (strong0, weak1) w = en; logic q = 0;\n" + FF + "if (w) q <= en;\nendmodule\n",
    "mixed drivers": HEAD + "  wire w = d[0]; assign w = en; logic q = 0;\n" + FF + "q <= w;\nendmodule\n",
    "net loop": HEAD + "  wire a = b; wire b = a ^ en; logic q = 0;\n" + FF + "q <= a;\nendmodule\n",
    "mask width": BODY.format("if ((d & 1'b1) == 2'd1) x <= en;"),
    "widened mask": BODY.format("if ((~d & 2'd1) == 1) x <= en;"),
    "unknown parameter": HEAD + "  parameter V = 2'bx1; logic q = 0;\n" + FF + "q <= en;\nendmodule\n",
    "comb loop": HEAD + "  logic x = 0; wire a, b;\n  assign a = b ^ b ^ en; assign b = a;\n" + FF +
                 "if (a) x <= en;\nendmodule\n",
    "not SystemVerilog": HEAD + "  nonsense\nendmodule\n",
}


def table(tool, work, text, *names):
    (work/"dut.sv").write_text(text, encoding="utf-8")
    return subprocess.run([tool, *(names or ("dut", "clk")), "dut.sv"], cwd=work, capture_output=True,
                          encoding="utf-8", timeout=60)


def key(row):
    line, column = row["source"][1:] if "source" in row else (row["line"], row["column"])
    return row["kind"], line, column, row["ordinal"], row["arm"]


def check_counts(simulator, tool, work, name, text):
    done = table(tool, work, text)
    assert done.returncode == 0 and not done.stderr, (name, done.stderr)
    assert done.stdout == table(tool, work, text).stdout, name
    doc = json.loads(done.stdout)
    if name == "default parameters":
        assert doc["default_parameters"] == {"W": "0" * 30 + "10", "M": "01"}
    else:
        assert "default_parameters" not in doc
    targets = {key(t): t["condition"] for t in doc["targets"]}
    covers = {k: f"c{i}" for i, k in enumerate(targets)}
    monitors = "".join(f" {covers[k]}: cover property (@(posedge clk) ({c}));" for k, c in targets.items())
    before, last = text.rsplit("endmodule", 1)
    (work/"dut.sv").write_text(f"{before}{monitors} endmodule{last}", encoding="utf-8")
    (work/"tb.sv").write_text(BENCH)
    subprocess.run([simulator, "--top=tb", "--code-coverage=line,branch", "--coverage=c.json", "dut.sv", "tb.sv"],
                   cwd=work, check=True, capture_output=True, timeout=60)
    doc = json.loads((work/"c.json").read_text())
    end = text[:text.rindex("endmodule")].count("\n") + 1
    measured = {key(p): p["count"] for p in doc["code"]["points"]
                if p["instance"] == "tb.u" and p["source"][1] != end}
    successes = {d["name"].rsplit(".", 1)[-1]: d["successes"] for d in doc["directives"]}
    assert {k: measured.get(k) for k in targets} == {k: successes[c] for k, c in covers.items()}, name
    # The rest are the event controls, counted at time 0 too, and always_comb, which has no clock.
    comb = range(0) if "always_comb" not in text else range(
        text[:text.index("always_comb")].count("\n") + 1, text[:text.index("  end\n" + FF)].count("\n") + 2)
    lines = text.split("\n")
    rest = [k for k in measured if k not in targets and k[1] not in comb]
    for kind, line, column, _, _ in rest:
        assert kind == "line" and lines[line - 1].encode()[column - 1:].startswith((b"@", b"always_ff")), (name, rest)
    return measured


def check_enum_input(simulator, tool, work):
    # The external bench and the port use the same compilation-unit type.
    src = ("typedef enum logic [1:0] {ZERO, ONE, TWO, THREE} digit;\n" +
           HEAD.replace("logic [1:0] d", "digit d") +
           "  logic x = 0;\n" + FF + "if (d == TWO) x <= en;\nendmodule\n")
    result = table(tool, work, src)
    assert result.returncode == 0, result.stderr
    true, = [r for r in json.loads(result.stdout)["targets"] if r["arm"] == "true"]
    watch = " goal: cover property (@(posedge clk) (" + true["condition"] + ")); "
    (work/"dut.sv").write_text(src.replace("endmodule", watch + "endmodule"))
    (work/"tb.sv").write_text(BENCH.replace("dut u(.*)", "dut u(.clk, .en, .d($unit::digit'(d)))"))
    subprocess.run([simulator, "--single-unit", "--top=tb", "--code-coverage=branch", "--coverage=c.json",
                    "dut.sv", "tb.sv"], cwd=work, check=True, capture_output=True, timeout=60)
    cov = json.loads((work/"c.json").read_text())
    counts = [p["count"] for p in cov["code"]["points"] if p["instance"] == "tb.u" and key(p) == key(true)]
    assert counts == [2] and [p["successes"] for p in cov["directives"]] == [2]


def check_toggles(simulator, tool, work):
    # Count in the original DUT and sample the conditions in a separate copy.
    for bounds in ("[1:0]", "[0:1]", "[4:3]"):
        text = (HEAD + f"  logic {bounds} q = 2'd1; logic f = 0; wire w = d[0]; logic [1:0] c = 0;\n" + FF +
                "begin\n    q <= ~q;\n    if (en) q <= d;\n    if (w) f <= !f;\n  end\n" + FF +
                "if (en) c <= c + 1; else c <= c - 2'd1;\nendmodule\n")
        done = table(tool, work, text, "--toggle", "dut", "clk")
        assert done.returncode == 0 and not done.stderr, done.stderr
        assert table(tool, work, text, "--toggle", "dut", "clk").stdout == done.stdout
        doc = json.loads(done.stdout)
        rows = doc["targets"]
        assert doc["definitions"] == "code-2" and len(rows) == 10
        assert [(r["signal"], r["arm"], r["ordinal"]) for r in rows] == [
            (reg, f"{arm}@{i}", 2 * i + j) for reg, width in (("q", 2), ("f", 1), ("c", 2))
            for i in range(width) for j, arm in enumerate(("rise", "fall"))]
        monitors = "".join(f" {r['id']}: cover property (@(posedge clk) ({r['condition']}));" for r in rows)
        (work/"tb.sv").write_text(BENCH)
        for source in (text, text.replace("endmodule", monitors + " endmodule")):
            (work/"dut.sv").write_text(source)
            subprocess.run([simulator, "--top=tb", "--code-coverage=toggle", "--coverage=c.json", "dut.sv", "tb.sv"],
                           cwd=work, check=True, capture_output=True, timeout=60)
            cov = json.loads((work/"c.json").read_text())
            if source == text:
                counts = {key(p): p["count"] for p in cov["code"]["points"] if p["instance"] == "tb.u"}
            else:
                successes = {d["name"]: d["successes"] for d in cov["directives"]}
                assert all(counts[key(r)] == successes["tb.u." + r["id"]] > 0 for r in rows), (bounds, counts)
    for text in (BODY.format("q[0] <= en;"), BODY.format("q <= q / d;"),
                 BODY.format("q <= q + en;"), BODY.format("q <= q - 3'd2;"),
                 BODY.format("q <= d;").replace("always_ff", "always"),
                 HEAD + "  wire w = en;\nendmodule\n"):
        result = table(tool, work, text, "--toggle", "dut", "clk")
        assert result.returncode == 2 and not result.stdout, result


def check_observers(tool, work):
    original = BODY.format("if (en) q <= d;")
    for mode in ([], ["--toggle"]):
        args = [*mode, "dut", "clk"]
        before = json.loads(table(tool, work, original, *args).stdout)["targets"]
        for label in ("cp: ", ""):
            cover = label + "cover property (@(posedge clk) en && (q == 2'd1));"
            text = original.replace("endmodule", cover + "\nendmodule")
            after = table(tool, work, text, *args)
            assert after.returncode == 0 and json.loads(after.stdout)["targets"] == before, after
        for prop in ("cover property (@(negedge clk) en);",
                     "cover property (@(posedge clk) en) x <= en;",
                     "cover property (@(posedge clk) en ##1 en);",
                     "assert property (@(posedge clk) en);"):
            done = table(tool, work, original.replace("endmodule", "cp: " + prop + "\nendmodule"), *args)
            assert done.returncode == 2 and not done.stdout, done


def check_properties(simulator, tool, work):
    # IEEE 1800-2023 16. P12 gives a concurrent directive no procedural
    # point of its own. Check all table types and both spellings of labels.
    original = BODY.format("x <= en && d[0]; case (q) 2'd0: q <= 2'd1; 2'd1: q <= 2'd0; endcase")
    for mode in ([], ["--toggle"], ["--expression"], ["--fsm"]):
        args = [*mode, "dut", "clk"]
        before = json.loads(table(tool, work, original, *args).stdout)
        for directive in ("assert", "assume", "cover"):
            for label in ("", "watch: "):
                for condition in ("en", "en |-> d[0]", "en |=> x", "disable iff (!en) x |=> !x",
                                  "$rose(en) |-> !$stable(en)", "$fell(x) |=> $past(en, 2)",
                                  "$changed(x) |-> $sampled(d[0])", "en ? d[1] : d[0]"):
                    prop = f"{label}{directive} property (@(posedge clk) {condition});"
                    text = original.replace("endmodule", prop + "\nendmodule")
                    after = table(tool, work, text, "--with-properties", *args)
                    assert after.returncode == 0 and not after.stderr, (mode, prop, after.stderr)
                    doc = json.loads(after.stdout)
                    assert doc["targets"] == before["targets"], (mode, prop)
                    assert doc["source_sha256"] != before["source_sha256"]
                    assert doc["generator"] != before["generator"]

    args = ("--with-properties", "dut", "clk")
    for prop in ("assert property (@(posedge clk) en) else $error;",
                 "assume property (@(posedge clk) en) else $warning;",
                 "cover property (@(posedge clk) en) $display(1);",
                 "cover property (@(posedge clk) en ##1 x);",
                 "assume property (@(negedge clk) en);",
                 "assert property (@(posedge en) x);",
                 "assert property (@(posedge clk) $random);",
                 "assert property (@(posedge clk) $past($random));",
                 "assert property (@(posedge clk) disable iff ($random) x);",
                 "assert property (@(posedge clk) en |=> $past(x, 1, en));"):
        text = original.replace("endmodule", "bad: " + prop + "\nendmodule")
        done = table(tool, work, text, *args)
        assert done.returncode == 2 and not done.stdout and done.stderr, (prop, done)
    bad = original.replace("endmodule", "bad: assert property (@(negedge clk) en);\nendmodule")
    assert "6:1:" in table(tool, work, bad, *args).stderr
    for more in (["--with-properties"], ["--toggle", "--fsm"], ["--unknown"]):
        assert table(tool, work, original, *more, *args).returncode == 2

    # Preserve the original assertion, assumption and cover while measuring
    # the same procedural statements with and without a monitor for each row.
    dut = BODY.format("if (en) q <= d; else q <= 0;").replace("endmodule", """
  ap: assert property (@(posedge clk) en |=> q == $past(d));
  am: assume property (@(posedge clk) !en |-> d <= 2'd3);
  cp: cover property (@(posedge clk) en && d[0]);
endmodule""")
    rows = json.loads(table(tool, work, dut, *args).stdout)["targets"]
    monitors = "".join(f" {r['id']}: cover property (@(posedge clk) ({r['condition']}));" for r in rows)
    (work/"tb.sv").write_text(BENCH)
    for source in (dut, dut.replace("endmodule", monitors + " endmodule")):
        (work/"dut.sv").write_text(source)
        result = subprocess.run([simulator, "--top=tb", "--code-coverage=line,branch", "--coverage=c.json",
                                 "dut.sv", "tb.sv"], cwd=work, capture_output=True, timeout=60)
        assert result.returncode == 0, result.stderr
        doc = json.loads((work/"c.json").read_text())
        counts = {key(p): p["count"] for p in doc["code"]["points"] if p["instance"] == "tb.u"}
        hits = {d["name"]: d["successes"] for d in doc["directives"]}
        if source == dut:
            measured = counts
            assert hits["tb.u.cp"] == 3, hits
        else:
            assert counts == measured and hits["tb.u.cp"] == 3
            assert all(measured[key(r)] == hits["tb.u." + r["id"]] for r in rows)


def check_conditional_arms(simulator, tool, work):
    # P12 M1: the two code points at '?' need not be exclusive. With a
    # 0, 1, X and Z selector, both arms run three times in four samples.
    four = """module tb;
  logic clk = 0, en; logic [1:0] d = 2'b11;
  dut u(.*);
  initial begin
    static logic [3:0] stimulus = 4'bzx10;
    for (int i = 0; i < 4; i++) begin
      en = stimulus[i]; #5 clk = 1; #5 clk = 0;
    end
    $finish;
  end
endmodule
"""
    for statement in ("x <= en ? d[0] : d[1];", "x <= (en ? d[0] : d[1]) && en;",
                      "q <= {d[1], en ? x : d[0]};", "x <= en ? d[0] : d[1] ? x : d[0];",
                      "if (en ? d[0] : d[1]) x <= en;"):
        dut = BODY.format(statement + "\n    if (x) x <= 0;")
        assert table(tool, work, dut).returncode == 2
        done = table(tool, work, dut, "--skip-conditional", "dut", "clk")
        assert done.returncode == 0 and not done.stderr, (statement, done.stderr)
        rows = json.loads(done.stdout)["targets"]
        monitors = "".join(f" {r['id']}: cover property (@(posedge clk) ({r['condition']}));" for r in rows)
        (work/"tb.sv").write_text(four if statement == "x <= en ? d[0] : d[1];" else BENCH)
        for text in (dut, dut.replace("endmodule", monitors + " endmodule")):
            (work/"dut.sv").write_text(text)
            subprocess.run([simulator, "--top=tb", "--code-coverage=line,branch", "--coverage=c.json",
                            "dut.sv", "tb.sv"], cwd=work, check=True, capture_output=True, timeout=60)
            doc = json.loads((work/"c.json").read_text())
            counts = {key(p): p["count"] for p in doc["code"]["points"] if p["instance"] == "tb.u"}
            if text == dut:
                original = counts
            else:
                assert counts == original, statement
                hits = {d["name"]: d["successes"] for d in doc["directives"]}
                assert all(hits["tb.u." + r["id"]] == counts[key(r)] for r in rows), statement
        rest = set(counts) - {key(r) for r in rows}
        arms = [k for k in rest if k[0] == "branch"]
        assert len(arms) == 2 * statement.count("?") and len(rest) == len(arms) + 1
        assert all(dut.splitlines()[line-1][column-1] == "?" for _, line, column, _, _ in arms)
        if statement == "x <= en ? d[0] : d[1];":
            assert sorted(counts[k] for k in arms) == [3, 3]
    for bad in ("en ? x : $random", "en ? q[2] : x", "en ? x : q / d", "en ? x : x++",
                "en ? 1'bx : x", "en ? clk : x", "en ? x : (d[0] ? $random : x)"):
        result = table(tool, work, BODY.format(f"x <= {bad};"), "--skip-conditional", "dut", "clk")
        assert result.returncode == 2 and not result.stdout, bad
    for option in ("--toggle", "--expression", "--fsm", "--skip-conditional"):
        result = table(tool, work, DESIGNS["if"], option, "--skip-conditional", "dut", "clk")
        assert result.returncode == 2 and not result.stdout, option


def check_children(simulator, tool, work):
    leaf = "module leaf(input logic a, output logic y); assign y = !a; endmodule\n"
    ff = "module leaf(input logic clk, a, output logic y); always_ff @(posedge clk) y <= a; endmodule\n"
    middle = "module mid(input logic b, output logic z); leaf inner(b,z); endmodule\n"
    top = HEAD + "  wire w, v; logic q = 0;\n  {}\n" + FF + "if (w) q <= en;\nendmodule\n"
    args = ("--top-only", "dut", "clk")
    for module, connect in ((leaf, "leaf u(.a(en),.y(w));"),
                            (leaf, "leaf u(en && !q,w);"),
                            (leaf, "leaf u(en,v), t(v,w);"),
                            (leaf + middle, "mid u(en,w);"),
                            (ff, "leaf u(clk,en,w);"),
                            (ff, "leaf u(clk,!w,w);")):
        text = module + top.format(connect)
        assert table(tool, work, text).returncode == 2
        done = table(tool, work, text, *args)
        assert done.returncode == 0 and not done.stderr, (connect, done.stderr)
        assert all(r["line"] == text.count("\n") - 1 for r in json.loads(done.stdout)["targets"])

    for module, connect in ((leaf, "leaf u(!w,w);"),
                            (leaf, "leaf u(v,w); assign v = en ^ w;"),
                            (leaf + middle, "mid u(!w,w);"),
                            (leaf, "leaf u(en,w), t(q,w);"),
                            (leaf, "leaf u(en,);"),
                            (leaf, "leaf u(d,w);"),
                            (leaf, "leaf u(en,q);"),
                            (leaf.replace("assign y = !a;", ""), "leaf u(en,w);"),
                            (leaf.replace("!a", "dut.en"), "leaf u(en,w);"),
                            (ff, "leaf u(en,en,w);")):
        result = table(tool, work, module + top.format(connect), *args)
        assert result.returncode == 2 and not result.stdout, (connect, result)
    for flag in ("--top-only", "--toggle", "--fsm", "--expression"):
        result = table(tool, work, leaf + top.format("leaf u(en,w);"), flag, *args)
        assert result.returncode == 2 and not result.stdout, flag

    for bad, place in (("always_comb y = $random;", "2:15:"), ("assign y = missing;", "2:14:")):
        module = leaf.replace("assign y = !a;", "\n  " + bad + "\n")
        result = table(tool, work, module + top.format("leaf u(en,w);"), *args)
        assert result.returncode == 2 and not result.stdout and place in result.stderr, result
    loop = leaf + top.format("leaf u(!w,w);")
    result = table(tool, work, loop, *args)
    assert "1:25:" in result.stderr and "combinational loop" in result.stderr, result.stderr

    # The child has measured branches of its own. All emitted rows must
    # count exactly the parent points, including when the input changes.
    comb = leaf.replace("assign y = !a;", "always_comb if (a) y = 0; else y = 1;")
    dut = top.format("leaf u(en,w);")
    done = table(tool, work, comb + dut, *args)
    assert done.returncode == 0, done.stderr
    rows = json.loads(done.stdout)["targets"]
    monitors = "".join(f" {r['id']}: cover property (@(posedge clk) ({r['condition']}));" for r in rows)
    (work/"tb.sv").write_text(BENCH)
    for body in (dut, dut.replace("endmodule", monitors + " endmodule")):
        (work/"dut.sv").write_text(comb + body)
        subprocess.run([simulator, "--top=tb", "--code-coverage=line,branch", "--coverage=c.json",
                        "dut.sv", "tb.sv"], cwd=work, check=True, capture_output=True, timeout=60)
        doc = json.loads((work/"c.json").read_text())
        counts = {(p["instance"], key(p)): p["count"] for p in doc["code"]["points"]}
        if body == dut:
            original = counts
            assert any(name == "tb.u.u" and k[0] == "branch" and n for (name, k), n in counts.items())
        else:
            assert counts == original
            hits = {d["name"]: d["successes"] for d in doc["directives"]}
            assert all(hits["tb.u." + r["id"]] == counts["tb.u", key(r)] for r in rows)
            assert sorted(counts["tb.u", key(r)] for r in rows if r["kind"] == "branch") == [3, 5]


def check_instance_targets(simulator, tool, work):
    # Repeated definitions, including an intermediate level. Each source
    # coordinate occurs twice. The two enables differ at every clock.
    ports = "(input logic clk, en, input logic [1:0] d)"
    leaf = (f"module cell_ff{ports};\n  logic q = 0;\n" + FF +
            "if (en) begin\n    if (d[0] && !q) q <= 1;\n    else q <= 0;\n"
            "    case (d[1:0]) 2'd0: q <= 0; default: q <= d[1]; endcase\n  end\nendmodule\n")
    middle = f"module lane{ports}; cell_ff inner(.clk(clk), .en(en), .d(d)); endmodule\n"
    args = ("--with-children", "dut", "clk")
    (work/"tb.sv").write_text(BENCH)
    for module, suffix in (("cell_ff", ""), ("lane", ".inner")):
        for swap in (False, True):
            first, second = ("!en", "en") if swap else ("en", "!en")
            text = (leaf + (middle if suffix else "") + HEAD +
                    f"  {module} a(clk,{first},d), b(clk,{second},~d);\nendmodule\n")
            generated = table(tool, work, text, *args)
            assert generated.returncode == 0 and not generated.stderr, generated.stderr
            assert generated.stdout == table(tool, work, text, *args).stdout
            rows = json.loads(generated.stdout)["targets"]
            paths = {"a" + suffix, "b" + suffix}
            assert {r["instance"] for r in rows} == paths
            by_id = {r["id"]: r for r in rows}
            assert len(rows) == len(by_id)
            for r in rows:
                if "parent" in r:
                    assert by_id[r["parent"]]["instance"] == r["instance"]
            monitors = "".join(f" {r['id']}: cover property (@(posedge clk) ({r['condition']}));" for r in rows)
            before, after = text.rsplit("endmodule", 1)
            for source in (text, before + monitors + " endmodule" + after):
                (work/"dut.sv").write_text(source)
                subprocess.run([simulator, "--top=tb", "--code-coverage=line,branch", "--coverage=c.json",
                                "dut.sv", "tb.sv"], cwd=work, check=True, capture_output=True, timeout=60)
                doc = json.loads((work/"c.json").read_text())
                counts = {(p["instance"], key(p)): p["count"] for p in doc["code"]["points"]}
                if source == text:
                    original = counts
            assert counts == original
            hits = {d["name"]: d["successes"] for d in doc["directives"]}
            assert len(hits) == len(rows)
            for r in rows:
                assert hits["tb.u." + r["id"]] == original["tb.u." + r["instance"], key(r)], r
            selected = {r["instance"]: hits["tb.u." + r["id"]] for r in rows
                        if r["arm"] == "true" and r["line"] == 3}
            assert selected == {"a" + suffix: 3 if swap else 5, "b" + suffix: 5 if swap else 3}
            assert {("tb.u." + r["instance"], key(r)) for r in rows if r["kind"] == "branch"} == {
                k for k in counts if k[1][0] == "branch"}

    for bad in (text.replace("posedge clk", "negedge clk"), text.replace("b(clk,", "b(en,"),
                text.replace(".clk(clk)", ".clk(!clk)"), text.replace("b(clk,", "b(,"),
                text.replace("cell_ff inner", "absent inner")):
        done = table(tool, work, bad, *args)
        assert done.returncode == 2 and not done.stdout, done
    for flag in ("--with-children", "--top-only", "--toggle", "--fsm", "--expression"):
        done = table(tool, work, text, flag, *args)
        assert done.returncode == 2 and not done.stdout, done


def check_source_files(simulator, tool, work):
    # File units and a shared compilation unit (IEEE 1800-2023 3.12.1).
    # Cover the parent only. The child's logic determines the two counts.
    parent = ("module dut(input logic clk, valid, data);\n"
              "  wire accept;\n  logic saved = 0;\n  gate_if u(valid, data, accept);\n"
              "  always_ff @(posedge clk) if (accept) saved <= data;\nendmodule\n")
    child = ("module gate_if(input logic valid, data, output logic accepted);\n"
             "  assign accepted = valid && data;\nendmodule\n")
    bench = ("module tb; logic clk = 0, valid = 1, data = 0; dut inst(.*);\n"
             "  initial begin repeat (2) begin #1 clk = 1; #1 clk = 0; data = 1; end $finish; end\n"
             "endmodule\n")
    (work/"tb.sv").write_text(bench)
    paths = ["child.sv", "parent.sv"]

    def write(top=parent, leaf=child):
        (work/"parent.sv").write_text(top)
        (work/"child.sv").write_text(leaf)

    def generate(files, *flags):
        return subprocess.run([tool, "--top-only", *flags, "dut", "clk", *files], cwd=work,
                              capture_output=True, text=True, timeout=60)

    def reject(files, *flags, where=True):
        result = generate(files, *flags)
        assert result.returncode == 2 and not result.stdout and result.stderr, result
        if where:
            assert re.search(r"(?:parent|child)\.sv:[1-9]\d*:[1-9]\d*:", result.stderr), result

    def measure(files, *flags):
        subprocess.run([simulator, "--top=tb", "--code-coverage=line,branch", "--coverage=counts.json",
                        *flags, *files, "tb.sv"], cwd=work, check=True, capture_output=True, timeout=60)
        doc = json.loads((work/"counts.json").read_text())
        return ({(doc["sources"][p["source"][0]], key(p)): p["count"] for p in doc["code"]["points"]
                 if p["instance"] == "tb.inst"}, {d["name"]: d["successes"] for d in doc["directives"]})

    for flags in ([], ["--single-unit"]):
        for files in (paths, paths[::-1]):
            write()
            result = generate(files, *flags)
            assert result.returncode == 0 and not result.stderr, result
            check = "--check-table=saved.json"
            (work/"saved.json").write_bytes(result.stdout.encode())
            same = generate(files, *flags, check)
            assert same.returncode == 0 and not same.stdout and not same.stderr
            reject(files[::-1], *flags, check, where=False)
            reject(files, check, *([] if flags else ["--single-unit"]), where=False)
            doc = json.loads(result.stdout)
            assert doc["schema"] == "kirimasim-unr.targets/2" and "source_sha256" not in doc
            assert doc["compilation"] == ("single-unit" if flags else "file-units")
            assert doc["sources"] == [{"path": f, "sha256": hashlib.sha256((work/f).read_bytes()).hexdigest()}
                                      for f in files]
            rows = doc["targets"]
            assert len(rows) == 4 and all(not r["instance"] and files[r["source_index"]] == "parent.sv"
                                          for r in rows)
            assert {(r["line"], r["column"], r["ordinal"], r["arm"]) for r in rows} == {
                (5, 28, 0, ""), (5, 28, 0, "true"), (5, 28, 1, "false"), (5, 40, 0, "")}
            counts, _ = measure(files, *flags)
            monitors = "".join(f" {r['id']}: cover property (@(posedge clk) ({r['condition']}));" for r in rows)
            write(parent.replace("endmodule", monitors + " endmodule"))
            again, hits = measure(files, *flags)
            assert counts == again
            for r in rows:
                observed = counts[files[r["source_index"]], key(r)]
                expected = 2 if r["kind"] == "line" and r["column"] == 28 else 1
                assert observed == hits["tb.inst." + r["id"]] == expected
            write(leaf=child.replace("valid && data", "valid || data"))
            reject(files, *flags, check, where=False)
            changed = json.loads(generate(files, *flags).stdout)
            assert changed["targets"] == rows
            assert [a["path"] for a, b in zip(doc["sources"], changed["sources"]) if a != b] == ["child.sv"]
            after, _ = measure(files, *flags)
            assert {k[-1]: n for (_, k), n in after.items() if k[0] == "branch"} == {"true": 2, "false": 0}

            for top, leaf in ((parent, child.replace("gate_if", "other")),
                              (parent, child + child),
                              (parent.replace("u(valid", "u({valid,valid}"), child),
                              (parent.replace("  always_ff", "  assign accept = data;\n  always_ff"), child),
                              (parent.replace("u(valid", "u(accept"), child)):
                write(top, leaf)
                reject(files, *flags)
    # A compilation-unit name can cross the boundary only in one mode and order.
    write(parent.replace("if (accept)", "if (accept == ON)"), "localparam logic ON = 1;\n" + child)
    assert generate(paths, "--single-unit").returncode == 0
    reject(paths)
    reject(paths[::-1], "--single-unit")
    write()
    reject([*paths, "child.sv"], where=False)
    reject([*paths, "absent.sv"], where=False)
    reject(paths, "--with-children", where=False)
    reject(paths, "--toggle", where=False)
    reject(["parent.sv"], "--single-unit", where=False)
    reject(paths, "--check-table=absent.json", where=False)
    reject(paths, "--check-table=", where=False)
    reject(paths, "--check-table=saved.json", "--check-table=saved.json", where=False)


def check_expressions(simulator, tool, work):
    # P12 M4. The right operand takes both values for each value of en.
    for op in ("&&", "||"):
        for statement in ("x <= {};", "if ({}) q <= d;"):
            text = BODY.format(statement.format(f"en {op} (d == 2'd1)"))
            done = table(tool, work, text, "--expression", "dut", "clk")
            assert done.returncode == 0, done
            doc = json.loads(done.stdout)
            rows = doc["targets"]
            assert doc["definitions"] == "code-3" and len(rows) == 11
            assert all(row["operator"] == op for row in rows)
            assert {row["arm"] for row in rows if "condition" not in row} == {
                "unknown@0", "unknown@1", "true-masked@1" if op == "&&" else "false-masked@1"}
            covers = "".join(f" {r['id']}: cover property (@(posedge clk) ({r['condition']}));"
                             for r in rows if "condition" in r)
            (work/"dut.sv").write_text(text.replace("endmodule", covers + " endmodule"))
            (work/"tb.sv").write_text(BENCH)
            subprocess.run([simulator, "--top=tb", "--code-coverage=expression", "--coverage=c.json",
                            "dut.sv", "tb.sv"], cwd=work, check=True, capture_output=True, timeout=60)
            cov = json.loads((work/"c.json").read_text())
            hits = {r["name"]: r["successes"] for r in cov["directives"]}
            measured = {key(p): p["count"] for p in cov["code"]["points"] if p["instance"] == "tb.u"}
            assert len(measured) == len(rows)
            assert all(measured[key(r)] == hits.get("tb.u." + r["id"], 0) for r in rows)
    for stmt in ("x <= en && 1'b0;", "x <= !en || d[0];", "x <= en && d[1] && d[0];",
                 "if (en) x <= d[0] || d[1];", "x <= d[0] & d[1];"):
        done = table(tool, work, BODY.format(stmt), "--expression", "dut", "clk")
        assert done.returncode == 2 and not done.stdout, done


def check_fsm(simulator, tool, work):
    # P12 M5. State 1 is reached, but the arc 2 -> 1 is never taken.
    case = ("if (en) case (q) 2'd0: q <= 2'd1; 2'd1: q <= 2'd2; "
            "2'd2: if (q[0]) q <= 2'd1; else q <= 2'd0; endcase")
    text = BODY.format(case)
    done = table(tool, work, text, "--fsm", "dut", "clk")
    assert done.returncode == 0, done
    doc = json.loads(done.stdout)
    rows = doc["targets"]
    assert doc["definitions"] == "code-4"
    assert [r["arm"] for r in rows] == ["state@0", "state@1", "state@2", "state@other", "state@unknown",
                                       "arc@0-1", "arc@1-2", "arc@2-0", "arc@2-1", "arc@other"]
    assert all(r["signal"] == "q" and r["initial"] == "2'd0" for r in rows)
    covers = "".join(f" {r['id']}: cover property (@(posedge clk) ({r['condition']}));"
                     for r in rows if "condition" in r)
    (work/"dut.sv").write_text(text.replace("endmodule", covers + " endmodule"))
    (work/"tb.sv").write_text(BENCH)
    subprocess.run([simulator, "--top=tb", "--state=4", "--code-coverage=fsm", "--coverage=c.json",
                    "dut.sv", "tb.sv"], cwd=work, check=True, capture_output=True, timeout=60)
    cov = json.loads((work/"c.json").read_text())
    hits = {r["name"]: r["successes"] for r in cov["directives"]}
    measured = {key(p): p["count"] for p in cov["code"]["points"] if p["instance"] == "tb.u"}
    assert len(measured) == len(rows)
    for r in rows:
        assert measured[key(r)] == hits.get("tb.u." + r["id"], 0) + (r["arm"] == "state@0"), r
    for bad in (text.replace("q = 0", "q"), text.replace("q = 0", "q = 3"),
                text.replace("q <= 2'd2", "q <= d"), text.replace("q <= 2'd2", "q <= 2'd3"),
                text.replace("2'd2: if", "default: if"), BODY.format(case + " q <= 0;"),
                BODY.format("q <= d;"), BODY.format(case + " " + case)):
        result = table(tool, work, bad, "--fsm", "dut", "clk")
        assert result.returncode == 2 and not result.stdout, result


def main():
    simulator, tool = (str(Path(arg).resolve()) for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        check_enum_input(simulator, tool, work)
        check_toggles(simulator, tool, work)
        check_observers(tool, work)
        check_properties(simulator, tool, work)
        check_conditional_arms(simulator, tool, work)
        check_children(simulator, tool, work)
        check_instance_targets(simulator, tool, work)
        check_source_files(simulator, tool, work)
        check_expressions(simulator, tool, work)
        check_fsm(simulator, tool, work)
        for name, text in DESIGNS.items():
            measured = check_counts(simulator, tool, work, name, text)
            if name == "if":
                for (kind, line, arm), counts in CYCLES.items():
                    first = min(k[2] for k in measured if k[:2] == (kind, line))
                    assert [n for k, n in measured.items() if k[:3] == (kind, line, first) and k[4] == arm] == counts
        for name, text in REFUSED.items():
            done = table(tool, work, text)
            assert done.returncode == 2 and not done.stdout and done.stderr.startswith("unr-targets: "), (name, done)
        for names in (("other", "clk"), ("dut", "none"), ("dut", "d")):
            assert table(tool, work, DESIGNS["if"], *names).returncode == 2, names
        for arguments in ([], ["dut", "clk"], ["dut", "clk", "missing.sv"]):
            done = subprocess.run([tool, *arguments], cwd=work, capture_output=True, timeout=60)
            assert done.returncode == 2 and not done.stdout, arguments


if __name__ == "__main__":
    main()
