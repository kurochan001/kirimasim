#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Exercise CLI 2.8 across both tiers, including replay and interrupted writes."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import signal
import subprocess
import tempfile
import time


def matrix(exe, root):
    source = root / "top.sv"
    path = root / "result.json"
    flag = "--result=result.json"

    def run(*args, code=0):
        p = subprocess.run([exe, *args], cwd=root, capture_output=True, text=True, timeout=30)
        assert p.returncode == code, (args, p.returncode, p.stdout, p.stderr)
        return p

    def read(args, code):
        text = path.read_text()
        data = json.loads(text)
        if data["stage"] == "simulation":
            places = data["error_places"]
            if places:
                assert places[0] == dict(data["first_error"], count=places[0]["count"]), data
            else:
                assert data["reports"]["error"] == data["reports"]["fatal"] == 0, data
        else:
            assert "error_places" not in data and "error_reports_omitted" not in data, data
        assert data["schema"] == "kirimasim.result/1" and data["exit_code"] == code, data
        assert data["args"] == list(args) and data["tool"]["name"] == "kirimasim", data
        assert all(data["tool"][key] for key in ("version", "commit", "slang")), data
        assert data["files"]["coverage"] == []
        assert all(data["timing"][key] >= 0 for key in ("cpu_s", "wall_s"))
        # The same form whatever C++ the simulator is built as.
        assert re.search(r'"timing":\{"wall_s":\d+\.\d{6},"cpu_s":\d+\.\d{6}\}\}\n$', text), text
        assert not (root / "result.json.tmp").exists()
        return data

    def result(*args, code=0):
        path.unlink(missing_ok=True)
        args = (flag, *args)
        p = run(*args, code=code)
        return read(args, code), p

    def design(body):
        source.write_text("`timescale 1ns/1ps\nmodule top;\n" + body + "\nendmodule\n")

    def pair(*args, code=0, compare=True):
        rows = []
        for tier in ("vm", "native"):
            d, p = result("--tier=" + tier, "--cache-dir=cache", *args, code=code)
            del d["args"], d["timing"]
            rows.append((d, p.stdout))
        if compare:
            assert rows[0] == rows[1], rows
        return rows

    def check_sim(rows, reason, kind=None):
        for d, _ in rows:
            assert d["stage"] == "simulation" and d["end"]["reason"] == reason, d
            assert d["end"]["time"]["steps"].isdigit() and d["end"]["time"]["precision"] == "1ps", d
            assert d.get("first_error", {}).get("kind") == kind, d

    # One statement can report different values in different instances.
    # On one line the column distinguishes the two statements.
    source.write_text("""`timescale 1ns/1ps
module unit #(parameter N=0);
  initial begin
    #(N+1);
    repeat (3) begin $error("sample %0d", $time); #4; end
  end
endmodule
module top;
  unit #(0) a();
  unit #(1) b();
  initial begin
    #3 $warning("warning");
    #1 assert(0) else $display("handled");
    #1 assert(0);
    #1 $error("first"); $error("second");
    #10 $fatal(1,"end");
  end
endmodule
""")
    saved = root / "places.sir"
    saved.write_text(run("--dump-sir=1", "top.sv").stdout)
    for model in ("top.sv", "--load-sir=places.sir"):
        data, _ = pair(model, code=1)[0]
        places = data["error_places"]
        assert data["reports"] == dict(info=0, warning=1, error=9, fatal=1, assertion_failures=1)
        assert "error_reports_omitted" not in data
        assert all(p["file"] == "top.sv" for p in places), places
        assert [(p["kind"], p["line"], p["scope"], p["count"], p["message"], p["time"]["steps"])
                for p in places] == [
            ("error", 5, "top.a", 3, "sample 1", "1000"),
            ("error", 5, "top.b", 3, "sample 2", "2000"),
            ("error", 14, "top", 1, "Assertion failed", "5000"),
            ("error", 15, "top", 1, "first", "6000"),
            ("error", 15, "top", 1, "second", "6000"),
            ("fatal", 16, "top", 1, "end", "16000")], places
        assert places[3]["column"] < places[4]["column"], places

    # A second pass after filling the table must keep counting existing places.
    for size in (99, 100, 101, 103):
        design("initial repeat (2) begin\n" + '$error("same");\n' * size + "end")
        data, _ = pair("--fail-on-error", "top.sv", code=1)[0]
        places = data["error_places"]
        assert len(places) == min(100, size) and data["reports"]["error"] == size * 2
        assert all(p["count"] == 2 and p["line"] == 4 + i for i, p in enumerate(places))
        if size > 100:
            assert data["error_reports_omitted"] == (size - 100) * 2
        else:
            assert "error_reports_omitted" not in data

    # Include generated combinational logic even though the reporting tasks run in initial/final.
    logic = "bit a; bit b; always_comb b = !a;\n"
    design(logic + '''initial begin #1; $info("start"); $warning("warn");
    $error("Assertion failed"); assert (0); assume (0);
    assert (0) else $error("Assertion failed");
    assert #0 (0); assert final (0); #1; $finish(0); end
    final $display("final %b", b);''')
    for flags, code in [((), 0), (("--fail-on-error",), 1)]:
        rows = pair("--seed=7", *flags, "top.sv", code=code)
        check_sim(rows, "finish", "error")
        d, out = rows[0]
        assert out == "final 1\n" and d["seed"] == 7
        assert d["reports"] == dict(info=1, warning=1, error=6, fatal=0, assertion_failures=4), d
        first = d["first_error"]
        assert first["message"] == "Assertion failed" and first["file"] == "top.sv", first
        assert first["line"] > 1 and first["column"] > 0 and first["scope"] == "top", first
        assert first["time"]["steps"] == "1000" and d["end"]["time"]["steps"] == "2000", d

    checked, _ = result("--tier=native", "--tier-check", "--cache-dir=cache", "top.sv")
    assert checked["reports"] == d["reports"]
    # Replaying new SIR and reading an old file must preserve the difference between
    # unknown and zero, even when the source message is identical.
    canonical = run("--dump-sir=1", "top.sv").stdout
    assert "errorOrigin=Explicit;" in canonical and "errorOrigin=DefaultAssertion;" in canonical
    sir = root / "saved.sir"
    load = "--load-sir=saved.sir"
    sir.write_text(canonical)
    rows = pair(load)
    assert rows[0][0]["reports"]["assertion_failures"] == 4 and "diagnostics" not in rows[0][0]
    legacy = re.sub(r"errorOrigin=(Explicit|DefaultAssertion);", "", canonical)
    sir.write_text(legacy)
    assert run("--dump-sir=1", load).stdout == legacy
    rows = pair(load, "--fail-on-error", code=1)
    check_sim(rows, "finish", "error")
    assert rows[0][0]["reports"]["assertion_failures"] is None and rows[0][0]["reports"]["error"] == 6
    for invalid in (canonical.replace("errorOrigin=Explicit", "errorOrigin=Unknown", 1),
                    canonical.replace("op=ret;", "op=ret;errorOrigin=Explicit;", 1)):
        assert invalid != canonical
        sir.write_text(invalid)
        assert result(load, code=2)[0]["stage"] == "sir_load"
    design('initial if ($test$plusargs("bad")) $error("old");')
    canon = run("--dump-sir=1", "top.sv").stdout
    sir.write_text(canon.replace("errorOrigin=Explicit;", ""))
    assert pair(load)[0][0]["reports"]["assertion_failures"] == 0
    assert pair(load, "+bad")[0][0]["reports"]["assertion_failures"] is None

    for body, flags, code, reason, kind in [
        ('initial #2 $finish(0);', [], 0, 'finish', None),
        ('initial #2;', [], 0, 'quiescent', None),
        ('initial #2 $stop(0);', [], 0, 'stop', None),
        ('initial #2 $stop(0);', ['--stop=error'], 1, 'stop', 'runtime'),
        ('initial #2 $fatal(1, "fatal");', [], 1, 'fatal', 'fatal'),
        ('initial begin $error("first"); #2; $fatal(1, "second"); end', [], 1, 'fatal', 'error'),
        ('logic x; initial if (x) $finish;', ['--cond-x=error'], 2, 'error', 'runtime'),
        ('initial #100;', ['--max-time=2ns'], 4, 'time_limit', 'limit'),
        ('always #0;', ['--max-zero-delay=10'], 5, 'zero_time_limit', 'limit'),
        ('initial fork #1; #2; join', ['--max-procs=1'], 6, 'resource_limit', 'limit'),
    ]:
        design(logic + body)
        check_sim(pair(*flags, "top.sv", code=code), reason, kind)
    design('initial forever #1;')
    check_sim(pair("--max-wall-time=1", "top.sv", code=4, compare=False), "wall_time_limit", "limit")

    for tier in ('vm', 'native'):
        flags = ["--tier=" + tier, "--cache-dir=cache"]
        design(logic + 'initial #1;')
        for mode, stage in [('parse', 'elaboration'), ('--dump-sir=1', 'lowering')]:
            d, _ = result(*flags, mode, 'top.sv')
            assert d['stage'] == stage and 'end' not in d and 'reports' not in d, d
        for body, stage, kind in [("initial = ;", "elaboration", "input"),
                                  ("initial $save(\"f\");", "lowering", "unsupported")]:
            design(body)
            d, _ = result(*flags, 'top.sv', code=2)
            assert d['stage'] == stage and d['diagnostics']['errors'] > 0, d
            e = d['first_error']
            assert e['kind'] == kind and e['file'] == 'top.sv' and e['line'] and e['column'], e
        d, _ = result(*flags, '--vpi=missing.vpi', 'top.sv', code=2)
        assert d['stage'] == 'vpi_load' and 'diagnostics' not in d, d
        design(logic + 'initial begin $dumpfile("design.vcd"); $dumpvars; #2; end')
        d, _ = result(*flags, "top.sv")
        assert d["files"]["waveforms"] == ["design.vcd"] and (root / "design.vcd").stat().st_size
        d, _ = result(*flags, "--wave=cli.vcd", "top.sv")
        assert d["files"]["waveforms"] == ["cli.vcd"] and (root / "cli.vcd").stat().st_size

        # Wait until the handler has been installed and SV has actually started.
        design('int fd; initial begin fd = $fopen("ready", "w"); $fclose(fd); forever #1; end')
        ready = root / "ready"
        ready.unlink(missing_ok=True)
        path.unlink()
        args = [flag, *flags, '--max-steps=0', 'top.sv']
        with subprocess.Popen([exe, *args], cwd=root, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as child:
            try:
                deadline = time.monotonic() + 30
                while not ready.exists() and child.poll() is None and time.monotonic() < deadline:
                    time.sleep(.01)
                assert ready.exists() and not path.exists()
                child.send_signal(signal.SIGINT)
                _, stderr = child.communicate(timeout=20)
                assert child.returncode == 130, stderr
            finally:
                if child.poll() is None:
                    child.kill()
        assert read(args, 130)["end"]["reason"] == "interrupted"

    design(logic + 'initial $display("ran");')
    d, _ = result("--tier=native", "--cache-dir=fresh", "--cxx=./no-compiler", "top.sv", code=2)
    assert d["stage"] == d["first_error"]["kind"] == "native_build", d
    for flag_bad in ("--unknown", "--max-call-depth=bad"):
        d, p = result(flag_bad, "top.sv", code=2)
        assert d["stage"] == d["first_error"]["kind"] == "command_line" and not p.stdout
        path.unlink()
        run(flag_bad, flag, "top.sv", code=2)
        assert not path.exists()
    p = run("--result=missing/result", "top.sv", code=2)
    assert not p.stdout and "cannot write result file" in p.stderr
    p = run(flag, "--max-call-depth=18446744073709551615", "top.sv", code=2)
    assert json.loads(path.read_text())["first_error"]["kind"] == "command_line"
    assert not p.stdout
    # Another writer owns the temporary file. Neither its bytes nor the last
    # complete result may be overwritten by the failed attempt.
    path.write_text("previous result")
    temp = root / "result.json.tmp"
    temp.write_text("other writer")
    p = run(flag, "top.sv", code=2)
    assert p.stdout == "ran\n" and path.read_text() == "previous result"
    assert temp.read_text() == "other writer"
    temp.unlink()

    # Rename fails at the end; keep that directory and the run's original nonzero code.
    (root / "destination").mkdir()
    for body, code in [('initial $display("ran");', 2), ('initial $fatal(1, "bad");', 1)]:
        design(body)
        p = run("--result=destination", "top.sv", code=code)
        assert "cannot write result file destination" in p.stderr and not (root / "destination.tmp").exists()
        assert (root / "destination").is_dir()
    design('initial $finish(0);')
    bare = run("--stats=json", "top.sv")
    d, recorded = result("--stats=json", "top.sv")
    assert bare.stdout == recorded.stdout
    assert json.loads(recorded.stdout.splitlines()[-1])["sim.end_reason"] == d["end"]["reason"]
    one, _ = result('top.sv')
    two, _ = result('top.sv')
    del one['timing'], two['timing']
    assert one == two

    # CLI.md 2.8. The waveform path may later contain bytes from another
    # run. Hash the files independently, including any changes at FST close.
    digest = '--wave-digest=sha256'
    run(digest, 'top.sv', code=2)
    result(digest, digest, 'top.sv', code=2)
    empty, _ = result(digest, 'top.sv')
    assert empty['files']['waveforms_sha256'] == empty['files']['waveforms'] == []
    for tier in ('vm', 'native'):
        for ext in ('vcd', 'fst'):
            name = 'reused.' + ext
            dest = root / name
            wave = '--wave=' + name
            previous = None
            for delay in (3, 11):
                design(f'bit x; initial begin #{delay} x = 1; #1; end')
                doc, _ = result('--tier=' + tier, wave, digest, 'top.sv')
                current = hashlib.sha256(dest.read_bytes()).hexdigest()
                assert doc['files']['waveforms'] == [name], doc
                assert doc['files']['waveforms_sha256'] == [current], doc
                if previous:
                    assert previous['files']['waveforms_sha256'] != [current]
                previous = doc
            legacy, _ = result(wave, 'top.sv')
            assert legacy['files']['waveforms'] == [name]
            assert 'waveforms_sha256' not in legacy['files']

    # Cross several read buffers. A design-selected name and a saved SIR
    # use the same writer. A limit gives a published path without a digest.
    design('int i; initial begin $dumpfile("large.vcd"); $dumpvars; '
           'repeat (5000) begin #1; i++; end $dumpflush; end')
    saved = root / 'wave.sir'
    saved.write_text(run('--dump-sir=1', 'top.sv').stdout)
    doc, _ = result(digest, '--load-sir=wave.sir')
    raw = (root / 'large.vcd').read_bytes()
    assert len(raw) > 65536 and doc['files']['waveforms'] == ['large.vcd']
    assert doc['files']['waveforms_sha256'] == [hashlib.sha256(raw).hexdigest()]
    design('bit b; initial begin $dumpfile("short.vcd"); $dumplimit(1); $dumpvars; #1 b=1; end')
    limited, _ = result(digest, 'top.sv')
    assert limited['files']['waveforms'] == ['short.vcd']
    assert limited['files']['waveforms_sha256'] == [None]
    for target in ('missing/out.vcd', 'dir.vcd', 'link.vcd'):
        if target == 'dir.vcd':
            (root / target).mkdir()
        if target == 'link.vcd':
            (root / target).symlink_to('large.vcd')
        failed, _ = result(digest, '--wave=' + target, 'top.sv')
        assert failed['files']['waveforms'] == failed['files']['waveforms_sha256'] == []
    assert (root / 'large.vcd').read_bytes() == raw
    assert not list(root.glob('.kirimasim-wave-*'))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    binary = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        matrix(binary, Path(tmp))
    print("Result schema, exit policy, both tiers, saved SIR and atomic file checks passed")
