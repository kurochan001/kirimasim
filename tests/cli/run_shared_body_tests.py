# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Bodies that generated code and the VM run in turns (9.2, 12.7, 13.3).

The group `matrix` puts each form of loop, with and without statements that
only the VM runs, in each place that a test bench has. The group `random`
makes test benches of loops, waits, reports, locals and calls. Every design
runs on the VM, natively, with --tier-check and without islands, in both
state modes. The group `limits` compares where --max-steps stops the tiers,
and ends an endless loop with a signal. The group `report` holds what
decides which blocks the VM keeps. CODEGEN_SPEC "Entries" gives the rules."""

import argparse
import json
import re
import signal
import subprocess
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from run_native_body_tests import tiers
from run_native_function_tests import Functions

DECLARATIONS = """
  localparam int N = 40;
  bit ck; always #5 ck = ~ck;
  logic [7:0] m [16]; logic [99:0] w; int total = 0; logic [2:0][7:0] p; event e; string text = "";
  function automatic int mix(int a, b); for (int j = 0; j < 3; j++) a = a * 5 ^ b; return a; endfunction
  function automatic int raise(int a); total++; return a; endfunction
  task automatic later(inout int a); #2 a += 3; endtask
  task automatic now(inout int a); for (int j = 0; j < 4; j++) a += j; endtask
