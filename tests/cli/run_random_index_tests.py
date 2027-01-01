#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Random variables as the index of an array in constraints
(IEEE 1800-2023 18.3, 18.5.12; RANDOMIZE_SPEC.md, "Random indexes").

The script crosses the array (its kind, and where it is declared) with the
form of the constraint and with who randomizes. Each design goes through the
values of the index and of another variable, asks ordinary expressions which
of them are solutions, and compares these with those that many calls give."""

import argparse
import itertools
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

CALLS = 1500  # 64 solutions miss one in 1 of 100 million runs of these.

# The kinds of arrays: a declaration with {} for the name, its value, the
# select with {} for the array and for the index, and whether the element with
# the index n is there.
KINDS = {
    'fixed': ('int {}[4]', "'{1, 2, 3, 1}", '{}[{}]', 'n >= 0 && n < 4'),
    'descending': ('byte {}[6:2]', "'{1, 2, 0, 1, 3}", '{}[{}]', 'n >= 2 && n <= 6'),
    'negative': ('int {}[-3:1]', "'{1, 2, 0, 1, 3}", "{}[int'({}) - 5]", 'n >= 2 && n <= 6'),
    'dimensions': ('bit [3:0] {}[2][3]', "'{'{1, 2, 0}, '{3, 1, 2}}",
                   '{0}[{1} >> 2][{1} & 3]', 'n >= 0 && n < 7 && n != 3'),
    'queue': ('int {}[$]', "'{1, 0, 1, 2, 3}", '{}[{}]', 'n >= 0 && n < 5'),
    'dynamic': ('shortint {}[]', "'{3, 1}", '{}[{}]', 'n >= 0 && n < 2'),
    'keys': ('bit [7:0] {}[int]', "'{0: 1, 1: 2, 5: 1, 7: 3}", '{}[{}]', 'n inside {0, 1, 5, 7}'),
    'signed keys': ('int {}[byte]', "'{-1: 1, -128: 3, 127: 2, 0: 0}",
                    "{0}[({1} & 1) != 0 ? 126 + int'({1}) : int'({1}) - 128]",
                    'n inside {0, 1}'),
    'nested': ('int {}[$][$]', "'{'{1, 2, 3}, '{}, '{2}}", '{0}[{1} & 3][{1} >> 2]',
               'n inside {0, 2, 4}'),
    'mixed': ('bit [3:0] {}[2][$]', "'{'{1}, '{2, 3}}", '{0}[{1} & 1][{1} >> 1]',
              'n inside {0, 1, 3}'),
    'empty': ('int {}[$]', "'{}", '{}[{}]', '0'),
    'wide': ('bit [99:0] {}[3]', "'{1, 2, 3}", '{}[{}]', 'n >= 0 && n < 3'),
    'structures': ('row {}[3]', "'{'{2, 9}, '{1, 1}, '{1, 0}}", '{}[{}].tag', 'n >= 0 && n < 3'),
    'states': ('logic [2:0] {}[5]', "'{1, 2, 3, 0, 1}", '{}[{}]', 'n >= 0 && n < 5'),
    'bits': ('bit [5:0] {}', "6'b100110", '{}[{}]', 'n >= 0 && n < 6'),
    'ascending bits': ('bit [1:6] {}', "6'b100110", '{}[{}]', 'n >= 1 && n < 7'),
    'part': ('bit [7:0] {}', "8'b10_01_11_10", '{}[{} +: 2]', 'n >= 0 && n < 7'),
    'part down': ('bit [7:0] {}', "8'b10_01_11_10", '{}[{} -: 2]', 'n >= 1'),
    'ascending part': ('bit [1:8] {}', "8'b10_01_11_10", '{}[{} +: 2]', 'n >= 1 && n < 8'),
    'packed part': ('bit [3:0][1:0] {}', "8'b00_01_00_10", '{}[{} +: 2]', 'n >= 0 && n < 3'),
    'ascending packed part': ('bit [2:5][1:0] {}', "8'b00_01_00_10", '{}[{} -: 2]',
                              'n >= 3 && n < 6'),
    'packed': ('bit [2:0][1:0] {}', "6'b10_01_11", '{}[{}]', 'n >= 0 && n < 3'),
    'of an array': ('bit [3:0] {}[2]', "'{4'b0110, 4'b1001}", '{0}[{1} >> 2][{1} & 3]', '1'),
}
PLACES = ('constant', 'module', 'property', 'static', 'object', 'argument', 'local', 'random')
INDICES = {'unsigned': 'bit [2:0]', 'signed': 'bit signed [3:0]', 'int': 'int',
           'long': 'bit [63:0]', 'wide': 'bit [79:0]', 'state': 'logic [2:0]'}

# The forms: the constraint, the same as an expression, and when that needs the
# element. {0} is the element, i its index and x a bit [1:0].
FORMS = {
    'alone': ('{0} == 1;', '{0} == 1', '1'),
    'other variable': ('x == {0};', 'x == {0}', '1'),
    'less': ('x < {0};', 'x < {0}', '1'),
    'not': ('!({0} == 1);', '{0} != 1', '1'),
    'or': ('x == 2 || {0} == 1;', 'x == 2 || {0} == 1', 'x != 2'),
    'or after': ('{0} == 1 || x == 2;', 'x == 2 || {0} == 1', 'x != 2'),
    'not or': ('!({0} == 1 || x == 2);', 'x != 2 && {0} != 1', '1'),
    'not and': ('!({0} == 1 && x == 2);', 'x != 2 || {0} != 1', 'x == 2'),
    'implication': ('x != 0 -> {0} == 1;', 'x == 0 || {0} == 1', 'x != 0'),
    'guard': ('{0} == 1 -> x == 3;', '{0} != 1 || x == 3', '1'),
    'if': ('if (x > 1) {0} == 1; else {0} != 1;', '(x > 1) == ({0} == 1)', '1'),
    'arm': ('(x == 1 ? {0} : 2) == 2;', 'x != 1 || {0} == 2', 'x == 1'),
    'inside': ('{0} inside {{0, [2:3]}};', '{0} inside {{0, [2:3]}}', '1'),
    'subject': ('x inside {{{0}, 3}};', 'x inside {{{0}, 3}}', '1'),
    'known guard': ('off -> {0} == 1;', '1', '0'),
    'known and': ('!(off && {0} == 1);', '1', '0'),
    'index of an index': ("order[{0} & 3] == x;", "order[{0} & 3] == x", '1'),
    'twice': ('{0} == 1; x == {0} + 1;', '{0} == 1 && x == 2', '1'),
    'dist': ('{0} dist {{1 := 3, [2:3] :/ 1}};', '{0} inside {{[1:3]}}', '1'),
    'loop': ('foreach (order[k]) (x == k) -> {0} != order[k];', '{0} != order[x]', '1'),
    'soft': ('soft {0} == 1;', None, '1'),
    'soft beside': ('soft {0} == 1; soft x == 2; x != 2 || i == 6;', None, '1'),
    'order': ('x == {0}; solve i before x;', 'x == {0}', '1'),
}


def program(kind, place, form, index, caller):
    """The design of a case, or nothing for one that the language or the
    specification leaves out."""
    declared, value, select, there = KINDS[kind]
    if caller == 'block' and place in ('argument', 'local'):
        return None
    if place == 'random' and (caller == 'std' or kind in ('nested', 'mixed')):
        return None  # Containers of containers are not random (RANDOMIZE_SPEC.md).
    if kind.endswith('keys') and (place not in ('property', 'random') or caller == 'std'):
        return None  # Only of the randomized object.
    if place == 'constant' and kind in ('nested', 'mixed'):
        return None  # A constant of this type has no index that a run gives.
    if kind == 'signed keys' and index != 'unsigned':
        return None  # The text of the index has its width.
    if kind in ('negative', 'keys') and index in ('long', 'wide'):
        return None  # The cast to int keeps the low bits, so other values fit too.
    if kind == 'wide' and form == 'dist':
        return None  # Of 64 bits at most (RANDOMIZE_SPEC.md).
    if kind == 'wide' and (place not in ('property', 'random') or caller == 'std'):
        return None  # A function gives 64 bits at most (RANDOMIZE_SPEC.md).
    if index not in ('unsigned', 'state') and kind in ('dimensions', 'nested', 'mixed', 'part down',
                                                      'of an array'):
        return None
    constraint, holds, needs = FORMS[form]
    name = 'g.list' if place == 'object' else 'list'
    if caller == 'std' and place in ('property', 'static', 'object'):
        name = 'o.' + name
    outside = 'o.' + name if caller != 'std' and place in ('property', 'static', 'object',
                                                          'random') else name
    if place == 'random':
        # The elements are chosen too: which index they have must not matter.
        if kind in ('wide', 'states', 'empty') or form in ('soft', 'soft beside', 'loop'):
            return None
    constraint = constraint.format(select.format(name, 'i'))
    # Of the values that a wide index can have, those from -8 to 15 are asked.
    lines = ['typedef struct {rand bit [2:0] tag; int other;} row;',
             f'typedef {INDICES[index]} index_t;', 'module top;']
    array = declared.format('list')
    given = f'{array} = {value};'
    if place == 'constant':
        lines.append(f'  localparam {given}')
    if place == 'module':
        lines.append(f'  {given}')
    if place == 'object':
        lines.append(f'  class config_; {given} endclass')
    lines.append(f'  class holder;\n    rand index_t i; rand bit [1:0] x; bit off;'
                 "\n    int order[4] = '{2, 0, 3, 1};")
    if place in ('property', 'static'):
        lines.append(f'    {"static " if place == "static" else ""}{given}')
    if place == 'random':
        lines.append(f'    rand {given}')
    if place == 'object':
        lines.append('    config_ g = new;')
    if caller == 'block':
        lines.append(f'    constraint c {{ {constraint} }}')
    lines.append('  endclass')
    formal = array if place == 'argument' else 'int unused'
    lines.append(f'  function automatic void check(holder o, input {formal});')
    if place == 'local':
        lines.append(f'    {given}')
    lines += [f'    bit expected[int], seen[int]; int wrong = 0; index_t i; bit [1:0] x;',
              "    int order[4] = '{2, 0, 3, 1}; bit off;",
              '    longint n;']
    element = select.format(outside, 'n')
    call = {'block': 'o.randomize()', 'inline': f'o.randomize() with {{ {constraint} }}',
            'std': f'std::randomize(i, x) with {{ {constraint} }}'}[caller]
    got = ('i', 'x') if caller == 'std' else ('o.i', 'o.x')
    if place == 'random':
        # Each call is asked by itself, and every index has to come.
        lines += ['    for (n = -8; n < 16; n++) for (int v = 0; v < 4; v++) begin',
                  f'      if (index_t\'(n) != n) continue;',
                  f'      if ({there}) expected[n] = 1;', '    end',
                  f'    repeat ({CALLS}) begin',
                  f'      if (!({call})) begin wrong++; continue; end',
                  '      n = o.i; x = o.x;',
                  f'      if (!({there})) begin if ({needs}) wrong++; end',
                  f'      else begin seen[n] = 1; if (!({holds.format(element)})) wrong++; end',
                  '    end']
        if index in ('int', 'long', 'wide') and needs != '1':
            lines.append('    expected = seen;')  # Too many values that need no element.
    else:
        lines += ['    for (n = -8; n < 16; n++) for (int v = 0; v < 4; v++) begin',
                  f'      if (index_t\'(n) != n) continue;', '      x = v;']
        if holds is not None:
            lines.append(f'      if ({there}) begin if ({holds.format(element)}) '
                         'expected[n * 4 + v] = 1; end')
            lines.append(f'      else if (!({needs})) expected[n * 4 + v] = 1;')
        elif form == 'soft':
            lines += [f'      if (({there}) && {element} == 1) expected[n * 4 + v] = 1;']
        else:
            lines += [f'      if (v == 2 && n == 6) expected[n * 4 + v] = 1;']
        lines += ['    end', f'    repeat ({CALLS}) begin',
                  f'      if (!({call})) begin if (expected.size() != 0) wrong++; continue; end',
                  f'      n = {got[0]}; x = {got[1]};',
                  '      if (n >= -8 && n < 16) seen[n * 4 + x] = 1;']
        if holds is not None:
            lines.append(f'      else if ({needs}) wrong++;')
        lines.append('    end')
        if index in ('int', 'long', 'wide') and needs != '1':
            lines.append('    foreach (expected[e]) if (!seen.exists(e)) seen[e] = 1;')
        if form == 'soft':
            # Nothing to choose from: any values.
            lines.append('    if (expected.size() == 0) seen.delete();')
    lines += ['    if (wrong != 0 || expected != seen) $display("%0d wrong, %p, not %p", wrong, seen,',
              '                                               expected);',
              '    $display("%0d solutions", expected.size());', '  endfunction',
              '  holder o = new;']
    if place == 'argument':
        lines.append(f'  {declared.format("given")} = {value};')
    lines += [f'  initial check(o, {"given" if place == "argument" else 0});', 'endmodule', '']
    return '\n'.join(line for line in lines if line)


# Designs with what they print, and the exit code.
FIXED = []


def fixed(name, text, want, code=0):
    FIXED.append((name, text, want, code))


# The indexes that 300 calls choose, and with solve before how often.
HANDLES = """
module top;
  class part; bit [3:0] load; rand bit [1:0] mode; endclass
  class holder;
    rand bit [2:0] i; rand bit [1:0] x; part u[4]; rand part r[4]; int few[2] = '{0, 3};
    function new();
      u[1] = new; u[3] = new; u[3].load = 5; r[0] = new; r[2] = new;
    endfunction
  endclass
  holder o = new;
  initial begin
    automatic int seen[int];
