# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""unr-targets against the simulator of the same build (ASSERTION_COVERAGE_SPEC, code-1).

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
    targets = {key(t): t["condition"] for t in json.loads(done.stdout)["targets"]}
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


def main():
    simulator, tool = (str(Path(arg).resolve()) for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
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