"""
SHOW = '$display("%0t %0d %h %h %p %s", $time, total, w, p, m, text);'
# name: the statements, and whether the whole loop runs in generated code.
# They may use the automatic variables s (int), v (logic [7:0]), x (logic
# [99:0]) and a (an array of four logic [7:0]).
LOOPS = {
    "for": ("for (int i = 0; i < N; i++) begin m[i % 16] = 8'(i) ^ m[(i + 3) % 16]; s += i; end", True),
    "while": ("while (s < N) begin s += 3; m[s % 16] = 8'(s); end", True),
    "do while": ("do begin s++; w = {w[98:0], s[0]}; end while (s % N != 0);", True),
    "repeat": ("repeat (N) begin s++; p = {p[1:0], 8'(s)}; end", True),
    "forever": ("forever begin s++; if (s > N) break; m[s % 16] ^= 8'(s); end", True),
    "foreach": ("foreach (m[i]) begin m[i] = 8'(i * 3); s += m[i]; end", True),
    "nested": ("for (int i = 0; i < 6; i++) for (int j = i; j < 6; j++) begin if (j == 4) continue; s += i * j; m[j][i % 8] = i[0]; end", True),
    "return value": ("for (int i = 0; i < N; i++) begin s = mix(s, i); if (s[3:0] == 9) break; end", True),
    "task without a wait": ("for (int i = 0; i < N; i++) begin now(s); m[i % 16] = 8'(s); end", True),
    "locals": ("for (int i = 0; i < N; i++) begin v = m[i % 16] ^ 8'(i); x[i +: 8] = v; a[i % 4] = v; a[i % 5][i % 8 +: 2] = 2'b1x; "
               "s += a[2] === 8'hx; end w = x; m[0] = a[1];", True),
    "short circuit": ("while (s < N && (s < 5 || mix(s, 1) != 0)) begin s++; if (s[0] && m[s % 16] === 8'hx || s == 7) total++; end", True),
    "case": ("for (int i = 0; i < N; i++) casez (8'(i)) 8'b???1: s++; 8'b??10: begin s += 2; p[1] = 8'(i); end default: total += i; endcase", True),
    "nonblocking": ("for (int i = 0; i < 16; i++) m[i] <= 8'(i + s); #1;", True),
    "report": ("for (int i = 0; i < N; i++) begin s += i; if (i % 7 == 3) $display(\"%0d %0d\", i, s); m[i % 16] = 8'(s); end", True),
    "report of a value of two branches": ("for (int i = 0; i < N; i++) begin s += i; if (i % 7 == 3) $display(\"%0d %0d\", i, s > 40 && raise(s) > 90); end", True),
    "report in each round": ("for (int i = 0; i < 5; i++) begin s += i; $display(\"%0d %0d\", i, s); end", False),
    "string": ("for (int i = 0; i < 5; i++) begin s += i; text = $sformatf(\"%s%0d\", text, s); end", False),
    "loop beside a report": ("for (int i = 0; i < 4; i++) begin $display(\"%0d\", i); for (int j = 0; j < N; j++) begin s += j ^ i; m[j % 16] = 8'(s); end end", True),
    "delay": ("for (int i = 0; i < 6; i++) begin s += i; #1 m[i] = 8'(s); end", True),
    "delay at times": ("for (int i = 0; i < N; i++) begin s += i; if (i % 9 == 4) #2; m[i % 16] = 8'(s); end", True),
    "edge": ("repeat (4) begin @(posedge ck); s++; m[s % 16] = 8'(s); w = {w[91:0], m[s % 16]}; end", True),
    "event": ("fork #1 -> e; join_none @(e); for (int i = 0; i < N; i++) s += i;", True),
    "task that waits": ("for (int i = 0; i < 4; i++) begin later(s); for (int j = 0; j < N; j++) s ^= j; end", True),
    "work after a task that waits": ("for (int i = 0; i < 6; i++) begin later(s); s = s * 5 ^ (s >> 3); m[s[3:0]] = 8'(s); w = {w[91:0], s[7:0]}; p[i % 3] ^= m[i]; end", True),
    "repeat after a report": ("$display(\"%0d\", s); repeat (N) begin s++; p = {p[1:0], 8'(s)}; end", True),
    "local of a block with a branch": ("for (int i = 0; i < 4; i++) begin automatic int k = i; fork #1 k ^= 9; join_none for (int j = 0; j < N; j++) k += j; "
                                       "#1; #1 for (int j = 0; j < N; j++) k = k * 3 ^ j; s += k; end", False),
    "fork": ("for (int i = 0; i < 4; i++) begin fork #1; #2; join for (int j = 0; j < N; j++) begin s ^= j; m[j % 16] = 8'(s); end end", True),
    "branches that write": ("fork begin for (int i = 0; i < N; i++) total += i; end begin #1; for (int i = 0; i < N; i++) total ^= i; end join", True),
    "named block": ("begin : outer for (int i = 0; i < N; i++) begin s += i; if (s > 100) disable outer; end end", False),
    "loop after a named block": ("begin : outer if (s == 0) disable outer; s = 9; end for (int i = 0; i < N; i++) begin s += i; m[i % 16] = 8'(s); end", True),
    "block that another process disables": ("begin : outer fork #7 disable outer; join_none for (int i = 0; i < 9; i++) begin #2; s += i; m[i] = 8'(s); end end "
                                           "s = 100; for (int i = 0; i < N; i++) s ^= i;", True),
    "end in the loop": ("for (int i = 0; i < N; i++) begin s += i; if (i == 20 && total > 50) begin $display(\"%0d\", s); $finish; end total += i; end", True),
}
# name: the text around the statements, how often they run, and whether the
# process has a body of its own that generated code can share.
PLACES = {
    "initial": ("initial begin automatic int s = 0; automatic logic [7:0] v; automatic logic [99:0] x; automatic logic [7:0] a[4]; "
                "{0} total += s; {1} end\n  initial #80 $finish;", True),
    "always": ("always begin automatic int s = 0; automatic logic [7:0] v; automatic logic [99:0] x; automatic logic [7:0] a[4]; "
               "{0} total += s; {1} #7; end\n  initial #60 $finish;", True),
    "static variables": ("int s = 0; logic [7:0] v; logic [99:0] x; logic [7:0] a[4];\n  initial begin repeat (2) begin s = 0; #1; {0} total += s; {1} end end\n"
                         "  initial #90 $finish;", True),
    "fork branch": ("initial begin fork begin automatic int s = 0; automatic logic [7:0] v; automatic logic [99:0] x; automatic logic [7:0] a[4]; "
                    "{0} total += s; {1} end join $display(\"joined\"); end\n  initial #80 $finish;", True),
    "task": ("task automatic run(); int s = 0; logic [7:0] v; logic [99:0] x; logic [7:0] a[4]; {0} total += s; {1} endtask\n"
             "  initial begin run(); #1 run(); end\n  initial #90 $finish;", False),
}


def matrix(exe, work):
    def one(item):
        (loop, (text, generated)), (place, (around, shares)) = item
        where = work / f"{loop}-{place}".replace(" ", "_")
        where.mkdir()
        (where / "model.sv").write_text("module top;" + DECLARATIONS + "  " + around.replace("{0}", text).replace("{1}", SHOW) + "\nendmodule\n")
        wrong = []
        for state in (4, 2):
            _, rows = tiers(exe, where, "model.sv", state)
            native = sum(row["native_calls"] for row in rows if "always0" not in row["name"])
            if generated and shares and not native:
                wrong.append((loop, place, state, [(r["name"], r["rejection"], r["vm_segments"]) for r in rows]))
        return wrong
    cells = [(loop, place) for loop in LOOPS.items() for place in PLACES.items()]
    with ThreadPoolExecutor(3) as pool:
        wrong = [w for found in pool.map(one, cells) for w in found]
    assert not wrong, wrong
    print(f"matrix: {len(cells)} bodies")


class Benches(Functions):
    """Random test benches. In a body, `names` are its automatic variables."""

    def leaf(self, width):
        # A body also reads the signals of the module.
        if self.names is not None and not self.made_now and self.r.random() < 0.3:
            names, self.names = self.names, None
            text = super().leaf(width)
            self.names = names
            return text
        return super().leaf(width)

    def step(self, depth, locals_):
        """One statement of a body that may wait or report."""
        kind = self.r.random()
        if kind < 0.35:
            # In a procedure of a module a variable is static by default (6.21).
            return self.body(depth, locals_).replace("logic [", "automatic logic [")
        if kind < 0.45:
            i = self.r.randrange(5)
            return self.statement(i, self.r.choice(("=", "=", "<="))).replace(f"o{i}", f"u{i}").replace(f"e{i}[", f"g{i}[")
        if kind < 0.55:
            w = self.array
            return self.r.choice((f"q[{self.index()}] = {self.value(w)};", f"q[i0 % 4][{self.index()} +: 1] = {self.leaf(1)};",
                                  f"{(name := self.r.choice(locals_))} = {self.names[name]}'(q[i0 % 5]);"))
        if kind < 0.65:
            shown = f'$display("%0t %h %h", $time, {self.r.choice(locals_)}, q[{self.r.randrange(4)}]);'
            return shown if self.r.random() < 0.3 else f"if ({self.leaf(1)}) {shown}"
        if kind < 0.75:
            wait = self.r.choice(("#1;", "#2;", "@(posedge ck);", "@(n);"))
            return wait if self.r.random() < 0.6 else f"if ({self.leaf(1)}) {wait}"
        if depth < 3:
            c = f"c{depth}"
            leave = self.r.choice((f"if ({self.leaf(1)}) break;", f"if ({self.leaf(1)}) continue;", "", ""))
            return (f"for (int {c} = 0; {c} < {self.r.randrange(2, 9)}; {c}++) begin i0 += {c}; {self.step(depth + 1, locals_)} "
                    f"{leave} {self.step(depth + 1, locals_)} end")
        return f"i0 = i0 * 3 + 1;"

    def design(self):
        r = self.r
        self.made_now = True
        text = super().design().split("\n")
        self.made_now = False
        end = max(i for i, line in enumerate(text) if line.startswith("endmodule"))
        bodies = [f"  {self.kinds[i]} [{self.widths[i] - 1}:0] u{i}, g{i} [4];" for i in range(5)]
        bodies += ['  always #5 $display("%0t", $time, ' + ", ".join(f"u{i},, g{i}[{i % 4}]" for i in range(5)) + ");", "  initial #90 $finish;"]
        for number in range(r.randrange(1, 4)):
            self.names = {f"v{i}": r.choice((1, 7, 32, 63, 64, 65, 100, 128, 150)) for i in range(r.randrange(2, 4))}
            self.result, self.array = 0, r.choice((1, 8, 33, 64, 70, 130))
            kind = r.choice(("initial", "always"))
            lines = [f"  {kind} begin", "    automatic int i0 = 1;", f"    automatic logic [{self.array - 1}:0] q [4];"]
            lines += [f"    automatic {r.choice(('logic', 'logic', 'bit'))} [{w - 1}:0] {name}{'' if r.random() < 0.3 else f' = {self.bits(w)}'};"
                      for name, w in self.names.items()]
            names = list(self.names)
            # A body cannot return.
            lines += ["    " + self.step(0, names).replace("return;", "i0++;") for _ in range(r.randrange(4, 9))]
            lines += [f'    $display("body {number} %0t %0d %h", $time, i0, {{{", ".join(names)}, q[0], q[3]}});']
            lines += ["    #3;"] if kind == "always" else []
            bodies.append("\n".join([*lines, "  end"]))
            self.names = None
        return "\n".join(text[:end] + bodies + text[end:])


def randoms(exe, work, seeds):
    def one(seed):
        place = work / f"bench-{seed}"
        place.mkdir()
        (place / "model.sv").write_text(Benches(seed).design())
        shared = 0
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            shared += sum(row["native_calls"] > 0 and bool(row["vm_segments"]) for row in rows)
        return shared
    with ThreadPoolExecutor(3) as pool:
        found = list(pool.map(one, seeds))
    print(f"random: {len(found)} designs, {sum(found)} shared bodies")
    assert sum(found) >= len(found), found


COUNTING = """module top;
  int n = 0; logic [31:0] m [8];
  function automatic int same(int a); return a; endfunction
  function automatic int f(int a); for (int j = 0; j < 1500; j++) a ^= j << a[1:0]; return a; endfunction
  initial begin
    automatic int s = 0;
    for (int i = 0; i < 40; i++) begin s += f(i); m[i % 8] = s; if (i == 25) $display("half %0d", s); end
    $display("%0d", s);
    #1 for (int i = 0; i < 60000; i++) n += same(i);
    $display("%0d", n);
  end
  final $display("%0d %p", n, m);  // Where the run stopped.
