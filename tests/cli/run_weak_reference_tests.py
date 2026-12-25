#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Checks std::weak_reference (IEEE 1800-2023 8.30; SIR_SPEC.md 7.9).

The axes are the place that holds the weak reference and what is done with
it. Every design runs with a collection at each safe point, so what a dropped
object does is the same on each run (UNSPECIFIED_BEHAVIOR J6, J10), and
without, where nothing but clear() may clear a reference.
"""

import argparse
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

COMMON = '''package defs;
class item;
  int id;
  item next;
  function new(int id); this.id = id; endfunction
endclass
class special extends item;
  function new(); super.new(9); endfunction
endclass
typedef std::weak_reference #(item) item_ref;
typedef std::weak_reference #(special) special_ref;
endpackage
'''

# Place: (declarations of the module, statements before, the reference).
PLACES = {
    'module': ('  item_ref w;\n', '', 'w'),
    'automatic': ('', 'automatic item_ref w;', 'w'),
    'property': ('  class holder; item_ref w; endclass\n  holder h = new;\n', '', 'h.w'),
    'static': ('  class holder; static item_ref w; endclass\n', '', 'holder::w'),
    'member': ('  struct { int n; item_ref w; } s;\n', '', 's.w'),
    'element': ('  item_ref w[2:0];\n  int at = 1;\n', '', 'w[at]'),
    'queue': ('  item_ref w[$];\n', 'w.push_back(null); w.push_back(null);', 'w[1]'),
    'entry': ('  item_ref w[string];\n', '', 'w["x"]'),
    'package': ('', '', 'pkg::w'),
}

# Way: (statements with @ for the reference, the lines with collections at
# every safe point, the lines without when they differ).
WAYS = {
    'construct': ('''
      @ = new(first); $display("%0d %0d", @ != null, @.get() == first);
      @ = new(null); $display("%0d %0d", @ != null, @.get() == null);
      @ = new(kind); $display("%0d %0d", @.get() == kind, @.get().id);
      @ = new(.referent(first)); $display("%0d", @.get().id);''',
                  ['1 1', '1 1', '1 9', '5'], None),
    'unique': ('''
      @ = new(first); other = new(first);
      $display("%0d %0d", @ != other, @.get() == other.get());
      other = @; $display("%0d", @ == other);''', ['1 1', '1'], None),
    'clear': ('''
      @ = new(first); other = new(first); same = @;
      @.clear();
      $display("%0d %0d %0d %0d", @.get() == null, same.get() == null, other.get() == first, first.id);
      @.clear(); $display("%0d", @.get() == null);''', ['1 1 1 5', '1'], None),
    'identity': ('''
      @ = new(kind);
      $display("%0d %0d", item_ref::get_id(null), special_ref::get_id(null));
      $display("%0d", item_ref::get_id(kind) == special_ref::get_id(kind));
      $display("%0d", item_ref::get_id(@.get()) == item_ref::get_id(kind));
      $display("%0d %0d", item_ref::get_id(kind) != 0,
               item_ref::get_id(kind) != item_ref::get_id(first));
      $display("%0d", $bits(item_ref::get_id(kind)));
      counts[item_ref::get_id(kind)] = 7;
      $display("%0d", counts[special_ref::get_id(kind)]);''',
                 ['0 0', '1', '1', '1 1', '64', '7'], None),
    'dropped': ('''
      @ = new(first); #1 first = null; #1;
      $display("%0d", @.get() == null);''', ['1'], ['0']),
    'held': ('''
      @ = new(first); kind.next = first; #1 first = null; #1;
      $display("%0d", @.get() == kind.next);
      kind.next = null; #1; $display("%0d", @.get() == null);''', ['1', '1'], ['1', '0']),
    'cycle': ('''
      first.next = new(6); first.next.next = first;
      @ = new(first.next); #1 first = null; #1;
      $display("%0d", @.get() == null);''', ['1'], ['0']),
    'promoted': ('''
      @ = new(first); #1 first = null;
      begin automatic item firm = @.get(); #1 $display("%0d", @.get() == firm); end
      $display("%0d", @.get() != null);''', ['1', '1'], None),
    'reference dropped': ('''
      @ = new(first); #1 @ = null; #1 $display("%0d %0d", @ == null, first.id);''',
                          ['1 5'], None),
    'wait for clear': ('''
      @ = new(first);
      fork
        begin wait (@.get() == null); $display("cleared at %0t", $time); end
        begin @@(@.get()); $display("changed at %0t", $time); end
        #3 @.clear();
      join''', ['cleared at 3', 'changed at 3'], None),
    'wait for collection': ('''
      @ = new(first);
      fork
        begin wait (@.get() == null); $display("cleared"); end
        begin @@(@.get()); $display("changed"); end
        #3 first = null;
      join_none
      #9 $display("at %0t", $time);''', ['cleared', 'changed', 'at 9'], ['at 9']),
    'argument': ('''
      @ = new(first); pass(@, other); $display("%0d %0d", other == @, seen(@));
      other.clear(); $display("%0d", seen(@));''', ['1 5', '-1'], None),
    'pattern': ('''
      @ = null; $display("%0d", @ == null); @ = new(first);
      if (@) $display("%s", first == @.get() ? "same" : "none");''', ['1', 'same'], None),
}

FAILING = {
    'get of null': ('w.get()', 'null class handle access'),
    'clear of null': ('w.clear()', 'null class handle access'),
}


# Designs of their own: what each prints, or the report of what is not supported.
ALONE = {
    'get_id with no reference': ('''module t;
  class base; endclass
  class derived extends base; endclass
  typedef weak_reference #(base) base_ref;
  base first; derived second;
  longint id;
  initial begin
    first = new; second = new;
    id = base_ref::get_id(first);
    $display("%0d %0d", base_ref::get_id(null), id != 0);
    $display("%0d %0d", weak_reference #(derived)::get_id(second) == base_ref::get_id(.obj(second)),
             id == base_ref::get_id(second));
  end
endmodule
''', ['0 1', '1 0']),
    'a reference to a reference': ('''module t;
  class item; int id = 4; endclass
  weak_reference #(item) inner;
  weak_reference #(weak_reference #(item)) outer;
  item first;
  initial begin
    first = new; inner = new(first); outer = new(inner);
    $display("%0d", outer.get().get().id);
    inner.clear();
    $display("%0d %0d", outer.get() == inner, outer.get().get() == null);
  end
endmodule
''', ['4', '1 1']),
    'a class derived from it': ('''module t;
  class item; endclass
  class mine extends weak_reference #(item);
    function new(item i); super.new(i); endfunction
  endclass
  mine m;
endmodule
''', 'a class derived from std::weak_reference'),
}


def design(place, way):
    declarations, before, name = PLACES[place]
    package = 'package pkg;\n  import defs::*;\n  item_ref w;\nendpackage\n' if place == 'package' else ''
    text = WAYS[way][0].replace('@@', '\0').replace('@', name).replace('\0', '@')
    return f'''{COMMON}{package}module top;
  import defs::*;
{declarations}  function automatic int seen(item_ref r);
    automatic item now = r.get();
    return now == null ? -1 : now.id;
  endfunction
  task automatic pass(input item_ref from, output item_ref to); #1 to = from; endtask
  item first;
  special kind;
  item_ref other, same;
  int counts[longint];
  initial begin
    {before}
    begin
      first = new(5); kind = new;{text}
    end
  end
endmodule
'''


def failing(statement):
    return f'''{COMMON}module top;
  import defs::*;
  item_ref w;
  initial begin
    #1 void'({statement});
    $display("not reached");
  end
endmodule
''' if 'get' in statement else f'''{COMMON}module top;
  import defs::*;
  item_ref w;
  initial begin
    #1 {statement};
    $display("not reached");
  end
endmodule
'''


def run(args, source, options):
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / 'top.sv'
        path.write_text(source)
        return subprocess.run([args.kirimasim, *options, path], capture_output=True, text=True,
                              timeout=60)


def check(args, place, way):
    _, collected, kept = WAYS[way]
    # An automatic variable cannot be read by a fork branch that outlives it,
    # nor may an event control read it (9.3.2, 9.4.2): both stay in the block.
    for option, expected in (('every-safe-point', collected),
                             ('pressure', kept if kept is not None else collected)):
        for tier in ('vm', 'auto'):
            done = run(args, design(place, way), [f'--tier={tier}', f'--collect={option}'])
            if done.returncode or done.stdout.splitlines() != expected:
                if args.keep:
                    folder = Path(args.keep)
                    folder.mkdir(parents=True, exist_ok=True)
                    (folder / f'{place}_{way.replace(" ", "_")}.sv').write_text(design(place, way))
                return (f'{place}, {way}, {option}, {tier}: exit {done.returncode}, '
                        f'{done.stdout.splitlines()}, expected {expected}; {done.stderr[-300:]}')
    return None


def check_failing(args, name):
    statement, message = FAILING[name]
    done = run(args, failing(statement), [])
    if done.returncode == 0 or message not in done.stderr or done.stdout:
        return f'{name}: exit {done.returncode}, {done.stdout!r} {done.stderr[-300:]!r}'
    return None


def check_alone(args, name):
    source, expected = ALONE[name]
    done = run(args, source, [])
    if isinstance(expected, str):
        good = done.returncode == 2 and expected in done.stderr and 'internal' not in done.stderr
    else:
        good = done.returncode == 0 and done.stdout.splitlines() == expected
    return None if good else f'{name}: exit {done.returncode}, {done.stdout!r} {done.stderr[:300]!r}'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', metavar='FOLDER', help='where to write the designs that fail')
    parser.add_argument('--print', metavar=('PLACE', 'WAY'), nargs=2)
    args = parser.parse_args()
    if args.print:
        print(design(*args.print))
        return 0
    cases = [(place, way) for place in PLACES for way in WAYS]
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda case: check(args, *case), cases) if f]
        failures += [f for f in pool.map(lambda name: check_failing(args, name), FAILING) if f]
        failures += [f for f in pool.map(lambda name: check_alone(args, name), ALONE) if f]
    for failure in failures:
        print(failure, file=sys.stderr)
    total = len(cases) + len(FAILING) + len(ALONE)
    print(f'weak references: {total - len(failures)}/{total} designs')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
