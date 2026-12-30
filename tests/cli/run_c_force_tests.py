#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Forces that C code makes of nets that ports connect (SCHEDULER_SPEC.md 14.4;
SIR_SPEC.md 3.5; CLI.md 2.3, --public).

The designs are those of tools/gen_forced_port_matrix.py, whose expected output
says on which nets a force shows. Here uvm_hdl_force and uvm_hdl_release take
the place of the statements.

- With --public for the nets that a design forces, the output is the same as
  with the statements, and there is no warning.
- Without it, a force may show on the net before a port too. Then, and only
  then, the run warns: a design that prints something else has warned.

--public='*' itself changes nothing else: every design of tests/suite with a
port prints the same with it and without it, but for the warning about a uwire
at a port whose nets are not one (23.3.3.6)."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import sys
import tempfile

import run_vpi_path_delay_option_tests as option
from run_vpi_path_delay_option_tests import ROOT, bounded_run, comparison_stderr

IMPORTS = '''import "DPI-C" context function int uvm_hdl_force(string path, logic [1023:0] value);
import "DPI-C" context function int uvm_hdl_deposit(string path, logic [1023:0] value);
import "DPI-C" context function int uvm_hdl_release(string path);
function automatic void called(int done);
  if (done != 1) $display("a call failed");
endfunction
'''
WARNING = 'kirimasim: warning: what C code writes to the net {} also shows on the net before its ' \
    'port; compile with --public={} to keep the two apart'
# Nothing to warn of: ports that carry values both ways, which are one net that
# a force overrides under every name, and a force of an output's own net alone,
# which shows on all that is after it.
QUIET = ('inout', 'driven_input', 'two_outputs_in')


def by_calls(text):
    """The design with calls for its statements, and the nets that they name."""
    nets = set()

    def path(name):
        name = name.strip().removeprefix('top.')
        name = 'b.i' + name[3:] if name.startswith('v.i') else name  # The virtual interface.
        nets.add('top.' + re.sub(r'(\[[^\]]*\]|\.hi|\.lo)+$', '', name))
        return 'top.' + name

    def bits(name):
        """The names that stand for it: --uvm-dpi finds the bits of a net, and
        neither a part-select nor a member of a packed structure."""
        name = path(name)
        if part := re.fullmatch(r'(.+)\[(\d+):(\d+)\]', name):
            return [f'{part[1]}[{i}]' for i in range(int(part[3]), int(part[2]) + 1)]
        if member := re.fullmatch(r'(.+)\.(hi|lo)', name):  # Of two bits each.
            low = 2 if member[2] == 'hi' else 0
            return [f'{member[1]}[{low}]', f'{member[1]}[{low + 1}]']
        return [name]

    def force(statement):
        names, value = bits(statement[1]), statement[2]
        if len(names) == 1:
            return f'called(uvm_hdl_force("{names[0]}", {value}));'
        return 'begin ' + ' '.join(f'called(uvm_hdl_force("{name}", 1\'(({value}) >> {i})));'
                                   for i, name in enumerate(names)) + ' end'

    def release(statement):
        return 'begin ' + ' '.join(f'called(uvm_hdl_release("{name}"));'
                                   for name in bits(statement[1])) + ' end'

    text = re.sub(r'\bforce ([^=;]+) = ([^;]+);', force, text)
    text = re.sub(r'\brelease ([^;]+);', release, text)
    return IMPORTS + text, sorted(nets)


def warnings(stderr):
    return [line for line in stderr.splitlines() if 'warning: what C code writes' in line]


class Runner:
    def __init__(self, exe, work):
        self.exe, self.work = exe, work

    def __call__(self, *arguments, code=0):
        done = bounded_run.run([self.exe, *arguments], cwd=self.work, timeout=120)
        assert done.returncode == code, (arguments, done.returncode, done.stderr[-800:])
        return done


