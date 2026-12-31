# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""unr-targets against the simulator of the same build (ASSERTION_COVERAGE_SPEC, code-1 and code-2).

Each condition of a table becomes a cover property on the line of endmodule, so that no
measured position moves. In one run, the cover must succeed exactly as often as the point
that it stands for is counted. CYCLES gives the counts of one design from its stimulus."""
import json
from pathlib import Path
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
