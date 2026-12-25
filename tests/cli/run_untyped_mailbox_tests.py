#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Mailboxes without a type parameter (IEEE 1800-2023 15.4, 15.4.9).

Such a mailbox takes messages of any type. `get`, `peek` and their `try_`
forms give a message only to a variable of an equivalent type (6.22.2). The
script makes sequences of calls with messages of many types and compares what
they print with a model, a list of types and values, on the VM and with native
execution, also with a collection at every safe point. Designs of their own
look at mismatches, null, waits and classes that extend a mailbox."""

import argparse
import random
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

DECLARATIONS = '''  typedef enum { RED, GREEN, BLUE } color_t;
  typedef struct packed { logic [3:0] a; bit b; } packed_t;
  class item; int id; function new(int i); id = i; endfunction endclass
  class special extends item; function new(int i); super.new(i); endfunction endclass
  item i0 = new(0), i1 = new(1);
  special s0 = new(5);
'''
# The number of the class of equivalent types, the type, the values as they
# are written and as `show` prints them.
KINDS = [
    (0, 'int', ('-7', '12', "'h7fffffff"), ('-7', '12', '2147483647')),
    (0, 'bit signed [31:0]', ('3', '-1'), ('3', '-1')),
    (1, 'integer', ('-7', "'x"), ('-7', 'x')),
    (2, 'byte', ('-3', '100'), ('-3', '100')),
    (3, 'byte unsigned', ('200', '0'), ('200', '0')),
    (3, 'bit [7:0]', ('8\'d9', '8\'hff'), ('9', '255')),
    (3, 'bit [0:7]', ('8\'d1',), ('1',)),
    (4, 'logic [128:0]', ('129\'d1 << 128', "'z"), (str(1 << 128), 'z')),
    (5, 'string', ('"abc"', '""', '"x y"'), ('abc', '', 'x y')),
    (6, 'real', ('1.5', '-0.25'), ('1.5', '-0.25')),
    (7, 'color_t', ('GREEN', 'BLUE'), ('1', '2')),
    (9, 'packed_t', ("5'b01x_11", "5'b0"), ('X', '0')),
    (9, 'logic [4:0]', ("5'd17", "5'bz"), ('17', 'z')),
    (10, 'item', ('i0', 'i1', 'null'), ('0', '1', 'null')),
    (11, 'special', ('s0', 'null'), ('5', 'null')),
]
SHOW = {'string': '%s', 'real': '%0g'}


def shown(kind, name):
    if kind[1] in ('item', 'special'):
        return f'({name} == null ? "null" : $sformatf("%0d", {name}.id))'
    return f'$sformatf("{SHOW.get(kind[1], "%0d")}", {name})'


def sequence(seed):
    rng = random.Random(seed)
    bound = rng.choice([0, 0, 2, 3])
    kinds = rng.sample(range(len(KINDS)), rng.randint(2, 6))
    held, body, expected = [], [], []
    for k in kinds:
        body.append(f'    {KINDS[k][1]} v{k};')
    current = {k: 0 for k in kinds}
    for k in kinds:
        at = rng.randrange(len(KINDS[k][2]))
        body.append(f'    v{k} = {KINDS[k][2][at]};')
        current[k] = at
    values = {k: KINDS[k][3][current[k]] for k in kinds}
    for _ in range(60):
        k = rng.choice(kinds)
        kind = KINDS[k]
        what = rng.choice(['put', 'put', 'try_put', 'get', 'peek', 'try_get', 'try_peek', 'num'])
        full = bound and len(held) >= bound
        if what == 'num':
            body.append('    $display("num %0d", mb.num());')
            expected.append(f'num {len(held)}')
        elif what in ('put', 'try_put'):
            at = rng.randrange(len(kind[2]))
            body.append(f'    v{k} = {kind[2][at]};')
            values[k] = kind[3][at]
            # A null in a variable has the type of the variable.
            if what == 'put':
                if full:
                    continue
                body.append(f'    mb.put(v{k});')
            else:
                body.append(f'    $display("try_put %0d", mb.try_put(v{k}));')
                expected.append(f'try_put {0 if full else 1}')
            if not full:
                held.append((kind[0], values[k]))
        else:
            tries, takes = what.startswith('try'), what.endswith('get')
            fits = bool(held) and held[0][0] == kind[0]
            if not tries and not fits:
                continue
            if fits:
                values[k] = held[0][1]
                if takes:
                    held.pop(0)
            call = f'mb.{what}(v{k})'
            answer = 1 if fits else -1 if held else 0
            if tries:
                body.append(f'    begin automatic int r = {call}; '
                            f'$display("{what} %0d %s", r, {shown(kind, f"v{k}")}); end')
                expected.append(f'{what} {answer} {values[k]}'.rstrip())
            else:
                body.append(f'    {call};')
                body.append(f'    $display("{what} %s", {shown(kind, f"v{k}")});')
                expected.append(f'{what} {values[k]}'.rstrip())
    size = f'({bound})' if bound else ''
    return ('module top;\n' + DECLARATIONS + f'  mailbox mb = new{size};\n  initial begin\n' +
            '\n'.join(body) +
            '\n  end\nendmodule\n'), expected


MISMATCH = "the type of the message is not equivalent to '"
# Text, lines printed, exit code and what standard error says.
ALONE = {
    'get of another type': ('''module top;
  mailbox mb = new;
  int n = 4;
  string s = "kept";
  initial begin
    mb.put(n);
    mb.get(s);
    $display("never");
  end
endmodule
''', [], 2, MISMATCH + "string'"),
    'peek of another type': ('''module top;
  mailbox mb = new;
  int n;
  initial begin mb.put(8'd1); $display("%0d", mb.num()); mb.peek(n); $display("never"); end
endmodule
''', ['1'], 2, MISMATCH + "int'"),
    'an object of a derived class': ('''module top;
  class item; endclass
  class special extends item; endclass
  mailbox mb = new;
  item i; special s = new;
  initial begin
    mb.put(s);
    $display("%0d %0d", mb.try_get(i), i == null);
    $display("%0d %0d", mb.try_get(s), mb.num());
    i = s;
    mb.put(i);
    $display("%0d %0d", mb.try_get(s), mb.try_get(i));
  end
endmodule
''', ['-1 1', '1 0', '-1 1'], 0, ''),
    'null': ('''module top;
  class item; int n = 3; endclass
  interface class face; endclass
  mailbox mb = new;
  item i = new; int n = 9, r; face f;
  initial begin
    mb.put(null); mb.put(i); mb.put(null); mb.put(f); mb.put(null);
    r = mb.try_get(n); $display("%0d %0d", r, n);
    mb.get(i); $display("%0d", i == null);
    mb.get(i); $display("%0d", i.n);
    mb.peek(f); $display("%0d", f == null);
    mb.get(i); $display("%0d", i == null);
    r = mb.try_get(i); $display("%0d", r);
    mb.get(f); $display("%0d", f == null);
    mb.get(f); $display("%0d %0d", f == null, mb.num());
  end
endmodule
''', ['-1 9', '1', '3', '1', '1', '-1', '1', '1 0'], 0, ''),
    'processes that wait': ('''module top;
  mailbox mb = new(1);
  initial begin
    string s; int n; real r;
    #1 mb.get(n); $display("%0t get %0d", $time, n);
    #1 mb.peek(s); $display("%0t peek %s", $time, s);
    mb.get(s); $display("%0t get %s", $time, s);
    mb.get(r); $display("%0t get %0g", $time, r);
  end
  initial begin
    automatic string s = "text";
    mb.put(5); $display("%0t put", $time);
    mb.put(s); $display("%0t put", $time);
    s = "later";
    #4 mb.put(0.5); $display("%0t put", $time);
  end
endmodule
''', ['0 put', '1 get 5', '1 put', '2 peek text', '2 get text', '5 put', '5 get 0.5'], 0, ''),
    'arguments, properties and a class that extends it': ('''module top;
  class queue_of_any extends mailbox;
    int puts;
    function new(int bound = 0); super.new(bound); endfunction
    task add(int n); puts++; put(n); endtask
    function int left(); return this.num() + super.num() - num(); endfunction
  endclass
  class user;
    mailbox mb;
    function new(mailbox given); mb = given; endfunction
    task run(output string s); mb.get(s); endtask
  endclass
  queue_of_any q = new(2);
  mailbox all[2], none;
  user u;
  string s; int n[2];
  function automatic int fill(mailbox to); return to.try_put("ab") + to.try_put(1.0); endfunction
  initial begin
    q.add(3); q.add(4);
    $display("%0d %0d", q.try_put(5), q.puts);
    $display("%0d", q.left());
    foreach (n[k]) q.get(n[k]);
    $display("%p %0d", n, q.num());
    foreach (all[k]) all[k] = new(k);
    $display("%0d %0d", fill(all[0]), fill(all[1]));
    begin bit [15:0] text; all[1].get(text); $display("%s", text); end
    u = new(all[1]);
    s = "through";
    all[1].put(s); s = "";
    u.run(s); $display("%s", s);
    none.put(1);
  end
endmodule
''', ['0 2', '2', "'{3, 4} 0", '2 1', 'ab', 'through'], 2, 'null'),
    'classes that extend a semaphore and a mailbox of one type': ('''module top;
  class turns extends semaphore;
    int taken;
    function new(int keys); super.new(keys + 1); endfunction
    task take(); get(); this.taken++; endtask
    function int free(); int n; while (try_get()) n++; super.put(n); return n; endfunction
  endclass
  class ints extends mailbox #(int);
    int total;
    function new(); super.new(2); endfunction
    task add(int n); this.put(n); total += n; endtask
    task next(output int n); get(n); endtask
    function int first(); int n; return try_peek(n) ? n : -1; endfunction
  endclass
  class more extends ints; function int both(); return num() + first(); endfunction endclass
  class plain extends mailbox #(string); endclass
  turns t = new(2);
  more m = new;
  plain p = new;
  initial begin
    int n; string s;
    t.take(); t.take(); $display("%0d %0d", t.taken, t.free());
    m.add(5); m.add(6); $display("%0d %0d %0d", m.try_put(7), m.total, m.both());
    fork m.add(8); join_none
    #1 m.next(n); $display("%0d", n);
    #1 $display("%0d %0d", m.num(), m.total);
    p.put("text"); p.get(s); $display("%s", s);
  end
endmodule
''', ['2 1', '0 11 7', '5', '2 19', 'text'], 0, ''),
    'evaluated once, before the wait': ('''module top;
  mailbox mb = new(1);
  int calls, a[5];
  function int next(); return calls++; endfunction
  function int message(); return 10 + next(); endfunction
  initial begin
    mb.put(message());
    fork mb.put(message()); join_none
    #1 $display("%0d", calls);
    mb.get(a[next()]);
    #1 mb.get(a[next()]);
    $display("%p %0d", a, calls);
  end
endmodule
''', ['2', "'{0, 0, 10, 11, 0} 4"], 0, ''),
}


def run(args, text, expected, code, message, what):
    for options in (['--tier=vm'], ['--tier=auto'], ['--tier=vm', '--collect=every-safe-point']):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'top.sv'
            path.write_text(text)
            done = subprocess.run([args.kirimasim, *options, path], capture_output=True, text=True,
                                  timeout=120)
        printed = [line.rstrip() for line in done.stdout.splitlines()]
        if done.returncode != code or printed != expected or message not in done.stderr:
            bad = [k for k, (x, y) in enumerate(zip(printed, expected)) if x != y][:3]
            return (f'{what}, {" ".join(options)}: exit {done.returncode}, '
                    f'{[(printed[k], expected[k]) for k in bad] or (printed[-3:], expected[-3:])}; '
                    f'{done.stderr[-400:]}')
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--seeds', type=int, default=40)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--print', type=int, metavar='SEED')
    args = parser.parse_args()
    if args.print is not None:
        print(sequence(args.print)[0])
        return 0
    cases = [(*sequence(seed), 0, '', f'seed {seed}') for seed in range(args.seeds)]
    cases += [(*case, name) for name, case in ALONE.items()]
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda case: run(args, *case), cases) if f]
    for failure in failures:
        print(failure, file=sys.stderr)
    print(f'untyped mailboxes: {len(cases) - len(failures)}/{len(cases)} designs')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