def check_design(run, file):
    text, nets = by_calls(file.read_text())
    want = file.with_suffix('.expected').read_text()
    (run.work / 't.sv').write_text(text)
    options = ['--uvm-dpi', '--top=top', 't.sv']
    public = ['--public=' + net for net in nets]
    for extra in (['--tier=vm'], ['--tier=native'], ['--tier=vm', '--vpi-delays']):
        done = run(*extra, *public, *options)
        assert done.stdout == want, (file.name, extra, done.stdout, want)
        assert not warnings(done.stderr), (file.name, done.stderr)
    saved = run('--dump-sir=1', *public, *options)
    (run.work / 't.sir').write_text(saved.stdout)
    assert run('--uvm-dpi', '--load-sir=t.sir').stdout == want, file.name

    done = run('--tier=vm', *options)
    told = warnings(done.stderr)
    shape = file.stem.removeprefix('forced_ports_')
    assert bool(told) == (not shape.startswith(QUIET)), (file.name, told)
    assert told or done.stdout == want, (file.name, done.stdout, want)
    for line in told:
        assert any(line == WARNING.format(net, net) for net in nets), (line, nets)
    assert len(told) == len(set(told)), told
    # The saved design has what the warning is from.
    saved = run('--dump-sir=1', *options)
    (run.work / 't.sir').write_text(saved.stdout)
    again = run('--tier=native', '--uvm-dpi', '--load-sir=t.sir')
    assert (again.stdout, warnings(again.stderr)) == (done.stdout, told), file.name


# A deposit shows as a force does, until the driver changes (38.34), and the
# first write to a net is the one that is told of. The names of members and of
# parts stand for the nets of their own ports.
WRITES = '''
typedef struct { logic [3:0] a, b; } pair_t;
module taker(input wire pair_t s);
endmodule
module leaf(input wire [3:0] i, output wire [3:0] o);
  assign o = ~i;
endmodule
module top;
  logic [3:0] d = 4'h6;
  wire [3:0] w, y;
  wire pair_t s;
  assign s = '{d, 4'h5};
  taker t(.s(s));
  wire [7:0] z;
  assign w = d;
  leaf l(.i(w), .o(y));
  leaf h(.i(4'h1), .o(z[7:4]));
  leaf k(.i(4'h2), .o(z[3:0]));
  initial begin
    #1 $display("%h %h %h %h", w, l.i, y, z);
    called(uvm_hdl_deposit("top.l.i", 4'h9));
    called(uvm_hdl_deposit("top.l.i", 4'h8));
    called(uvm_hdl_force("top.w", 4'h3));
    #1 $display("%h %h %h %h", w, l.i, y, z);
    called(uvm_hdl_release("top.w"));
    d = 4'h7;
    called(uvm_hdl_force("top.y", 4'h0));
    called(uvm_hdl_force("top.z", 8'h5a));
    called(uvm_hdl_force("top.l.o", 4'hf));
    #1 $display("%h %h %h %h %h", w, l.i, y, l.o, z);
    called(uvm_hdl_force("top.t.s.a", 4'h2));
    called(uvm_hdl_force("top.t.s.b", 4'h3));
    #1 $display("%h%h %h%h", s.a, s.b, t.s.a, t.s.b);
  end
endmodule
'''


# A port of a part of a net joins it when the port has a pull of its own: a
# force of the net inside shows on the part, and one of the net outside on the
# output inside.
PARTS = '''
module pulled(input tri0 [3:0] i);
endmodule
module raised(output tri1 [3:0] o);
  assign o[3:1] = 3'b010;
endmodule
module top;
  wire [7:0] a, b;
  assign a[6:0] = 7'h33;
  pulled p(a[7:4]);
  raised w(b[3:0]);
  initial begin
    #1 called(uvm_hdl_force("top.a", 8'h11));
    called(uvm_hdl_force("top.w.o", 4'h2));
    #1 $display("%h %h %h %h", a, p.i, w.o, b[3:0]);
    called(uvm_hdl_release("top.a"));
    called(uvm_hdl_release("top.w.o"));
    called(uvm_hdl_force("top.p.i", 4'hf));
    called(uvm_hdl_force("top.b", 8'h00));
    #1 $display("%h %h", p.i, b);
  end
endmodule
'''


def check_writes(run):
    (run.work / 't.sv').write_text(IMPORTS + WRITES)
    for tier in ('vm', 'native'):
        done = run('--uvm-dpi', '--tier=' + tier, '--public=top.l.i', '--public=top.y',
                   '--public=top.t.s.b', 't.sv')
        assert done.stdout == '6 6 9 ed\n3 3 c ed\n7 7 0 f 5a\n75 23\n', done.stdout
        assert not warnings(done.stderr), done.stderr
    done = run('--uvm-dpi', 't.sv')
    assert warnings(done.stderr) == [WARNING.format(n, n) for n in ('top.l.i', 'top.y', 'top.t.s.a',
                                                                       'top.t.s.b')], done.stderr
    (run.work / 't.sv').write_text(IMPORTS + PARTS)
    done = run('--uvm-dpi', 't.sv')
    assert done.stdout == '11 1 2 2\nf 00\n', done.stdout
    assert warnings(done.stderr) == [WARNING.format(n, n) for n in ('top.p.i', 'top.b')], done.stderr


