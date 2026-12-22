#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Check original dynamic-container runtime errors and explicit limits."""

import argparse
import re
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
import bounded_run  # noqa: E402


def class_receivers():
    """7.4, 7.5, 7.9, 7.10.2, 8.4: each fixed element owns its container."""
    for shape, dims, rows in [('ports', '[2]', 'items'), ('grid', '[4:3][0:1]', 'items[3]')]:
        for kind, suffix in [('queue', '[$]'), ('bounded', '[$:1]'),
                             ('dynamic', '[]'), ('associative', '[int]')]:
            selected = f'{rows}[next_port(p)]'
            target = f'{rows}[p]'
            other = f'bank.{rows}[0]'
            if kind == 'dynamic':
                seed = f'{other} = new[1]; {other}[0] = 42;'
                fill = f'{selected} = new[2]; this.{target}[0] = 7; this.{target}[1] = 9;'
                take = f'{target}[i]'
            elif kind == 'associative':
                seed = f'{other}[0] = 42;'
                fill = f'{selected}[10] = 7; this.{target}[11] = 9;'
                take = f'{target}[i+10]'
            else:
                seed = f'{other}.push_front(42);'
                fill = f'{selected}.push_back(7); this.{target}.push_back(9);'
                take = f'{target}.pop_front()'
            # Read through an independent handle expression before the pops.
            # A grid access that drops the first index would alias row 4.
            neighbour = 'bank.items[4][1]' if shape == 'grid' else other
            source = f"""// :issue: 227
class Storage;
  int items{dims}{suffix};
endclass
class Bank extends Storage;
  int calls;
  function int next_port(int p);
    ++calls;
    return p;
  endfunction
  function void fill(int p);
    {fill}
  endfunction
  function int take(int p, int i);
    return {take};
  endfunction
endclass
module top;
  Bank bank;
  int a, b, bad = 2;
  logic [1:0] unknown = 'x;
  initial begin
    bank = new;
    {seed}
    bank.fill(1);
    bank.{rows}[bad].delete();
    bank.{rows}[unknown].delete();
    $display("%0d %0d", {neighbour}.size(), bank.{rows}[1].size());
    a = bank.take(1, 0);
    b = bank.take(1, 1);
    $display("%0d %0d %0d", a, b, bank.{rows}[1].size());
    bank.{rows}[1].delete();
    $display("%0d %0d %0d", bank.calls, bank.{rows}[1].size(), {other}[0]);
  end
endmodule
"""
            remaining = 0 if kind in ('queue', 'bounded') else 2
            expected = f'{int(shape == "ports")} 2\n7 9 {remaining}\n1 0 42\n'
            yield f'{shape}_{kind}', source, expected


def check_class_receivers(binary, work):
    for name, source, expected in class_receivers():
        path = work / f'{name}.sv'
        path.write_text(source)
        saved = work / f'{name}.sir'
        dump = bounded_run.run([str(binary), '--dump-sir=1', path.name], cwd=work, timeout=10)
        assert dump.returncode == 0, (name, dump.stderr)
        saved.write_text(dump.stdout)
        for design in (path.name, f'--load-sir={saved.name}'):
            result = bounded_run.run([str(binary), '--bounds-check=warn', design],
                                     cwd=work, timeout=10)
            assert result.returncode == 0, (design, result.stderr)
            assert result.stdout == expected, (design, expected, result.stdout)
            warnings = [i for i, line in enumerate(source.splitlines(), 1)
                        if '[bad]' in line or '[unknown]' in line]
            assert result.stderr.count(': warning:') == len(warnings), (design, result.stderr)
            for line in warnings:
                assert f'{path.name}:{line}:5: warning: index or packed selection' in result.stderr, (
                    design, result.stderr)