endmodule
"""


def limits(exe, work):
    (work / "model.sv").write_text(COUNTING)
    (work / "endless.sv").write_text("module top; int n = 0; initial begin $display(\"go\"); $fflush; forever n++; end endmodule\n")

    def ends(tier, limit):
        done = subprocess.run([exe, tier, f"--max-steps={limit}", "model.sv"], cwd=work, capture_output=True, text=True, timeout=120)
        lines = [line for line in done.stderr.splitlines() if "args:" not in line]
        return done.returncode, done.stdout, lines
    stops = [1, 2, 7, 4097, 65536, 90001, 100000, 150000, 199999, 200000, 234567, 300003, 390000, 450000, 700000, 0]
    jobs = [(tier, limit) for limit in stops for tier in ("--tier=vm", "--tier=native", "--tier-check")]
    with ThreadPoolExecutor(4) as pool:
        found = dict(zip(jobs, pool.map(lambda job: ends(*job), jobs)))
    for limit in stops:
        for tier in ("--tier=native", "--tier-check"):
            assert found[tier, limit] == found["--tier=vm", limit], (limit, tier, found[tier, limit], found["--tier=vm", limit])
    codes = {found["--tier=vm", limit][0] for limit in stops}
    assert len(codes) == 2, codes  # Some limits stop the run and some do not.
    # The least limit that lets the design end, after a report and after a loop.
    for text in (COUNTING, COUNTING.replace('    $display("%0d", n);\n', "")):
        (work / "model.sv").write_text(text)
        low, high = 1, 1 << 24
        while low < high:
            middle = (low + high) // 2
            low, high = (low, middle) if ends("--tier=vm", middle)[0] == 0 else (middle + 1, high)
        for tier in ("--tier=native", "--tier-check"):
            for limit in (low - 1, low):
                assert ends(tier, limit) == ends("--tier=vm", limit), (tier, limit)

    def heed():
        # A job in the background of a shell starts with the signal ignored.
        signal.signal(signal.SIGINT, signal.SIG_DFL)

    endings = []
    for tier in ("--tier=vm", "--tier=native"):
        with subprocess.Popen([exe, tier, "--max-steps=0", "endless.sv"], cwd=work, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True, preexec_fn=heed) as running:
            try:
                assert running.stdout.readline() == "go\n"
                time.sleep(0.3)
                running.send_signal(signal.SIGINT)
                _, errors = running.communicate(timeout=60)
            finally:
                running.kill()
        endings.append((running.returncode, [line for line in errors.splitlines() if "args:" not in line]))
    assert endings[0] == endings[1], endings
    print(f"limits: {len(stops)} limits and a signal")


VALUE_AT_HEAD = """module top;
  int n = 0;
  initial begin
    $display("go");
    forever begin n = (n > 5 ? n + 9 : 17) ^ 3; if (n > 1000) break; end
    $display("%0d", n);
    #1 for (int i = 0; i < 9; i++) n += i;
  end
