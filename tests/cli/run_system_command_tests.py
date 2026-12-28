#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""$system (IEEE 1800-2023 20.17.1; SYSTEM_TASKS.md 10.5).

A matrix of the ways to call it by the place of the call, on both tiers and
from saved SIR; the order of its output and that of the design; the files that
it reads; its value against the one that Python's os.system gives on this host;
and the runs without --allow-system, where nothing reaches the host.
"""

import argparse
import concurrent.futures
import os
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import bounded_run  # noqa: E402

ALLOW = '--allow-system'
# The command is `echo hi`. (declarations, statement)
CALLS = {
    'task': ('', '$system("echo hi");'),
    'function': ('int r;', 'r = $system("echo hi"); $display("r=%0d", r);'),
    'void_cast': ('', "void'($system(\"echo hi\"));"),
    'in_expression': ('', 'if ($system("echo hi") == 0) $display("ok");'),
    'string': ('string s = "echo";', '$system({s, " hi"});'),
    'formatted': ('', '$system($sformatf("echo %s", "hi"));'),
    'vector': ('logic [8*8-1:0] v = "echo hi";', '$system(v);'),
    'wide': ('longint w;', 'w = $system("echo hi"); $display("w=%0d", w);'),
}
PRINTED = {'function': 'r=0\n', 'in_expression': 'ok\n', 'wide': 'w=0\n'}
PLACES = {
    'initial': '{d}\n  initial begin $write("a\\n"); {s} $write("b\\n"); end',
    'task': '{d}\n  task automatic t; $write("a\\n"); {s} $write("b\\n"); endtask\n  initial t();',
    'function': '{d}\n  function automatic void f; $write("a\\n"); {s} $write("b\\n"); endfunction\n'
                '  initial f();',
    'method': '{d}\n  class c; task run; $write("a\\n"); {s} $write("b\\n"); endtask endclass\n'
              '  c o = new;\n  initial o.run();',
    'fork': '{d}\n  initial fork begin $write("a\\n"); {s} $write("b\\n"); end join',
    'final': '{d}\n  final begin $write("a\\n"); {s} $write("b\\n"); end',
    'clocked': '{d}\n  bit clk;\n  always @(posedge clk) begin $write("a\\n"); {s} $write("b\\n"); end\n'
               '  initial #1 clk = 1;',
}


def module(body):
    return f'module t;\n  {body}\nendmodule\n'


def call_cases():
    for call, (declared, statement) in CALLS.items():
        for place, text in PLACES.items():
            yield (f'{call} {place}', module(text.format(d=declared, s=statement)),
                   'a\nhi\n' + PRINTED.get(call, '') + 'b\n')


def status_cases():
    """The value is what C's system() gives, as Python's os.system does."""
    for command in ('true', 'false', 'exit 3', 'kill -9 $$', 'no_such_command_here 2>/dev/null'):
        yield (f'status {command}',
               module(f'initial $display("%0d", $system("{command}"));'), f'{os.system(command)}\n')
    # With no command, whether there is a shell: this test could not run without one.
    yield 'null', module('initial $display("%0d", $system() != 0);'), '1\n'
    yield 'null task', module('initial begin $system; $display("on"); end'), 'on\n'


# A file that is still open is written out before the command reads it.
FILE = module('''int f;
  initial begin
    f = $fopen("out.txt", "w");
    $fwrite(f, "one\\n");
    $system("cat out.txt");
    $fwrite(f, "two\\n");
    $system("cat out.txt");
    $fclose(f);
    $system("mv out.txt moved.txt");
    f = $fopen("out.txt", "r");
    $display("%0d", f);
    f = $fopen("moved.txt", "r");
    $display("%0d", f != 0);
  end''')
DENIED = 'module t;\n  int n = 1;\n  initial begin\n    $display("before");\n' \
    '    if (n == 1) $system("echo ran > ran.txt");\n    $display("after");\n  end\nendmodule\n'
MESSAGE = 't.sv:5: error: $system runs a command of the host; the run needs --allow-system [t @ 0'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    binary = str(args.kirimasim.resolve())

    def run(cwd, *command):
        return bounded_run.run([binary, *command], cwd=cwd, timeout=120)

    def output(work, *command):
        result = run(work, *command)
        if result.returncode != 0:
            raise AssertionError(f'exit {result.returncode}: {result.stderr[-300:]!r}')
        return result.stdout

    def check_run(case):
        name, source, expected = case
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            (work / 't.sv').write_text(source)
            for tier in ('vm', 'native'):
                printed = output(work, ALLOW, f'--tier={tier}', f'--cache-dir={work}/cache', 't.sv')
                if printed != expected:
                    return f'{name} ({tier}): {printed!r}, expected {expected!r}'
            (work / 't.sir').write_text(output(work, '--dump-sir=1', 't.sv'))
            printed = output(work, ALLOW, '--load-sir=t.sir')
            if printed != expected:
                return f'{name} (saved SIR): {printed!r}, expected {expected!r}'
        return None

    def check_denied():
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            (work / 't.sv').write_text(DENIED)
            (work / 't.sir').write_text(output(work, '--dump-sir=1', 't.sv'))
            for words in (['t.sv'], ['--tier=native', f'--cache-dir={work}/cache', 't.sv'],
                          ['--load-sir=t.sir']):
                result = run(work, *words)
                if (result.returncode, result.stdout) != (2, 'before\n') or MESSAGE not in result.stderr:
                    yield f'denied {words[0]}: exit {result.returncode}, {result.stdout!r}, ' \
                          f'{result.stderr[-300:]!r}'
                if (work / 'ran.txt').exists():
                    yield f'denied {words[0]}: the command ran'
            # A call that does not run needs no option.
            (work / 't.sv').write_text(DENIED.replace('int n = 1', 'int n = 2'))
            if output(work, 't.sv') != 'before\nafter\n':
                yield 'denied: a call that does not run stops the run'

    cases = [*call_cases(), *status_cases(),
             ('file', FILE, 'one\none\ntwo\n0\n1\n')]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(check_run, cases) if f]
    failures.extend(check_denied())
    for failure in failures:
        print('FAIL:', failure, file=sys.stderr)
    print(f'$system: {len(cases) + 1} cases, {len(failures)} failed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