def check_release_first(run):
    # A release on its own writes nothing. The warnings follow the order
    # of the first actual writes, even after a release of the same net.
    (run.work / 't.sv').write_text(IMPORTS + '''
module leaf(input wire a, b);
endmodule
module top;
  wire x = 0, y = 1;
  leaf l(x, y);
  initial begin
    #1 called(uvm_hdl_release("top.l.a"));
    #1 $display("%b%b %b%b", x, y, l.a, l.b);
    called(uvm_hdl_force("top.l.b", 0));
    called(uvm_hdl_force("top.l.a", 1));
    #1 $display("%b%b %b%b", x, y, l.a, l.b);
  end
endmodule
''')
    for tier in ('vm', 'native'):
        done = run('--uvm-dpi', '--tier=' + tier, 't.sv')
        assert done.stdout == '01 01\n10 10\n', done.stdout
        assert warnings(done.stderr) == [WARNING.format(n, n) for n in ('top.l.b', 'top.l.a')], done.stderr


def check_cell_output(run):
    # A port with a module path stays collapsed even with --public,
    # so the warning suggesting that option does not apply.
    warning = WARNING.format('top.w', 'top.w')
    for path, told in [('', [warning]), ('specify (d => p) = 1; endspecify', [])]:
        (run.work / 't.sv').write_text(IMPORTS + f'''
module leaf(input wire d, output wire p);
  buf (p, d);
  {path}
endmodule
module top;
  logic d = 0;
  wire w;
  leaf u(d, w);
  initial begin
    #3 called(uvm_hdl_force("top.w", 1));
    #3 $display("%b%b", w, u.p);
    called(uvm_hdl_release("top.w"));
    #3 $display("%b%b", w, u.p);
  end
endmodule
''')
        for tier in ('vm', 'native'):
            for extra in ([], ['--public=top.w']):
                done = run('--uvm-dpi', '--tier=' + tier, *extra, 't.sv')
                want = '10\n00\n' if extra and not path else '11\n00\n'
                assert done.stdout == want, (path, extra, done.stdout)
                assert warnings(done.stderr) == ([] if extra else told), done.stderr


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--only', default='', help='the designs whose name has this text')
    parser.add_argument('--forces-only', action='store_true', help='leave out --public=* alone')
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    jobs = [(file.stem, lambda run, file=file: check_design(run, file))
            for file in sorted((ROOT / 'tests/suite/ports').glob('forced_ports_*.sv'))]
    assert len(jobs) > 60, len(jobs)
    jobs.append(('writes', check_writes))
    jobs.append(('release_first', check_release_first))
    jobs.append(('cell_output', check_cell_output))

    def same(run, file, options, tier):
        ran = []
        for extra in ([], ['--public=*']):
            work = run.work / ('with' if extra else 'without')
            work.mkdir()
            done = bounded_run.run([exe, '--tier=' + tier, *extra, *options], cwd=work, timeout=120)
            stderr = comparison_stderr(done.stderr).replace(str(work), '')
            lines = [line for line in stderr.splitlines() if '[kirima-uwire-not-merged]' not in line]
            ran.append((done.returncode, done.stdout, lines))
        assert ran[0] == ran[1], (file.name, tier, ran)

    if not args.forces_only:
        rows = [(file, options, 'vm') for file, options in option.designs()]
        rows += [(file, options, 'native') for file, options, _ in rows[::option.FEW]]
        jobs += [(file.stem, lambda run, row=row: same(run, *row)) for row in rows for file in row[:1]]
    jobs = [job for job in jobs if args.only in job[0]]

    def one(job):
        with tempfile.TemporaryDirectory(prefix='c forces ') as folder:
            try:
                job[1](Runner(exe, Path(folder)))
            except AssertionError as error:
                return f'{job[0]}: {str(error)[:1500]}'
        return None

    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [line for line in pool.map(one, jobs) if line]
    print('\n'.join(failures))
    print(f'{len(jobs)} jobs, {len(failures)} failed')
    return int(bool(failures) or not jobs)


if __name__ == '__main__':
    sys.exit(main())