def check_string_defaults(binary, work):
    # IEEE 1800-2023 7.2.2, Table 7-1, 7.5.1, 7.8.6-7 and 7.10.2.
    # Identical member types have distinct defaults, including the implicit "".
    group = """
  item a[], q[$], by_key[string], tmp;
"""
    steps = """
    a = new[1];
    a[0].tag = "set";
    a = new[2](a);
    q.push_back(a[0]);
    tmp = q.pop_front();
    $display("keep %s %s %s", tmp.tag, tmp.data.name, a[1].tag);
    tmp = q.pop_back();
    $display("pop %s %s %0d", tmp.tag, tmp.data.name, tmp.note.len());
    tmp = a[bad];
    $display("bad %s %s %0d", tmp.tag, tmp.data.name, tmp.n);
    by_key["k"].n++;
    $display("insert %s %s %0d", by_key["k"].tag, by_key["k"].data.name, by_key["k"].n);
    by_key["k"].tag = "changed";
    by_key.delete("k");
    tmp = by_key["k"];
    $display("missing %s %s %0d", tmp.tag, tmp.data.name, by_key.num());
"""
    expected = ('keep set green red1\npop red1 green 0\nbad red1 green 3\n'
                'insert red1 green 4\nmissing red1 green 0\n')
    for place in ('module', 'task', 'class'):
        source = """
module top;
  localparam string base = "red";
  typedef struct { string name = "green"; } inner_t;
  typedef struct { string tag = {base, "1"}; inner_t data; string note = ""; int n = 3; } item;
  int bad = -1;
"""
        if place == 'class':
            source += f"""class store;
{group}
  function void run();
{steps}
  endfunction
endclass
store s;
initial begin s = new; s.run(); end
"""
        elif place == 'task':
            source += f"task automatic run();\n{group}{steps}endtask\ninitial run();\n"
        else:
            source += f"{group}initial begin\n{steps}end\n"
        path = work / f'defaults_{place}.sv'
        path.write_text(source + 'endmodule\n')
        saved = path.with_suffix('.sir')
        dump = bounded_run.run([str(binary), '--dump-sir=1', path.name], cwd=work, timeout=10)
        assert dump.returncode == 0, (place, dump.stderr)
        saved.write_text(dump.stdout)
        for design in (path.name, f'--load-sir={saved.name}'):
            result = bounded_run.run([str(binary), design], cwd=work, timeout=10)
            assert result.returncode == 0, (design, result.stderr)
            assert result.stdout == expected, (design, result.stdout, result.stderr)
            assert result.stderr.count(': warning:') == 2, (design, result.stderr)
            for message in ('pop from an empty queue', 'read of a nonexistent associative array entry'):
                assert result.stderr.count(': warning: ' + message) == 1, (design, result.stderr)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True, type=Path)
    args = parser.parse_args()
    binary = args.kirimasim.resolve()
    checked = 0
    supported = 0
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        check_class_receivers(binary, work)
        check_string_defaults(binary, work)

        def check(source, message, position):
            nonlocal checked
            path = work / f'case{checked}.sv'
            path.write_text(source)
            result = bounded_run.run([str(binary), str(path)], cwd=work, timeout=10)
            assert result.returncode == 2, (source, result.returncode, result.stderr)
            assert result.stdout == '', (source, result.stdout)
            assert message in result.stderr, (source, result.stderr)
            assert re.search(rf'{path.name}:{position}: error:', result.stderr), result.stderr
            assert 'internal error' not in result.stderr, result.stderr
            checked += 1

        def check_supported(source):
            nonlocal supported
            path = work / f'supported{supported}.sv'
            path.write_text(source)
            result = bounded_run.run([str(binary), str(path)], cwd=work, timeout=10)
            assert result.returncode == 0, (source, result.returncode, result.stderr)
            assert result.stdout == '', (source, result.stdout)
            assert ': error:' not in result.stderr, result.stderr
            sir = bounded_run.run([str(binary), '--dump-sir', str(path)], cwd=work, timeout=10)
            assert sir.returncode == 0, sir.stderr
            bindings = [line for line in sir.stdout.splitlines()
                        if line.startswith('process @') and ' implicit-container=' in line]
            assert len(bindings) == 1, sir.stdout
            assert ' trigger=' not in bindings[0], bindings[0]
            supported += 1

        check('module top; int a[]; logic signed [63:0] n;\n'
              'initial begin n=-1; a=new[n]; end endmodule\n',
              'dynamic-array size is negative or contains X/Z bits', '2')
        # The size is a longint (7.5.1), whose x and z bits are 0 (6.11.1):
        # a size of all x or all z makes the array empty (#156).
        for size in ("'x", "'z"):
            path = work / f'empty{size[1]}.sv'
            path.write_text('module top; int a[]; logic signed [63:0] n;\n'
                            f'initial begin n={size}; a=new[n]; $display("%0d", a.size()); end '
                            'endmodule\n')
            result = bounded_run.run([str(binary), str(path)], cwd=work, timeout=10)
            assert result.returncode == 0 and result.stdout == '0\n', (
                size, result.returncode, result.stdout, result.stderr)

        # Approved 2026-11-06: typed whole-value bindings replace the old
        # static-range-only rejection (SCHEDULER_SPEC 6.3/9.2/9.5).
        for statement in ('always_comb n=q.size();', 'always_latch n=q.size();',
                          'always @* n=q.size();', 'assign n=q.size();',
                          'always_comb n=read_size();'):
            declaration = 'wire [31:0] n;' if statement.startswith('assign') else 'int n;'
            source = ('module top; int q[$]; '+declaration+'\n'
                      'function automatic int read_size(); return q.size(); endfunction\n'
                      +statement+'\nendmodule\n')
            check_supported(source)

        for expression in ('top.holder.q.size()', 'read_nested()'):
            source = ('module top; int n;\n'
                      'function int holder(); int q[$]; return 0; endfunction\n'
                      'function automatic int read_nested(); return top.holder.q.size(); endfunction\n'
                      'always_comb n='+expression+';\n'
                      'initial begin #1; top.holder.q.push_back(1); end endmodule\n')
            check_supported(source)

        # A fork child shares the enclosing automatic queue (the approved
        # capture contract, SIR_SPEC 7 and 8), and runs silently.
        path = work / 'captured_queue.sv'
        path.write_text('module top; task automatic run(); int q[$];\n'
                        'fork q.push_back(1); join endtask initial run(); endmodule\n')
        result = bounded_run.run([str(binary), str(path)], cwd=work, timeout=10)
        assert result.returncode == 0, (result.returncode, result.stderr)
        assert result.stdout == '', result.stdout
        assert ': error:' not in result.stderr, result.stderr

    print(f'dynamic-container diagnostics: {checked} positioned errors checked')
    print(f'dynamic-container implicit bindings: {supported} unchanged sources execute')
    return 0


if __name__ == '__main__':
    sys.exit(main())