`define LIST(CONSTRAINT) \\
    seen.delete(); \\
    repeat (300) if (o.randomize() with { CONSTRAINT }) seen[o.i] = 1; else $display("no choice"); \\
    $display("%p", seen);
    `LIST(u[i].load < 6;)
    `LIST(u[i].load == 5;)
    `LIST(u[i].load != 5 || x == 1; x != 1;)
    `LIST(r[i].mode == 2;)
    `LIST(r[i].mode == 2; r[0].mode != 2;)
    `LIST(r[i].mode == u[1].load; i < 4;)
    if (o.randomize() with { u[i].load == 6; }) $display("%0d", o.i); else $display("none");
    begin
      automatic int first = 0, alike = 0;
      repeat (4000) begin
        void'(o.randomize() with { x <= few[i]; });
        alike += o.i == 0;
        void'(o.randomize() with { x <= few[i]; solve i before x; });
        first += o.i == 0;
      end
      // 1 of 5 choices, and 1 of 2 indexes.
      $display("%0d %0d", alike inside {[640:960]}, first inside {[1800:2200]});
    end
  end
endmodule
"""
fixed('handles and the order of the choice', HANDLES,
      ["'{1:1, 3:1}", "'{3:1}", "'{1:1}", "'{0:1, 2:1}", "'{2:1}", "'{0:1, 2:1}",
       'none', '1 1'])

fixed('a memory controller', """
module top;
  typedef struct {bit [13:0] row; bit open;} bank_t;
  bank_t state[2][4];
  bit [31:0] base[3] = '{32'h8000_0000, 32'h9000_0000, 32'hA000_0000};
  bit [15:0] free = 16'h0410;
  class request;
    rand bit rank; rand bit [1:0] bank, region; rand bit [13:0] row; rand bit [31:0] addr;
    rand bit [3:0] slot; rand bit hit;
    constraint row_c { hit == (state[rank][bank].open && row == state[rank][bank].row); }
    constraint slot_c { free[slot]; }
    constraint addr_c { addr[31:12] == base[region][31:12]; addr[1:0] == 0; }
  endclass
  request r = new;
  initial begin
    automatic int hits = 0, regions[int], slots[int];
    foreach (state[i, j]) state[i][j] = '{100 * i + j, j != 2};
    repeat (300) begin
      if (!r.randomize()) $display("no choice");
      if (r.hit != (state[r.rank][r.bank].open && r.row == state[r.rank][r.bank].row)) $display("hit");
      if (r.addr[31:12] != base[r.region][31:12]) $display("%h", r.addr);
      regions[r.region] = 1; slots[r.slot] = 1;
      if (!r.randomize() with { hit; }) $display("no choice");
      if (r.bank == 2 || r.row != 100 * r.rank + r.bank) $display("%p", r);
      else hits++;
    end
    $display("%0d %p %p", hits, regions, slots);
  end
endmodule
""", ["300 '{0:1, 1:1, 2:1} '{4:1, 10:1}"])

fixed('indexes that no s2<64> holds', """
module top;
  int table_[-2:1] = '{5, 5, 1, 1};
  bit [3:0] bits = 4'b0011;
  class holder; rand bit [63:0] u; rand bit signed [79:0] w; rand bit [70:0] v; endclass
  holder o = new;
  initial begin
    automatic int seen[int];
    repeat (100) begin
      if (!o.randomize() with { table_[u] < 6; }) $display("no choice");
      seen[int'(o.u)] = 1;
      if (o.u > 1) $display("%h", o.u);
      if (!o.randomize() with { table_[w] < 6; }) $display("no choice");
      seen[int'(o.w)] = 1;
      if (o.w < -2 || o.w > 1) $display("%h", o.w);
      if (!o.randomize() with { bits[v]; bits[w]; bits[u]; }) $display("no choice");
      if (o.v > 1 || o.u > 1 || o.w < 0 || o.w > 1) $display("%h %h %h", o.v, o.u, o.w);
      if (o.randomize() with { table_[u] == 5; }) $display("%h", o.u);
    end
    $display("%p", seen);
  end
endmodule
""", ["'{-2:1, -1:1, 0:1, 1:1}"])

# What a soft constraint with such an index names (18.5.13.2): every element
# that the index can choose, or the one of an index that is not random now.
fixed('disable soft', """
module top;
  class part; rand bit [3:0] v; endclass
  class holder;
    rand bit [1:0] i; rand bit [3:0] e[4]; rand part p[4]; bit [3:0] keys[int];
    constraint c { soft e[i] == 3; }
    function new(); p[2] = new; keys[1] = 1; endfunction
  endclass
  holder o = new;
  function automatic int often(int at);
    repeat (200) begin
      void'(o.randomize() with { disable soft e[1]; });
      often += o.e[at == -1 ? int'(o.i) : at] == 3;
    end
  endfunction
  initial begin
    $display("%0d", often(-1) < 60);
    o.i.rand_mode(0);
    o.i = 2;
    $display("%0d", often(2));
    o.i = 1;
    $display("%0d", often(1) < 60);
    $display("%0d", o.randomize() with { keys[i] == 1; });
    o.i = 0;
    $display("%0d", o.randomize() with { keys[i] == 1; });
    o.i.rand_mode(1);
    // The elements behind null handles are none that the index names.
    $display("%0d %0d", o.randomize() with { soft p[i].v == 3; disable soft p[2].v; }, 1);
    $display("%0d %0d %0d", o.randomize() with { soft p[i].v == 3; }, o.i, o.p[2].v);
  end
endmodule
""", ['1', '200', '1', '1', '0', '1 1', '1 2 3',
      'error: a constraint selects an element of an associative array by a key that it does '
      'not have (18.5.7.1)'])

ERRORS = """
module top;
  int big[1100][1100];
  class holder;
    rand bit [2:0] i; rand bit [10:0] j, k; rand int e[4], x; int list[4] = '{1, 2, 3, 1};
    logic [3:0] unknown[3] = '{1, 'x, 2}; rand int q[$]; int lists[2][$];
    int any[*];
  endclass
  function automatic int same(int v); return v; endfunction
  holder o = new;
  initial begin
    o.i = 6;
    {statement}
    $display("%0d", o.i);
  end
endmodule
"""
for name, statement, want, code in (
        ('a known index', 'o.i.rand_mode(0); $display("%0d", o.randomize() with { list[i] == 1; });',
         ['0', '6', 'error: a constraint selects an element at index 6, outside its array '
          '(18.5.7.1)'], 0),
        ('an index in an argument of a function', """
    $display("%0d", o.randomize() with { x == same(list[i]); i > 3; });""",
         ['0', '6', 'error: a constraint reads through a null class handle or an invalid index'], 0),
        ('an index that a function makes of an argument', """
    $display("%0d", o.randomize() with { x == list[same(i)]; i > 3; });""",
         ['0', '6', 'error: a constraint reads through a null class handle or an invalid index'], 0),
        ('an unknown element', "void'(o.randomize() with { unknown[i] == 1; });",
         ['error: a value of the state in a constraint has x or z bits (18.3)'], 2),
        ('too many elements', "void'(o.randomize() with { big[j][k] == 0; });",
         ['error: random indexes that select from more than 1048576 elements in the constraints'],
         2),
        ('the size of an array', "void'(o.randomize() with { lists[i].size() == 1; });",
         ['error: unsupported: a call to size in a constraint (not implemented yet)'], 2),
        ('a loop over an array', "void'(o.randomize() with { foreach (lists[i][n]) x == n; });",
         ['error: a foreach constraint iterates a random number of times'], 2),
        ('an array in inside', "void'(o.randomize() with { x inside {lists[i]}; });",
         ['error: a constraint selects an element at a random position'], 2),
        ('solve before', "void'(o.randomize() with { solve e[i] before x; });",
         ['error: unsupported: solve before of this expression (not implemented yet)'], 2),
        ('disable soft', "void'(o.randomize() with { disable soft e[i]; });",
         ['error: unsupported: disable soft of this expression (not implemented yet)'], 2),
        ('a wildcard key', "void'(o.randomize() with { any[i] == 1; });",
         ['error: unsupported: a random index of this array in a constraint '
          '(not implemented yet)'], 2)):
    fixed(name, ERRORS.replace('{statement}', statement), want, code)


def by_hand(args, case):
    name, text, want, code = case
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        # Give this large design its own name for the memory guard in mutants.py.
        source = 'random_index_limit.sv' if name == 'too many elements' else 't.sv'
        (folder / source).write_text(text, encoding='utf-8')
        for tier in ('vm', 'native'):
            done = subprocess.run([args.kirimasim, f'--tier={tier}', source], cwd=folder,
                                  capture_output=True, text=True, check=False, timeout=240)
            got = done.stdout.splitlines()
            # Each error without its place in the design and its option.
            got += [re.split(r' \[(?:kirima-|top\b)', line[line.index('error:'):])[0]
                    for line in done.stderr.splitlines() if 'error:' in line]
            if got != want or done.returncode != code:
                return f'{name} --tier={tier}: exit code {done.returncode}, {got}, not {want}\n{text}'
    return ''


def judge(args, case):
    name, text = case
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / 't.sv').write_text(text, encoding='utf-8')
        outputs = []
        for tier in ('vm', 'native'):
            done = subprocess.run([args.kirimasim, f'--tier={tier}', 't.sv'], cwd=folder,
                                  capture_output=True, text=True, check=False, timeout=240)
            lines = done.stdout.splitlines()
            if done.returncode or len(lines) != 1 or not lines[0].endswith(' solutions'):
                return f'{name} --tier={tier}: exit code {done.returncode}, {lines[:1]} ' \
                       f'{done.stderr[:400]}\n{text}'
            outputs.append(done.stdout)
        if len({*outputs}) != 1:
            return f'{name}: the tiers differ\n{text}'
    return ''


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--every', type=int, default=101, help='run one of so many of the cases')
    parser.add_argument('--first', type=int, default=0, help='from this one on')
    parser.add_argument('--only', default='', help='the cases whose name has this text')
    parser.add_argument('--show', action='store_true', help='print the designs and stop')
    args = parser.parse_args()
    args.kirimasim = str(Path(args.kirimasim).resolve())
    cases = []
    for number, key in enumerate(itertools.product(KINDS, PLACES, FORMS, INDICES,
                                                   ('block', 'inline', 'std'))):
        # A number that shares no factor with the lengths of the axes: every
        # pair of their values comes again and again.
        if number % args.every != args.first:
            continue
        text = program(*key)
        if text:
            cases.append((' / '.join(key), text))
    cases = [c for c in cases if args.only in c[0]]
    chosen = [c for c in FIXED if args.only in c[0]]
    if args.show:
        for name, text in cases:
            print(f'// {name}\n{text}')
        return 0
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda c: judge(args, c), cases) if f]
        failures += [f for f in pool.map(lambda c: by_hand(args, c), chosen) if f]
    for failure in failures:
        print(failure)
    print(f'{len(cases) + len(chosen)} cases, {len(failures)} failed')
    return int(bool(failures) or not cases + chosen)


if __name__ == '__main__':
    sys.exit(main())
