# Recent P1 features: examples and limits

[日本語](P1_FEATURES.ja.md) · This English text is the main version.

**Updated 2026-11-01:** examples below cover class objects, named-fork disable,
always_ff expression events and array-element ports from implementation `85535e72`.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](notes/phase-renumbering.md)).

These examples describe tier 1, including runtime array-query dimensions,
mixed-dimension foreach and removed-pulse reporting added on
2026-10-30 and initial-value selection and common input options added on
2026-10-29. P1 was judged complete at `241e6aaf`;
see the [P1 support inventory](P1_SUPPORT.md) for the supported range and limits,
and the [README](../README.md) for the remaining work.
After a [development build](../README.md#building), run commands from the
repository root. Save inline SystemVerilog examples one at a time as `demo.sv`;
commands naming repository files can be run directly:

```sh
build/dev/src/driver/kirimasim demo.sv
```

The output blocks below show the design's standard output. kirimasim's own
messages go to standard error.

## Class objects and virtual dispatch

Save as `demo.sv` and run with the common command above.

```systemverilog
class base_counter;
  int value;
  function new(int start); value = start; endfunction
  virtual function int step(); value++; return value; endfunction
endclass
class pair_counter extends base_counter;
  function new(int start); super.new(start); endfunction
  function int step(); value += 2; return value; endfunction
endclass
module top;
  base_counter handle, alias_handle;
  pair_counter actual;
  initial begin
    int next_value;
    actual = new(3);
    handle = actual;
    alias_handle = handle;
    next_value = handle.step();
    $display("step=%0d value=%0d", next_value, alias_handle.value);
  end
endmodule
```

```text
step=5 value=5
```

A base-class handle dispatches the virtual call to its receiver’s derived class. Handle assignment aliases the same object; it does not copy the fields. This example has no dependency observation or property ref/NBA target. See the [source execution limits](notes/class-source-execution.md); class support does not establish UVM support.

[Explicit clocked bodies](notes/class-clocked-execution.md) also execute supported
object operations in `always @(posedge clock)` and `always_ff`. Trigger/guard/watch
evaluation must remain object-free; class-property sensitivity is a separate boundary.

## Disable of a named fork

Save as `demo.sv` and run with the common command above.

```systemverilog
module top;
  int hits = 0;
  initial begin
    fork : workers
      begin #2; hits += 1; end
      begin #5; hits += 10; end
    join_none
    #3; disable workers;
    #4; $display("hits=%0d", hits);
  end
endmodule
```

```text
hits=1
```

The first child completes, then disable ends the remaining named activity. Retained descendants can be targeted after the parent has left the fork scope. Already scheduled NBAs and confirmed reports are preserved; this example uses blocking updates. See [scope/lifetime behavior](notes/named-fork-disable-execution.md).

## Expression events in always_ff

Save as `demo.sv` and run with the common command above.

```systemverilog
module top;
  bit a = 0, b = 0;
  int hits = 0;
  always_ff @(posedge (a ^ b)) hits <= hits + 1;
  initial begin
    #1; a = 1;
    #1; b = 1;
    #1; b = 0;
    #1; $display("hits=%0d", hits);
  end
endmodule
```

```text
hits=2
```

The monitored XOR rises twice. Typed watches also handle supported runtime bit/array selections, mixed fixed items and iff. Arming evaluates a baseline before initial activity without executing the body. Single-writer and no-additional-wait restrictions remain; see the [exact subset](notes/always-ff-expression-execution.md).

## Fixed-array element ports

Save as `demo.sv` and run with the common command above.

```systemverilog
module leaf(output wire y, input logic d);
  assign (weak1, weak0) y = d;
endmodule
module top;
  logic inside_value = 0, outside_value = 1;
  wire [1:0] words[4:5];
  leaf u(words[5][1], inside_value);
  assign (weak1, weak0) words[5][1] = outside_value;
  initial begin
    #1; $display("%b %b %b", words[5], u.y, words[4]);
    outside_value = 1'bz;
    #1; $display("%b %b %b", words[5], u.y, words[4]);
    inside_value = 1'bz;
    #1; $display("%b %b %b", words[5], u.y, words[4]);
  end
endmodule
```

```text
xz x zz
0z 0 zz
zz z zz
```

The selected bit resolves the two weak origins; removing them reveals zero then Z. Other bits/elements remain undriven. Strict slang also reports the output-port coercion warning on stderr. Matching-width/signedness/domain four-state input/output mappings include static array elements, packed parts and concatenations, with [effective wired/pull/supply kinds per bit](notes/port-kind-execution.md). [Converting integral ports](notes/converting-port-execution.md) instead retain directed strong carriers. [Static partial inout](notes/partial-inout-port-execution.md) uses identity without value carriers. Inout conversions, uwire and force-observable identity connections retain their boundaries.

## Report removed pulses

`--report-pulses` reports transitions removed by inertial delays. Save this
example as `demo.sv`:

```systemverilog
module top;
  timeunit 1ns; timeprecision 1ps;
  logic source = 0;
  wire delayed;
  assign #5 delayed = source;
  initial begin
    #6 source = 1;
    #1 source = 0;
    #5 $display("delayed=%b", delayed);
  end
endmodule
```

```sh
build/dev/src/driver/kirimasim --report-pulses demo.sv
```

```text
delayed=0
```

The one-nanosecond input pulse is shorter than the five-nanosecond delay.
At `7 ns`, a note on stderr identifies the assignment's source position:
`note: inertial delay removed a pulse at 7 ns (--report-pulses)`.
The output remains zero. Omitting the flag gives the same stdout and counters
without the pulse note.

Each differing reevaluation that successfully cancels a pending update gets
one note, including repeated cancellations at the same source position.
Continuous assignments, gates, UDPs, strength origins and delayed passive-edge
conduction use the same reporting mechanism. Identical pending updates retain
their original deadline and produce no note. Delivered updates, transport NBAs
and simulation-end cleanup also produce none. Notes use the largest exact
integer time unit from the design precision, independent of `$timeformat`.
`parse` and `--dump-sir` accept the flag without reporting pulses.

## Source initial values

`--init-values=x|zero|one|random` selects the default bits of uninitialized
four-state integral source variables and memories. For example:

```systemverilog
module top;
  logic [3:0] value;
  logic [3:0] explicit_value = 4'bxz01;
  initial $display("value=%b explicit=%b", value, explicit_value);
endmodule
```

```sh
build/dev/src/driver/kirimasim --init-values=one demo.sv
```

```text
value=1111 explicit=xz01
```

The default `x` follows the standard. Non-X modes print a note on stderr after
the version line. Explicit variable/member initializers, nets, two-state and
nonintegral values retain their normal initialization. Invalid reads, empty
queue pops and unmatched unpacked conditional elements retain their standard
defaults. Struct member defaults also apply to output formals and implicit
function return variables.

Static variables initialize once. Automatic locals initialize whenever their
declaration executes; automatic outputs and function returns receive fresh
defaults on every call. A dynamic array's `new[n](old)` preserves the copied
prefix and applies the policy only to fresh tail elements. Fork captures keep
their captured values.

`--init-values=random --seed=42` produces known random bits using a dedicated
SplitMix64 stream. Repeating the same design, options and seed reproduces its
initial values; it does not consume the design's `$random` or `$urandom`
streams. `parse` only elaborates, and `--dump-sir` shows initialization provenance
and operations without executing them. Neither prints the non-X note.

## Common input options

`-I` adds include paths, `-D` defines macros and `-y` searches module libraries.
This example uses the [user manual's sources](USER_MANUAL.md#run-your-first-simulation):

```sh
build/dev/src/driver/kirimasim --top=tb \
  -Idocs/examples/user_manual/include -DCOUNTER_WIDTH=8 \
  -y docs/examples/user_manual docs/examples/user_manual/tb.sv +cycles=6
```

```text
width=8 cycles=6
t=20 ns q=1
t=30 ns q=2
t=40 ns q=3
t=50 ns q=4
t=60 ns q=5
t=70 ns q=6
```

`settings.svh` comes from the include path; `counter.sv` is found through
the library directory. Attached and separate `-I`, `-D` and `-y` forms work;
`--libdir=<dir>` is another library spelling. Existing `+incdir+` and
`+define+` forms remain supported. `-DCOUNTER_WIDTH=8` is a compile-time
macro; `+cycles=6` is read at runtime. Bare `-DNAME` means `1`, while
`-DNAME=` is empty. For shared simulator commands, specify macro values
explicitly. See the [manual](USER_MANUAL.md#find-library-modules) for
lookup rules and the [approved contract](spec/CLI.md#21-input-passed-to-slang-as-it-is).

## Class static properties

A class needs no constructed object for its static properties. Run the original
[unused-declaration check](../tests/suite/proc/class_static_discovery_unit_unused.sv):

```sh
build/dev/src/driver/kirimasim tests/suite/proc/class_static_discovery_unit_unused.sv
```

```text
calls=2 trace=12
```

Its two static initializers run before the module's initial procedure; the
instance-field initializer does not run. Qualified, alias, inherited and static
method access use ordinary typed storage. See the [implementation and limits](notes/class-static-execution.md).
Each specialization has separate storage for the static properties it declares.
Objects of the same specialization share those properties. See also
[class objects and virtual dispatch](#class-objects-and-virtual-dispatch).

## Live runtime-process limits

```sh
build/dev/src/driver/kirimasim --max-procs=1 tests/cli/process_limit_matrix/burst_module_join_1.sv
```

```text
final=0
```

This original design attempts two children in one fork. At limit one, the
second registration is rejected before any child starts; `final` runs and the
exit code is 6, with reason `resource_limit`. The diagnostic identifies
`--max-procs=1`. Use 2 for this design to complete, or 0 to disable the limit;
the default is 1000000. Static processes do not count. Ended children return
capacity even when their records remain for descendants or pending reports.
See the [implementation, validation and limits](notes/process-limit-execution.md).

## Fixed-array ports

Fixed-array input/output and compatible net inout ports match elements in
declaration order. Connecting parent `wire [7:0] a[4:5]` to child
`input wire [7:0] p[7:6]` shares `a[4]` with `p[7]` and `a[5]` with `p[6]`;
`$left(p)` remains 7. Variable connections use the aggregate snapshot/copy
path and react to individual element changes. See the
[verification and limits](notes/fixed-array-port-execution.md), including
strengths, force/release, pulls/defaults and program origin.

## UDP inputs beyond 32

The evaluator accepts more than 32 inputs under the existing UDP rules.
For an original 33-input combinational example, run:

```sh
build/dev/src/driver/kirimasim tests/suite/nets/wide_udp_module_comb_33.sv
```

```text
zero 0
one_input 0
both 1
unknown x
dominate 0
other_zero 0
high_z x
z_zero 0
```

The [106-source evidence and limits](notes/wide-udp-inputs.md) include sequential
values and wide input transport. The 33-input `dense_udp_coverage` case passes with the [November 19 slang pin](notes/slang-e81bcd25-update.md).

## Fork declarations and parent initialization

Fork declarations initialize according to their lifetime in the parent; they
do not create children or satisfy `join_any`. Static storage is shared, and
uncaptured automatic declarations initialize per entry. Declaration-only
forks proceed without a wait. [Seventy-two original source cases and limits](notes/fork-local-declarations.md)
cover the behavior. [Automatic shared capture](notes/automatic-front-capture.md) now
runs 186 new source designs across lifetimes, types and joins; three historical
rejection checks were separately approved and migrated in `11096dc3`.
Automatic scalar/fixed-array event defaults are also implemented as described below.

## Automatic events retained after a task returns

An automatic scalar event without an initializer gets a fresh object each time
its declaration executes. Each fixed-array element gets a separate object;
ascending/descending and multidimensional shapes use the ordinary typed index
rules. Children retain their enclosing automatic extent, even after the task
returns. The original example below starts two independent task activations,
uses `join_none`, and waits for both descendants before printing the total.

```sh
build/dev/src/driver/kirimasim tests/suite/sched/automatic_event_capture_module_join_none_scalar_named_active.sv
```

```text
total=3 errors=0
```

A second original case reenters a function's two-dimensional declaration 64
times without advancing simulation time; every element starts untriggered.

```sh
build/dev/src/driver/kirimasim tests/suite/sched/automatic_event_default_function_rank2.sv
```

```text
checked=256 errors=0
```

The collector publishes complete typed roots before physical event-row growth;
container-heap and final-cleanup timing are unchanged. See [execution and
validation](notes/instruction-event-execution.md). [Event input arguments](notes/event-input-execution.md)
share the same object through synchronous/waiting calls, fixed arrays, recursion
and deferred actions. [Declaration initializers](notes/event-initializer-execution.md)
now share an existing event object for scalar values and fixed-array patterns,
including null. Static initializers run once before time zero; automatic ones
run at each declaration entry. [Automatic structure event fields](notes/automatic-struct-events.md)
use the same typed transport. Scalar event-return/conditional expressions and
the broader rebinding/comparison contract remain work.

```sh
build/dev/src/driver/kirimasim tests/suite/sched/event_initializer_capture_module_join_none_named_managed_nba.sv
```

```text
total=3 errors=0
```

## Wide L/H gate resolution

Three-state gates retain their one-sided L/H strength masks on wide resolved
nets. Both mask halves can cross word boundaries. See the
[73-case reference comparison and limits](notes/wide-gate-strength.md).
Delayed three-state outputs on resolved nets now propagate value and both side
fields as one complete state under the approved
[side-timing amendment](notes/delayed-gate-side-proposal.md); see the
[implementation](notes/delayed-gate-state-execution.md).

```systemverilog
module top;
  logic [64:0] data = '0;
  logic control = 'x;
  wire [64:0] q0, q1;
  bufif1 g0[64:0](q0, data, control);
  bufif1 g1[64:0](q1, data, control);
  assign (weak1, weak0) q0 = '0;
  assign (weak1, weak0) q1 = '1;
  initial begin
    #1; $display("%0d %0d", q0 === '0, q1 === 'x);
    data = '1;
    #1; $display("%0d %0d", q0 === 'x, q1 === '1);
  end
endmodule
```

```text
1 1
1 1
```

## Aggregate values before target effects

Ordinary aggregate assignments and NBAs capture the RHS before evaluating
runtime target selectors. This is kirimasim's approved order; IEEE leaves
the relative order open. A selector that changes the source cannot change
the already captured value. Container leaves also snapshot before later
pattern members. See the [contract and verification](notes/aggregate-value-capture.md).

```systemverilog
module top;
  typedef struct { int value; } row_t;
  row_t a[2];
  int index = 0, trace = 0;
  function automatic int choose();
    trace = trace * 10 + 2;
    return index++;
  endfunction
  function automatic row_t source_value();
    trace = trace * 10 + 1;
    index = 1;
    return '{7};
  endfunction
  initial begin
    a[0] = '{0}; a[1] = '{0};
    a[choose()] = source_value();
    $display("%0d %0d", trace, index);
    $display("%0d %0d", a[0].value, a[1].value);
  end
endmodule
```

```text
12 2
0 7
```

Runtime-selected fixed subarrays and structure elements' array members can
be whole assignment targets. Explicit automatic structures with array
members retain their existing restriction. Whole aggregates now also support
blocking intra-assignment delay/event/repeat controls through private typed
frame snapshots. See the [implementation and review evidence](notes/blocking-aggregate-timing.md).
Event-controlled NBAs use a separate pending-operation path; see
[source support and remaining boundaries](notes/event-nba-source-execution.md).

## Blocking assignment after repeated events

An intra-assignment `repeat` captures the right-hand value and evaluates
the count once. Changes to either during the wait do not change the saved
value or number of events. Zero, negative or X/Z counts wait for no events.
The count retains its width and signedness; the blocking target is selected
after waiting. See the [contract and evidence](notes/repeated-event-controls.md).
Whole fixed arrays and unpacked structures use the same timing rules, including
runtime-selected targets. Event-controlled nonblocking assignments also execute
for the [documented source subset](notes/event-nba-source-execution.md).

```systemverilog
`timescale 1ns/1ns
module top;
  bit clk = 0;
  int q = 1, data = 7, count = 2;
  always #1 clk = ~clk;
  initial begin
    q = repeat(count) @(posedge clk) data;
    $display("%0d %0t", q, $time);
    $finish(0);
  end
  initial begin #2; data = 9; count = 7; end
endmodule
```

```text
7 3
```

## Monitoring an existing queue cell

`$monitor` also displays a change to an existing queue element. This example
keeps the container handle and changes its first cell:

```systemverilog
module top;
  int values[$];
  initial begin
    values.push_back(0);
    $monitor("%0d", values[0]);
    #2 values[0] = 9;
  end
endmodule
```

```text
0
9
```

See the [verification record and limits](notes/pattern-sir-execution.md).
Source `%p`/`%0p` now support the [documented typed values](notes/source-pattern-formatting.md).
Heap-backed file-monitor combinations are
checked by [20 original source cases](notes/heap-file-monitor-lifetime.md)
(2026-10-25); callback-driven reentrant registration/reallocation and other
source contexts still need broader evidence.

## Dynamic arrays and queues

The tested language subset now uses the shared typed heap for construction,
copying, element access and queue methods. Values copied by assignment or
by-value arguments have independent elements; refs retain actual bounds and
stable cells. See the [inventory and remaining forms](P1_SUPPORT.md#dynamic-container-foundation).

```systemverilog
module top;
  int a[], q[$], last;
  initial begin
    a = new[3];
    a[1] = 7;
    q = '{4, 5};
    q[$+1] = a[1];
    last = q.pop_back();
    $display("%0d %0d %0d", a.size(), q.size(), last);
    foreach (q[i]) $display("%0d", q[i]);
  end
endmodule
```

```text
3 2 7
4
5
```

## Implicit container sensitivity

Eligible static integral containers use [typed whole-value dependencies](notes/implicit-container-execution.md).
A changed element reruns this size-reading body even though its size stays one;
equal copies do not wake it. Arming never calls the body or its source functions.

```systemverilog
module top;
  logic [7:0] q[$];
  int updates=0, n;
  always_comb begin n=q.size(); ++updates; end
  initial begin
    #1; q.push_back(8'h12);
    #1; $display("%0d %0d", n, updates);
    q[0]=8'h34;
    #1; $display("%0d %0d", n, updates);
  end
endmodule
```

```text
1 2
1 3
```

Comb/latch, leading `always @*` and direct continuous forms share the kernel.
Contributing comb/latch selects, automatic/ref bindings and other deferred forms
retain the [documented limits](P1_SUPPORT.md#dynamic-container-foundation).

## Mixed-dimension foreach

A foreach can combine fixed unpacked dimensions, dynamic arrays or queues,
and fixed packed dimensions. This example visits rows 1 then 0, each queue's
indices from 0 upwards, and each packed index from 2 down to 0:

```systemverilog
module top;
  logic [2:0] data [1:0][$];
  int bits, ones;
  initial begin
    data[1] = '{3'b101, 3'b010};
    data[0] = '{3'b111};
    foreach (data[row,item,bit_index]) begin
      bits++;
      if (data[row][item][bit_index] == 1'b1) ones++;
    end
    $display("bits=%0d ones=%0d", bits, ones);
  end
endmodule
```

```text
bits=9 ones=6
```

The outer dimensions change more slowly. Fixed ranges retain their declared
direction, including negative bounds. Legal omitted dimensions do not iterate;
for example, `foreach (a[,bit_index])` on a dynamic array of packed words
iterates only the packed index. When every variable is omitted the body does
not execute. A named dynamic dimension after an omitted dimension remains a
frontend error, as does assigning to a foreach variable.

The implementation keeps indices and each dynamic dimension's entry bound in
frames, so waits and concurrent automatic calls keep independent state.
`break` exits the whole foreach; `continue` advances the innermost named
foreach dimension. A nested user loop retains its own break/continue scope.
Resizing the iterated array during a foreach has undefined results in
IEEE 1800-2023 12.7.3; this implementation does not add a portable resize rule.
Fixed unpacked aggregate elements inside dynamic containers remain unsupported.

## Runtime array query dimensions

`$left`, `$right`, `$low`, `$high`, `$increment` and `$size` accept a
runtime dimension expression. Dimensions retain their declared bounds and
are numbered from the outermost unpacked dimension through the packed
dimensions (IEEE 1800-2023 20.7). Dynamic arrays, queues and strings use
their current length for dimension one; their empty right/high bound is -1.
A runtime dimension outside the type's range, including X/Z, returns all X.
Wide dimension values are checked before narrowing.

```systemverilog
module top;
  logic [2:-1] data[-2:0];
  initial begin
    for (int dim = 1; dim <= 2; dim++)
      $display("%0d %0d %0d", $left(data, dim), $right(data, dim), $size(data, dim));
  end
endmodule
```

```text
-2 0 3
2 -1 4
```

Fixed-dimension queries do not evaluate the queried value expression.
Dynamic dimension-one queries evaluate it once; the dimension expression
is also evaluated once. `$dimensions` and `$unpacked_dimensions` traverse
the type without reading its value, including hierarchical and nested
dynamic types.

A constant dimension that selects an inner dynamic dimension remains a
language error under 20.7.1. Runtime dimension queries on types containing
an inner dynamic or string dimension retain an explicit unsupported
diagnostic; selecting an individual subarray first avoids that boundary.
For an associative array `int ids[int]` with just the keys 9 and 12,
`$low(ids)`, `$high(ids)` and `$size(ids)` return 9, 12 and 2 respectively.

## Conditional dynamic arrays and queues

The [local conditional-container implementation](notes/container-conditional-execution.md)
supports `?:` with independent result storage. A known condition evaluates only
one branch. An unknown condition captures both values left to right; equal-length
arrays retain definitely equal whole elements and replace other elements with
their type defaults. Different lengths return empty. Integral array elements
are not merged bit by bit. This source uses the four-state default X.

```systemverilog
module top;
  logic [3:0] a[$], b[$], result[$];
  logic condition;
  initial begin
    a = '{4'd3, 4'd6};
    b = '{4'd3, 4'd7};
    condition = 'x;
    result = condition ? a : b;
    $display("%b %b", result[0], result[1]);
  end
endmodule
```

```text
0011 xxxx
```

## Runtime concatenation and queue slices

Unpacked array concatenation combines whole arrays and queues with individual
elements, and its target can be a fixed-size array, a dynamic array or a queue.
Reading a queue slice copies the retained elements; later writes
to that copy do not change the source. Bounds can be runtime expressions;
X/Z or an empty/reversed selection produces an empty queue. Slice assignment
targets remain unsupported.

```systemverilog
module top;
  int q[$], r[$];
  initial begin
    q = '{4, 7};
    r = {0, q, 9};
    q = r[1:$-1];
    q[0] = 8;
    $display("%0d %0d %0d %0d", q.size(), q[0], q[1], r[1]);
  end
endmodule
```

```text
2 8 7 4
```

A queue or dynamic array can be assigned to a fixed-size array, alone or in a
concatenation. If the number of elements differs at run time, kirimasim reports
an error, assigns nothing and goes on.

```systemverilog
module top;
  int q[$] = '{4, 7}, f[3];
  initial begin
    f = {q, 9};
    $display("%p", f);
    f = {f[1:2], f[0]};
    $display("%p", f);
    f = q;
    $display("%p", f);
  end
endmodule
```

```text
'{4, 7, 9}
'{7, 9, 4}
'{7, 9, 4}
```

The third assignment reports `the source array has not as many elements as its
fixed-size target`.

## Assignment patterns as targets

An assignment pattern on the left side gives each element of an array or
structure to the variable at its position. All values are read before the first
variable is written, so a pattern can exchange variables.

```systemverilog
module top;
  typedef int t_t[3];
  typedef struct { int n; string s; } r_t;
  int a, b, c;
  t_t arr = '{1, 2, 3};
  string t;
  r_t r = '{7, "seven"};
  initial begin
    '{a, b, c} = arr;
    $display("%0d %0d %0d", a, b, c);
    t_t'{a, b, c} = '{c, a, b};
    $display("%0d %0d %0d", a, b, c);
    r_t'{a, t} = r;
    $display("%0d %s", a, t);
  end
endmodule
```

```text
1 2 3
3 1 2
7 seven
```

The pattern can be nested, have a type in front, and stand in blocking,
nonblocking, delayed and continuous assignments, as an output or inout argument
and on an output port. Its elements need bit-stream types: a `real`, an event or a
chandle there is an error.

## Fixed array members in automatic structures

Automatic unpacked structures now support fixed leaf-array members, including
multidimensional arrays in nested records. Declaration and member defaults,
structure input/output/inout copies, returns, array-member refs and retained
fork captures use existing typed storage and element-copy rules.
See the [example and validation](notes/automatic-struct-array-members.md).
Automatic arrays of structures and fixed event-array members remain unsupported.

## Automatic structure event fields

Scalar event leaves in automatic unpacked structures now use the same typed
storage as automatic scalar events. Nested records, declaration copies and
patterns, null member defaults and input copies are supported. Fork descendants
retain their owner's record through waits and pending triggers. See the
[example and validation](notes/automatic-struct-events.md).
General event rebinding, event-bearing output/inout or return records, automatic
arrays of structures and fixed-array members remain outside this subset.

## Named-event state and function reads

An untriggered event stays false even at the largest 64-bit tick. A triggered
event is true only in its own time slot. Ordinary functions can read this state,
and explicit guards retain dependencies on function-local static events.
Implicit named-event sensitivity through functions still receives a positioned
unsupported diagnostic. [Twenty-seven new source cases and 20 kernel tests](notes/managed-event-registry.md)
cover the correction and the managed-event foundation. The later
[kernel runtime ownership checkpoint](notes/managed-event-runtime.md) adds typed
wait/trigger/monitor pins, 23 tests and 16 caught compiled faults. The subsequent
[published instruction collector](notes/instruction-event-execution.md) connects
complete native/SSA/transfer roots and automatic scalar/fixed-array declaration
defaults, with 176 source cases and 12 caught compiled faults.

## Mixed named-event waits and per-item iff

A single event control can mix named events, signal edges and expression
watches. Each item has its own optional `iff`, evaluated when that item
occurs. A false or X condition keeps the item registered; changing only
the condition does not wake the process. The first satisfied item ends
the entire wait, including other named items, subscriptions and watches.
A subsequent wait can register the same event again in the same time slot.
Programs resume in their Reactive group. [Runtime fixed-array event indices](notes/indexed-event-execution.md)
are supported in named/mixed waits, delayed targets and explicit `.triggered`.
A selected target is evaluated once at registration; null waits retain the
positioned runtime-error policy. Both C++ and the additive C ABI 0.3 entry reach
the same kernel.

```systemverilog
`timescale 1ns/1ns
module top;
  event go;
  logic enabled = 0;
  bit clk = 0;
  initial begin
    @(go iff enabled or posedge clk);
    $display("first %0t", $time);
    @(go iff enabled or posedge clk);
    $display("second %0t", $time);
  end
  initial begin
    #1; ->go;
    #1; enabled = 1;
    #1; ->go;
    #1; clk = 1;
  end
endmodule
```

```text
first 3
second 4
```


## Runtime selects inside packed members and parts

A runtime child selection now retains the boundary of its statically
selected parent. Only the valid parent bits are written; adjacent members
or packed elements stay unchanged. Compound assignments read the same
bounded parent. Slots, automatic frames and refs use the shared kernel
clipping rule; static targets also support NBA and delayed NBA capture.
The example writes only bit 7 of the low byte, preserving the upper byte.
Runtime child selects with a runtime-position parent, or with a constant
parent range outside storage, still have unsupported forms.

```systemverilog
module top;
  logic [1:0][7:0] value = 16'h5500;
  int index = 7;
  initial begin
    value[0][index+:3] = 3'b111;
    $display("%h", value);
  end
endmodule
```

```text
5580
```


## Event-NBA destinations through fixed array refs

`ref static` fixed-array arguments can now provide element and whole-array
destinations for event-controlled NBAs, including packed element selections
and typed queue values. The pending update retains its selected static target
and value after the task returns. See the
[example, validation and remaining boundaries](notes/event-nba-ref-arrays.md).

## Packed parents in event-NBA reference destinations

Event-NBAs through refs now preserve the boundary of a statically selected
packed parent. Runtime children cannot reach neighbouring members, and valid
parts retain their captured value and position after the issuer returns.
This combines with fixed-array refs and nested packed structures. See the
[example, reference checks and limits](notes/event-nba-ref-windows.md).

## Delayed streaming NBAs

Streaming targets can now use an intra-assignment delay with `<=`.
They share ordinary streaming's bit order, leftmost-source truncation,
short final block handling and two-state conversion. The right value is
computed before the delay and target selectors, each evaluated once. The
shared delayed-store path then captures each leaf; later changes do not
alter the pending update. Automatic targets, nested streaming targets and
`with` clauses retain their existing restrictions.

```systemverilog
`timescale 1ns/1ns
module top;
  logic [7:0] bytes_out[2];
  logic [15:0] data;
  initial begin
    bytes_out = '{0,0}; data = 16'h1234;
    {<<8{bytes_out}} <= #2 data;
    data = 0;
    #3; $display("%h %h", bytes_out[0], bytes_out[1]);
  end
endmodule
```

```text
34 12
```


## Whole fixed-array and structure delayed NBAs

An aggregate delayed NBA captures every element/member before scheduling
any update. Arrays map from each declaration's left bound. Changes to the
source after the statement, and returning from a calling function/task, do
not change the captured values. Structures can include fixed arrays, real
and string members. Runtime prefixes of array members of structures use
the same storage-copy mechanism as ordinary assignments.

```systemverilog
`timescale 1ns/1ns
module top;
  int a[2:1], b[0:1];
  initial begin
    a = '{0,0}; b = '{12,34};
    a <= #2 b;
    b = '{90,91};
    #1; $display("before %0d %0d", a[2], a[1]);
    #2; $display("after %0d %0d", a[2], a[1]);
  end
endmodule
```

```text
before 0 0
after 12 34
```


## Delayed NBAs with runtime targets

Delayed NBAs now support runtime fixed-array indices, packed bit and part
positions, and concatenations of those targets. The right value, target
and delay are captured when issued; later changes do not redirect the
update. Only valid bits of a partial selection are scheduled. Updates use
the issuing thread's NBA/Re-NBA set and survive its task/fork returning.
Automatic targets remain illegal. [Whole-value delayed NBAs through scalar refs](notes/delayed-ref-nba.md)
now capture static actuals, including selected fixed-array elements.
[Delayed selected ref targets](notes/delayed-ref-selections.md) also include
fixed-array formals and bounded packed bit/part selections. String-character
delayed targets remain unsupported. Event-controlled NBAs have a separate
[supported subset and remaining boundaries](notes/event-nba-source-execution.md).

```systemverilog
`timescale 1ns/1ns
module top;
  logic [64:0] words[2];
  int index = 1;
  logic [64:0] data = 65'h10000000000000001;
  initial begin
    words[0] = 0; words[1] = 0;
    words[index] <= #2 data;
    index = 0; data = 0;
    #3; $display("%h %h", words[0], words[1]);
  end
endmodule
```

```text
00000000000000000 10000000000000001
```


## Programs and the reactive region set

A [region](GLOSSARY.md#region) orders work within one simulation time, so “the same
time” does not mean module and program statements run together.

Program initial procedures and continuous assignments run in Reactive.
Their #0 delays resume in Re-Inactive, and NBAs update in Re-NBA. Calls
and fork branches inherit the executing thread's group and program origin,
including code declared in modules, packages or interfaces. In this example,
the design's NBA is processed before the program samples the input.

The last initial of each program ends its remaining descendants. Once all
programs with initials end, an implicit finish runs final procedures and
prevents the module's later `future` line. `$exit` explicitly ends the
originating program's initials and descendants; it is ignored outside a
program-initial thread. Empty programs do not force finish. Anonymous-program
subroutines are accepted, while slang keeps restrictions on outside references.
Static program signals can appear in VCD. The supported clocking subset samples `input #1step`. Concurrent assertions remain future work. [Support inventory](P1_SUPPORT.md)

```systemverilog
module top;
  logic clk = 0;
  int data = 0;
  initial begin #2; data = 5; data <= 7; clk = 1; #10; $display("future"); end
  worker p(clk, data);
endmodule
program worker(input logic clk, input int data);
  int sampled = 0;
  initial begin
    @(posedge clk);
    $display("sample %0d", data);
    sampled <= data;
    #0; $display("before Re-NBA %0d", sampled);
    #1; $display("after Re-NBA %0d", sampled);
  end
  final $display("program final");
endprogram
```

```text
sample 7
before Re-NBA 0
after Re-NBA 7
program final
```

## Writing unformatted binary words

`%u` writes 2-state data and `%z` writes 4-state data, in complete 32-bit
words, least significant word first, in native byte order. `%u` clears
X/Z; `%z` writes the VPI-style value and unknown masks. Padding above the
value's width is zero, including for signed values. Uppercase forms work too.

```systemverilog
module top;
  logic [3:0] value = 4'b1xz0;
  string format_value, result;
  int fd;
  initial begin
    fd = $fopen("binary.bin", "wb");
    $fwrite(fd, "%u%z", value, value);
    $display("bytes=%0d", $ftell(fd));
    $fclose(fd);
    format_value = "%z";
    result = $sformatf(format_value, value);
    $display("string length=%0d", result.len());
  end
endmodule
```

```text
bytes=12
string length=2
```

Files and packed destinations of `$swrite`/`$sformat` keep every byte.
SV strings cannot contain NUL, so string destinations and `$sformatf`
omit zero bytes. To retain binary data, use a file or a packed destination.
Binary input formats in `$sscanf` and `$fscanf` use the same word encoding;
see the input example below.

## Integral binary input with `$fread`

For an integral destination, `$fread` reads ceil(width/8) bytes, most
significant first. Optional start/count values do not restrict that read
(21.3.4.4); their expressions are still evaluated once left to right under
the project's argument-order rule. SIR_SPEC 8 reads an integral actual for
copy-in and finds its destination again when a positive byte result is
copied back; an index with side effects can therefore run at both phases.
Partial EOF retains unfilled bits from the copy-in value, and zero-byte input
has no copyback. The [correction rationale](notes/fread-copyback-correction.md)
explains the earlier unapproved capture-once mistake.

```systemverilog
module top;
  bit [15:0] value;
  int fd, n;
  initial begin
    fd = $fopen("bytes.bin", "wb");
    $fwrite(fd, "%c%c", 8'h81, 8'h12);
    $fclose(fd);
    fd = $fopen("bytes.bin", "rb");
    n = $fread(value, fd, 19, 0);
    $display("%0d %h", n, value);
    $fclose(fd);
  end
endmodule
```

```text
2 8112
```

For a memory destination, start/count select elements. With one remaining
fixed dimension, start is its actual index. With two or more, start is a
zero-based linear position: enumerate numerical indices low to high, with
the rightmost dimension varying fastest. The [approved implementation](notes/multidim-fread-execution.md)
also captures selected prefix indices before descriptor/start/count effects.
Dynamic memories and multidimensional structure memories remain unsupported.

## Reading unformatted binary words

`%u`/`%z` read least-significant native 32-bit words first. Omitted and
zero field width use the destination bit width rounded up to words;
positive width is transfer bits, not bytes. Bits above that width are
masked before zero extension or truncation. `%z` retains X/Z in four-state
targets; two-state targets clear unknown bits. These formats are not
plusarg conversions.

Raw whitespace and NUL are payload, including packed `$sscanf` input.
Explicit whitespace in a format still skips normally. Only complete fields
assign; a short field consumes available bytes, preserves its target, and
sets file EOF. A complete field does not look ahead to detect EOF. Width
zero is the approved project rule and differs from measured Icarus behavior.

```systemverilog
module top;
  logic [3:0] written = 4'b1xz0, loaded;
  logic [32:0] wide = '1;
  string fmt;
  int fd, count;
  initial begin
    fd = $fopen("binary.bin", "wb");
    $fwrite(fd, "%z", written);
    $fclose(fd);
    fd = $fopen("binary.bin", "rb");
    fmt = "%z";
    count = $fscanf(fd, fmt, loaded);
    $display("read=%0d value=%b bytes=%0d eof=%0d", count, loaded, $ftell(fd), $feof(fd));
    $fclose(fd);
    count = $sscanf(32'h44444444, "%4u", wide);
    $display("read=%0d low nibble=%h", count, wide);
  end
endmodule
```

```text
read=1 value=1xz0 bytes=8 eof=0
read=1 low nibble=000000004
```

## Loading memories through reference arguments

Readmem/writemem tasks accept fixed memories through `ref`, including
automatic memories, forwarded references, waiting tasks and references to
rows of multidimensional arrays. Writemem also accepts `const ref`.
Address ranges, enumeration checks and X/Z conversion use the same kernel
as direct calls.

```systemverilog
module top;
  logic [7:0] memory[2:4];
  int fd;
  task automatic load(ref logic [7:0] m[2:4]);
    $readmemh("input.mem", m);
  endtask
  function automatic void save(const ref logic [7:0] m[2:4]);
    $writememh("output.mem", m);
  endfunction
  initial begin
    fd = $fopen("input.mem", "w");
    $fwrite(fd, "12 34 56\n");
    $fclose(fd);
    load(memory);
    save(memory);
    $display("%h %h %h", memory[2], memory[3], memory[4]);
  end
endmodule
```

```text
12 34 56
```

## Seeing output while a design waits

`--autoflush` flushes stdout after each display/write/strobe/monitor task,
including file tasks directed to stdout. It defaults off and does not
change the text or scheduling. A reader can see this prompt before the
design waits for standard input:

```systemverilog
module top;
  int character;
  initial begin
    $write("ready> ");
    character = $fgetc(32'h8000_0000);
    $display("read=%0d", character);
  end
endmodule
```

```sh
printf x | build/dev/src/driver/kirimasim --autoflush demo.sv
```

```text
ready> read=120
```

## Choosing what `$stop` does

```systemverilog
module top;
  initial begin
    $display("before");
    $stop(1);
    $display("after");
  end
  final $display("final");
endmodule
```

With `--stop=ignore`, the output is:

```text
before
after
final
```

The default `--stop=finish` omits `after` and exits with code 0;
`--stop=error` does the same with code 1. Both keep the reason `stop`.
Ignored calls still print their call-site report when their argument is
1 or 2; argument 2 requests statistics at the eventual end of the run.

## Limiting wall-clock time

```systemverilog
module top;
  int count;
  initial forever count++;
  final $display("final");
endmodule
```

```sh
build/dev/src/driver/kirimasim --max-wall-time=1 --max-steps=0 demo.sv
```

The output is `final`, and the exit code is 4, with reason `wall_time_limit`.
The budget is a whole number of seconds from the start of simulation;
compilation is excluded and 0 disables it. `--max-time-ok` does not change
that code. The kernel checks before events, and tier 1 checks at branches,
including static initialization. This does not preempt a blocking host
operation. Final procedures run to completion without the expired budget.

## Enum steps computed at run time

`next(n)` and `prev(n)` accept a variable count and follow declaration order,
wrapping around the ends. Calling them returns a value and leaves the receiver
unchanged.

```systemverilog
module top;
  typedef enum bit [7:0] {IDLE = 1, RUN = 5, DONE = 9} state_t;
  state_t state, advanced, previous;
  int unsigned steps = 2;
  initial begin
    state = IDLE;
    advanced = state.next(steps);
    previous = state.prev(steps);
    $display("next=%s prev=%s original=%s",
             advanced.name(), previous.name(), state.name());
  end
endmodule
```

```text
next=DONE prev=RUN original=IDLE
```

The count is converted to 32-bit `int unsigned` before stepping, including for
negative or wider arguments. Zero keeps a valid current member; a value outside
the enum's members returns the base type's default initial value. The receiver
and count are evaluated once each, left to right. See
[value semantics, section 7.7](spec/VALUE_SEMANTICS.md#77-enumerated-types).

## Streaming into targets wider than 64 bits

Streaming assignment targets support packed values, fixed unpacked arrays and
structures beyond 64 bits. This example splits 128 bits into bytes, reverses
their order with `<<8`, and then schedules a nonblocking assignment.

```systemverilog
module top;
  timeunit 1ns;
  timeprecision 1ns;
  typedef logic [7:0] byte_t;
  logic [127:0] payload;
  byte_t bytes [0:15];
  initial begin
    payload = 128'h00112233445566778899aabbccddeeff;
    {>>{bytes}} = payload;
    $display("forward %h %h", bytes[0], bytes[15]);
    {<<8{bytes}} = payload;
    $display("reverse %h %h", bytes[0], bytes[15]);
    {>>{bytes}} <= payload;
    payload = '0;
    #1;
    $display("nba %h %h", bytes[0], bytes[15]);
  end
endmodule
```

```text
forward 00 ff
reverse ff 00
nba 00 ff
```

The nonblocking assignment captures the right-hand value before `payload`
changes. Four-state destinations retain X and Z; two-state destinations convert
them to zero. Arrays follow foreach order and structures follow member
declaration order. Slice sizes must be constant. Automatic variables cannot be
nonblocking assignment targets. Dynamic containers and ranges such as
`{>>{a with [0 +: n]}}` came [later](notes/stream-ranges-proposal.md). The
required P1 subset follows
[P1_SCOPE](spec/P1_SCOPE.md). See
[value semantics, section 8](spec/VALUE_SEMANTICS.md#8-not-confirmed-to-be-written-later)
for the handling of a final short slice.

## Scan formats computed at run time

`$sscanf` and `$fscanf` accept formats held in strings or packed integral values,
including array elements and function results. This example creates
`scan-input.txt` in the working directory.

```systemverilog
module top;
  string formats [2];
  int value, matched, fd;
  initial begin
    formats[0] = "%d";
    formats[1] = "%h";
    for (int i = 0; i < 2; i++) begin
      matched = $sscanf("10", formats[i], value);
      $display("string %0d %0d", matched, value);
    end
    fd = $fopen("scan-input.txt", "w");
    if (fd == 0) $fatal(1, "cannot open scan-input.txt for writing");
    $fwrite(fd, "10 10");
    $fclose(fd);
    fd = $fopen("scan-input.txt", "r");
    if (fd == 0) $fatal(1, "cannot open scan-input.txt for reading");
    for (int i = 0; i < 2; i++) begin
      matched = $fscanf(fd, formats[i], value);
      $display("file %0d %0d", matched, value);
    end
    $fclose(fd);
  end
endmodule
```

```text
string 1 10
string 1 16
file 1 10
file 1 16
```

The return value counts successfully assigned outputs; remaining outputs keep
their values. An X/Z-containing packed format returns -1 without assigning
outputs or consuming file input. A runtime format with too few outputs warns
and stops before the missing conversion. An unsupported conversion or a
conversion incompatible with its output type ends the run with a diagnostic
and exit code 2. Constant formats are still checked at elaboration.

Supported scan conversions are `%b`, `%o`, `%d`, `%h`/`%x`, `%c`, `%s` and
`%f`/`%e`/`%g`, with field widths, assignment suppression and `%%`.
See [system tasks, section 6.3](spec/SYSTEM_TASKS.md#63-input)
and [SIR implementation limits](spec/SIR_SPEC.md).

## String formats computed at run time

`$sformat` and `$sformatf` accept a runtime string or packed format, including
function results. Only the format argument is interpreted; a string value
containing `%` is printed as data.

```systemverilog
module top;
  string fmt, written, returned;
  initial begin
    for (int i = 0; i < 2; i++) begin
      fmt = i == 0 ? "%0d" : "%04h";
      $sformat(written, fmt, 10);
      returned = $sformatf(fmt, 10);
      $display("%s|%s", written, returned);
    end
  end
endmodule
```

```text
10|10
000a|000a
```

Numeric, string and real conversions use the existing format rules. `%t` uses
the caller's time unit and `$timeformat`; `%m` and `%l` use the calling scope
and cell. Missing values print nothing and extra values are ignored, with one
warning per call site. All supplied values are evaluated, including extra ones.
Invalid formats and incompatible types end with a diagnostic and exit code 2.
X/Z-containing packed formats remain unsupported. `%p`/`%0p` accept the
[documented typed values](notes/source-pattern-formatting.md). Constant formats
retain elaboration checks. See [system tasks, section 3.13](spec/SYSTEM_TASKS.md#313-formatting-to-strings).

## Plusarg formats computed at run time

`$value$plusargs` accepts a runtime string or packed integral format, including
function results. Here the same call site reads the first `+count=42` argument
as decimal and then hexadecimal.

```systemverilog
module top;
  string fmt;
  int value, matched;
  initial begin
    for (int i = 0; i < 2; i++) begin
      fmt = i == 0 ? "count=%d" : "count=%h";
      matched = $value$plusargs(fmt, value);
      $display("%0d %0d", matched, value);
    end
  end
endmodule
```

Run with `build/dev/src/driver/kirimasim demo.sv +count=42 +count=99`:

```text
1 42
1 66
```

The first matching plusarg wins. If none matches, the call returns 0 and leaves
the output unchanged; functions in its output indices are not called. Supported
formats and conversions follow [system tasks, section 9](spec/SYSTEM_TASKS.md#9-plusargs).
Invalid runtime formats and incompatible output types end with a diagnostic and
exit code 2. Packed formats containing X/Z bits and formats with `%%` before
the conversion remain unsupported.

## A for loop with no condition

An omitted condition in `for (;;)` keeps the loop running until control leaves
it, for example through `break`.

```systemverilog
module top;
  timeunit 1ns;
  timeprecision 1ns;
  int ticks;
  initial begin
    ticks = 0;
    for (;;) begin
      #1;
      ticks++;
      if (ticks == 3) break;
    end
    $display("ticks %0d", ticks);
  end
endmodule
```

```text
ticks 3
```

For loops that do not advance simulation time, `--max-steps=<n>` bounds execution.
See the [CLI specification](spec/CLI.md) for limits and exit codes.

## Runtime bounds warnings

`--bounds-check=warn` reports indices that are out of range or contain X/Z,
including a part-select that only partly overlaps the value.

```systemverilog
module top;
  logic [7:0] value = 8'ha5;
  logic [3:0] selected;
  int index = 6;
  initial begin
    for (int repeat_count = 0; repeat_count < 2; repeat_count++) begin
      selected = value[index +: 4];
      $display("%b", selected);
    end
  end
endmodule
```

```text
xx10
xx10
```

Run with `build/dev/src/driver/kirimasim --bounds-check=warn demo.sv`.
Standard error gives one warning at the select's position, then a summary
counting two invalid accesses at one source position. The same program with
`--bounds-check=off` (the default) has the same design output and event counts.
The check covers packed reads/writes, fixed unpacked arrays, automatic/ref
storage and NBA targets. Warnings are counted per read/write access; a compound
update can include both a read and a write. See [CLI.md](spec/CLI.md) and
[value semantics, section 3.11](spec/VALUE_SEMANTICS.md).

## Minimum, typical and maximum delays

```systemverilog
module top;
  timeunit 1ns;
  timeprecision 1ns;
  initial begin
    #(2:5:9);
    $display("delay %0d", $time);
  end
endmodule
```

Run this example with `--mintypmax=min`, `--mintypmax=typ` or
`--mintypmax=max` to print `delay 2`, `delay 5` or `delay 9`, respectively.
The default is `typ`. See the [CLI specification](spec/CLI.md) and
[scheduler specification](spec/SCHEDULER_SPEC.md).

## Runtime array methods

Fixed arrays, dynamic arrays and queues share `sum`, `product`, `and`, `or`,
`xor`, `sort`, `rsort`, `reverse`, `min`, `max`, the locators (`find` and the
others) and `map`. Associative arrays have all of these but the ordering
methods. `item.index` is the index, or the key, of the element:

```systemverilog
module top;
  int a[];
  int smallest[$];
  initial begin
    a = '{8, 3, 6, 3};
    $display("sum %0d", a.sum());
    smallest = a.min() with (-item);
    $display("chosen %0d %0d", smallest.size(), smallest[0]);
    a.sort();
    $display("sorted %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    a = a.map with (item * 10 + item.index);
    $display("mapped %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
  end
endmodule
```

```text
sum 20
chosen 1 8
sorted 3 3 6 8
mapped 30 31 62 83
```

Min/max return source elements, not keys, and return just one on ties.
Their keys can have effects; the receiver is snapshotted first. Ordering
requires pure keys and retains cell references while moving values.
See the [tested contract and limitations](notes/runtime-array-methods.md),
including empty reductions, unknown comparisons and parameter folding.

## Assignment-pattern formatting

`%p` prints the supported typed value as an assignment pattern; `%0p` omits
record member names recursively. Literal and runtime string/packed formats
use the same renderer. For example:

```systemverilog
module top;
  typedef struct { int value; string label; } item_t;
  item_t item;
  int values[];
  string fmt, text;
  initial begin
    item.value = 7; item.label = "ok";
    values = new[2]; values[0] = 3; values[1] = 4;
    $display("%p", item);
    $display("%0p", item);
    fmt = "%p";
    text = $sformatf(fmt, values);
    $display("%s", text);
  end
endmodule
```

kirimasim prints:

```text
'{value:7, label:"ok"}
'{7, "ok"}
'{3, 4}
```

Field spaces follow the documented project form; portable tests should compare
pattern values without requiring those spaces. Supported scalar fields read
legally in active object methods can also be formatted. For [class handles](spec/SYSTEM_TASKS.md#39-p-and-0p),
`%p` prints `Item@1` for every alias of the first `Item` object and `null` for a null handle.
Limits remain for associative storage, untagged unpacked unions and
object-dependent observers. See [source formatting](notes/source-pattern-formatting.md).

## First VPI subset

`kirimasim --vpi=./plugin.vpi design.sv` enables registered tasks/functions, static
numeric reflection, variable writes and supported callbacks. Build plugins against
the independent public `vpi_user.h`. See [execution and boundaries](notes/vpi-execution.md)
for loading, commands and parse/compiletf behavior. [Whole-net writes](notes/vpi-net-write-execution.md)
add immediate point-net deposits and force/release on registered scalar/packed nets.
[Immediate and delayed deposits](spec/VPI_SPEC.md#values-delay-modes-and-scheduled-events-p56-slice-2) work on writable nets and, as force and release do, on their [parts and elements](spec/VPI_SPEC.md#parts-of-nets-elements-and-strengths). Passive deposits remain outside this subset. The [cocotb 2.1.0 tests](notes/p5-uvm-bringup.md#foreign-integration) exercise a broader subset added in P5.

## Captured strength output

`%v` preserves a net's complete strength interval. This example prints `We1`,
`St0`, then `We1`: release reads the current underlying weak driver immediately.

```systemverilog
module top;
  wire value;
  assign (weak1, weak0) value = 1'b1;
  initial begin
    #1;
    $display("%v", value);
    force value = 1'b0;
    $display("%v", value);
    release value;
    $display("%v", value);
  end
endmodule
```

Known multi-rank intervals keep both endpoints (`[3,6]` prints `631`), and
vectors join most-significant-first tokens with `_`. Non-net integral
expressions have Strong fallback. Runtime formats retain net provenance;
format width applies to the whole joined string. Pinned slang rejects literal
`%v` widths, including `%0v`. See the [scope and validation](notes/strength-format-execution.md).

## Scalar specify module paths

A [path deadline](GLOSSARY.md#path-deadline) controls when a computed output becomes
visible, which differs from delaying the computation itself.

The [first subset](notes/specify-execution.md) applies ordinary module-path timing without an opt-in. This example prints `0`, then `1`: the visible output keeps its committed value until the three-tick deadline.

```systemverilog
`timescale 1ns/1ns
module delay_cell(input wire a, output wire q);
  assign q = a;
  specify (a => q) = 3; endspecify
endmodule
module top;
  logic a = 0;
  wire q;
  delay_cell u(a, q);
  initial begin
    #5 a = 1;
    #1 $display("%b", q);
    #3 $display("%b", q);
  end
endmodule
```

Scalar four-state input nets and wire/tri outputs with one ordinary fixed-strength functional driver are supported. Delay lists of 1/2/3/6/12 values, specparams, min/typ/max and unconditional edge qualification are included. Polarity/data annotations do not execute the functional computation. Simple [state-dependent paths](notes/specify-state-execution.md) also execute:

```systemverilog
module conditional_cell(input wire a, mode, output wire q);
  assign q = a;
  specify
    if (mode) (a => q) = 3;
    ifnone (a => q) = 7;
  endspecify
endmodule
```

The condition's LSB enables the three-tick path for 1/X/Z and disables it for 0;
the seven-tick fallback applies only when every condition for that declared
source/destination pair is disabled. Conditions are read at changed functional
arrival. A condition-only change does not retime pending output. A local static
integral expression and constant selections are supported. P6 added vector terminals, conditional edge-sensitive paths, pulse control, SDF annotation and timing checks. Passive paths remain unsupported. [P6 limits](notes/p6-timing-plan.md)

## Clocks of concurrent properties

A concurrent property can be clocked by any clocking event of one kind (16.5, 16.16):

| Clock | Example |
| --- | --- |
| An edge or any change, also of a vector or a bit | `@(negedge clk)`, `@(edge clk)`, `@(state)` |
| A condition | `@(posedge clk iff en)`: `en` has its value at the edge |
| Several terms | `@(posedge clk or negedge rst_n)` |
| A named event | `@(sampled)` |
| A clocking block | `@(cb)`, or its name in `default clocking` |
| The global clock | `@$global_clock`, with `global clocking @(clk1 or clk2); endclocking` |

```systemverilog
module top;
  logic clk = 0, req = 0, ack = 0;
  clocking cb @(negedge clk);
    input req, ack;
    property answered; req |=> ack; endproperty
  endclocking
  assert property (cb.answered) $display("%0t pass", $time);
    else $display("%0t fail", $time);
  assert property (@(cb) cb.ack |-> $past(req));
  always #5 clk = !clk;
  initial begin
    #7 req = 1;
    #10 req = 0; ack = 1;
    #10 ack = 0;
    #10 $finish;
  end
endmodule
```

`cb.ack` in a property is the value that the block sampled, which must be sampled with `#1step`; another skew is an error. Not supported: a sampled-value function of such an input. [Rules](spec/ASSERTION_COVERAGE_SPEC.md)

### The next tick of the global clock

`$future_gclk(e)` is the value that `e` will have at the next tick of the global clock. `$rising_gclk`, `$falling_gclk`, `$steady_gclk` and `$changing_gclk` compare it with the value now (16.9.4). They make a check of stability shorter than one that looks back:

```systemverilog
module top;
  bit fast, clk;
  bit [7:0] data;
  global clocking @(posedge fast); endclocking

  // The data change only just before a rising edge of clk.
  stable: assert property (@$global_clock $changing_gclk(data) |-> $rising_gclk(clk))
    else $display("%0t data changed", $time);

  always #5 fast = !fast;
  initial begin
    #12 clk = 1; data = 1;
    #10 clk = 0;
    #10 clk = 1; data = 2;
    #10 data = 3;
    #20 $finish;
  end
endmodule
```

It prints `45 data changed`: the tick at 35 has the last sample before the change, and the one at 45 shows it. The result and the action come at that later tick. These functions stand only in properties and sequences, and not beside match items. [Rules](spec/ASSERTION_COVERAGE_SPEC.md#global-clocking-p16-m1)

### Several clocks

The parts of a property or a sequence can be on different clocks, up to 64 (16.13). `##1` and `|=>` then wait for the first edge of the next clock after this one, and `##0` and `|->` also take an edge at the same time. `matched` tells one clock what a sequence on another did since its last edge (16.13.5):

```systemverilog
module top;
  bit fast, slow, req, ack;
  sequence sent; @(posedge fast) req ##1 !req; endsequence

  // A request on `fast`, then an answer at the next edge of `slow`.
  cover property (@(posedge fast) $rose(req) ##1 @(posedge slow) ack)
    $display("%0t answered", $time);
  // `sent` has ended on `fast` since the last edge of `slow`.
  assert property (@(posedge slow) sent.matched |-> ack)
    else $display("%0t sent without an answer", $time);

  always #5 fast = !fast;
  always #15 slow = !slow;
  initial begin
    #12 req = 1;
    #10 req = 0; ack = 1;
    #30 ack = 0; req = 1;
    #10 req = 0;
    #50 $finish;
  end
endmodule
```

It prints `45 answered` and `75 sent without an answer`. A clock goes on to what follows it, except out of parentheses and named sequences: in `@(posedge c) a ##1 @(posedge d) b |=> x`, `x` is on `d`. Clocks that tick one after the other in one time step count as simultaneous. [Rules](spec/ASSERTION_COVERAGE_SPEC.md#several-clocks-p16-m5)

### Aborts between clock edges, recursion and results of sequences

`accept_on (e) p` ends the check of `p` with success as soon as `e` is true, and `reject_on (e) p` with failure. Unlike `sync_accept_on` and `sync_reject_on` they need no clock edge (16.12.14). A property may instantiate itself, one tick later or more (16.12.17), and a sequence gives values back through `local output` and `local inout` arguments (16.8.2):

```systemverilog
module top;
  bit clk, rst, start, valid;
  bit [7:0] data;

  // p holds from now on. Each instance checks p, and begins the next one.
  property stays(p); p and (1'b1 |=> stays(p)); endproperty
  // Gives the caller the data of the transfer.
  sequence transfer(local output bit [7:0] got);
    start ##[1:3] (valid, got = data);
  endsequence
  property kept;
    bit [7:0] first;
    @(posedge clk) transfer(first) |=> accept_on (rst) stays(data == first);
  endproperty
  hold: assert property (kept) else $display("%0t data changed", $time);

  always #5 clk = !clk;
  task send(bit [7:0] value);
    start = 1; #10 start = 0;
    valid = 1; data = value; #10 valid = 0;
  endtask
  initial begin
    #1 send(7);
    #20 rst = 1;           // between two edges of clk
    #1 rst = 0; data = 0;  // so the change of data is no error
    #9 send(9);
    #20 data = 8;
    #10 $finish;
  end
endmodule
```

It prints `95 data changed`. Without `accept_on` the first transfer fails too, at 45. An instance of a recursive property passes its arguments on, in any order, or new values. [Rules](spec/ASSERTION_COVERAGE_SPEC.md#asynchronous-aborts-recursion-and-output-arguments-p16-m6)

## Assertions started by procedures

| Form | What it does |
| --- | --- |
| `assert`, `assume` or `cover` of a property in a procedure (16.14.6) | Each time the statement is reached, one attempt begins at the next clock event. The clock comes from the property, the procedure or `default clocking` |
| Automatic variables and `const'(e)` in such a property | They keep the value they had when the statement was reached |
| `expect` (16.17) | The process waits until one attempt succeeds or fails |
| `@(seq)`, `seq.triggered` (9.4.2.4, 16.13.6) | Waits for the end of a match of a sequence, or asks whether one ended in this time step |
| `$inferred_clock`, `$inferred_disable` (16.14.7) | Defaults of formal arguments of properties and sequences |

```systemverilog
module top;
  bit clk, req, ack, stop;
  bit [3:0] data;
  sequence handshake; @(posedge clk) req ##1 ack; endsequence

  always @(posedge clk)
    for (int i = 0; i < 2; i++)
      if (req) sent: assert property (data[i] |=> ack)
        $display("%0t bit %0d", $time, i);

  initial begin
    expect (@(posedge clk) disable iff (stop) req ##[1:3] ack) $display("%0t answered", $time);
      else $display("%0t no answer", $time);
    @handshake $display("%0t handshake", $time);
  end

  always #5 clk = !clk;
  initial begin
    #2 req = 1; data = 3;
    #10 ack = 1;
    #20 $finish;
  end
endmodule
```

When a procedure runs twice in one time step, as an `always_comb` can, the second run removes the assertions that the first one left, so a glitch does not fail. A `disable` that names the assertion removes them too.

Not supported: automatic variables of a type that is not integral, automatic variables in `disable iff`, and `triggered` of a sequence in `always_comb`, a continuous assignment or a port connection. [Rules](spec/ASSERTION_COVERAGE_SPEC.md)

## Checkers

| Form | What it does |
| --- | --- |
| `checker … endchecker` and its instances in modules, interfaces, programs, packages, generate blocks and other checkers (17.2, 17.3) | The checker runs beside the design, after it in each time step |
| An instance in a procedure (17.3) | Its assertions start when the procedure reaches the instance. Everything else in it is there at all times |
| `output` arguments, variables, functions, `always_ff`, `always_comb`, `always_latch`, `initial`, `final`, covergroups (17.2, 17.5, 17.6) | As in a module; `always_ff` reads the values that the variables had before the time step |
| `event clk = $inferred_clock`, `logic rst = $inferred_disable` (17.4) | The clock and the disable condition of the place of the instance |
| Free variables: `rand` and `rand const` (17.7) | Random values. Before each check, those that no statement assigns get new values for which the `assume` properties hold, if they are found |

```systemverilog
checker handshake(logic req, logic ack, event clk = $inferred_clock,
                  output int answered = 0);
  always_ff @clk if (req && ack) answered <= answered + 1;
  reply: assert property (@clk req |-> ##[0:3] ack)
    else $display("%0t no answer", $time);
endchecker

module top;
  bit clk, req, ack;
  int count;
  default clocking @(posedge clk); endclocking
  handshake h(req, ack, , count);
endmodule
```

A free variable stands for any value. Here `slot` names any of 16 places, and the
assumption keeps the places apart that are not in use:

```systemverilog
checker any_slot(bit clk, bit [15:0] used, output bit [3:0] chosen);
  rand bit [3:0] slot;
  in_use: assume property (@(posedge clk) used != 0 |-> used[slot]);
  assign chosen = slot;
endchecker
```

For up to 12 bits, values are found whenever they exist. With more bits, up to
1,024 random values are tried, so that `wide == sum + 1` for a `rand int wide` is
likely to fail. Free variables of enumerations and of types that are not integral
are not supported. Checkers are not in code coverage and not visible through VPI.