endmodule
"""
ONE_CONTINUATION = """module top;
  int n = 1;
  always begin
    if (n[0]) #1; else if (n[1]) #2; else n ^= 5;
    for (int i = 0; i < 9; i++) n = n * 3 ^ i;
    $display("%0d %0t", n, $time);
    if ($time > 40) $finish;
  end
endmodule
"""
REPORTED = {
    # name: the body, whether generated code runs a part, and the blocks that the VM keeps, by their reasons.
    "all generated": ("for (int i = 0; i < 9; i++) n += i;", True, []),
    "once before a report": ("n = 1; n = n * 3; n ^= 5; $display(\"%0d\", n);", False, []),
    "much once before a report": ("if (n == 0) begin " + "n = n * 3 ^ 5; " * 9 + "end $display(\"%0d\", n);", False, []),
    "loop before a report": ("for (int i = 0; i < 9; i++) n += i; $display(\"%0d\", n);", True, ["instruction syscall"]),
    "report in each round": ("for (int i = 0; i < 9; i++) $display(\"%0d\", i);", False, []),
    "real local": ("begin automatic real r = 0; for (int i = 0; i < 9; i++) r += 1; for (int i = 0; i < 9; i++) n += i; n += int'(r); end",
                   True, ["instruction"]),
    "after a task that waits": ("for (int i = 0; i < 9; i++) begin t(); n = (n * 5 ^ (n >> 3)) + i * i - (n & 7); end", True, ["wait call.task"]),
    "wait on an event": ("-> e; for (int i = 0; i < 9; i++) n += i; @(e); n++;", True, ["wait wait.named"]),
}


def report(exe, work):
    for name, (body, generated, reasons) in REPORTED.items():
        place = work / name.replace(" ", "_")
        place.mkdir()
        (place / "model.sv").write_text(f"module top; int n = 0; event e; task automatic t; #1; endtask initial begin {body} end endmodule\n")
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            row = next(row for row in rows if row["name"] == "top.initial0")
            kept = {segment["reason"] for segment in row["vm_segments"]}
            assert (row["generation"] == "available") == generated and (row["native_calls"] > 0) == generated, (name, json.dumps(row))
            for reason in reasons:
                assert any(k.startswith(reason) for k in kept), (name, json.dumps(row))
            assert bool(kept) == bool(reasons), (name, json.dumps(row))
    # Two waits that go on at one block, which the front end does not write.
    (work / "waits.sv").write_text(ONE_CONTINUATION)
    saved = subprocess.run([exe, "--dump-sir=1", "waits.sv"], cwd=work, capture_output=True, text=True, check=True).stdout
    target = r"(block\{id=\d+;count=0;\})\]"
    one, other = re.finditer(r"op=wait\.delay;.*?," + target, saved)
    jump = re.compile(r"op=br;.*?\[" + target).search(saved, saved.index("op=xor;"))
    # The third branch goes on where the first wait did.
    for place, block in sorted(((one, other[1]), (jump, one[1])), key=lambda item: -item[0].start(1)):
        saved = saved[:place.start(1)] + block + saved[place.end(1):]
    (work / "waits.sir").write_text(saved)
    for state in (4, 2):
        _, rows = tiers(exe, work, "--load-sir=waits.sir", state)
        row = next(row for row in rows if row["name"] == "top.always0")
        assert row["native_calls"] and "shared continuation" in {s["reason"] for s in row["vm_segments"]}, json.dumps(row)
    # A loop whose head takes a value: n itself, except in the first round.
    (work / "value.sv").write_text(VALUE_AT_HEAD)
    saved = subprocess.run([exe, "--dump-sir=1", "value.sv"], cwd=work, capture_output=True, text=True, check=True).stdout
    start = saved.index('name="top.initial0"')
    before, body = saved[:start], saved[start:]
    integer = "type=type{kind=S2;width=32;detail=none;object=none;readOnlyRef=false;};"
    first = body.index("instr{op=load;" + integer + "result=0;")
    body = body[:first] + body[body.index("instr{", first + 1):]
    into, again = (m.start() for m in re.finditer(r"block\{id=1;count=0;\}", body))
    head = [m.start() for m in re.finditer(r"block\{params=\[\]", body)][1]
    for place, old, new in ((again, "count=0;}", "count=1;},temp{id=5;}"), (head, "[]", "[blockParam{temp=0;" + integer + "}]"),
                            (into, "count=0;}", "count=1;},const{id=1;}")):
        body = body[:place] + body[place:].replace(old, new, 1)
    (work / "value.sir").write_text(before + body)
    for state in (4, 2):
        _, rows = tiers(exe, work, "--load-sir=value.sir", state)
        row = next(row for row in rows if row["name"] == "top.initial0")
        assert row["native_calls"] and "loop value" in {s["reason"] for s in row["vm_segments"]}, json.dumps(row)
    # Generated code gives the control back after a round with a long function.
    (work / "long.sv").write_text(COUNTING.replace("60000", "6"))
    _, rows = tiers(exe, work, "long.sv", 4)
    calls = next(row for row in rows if row["name"] == "top.initial0")["native_calls"]
    assert calls >= 40, calls
    # The steps of generated code are not instructions of the VM.
    done = subprocess.run([exe, "--tier=native", "--stats=json", "long.sv"], cwd=work, capture_output=True, text=True, check=True)
    count = int(re.search(r'"vm.instrs": (\d+)', done.stdout + done.stderr)[1])
    assert count < 1000, count
    print(f"report: {len(REPORTED) + 3} bodies")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--group", choices=("matrix", "random", "limits", "report"), required=True)
    parser.add_argument("--first", type=int, default=0)
    parser.add_argument("--count", type=int, default=10)
    args = parser.parse_args()
    exe = str(Path(args.kirimasim).resolve())
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        if args.group == "random":
            randoms(exe, work, range(args.first, args.first + args.count))
        else:
            {"matrix": matrix, "limits": limits, "report": report}[args.group](exe, work)


if __name__ == "__main__":
    main()
