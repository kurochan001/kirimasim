# Changelog

[日本語](CHANGELOG.ja.md)

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- `--no-concurrent-assertions` skips concurrent checks and reports how many sites were omitted, including on a run from saved SIR (#488).
- `--compat=vcs` and `--compat=all` now warn about implicit static initializers and accept a message literal as the first argument to a run-time `$fatal` (#490, #491).
- `--vpi-default` selects the compatibility mode for VPI calls whose edition was left open at compile time (#272).
- When a task or function receives a fixed-size unpacked array element by `ref`, `vpiActual` on the argument of a running VPI call returns that element (#480).

### Changed

- Fork branches now reuse process frames with less setup and skip cleanup for inactive monitors (#241).
- Building and testing now require Python 3.12 or later, up from 3.10 (#483).
- Updated libffi for DPI-C from 3.8.2 to 3.8.3 (#484).

### Fixed

- A static island can now use level functions when it reads a one-element unpacked array of up to 64 bits. This fixes an internal error in `--tier-check` (#486).
- VPI now returns the enclosing instance for `vpiParent` and the full port name for `vpiFullName` on interface, modport and `ref` ports (#481).

## [0.7.6] - 2027-01-01

The release archives now include a tool to merge coverage across runs. The simulation result file groups errors by location. Constraints support random variables wider than 64 bits. Check the search order for quoted includes (#459) and the prototypes of methods imported by modports (#468) when upgrading.

### Added

- The simulation result file lists up to 100 error locations with their first message, time and report count in `error_places` ([CLI](docs/spec/CLI.md) 2.8, #471).
- The Linux and macOS release archives include `share/kirimasim/tools/merge_coverage.py` to combine coverage from multiple runs ([user manual](docs/USER_MANUAL.md#merge-coverage), #473).
- Random variables and the values in constraints may have more than 64 bits: `rand bit [511:0] data;` with constraints on its bits, comparisons, sums, shifts, `inside` and `unique`, also in structures and arrays and with `std::randomize` (#349; [RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md)). Products, `dist` and functions over such values are still reported as unsupported.
- Coverpoints of more than 64 bits may have `default` and transition bins (#349; [ASSERTION_COVERAGE_SPEC](docs/spec/ASSERTION_COVERAGE_SPEC.md)).
- Bins may read values of the run: arguments of the covergroup that are not constant, as in `g = new(cfg.lo, cfg.hi);`, and constants of an object that `new` sets. This holds for values, ranges, wildcard patterns, set expressions as in `bins b[] = q;`, `with` clauses, also ones that call methods of the object, sizes of arrays, and the items of transitions and their repetitions, in `bins`, `ignore_bins`, `illegal_bins` and `default` bins; each construction lays out its own bins. The bins of crosses may do so, too, in `intersect` lists, `with` clauses, set expressions and `matches` counts (#433; [ASSERTION_COVERAGE_SPEC](docs/spec/ASSERTION_COVERAGE_SPEC.md)).
- Functions, methods and interface functions may return queues, dynamic arrays and associative arrays of an unpacked structure, and so the set expression of a cross may be a function that returns its `CrossQueueType` (#442; [SIR_SPEC](docs/spec/SIR_SPEC.md)).
- Queues, dynamic arrays and associative arrays of an unpacked structure may be members of structures and elements of fixed-size arrays, at any depth, as in `struct {int k; item_t c[$];} p[2], q[$];`, also in classes, arguments, results, patterns and mailboxes, and through VPI (#299; [SIR_SPEC](docs/spec/SIR_SPEC.md) 4.2).
- A random variable may be the index of an array in a constraint, as in `row == open_row[bank]`, or the position of a select in a packed value: the solver chooses the index and the element together, and the index stays inside the array (#397; [RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md)).
- `$load_coverage_db` adds the covergroup counts of a coverage file, which an earlier run of the same design has written, to those of the run ([ASSERTION_COVERAGE_SPEC](docs/spec/ASSERTION_COVERAGE_SPEC.md)).
- A message of a mailbox may be a fixed-size array or a structure with such arrays as members, as in `mailbox #(struct {int n; byte data[4];})` (#412; [SIR_SPEC](docs/spec/SIR_SPEC.md) 7.8).
- The terminals of a timing check may be variables, as in a module with `input var logic d` or `input var bit d`, also with `--negative-timing-checks=on`; `vpi_handle` gives the path and timing check terminals of a variable (31.2, 37.17; #274; [SIR_SPEC](docs/spec/SIR_SPEC.md), [VPI_SPEC](docs/spec/VPI_SPEC.md)).
- `--libmap=<file>` reads library map files, which put source files into named libraries, and `-L <library>` gives an order in which to search them (33.3, 33.8.1; #231; [CLI](docs/spec/CLI.md) 2.1).
- `--stop=suspend` makes `$stop` suspend the run until the standard input has a line `continue`, which goes on at the same time, or `finish` (20.2, #233; [CLI](docs/spec/CLI.md) 2.2). A VPI application hears of both with `cbEnterInteractive` and `cbExitInteractive`.
- `--isystem=<dir>` names the directories in which `` `include <file> `` finds files (22.4), and `--keywords=<version>` the default set of keywords (22.14) of all files, or with `+<pattern>` of some, as `--keywords=1364-2005+*.v` (#233; [CLI](docs/spec/CLI.md) 2.1).
- With `--uvm-dpi`, `uvm_hdl_check_path`, `uvm_hdl_read`, `uvm_hdl_deposit`, `uvm_hdl_force` and `uvm_hdl_release` find members of packed structures, as `top.dut.ctrl.mode`, and part-selects, as `top.dut.w[5:2]` (#457; [CLI](docs/spec/CLI.md) 2.3).
- `$system` runs a command of the host when the run has `--allow-system`; without the option a call ends the run with an error (20.17.1; [SYSTEM_TASKS](docs/spec/SYSTEM_TASKS.md) 10.5).
- `std::randomize` takes arrays, queues, unpacked structures and class handles, as in `std::randomize(row, cfg) with { foreach (row[i]) row[i] inside {[0:cfg.max]}; }` ([RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md)).
- `randcase` takes weights wider than 32 bits (18.16; [SYSTEM_TASKS](docs/spec/SYSTEM_TASKS.md), 13.3).
- A subroutine that a sequence match item calls may have `ref` arguments, as in `(a ##1 b, note(count))` with `function automatic void note(ref int n)` (16.11).
- `$countbits`, `$countones`, `$onehot`, `$onehot0` and `$isunknown` take queues, dynamic and associative arrays, strings, and structures that have them (20.9).
- Queues, dynamic arrays and associative arrays may have fixed-size arrays of strings, reals, class handles, virtual interfaces and other containers as elements, as in `string names[$][3]`, `real m[string][2]` or `int q[$][2][$]` (#412; [SIR_SPEC](docs/spec/SIR_SPEC.md) 5.8).
- `rand_mode` takes one element of a random array, as in `p.data[3].rand_mode(0)`: the element keeps its value while the others are randomized (18.8, #461; [RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md)).
- Static properties may be `rand` or `randc`: one variable, one mode and one permutation for all objects of the class, and `randomize(s)` takes a static property (18.4.2, 18.6.3, 18.8, 18.11; #462; [RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md)).
- `e.triggered`, of an event or of a sequence, may be read in a continuous assignment, in the actual of an input port, in `always_comb` and `always_latch` with the functions that they call, and under `@*` (9.2.2.2, 15.5.3, 16.13.6; #463; [SCHEDULER_SPEC](docs/spec/SCHEDULER_SPEC.md) 9.5).
- Assertions take operands and local variables of types `real`, `realtime` and `shortreal`, as in `(1, t = $realtime) |=> ($realtime - t) inside {[9.9:10.1]}` and `$past(voltage) < 1.8`, with the functions of 20.5 and 20.8, and an assertion in a procedure keeps such values (16.5.1, 16.10, 16.14.6.1; #465; [ASSERTION_COVERAGE_SPEC](docs/spec/ASSERTION_COVERAGE_SPEC.md)).
- A DPI-C function imported with `pure` can be called in an assertion and in a sampled value function (16.6, 35.5.2; #466; [ASSERTION_COVERAGE_SPEC](docs/spec/ASSERTION_COVERAGE_SPEC.md)).

### Changed

- A run that asks Z3 nothing no longer prepares it at the start, which took about 3 ms ([SPEEDUPS](docs/SPEEDUPS.md#random-values)).
- Arrays of bins that share out many values, as `bins page[8] = {[256:65535]}`, are sampled much faster: 30 times fewer instructions in a test bench with four covergroups ([SPEEDUPS](docs/SPEEDUPS.md#bins-with-many-values)).
- `randomize()` with at most 16 constrained random bits keeps the list of legal combinations and draws from it again while the constraints and the state that they read stay the same: 6 times fewer instructions in a test bench with ten kinds of random objects. The values for a seed do not change ([SPEEDUPS](docs/SPEEDUPS.md#random-values)).
- A test bench with many concurrent assertions takes about 20% fewer instructions, and less memory ([SPEEDUPS](docs/SPEEDUPS.md#states-of-assertions)).
- Reading and writing the properties of objects is faster: about 20% fewer instructions in test benches made of classes, also with UVM ([SPEEDUPS](docs/SPEEDUPS.md#properties-of-objects)).
- Calls of methods and the use of handles are faster: about 30% fewer instructions in the same test benches ([SPEEDUPS](docs/SPEEDUPS.md#calls-of-methods)).
- An entry in the middle of a large queue, or a new index between others in a large associative array, no longer moves all entries on one side: filling an associative array with a million scattered indices takes 4.0 s instead of 23.9 s (#437, [SPEEDUPS](docs/SPEEDUPS.md#entries-in-the-middle-of-large-containers)).

### Fixed

- The VPI header selects the 2012 entry points for 1800-2017 and 1800-2023 and rejects conflicting version selectors (#479).
- In VPI 1800-2005 and 1800-2009 modes, `vpiInterfaceDecl` iteration now covers class definitions and returns references (#478).
- `vpi_get(vpiCompatibilityMode, NULL)` now reports the selected IEEE 1364, IEEE 1800-2005 or IEEE 1800-2009 mode (#477).
- An I/O declaration whose expression is a virtual interface variable now reports `vpiUndefined` for `vpiDirection` (#476).
- Forcing a net that controls a `tranif` or `rtranif` switch no longer forces the output port driving it when the net has no other driver.
- In a VPI system call, a `ref` port belongs to the instance that declares it, even when another instance holds the actual variable. Signals reached through interface ports and whole `ref` arguments of tasks and functions give reference objects too ([VPI_SPEC](docs/spec/VPI_SPEC.md), #475).
- The conditional operator works on queues and dynamic arrays of a structure that has a fixed-size array member, as `q = c ? a : b;`; it ended in an internal error of the SIR verifier (#443).
- It works on those of a structure that has a bounded queue as a member, too, as `struct {int n; int c[$:3];}`; it ended in an internal error of the SIR verifier (#445).
- An array of transition bins over an item alone with a range of repetitions from 1, as `bins t[] = ([0:2] [*1:2]);`, compiles; it ended in an internal error of the SIR verifier. It has a bin for each value, too (#439).
- A wildcard bin over an array, as `wildcard bins w[] = SET;`, leaves out the elements that the coverpoint does not hold, with a warning, as one over a list does. It took their low bits (#440).
- The constructor of a covergroup evaluates every actual argument. It left out those whose formals are strings, arrays, structures, handles or vectors wider than 64 bits, so a function that such an actual calls did not run (#441).
- An array of default bins of size 0, as `bins d[0] = default;`, is an error like one of value bins; compiling it did not end (#438).
- An element of an associative array that is a `const ref` argument can be passed by reference, as in `one(v[1])`; the run ended with an internal error. An element that such an argument or a `const` variable lacks no longer enters the array when it is passed (#444; [UNSPECIFIED_BEHAVIOR](docs/spec/UNSPECIFIED_BEHAVIOR.md) J15).
- The size of a random array follows a constraint that reads an element of an array that is not random, as `p.size() == lens[1];`. It was chosen without this constraint, so `randomize()` could return 0 though a solution existed (#446).
- An automatic associative array, alone or in a structure or an array, can be used by the branches of a `fork`; the compilation ended with an internal error (#447).
- The files of a wildcard in a command file come in the order of their names. They came in the order of the directory, so that one command could work on one host and fail on another (3.12.1, #449).
- With `--vpi-delays`, or in a design that calls `$sdf_annotate`, a net keeps the kind that it takes from a port behind a part of it, as the pull of `sub u(p[0]);` with `module sub(input tri0 p);`. The bit read as `z` where the pull should show (#458).
- `--public=<pattern>` keeps the nets that it names apart from the nets before their ports, so a force or a deposit from C code (`vpi_put_value`, `uvm_hdl_force`) shows where one of the design would (#451; [CLI](docs/spec/CLI.md) 2.3). Without the option, the first such write to a net that shows its value before a port too gives a warning, which names the option.
- `force` works on nets that ports connect, as `force dut.u_core.rst_n = 0;`. A force of the net behind an input port, or of the net that an output port drives, shows there and after it, and not on the net before the port; it was refused, and on an element of an array of nets it changed the net before the port too. In a design whose ports take delays (`$sdf_annotate`, `--vpi-delays`), a port inside the forced one now shows the force too, and an `inout` port shows it on both sides (#450).
- A net whose strength shows, for example by a `%v` or a `tranif` on it, can be read, forced and released through a virtual interface. The run stopped with an internal error, `a strength net operand must be read-only` (#452).
- VPI and `uvm_hdl_*` find a net of an unpacked structure type on both sides of a port, as `top.m.s.a` for the `s` of `module m(input wire pair_t s);`; only one of the two had an object (#455).
- `std::randomize(a, a)`, which names a variable twice, takes it as one random variable. The variable got a value that did not meet the constraints (#453).
- A fixed-size array written just past the end of a queue, as `q[0] = '{1, 2, 3};` with an empty `int q[$][3]`, is appended (7.10.1); it was ignored with a warning (#454).
- `` `include "file" `` searches the working directory first, then the directories of `+incdir+` and `-I`, as 22.4 says, and last the directory of the file that includes it. The working directory was not searched, and the last was searched first (#459; [CLI](docs/spec/CLI.md), 2.1).
- A design with a DPI-C `context` import no longer stops with an internal error when a method reads an array `localparam` of its class at a variable index, and VPI and `uvm_hdl_deposit` no longer change such constants (#460).
- `@*` before a statement that waits, as in `always @* begin #1 same = (e == f); end`, sees an assignment to an event variable that the statement reads. It waited for a trigger of the event instead (9.4.2.2, 15.5.5; #464).
- The bins of a covergroup in a class can name an instance constant through `this`, as `bins b = {this.K};`; it was refused (8.11; #470).
- A constructor that sets an instance constant after it constructs the covergroup whose bins read it, or in the body of a loop or a `fork`-`join_none` that constructs it too, is an error (19.5). The bins silently took the value 0 of the constant (#467).
- A modport that imports by its name alone a task or function that another module defines, as `modport m(import send);`, is an error: 25.7 asks for the full prototype, `import task send(input int n)` (#468).
- In VPI, all ports that take one array of interfaces have the declared array as their `vpiActual`, whatever their ranges are. Each had an array of its own without elements, which was not the declared one (#469; [VPI](docs/spec/VPI_SPEC.md)).
- In VPI, `vpi_handle(vpiModport, io)` now returns the modport that declared the input or output. It used to return NULL (#474, [VPI](docs/spec/VPI_SPEC.md)).

## [0.7.5] - 2026-12-28

This release accepts many more legal forms in test benches and assertions: `ref` ports, inherited covergroups, functions and arrays in constraints, structures as DPI-C arguments, and any event control as the clock of a property. `randomize()` under constraints is much faster, and more than 30 reported bugs are fixed.

### Added

- Properties and sampled-value functions may read elements of queues, dynamic arrays and associative arrays and ask for their size and keys, select by an index known only at run time, and call functions that are automatic or preserve no state, which may read module variables, also inside `$sampled` and `$past` (16.5.1, 16.9.3; [ASSERTION_COVERAGE_SPEC](docs/spec/ASSERTION_COVERAGE_SPEC.md)).
- The clock of a concurrent assertion, of `expect` and of a clocking block may be any event control: an edge of an expression, as `@(posedge (a & b))`, of an array element or a call, a named event with `iff`, in a list or in an array, and the end points of a sequence, as `@(seq)` (9.4.2, 14.3, 16.5, 16.13.6; [SCHEDULER_SPEC](docs/spec/SCHEDULER_SPEC.md)).
- `$readmemh`, `$readmemb`, `$writememh` and `$writememb` take dynamic arrays, queues, associative arrays with an integral index, and a row or a slice of any array, as `$readmemh("bank.hex", mem[i])` (21.4, 21.5; [SYSTEM_TASKS](docs/spec/SYSTEM_TASKS.md) 7).
- Covergroups may sample at block events, as `covergroup cg @@(begin run or end job);`, where a named block, a task, a function or a method begins or ends (19.3). `type_option.strobe = 1` samples once at the end of the time step, and `type_option.distribute_first = 1` shares values out to bins before the `with` clause (19.5.1.1, 19.7.1). A covergroup may have no points (19.11) ([ASSERTION_COVERAGE_SPEC](docs/spec/ASSERTION_COVERAGE_SPEC.md)).
- Elements of queues, dynamic arrays and associative arrays may be fixed-size arrays of several dimensions, as in `int q[$][2][3]` (7.4.5).
- Array methods on containers of fixed-size arrays, as `q.find with (item[0] > 3)` and `q.sort with (item[1])`, and on one array that a container holds, as `q[0].sum()` and `q[0].sort()`; also the locators, `min`, `max`, `unique` and `map` whose results are such arrays, from fixed-size arrays too (7.12).
- Associative arrays whose elements are fixed-size arrays, as `int a[string][3]`: entries and their elements in every use, defaults, `foreach (a[k, i])`, arguments, `%p` and VPI (7.8, 7.9). `foreach` over an associative array may leave out a loop variable (12.7.3), a fixed-size array in a queue, a dynamic array or an associative array may be the target of a stream, as `{>>{q[0]}} = bits` (11.4.14.3), and constants of queues and dynamic arrays may have such elements.
- `always_ff @*` (9.2.2.4).
- `@*` may stand before a statement that waits, as `always @* #1 y = a;`, and in any procedure, also inside another `@*` (9.4.2.2). What only the timing controls of the statement read is not waited for.
- `$finish` and `$stop` take a level that is a value of the run, as `$finish(level)` (20.2); `$printtimescale` takes `$root` and `$unit` and may be called in an interface, a program, a package and the compilation unit (20.4.2); `$isunbounded` takes a parameter of a package or of another instance (20.6.3).
- A class declared with `extends base(default)` and no constructor has the constructor of its base class: its arguments, with their names, directions, types and default values (8.17). Only a class that writes `function new(default)` itself worked.
- `randomize()`, also with inline constraints, may be called through a handle of an interface class, and a `rand` handle may be of an interface class (8.26.9, [RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md)).
- `x inside {a}` in a constraint takes the values of an unpacked array `a`, of any kind and any number of dimensions, random or not (11.4.13, 18.5.4). `std::randomize() with` takes `foreach` over arrays of the state (18.12), and functions in constraints take local arrays and structures of the caller (18.5.11) ([RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md)).
- DPI-C arguments of unpacked structures, also nested, with arrays as members and in arrays, laid out as the C compiler lays out the corresponding `struct`; arrays of strings and chandles; formals with sized and unsized dimensions together; unsized packed dimensions, as `input logic [] v`; and arrays and structures as arguments of exported subroutines (35.5.6, H.7.8, H.8.10.1, H.12.1).
- Fixed-size arrays of several dimensions, associative arrays, unpacked structures and arrays of structures may be `rand`, and any array of integral values `randc` (18.4). Constraints name their elements at any depth, as `u[i].part.v[j]`, and `foreach` goes over several dimensions, packed ones and arrays of the state (18.5.7.1) ([RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md#random-arrays-of-any-shape-and-structures-184-1857-approved-2026-12-27)).
- Constraints may call functions of the design, as `x == f(y)` (18.5.11). The random variables that are arguments are chosen first, without a look at the constraints that use the result, so the call can fail where another choice would have worked ([RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md#functions-in-constraints-18511-approved-2026-12-27)).
- `null` for the handles of covergroups: it can be assigned, passed, returned, chosen and compared with, as `if (cg == null)` (19.3).
- The coverage file gives each bin its name, as `v[3]`, `auto[RED]` or `<low,write>` (`name`, 19.5.1 to 19.5.3, 19.6), and `type_option.merge_instances` merges instances whose arguments give them other bins, by these names (19.11.3) ([ASSERTION_COVERAGE_SPEC](docs/spec/ASSERTION_COVERAGE_SPEC.md#names-of-bins-approved-2026-12-27)).
- Covergroups that extend one of a base class (`covergroup extends g;`, 19.4.1), with overridden coverpoints, crosses and options, and with everything that reaches the instance through a handle or a method of a base class ([ASSERTION_COVERAGE_SPEC](docs/spec/ASSERTION_COVERAGE_SPEC.md#covergroups-that-extend-others-approved-2026-12-27)).
- Objects in streams and bit-stream casts: `{>>{h}}` packs the members of the object that `h` refers to and skips null handles, and `{>>{h}} = bits` unpacks into them (11.4.14.1, 11.4.14.3). Handles may stand in structures, arrays, `with` ranges and other objects (#429). A target may also be a structure or a fixed-size array with queues, dynamic arrays and strings inside.
- `#1step` may be the delay of a statement, an intra-assignment delay, and the delay of a net, a continuous assignment, a gate, a switch or a user-defined primitive. It is one unit of the finest precision of the design (3.14.3). Only clocking skews took it.
- A match item of a sequence may assign, increment or decrement a part of a local variable that constant selects name, as `(b, v[1:0] = d)` (16.10, A.10 note 51).
- `process::suspend()` and `process::resume()` (9.7). A suspended process does not see the events it waits for; when it is resumed it waits on, or goes on at once when its wait condition is true or its delay has passed.
- Modules, interfaces and programs may have `ref` ports, of every variable type, connected to a variable, an element of an array or a member of a structure (23.3.3.2). The port is a second name of what it is connected to, and costs nothing while the design runs.
- VPI gives a `ref` port as a `vpiRefObj` with its `vpiActual`, in the ports, in the declarations, in statements and as an argument of a system task, with the value of what it stands for (37.15).
- A module may define the tasks and functions that an interface declares `extern` or that a modport exports, as `task bus.read(...)`, and calls through the interface run them (25.7). A call of an `extern forkjoin` task runs the definitions of all modules at once and waits for them, `disable` ends all of them or that of one module, and VPI gives the declarations as `vpiInterfaceTfDecl` (37.8).
- An event control may name a class handle, as `@h`, and so may `always_ff`, the event of a nonblocking assignment and that of a covergroup. Continuous assignments, `force` and `$monitor` may read a handle, as `assign idle = h == null;` does (#274). What is inside an object keeps its limits there.
- VPI tells how a task or function is declared for the foreign language interface: `vpiAccessType`, `vpiDPICStr`, `vpiDPICIdentifier`, `vpiDPIPure` and `vpiDPIContext`. An imported one has its io declarations, its size and `vpiReturn` too (37.41).
- VPI gives an instance its default net type, the drive of its unconnected ports, and the library, the cell and the configuration that it is bound to: `vpiDefNetType`, `vpiUnconnDrive`, `vpiDefDelayMode`, `vpiProtected`, `vpiTop`, `vpiLibrary`, `vpiCell` and `vpiConfig` (37.10, 33.7).
- VPI gives the attributes of every object of the attribute diagram, such as instances, ports, statements, operations and assertions, with `vpiDefAttribute`, `vpiDefFile`, `vpiDefLineNo` and `vpiParent` (37.83). Only nets and variables had them, and `vpiObjTypeVal` gave a string as a vector.
- VPI gives the definitions of user-defined primitives: `vpiUdpDefn` with its io declarations, the entries of its table and its initial statement (37.36).
- VPI has variables of type `chandle` as objects, and an application's system task takes a `chandle` and a `shortreal` as an argument (37.17, #420, #421).
- `c ? null : null` is `null`, whatever `c` is, and takes the type of every handle: class, interface class, `chandle`, `event`, virtual interface, covergroup, `process`, mailbox and semaphore (11.4.11). It was reported as unsupported.
- `$sscanf` and `$fscanf` read `%t`, a time in the unit of `$timeformat` that is given in the unit of the caller, `%v`, a net strength such as `St1`, and `%m`, which gives the hierarchical name of the caller (Table 21-7), in constant and in runtime formats.
- Nonblocking assignments, also with a delay or an event control, to properties that hold a string or a handle: a class or interface class handle, a mailbox, a process, a `chandle` or a virtual interface, in the property itself, an element of an array or a member of a structure (8.29, 10.4.2). `chandle` and virtual interface properties may also be `ref` arguments.

### Changed

- `randomize()` with more than 16 random bits under constraints is much faster: 100 to 1,600 times fewer instructions for usual constraints, such as an aligned address with a length, a queue with a size, or numbers in rising order. The values for a seed are the same. Most calls no longer need Z3, so they also run in a build without it ([SPEEDUPS](docs/SPEEDUPS.md#random-values), [RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md#questions-answered-without-the-solver)).

### Fixed

- A static function that writes its variables in the branches of an `if` or `case`, in a loop, by elements or in a concatenation before it reads them is no longer refused as keeping a value between calls in constraints, assertions and covergroups (16.6, 18.5.11, 19.5, #436).
- A `const'` cast in a concurrent assertion of a module, in `$sampled` or in `$past` gives the current value, not the sample (16.5.1, #435).
- The memory file tasks through a `ref` argument ended kirimasim with a signal when an object or a container holds the memory, and loaded row 0 when the actual was a row that does not exist (7.4.5, 13.5.2; #434).
- A shallow copy of an object (`new h`) has null for the handle of its embedded covergroup (8.12). It kept the handle of the original, so that the copy sampled the covergroup of the original (#432).
- A fixed-size array held by a queue or a dynamic array in a fixed-size array, as `a[1][0]` of `row_t a[2][$];`, can be used as a whole with constant indices. `%p` and a comparison ran on without an end and took more and more memory, and as an argument of a function it was an internal error (#431).
- `o.randomize() with { o.next.v == 5; }`, where `next` is a `rand` handle, constrains the variable of the object that `next` holds. It read the value of the variable before the call, and the call returned 0 (18.7).
- The use of a null covergroup handle, a negative `weight` and an `at_least` below 1 written by a statement are errors of the design with the statement's position and exit code 2. They were internal errors with exit code 3 (#430).
- A match item of a sequence may assign a member of a packed local variable, as `(b, n.lo = v)` (A.8.5, #427).
- A static property of a class is no part of its objects: `$bits` of a handle does not count it (8.9, 11.4.14.1, #428).
- A design with a three-state gate (`bufif0`, `bufif1`, `notif0`, `notif1`) and a variable of a class type no longer crashes the simulator (28.6, #426).
- A real literal whose value is subnormal, such as `4.9e-324`, no longer gets the warning that it is too large. The value was right (5.7.2, #424).
- `disable` of a named block or label that holds only an `expect` statement had no effect; the process went on waiting. It now goes on after the block at once (9.6.2, 16.17, #425).
- A nonblocking assignment whose event control names a virtual interface, as `y <= @(vif) 5;`, no longer ends with an internal error, and an event control on a virtual interface works also where it is a property, an element of a queue, a local variable or a reference argument (#423).
- VPI follows four more arrows and texts of clause 37 (#422). A modport as an expression is a `vpiModport`, also through a port or an array of interfaces, whose elements had no object there. An enumeration constant leads to its `vpiEnumTypespec`. In the definition of a class a type parameter is a typespec, and elsewhere a type has no name of a type parameter, also in the names of specializations such as `box#(byte,byte)`. `vpiDecompile` has the text of an array of nets.
- `vpi_handle(vpiCallback, object)` gives the callback of a signal, a terminal, an expression, a statement or a time queue, and `vpi_iterate(vpiCallback, NULL)` no longer lists the callbacks that wait in the time queue (37.80, #417). `vpi_register_cb` accepts `cbInteractiveScopeChange`, and the interactive scope can be any named scope (38.36.3, 38.4, #418).
- Calls that VPI finds in the source, such as the arguments of a call, have `vpiFuncType`, `vpiUserDefn` and, for the routines of an application, `vpiUserSystf` (37.42, #419).
- `always_comb` and `always_latch` that read a two-state member of a packed structure with four-state members no longer run again when stored x or z bits of the member become 0, as its value stays 0 (7.2.1, 9.2.2.2.1; #384). `always @*` waits for the whole structure and still runs.
- An entry that comes or goes at an end of a queue or of an associative array takes the same time whatever the size. Before, the time to fill or empty one grew with the square of its entries. 100,000 entries take 84% to 97% fewer instructions, and keys in scattered order 69% fewer (#396).
- The literal arguments of a system task of an application have the kind of constant that the source writes: `vpiConstType` and the format of the value are decimal, octal, hexadecimal or time, no longer always binary or real (37.59, 38.15; #405).
- `%m` and the messages of the severity tasks name the label of a concurrent assertion in its action block, also in interfaces, programs, checkers and generate blocks, and write the escaped name of a named fork as they write other names (9.3.4, 16.3, 21.2.1.6; #402).
- The simulation ends when the initial procedures of all programs have ended, also when a program has concurrent assertions. Before, such a design ran until `$finish` (24.3; #403).
- `inside` compares with the elements of an associative array of any index type. Before, it read the entries 0, 1 and so on, and stopped with an internal error for string indices (11.4.13; #400).
- A constraint that mixes signed and unsigned operands of different widths extends the signed ones with zeros, as the same expression does outside a constraint. Before, `randomize` could choose values that break the constraint (11.8.2; #401).
- A net that keeps the strengths of its drivers, such as one joined by `tran`, can be the clock of a concurrent assertion, a sequence, `expect` or a covergroup. Before, such a design stopped with an internal error (9.4.2, 16.14, 19.3; #409).
- `force`, `release`, `assign` and `deassign` of a variable or a net of an interface through a virtual interface hold it in the instance that the virtual interface names when the statement executes. Through a modport, `assign` takes variables, and `force` of a bit of one is an error, as without the modport (10.6, 25.5, 25.9; #408).
- An enumeration has the bounds of its base type: in one of type `logic [7:4]`, bit 7 is the first, and `$left` gives 7. Before, the bounds were always `[3:0]` (6.19.4, 11.5.1; #406).
- `$bits(CrossValType)` gives the width of all the items of the cross, no longer 0 (19.6.1.3, 20.6.2; #407).
- The front end takes five more legal forms (#408): a built-in void method such as `q.push_back(x)` as a match item or the action of a deferred assertion (16.4, 16.11); names of the enclosing scope in the default arguments of `sample` (13.5.3, 19.8.1); several selects in a port expression, as in `.a(v[1][3])` (23.2.2.1); an assignment pattern as the default of an associative array of structures (7.9.11, 10.9); and a delay whose value is a name before another delay, as in `#D #3` (9.4).
- A circular `solve ... before` that names the size of an array is an error where the class is declared, as one of variables is, whether or not an object is randomized. Before, only the call reported it (18.5.9; #404).
- A block that has to be sensitive to an array in a structure read through a virtual interface, as in `always_comb y = v.s.a[1];`, is an error, as for other members. Before, no error was given and the block did not run again (9.2.2.2.1, 25.9; #410).
- VCD and FST waveforms give an enumeration the bounds of its base type, as for the base type itself: `[7:4]` for one of type `logic [7:4]`, no longer `[3:0]` (21.7.2.3; #411).
- VPI gives a variable or a net of an enumeration the bounds of its base type: for one of type `logic [7:4]`, `vpiLeftRange` is 7 and bit 7 is the first, no longer `[3:0]`. One with the base type `logic` or `bit` is a scalar (6.19.4, 37.17; #413).
- VPI gives an element of a packed array the sign of its type when that is a named type declared as signed. Before, every element was unsigned, and `vpiDecStrVal` of one with the value -1 was `15` (7.4.1; #414).
- `cbValueChange` on a named event, or on an array of them, is called at each trigger of the event. Before, `vpi_register_cb` took it and never called it (38.36.1, 15.5.1; #415).
- `` `delay_mode_distributed ``, `` `delay_mode_path ``, `` `delay_mode_unit `` and `` `delay_mode_zero `` give the warning `kirima-directive-ignored`. They had no effect before either, and nothing said so (Annex E; #416).

## [0.7.4] - 2026-12-27

This release makes native simulation several times faster. It adds assertions on any and on several clocks, checkers, tagged unions, user-defined nettypes, extended VCD files and most of the VPI object model.

### Added

- Concurrent properties run on any clocking event: `negedge`, `edge`, a value change, `iff`, lists of terms, a named event, a clocking block and `$global_clock`. Their operands can be `#1step` inputs of a clocking block, and a clocking block can declare properties and sequences (14.3, 14.14, 16.5, 16.16, 16.18).
- The `iff` condition of a clock can read variables and nets of other scopes, also by hierarchical names, and select bits with run-time indices. This holds for assertions, clocking blocks and checkers (9.4.2.3, 14.3).
- Global clocking, `$global_clock`, and the past functions such as `$past_gclk` and `$rose_gclk` (14.14, 16.9.4).
- Concurrent assertions in procedures, with the clock inferred from the procedure, the values of automatic variables and `const'(…)` kept from the moment the statement is reached, and the queue that a second activation in the time step empties (16.14.6).
- `expect`, sequences in event controls such as `@(seq)`, `seq.triggered` in procedures, `$inferred_clock` and `$inferred_disable` (9.4.2.4, 16.13.6, 16.14.7, 16.17).
- Checkers, in modules, interfaces, programs, packages, generate blocks and procedures, with output arguments, inferred clocks and disable conditions, and sampled reads in `always_ff` (clause 17). Free variables (`rand`) take random values, chosen so that the `assume` properties hold.
- `$future_gclk`, `$rising_gclk`, `$falling_gclk`, `$steady_gclk` and `$changing_gclk`, the functions that read the next tick of the global clock (16.9.4).
- Sequences and properties on several clocks, with the flow of the clock across `##1`, `|->` and `|=>`, and `matched` of a sequence that ends on another clock (16.13, 16.16).
- `accept_on` and `reject_on`, whose condition ends an assertion between two clock edges too, recursive properties, and `local output` and `local inout` arguments of sequences (16.8.2, 16.12.14, 16.12.17).
- `dist` in an assertion, which means `inside` there, ranges of `inside`, and string arguments of calls in match items (16.11, 16.14.2).
- Every constant of Annexes K and M of IEEE 1800-2023 is in `vpi_user.h` and `sv_vpi_user.h`, so that applications that name any of them compile. A name alone does not mean that its operation is provided ([VPI_SPEC](docs/spec/VPI_SPEC.md)).
- VPI gives the behaviour of a design: processes, statements, continuous assignments, primitives with their terminals, arrays of instances, expressions, constants, selects and calls, with their relations and properties, and `vpiDecompile` (37.10 to 37.12, 37.35, 37.47, 37.58 to 37.79). Selects with variable indices can be read and written. The packages are instances too, and every declared task and function is given ([VPI_SPEC](docs/spec/VPI_SPEC.md#the-object-model)).
- VPI gives the types of a design: typespecs of nets, variables, ports, arguments and expressions, with their ranges, elements, members and enumeration constants, and the defaults and assignments of parameters (37.25, 37.26, 37.28) ([VPI_SPEC](docs/spec/VPI_SPEC.md#types)).
- VPI gives the members of structures and unions and the elements of packed arrays, of variables and nets, with their names, values, writes and value-change callbacks, and dynamic arrays and queues their ranges (37.16 to 37.18, 37.22, 37.26). A whole static array, structure or string can be an argument of a system task of an application ([VPI_SPEC](docs/spec/VPI_SPEC.md#structures-unions-and-packed-arrays)).
- VPI gives the scopes of SystemVerilog: interfaces and programs, modports, clocking blocks with their signals and skews, the default and global clocking, generate loops with their `genvar`, arrays of events, net aliases, virtual interfaces and the instance that they hold, typedefs, `let`, sequences and imports of every scope, and packages without variables (37.5 to 37.12, 37.27, 37.29, 37.30, 37.48, 37.76, 37.85) ([VPI_SPEC](docs/spec/VPI_SPEC.md#scopes)).
- VPI gives every compilation unit of a design as a package with `vpiUnit`, and what it declares, with full names that begin with `$unit::` (3.12.1, 37.10) ([VPI_SPEC](docs/spec/VPI_SPEC.md#scopes)).
- VPI gives the classes of a design and their constraints: definitions and specializations with their properties, methods, parameters and typedefs, base and derived classes with the arguments of `super.new`, and constraint blocks with distributions, orderings, implications, conditions, `foreach` and `disable soft` (37.31, 37.32, 37.34, 37.38) ([VPI_SPEC](docs/spec/VPI_SPEC.md#classes-and-constraints)).
- VPI gives the assertions of a design and what they are made of: concurrent assertions with their property, clock, disable condition and actions, the instances of properties and sequences, the declarations with their formal arguments and variables, every operator of sequences and properties with its bounds and strength, match items, sequences of several clocks, `expect` and `let`. The operand that uses a `let` is a `vpiLetExpr` now, the label of an immediate assertion is its name and no longer a named block, and an assertion without a label is given too (37.49 to 37.57, 37.73) ([VPI_SPEC](docs/spec/VPI_SPEC.md#assertions)).
- VPI applications hear of what happens to assertions and control them: `vpi_register_assertion_cb` for the start, success, failure, disabling, killing and steps of attempts, with the failing expression, the callbacks on the assertion system, and the controls of `vpi_control` for one assertion, a scope or the whole design (39.4, 39.5, 20.11) ([VPI_SPEC](docs/spec/VPI_SPEC.md#callbacks-and-controls-of-assertions)).
- VPI gives the connections of a design: ports with both sides and their bits, the declarations of ports and arguments, the drivers and loads of nets and variables, also through the hierarchy, and the properties of net declarations (37.13 to 37.17, 37.21, 37.46) ([VPI_SPEC](docs/spec/VPI_SPEC.md#connections)).
- `input` and `output` ports made of several signals, such as `module m(.p({a, b[5:2]}))`, run, also with signals of different directions in one port (23.2.2.1). A connection of another width is extended or cut as for one port. A call that changes something, in a connection that goes to several signals, is reported as unsupported.
- Tagged unions and pattern matching run everywhere: `tagged M value`, unpacked tagged unions with members of any type, `case … matches`, and `matches` in `if` and `?:` (7.3.2, 11.9, 12.6). `%p` prints them as `'{tag:value}`. Unpacked tagged unions are not in waveforms.
- VPI applications hear of statements: `cbStmt` before a statement executes, on one statement or on everything in a process, a scope or an instance, `cbForce`, `cbRelease`, `cbAssign` and `cbDeassign` with the value of the left-hand side, `cbDisable`, and `cbValueChange` on an event trigger (38.36.1) ([VPI_SPEC](docs/spec/VPI_SPEC.md#callbacks-on-statements)).
- VPI applications see the threads of a run and their frames: the running thread, its parent and children, the scopes that it is in with their origin, the statement that executes in each, and their automatic variables, which can be read and written. `cbStartOfThread`, `cbEnterThread`, `cbEndOfThread`, `cbStartOfFrame`, `cbEndOfFrame` and `cbEndOfObject` tell of them. The declarations of automatic variables are among the variables of their scope and are found by name (37.12, 37.43, 37.44, 38.36.1) ([VPI_SPEC](docs/spec/VPI_SPEC.md#threads-and-frames)).
- `inspect --schematic` adds a graph of each selected module: its ports, child instances, assignments, registers and latches, and the signals between them.
- VPI applications see the objects of classes: the object that a class variable refers to, its class, its properties with their values, its methods and constraints, and whether `rand_mode` and `constraint_mode` leave them active. `vpi_handle_by_name` finds a member behind a class variable, and `vpiPrefix` gives the variable before a member. `cbCreateObj`, `cbReclaimObj`, `cbEndOfObject` and `cbValueChange` on a property tell of them (37.33, 37.61, 38.36.1) ([VPI_SPEC](docs/spec/VPI_SPEC.md#objects-of-classes)).
- VPI applications see which threads wait at a named event, a semaphore or a mailbox (`vpiWaitingProcesses`), and the messages of an integral type that a mailbox holds (`vpiMessages`) (37.27, 37.33) ([VPI_SPEC](docs/spec/VPI_SPEC.md#waiting-processes)).
- VPI gives the paths between modules: `vpi_handle_multi` finds the path from an output port to an input port, also through the hierarchy and between bits of ports, and `vpi_get_delays` reads its delays. The new option `--vpi-delays` lets `vpi_put_delays` write them (37.37, 38.10, 38.22, 38.32) ([VPI_SPEC](docs/spec/VPI_SPEC.md#paths-between-modules)).
- VPI gives the values of expressions and continuous assignments, with value-change callbacks: operations, calls, selects with a changing index, connections of ports, and the bits of an assignment. A request that fails, as on a null handle, does not end the run. `vpi_iterate(vpiUse, object)` gives the statements, assignments, terminals and ports that name an object (37.3.5, 37.47, 37.58, 37.59, 38.36.1) ([VPI_SPEC](docs/spec/VPI_SPEC.md#values-of-expressions)).
- `vpi_put_value` writes, forces and releases parts of nets, elements of arrays of nets, members of packed structures and concatenations, writes strings, and gives a scalar net a strength with `vpiStrengthVal`. `vpi_put_value_array` writes arrays of nets and takes `vpiPropagateOff`, and a value-change callback on an array reports each element that changes (10.6.2, 38.34, 38.35, 38.36.1) ([VPI_SPEC](docs/spec/VPI_SPEC.md#parts-of-nets-elements-and-strengths)).
- VPI gives the elements of dynamic arrays, queues and associative arrays as those of other arrays, also inside one another, in structures and in objects: `vpi_iterate(vpiVarSelect, array)`, `vpi_handle_by_index` and names such as `top.m["a"][2]` find them, `vpi_put_value` writes them, and `cbValueChange` and `cbSizeChange` follow them (37.17, 37.22, 38.34, 38.36.1) ([VPI_SPEC](docs/spec/VPI_SPEC.md#elements-of-containers)).
- `vpi_get_delays` reads the delays of primitives, nets, continuous assignments, delay controls and input ports, and with `mtm_flag` the three values of a `min:typ:max`. `vpi_put_delays` takes the flag too, and with `--vpi-delays` writes the delays of primitives and input ports. Module paths and timing checks give their delays, conditions and arguments as expressions (11.11, 37.13, 37.35, 37.39, 37.40, 38.10, 38.32) ([VPI_SPEC](docs/spec/VPI_SPEC.md#delays)).
- Streaming concatenations take ranges of arrays: `{>>{payload with [0 +: length]}}` streams or writes the elements that the range names, sees the fields before it in the same stream, and makes a dynamic array or queue larger to hold them (11.4.14.4) ([VALUE_SEMANTICS](docs/spec/VALUE_SEMANTICS.md#8-not-confirmed-to-be-written-later)).
- Associative arrays take keys of any type that has no real numbers, such as structures with queues, arrays, events and other associative arrays, and the wildcard index `[*]`. `foreach`, `first`, `last`, `next` and `prev` work for all of them, and `%p` prints them (7.8.1, 7.8.5) ([proposal](docs/notes/associative-keys-proposal.md)).
- `std::weak_reference`, with `get`, `clear` and `get_id`. A wait on `get()` wakes when the object is reclaimed (8.30) ([proposal](docs/notes/weak-reference-proposal.md)).
- `ref` and `const ref` arguments take class handles wherever they are held: properties of objects, and elements of queues, dynamic arrays and associative arrays (13.5.2).
- `type(…)` as an operand: `==`, `!=`, `===` and `!==` of two types, and `case` with types as its items (6.23).
- Mailboxes without a type parameter, `mailbox mb = new;`: messages of any type in one mailbox, given only to a variable of an equivalent type. Otherwise `get` and `peek` are a run-time error, and `try_get` and `try_peek` return −1 (15.4.5 to 15.4.9).
- A class that extends a mailbox or a semaphore can pass arguments to `super.new` and call the inherited methods by their simple names. The first was an internal error, the second unsupported ([#379](https://github.com/kurochan001/kirimasim/issues/379)).
- More forms of constraints: `sum`, `product`, `and`, `or` and `xor` of an array, `disable soft`, `default :/` and tolerance ranges in `dist`, static constraint blocks, array sizes in `solve ... before`, and prototypes without a block (18.5) ([RANDOMIZE_SPEC](docs/spec/RANDOMIZE_SPEC.md#more-forms-of-constraints-approved-2026-12-25)).
- `$coverage_control`, `$coverage_get_max`, `$coverage_get`, `$coverage_save` and `$coverage_merge` control, read, save and merge the code coverage of a run, for statements, toggles, FSM states and assertions. `--code-coverage=assertion` counts the attempts, successes, vacuous successes, failures, disabled and killed attempts of each assertion (40.3) ([USER_MANUAL](docs/USER_MANUAL.md#code-coverage)).
- Comments such as `/* tool state_vector state enum link */` name the state machines that `--code-coverage=fsm` measures: a variable, some of its bits or a concatenation, with the states in parameters (40.4) ([USER_MANUAL](docs/USER_MANUAL.md#code-coverage)).
- VPI applications read the coverage of statements, signals, state machines and assertions with `vpiCovered`, `vpiCoveredMax` and `vpiCoveredCount`, get the state machines of an instance with `vpiFsm`, and start, stop, reset, save and merge coverage with `vpi_control` (40.5) ([VPI_SPEC](docs/spec/VPI_SPEC.md#coverage)).
- Unpacked unions that are not tagged, wherever a variable can be declared: in structures, arrays, queues, properties, arguments, ports and messages. A member reads the bits that another one wrote: each begins at bit 0, a structure's members follow one another without gaps, and an array begins with its left element (7.3) ([proposal and layout](docs/notes/untagged-unions-proposal.md)).
- Event controls on expressions of type `real` and `shortreal`, such as `@(x * 2.0)` (9.4.2).
- Event controls on expressions of type `string`, such as `@({s, "a"})` and `@(o.name)` (9.4.2).
- `->>` with an event control, such as `->> @(posedge clk) done;` and `->> repeat (3) @(posedge clk iff en) done;` (15.5.1).
- Associative arrays of `real`, `shortreal` and `chandle`, and of structures with such members (7.8).
- Nets of user-defined nettypes, `nettype T net_t with f;`: data types from `real` and `logic` to unpacked structures, arrays and unions, the resolution function, delays, `force`, ports that join such nets, `alias`, and `tran`, `tranif0` and `tranif1` between them (6.6.7, 23.3.3, 28.8) ([proposal and choices](docs/notes/nettypes-proposal.md)).
- `interconnect` nets, scalars, vectors and arrays: in connections to ports, in `alias` and at terminals of gates, through any levels of hierarchy, with a delay. The nets that they connect give them their type (6.6.8, 23.3.3.7) ([proposal and choices](docs/notes/interconnect-proposal.md)).
- VPI gives the nettypes that a scope declares, with their data types, resolution functions and the nettypes that they rename (`vpiNettypeDecl`), and tells a net of a nettype from a part of one (37.16, 37.23) ([VPI_SPEC](docs/spec/VPI_SPEC.md#connections)).
- VPI gives `interconnect` nets and arrays of them, with the types, parts and values of what they are connected to, and by `vpiSimNet` and `vpiResolvedNetType` the net that each net of a design is simulated as (37.16, 37.24) ([VPI_SPEC](docs/spec/VPI_SPEC.md#connections)).
- The stochastic queues `$q_initialize`, `$q_add`, `$q_remove`, `$q_full` and `$q_exam` (20.15).
- The sixteen PLA modeling tasks, `$async$and$array` to `$sync$nor$plane`, with personalities in the array and the plane format (20.16).
- Extended VCD files: `$dumpports` writes the ports of module instances with their states and strengths, and `$dumpportsoff`, `$dumpportson`, `$dumpportsall`, `$dumpportslimit` and `$dumpportsflush` control each file (21.7.3, 21.7.4) ([WAVEFORM](docs/spec/WAVEFORM.md)).
- Ports that a header with directions gives as `.p(expression)`, such as `module m(output .p(v[5:2]), input .q({a, s.b}))`, with selects, members and concatenations of nets and variables (23.2.2.2).
- Delays in the declaration of an array of nets or of a structure net, as in `wire #2 w[3:0];` and `wire pair_t #(1, 2) p;`. Each element and each member is a net with that delay (6.7.1, 28.16).
- Nets of unpacked structures and unions, such as `wire pair_t p;` and arrays of them. Each member is a net of the kind declared (6.7.1).
- `inout` ports and `alias` join members of structure nets, slices of arrays of nets, and any other part that constant selects name (10.11, 23.3.3).
- Three-state gates drive elements of arrays of nets that have other drivers, as in `bufif1 g(w[2], d, en); assign w[2] = x;` (28.6).
- Containers of structures take more values: arguments that are concatenations, slices or the result of a method, as in `f({q, x})` and `f(q.find with (item.n == 1))`, slices of queues and dynamic arrays, and associative arrays among the items of a concatenation (7.6, 7.10.1, 10.10).
- `assign` and `force` of variables of type `real` and `shortreal` (10.6).
- Coverpoints of `real` and `shortreal` expressions, with values, ranges, ignored and illegal bins and `default`. `type_option.real_interval` divides the ranges of a bin array into intervals, and covergroups take real arguments. Tolerance ranges, `[a +/- b]` and `[a +%- b]`, work in the bins of every coverpoint and in `intersect` (19.5.1, 19.7.1, 11.4.13).

### Changed

- VPI gives an instance of an interface as `vpiInterface` and one of a program as `vpiProgram`, not as `vpiModule` (37.5, 37.6, 37.9). `vpi_iterate(vpiModule, scope)` does not give them; `vpi_iterate(vpiInstance, scope)` gives all three.
- VPI gives a packed structure, a packed union and a packed array of them as `vpiStructVar`, `vpiUnionVar` and `vpiPackedArrayVar`, not as `vpiLogicVar` or `vpiBitVar`, and a net the type of its data type, such as `vpiStructNet` or `vpiEnumNet` (37.16, 37.17). `vpiParent` of an array that is no part of another object is NULL.
- VPI gives a call of a built-in method, such as `q.size()`, as a `vpiMethodFuncCall` with the object in `vpiPrefix`, and not as a `vpiFuncCall` with the object as an argument. `vpiWith` gives the expression after `with` (37.42).
- `vpiFullName` of a package ends with `::` (37.10), so that it differs from a module of the same name.
- Reading or writing a member of a packed tagged union that its tag does not name ends the run with an error (11.9). It returned the bits of the other member.
- The `obj` that a `cbForce` callback gets is the `force` statement, not the signal, as 38.36.1 says. The left-hand side is its `vpiLhs`.
- The start of a run and `inspect` take much less time for a flat netlist of many cells. For 12,000 cells with a `specify` block, `--dump-sir=1` took 35 s of CPU time on a Mac and takes 0.5 s, with the same output.
- Large netlists with module paths or drive strengths simulate much faster. A change of one net no longer looks at the readers of all other nets. A multiplier of 5,888 cells with a `specify` block in each needs 93.5% fewer host instructions, 18 s of CPU time instead of 102 s, with the same output.
- Native runs of designs with combinational feedback loops, array elements or values above 64 bits in their combinational logic take less time. Ibex CoreMark needs 22% fewer host instructions than before, with the same output and order. The first build of the generated code takes longer, by 19% for Ibex and 32% for CVA6 ([result](docs/notes/loop-level-functions-proposal.md)).
- Native runs of designs with many flip-flops on one clock take less time. The kernel finds the clock edge once, one generated function evaluates up to 64 flip-flops, and their nonblocking assignments wait as one event, with the same output, order and counters. Ibex CoreMark needs 62% fewer host instructions than with the change above, and CVA6 3% fewer. Small designs with few flip-flops can need up to 3% more ([result](docs/notes/clocked-level-functions-proposal.md)).
- Flip-flops keep this gain when another process waits for the same clock signal, such as a monitor with `@(posedge clk)` or a clock gate. A circuit with 1,024 registers and such a test bench needs 55.3% fewer host instructions ([result](docs/notes/shared-clock-passes-proposal.md)).
- Native runs take processes with local variables, nested `for` loops with a known number of rounds, and concatenations, selections and conversions of values above 64 bits, which the interpreter ran before. CVA6 needs 39.1% fewer host instructions, with the same output, order and counters. Its first build of the generated code takes 8% longer ([result](docs/notes/native-body-locals-proposal.md)).
- Native runs take processes with a `unique case`, `unique if` or `priority case`, and the items of `casez` and `casex`, which the interpreter ran before. CVA6 needs 39.6% fewer host instructions, with the same output. Such a process no longer runs again when an input changes and changes back in one time step, so that it does not repeat its violation report ([result](docs/notes/native-violations-proposal.md)).
- Native runs take processes that assign a part of a local variable, such as `hit[i] = …`, and processes with local variables and long blocks. CVA6 needs another 6.1% fewer host instructions, with the same output ([result](docs/notes/native-body-locals-proposal.md#parts-of-locals)).
- Native runs of designs with signals above 64 bits and arrays take less time. A write to one of them looks only at the processes that read the changed words, when only generated code reads the signal. CVA6 needs another 26.8% fewer host instructions and Ibex 3.9% fewer, with the same output, order and counters. A pipeline that keeps its registers in arrays needs 47.9% fewer ([result](docs/notes/wide-slot-marks-proposal.md)).
- Native runs take processes that call functions and tasks with local variables, loops, output arguments or values above 64 bits, and add, multiply, shift and compare such values. CVA6 needs another 11.3% fewer host instructions, with the same output ([result](docs/notes/native-functions-proposal.md)).
- Native runs take the loops of an `initial` or `always` block also when the same block calls `$display` or another statement that only the interpreter runs. Over 28 small circuits the host instructions fall by 35.3% in the geometric mean, with the same output ([result](docs/notes/shared-bodies-proposal.md)). The tier report lists in `vm_segments` where generated code hands over.
- Native runs take `$countbits`, `$countones`, `$onehot`, `$onehot0` and `$isunknown`, and division and remainder of values from 65 to 4,096 bits. Three small circuits need 59% to 83% fewer host instructions, with the same output ([result](docs/notes/native-functions-proposal.md#division-and-bit-counts)).
- Native runs mark the processes that a change wakes also when the change comes from a flip-flop, the test bench or an interpreted process, and while other work waits. Ibex needs another 11.4% fewer host instructions, with the same output, order and counters ([result](docs/notes/later-batch-marks-proposal.md)).
- [How kirimasim became faster](docs/SPEEDUPS.md) lists every step for speed, its gain and its version.

### Fixed

- A covergroup bin with an `iff` that ignored values or transitions leave empty no longer ends the run with an internal error. This happened in covergroups with constructor arguments and for transition bins (19.5.5, 19.11.1, #395).
- An event control such as `@(s.a iff s.b)` and a `wait` see an assignment to a structure, an array or a concatenation as one change. They were evaluated after each member, with the old values of the others (9.4.2, 10.4, 11.4.12, #392).
- A port of a part of a net, `.p(v[5:2])`, no longer connects the whole net when that has the width of the net outside, nor loses the delay of the net. Under `` `unconnected_drive `` an open one is pulled in the selected bits alone, and strengths pass it as they pass a port that is connected to a part (22.9, 23.2.2.1, 23.3.3, #393).
- An event control on a two-state member of a packed structure with four-state members no longer wakes when the stored bits change from x to 0, which leaves the value of the member at 0 (7.2.1, 9.4.2, #383).
- Reading an array of structures with an index outside the array, or with x or z bits in it, gives each member its declared initial value, as reading a queue or dynamic array did, and not the default of its type (7.4.5, 7.2.2, #382).
- VPI gives the value of a slice of a multidimensional packed array, such as `s[2:1]` of `logic [3:0][7:0] s`, in an expression (11.5.1, 38.15, #380).
- VPI finds an assertion by its name also when an assertion control task names it before its declaration (39.3.1, #381).
- `$time` and `$stime` in a concurrent assertion, as in `(a, t = $time) |=> $time - t == 10`, no longer stop with an internal error (16.5.1, 16.6, #355).
- A constant function can match a packed tagged union against patterns, which stopped with an internal error (12.6, #353).
- `inout` ports made of several signals join the right bits when the connection is narrower than the port or the instance is one of an array (23.3.3, 23.3.3.5, #352).
- Run-time messages, coverage files and VPI name the file that a `` `line `` directive gives, along with its line numbers (22.12, #358).
- A static initializer can give a virtual interface an instance that the design declares later, which was reported as unsupported (25.9, 23.6, #359).
- An argument of a system task or function of a VPI application can be left out, `null`, a string expression, a property of an object, an element of a dynamic array, a queue or an associative array, an event, a class variable or a virtual interface (#348).
- A `cbValueChange` callback on a class variable accepts every value format, and its `value` is NULL (#346).
- `--code-coverage=line` has no point for a concurrent assertion that is an item of a module, an interface, a program or a generate block. Its count was always 0 (#357). The action of a deferred assertion now counts.
- A sequence or property that a clocking block declares can use one declared outside only with the block's clock, also when no assertion uses the declaration (16.16, #356).
- A clock written with a hierarchical name is the same clock as the one with the variable's simple name (16.16.1, 23.6, #363).
- A hierarchical name into an element of an array of checkers gets a diagnostic. It ended kirimasim with a segmentation fault (17.3, 23.6, #364).
- A checker can pass an inferred clock or an automatic variable on to a nested checker (16.14.7, 17.2, 17.3, #365).
- A sequence, property or checker can pass an event on through an untyped argument, also the name of a clocking block (16.8, #366).
- A `fork` in the action of a concurrent assertion can use an automatic variable of the action. It stopped with an internal error (6.21, 9.3.2, 16.14.1, #368).
- A value-change callback gets the value also after a VPI call of the application that had an error. It got none before (38.36.1, #369).
- A value-change callback gives a `shortreal` and a two-state member of a four-state packed structure their value. It gave wrong bits, though `vpi_get_value` gave the right ones (7.2.1, 38.36.1, #374).
- A member of a packed structure that is an argument of an application's system task has its own type and sign in VPI. It had the type of the structure, and a signed member read as unsigned (11.8.1, 37.16, 37.17, #375).
- A port of a net that an `inout` port above, beside or below collapses with a delayed net meets the delayed net. An `output` port there showed its own value with the delay of the net, and in a design that calls `$sdf_annotate` an `inout` port could lose its driver without a message (23.3.3.7, 28.16, #367).
- A system task or function of a VPI application takes an input of a clocking block as an argument, which stopped with an internal error (14.13, #370).
- With a VPI library, a design with a dynamic array or a queue of arrays of packed vectors runs, such as `logic [7:0] q[$][$]`. It stopped with an internal error (7.4.5, 7.10, 37.17, #376).
- `vpi_put_value` refuses the variables of a clocking block, which only the clocking event and synchronous drives change (14.13, 14.16, #378).
- `vpiDecompile` keeps what is before a select of a hierarchical name, as in `b0.d[2]`, and before a member of an element. A property of an object has no `vpiFullName` (37.17, 37.59, #371).
- `vpiDecompile` gives an output argument as written, as in `$sscanf(s, "%d", v)`, and `std::randomize(v)` with its scope (37.42).
- VPI resolves a signal that is named through a modport, as in `p.data` of a port `bus.master p`, also a modport expression. It gave an object that does not exist, so connections, drivers and loads through a modport were missing (25.5, 37.16, #372).
- A design that calls `$sdf_annotate` runs with an inout port whose net a port further inside joins to a net of another kind, such as `trireg` or `wand`, and with a port made of several signals, such as `.p({a, b})`. Both stopped with an internal error (23.3.3.7, 23.2.2.1, 32.4.4, #373).
- `%p` prints containers of structures that have a container as a member, such as `'{'{a:1, q:'{2, 3}}}`, which stopped with an internal error (#377), and containers of containers of structures, such as `rec q[$][$]` (21.2.1.7).
- `push_back`, `push_front`, `insert` and `pop_front` of a queue whose elements are containers of structures take and give a whole element (7.10.2).
- An array of class handles that is a property of an object, or a row of one, can be passed by reference. It stopped with an internal error (13.5.2, #386).
- `q <= @(x) 1;` works when `x` is a whole variable of type `real`, `shortreal` or `string`. It stopped with an internal error (9.4.5, #387).
- An element that a fixed-size array does not have, passed by reference or called with a method, as in `q[k].push_back(v)`, reads as the default of its type and ignores writes. It stopped with an internal error (7.4.5, 13.5.2, #385).
- Structures whose members have declared initial values can be joined into a dynamic array or a queue, as in `d = {q, x}` and `q = f`. It stopped with an internal error (7.2.2, 10.10, #388).
- `find`, `find_first`, `find_last`, `min`, `max`, `unique` and `map` are refused on an associative array with a wildcard index type, as the methods that return indices were (7.8.1, #389).
- `-Wkirima-race-blocking` reports races on variables without bits of their own, such as `real` and `string`. It reported those on integral types only (4.8, #391).

## [0.7.3] - 2026-12-24

This release ships a faster macOS executable, adds `-G` for top-level parameters, and extends randomization and associative arrays.

### Added

- `inspect --format=json` gives the file, line and column of every port and of every instance below a top.
- `randc` properties can have up to 16 bits instead of 8 (18.4.2). The history of a wider one is made at its first draw.
- `obj.randomize(a, b)` randomizes only the properties it names, also those that are not `rand` or whose `rand_mode` is 0, and `obj.randomize(null)` checks the constraints without changing anything (18.11).
- `-G<name>=<value>` overrides a parameter of the top modules from the command line, for a simulation, `parse`, `inspect`, `lib-create` and `--dump-sir`. A name that no top module has is an error.
- A class can call `pre_randomize` or `post_randomize` also when no class of its chain defines it, as in `super.pre_randomize()` (18.6.2). The call runs the nearest definition, or nothing.
- `%p` and `%0p` print associative arrays with integral, string and structure keys as `'{key:value, ...}` in the order of the keys (21.2.1.6), in `$display`, `$sformatf`, `$monitor` and the other tasks.
- Assignment patterns for associative arrays, such as `'{"a":1, default:7}`, run wherever an array value can stand (7.9.11). An array holds the default itself, so assignments change it, and `ref` arguments and class properties see it. Assigning another array copies the entries only: the target keeps its own default (7.9.9).

### Changed

- The macOS release archive holds an executable optimized with ThinLTO and a recorded profile. It takes 7% to 24% fewer host instructions on the 28 daily circuits. A build from source changes only with `-DKIRIMASIM_PROFILE_USE=<file>` ([Development Guide](docs/DEVELOPMENT.md#prepare-a-development-checkout)).

### Fixed

- A conditional operator with an x or z condition no longer stops with an internal error on queues and dynamic arrays whose elements are associative arrays (#350).
- With `--state=2`, `$isunknown` is 0 for every value, and `===`, `!==`, `case` and `$countbits` no longer take a known value for an x or z constant. A wildcard item made of parts, such as `casez (op) {2'b01, 2'b??}:`, now matches (#351).
- A method of a class in a module, an interface, a generate block or a package can call a system task or function of a VPI application. 0.7.2 stopped such a design with an internal error (#362).

## [0.7.2] - 2026-12-24

This release speeds up native simulation of combinational logic, extends VPI, DPI-C and concurrent assertions, and fixes container and diagnostic errors. Check the change to `always @*` below before upgrading a design with races.

### Added

- `unr-targets TOP CLOCK DUT.sv` writes the condition of each line and branch point of a small synchronous module, as the target table that kirimasim-unr reads (ASSERTION_COVERAGE_SPEC, "Code points in the coverage file").
- VPI applications can inspect callbacks and system task and function registrations, store data per call site and register functions returning `time` (#265).
- With `--wave-digest=sha256` and `--result`, verify a VCD or FST file against the bytes published by that run (#314). Leave the option off for live reading.
- VPI applications can print, flush and share multichannel files with `$fopen` (#265). Use `--logfile=<file>` to mirror simulation output, including channel 1, to a new file. Existing files are preserved.
- Concurrent assertions can sample run-time selects and fixed arrays, call pure integral helper functions and apply unary operators to sampled values. A typed sequence or property argument can take a queue or dynamic array of integral elements when the bit-stream cast has the required size (#228, #308, #309, #337, #341).
- DPI-C imports accept fixed-size unpacked formals. A dynamic array or queue can also supply a one-dimensional open or fixed-size formal (#242, #339).
- For containers of unpacked structures, select a whole fixed array member by reference, print associative records with `%p` and `%0p`, and use a constant default for missing associative keys (#338). String member defaults now survive allocation, missing reads and empty pops (#230).
- `vpi_user.h` declares the array value descriptor and its integer types, and shares the Annex K type guards. Use `vpi_get_value_array` for static variable and net arrays and `vpi_put_value_array` for immediate writes to static variable arrays. Net deposits and `vpiPropagateOff` remain unsupported (#283, #265).

### Changed

- `always @*` now runs inside static islands, under the conditions of `always_comb`. Ibex CoreMark takes 18% fewer host instructions. Intermediate values within one time step can differ in designs with races. With `--state=2`, an `always @*` also runs once at time 0, so an output whose inputs stay 0 is no longer left at 0.
- With `--tier=native`, the `always_comb`, `always @*` and continuous assignments of one level of a static island now run in one generated function. Ibex CoreMark takes 21% fewer host instructions. Results and their order do not change. `--report-tier` counts these evaluations in the new field `fused_evals`, and the first build of a design takes longer: 3.3 s instead of 2.6 s for Ibex, 24.0 s instead of 16.7 s for CVA6.

### Fixed

- Diagnostics identify the enclosing fixed array or structure member when a container of unpacked structures cannot be represented (#299).
- `svdpi.h` supplies the default `XXTERN` and `EETERN` macros during inclusion and respects prototype qualifiers supplied by the application (#271).
- DPI imports reject dynamic arrays and queues passed to an unsized `output` at the call site (7.7, #342). Use a fixed-size actual, or use `inout` to update the existing elements.
- A dynamic enum cast matches a declared value with X or Z bits exactly (#335). Constant evaluation preserves one-bit storage across postfix updates (#336).
- `$` selects the last element of a queue of records (#311). An indexed nonblocking assignment through a virtual interface captures the target instance and index when scheduled (#340).
- A rejected VPI system task registration no longer hides diagnostics in the source design (#288). A missing associative read of a whole record warns once per source position.

## [0.7.1] - 2026-12-22

This release adds expression and FSM coverage, extends array and clocking support, and fixes crashes and incorrect results in testbenches. Check the changes to `$cast` and `std::randomize` below before upgrading.

### Added

- Packed bit and part selects in `svdpi.h` and SV 3.1a packed accessors for functions imported as `"DPI"`, including open arrays of packed elements.
- DPI time queries use the same clock and reflected module and generate scopes as VPI.
- VPI plugins can compare current object identity, follow an array of indices through to a packed bit, and find the enclosing module with `vpiModule`.
- Nonblocking assignments to numeric instance properties, including fixed elements and packed parts. The update reaches the object selected when the assignment was issued.
- One-dimensional fixed integral array members of structures in dynamic containers, including references to individual elements across a wait. In queues and dynamic arrays, `%p` and `%0p` print these members in declaration order.
- `--coverage-root=<dir>` for relative source paths. `--code-coverage=expression` counts logical terms, including skipped terms. `--code-coverage=fsm` counts states and transitions of recognized registers.
- Sample histories support a gate on `$past`, `iff`, changes and edges on fixed packed storage, clocking block events and event lists. Procedures can use an inferred clock or a lexical default (16.9.3, 16.14.6).
- Clocking blocks accept `iff`, `or` and comma-separated terms. A clocking input can sample a pure integral expression (14.5, 14.13). An output skew of `#1step` waits one tick of the design's global precision (14.4).
- Function and task forms of `$cast` for integers, reals, strings, arrays and structures, and task casts to enumerations (6.24.2). A cast from a real to an enumeration rounds to the base type before comparing the items.
- Writes to part of a member of a queue, dynamic array or associative array element, and nonblocking concatenations and event-controlled updates through virtual interfaces (7.4.5, 10.4.2, 25.9).
- A property, element or member of an object can be passed by reference to a task that waits (13.5.2). Changing the handle during the wait leaves the reference pointing to the original object.
- `let` declarations in modules, interfaces, programs, generate blocks and clocking blocks (11.12). They were refused outside packages, the compilation unit, blocks and subroutines.
- Events as values (15.5.5): assigning an event variable in any scope, `null`, `==`, `!=`, `===`, `!==`, `case` and `inside`, events as conditions, `output`, `inout` and `ref` arguments, returned values, whole structures and fixed arrays with events, and arrays and structures of events in a class. Only an assignment to a class property ran.
- `wait_order` with and without `else` (15.5.4).
- The rest of `randsequence` (18.17): `if`, `case` and `repeat` items, `rand join` with its bias, productions with arguments, return values and recursion, weights computed at run time, and code blocks that declare variables, wait, `break` and `return`. Only acyclic productions with constant weights ran.
- `shuffle` on the fixed arrays, dynamic arrays and queues that `reverse` takes (7.12.2).
- An unpacked structure, an array of them or a container of them that a task takes by `ref` can be used in a `fork` in the task. It was refused as an automatic variable.
- `find`, `find_first`, `find_last`, `min`, `max` and `unique` on fixed-size arrays, dynamic arrays and queues of unpacked structures, with a `with` clause whose value can be compared, when the result is assigned to a queue or dynamic array of structures (7.12.1). `min`, `max` and `unique` were refused, and so were fixed-size arrays. The reductions take such arrays too (7.12.3).
- `item.index` in the `with` clause of every array method, nested ones too (7.12.4).
- `find` and the other locator methods, `min`, `max`, `unique` and the reductions on associative arrays, in the order of the keys (7.12.1, 7.12.3). The `_index` forms give a queue of the index type.
- The array method `map` (7.12.5) on fixed-size arrays, dynamic arrays, queues and associative arrays. Its result can be used wherever an array of its type can, and selects and further methods can follow the call. A result of structures is taken by an assignment.
- Unpacked array concatenation (10.10) into fixed-size arrays, and into queues and dynamic arrays of unpacked structures. Slices, typed patterns, conditionals and associative arrays can be its items. It took fewer kinds of items, and only queues and dynamic arrays of other elements as targets.
- Assigning a queue or dynamic array to a fixed-size array (7.6). When the number of elements differs at run time, kirimasim reports an error, assigns nothing and goes on.
- Assignment patterns as targets (10.9): `'{a, b, c} = arr` and `s_t'{a, x} = s`, also nested, in blocking, nonblocking, delayed and continuous assignments, as `output` and `inout` arguments and on output ports. Each element of the array or structure goes to the variable at its position. An element that is not of a bit-stream type, such as a `real`, is an error. They were refused.
- An output port that is an array can be connected to a slice of an array (23.3.3).
- Casts between all bit-stream types (6.24.3). Structures, arrays, queues, dynamic arrays and strings can be cast to each other and to and from packed values, and associative arrays can be cast to them. The bits are grouped anew. If the size does not fit at run time, the run reports an error and ends. Most of these casts were refused, and some gave a wrong value or an internal error ([#301](https://github.com/kurochan001/kirimasim/issues/301)).
- `$bits` of queues, dynamic and associative arrays, strings, and structures and arrays with such parts (20.6.2). It gives the number of bits at that moment. It was refused.
- Associative arrays, and structures and arrays with dynamically sized parts, as operands of `{>>{}}` and `{<<{}}` (11.4.14.1), and casts of such a stream to an unpacked structure or array. They were refused.
- Whole arrays and structures that an object or a virtual interface holds: fixed-size arrays, structures with array members and arrays of structures as class properties, and every array, container and structure of a virtual interface. They can be read, assigned, compared, passed, printed, used with the array methods, and loaded and saved by `$readmemh`, `$writememh`, `$fread` and their like, as those of a module can (7.2.2, 7.4.3, 7.6, 25.9; [#317](https://github.com/kurochan001/kirimasim/issues/317), [#318](https://github.com/kurochan001/kirimasim/issues/318)). They were refused.
- `foreach` with several indexes over a class property that is a fixed-size array of containers (12.7.3; [#319](https://github.com/kurochan001/kirimasim/issues/319)). It was refused.
- `==`, `!=`, `===`, `!==` and `?:` on associative arrays, and on queues and dynamic arrays whose elements are structures or containers (7.4.6, 11.4.11). Two associative arrays are equal when their keys and elements are equal. They were refused.
- Initial values of queues and dynamic arrays of unpacked structures, as variables and as class properties, and parameters that are unpacked structures, or arrays of them, at an index known only at run time (6.20, 7.2.2). They were refused.
- Fixed-size arrays as elements of queues, and such elements of queues and dynamic arrays as whole values: they can be read, assigned, compared, passed by value, pushed, popped and printed with `%p` (7.4.3, 7.10). This covers elements with one dimension of an integral type.
- Unpacked arrays of `byte` as text: with `%s`, as a format, as the input of `$sscanf` and as the target of `$swrite`, `$sformat`, `$sscanf` and `$fscanf`. A string literal can be assigned or cast to such an array of another size: it is left-justified, characters that do not fit are dropped, and the rest becomes zero (5.9, 21.2.1.7, 21.3.3, 21.3.4.3). They were refused.

### Changed

- A failed task call of `$cast` reports a run-time error, leaves the destination unchanged and continues. With `--fail-on-error`, an otherwise successful run exits with code 1.
- `$sscanf`, `$fscanf`, `$fgets`, `$fread` and `$value$plusargs` evaluate target indices and handles once before reading, even when they write nothing.
- The `nonstandard-randomize` warning from slang for arguments of `std::randomize` is an error by default (18.12). Use `-Wno-error=nonstandard-randomize` to restore the warning.
- The reductions (`sum`, `product`, `and`, `or`, `xor`) use the array as it was when the call started, also when the `with` clause changes it, as every other array method that returns a value does. The standard leaves the result open ([approved rule](docs/spec/VALUE_SEMANTICS.md#79-runtime-array-methods-approved-2026-10-25)).
- `unique` and `unique_index` on elements that are structures or fixed-size arrays, without a `with` clause whose value can be compared, are an error and no longer reported as not supported yet (7.12.1).

### Fixed

- A clocking output can drive a variable that also supplies the clock. Previously even driving another bit of the same variable caused an internal error (14.16).
- Event controls on clocking inputs evaluate selection indices once, including when a nonblocking update outlives the issuing task (14.15).
- A missing structure element in a container preserves the declared default of its fixed integral array member.
- `force`, `release`, `assign` and `deassign` take an element of a fixed-size unpacked array and a member of an unpacked structure or union. They were rejected as selects ([#286](https://github.com/kurochan001/kirimasim/issues/286)).
- `==?` and `!=?` compare class handles, interface class handles, chandles and `null` as `==` and `!=` do (11.4.6). They were rejected ([#287](https://github.com/kurochan001/kirimasim/issues/287)).
- Releasing an element of an array keeps the forced value when a continuous assignment drives only other elements. The element went back to the value it had before the force ([#290](https://github.com/kurochan001/kirimasim/issues/290)).
- The macOS release archive loads DPI-C libraries and VPI plugins that call the functions of `svdpi.h` and `vpi_user.h`, from the archive of 0.7.0 on. The executable of the 0.6.2 archive did not export them ([#289](https://github.com/kurochan001/kirimasim/issues/289)).
- A class handle that a subroutine takes by `ref` or `const ref` can be passed on to another `ref` or `const ref` argument. The run ended with an internal error before time 0 ([#291](https://github.com/kurochan001/kirimasim/issues/291)).
- A queue or dynamic array of unpacked structures with an `event` member is refused with its position. The run ended with an internal error ([#295](https://github.com/kurochan001/kirimasim/issues/295)).
- The checks of functions called in a constraint, an assertion, a checker variable's assignment, a covergroup or a net resolution, the check of `$bits` of a function call, and code coverage include the code blocks of a `randsequence`. They skipped them ([#296](https://github.com/kurochan001/kirimasim/issues/296)).
- The locator methods (`find`, `find_first`, `unique` and the others) on a queue or dynamic array use the array as it was when the call started, also when the `with` clause changes it, as they do on fixed arrays and as `min` and `max` do ([#297](https://github.com/kurochan001/kirimasim/issues/297)).
- An associative array can be assigned to another one, passed as an argument and returned when the two declarations write the same index type apart, such as `byte unsigned` twice, or `byte` and `bit signed [7:0]` (7.9.9). The run ended with an internal error ([#300](https://github.com/kurochan001/kirimasim/issues/300)).
- A slice of a fixed-size array whose index has more than 64 bits, or 64 unsigned ones, selects nothing outside the array. Such an index wrapped around, so a read gave elements that the slice does not select, and a write changed them ([#303](https://github.com/kurochan001/kirimasim/issues/303)).
- A cast to a bounded queue, and an assignment pattern with such a type, drops the elements beyond the bound wherever its value is used, also when the bounded queue is inside another array (6.24.1, 7.10.5). The elements were kept, and printing such a value with `%p` ended with an internal error ([#302](https://github.com/kurochan001/kirimasim/issues/302)).
- An element of an associative array can be a bounded queue and be assigned as a whole, and associative arrays whose elements are queues with different bounds can be assigned to each other, passed, returned and taken by `ref` (6.22.2, 7.9.9). The run ended with an internal error ([#304](https://github.com/kurochan001/kirimasim/issues/304)).
- In a constant expression or constant function, a queue has the bound of its own type: a cast, an argument, a returned value and an assignment drop the elements beyond it, and an unbounded variable no longer takes over the bound of its source (7.10.5). A cast of a cast, as `u_t'(b_t'(q))`, keeps the bound of the inner type (6.24.1). In both cases the result was wrong ([#305](https://github.com/kurochan001/kirimasim/issues/305)).
- A fixed-size array in a static variable can be an argument of a class method or a constructor, as an input, output or inout (8.6, 13.5). The run ended with an internal error ([#307](https://github.com/kurochan001/kirimasim/issues/307)).
- A dynamic array whose elements are fixed-size arrays, such as `byte d [][2]`, takes whole elements from a fixed-size array, an assignment pattern or a concatenation, and can be assigned to a fixed-size array and to one whose element bounds are written differently (6.22.2, 7.6, 10.10). It got wrong elements, or the run ended with an internal error. Printing such an array with `%p`, and assignments between it and arrays of queues or dynamic arrays, are now reported as not supported ([#306](https://github.com/kurochan001/kirimasim/issues/306)).
- The start of a run takes time in proportion to the size of a process or subroutine with very many branches. It grew with the square of their number: a process of 4,000 statements with conditional operators took 9 s before time 0 ([#312](https://github.com/kurochan001/kirimasim/issues/312)).
- A `ref` or `const ref` argument of an unpacked structure type takes an element of a queue, a dynamic array or an associative array, and a structure with such an array among its members (13.5.2, 7.10.3). The run ended with an internal error. An element of a class type in a queue or dynamic array, which ended so too, is reported as not implemented with its position ([#313](https://github.com/kurochan001/kirimasim/issues/313)).
- A select into a queue, dynamic array or associative array of a class property evaluates the expression that gives the object once, as `get().q[i] = v` and `get().m[k]` do. It ran twice, with its side effects, and so did that of `delete(key)` on an associative array (8.5, 11.4.1) ([#315](https://github.com/kurochan001/kirimasim/issues/315)).
- A row of an array of class handles with more than one dimension can be the actual of a `ref` or `const ref` argument (13.5.2). The run ended with an internal error ([#322](https://github.com/kurochan001/kirimasim/issues/322)).
- `?:` with an unknown condition gives the first of two equal associative arrays (11.4.11). It gave an empty array ([#323](https://github.com/kurochan001/kirimasim/issues/323)).
- A variable, parameter or type of a class can have the name of a virtual method of a class above it (8.14, 8.20). A call through a handle of the class above runs the method that the object had before, and a method further down overrides it again. The run ended with an internal error ([#316](https://github.com/kurochan001/kirimasim/issues/316)).
- The messages of a mailbox can be unpacked structures (15.4.9): `put`, `get`, `peek` and the `try_` forms take and give every member. Such a mailbox crashed kirimasim without a message. Messages that hold fixed-size arrays are refused with their position ([#325](https://github.com/kurochan001/kirimasim/issues/325)).
- `--code-coverage=branch` works on designs with `?:` in a concurrent assertion, a sequence or a property. The run stopped with an internal error. Such a `?:` has no row, as in the expression points; those in action blocks are counted ([#320](https://github.com/kurochan001/kirimasim/issues/320)).
- `always_comb`, `always_latch` and `always_ff` can write a member through a virtual interface while another process writes the same member of another instance (25.9, 9.2.2.2). The run stopped with an internal error. A member that such a block reads by the name of its instance wakes the block, also when the block writes that member through a handle ([#326](https://github.com/kurochan001/kirimasim/issues/326)).
- `always_comb`, `always_latch` and `always_ff` can call a virtual method while another process writes a variable that only an override of the method writes (8.20, 9.2.2.2). The run stopped with an internal error ([#327](https://github.com/kurochan001/kirimasim/issues/327)).
- A `trireg` that nothing drives follows its decay time and its delays when a `force` on it is released (6.6.4, 28.16.2.1). It kept the forced value for ever ([#328](https://github.com/kurochan001/kirimasim/issues/328)).
- At time 0 an `initial` reads the value that a driver gives to an element, a bit or a part of a net through an `inout` port, and to a net behind a switch or an `alias`, as it does for other nets. It read `x`, and the net changed to `x` before it changed to its value ([#329](https://github.com/kurochan001/kirimasim/issues/329)).
- A `$cast` that fails, and `first`, `last`, `next` and `prev` that find nothing, add no entry to an associative array of structures, arrays or containers that their target names (6.24.2, 7.8.7, 7.9.4). The entry was made before the result was known ([#332](https://github.com/kurochan001/kirimasim/issues/332)).
- `$cast` to a class handle fails for a value that is no class handle, and `$cast` to an enumeration fails for a covergroup and other types that cannot be cast to it: the function gives 0 and the task reports the error (6.24.2, 8.16). The first stopped with an internal error, and a covergroup could be taken as a number ([#333](https://github.com/kurochan001/kirimasim/issues/333)).

## [0.7.0] - 2026-12-19

P7 is complete. The [exit record](docs/notes/p7-exit.md) covers the UVM, RTL and parallel execution results and the work continuing in P15.

### Added

- `kirimasim inspect --format=json` now includes `parentPath` for non-top instances and `valueHex` for string parameters that cannot round-trip through UTF-8. The driver streams the selected hierarchy. [Format](docs/spec/INTROSPECTION_SPEC.md)
- Documented one-based byte columns for coverage and `first_error`, including UTF-8 source and tabs ([#279](https://github.com/kurochan001/kirimasim/issues/279)).
- `--result` records the SHA-256 of each successful coverage output in `files.coverage_sha256` so readers can detect a file overwritten by another run ([#280](https://github.com/kurochan001/kirimasim/issues/280)).
- Container methods on a fixed array property now use the selected queue, bounded queue, dynamic array or associative array ([#227](https://github.com/kurochan001/kirimasim/issues/227)).
- Designs with class objects now support `force` and `release` on nets and variables and procedural `assign` and `deassign` on variables. The override and any functions it calls must be independent of object state ([#229](https://github.com/kurochan001/kirimasim/issues/229)).

- A [name-table regression](tests/context/run_name_table.py) compares VM and native lookup with static islands enabled. The full check takes the 25 fixed workloads and Ibex as external inputs.

### Changed

- Native execution adjusts worker use to the batch size, reuses workers and commits results in order. `--sim-threads` still defaults to one. [CVA6 measurements](docs/measurements/2026-12-19/p7-exit/README.md)
- [Updated the slang base to `93c005b9`](docs/notes/slang-93c005b9-update.md). The front end now uses upstream member selection on virtual interface expressions and keeps patch 49 only for access through clocking blocks.

### Fixed

- DPI-C task exports now propagate a disable or process kill through the importing task without copying cancelled outputs (#249).
- [VPI](docs/spec/VPI_SPEC.md) evaluates expression arguments on each value request in the live caller. An unused argument has no side effects. Registration can override built-in system tasks and functions except timing checks. Finish and stop requests follow normal simulation control (#251, #259, #260).
- VPI now preserves errors across repeated queries, checks scalar selections and writes through automatic bindings, and corrects callback, registration and value conversions (#250, #252–#258, #263). A path at an unconnected variable output reports why there is no delay transfer (#262).
- Class-handle comparisons accept compatible interface and base-class views (#261).
- The external [test judge](docs/spec/TEST_SUITE.md#external-kirimasim-tests-cases) now checks output, diagnostics, waveform expectations and explicit numeric exit statuses (#264).
- A net with a delay that an inout port joins to a net of another kind no longer keeps the pull or supply of its declared kind. Until its first delayed value it is x, also when it is a `tri0`, `tri1`, `supply0` or `supply1` (#281).
- A module path runs when an output or inout port joins its destination to a select of a `wand`, `wor` or `uwire`. It ended with an internal error (#282).
- `type_option` of a covergroup, point or cross is refused as unsupported where it is used other than to read or assign one member, for example by `++`, as an `output` or `ref` argument or with `%p`. Version 0.6.2 ran these uses with wrong values and no message (#284).
- A read of a covergroup's `option` or `type_option` that a process waits on, in a `wait`, an event control, `always_comb`, `always @*`, a continuous assignment, `force` or `$monitor`, is refused as unsupported. The process did not see a later change of the option (#285).

## [0.6.2] - 2026-12-16

**Archive update, 2026-12-17 JST.** The [release workflow](https://github.com/kurochan001/kirimasim/actions/runs/49833020767) rebuilt the Linux and macOS archives from the original tag and replaced the SHA-256 file. The macOS arm64 build now targets 14.0. Download the archive and sums together.

A patch release of 0.6 with the P7 work done so far, and the first release with binary archives. The five UVM optimization tasks of P7, W1 to W5, are complete: the VM collects its heap only under pressure, lowering finds what subroutines write through their calls faster, and the five `spi_avip` tests run from saved SIR. `--sim-threads=N` runs independent generated bodies of a static island on several threads; `--code-coverage` records line, branch and toggle coverage; `kirimasim inspect` shows the elaborated hierarchy without simulating. The front end moves to upstream slang `ee345d42` with forty-nine patches on the fork that fix bugs of slang. Input that the standard makes illegal is now an error in many places where it was accepted, among them `%v` with an argument wider than one bit and a variable with an initializer in a static task, function or block without `static`. Random draws give different numbers from this version on, also with the same `--seed`. Archives for Linux x86-64 and macOS arm64 come with the release, and the setup action `kurochan001/kirimasim/setup@v0.6.2` installs one on a GitHub Actions runner.

### Added

- `--sim-threads=N` lets independent generated bodies in a static island run on up to N threads, including the simulation thread. The simulation thread commits their effects in order. The default is 1.
- `--code-coverage=toggle --coverage=counts.json` records bit transitions by instance at the end of each time slot.
- `--code-coverage=line,branch --coverage=counts.json` records line and branch hits by instance. The VM, generated code and fused regions agree for a given island setting ([P12 M2 checks](docs/measurements/2026-12-13/p12-m2/summary.md)).
- `kirimasim inspect` (P8 M1) shows the elaborated hierarchy, ports, connections and parameters in text or JSON without running simulation.
- `--collect=pressure|every-safe-point` (CLI.md 2.2, RUNTIME_ABI 6, P7 W2): when the VM collects the heap at the scheduler's safe points. `pressure`, the default, collects when the heap or the strings have grown to twice what survived the last collection; `every-safe-point` keeps the behaviour before, for tests and for finding a missing root.
- `tools/uvm_workload_timing.py` with `bench/uvm/spi_avip.json` (P7 W1): times a UVM workload by stage, checks each run's outcome before counting its time, and with `--compare` times two builds alternately in one series.
- Setup action (D3): `kurochan001/kirimasim/setup@<tag>` installs a release's archive on a Linux x86-64 or macOS arm64 GitHub Actions runner, checks it against the release's SHA-256 sums and puts `kirimasim` on `PATH`, with the version and the directory as outputs. The release workflow installs each published archive with it and runs the counter example on both tiers ([user manual](docs/USER_MANUAL.md#use-a-release-in-ci)).
- Release archives (D1): a workflow on `release: published` builds `kirimasim-<version>-linux-x86_64.tar.gz` and `kirimasim-<version>-macos-arm64.tar.gz` and attaches them with `kirimasim-<version>-SHA256SUMS`. An archive holds the driver, `svdpi.h`, the counter example, `LICENSE` and `THIRD_PARTY_NOTICES.md`. The VM runs from an archive without a compiler; `--tier=native` needs a C++20 compiler named `c++`, and `lib-create` stays a feature of a source build. The acceptance runs the counter example on both tiers from the published file.
- Containers of structures: queues, dynamic arrays and associative arrays of unpacked structures whose members have defaults (1800-2023 7.2.2; SIR_SPEC 4.2, 4.3; #203). Every element that such a container makes or reads without a given value takes each member's default: the elements of `new[n]` and the padding of `new[n](a)`, an associative entry that a member write or `++` makes, a read through an invalid index or of a missing associative entry, and a pop of an empty queue. Before, they stopped compilation as unsupported. A string member's default other than `""` stays unsupported.
- Class properties of structures: a class property that is one unpacked structure whose members have defaults (1800-2023 7.2.2, 8.7; #203). Every object that `new` makes, a derived class's included, starts with each member's default before its constructor's body runs, as a variable of that structure does, and the property's own initializer replaces them. Before, such a property stopped compilation as unsupported. A constructor's write to a member that has a default, in a `const` property, stays unsupported.

### Changed

- The front end is the fork's `6a300f10`: upstream slang `ee345d42` (master of 2026-12-14) with forty-nine patches: one is reported upstream and waits for an answer (#131), the upstream reports of forty-seven are held, and one is kept after upstream declined it (#125). The first keeps the excess arguments of `$sscanf` and `$fscanf` legal (21.3.4.3; #244); the others are listed under Fixed ([ledger](docs/notes/slang-patches.md)). The one patch of the previous pin, for #185, is fixed upstream ([update record](docs/notes/slang-ee345d42-update.md)). slang now rejects more code that the standard forbids, among it a write that another process makes through a task to a variable of `always_comb`, `always_latch` or `always_ff` (9.2.2.2, 9.2.2.4; SCHEDULER_SPEC 6.4) and a call of a virtual method in an event or wait expression (9.4.2).
- `--compat=vcs` and `--compat=all` also accept an assignment between unpacked arrays whose elements differ only in being two-state or four-state, converted element by element, and a space between the grave accent and the name of a directive (CLI.md 2.1).
- slang's `coverage-bin-value` warnings are off by default: kirimasim's own warnings for the bin values of 19.5.7 stay, with what each value does. `-Wcoverage-bin-value` turns them on (CLI.md 2.1). slang's new error for an edge-sensitive module path with no data source is off too, as 1800-2023 gives such a path a form without one (30.4.3); `-Wedge-path-no-data-source` turns it on.
- Native two-state execution uses width-masked integer temporaries in eligible straight-line bodies, including fixed slices of wide loads. [Scope and tests](docs/notes/p15-fewer-events-plan.md#implementation)
- Native execution can now use generated code for eligible members of a feedback loop while the VM runs the rest. The scheduler retains the original order and iteration limits ([P15 measurements](docs/BENCHMARKS.md#p15-coremark-2026-12-13)).
- Native execution can fuse independent regions, group consecutive nonblocking assignments and evaluate a closed chain of clocked and combinational copies in a single call. `--tier-check` identifies the first mismatching clock record.
- Native code can read indexed packed slices wider than 64 bits with a scalar index. Bounds diagnostics still use the VM.
- Format-1 SIR files (P7 W5) now allow 256 MiB of text and 256 MiB of list storage, up from 64 and 128 MiB respectively. When `--dump-sir=1` refuses a design for exceeding a limit, it reports the actual size and the limit. The per-body limits on temps and blocks are unchanged ([implementation](docs/notes/p7-w5-saved-sir-limit-proposal.md#implementation)).
- Lowering: propagating what subroutines write and read through their calls numbers the ranges taking part, so a range that a caller already holds is skipped at the cost of one mark instead of a coverage test (P7 W4). The SIR is the same: 69,333 comparisons of both dump formats over ctest found no difference. On `spi_avip`, from source on a cloud host, the tests took 11 to 19% less time, with peak RSS 6 to 8 MiB higher ([note](docs/notes/p7-w4-write-propagation-proposal.md#implementation)).
- Island tables (CODEGEN_SPEC, the design digest, P7 W3): tables that a VM run makes and uses carry no design digest, so no such run prints and hashes the design for them, and a design whose canonical text passes the 64 MiB of saved SIR gets island tables too. A run that generates code computes the digest once, streamed into SHA-256 with no size limit, and checks every table against it; before, `BoundTables::bind` printed the design a second time. On `spi_avip`, from source on a cloud host, the tests took 7 to 11% less time and about 156 MiB less memory, with the same output ([note](docs/notes/p7-w3-design-digest-proposal.md#implementation)).
- The VM collects at the scheduler's safe points only when the heap or the strings are under pressure (RUNTIME_ABI 6; UNSPECIFIED_BEHAVIOR J10), by the thresholds it already used at instruction boundaries. On `spi_avip`, from source on a cloud host, a 64-bit transfer test took 18% less time, with the same output ([note](docs/notes/p7-w2-collection-pressure-proposal.md)).
- `$urandom`, `randomize()` and the other random draws give different numbers from this version on, also with the same `--seed` (1800-2023 18.14.1; SYSTEM_TASKS 13.2, UNSPECIFIED_BEHAVIOR K1): every initialization generator, of each module, interface and program instance and each package, now starts from the default seed itself, as the standard gives, not from the seed XOR a hash of its hierarchical name. Two instances of one module now draw the same numbers (#210).

### Fixed

- `always_comb` and `always_latch`: what a function reads is no longer part of the implicit sensitivity when the function is called only inside a timing control, as in `#(f())`, `#(f() + 1)` or the count of `repeat (f()) @(posedge clk)`, since a name there is no part of it either (9.2.2.2.1; SCHEDULER_SPEC 6.3, amended 2026-12-16; #142). Such a block ran again when a variable that the function read changed. A call of the same function outside the timing control still adds what it reads, and the `iff` condition of an event expression added nothing before either.
- Virtual interfaces: a default argument of a task or function called through a virtual interface handle is evaluated in the instance the handle holds (13.5.3, 25.9; #247). A default that named a variable of the interface, or called a function of it, read a variable of no instance and gave 0.
- Net aliases: a member written as a typed assignment pattern of nets, such as `alias w = pair_t'{a, b};`, joins the bits of its elements in order, as a concatenation of them does (10.11, A.8.5; #206). slang dropped such a member silently, so the alias joined nothing; an inout port connected to such a pattern is joined the same way, where it was reported as unsupported.
- Constant functions: a `foreach` loop that names no loop variable, such as `a[,]` or `a[, ,]`, runs no iteration when a parameter is evaluated, as at run time (12.7.3; #126). It ran once.
- Array methods: an index argument after an omitted iterator argument, as in `a.find(, p) with (item.p > 1)`, is accepted (7.12; #175). It was an error.
- Associative arrays: `first()`, `last()`, `next()` and `prev()` accept an integral index variable of another size or signedness than the index type; a smaller one makes them return -1 with the index truncated (7.9.8; #245). It was an error.
- Array queries: `$left`, `$right`, `$low`, `$high`, `$increment` and `$size` with a constant dimension out of range return `'x` of type `integer` (20.7; #75). It was an error.
- Configurations: a `use` clause that gives named parameter assignments without `#( )`, as the grammar of 33.4.1 writes them (`use .N(7)`, `use leaf .N(7), .M(6)`, with or without `: config`), is accepted and sets the parameters (33.4.1, 33.4.3; #174). It was a syntax error.
- Configurations: `use #()` sets every parameter of the instances it selects back to its default also when a `defparam` sets one, as a configuration's override takes precedence over a `defparam` (33.4.3; #188). The `defparam`'s value was kept.
- Interfaces: a call through a modport, including one that names an interface port of the modport hierarchically from outside its module, takes the default arguments of the modport's import prototype, not those of the subroutine's declaration, and may omit an argument that only the prototype gives a default for (25.7; #120). The declaration's defaults were used, and such a call was an error.
- A `tran`, `tranif0` or `tranif1` between a net of a user-defined nettype and a net of an alias of that nettype is accepted, as the two nettypes match (6.22.6, 28.8; #173). Nets of user-defined nettypes do not run yet.
- A derived covergroup (`covergroup extends`) may declare a cross with the name of a cross of its base, and it replaces the base cross (19.4.1; #95). Covergroup inheritance does not run yet.
- Constant functions: a constant function call starts each static local variable from its initializer, so a localparam set by a function with `static int acc = 10;` takes the value the same call gives at run time (13.4.3; #68). The initializer was skipped with a `static-skipped` warning and the variable started from 0. An initializer that reads the call's arguments keeps the warning, and one that reads a module variable makes the call an error.
- A constant `$typename` whose expression refers to an element of a dynamic array, queue or associative array, or to a non-static class property, is an error (20.6.1; #171).
- A value parameter or local value parameter of the base class read through `super` is an error where a constant expression is required, such as a packed or unpacked dimension, a parameter value, a replication count or a part-select width (8.15; #176, #121).
- Streaming: a class handle in a stream no longer counts as its class's whole width in the compile-time size checks, since a null handle adds no bits (11.4.14.1, 11.4.14.3; #222). Streams whose other parts fit, such as 24 bits unpacked into a null handle, a handle and a byte, were rejected. Class handles in streams do not run yet.
- Streaming: a class with a member that leads back to its own type, such as a list node, is accepted as a stream operand (11.4.14.1; #177); it was rejected as not a bit-stream type. Bit-stream casts, `$bits` and the source of an unpacking still reject it (6.24.3). Class handles in streams do not run yet.
- Compilation units: a declaration left open at the end of a file, such as a module whose `endmodule` is in the next file, now continues through the following files until it ends; each file otherwise stays its own unit (3.12.1; #124). Each file was parsed alone and the open declaration reported as an error.
- Specify blocks: an edge-sensitive path declared again with the same edge and condition, and edge-sensitive paths that reference one port in different ways (entire port, bit-select, part-select), are errors (30.4.4.3; #200); slang reported them only with the warning dup-timing-path. A `$width` check with a notifier and no threshold, such as `$width(posedge clk, 5, , n)`, is an error too (31.4.4); it was accepted.
- Compile-time checks: an x or z digit (`x`, `X`, `z`, `Z`, `?`) right after an octal escape of fewer than three digits or a hexadecimal escape of one digit in a string literal, such as `"\x4z"` (5.9.1); a reference in the expression of a `type` operator to an element of a dynamic object, that is an element of a dynamic array, queue or associative array or a non-static class property (6.23, 8.19); an initializer of a member of an unpacked structure with a union member (7.2.2); and an element of a dynamic array passed to a `ref` or `const ref` argument in the action of a deferred assertion (16.4), are errors (#82). They were accepted.
- Assertions: a typed formal of a sequence or property of a type that assertions do not allow, such as `chandle`, a class or a virtual interface (16.8.1, 16.8.2, 16.12.18), and a reference to an `event` formal outside an event expression, such as `sequence s(event ev); a ##1 ev; endsequence` (16.8.1), are errors in the declaration itself (#195); they were reported only when an instance used them, or not at all. A clocking skew that is a real number without a time unit, such as `#1.5`, is an error too (14.3); it was accepted.
- Compile-time checks: an absolute `` `include `` path in angle brackets and code after an `` `include `` on its line (22.4), a comment or code after a `` `line `` directive (22.12), a directive whose arguments are on a later line (22.2), duplicate names in a generate block that is not instantiated (23.9), a hierarchical name in a config parameter override that is not the only term, goes through a generate block or an array of instances, or is indexed by a design parameter (33.4.3), and a config cell clause that names a package (33.4) are errors (#79). slang accepted them; a cell clause naming a package was only warned about as unused.
- Interfaces and modports: an implicit `.name` connection of a generic interface port (25.3.3), an interface port actual whose first scope is a generate block or an element of an array of instances (25.3), and a call through a modport, also one that names the port hierarchically, that binds arguments by name or uses a default value when the modport imports the subroutine by name only, or by a prototype that does not name the arguments or give that default (25.7), are errors (#80). slang accepted them.
- Streaming: an untagged union held by another stream operand (a structure's member, an array's element, a class property) is streamed by its first-declared member, as one that is a whole operand already was (11.4.14.1, 11.4.14.3; #83); it was rejected as not a bit-stream type, and a constant function that unpacked a stream into a union stopped with an internal error. Bit-stream casts, `$bits` and the source of an unpacking still reject unions (6.24.3). Unpacked unions do not run yet.
- Assertions and clocking: a sequence that can never match is an error where a match is needed, that is a sequence used as a property and the antecedent of `|->`, `|=>`, `#-#` and `#=#` (16.12.22); named sequences that depend on each other through an actual argument, such as `s7(s9)` where `s9` instantiates `s7`, form a cycle, which is an error (16.8); and `assign` or `force` to a variable that an output clockvar writes is an error (14.16.2) (#195). slang only warned about the first with seq-no-match and accepted the others.
- Specify blocks: a timing check event condition that refers to more than one signal, such as `&&& (en1 && en2)`, is an error (31.7; #200); the logic that combines them goes in a separate signal. A specparam declared in a specify block and named in such a condition, such as `$setup(d, posedge clk &&& (en == S), 3)`, is that specparam (6.20.5); slang took the name for an implicit net and reported a redefinition.
- Nets: a uwire net may be an inout port or be connected to one (6.6.2, 23.3.3.6; #71). The nets on the two sides of the port merge, so drivers on both sides, or inside two instances, are an error, as is a pass switch terminal on a net merged with a uwire net. slang rejected every inout uwire port and every uwire net connected to an inout port.
- Compile-time checks: a design whose every module is instantiated somewhere, such as two modules that instantiate each other, has no top-level module and is an error (23.3.1; #79); slang only warned that no top-level module was found. A constant call of a function that calls a constant function where its own body needs a constant expression, such as the width of a local declaration, is an error (13.4.3; #82), and so are `force` and `release` of a variable written by both continuous and procedural assignments (10.6.2; #82). They were accepted.
- Real expressions: a `shortreal` expression whose value goes to a `real`, such as `r = z + n`, `(z + n) + 0.5`, a `real` argument, return value, cast or parameter value, or a conditional with a `shortreal` and an integral branch, is computed as `shortreal` and then converted, at run time and in constants alike (11.8.1, 11.8.2, 11.4.11; VALUE_SEMANTICS.md 1.5; #125). slang widened it to `real`, so `localparam real X = 1'b0 ? S : 16777217;` gave 16777217.0 instead of 16777216.0, and run-time arithmetic around a `shortreal` kept double precision.
- Virtual interfaces: a member select on any expression of virtual interface type, not only on a name, reaches the component of the instance it holds: a call of a function or method that returns a handle (`get_vif().x`, `get_vif().f()`, `c.get().x = 1`), a property of a class handle that a call returns (`get_cfg().vif.x`) and a parenthesized handle (`(h).x`), with paths through a clocking block (`get_vif().cb.x`) and the limits of a modport as through a variable (13.4.1, 25.9; #131). slang reported invalid member access.
- Module paths: an `ifnone` path with an edge is an error (30.4.4.4), where it was reported as unsupported.
- Timing checks: a negative limit that the check's table makes non-negative, of `$setup`, `$hold`, `$removal`, `$recovery`, `$skew`, `$timeskew`, `$fullskew`, `$width` or `$period`, is an error (31.3, 31.4). It was a warning, and the limit was used as 0; `-Wno-error=negative-timing-limit` gives that back (UNSPECIFIED_BEHAVIOR.md O11).
- Clocking: a cycle delay whose constant count is negative is an error (14.11), as is a clocking skew that is neither a time literal nor a constant expression giving a non-negative integer (14.3); they were warnings. The argument of `$isunbounded` that is not a parameter name, such as a variable or a literal, is an error (20.6.3); it was accepted. `-Wno-error=invalid-clocking-delay` and `-Wno-error=isunbounded-param-arg` make them warnings again (CLI.md 2.1).
- `%v` with an argument wider than one bit, such as a vector net, a vector variable or the literal `1`, in a literal format is an error (21.2.1.4: each `%v` takes a scalar reference; #121); it was shown as scalar tokens joined with `_`. `-Wno-error=format-multibit-strength` keeps that extension, as a warning, and a format given at run time is not checked (SYSTEM_TASKS.md 3.10, CLI.md 2.1).
- A variable declared with an initializer in a static task, function or procedural block, where it could be declared automatic, is an error without the keyword `static`, such as `int x = 1;` in an `initial` block (6.21; #82); slang reported it with the warning explicit-static. `-Wno-error=explicit-static` makes it a warning again (CLI.md 2.1).
- SDF: an `IOPATH` value that leaves its pulse limits empty keeps their times when it changes the delay (32.5). A limit kept as a percentage of the delay followed the new delay.
- DPI: an enumeration as the result of an imported or exported function crosses as its base type (35.5.5, H.7.3; #123).
- A nested program or module whose parameter port list gives every parameter a default and that has no ports is instantiated implicitly (23.4, 24.3; #132).
- A module that calls a task or function of a program, or reads or writes its variables, is an error (24.3, 24.5; #172).
- A constant `$typename` gives the same string for every variable of one anonymous structure, union or enumeration declaration (6.22.1, 20.6.1; #240).
- SDF interconnect delays (1800-2023 32.4.4, 32.5; UNSPECIFIED_BEHAVIOR O17): an `INTERCONNECT` whose source port is around the load now delays what reaches the load from above that port, not the drivers inside it (#219); an item to a load point now reaches every load point inside it in the file's order, so a later item to an outer port replaces or adds to an inner one's earlier values (#220); an inout port between whole nets with no driver inside is now a load point, as an input port is, and an `INTERCONNECT` whose load is an output or inout port around its source now delays the load points above that port, though not the nets themselves (#221, #239); a source's row on a net with several sources now counts its delay from its own change, also when other drivers hold the net's value; and an `INTERCONNECT` whose source is an input port not around the load, or a net, is now warned before it is annotated as a `PORT` (#223).
- Two-state execution now preserves wildcard masks in constant patterns for `casez`, `casex`, `==?`, `!=?` and `inside` (#225).
- Virtual interfaces: an event control on a member reached through a virtual interface handle, such as `always_ff @(posedge v.clk)` or `@(posedge v.clk)` in an initial procedure, task or fork branch, was recorded as a write of that member in every instance. When an `always_ff` procedure waited on the member or wrote it, compilation stopped with an internal error of the SIR verifier (exit code 3) (#208). The event control now writes nothing; it is evaluated when the wait is armed, so a handle that is still null then is the fatal error `null virtual interface` (1800-2023 9.4.2, 25.9; SCHEDULER_SPEC 9.5; UNSPECIFIED_BEHAVIOR D10).
- Virtual interfaces: when the design had no instance of an interface, code that read, wrote, waited on or called through a virtual interface of that type stopped compilation with an internal error of the SIR verifier (exit code 3), even where it never ran (#226). It now compiles and runs; such a handle can only be null, and an access through it that runs is the fatal error `null virtual interface` at the access, as with instances (1800-2023 25.9; SIR_SPEC 3.2.3).
- Randomization: in `randomize() with {...}`, a property reached through a `rand` handle that was itself read through a null handle ended the run with `null class handle access` before the constraints were evaluated, as kirimasim read that handle to see whether it held the randomized object; the handle is now read through the same checks as other state, a handle read through null is not the randomized object, and the constraint meets the evaluation error that other reads through a null handle meet.
- Randomization: an evaluation error in the constraints (18.5.12) ended the run with exit code 2 when it was an index out of range or a read through a null handle that no guard removed (#211), and gave only the configurable `kirima-randomize-failed` warning when it was a guard that evaluated to an error (#212). Both now fail the call with an error line at the call, counted as `$error` is (so `--fail-on-error` makes the run end with code 1); `randomize()` and `std::randomize()` return 0, change no variable, and the run goes on (RANDOMIZE_SPEC, SCHEDULER_SPEC 16.2). `--randomize-fail=error` still ends the run at such a call, and a state value with x or z bits in a constraint still ends it as before.
- Semaphores: `try_get()` with a negative key count reported its error and then ended the run with exit code 2, so the calling process never received the result 0 that 15.3.4 gives (#209). It now reports the error in the same line, counted as `$error` is (so `--fail-on-error` makes the run end with code 1), returns 0, and the run goes on with the keys unchanged (SCHEDULER_SPEC 16.2). `put()` and `get()` with a negative key count still end the run.
- Module paths: a net of an interface instance that the specify paths of two modules named through their ports, such as the destination of a path in one module and the source of a path in another, stopped compilation with an internal error of the SIR verifier (exit code 3) (#201). Each module now has its own declaration of the net, and the paths delay it as they do when one module names it.
- Negative timing checks: with `--negative-timing-checks=on`, a `$setuphold` or `$recrem` whose terminal's port was connected to a net of the parent, including a net driven by a constant or passed down through another port, stopped compilation with an internal error of the SIR verifier (exit code 3) (#234). Such a port shares the net of its connection (23.3.3), and the delayed signal now follows that net, as it already did for ports connected to variables or constants.
- Associative arrays: a `foreach` whose body deleted or inserted keys walked the entries by position, with the count taken when the loop began, for every index type but a class: deleting the visited key skipped the next one, and the remaining iterations ran with the default key, which was not present, so that reading its element warned and gave the default value (#224). Every index type now follows UNSPECIFIED_BEHAVIOR J9, the rule class keys already had: after each iteration the loop continues with the least key now present that is greater than the one just visited. `foreach` over an associative array nested in another whose keys are structures, such as `foreach (a[i, k])` over `int a[key_t][key_t]`, was reported as unsupported and now runs.
- Diagnostics inside macro expansions (CLI.md 4): kirimasim's own errors and warnings for a construct written through a macro, such as `unsupported: system task $save` or `$timeformat unit must be between -15 and 2`, named column 0, and `first_error` of the result file had no column. They now name the place slang names for its own diagnostics: the macro invocation for text of a macro body, and the place where an argument's text is written for text of an argument.
- Positions inside macro expansions (SIR_SPEC 1, 2): a covergroup declared through a macro stopped compilation with an internal error of the SIR verifier (exit code 3), with or without coverage options. Every position that SIR keeps now names the outermost macro invocation in the file where it is written, as code coverage rows already did, and an expansion adds no entry to the source table. Before, text expanded from a macro had column 0 and its own entry in the table for each expansion, so the row of a `cover property` written in a macro, the run-time warnings of such text and `--dump-sir` showed column 0.
- `tools/merge_coverage.py` merges coverage files with toggle points (`code-2`) and expression points (`code-3`), by the merge rules of code points that ASSERTION_COVERAGE_SPEC keeps for them. Before, it rejected every `--code-coverage=toggle` file with "incompatible code coverage definitions".
- Soft constraint priorities (1800-2023 18.5.13.1; RANDOMIZE_SPEC, UNSPECIFIED_BEHAVIOR K9): the object of a later rand handle, or of a later element of an array of handles, now ranks above an earlier one's, an object held by several handles in the latest one's place; a later `foreach` iteration ranks above an earlier one; and a container's soft constraints rank above all that it holds, also when a held object is of a derived class (#213).
- Randomization (1800-2023 18.5.9, 18.5.3; RANDOMIZE_SPEC, UNSPECIFIED_BEHAVIOR K7): `solve ... before` now solves in sets, so the variables of one list are not ordered among themselves and a partially ordered variable joins the latest set, and an ordering between variables that no constraint joins no longer merges them (#214); a `dist` range's weight now belongs to the range as a whole, shared among the values the other constraints leave (#216).
- Randomization beyond the exact choice's bound (1800-2023 18.5.9; RANDOMIZE_SPEC, UNSPECIFIED_BEHAVIOR K7): the solver first narrows each variable of a group to the least and greatest values its legal combinations have, and when those ranges hold no more combinations than that bound (2^16, or 2^17 for array sizes) the choice is exact over them. A wide variable with few legal values, such as `rand int len` limited to a few values, no longer skews the other variables of its constraints (#215).
- The implicit sensitivity of selects from unpacked arrays and structures (1800-2023 9.4.2.2, 9.2.2.2.1, 11.5.3; SCHEDULER_SPEC 6.3, 9.2): `always @*` now waits for a change anywhere in the variable it selects from, its identifier, as `arr[i].f` waits for `arr[k].g` too (#140); `always_comb` and `always_latch` take a whole element they copy, pass or compare, such as `arr[0][i]`, by its longest static prefix `arr[0]`, not all of `arr` (#141).
- Waits on a method call (1800-2023 9.4.2, 9.4.3; SCHEDULER_SPEC 9.1): an event control or a wait condition whose expression calls a method of an object, directly or through a virtual method, now wakes when a field that the method reads changes, as one that calls a function already did (#165).
- Event controls on clocking variables (1800-2023 14.15; SCHEDULER_SPEC, "Approved clocking blocks"): the indices of a select of a clocking input or inout that are not constants are now evaluated once, when the event control executes, instead of following later changes; a nonblocking assignment's event control with such an index is reported as unsupported (#166).
- Highz drive strengths (1800-2023 10.3.4, 28.3.2; VALUE_SEMANTICS 5.5): a gate or a continuous assignment with `highz1` or `highz0` now drives z for that value when it is the only driver of its net too, not only when the net has other drivers or is shown with `%v` (#157).
- Replications by zero (1800-2023 11.4.12.1): the operand of a replication with a zero multiplier is now evaluated once, so its side effects happen, while it still adds no bits (#163).
- The size of `new[]` (1800-2023 7.5.1): the size is converted to `longint` as the standard gives its type, so its x and z bits are 0 instead of ending the run with an error (#156).
- `$finish(2)` and `$stop(2)` (1800-2023 20.2; SYSTEM_TASKS 10.2): after the statistics, a line `kirimasim: info: usage cpu <s> s, memory <n> bytes` now gives the CPU time and peak resident memory of the process (#161).
- Time literals (1800-2023 5.8): a time literal read as a value is scaled to the time unit of its scope and no longer rounded to the precision, so `555ps` in a scope of 10ns is 0.0555; a delay still rounds (#164).
- A write in a branch that a constant condition skips, to an element chosen with a genvar, no longer stops the run with an internal error of the SIR verifier (#144).
- An address in the file of `$readmemb` or `$readmemh` outside the range of the arguments is now reported as an error, as `$error` is, not as a warning; loading still stops there, the words before it stay and the run goes on (#146).
- A word of `$readmemb` or `$readmemh` for a memory of an enumerated type with a digit above the width of the base type that is not 0 is now out of range, an error that stops reading, and no longer takes the value of its low digits (#162).
- A 4-state index expression with X or Z is now an invalid key of an associative array whose index type is 2-state, such as `int`, or narrower than the expression: a read gives the value of a nonexistent entry, a write is ignored, `exists` gives 0 and `delete(index)` removes nothing, each with a warning, instead of using the key with those bits cleared (#155).
- VCD and FST dumps now write the name of a scope that is an escaped identifier, such as an instance `\u.x`, a named block or a generate block, without its backslash and the white space that ends it, as `u.x` and `u.x[0]` for an element of an array, as they already wrote the names of variables (#147).
- A port that connects a net to a net with a `uwire` on either side, and whose two nets are not merged into one, such as a port of a different width, now gets the warning `kirima-uwire-not-merged` (#167).
- A read of an interface member through a virtual interface that would be part of the implicit sensitivity of `always_comb` or `always_latch`, in the block or in a function it calls, or of `always @*`, is now an error, as 25.9 does not let such members be in a sensitivity list; before, the block was made sensitive to that member in every instance. A read through a virtual interface held by a class object no longer adds that member to the sensitivity of `always_comb`, as a reference to a class object adds nothing (#186).
- An item of a `solve ... before` list written in parentheses, such as `solve (x) before y`, and a soft constraint that reads no random variable, such as `soft mode == 2` on a state variable, are now errors in every constraint block of a class, whether or not it is randomized (18.5.9, 18.5.13.1). They were accepted before, and the soft constraint was solved as an ordinary one. (#183, #184)
- An inout port between two whole nets now collapses them into one net even when either has a delay of its own, and that net takes the delay of the net whose kind Table 23-1 selects, not the other's (23.3.3.7). Before, each net kept its own delay, so an internal `wand #3` port on an external `wire #7` net changed after 7 ns outside. Input and output ports with such nets stay continuous assignments. (#207)
- In a `foreach` over nested dimensions, an inner dimension now ends when the body removes the outer entry that holds it, and the loop no longer reads that entry again: it warned about a read of a nonexistent associative array entry that the program did not write, or went on through the elements of the removed entry (12.7.3; UNSPECIFIED_BEHAVIOR J11). (#238)
- `$typename` gives the anonymous types declared in an unnamed block their own names: they are numbered with those of the named scope around the block, so the types of two unnamed blocks, or of one and the scope around it, no longer share a name (20.6.1, 6.22.1; SYSTEM_TASKS.md 8). (#139)
- A VPI routine now costs the same late in a run as early in it: handles, names, value-change callbacks and scheduled writes are found through indexes instead of walks over every handle, callback and write made since the start, so a run with a callback on every time step no longer slows down with the square of its steps. (#198)
- `illegal_bins` of a `default sequence` now stops the run with an error at a sample that a default sequence would count, when no other transition bin of the point ends there and none is still pending; it was counted as an ordinary `default sequence` and reported nothing. (#193)
- A coverage bin value whose x or z bits its expression computes, as from a division by zero or a parameter it names, now takes no part in its bin, with a warning; a value written with x or z digits is still matched by case equality. (#196)
- The coverage file now names a covergroup declared in a class by its class and its identifier, as in `p::holder::cg`, so that two covergroups of one class no longer share a `type`. (#204)
- The action controls of `$assertcontrol` 6 to 11 and their named tasks (`$assertpassoff` and the others) now reach only the attempts of a concurrent assertion that start after the call; an attempt already executing keeps the controls it started with. (#194)
- A sequence of a transition bin that cannot be matched without matching an ignored or illegal transition is now removed from the bin, and a bin left with no sequence is empty and stays out of coverage (19.5.5, 19.5.6). (#192)
- With `--negative-timing-checks=on`, a module path output now changes no earlier than the delayed signal of its source when that delay is longer than the path delay, also when the function reads the undelayed terminal (31.9.1). (#235)
- A local variable passed as an entire argument to a sequence instance whose `triggered` or `matched` is read as a whole Boolean of a sequence now flows out of the method with the value of each match, forking the thread for matches with different values (16.10). (#191)
- A state-dependent path condition and a timing check condition now take a parenthesized min:typ:max expression and a system function call whose value is a constant; a call of a function of the design, or of a system function whose value is not constant, is now an error of the design that names 30.4.4.1. (#97)
- `cover sequence` now runs its pass statement, and counts a match, once for each match of each attempt with its multiplicity: two matches of `and`, `or`, `intersect`, `first_match`, a concatenation or a repetition that end on the same clock event are two (16.9.5, 16.9.7, 16.9.8, 16.14.3; UNSPECIFIED_BEHAVIOR L18). (#190)
- An unsized constant number in a concatenation, `'0`, `'1`, `'x` and `'z` among them, is now an error (11.4.12); calling a nonvoid function as a statement without a cast to `void` now warns (13.4.1). `-Wno-error=unsized-concat` and `-Wno-unused-result` undo these (CLI.md 2.1). (#82, #169)
- An `always` procedure with no timing control now runs, repeating at its time until something ends the run, as UNSPECIFIED_BEHAVIOR A2 says, instead of being rejected (9.2.2.1). (#130)
- A value parameter or local value parameter of a class can be selected through a handle, `h.P`, including an element of an unpacked array parameter and a parameter of an interface class through an interface class handle (8.5). (#243)
- Elaboration-time `$fatal`, `$error`, `$warning` and `$info` give the line of SYSTEM_TASKS.md 10.1, `<file>:<line>: <severity>: <message> [<scope>]`, naming the scope of the call, a generate block included; `$warning` and `$info` there no longer stop the design as not supported (20.10.1). (#170)
- A package referenced before it is compiled is an error at the reference: an import, an export or a `p::name` that comes before the package in the order of compilation, which is the files of the command line in order and then the place in each file (26.3, 3.12). slang accepts packages in any order on purpose, so front checks the order itself ([proposal](docs/notes/front-order-and-bin-checks-proposal.md)).
- A covergroup expression that reads a name other than a constant expression, a constant of the enclosing class or an argument of the covergroup that is not `ref`, such as a package `const` or a module variable, is an error (19.5). This covers a bin's value, range, transition, size or `with` clause and a cross bin's `intersect` or `with`. slang checked only bin counts, and accepted any `const` variable there.
- A function called by a constraint, a concurrent assertion outside its match items, the right side of an assignment to a checker variable, a covergroup expression or a nettype as its resolution function is an error when it, or a function it calls, writes storage outside itself, keeps a static local from one call to the next, prints or reaches files, draws random numbers, forks, triggers an event, calls an imported function that is not `pure` or sets `rand_mode` or `constraint_mode` (6.6.7, 16.6, 17.8, 18.5.11, 19.5). In a covergroup expression it also may not read a variable outside itself that is not constant, or call a system function that is not a constant one, and a resolution function may not write its input array. slang checked only argument directions.

## [0.6.1] - 2026-12-07

The embedding plan is complete: its five milestones, M0 to M4, met their exits by 2026-12-07. The plan was written for P6 and moved to P7 when P6 was judged complete with its timing plan, so it is released as a patch release of 0.6. `kirimasim lib-create` makes a DPI-C library of a design: a header, a shared and a static library, and a wrapper module that a SystemVerilog host compiles in place of the design's top. kirimasim and Verilator 5.054 run the library as hosts, and each instance writes its waveforms to a file of its own. CI runs the wrapper and waveform matrices on Linux and macOS, with Verilator as the host on macOS. On Ibex CoreMark, the library inside Verilator takes within 0.4 s of kirimasim's direct run of the same tier over 433,198 cycles; inside kirimasim it adds about 3 s (docs/notes/p6-embedding-m4-execution.md).

### Added

- `kirimasim lib-create` (CLI.md 1, P7 embedding M1 to M4): for a design that LIB_EXPORT_SPEC 2 accepts, it writes the header `<name>.h`, the shared library and `lib<name>.a`, whose only visible symbols are the five entries of LIB_EXPORT_SPEC 5; the model runs on the VM, and with `--tier=native` also on the generated code that a direct run with `--tier=native` loads; each construct that LIB_EXPORT_SPEC 2 refuses is an error at its position, with exit code 2. The model's names begin with the scope that `km_<name>_create` is given in place of the top's (LIB_EXPORT_SPEC 4, rule 8), so its messages, `%m`, `$stacktrace` and `$urandom` read as in a direct run with the design there. It also writes the wrapper module `<name>.sv` (LIB_EXPORT_SPEC 3, embedding M2): a module named like the top, with the top's ports as vectors and scalars of their widths and signedness, its value parameters checked at elaboration, and a time unit exactly when the top has one, which a SystemVerilog host compiles in place of the top's sources, with the shared library given by `-sv_lib`. Verilator 5.054 runs it as the host too, as a test shows where Verilator is installed (embedding M3); with Verilator, the checks of the parameters stop elaboration as its warning `USERFATAL`, unless warnings are made non-fatal. Each instance of a library dumps to a file of its own, named with its wrapper's hierarchical name, with that name's components as the scopes around its top and the date and version in its header, and `lib-create` takes `--wave`, `--wave-scope` and `--wave-glitches` for its instances (WAVEFORM.md 8, embedding M4).
- Constraints: `$` as a bound of a range of `inside` and `dist` (1800-2023 11.4.13, 18.5.3), the lowest or highest value of the subject's type, in a constraint block, `randomize() with` and `std::randomize() with`; before, it stopped compilation as unsupported.
- Constraints: class properties as the variables of `std::randomize()` in a method of the class (1800-2023 18.12), named by their own names or through `this` or `super`, in the call and in its `with` block; before, they stopped compilation as unsupported. SIR_SPEC 5.8 lets `object.ref` give `randomize.vars` its references.
- Virtual interfaces: a class-handle variable of the interface as a member through a virtual interface (1800-2023 25.9), read, written, also with a nonblocking assignment, and used to call a method or write a property of its object; before, it stopped compilation as unsupported.

### Changed

- SIR (SIR_SPEC 5.14): the calling scope of messages, `$stacktrace`, `report.defer`, formats given at run time and `$vpi.call`, the covergroup name of `$coverage.new`, the scope of a context DPI-C import declared in an instance, and the scope of each `%m` of a constant format are `name` operands, which `--dump-sir` writes as `name "<scope>"`. Front writes `%m` of a constant format as `%s` with the scope among the values; the output does not change. SIR saved before, with texts there, loads and runs as before.

## [0.6.0] - 2026-12-06

P6 is complete, judged on 2026-12-06 with its timing plan: switch-level modeling, module paths and timing checks, with the four additions that its approval brought into P6 (`trireg` and delays declared on nets, SDF, and VPI for paths and checks). kirimasim runs `trireg` nets and `alias`; module paths of every form, with pulse control; the twelve timing checks, negative limits included; `vpi_get_delays` and `vpi_put_delays` on paths and checks; and `$sdf_annotate`. A netlist of 358 IHP sg13g2 cells synthesized by Yosys runs with an SDF file from OpenSTA and with its timing checks, and matches its RTL for 20,000 cycles on both tiers, with the same checksum as Icarus 13.0 (docs/notes/p6-acceptance-execution.md). The parallel execution and embedding parts of P6 moved to P7 the same day; the plan for embedding was approved on 2026-12-06.

### Added

- `--timing-checks=on|off` (CLI.md 2.2): `off` runs designs with timing checks without evaluating them, and drives the delayed signals of `$setuphold` and `$recrem` as copies of their originals (IEEE 1800-2023 31.9.4), so that cell libraries such as IHP sg13g2 run.
- Timing checks: the twelve checks of IEEE 1800-2023 31.3 and 31.4 run under `--timing-checks=on`, the default, on both tiers, with conditions, edge-control specifiers, vector terminals and the timestamp and timecheck conditions of 31.9.2. Each violation is a positioned report, `[kirima-timing-violation]`, and toggles the check's notifier (31.6); the end of the run gives the count. `--timing-violations=fail` makes the reports errors and the exit code 1 (CLI.md 2.2). `--stats=json` counts them as `timing.violations`, and `--result` as `reports.timing_violations`. Negative limits count as 0 unless `--negative-timing-checks=on` (below). An undeclared name in a check's event or condition is an error (6.10), where slang would make an implicit net that turns the check off unseen.
- Module paths: edge-sensitive paths with a condition, an `ifnone` beside them, and the `edge` keyword run on both tiers (30.4.3, 30.4.4.3, 30.4.4.4). An `ifnone` beside an unconditional simple path for the same input and output is now reported as the error that 30.4.4.4 makes it, not as unsupported.
- Module paths: a destination may have several drivers inside its cell, three-state gates, MOS switches, UDPs and drivers in child instances. They are resolved together with their strengths and delayed as one driver, and a driver outside the cell is not delayed (UNSPECIFIED_BEHAVIOR.md O12). A cell nested in a cell applies its own paths first. 193 of the 229 gf180mcu 7-track cells now run, and the 175 with inputs and outputs print the same as Icarus 13.0 with the timing checks off.
- Module paths: vector terminals and constant bit-selects, part-selects and indexed part-selects run on both tiers. `=>` pairs the bits from the right end of each terminal, `*>` connects every bit with every bit (30.4.5), and an edge is detected on the source's rightmost bit (30.4.3; UNSPECIFIED_BEHAVIOR.md O12). A select in a terminal that is not constant (30.4.2) and a parallel edge-sensitive path to more than one bit (30.4.3), which slang accepts, are now errors.
- Module paths: `inout` ports run as sources and destinations, and terminals may name the nets of an interface instance through an interface port, with or without a modport (30.4.2). An `inout` source's events are its net's changes, whichever side drives them; through an interface port, the drivers inside the cell are those written in the cell, and the interface's own drivers are outside it (UNSPECIFIED_BEHAVIOR.md O12). A variable of an interface as a destination stays unsupported.
- Module paths: an `output` variable runs as a destination (30.4.1), two-state ones included. It is delayed where its value leaves the cell through its port: reads inside the cell, hierarchical references, waveforms and VPI see the variable undelayed, and the port drives a net outside with strong strength, or writes a variable outside as a continuous assignment would. The delayed value has four states and is unknown until its first publication, whatever the variable's type (UNSPECIFIED_BEHAVIOR.md O12).
- Module paths: a path declared twice is two paths, and when both apply the smallest delay wins (30.5.3). An `ifnone` path may stand beside an unconditional edge-sensitive path for the same terminals: that path does not turn it off, and with no conditional path the `ifnone` path acts as a simple path (30.4.4.4, UNSPECIFIED_BEHAVIOR.md O12). Both were reported as unsupported.
- Delays declared on nets (`wire #(1, 2, 3) n;`, 28.16) run on both tiers. Each bit of the net's resolved value is delayed by Table 28-9 and filtered as a continuous assignment's delayed update is, after the drivers' own delays and a module path's published value; a change of strength alone takes no delay (UNSPECIFIED_BEHAVIOR.md O13). A port to or from such a net is a continuous assignment. Drivers that meet such a net through a port, and nets of unpacked types with a delay, stay unsupported; `trireg` and nets joined both ways came later (below). Before, every net with a delay was reported as unsupported.
- `--negative-timing-checks=on|off` (CLI.md 2.2): with `on`, negative limits of `$setuphold` and `$recrem` delay the signals of their terminals, on both tiers (IEEE 1800-2023 31.9). Each bit gets the least delay that keeps the delayed reference one unit of precision inside each end of every window with a negative limit; the checks then run on the delayed signals with adjusted limits, and reports give the original times and limits. A window narrower than two units never reports; inconsistent limits and limits that the delays make 0 or less are used as 0 with the warning `kirima-negative-timing-limit`; explicit delayed signals repeat their originals after the delays, so a model that reads them changes its outputs later (UNSPECIFIED_BEHAVIOR.md O14). `off`, the default, uses negative limits as 0 as before, and the warning now names the option.
- Pulse control at module path outputs runs on both tiers (IEEE 1800-2023 30.7): `PATHPULSE$` for a module or for a path, `pulsestyle_onevent`, `pulsestyle_ondetect`, `showcancelled` and `noshowcancelled`, and the options `--pulse-reject`, `--pulse-error`, `--pulse-style` and `--show-cancelled` (CLI.md 2.2). A pulse narrower than the reject limit is removed and one narrower than the error limit is filtered to x, on-event or on-detect; a negative pulse is cancelled or, with showcancelled, shown as x (UNSPECIFIED_BEHAVIOR.md O15). `--report-pulses` names each outcome at a module path output. A style or showcancelled declaration after a path to its output, and a `PATHPULSE$` whose error limit is below its reject limit, are errors. Before, every pulse-control declaration was reported as unsupported; without them, simulation results are unchanged.
- `trireg` nets run on both tiers (IEEE 1800-2023 6.6.4, 28.15.2, 28.16.2): each bit holds its value at its charge strength (small, medium or large) when its drivers turn off, takes the hull of the charge and its drivers' L or H, and with three delays decays to x at the third, which a driver that turns on cancels; the first two delay the net as other net delays do (UNSPECIFIED_BEHAVIOR.md O16). Table 23-1's `trireg` row and column apply to collapsed ports, a force on a `trireg` is held after its release, and charge is shared through switches. `` `default_decay_time `` and `` `default_trireg_strength `` are not applied, with the warning `kirima-directive-ignored`. Before, every `trireg` was reported as unsupported.
- `alias` joins parts, concatenations and arrays of nets of one shape bit by bit, and nets of different signedness or charge size and nets that other aliases joined apart, on both tiers (IEEE 1800-2023 10.11): every name of a bit reads the resolution of all its drivers. A forced net among such members, parts of `uwire` nets and arrays of different shapes stay unsupported. Before, only whole nets of one type could be aliased.
- An `inout` connection that is not collapsed joins each bit of the port to its bit of the connection from the least significant end, on both tiers (IEEE 1800-2023 23.3.3, UNSPECIFIED_BEHAVIOR.md N7): ports and connections of different widths or signedness, forced bits, port expressions such as `.p(x[2:1])` and multi-ports of inout parts such as `.p({x, y})`; the wider side's other bits stay unjoined. A `trireg` joined through part of a port keeps its own node and charge. Arrays of nets that such a connection does not collapse, and multi-ports with parts of other directions, stay unsupported. Before, each of them was reported as unsupported.
- A net with a delay of its own (`wire #(1, 2, 3) n;`, 28.16) runs joined by a switch, an `alias` or an `inout` connection, on either side and on both tiers (UNSPECIFIED_BEHAVIOR.md O13, O16): the network is solved from undelayed values, and only the net's readers see its value after its delay. A force on such a net stays on it and does not reach the network, a bit that the network joins starts unknown until its first delayed value, and a `trireg` with delays keeps its charge and its decay on the undelayed side. Before, each of them was reported as unsupported.
- VPI for module paths and timing checks (IEEE 1800-2023 37.39, 37.40): each module instance gives its path declarations by `vpi_iterate(vpiModPath, …)` and its timing checks by `vpi_iterate(vpiTchk, …)`, in source order, one object per declaration as written. They give their terms, the nets and bits those name, the instance and the notifier, and the properties `vpiPathType`, `vpiPolarity`, `vpiDataPolarity`, `vpiModPathHasIfNone`, `vpiDirection`, `vpiEdge` and `vpiTchkType` (VPI_SPEC.md, UNSPECIFIED_BEHAVIOR.md M7). `vpi_user.h` defines their numbers.
- `vpi_get_delays` on module paths and timing checks (IEEE 1800-2023 38.10): the first 1, 2, 3, 6 or 12 of a path's twelve transition delays, with `pulsere_flag` its reject and error limits in ticks, and a check's limits as written, as `vpiSimTime` or `vpiScaledRealTime` in the module's unit (VPI_SPEC.md, UNSPECIFIED_BEHAVIOR.md M7). `vpi_user.h` gains `s_vpi_delay`. `mtm_flag`, `append_flag`, `vpiSuppressTime`, a count the object does not take and a negative limit as `vpiSimTime` fail with a reason.
- `vpi_put_delays` on module paths (IEEE 1800-2023 38.32): 1, 2, 3, 6 or 12 values set the twelve transition delays as a declaration with that many values does, for every pair of the declaration's terminals, as `vpiSimTime` or `vpiScaledRealTime` in the module's unit; with `pulsere_flag` each delay's reject and error limits, spread the same way, and without it each transition keeps its limits as times. Transitions already scheduled keep their times (VPI_SPEC.md, UNSPECIFIED_BEHAVIOR.md M7). A write in `cbReadOnlySynch`, a value that is negative, not a number, infinite or of 2^64 ticks or more, and an error limit below its reject limit fail with a reason, changing nothing.
- `vpi_put_delays` on timing checks (IEEE 1800-2023 38.32): one value, or two for `$setuphold`, `$recrem`, `$fullskew` and `$nochange`, sets the check's limits as `vpiSimTime` or `vpiScaledRealTime` in the module's unit, from the end of compilation. A check compares each event with the limits in force when it evaluates the event; a skew window that a timer closes keeps the limit it opened with, and a `$nochange` window ends at the trailing edge plus the end offset in force at the data event (VPI_SPEC.md, UNSPECIFIED_BEHAVIOR.md M7). A negative value other than the start offset of `$nochange`, `pulsere_flag` and a write in `cbReadOnlySynch` fail with a reason, changing nothing.
- `$sdf_annotate` (IEEE 1800-2023 32, IEEE 1497-2001; SYSTEM_TASKS.md 16), step 1 of P6 M6: SDF files annotate the delays and pulse limits of module paths from `IOPATH`, `COND`, `CONDELSE`, `PATHPULSE` and `PATHPULSEPERCENT`, under `ABSOLUTE` and `INCREMENT`, on both tiers. The scope argument, `mtm_spec` (its `TOOL_CONTROL` takes `--mintypmax`), `scale_factors`, `scale_type` and the log file are honoured; cells are found by `INSTANCE` paths, `*` and the scope; values are rounded to the precision of the cell's module, and negative results become 0 (UNSPECIFIED_BEHAVIOR.md O17). Text outside the syntax of IEEE 1497-2001, rules on the file and a cell type that differs are run-time errors at their place in the file, before anything is annotated; data that does not fit the design is warned and skipped. `DEVICE`, `PORT`, `INTERCONNECT` and `NETDELAY` are errors until the next steps. Before, `$sdf_annotate` was reported as unsupported.
- `$sdf_annotate`, the first part of step 2 of P6 M6: `TIMINGCHECK` sets the limits of timing checks by Table 32-2 of IEEE 1800-2023, on both tiers. `SETUP`, `HOLD`, `SETUPHOLD`, `RECOVERY`, `REMOVAL`, `RECREM`, `SKEW`, `BIDIRECTSKEW`, `WIDTH`, `PERIOD` and `NOCHANGE` each find their checks by the ports in their roles, edges, `COND`, `SCOND`, `CCOND` and bits, and an item that sets one limit of a check with two keeps the other (UNSPECIFIED_BEHAVIOR.md O17). A negative limit that a check cannot take is 0 with the warning `kirima-negative-timing-limit`, and a negative end offset of `$nochange` is warned and not annotated.
- Negative timing checks solved in the kernel, the second part of step 2 of P6 M6 (IEEE 1800-2023 31.9.1; UNSPECIFIED_BEHAVIOR.md O14): with `--negative-timing-checks=on`, the delays of the delayed signals are solved at the start of the run and again for an instance when `$sdf_annotate` or `vpi_put_delays` writes a limit of one of its checks, on both tiers. `TIMINGCHECK` items and `vpi_put_delays` now set the limits of `$setuphold`, `$recrem` and the checks that read delayed signals, negative ones included; before, they were refused. Changes already scheduled on a delayed signal keep their times. A solve that passes the largest time refuses a VPI write, and takes back the limits that an SDF file wrote for that instance, with a warning at its last item. The warnings of O14 now come when the run starts rather than at compilation, and those of a later solve name the instance and the time; limits that pass the largest time are a run-time error at the check instead of a compile error. The SIR rows of timing checks keep the limits as written and name new `delay-line` rows (SIR_SPEC.md), and each net of a `$setuphold` or `$recrem` gets two more processes when the option is on.
- `$sdf_annotate`, step 3 of P6 M6: `DEVICE` sets the delays of a cell's module paths as `IOPATH` does, or, if no path matches, those of the gates, MOS switches, UDPs and `tranif` switches that drive the cell's outputs, at any depth, on both tiers (IEEE 1800-2023 Table 32-1, 32.8). A cell may also be a gate, with its primitive as `CELLTYPE` and its name in `INSTANCE`. A gate takes the first three values by Table 28-9, and pulse limits given to it are warned about (UNSPECIFIED_BEHAVIOR.md O17). An annotated delay acts as one written in the source, so an annotated 0 is a written `#0`, while a gate written without a delay keeps its timing until a file annotates it. In a design that calls `$sdf_annotate`, each gate reads its delays from a table, shown by `--dump-sir` as `gate-delay` rows (SIR_SPEC.md), and the processes of gates stay in tier 1. Before, `DEVICE` was a run-time error.
- `$sdf_annotate`, step 4 of P6 M6: `PORT`, `NETDELAY` and `INTERCONNECT` set the delays and pulse limits of load points, on both tiers (IEEE 1800-2023 32.4.4). In a design that calls `$sdf_annotate`, each bit of an input port whose net inside is a whole `wire` or `tri` net, connected to a whole net that is not a `uwire` and with no driver inside, is a load point: its net stays a net of its own, which follows the net outside at once until a file annotates it, and then after the annotated delays, as a module path from the net's sources would. A load point inside another takes the delays of the nearest annotated one around it until it is annotated itself. An item that names a port that is no load point is warned about and skipped, and an `INTERCONNECT` whose source is not on the load's net is annotated as a `PORT` delay with a warning; one on a net with several sources is still a run-time error (UNSPECIFIED_BEHAVIOR.md O17). An input port with a driver inside joins its net as a collapsed port, and a force on that net is reported as unsupported. `--dump-sir` shows the new `interconnect-net` and `load-point` rows (SIR_SPEC.md). Before, `PORT`, `NETDELAY` and `INTERCONNECT` were run-time errors.
- `$sdf_annotate`, step 5 of P6 M6: `INTERCONNECT` on a net with several sources, on both tiers (IEEE 1800-2023 32.4.4; UNSPECIFIED_BEHAVIOR.md O17). On a `wire` or `tri` net with more than one source, or with one source beside other drivers, each bit of a load point takes each source's drivers after that source's delays, and the drivers behind no source port, a pull among them, after the delays of `PORT` or `NETDELAY`; the load resolves them as the net does. `INTERCONNECT` writes only its source's delays, and `PORT` and `NETDELAY` those of every source; a force or deposit on the net reaches the load through each. A source port with no driver on the net is warned about and not annotated, and the log gives a line for each source when an item writes them differently. On a net joined to another by a switch or by a port that is not collapsed, or of a kind other than `wire` and `tri`, `INTERCONNECT` with several sources stays a run-time error, which now gives the reason. The kernel now publishes load points with no relay process: `--dump-sir` shows `load` strength origins, the carriers of load ports empty, the number of sources of each interconnect net, and a row for each source (SIR_SPEC.md).
- Module path destinations joined to other nets, step 1 of P6 M8 (IEEE 1800-2023 30.4, 28.8, 28.12; UNSPECIFIED_BEHAVIOR.md O12): an output port with a module path may now be connected to a bit or part of a net, be an `inout` connected so, be aliased, or be joined to other nets by switches, inside its cell or outside it, on both tiers. The cell's drivers of the destination are one driver of the network, delayed by the path, and the network resolves them with the other drivers, which the path does not delay. Netlists that synthesis tools write with vector ports now run as written. A destination whose own net is not `wire` or `tri` stays unsupported. Before, every such destination was reported as `unsupported: specify destination with passive connectivity`.
- SDF load points on selects, step 2 of P6 M8 (IEEE 1800-2023 32.4.4, 23.3.3; UNSPECIFIED_BEHAVIOR.md O17): in a design that calls `$sdf_annotate`, an input port connected to a constant bit-select or part-select of a net, of the port's width, as a synthesized netlist connects its pins (`.A(sum[0])`), is now a load point bit by bit, so `PORT`, `NETDELAY` and `INTERCONNECT` delay it on both tiers; before, an item that named such a port was warned about and skipped. A source port connected to a select is a source of that bit's net, so `INTERCONNECT` from it no longer falls back to a `PORT` delay with a warning, and several sources on one bit keep their own delays. A select whose index is not constant, a concatenation, a select of another width and a port with a driver inside stay no load point. The error for `INTERCONNECT` on a net whose sources are not apart no longer names ports that are not collapsed, which no longer cause it.

### Changed

- A vector terminal of a single bidirectional switch, and a terminal of an array of switch instances whose width is neither one bit nor one bit for each instance, are errors (28.8, 28.3.6). Before, both were reported as unsupported.

## [0.5.0] - 2026-12-05

P5 is complete. kirimasim runs testbenches: the Accellera UVM 2020.3.1 library, with its DPI-C through `--uvm-dpi` or without it; DPI-C imports and exports, with import tasks that wait; constrained randomization, solved by Z3; concurrent assertions and sampled-value functions on one clock; clocking blocks and virtual interfaces; functional coverage, with a coverage file that merges; and the VPI that cocotb 2.1.0 uses. The 31 UVM short-set tests of kirimasim-uvm-tests match at seeds 1 and 73 on both tiers on macOS and Linux arm64, and on macOS 12 of its 14 RTL tests match; the other two print what the pinned library computes. [P5 exit record](https://github.com/kurochan001/kirimasim/blob/v0.5.0/docs/notes/p5-exit.md)

### Added

- DPI-C shared libraries: the switches of IEEE 1800-2023 Annex J, `-sv_root`, `-sv_lib` and `-sv_liblist`, load libraries for runs from source and from saved SIR (CLI.md 2.2). The driver calls foreign functions through libffi 3.8.2; configure with `-DKIRIMASIM_WITH_DPI=OFF` to build without it.
- DPI-C function imports, ordinary, `pure` and `context`: the scalar types (`bit`, `logic`, the integer types, `shortreal`, `real`, `string`, `chandle`) and void results; packed arrays, structures and unions as `svBitVecVal` or `svLogicVecVal` words; fixed-size unpacked arrays bound to open-array formals as an `svOpenArrayHandle`; `svGetScope`, `svSetScope` and `svGetCallerInfo` (RUNTIME_ABI 9.6).
- DPI-C task imports that return without suspending. A nonzero status returned to an active process is a fatal error at the call site (35.9).
- DPI-C exports: `export "DPI-C"` functions with scalar and packed arguments of every direction and scalar results, `string` and `chandle` included, called from a C context import in the scope it selects; exported tasks that return without waiting, called from C context import tasks.
- DPI-C exported tasks may wait (a delay, an event control or `wait`) while the C import task that called them stays suspended, on macOS arm64 and Linux x86-64 and arm64. A `disable` or `process::kill()` around the import follows the disable protocol: C sees status 1 and `svIsDisabledState()`, and a C task that breaks the protocol ends the run with a fatal error (35.9, RUNTIME_ABI 9.6).
- `--uvm-dpi` provides the foreign functions of Accellera UVM 2020.3.1 compiled with DPI: command-line arguments, regular expressions, and HDL access by path with force and release. `--run-args` passes the words after it to the running program.
- Concurrent assertions, first slice: module-scope `assert property` and `cover property` on a static one-bit positive-edge clock, with Boolean predicates, same-clock `|->` chains and one next-clock `|=>`. Operands are sampled in Preponed, `disable iff` reads current values, and actions run in Reactive. `--stats=json` counts attempts and their outcomes under `assertion.*`, and `--assert-incomplete=ignore|warn|fail` reports attempts still open at the end (ASSERTION_COVERAGE_SPEC).
- Concurrent sequences and properties on one clock: `assume property`, `cover sequence` and `restrict property` (not checked in simulation); the clock and `disable iff` from the property, a named property, `default clocking` or `default disable iff`; delays and ranges, `[*]`, `[->]` and `[=]` repetition, `and`, `or`, `intersect`, `within`, `throughout` and `first_match`; `not`, `and`, `or`, `implies`, `iff`, implications and followed-by, `if`/`else`, `case`, `nexttime`, `always`, `eventually`, the `until` family and `sync_accept_on`/`sync_reject_on`, with their strong forms; named sequences and properties with arguments; and `$rose`, `$fell`, `$stable`, `$changed` and `$past(e, n)` on the property's clock; `$past` also works in procedures, on the inferred clock or one given as its fourth argument. Attempts share their residual states, and a property with more than 65536 of them ends the run with `kirima-assert-limit`. An operator matrix of 497 cells checks the action lines and counters against an independent evaluator of the formal semantics (16.7-16.14, Annex F; ASSERTION_COVERAGE_SPEC, UNSPECIFIED_BEHAVIOR L7).
- Local variables of concurrent assertions (16.10): integral locals declared in named sequences and properties, with or without a declaration assignment, and `local input` formal arguments; match items that assign them, apply an assignment operator or increment or decrement them, and call void functions, tasks that do not wait and system tasks, in Reactive at each end point (16.11); and the sequence methods `triggered` and `matched` on the property's clock (16.13.6). A matrix of 276 cells checks the action and call lines against the independent evaluator, now with locals, calls and detectors (ASSERTION_COVERAGE_SPEC, UNSPECIFIED_BEHAVIOR L9).
- The assertion control tasks of 20.11: `$assertcontrol`, `$asserton`, `$assertoff`, `$assertkill` and the six action tasks, on immediate, deferred and concurrent assertions and on the reports of `unique`, `unique0` and `priority`, selected by type, directive, levels and a list of scopes or assertion labels.
- Functional coverage: covergroups in modules, interfaces and classes, sampled by `sample()` or at a clock edge; integral and enumeration coverpoints with explicit and automatic bins, `wildcard` bins, `ignore_bins` and `illegal_bins`; crosses of two coverpoints; `get_inst_coverage()` and `get_coverage()`, with `type_option.merge_instances`. `--coverage=<file>` writes the counts as JSON, and `tools/merge_coverage.py` adds files together (ASSERTION_COVERAGE_SPEC).
- Coverpoint bins of 19.5: `default` bins and their arrays, `with` clauses, set expressions, bin `iff` conditions, values with X or Z, and transition bins with repetitions, alternatives, arrays, exclusions and `default sequence`, on both tiers and from saved SIR. Default bins appear in the coverage file as `coverpoint-default-bin` rows. A matrix of 136 cells checks the counts and queries against an independent model of clause 19 (ASSERTION_COVERAGE_SPEC, UNSPECIFIED_BEHAVIOR L10 to L12).
- Value resolution of coverpoint bins (19.5.7): a bin value that the point's type cannot hold (negative on an unsigned point, changed by the cast, X or Z on a two-state point) takes no part with a warning, ranges keep the values the type holds, `$` bounds stand for the type's limits, and a transition item with no value left removes its alternatives. Before, such values were cast silently and such ranges were reported as unsupported. A matrix of 180 cells checks counts and warnings on both tiers and from saved SIR (ASSERTION_COVERAGE_SPEC, UNSPECIFIED_BEHAVIOR L13).
- Cross coverage of 19.6: crosses of any number of coverpoints or variables, and bins of a cross's own with `binsof`, `intersect`, `!`, `&&`, `||`, `with` clauses with `matches`, and set expressions of `CrossQueueType`, evaluated at elaboration; `ignore_bins` and `illegal_bins` of crosses; and bin `iff` conditions, on both tiers and from saved SIR. Tuples that no bin of the cross chooses keep their automatic bins. A matrix of 348 cells checks the counts and queries against an independent model of clause 19 (ASSERTION_COVERAGE_SPEC, UNSPECIFIED_BEHAVIOR L14).
- Covergroup sampling, arguments and options of 19.3 and 19.7 to 19.9: sampling events of any event control (edges, `iff`, `or`, named events, clocking blocks), sampled at the instant they occur; `input` and `ref` constructor arguments read by bins, options, coverpoints and guards, with bins laid out per construction; `start()`, `stop()` and `set_inst_name()` of points and crosses; the instance and type options, read and written in the design and used by queries and the coverage file; `detect_overlap` warnings and `cross_retain_auto_bins`. A 20-case matrix checks sampling and options against a model, and 48 illegal declarations are rejected whether or not they are constructed (ASSERTION_COVERAGE_SPEC, UNSPECIFIED_BEHAVIOR L15, L16).
- Coverage results of 19.9 and 16.14.3: `$get_coverage()`, the overall coverage of the covergroup declarations constructed in the run, weighted by their type weights; `$set_coverage_db_name()`, which names the coverage file when `--coverage` does not; and the attempts, successes, vacuous successes and matches of concurrent `cover property` and `cover sequence` statements, in the new `directives` array of the coverage file, which `tools/merge_coverage.py` adds together. A 112-case matrix checks `$get_coverage` against a model (ASSERTION_COVERAGE_SPEC, SYSTEM_TASKS 15, UNSPECIFIED_BEHAVIOR L17).
- VPI: `vpi_release_handle`, iteration over top-level instances and over the variables of a scope, `vpiInstance` of a value (`sv_vpi_user.h`), the elaborated parameters of modules and generate blocks, and time queries with a null handle, which give the design's finest precision. `tools/run_cocotb_checks.py` compares runs under cocotb 2.1.0 with Icarus Verilog 13.0 (VPI_SPEC).
- VPI time callbacks in every region: `cbAtStartOfSimTime` (Pre-Active) and `cbAtEndOfSimTime` (Pre-Postponed) at an absolute time, and `cbNBASynch` (Pre-NBA) after a delay; a time in the past, or a start-of-time-slot callback for a time slot that has begun outside such a callback, is refused with a reason. A `cbValueChange` on an element of an unpacked array is called only for that element. `vpi_control(vpiStop)` follows `--stop` as `$stop` does. A 259-case matrix checks them against a model of the regions (VPI_SPEC, P5.6 slice 1).
- VPI values and delay modes: `vpi_put_value` with `vpiInertialDelay`, `vpiTransportDelay` and `vpiPureTransportDelay` removes pending writes as IEEE 1800-2023 38.34 says, and with `vpiReturnEvent` returns a `vpiSchedEvent` handle that `vpiScheduled`, `vpiCancelEvent` and `vpi_release_handle` work on. `vpiTimeVal` reads and writes integral objects of up to 64 bits, `vpiStrengthVal` reads the strength of each bit of a net, and a `cbValueChange` with `vpiStrengthVal` on a scalar net is called on every change of strength. A bit-select of a writable net from `vpi_handle_by_index` takes a deposit, with or without a delay. A 117-case matrix checks them (VPI_SPEC, P5.6 slice 2).
- VPI objects and iteration: a variable has the type of its declared data type (`vpiIntVar`, `vpiBitVar`, `vpiLogicVar`, `vpiTimeVar`, `vpiEnumVar` and the others of IEEE 1800-2023 Annex M), an unpacked array is `vpiArrayVar` or `vpiNetArray`, and `vpiObjTypeVal` reads `int` as `vpiIntVal` and `time` as `vpiTimeVal`. `vpi_iterate` follows one table: the scopes, nets, variables of each type, arrays, memories and parameters of a scope, the bits and ranges of a vector, the ranges and elements of an array, and the top-level instances; `vpiRange` objects give their bounds and size. kirimasim ships `sv_vpi_user.h`. A matrix of 10 designs and 204 calls checks them, with the arguments of system tasks (VPI_SPEC, P5.6 slice 3).
- `randc` on integral and enumerated class properties of up to 8 bits: each draw chooses uniformly among the values the cycle has not yet taken that the constraints allow, and a new cycle begins when none is left (18.4.2, RANDOMIZE_SPEC).
- Virtual interfaces: handles in class properties (including a class's type parameter, as in `uvm_config_db#(virtual bus_if)`), in arrays, queues and associative arrays, and in arguments; handles that select a modport; members of any integral, real, string or event type; nonblocking assignments with or without an intra-assignment delay; calls of the interface's tasks and functions; waits on and triggers of its named events. Each access uses the instance that the handle holds when it starts, and `$typename` names the type as `virtual bus_if#(...)` with its modport. A matrix of 276 designs checks them (IEEE 1800-2023 25.9; SIR_SPEC 3.2.3; P5.4 slice 1).
- Clocking block outputs, inouts and skews: synchronous drives `cb.o <= ##n value` of whole clockvars, of bit and part selects (constant or indexed) and of members, to variables and to nets (driven with strength strong0, strong1); inputs with `#0` and `#d` skews and outputs with `#d` skews. A drive matures at the clocking event n cycles on, its update comes in the Re-NBA region of that event's time step plus the skew, and drives due together merge in execution order (IEEE 1800-2023 14.3, 14.4, 14.13, 14.16; SCHEDULER_SPEC, "Approved clocking blocks"). A matrix of 513 designs checks them against a model of these rules. Edge skews and a `#1step` output skew are reported as unsupported (P5.4 slice 2).
- Cycle delays and clocking blocks through virtual interfaces: `##n` as a statement waits for n events of the scope's `default clocking`, and `##0` goes on at once when the event has already occurred in the current time step; a count with x or z bits or below zero ends the run with a positioned error. Through a handle, `@(v.cb)`, reads of `v.cb.x` and drives `v.cb.x <= [##n] e` use the block of the instance the handle holds when the statement executes, also through a modport that names the block. A further 274 designs of the clocking matrix check them, with `@(cb.x)` and `@(posedge cb.x)` (IEEE 1800-2023 14.11, 14.12, 14.15, 25.9; P5.4 slice 3).
- `%p` of a virtual interface, alone or in a queue, array or structure: `bus@2` names the interface and the instance's place among its instances, and a null handle prints `null`. UVM's `uvm_config_db#(virtual bus)` formats its values this way (IEEE 1800-2023 21.2.1.6; SYSTEM_TASKS 3.9).
- `always_comb` and `always_latch` may read class handles: a reference to a class object, the handle included, and a method call of one add only what the call's arguments read to the sensitivity (IEEE 1800-2023 9.2.2.2.1; SCHEDULER_SPEC 6.3). Such a read used to be reported as unsupported.

### Changed

- VPI: `vpi_put_value` on an object of the design in the read-only part of a time slot now fails with a reason that `vpi_chk_error` gives, and the run goes on; it used to end the run with a run-time error (VPI_SPEC, UNSPECIFIED_BEHAVIOR A13).
- A `solve ... before` pair in a named constraint block applies only while that block is active, and an inline pair only to its call. A circular ordering is an error: slang's `constraint-solve-cycle` diagnostic is an error by default, and a cycle first formed by the object's active and inline constraints is a design error at the call, before any value or random draw is committed (18.5.9, 18.9, RANDOMIZE_SPEC).
- With a VPI library or a DPI-C context import loaded, a net that one driver or none writes, at strong strength and with no pull or supply of its own, takes `vpi_put_value` deposits, force and release through the storage that HDL `force` uses, and is no longer moved onto the strength network; with an idle VPI library the fixed 25 ran up to 49 times slower than without it (VPI_SPEC, held net-write amendment). Deposits, force and release keep their meaning, and nets with shared bits, pulls, supplies or drive strengths keep the strength network.
- With a VPI library loaded, the scheduler looks for canceled VPI events in its queues only after `vpi_remove_cb`, `vpiCancelEvent` or a delay mode has removed one; it searched them at every advance of time, which made runs with an idle library up to twice as slow in the VM. With an idle library the fixed 25 now run 1.05 times as long in the VM and 1.16 times in native, as a geometric mean (BENCHMARKS, "VPI after P5.6").

### Fixed

- A call of an interface's task or function through a virtual interface ran against a copy of the interface that nothing drove, so it returned a wrong value or waited forever; it now goes to the instance the handle holds (25.9).
- macOS builds with Z3 (the default) replaced malloc with the system's since 0.4.1, which made RTL runs that allocate much up to about twice as slow as 0.4.0 (`wide_arith` of the fixed 25 took 2.08 times as long). mimalloc replaces malloc again, and kirimasim frees Z3's process-wide memory when the run ends, before mimalloc does, which is what the change avoided.

## [0.4.1] - 2026-12-04

The minimum UVM testbench reaches `run_test`, the build, connect and run phases, an objection, and transaction delivery through a FIFO or analysis port. All 31 UVM short tests passed at seeds 1 and 73 on both execution tiers, for 124 successful runs on each of macOS and Linux arm64. These external tests used Accellera uvm-core 2020.3.1 with `UVM_NO_DPI`. [Test record](https://github.com/kurochan001/kirimasim/blob/v0.4.1/docs/measurements/2026-12-04/p5-uvm-sensitivity-platforms.json)

This release also adds integral uniqueness constraints on scalar and array operands and VPI `cbEndOfCompile`. It fixes zero-weight distributions, evaluation of guarded state, propagation of design-driven program inputs after a nonblocking assignment, and initialization order for parameterized classes whose parameter aliases have the same printed name.

### Added

- Object randomization supports one-dimensional random arrays and queues of integral values up to 64 bits (excluding enum elements) or class handles, size constraints and `foreach` constraints (18.4, 18.5.7.1).
- Associative arrays with integral keys (two-state and four-state, signed and unsigned, enumerations) and `string` keys, and the built-in methods `num`, `size`, `delete`, `exists`, `first`, `last`, `next` and `prev` (SIR_SPEC 5.8).
- Class handles as associative-array keys and elements. Class keys iterate in the order their objects were created, null first (UNSPECIFIED_BEHAVIOR J8).
- Element writes, `delete` and the queue methods that change a queue, on a dynamic array, queue or associative array held by a class property (`o.q.push_back(x)`, `o.aa[k] = v`, or unqualified inside a method). A `ref` argument that names a whole container held by a class property is not supported yet.
- Associative arrays whose elements are dynamic arrays, queues or associative arrays, with `foreach` over every level; an entry is created when it is written through a select, changed by a method or passed to a `ref` argument (7.8.7), so `aa[k1][k2] = v`, `aa[k].push_back(x)` and `bump(aa[k])` work.

- Unpacked-structure arguments of virtual methods, also when the method is called through an interface-class handle.
- Class properties of unpacked-structure types (without array members or member defaults): members, whole values, initializers, shallow copies and arguments by value. A `ref` argument that names such a property is not supported yet.

- The `process` class: `self`, `status`, `kill`, `await`, `get_randstate`, `set_randstate` and `srandom` (SCHEDULER_SPEC 10.6). `suspend` and `resume` are not supported yet.
- Semaphores (`new`, `put`, `get`, `try_get`, with a first-in, first-out queue) and mailboxes with a type parameter (`new`, `num`, `put`, `try_put`, `get`, `try_get`, `peek`, `try_peek`, bounded or not) (SIR_SPEC 7.8). Mailboxes without a type parameter are not supported yet.
- Events as class properties: each object gets an event of its own, and triggering, waiting, `triggered`, assignment and shallow copies work as on any event variable (RUNTIME_ABI 6). Arrays of events and structures with events as class properties are not supported yet.
- Virtual methods that return an unpacked structure, a fixed array or a fixed array of structures, also pure virtual methods and methods of interface classes.
- Queues, dynamic arrays and associative arrays (with every supported key, also nested) whose elements are unpacked structures, as module variables, automatic variables and class properties: element and member reads and writes, `new[n]`, `push_front`, `push_back`, `pop_front`, `pop_back`, `insert`, `delete`, `size`, `num`, `exists`, `first`, `last`, `next`, `prev` and `foreach` (SIR_SPEC 4.2). A read of a missing associative element creates nothing and warns once for each member it reads. Members that are arrays, member defaults, initializers, whole-container assignment and such containers as arguments are not supported yet.
- Static properties of parameterized classes: each specialization has its own, and their initializers run in the static initialization of the scope that declares the class, in the order UNSPECIFIED_BEHAVIOR J5 gives.
- Associative arrays as whole values: assignment (the target is cleared and gets a copy of every entry), and arguments by value, `ref`, `output` and `inout`; increments, decrements and compound assignments of entries, which make a missing entry with its default and give no warning (7.8.7). Assignment patterns and parts of an element are not supported yet.
- `$cast` as a function to an enumerated type: it assigns and returns 1 when the value is one of the items' values, compared as numbers, and otherwise returns 0 and leaves the destination unchanged (VALUE_SEMANTICS 7.4). The task form to an enumeration is not supported yet.
- `$typename` of class types, also of specializations of parameterized classes and of type parameters bound to classes: the class's hierarchical name, with a specialization's parameter values (SYSTEM_TASKS 8).
- `foreach` over the characters of a string, also of strings held in arrays and queues (12.7.3).
- The array locator methods `find`, `find_index`, `find_first`, `find_first_index`, `find_last`, `find_last_index`, `unique` and `unique_index` on fixed arrays, dynamic arrays and queues, in the order VALUE_SEMANTICS 7.9 gives. Associative arrays are not supported yet.
- `$cast` into a class property, as a task or a function, to a class handle or an enumeration.
- Whole assignment of containers of unpacked structures, and `new[n](e)` of dynamic arrays of them, member container by member container.
- The conditional operator on unpacked structures: with an X or Z condition and branches that differ, the structure type's default, member defaults included (11.4.11).
- Time literals (`9200s`, `1.5ns`) in expressions: a realtime value in the scope's time unit, rounded to its precision (5.8).
- `%p` and `%0p` of class handles and of queues and dynamic arrays of them: `<class>@<number>`, the object's own class and its number among the objects of that class, or `null` (SYSTEM_TASKS 3.9).
- `==`, `!=`, `===` and `!==` on queues and dynamic arrays, element by element; arrays of different sizes are unequal (VALUE_SEMANTICS 3.14).
- Assigning any event variable to an event class property, which then refers to the same event (6.17, 15.5.5.1).
- A class property of an integral, real, string or container type as the `ref` or `const ref` actual of a function, also of a method called as a function (13.5.2). Tasks are not supported yet.
- A class handle with no format specifier in `$display`, `$write`, `$swrite` and their kin prints as `%p` prints it (SYSTEM_TASKS 3.9).
- `wait` and event controls in procedural code (in methods, processes and fork branches) may read fields of objects, and wake when those fields change (SCHEDULER_SPEC 9.5).
- `sort` and `rsort` take `with` keys that call functions and methods, such as UVM's `item.get_full_name()`: each key is evaluated once, in order, before any value moves (VALUE_SEMANTICS 7.9).
- Streaming operators take queues, dynamic arrays and strings as operands and as targets, also through a cast to a queue type; the errors that depend on run-time sizes end the run as design errors (VALUE_SEMANTICS 8; the SIR instruction `design.error`, SIR_SPEC 5.10).
- Queues, dynamic arrays and associative arrays of unpacked structures can be subroutine arguments of every direction, `ref` and `const ref` included, also of virtual and pure virtual methods (SIR_SPEC 8).
- The locator methods `find`, `find_first`, `find_last` and their `_index` forms work on queues and dynamic arrays of unpacked structures, a result of structures assigned to a container of structures; `%p` prints such containers (VALUE_SEMANTICS 7.9, SYSTEM_TASKS 3.9, SIR_SPEC 5.9).
- The default build includes Z3 (z3-5.3.3, without GMP) for constrained randomization. Configure with `-DKIRIMASIM_WITH_Z3=OFF` to use exact enumeration alone.
- `get_randstate()` and `set_randstate()` work on objects as on processes, the state as 16 hexadecimal digits; every object's generator is seeded as RANDOMIZE_SPEC says (P5.3).
- `v.rand_mode()` and `c.constraint_mode()` of `rand` class properties (integral and class handles) and constraint blocks, as state of each object (18.8, 18.9). `randc`, static and non-integral `rand` properties, static constraint blocks and constraints outside the first slice (`foreach`, `unique`, functions and others) are reported as `kirima-constraint-unsupported` where the randomization of their class is reached (P5.3).
- `randomize()`, `randomize() with {...}`, `pre_randomize` and `post_randomize` of objects with `rand` variables of up to 16 random bits in all (P5.3, first slice; wider ones wait for the solver): the object's own class chain and its `rand` handles' objects, `inside`, `dist`, implication, `if`/`else`, `soft` and `solve ... before`; every legal combination alike as 18.5.9 says, chosen from the object's generator; a contradiction returns 0, changes nothing and warns (`kirima-randomize-failed`).
- `std::randomize(v...) with {...}` of integral variables (18.12), and random variables of enumeration types, which take their named values only (18.3) (P5.3).

### Changed

- One run reports every unsupported declaration that class discovery reaches, each once at its place, instead of stopping at the first; a built-in class (`process`, `mailbox`, `semaphore`) is reported where the design uses it (CLI.md 5).

### Fixed

- When a class-indexed associative array changes size during `foreach`, iteration continues with the least currently present key after the last key visited (UNSPECIFIED_BEHAVIOR J9).
- Object randomization now calls an inherited `pre_randomize` or `post_randomize` when a derived class leaves that callback to its base class (IEEE 1800-2023 18.6.2).
- An omitted method argument that reads a field or calls a virtual method now uses the object receiving the call, including when the call is made through a base handle (IEEE 1800-2023 8.12, 13.5.3).
- Classes first reached through a virtual method or a randomization hook now get their constructors and static properties, including the constructors of their base classes.
- Process methods can be called directly on `process::self()`, including seeding and saving or restoring the current process’s random state (IEEE 1800-2023 9.7 and 18.13).
- Tasks that call blocking semaphore, typed mailbox or process methods now suspend and resume correctly, including through other tasks (IEEE 1800-2023 9.7, 15.3 and 15.4).
- A class or virtual method that lowering meets only while it fills the tables of virtual methods, as in UVM's register layer, no longer ends the run with a crash: the tables are filled until no slot is added.
- A `$cast` that fails no longer makes the entry of an associative array element it names, and an associative array element of a class type can be its destination (6.24.2, 7.8.7).

## [0.4.0] - 2026-12-01

P4 is complete. In native mode, generated C++ and the VM call each other across delays and event waits, and an eligible combinational island runs as one fused generated call. Native Ibex/CoreMark took 0.978× the P4 entry build's time in four-state mode, within the 1.05× limit, and reached 1.083% of single-threaded Verilator speed in two-state mode, below the 1.40% target that is tracked alongside P5. [Exit record](docs/notes/p4-exit.md)

### Added

- `--result=<file>` writes one JSON file about each run, schema `kirimasim.result/1`, also when the run ends before the simulation starts or at a limit. `--fail-on-error` ends with code 1 a run that reported `$error` and would have ended with code 0 (CLI.md 2.2, 2.3, 2.8).
- `--report-fusion=<file>` writes a JSON report of the fused regions: fused calls, member evaluations, direct writes and fallbacks by reason (CLI.md 2.3).

### Changed

- `--tier=native` can evaluate the dirty members of a proven acyclic combinational island of 2 to 64 members in one generated call. For now this applies when the island's `comb` members, `initial` bodies and static initialization are the design's only processes. An observer of an intermediate signal, a force or VPI keeps the ordinary path, and `--tier-check` compares each fused batch with the VM (CODEGEN_SPEC.md, “Mixed VM/native execution foundations (P4)”; RUNTIME_ABI.md 4.2, service 19).
- Generated C++ in an `initial` body or a fork branch can call an `automatic` task that waits, with packed integral inputs of up to 64 bits. The task runs and waits on the VM, and the caller resumes in generated code when it returns, also for two live fork children of one row. `disable` and `disable fork` during the wait end the chain without leaving a wait behind (CODEGEN_SPEC.md, “First generated caller of an interpreted waiting task (case 1a)”; RUNTIME_ABI.md 4.3, service 22).
- `--tier=native` runs eligible `initial`, `always` and fork-branch bodies that wait for a constant delay or one fixed slot event in generated C++, which registers each wait and resumes after it (CODEGEN_SPEC.md, “Ordinary bodies that wait in generated code”).
- Such a body can be generated in part: a system task, a named-event trigger, a function call or a wait the generated code cannot register keeps only the segments between waits that reach it on the VM, and `--report-tier` lists those entries in `vm_segments` (CODEGEN_SPEC.md, “Ordinary bodies that wait in generated code”, entries).
- A generated store to a fixed range of a variable that leaves its value unchanged skips the kernel's write path; the logical write counts stay the same (CODEGEN_SPEC.md, “Ordinary generated blocking variable stores (P4)”; RUNTIME_ABI.md service 20).
- Update unmodified slang to `8970e0b1`. A row selected from a signed packed array whose inner range descends has that range's bounds and bits (slang #2131, reported from kirimasim; #137). slang itself now rejects some invalid wildcard comparisons and a negative `randsequence` weight, warns about some bounded-queue arguments, and no longer warns about a string constraint expression without random variables (18.3) ([validation](docs/notes/slang-8970e0b1-update.md)).

### Fixed

- The C kernel ABI and the C++ kernel share one four-state word type, so a generated model no longer calls the scan service through a mismatched function type, which UBSan reported on Linux (RUNTIME_ABI.md 4.2).

## [0.3.0] - 2026-11-27

P3 is complete. Ibex/CoreMark native execution reached 5.73× Icarus `vvp` speed in four-state mode and 1.018% of single-threaded Verilator speed in two-state mode, meeting both P3 targets. [Exit measurements](docs/BENCHMARKS.md#p3-performance-targets)

### Added

- Signal service 10 version 2 lets generated C++ commit an eligible loop variable's final value with the original logical write and change counts. Version 1 remains available (RUNTIME_ABI.md 4).

### Changed

- `--tier=native` can keep a proven exclusive counted-loop variable in C++ during a fixed-sensitivity combinational evaluation (CODEGEN_SPEC.md, “Counted loop variables in ordinary combinational bodies”).
- Both execution tiers reuse registered fixed sensitivity lists when it is safe to rearm them directly (SCHEDULER_SPEC.md 9.5).

## [0.2.2] - 2026-11-25

### Changed

- `--tier=native` compiles more bounded combinational and clocked loops, as well as eligible pure scalar function calls.
- The scheduler reduces dispatch between eligible combinational processes, queue insertions for zero-delay nonblocking assignments, and the cost of packed signal writes and sensitivity notifications.

On an Apple M5 Max, four-state native Ibex/CoreMark took 10.889 s at `c720743d`, down from 11.433 s at `1a85a689` (1.050×). These are medians of five warm-cache runs per commit with the same saved SIR and firmware, using AppleClang 21 Release builds. All runs finished in 433,198 simulated cycles with matching CRCs.

## [0.2.1] - 2026-11-23

### Added

- `--report-tier=<file>` writes a JSON report of generated C++ calls, VM entries, VM instructions and reasons for code generation fallback for each SIR process. It counts `--tier-check` comparisons separately (CLI.md 2.3).

### Changed

- `--tier=native` can compile eligible clocked `for` loops with a local induction variable and a provable iteration bound. All 17 `always_ff` processes in the bundled `nba_shift` workload can now run as generated C++ (CODEGEN_SPEC.md, “Rules of C++ generation”).

## [0.2.0] - 2026-11-23

P2 is complete. This release adds initial P3 native execution. Work on the P3 speed targets continues. [Comparison with Icarus on 25 fixed workloads](docs/BENCHMARKS.md#v020-daily25)

### Added

- Verified SIR format 1 can be saved with `--dump-sir=1` and run with `--load-sir=<file>`.
- `--tier=native` builds C++ for eligible RTL. `--tier-check` compares generated writes and queued nonblocking assignments with the VM. `--state=2` selects two-state approximation.

### Changed

- Normal simulation enables static islands in the four-state VM. `--disable-pass=islands` restores scheduling without islands. Feedback inside an island has a default limit of 65,536 rounds (`--max-scc-iter`).

## [0.1.3] - 2026-11-21

### Changed

- Tier 1 simulation takes less time for designs with frequent signal changes, fixed sensitivity lists and short continuous assignments (SCHEDULER_SPEC.md 6.1, 9.5).

## [0.1.2] - 2026-11-20

### Fixed

- `$typename` gives the variables of one declaration of an anonymous structure or union one name, with the anonymous members inside them: `struct {int f;} s1, s2;` used to give `top.s$1` and `top.s$2`, and now gives `top.s$1` for both, the next declaration being `top.s$2`. An anonymous type declared in a class is numbered in its class (it used to end in `$?`), and a type of another namespace named through `type()` no longer takes a number where it is used (20.6.1, 6.22.1; SYSTEM_TASKS.md 8). The strings of constant evaluation are slang's and stay as they are.
- `always_comb` and `always_latch` are no longer sensitive to a variable that appears only in the delay value or the repeat count of the intra-assignment timing control of a nonblocking assignment: with `y <= #(dly) a;` or `y <= repeat (cnt) @(negedge clk) a;`, a change of `dly` or `cnt` used to run the block again (9.2.2.2.1, 9.4.5; SCHEDULER_SPEC.md 6.3).
- `always_comb` and `always_latch` take a select from an unpacked array of unpacked structures by its longest static prefix: a block that reads `arr[i].f` runs again when any member of any element of `arr` changes, not only `f`, and one that reads `arr[0][i].f` no longer runs for a change outside `arr[0]` (11.5.3, 9.2.2.2.1; SCHEDULER_SPEC.md 6.3).

### Changed

- Scalar arithmetic, local variables, fixed-array indexing and loop branches take less work in the interpreter (SIR_SPEC.md 5.1, VALUE_SEMANTICS.md 3.11).
- Designs with frequent signal changes and short time steps do less work per event while preserving scheduling and wakeup order (SCHEDULER_SPEC.md 3, 4.3, 8, 9.5). The [benchmark results](docs/BENCHMARKS.md) give the measured effects.
- Update unmodified slang to `e81bcd25`: a subroutine formal argument on its own line after many spaces is no longer rejected by some builds, which also blocked the UVM package (slang #2117, reported from kirimasim; #110); the last of several defparams of one parameter is used (23.10.1); class type names carry their defining scope, so unsupported built-in classes are reported as `std::process`, `std::mailbox#(untyped)` and `std::semaphore` (20.6.1); new errors and wordings follow slang ([validation](docs/notes/slang-e81bcd25-update.md)).

## [0.1.1] - 2026-11-17

A simulation-speed update; [measurements and limits](docs/BENCHMARKS.md) describe the workloads and remaining Icarus gaps.

### Changed

- Wide four-state shifts and aligned bit selections/inserts run by words while retaining X/Z, boundary masking and overlap behavior (VALUE_SEMANTICS.md 3.8, 3.11, 7.1).
- The interpreter reuses immutable operand types and integral/void routing; the recorded three-workload follow-up is 4.2–10.0% shorter than the preceding optimized source, with the same logical events (SIR_SPEC.md 4.1, 5.1; [conditions](docs/BENCHMARKS.md)).

## [0.1.0] - 2026-11-15

The first release, at the end of phase P1, which the maintainer judged
complete on 2026-11-15 at `241e6aaf` ([M8 report](docs/notes/p1-m8-report.md)).
The Added section below sums up what works as of
2026-10-18; from then on, each change a user can see has an entry of its
own. CONTRIBUTING.md says what goes in this file.
Entries about intermediate implementation checkpoints retain the scope of that
revision. The [P1 inventory](docs/P1_SUPPORT.md) describes current support and
remaining boundaries.

### Added

- `--error-limit=<n>` sets the number of errors reported before the compilation stops with "too many errors" (default 20, 0 for no limit); that message already named the option, which kirimasim rejected. `--single-unit` makes all files of the command line one compilation unit, so a declaration or a macro outside every module in one file is visible in the files after it (3.12.1; CLI.md 2.1).

- The items of `case inside` may now have side effects, such as function calls, and are evaluated in the order their case sets (12.5.4). Members of the `inside` operator with side effects remain unsupported.

- `inside` and `case inside` now take dynamic arrays and queues in the set, also inside a fixed array, each standing for its elements at the time of the operator (11.4.13; VALUE_SEMANTICS.md 3.10).

- `inside` and `case inside` now take the tolerance ranges `[A +/- B]` and `[A +%- B]`, in the type of A, with a real tolerance truncated (11.4.13; VALUE_SEMANTICS.md 3.10).

- Blocking writes to a bit, part or packed member of a class property now run, including runtime positions, compound assignments and elements of property arrays. An invalid position writes nothing, as for any variable (11.5.1; VALUE_SEMANTICS.md 3.11). Nonblocking writes of properties stay unsupported, and one legacy unit expectation has its separately approved migration applied.

- Supported class operations now execute in `always_comb` and `always_latch` with argument-only implicit sensitivity ([scope](docs/notes/class-implicit-execution.md)); the two legacy unit expectations have their separately approved migration applied.

- Explicitly clocked `always` and `always_ff` bodies now execute supported class operations while preserving ordinary trigger evaluation and object-observer rejection ([scope and checks](docs/notes/class-clocked-execution.md)).

- VPI whole static integral four-state nets now support immediate point-net deposits and registered-net force/release, sharing HDL ownership and complete callback snapshots ([scope and checks](docs/notes/vpi-net-write-execution.md)).

- Simple scalar state-dependent specify `if`/`ifnone` paths now select delays from conditions at functional arrival, retaining four-state enables, force behavior and public observations ([scope and checks](docs/notes/specify-state-execution.md)).

- Disable of a resolved deferred assertion label now cancels only that statement's pending reports, retaining siblings, evaluated arguments and settled history. Includes Observed/final and completed-owner checks ([contract and evidence](docs/notes/deferred-label-cancellation.md)).


- VPI `vpiObjTypeVal` now uses the reflected declaration type for reads,
  value-change callbacks and variable release, preserving the distinction between
  a scalar and a one-bit packed vector ([checks](docs/notes/vpi-object-value-formats.md)).

- VPI variable release now returns the post-release value through the caller's requested output format ([checks](docs/notes/vpi-release-results.md)).

- Class task-form `$cast` now uses the shared compatibility check and reports a design runtime error without changing the destination on failure ([scope](docs/notes/class-task-casts.md)).

- Direct `--compat=default|vcs|all` now selects the pinned frontend profiles ([scope](docs/notes/compatibility-execution.md)).

- The four documented frontend elaboration limits can now be selected directly
  for compilation, parse and SIR output ([scope and checks](docs/notes/elaboration-limits-execution.md)).

- Source `%p` and `%0p` now format supported typed scalar, fixed aggregate and
  dynamic-array/queue values in literal/runtime formats and eligible postponed
  output ([scope](docs/notes/source-pattern-formatting.md)).

- Class objects now coexist with ordinary signal/event sensitivity, waits,
  monitors and eligible event-controlled NBAs. A shared preflight check keeps
  object-dependent observers explicitly unsupported, including indirect calls
  and callbacks ([scope](docs/notes/class-independent-observers.md)).

- Eligible static partial inout net ports now use physical identity without
  directed value carriers or extra roots, including fixed-array elements,
  packed parts/concatenations and effective wired/pull/supply kinds
  ([scope](docs/notes/partial-inout-port-execution.md)).

- Integral input/output net ports requiring width/sign conversion or explicit
  casts now retain strong directed value carriers and use ordinary net
  resolution, including array elements and concatenations
  ([scope](docs/notes/converting-port-execution.md)).

- Static partial input/output net ports now merge effective wired, pull and
  supply kinds per physical bit and materialize one implicit root per identity
  component, preserving untouched neighbours and explicit physical origins
  ([scope](docs/notes/port-kind-execution.md)).

- Eligible input/output net ports now preserve physical strengths through
  fixed-array elements and their static packed selections/concatenations.
  Source alias bounds map to physical declaration-order ordinals; untouched
  elements and bits retain their values ([scope](docs/notes/array-element-port-execution.md)).

- Expression event controls in `always_ff`, including runtime bit/array
  selections, now share typed watches with ordinary event waits while keeping
  ff writer and timing restrictions. Mixed fixed/expression items, iff and
  startup diagnostics use the existing kernel monitor path
  ([scope](docs/notes/always-ff-expression-execution.md)).
- Named fork disable now ends child activity across join/join_any/join_none,
  returned calls and retained descendants, with ordinary scope IDs. It preserves
  unrelated children, scheduled NBAs and confirmed reports while canceling waits
  and unconfirmed assertions ([scope](docs/notes/named-fork-disable-execution.md)).
- Source class handles, constructors, typed properties, inheritance,
  virtual/direct functions and waiting tasks, interface views, covariant
  returns, shallow copy, object seeds and function-form class casts now
  lower to class SIR. Fixed property elements, ordinary call transport and
  class-valued queues use the same execution path. Dependency observation,
  property references/selected writes and managed event fields remain pending
  ([scope](docs/notes/class-source-execution.md)).
- Class SIR execution in the VM: staged constructors, field reads/writes,
  virtual/direct functions and waiting tasks, copies, casts, identity,
  object seeds, weak handles and typed roots through calls, captures,
  containers and pending assignments. Source class lowering, dependency
  observation, managed event fields and object formatting remain pending
  ([scope](docs/notes/class-vm-execution.md)).
- Shared VM heap-schema registration and typed class-value/property transport,
  including retained targets, transfer pins and class-aware automatic storage.
  This is a storage-adapter checkpoint; class instruction execution and source
  lowering remain unconnected ([scope](docs/notes/class-vm-storage.md)).
- Typed class SIR descriptors, virtual signatures, constructor phases,
  property/value operations and class-variable references, with verification
  of ownership, permissions, control flow and reference shapes. Class SIR is
  rejected before runtime allocation until its execution adapter is connected;
  source class execution remains unsupported
  ([scope](docs/notes/class-sir-runtime.md)).
- A shared-kernel class-object store provides typed identity, staged
  construction, property and bit-selection access, shallow copy, virtual
  dispatch, class-cast checks, object RNG state, joint container tracing and
  weak references. Retained automatic frames trace typed object fields.
  This is an implementation checkpoint; source class execution still needs
  SIR/front/VM integration ([scope](docs/notes/class-runtime-kernel.md)).
- Source warning options `-W<name>`, `-Wno-<name>` and `-Werror[=<name>]`
  reach slang in both `parse` and simulation, preserving its warning names,
  severity rules and option order (CLI.md 2.1).
- The VCD dump includes interface and program instances, as scopes of type
  `module` that `$dumpvars` counts as levels of instances, as Icarus 13.0
  does (WAVEFORM.md 2). Their variables were left out.
- Streaming targets that contain streams (`{<<4{{>>{t}}, g}} = v`): each
  inner stream reorders its own share of the source, level by level, as
  the inverse of packing (11.4.14.3). They were reported as unsupported.
- Writes to a bit or element chosen at run time inside a packed element
  chosen at run time (`t[i][j] = v`, also three levels deep), by blocking
  and compound assignments and by NBAs with and without a delay or an
  event; an index outside its parent writes nothing (7.4.5, 11.5.1). They
  were reported as unsupported; a runtime part-select (`t[i][k+:4]`)
  there still is.
- Slices of fixed-size unpacked arrays (`a[l:r]`, `a[b+:w]`, `a[b-:w]`,
  the position also at run time) as values, as targets of blocking,
  delayed and nonblocking assignments, in comparisons and as input, output
  and inout actuals, including slices of arrays of structures
  (VALUE_SEMANTICS.md 3.13, SIR_SPEC.md 8). They were reported as
  unsupported; elements outside the array read the default and are not
  written. A slice is still not taken as a `ref` actual.
- Automatic arrays of unpacked structures, arguments that are arrays of
  structures (`input`, `output`, `inout`, `ref`, `const ref`, matched from
  the left bound) and functions that return one (6.21, 13.5, 7.6;
  SIR_SPEC.md 4.2, 8). They were reported as unsupported; events inside
  arrays of structures still are.
- `ref`, `const ref` and `ref static` arguments of an unpacked structure
  type: the callee reads and writes the actual's members at once, members
  that are arrays, strings or wider than 64 bits included, and a `ref
  static` one takes NBAs (13.5.2, SIR_SPEC.md 8). They were reported as
  unsupported, as was a `ref` to a member of an element of an array of
  structures chosen at run time (`t(sa[i].n)`).
- Nonblocking assignments to a character of a string with a delay
  (`s[i] <= #1 c`), through string-array elements and `ref static`
  strings; they were reported as unsupported (SCHEDULER_SPEC.md 13).
- Nonblocking assignments without a delay to an element or packed bits of
  the static variable a `ref static` argument names (`r[i] <= v`,
  `r[i][p+:8] <= v`), applied in the NBA region of the slot that issues
  them, or the Re-NBA region from a program (10.4.2, 13.5.2). They were
  reported as unsupported; only the delayed form and the whole value ran.
- `--init-values=x|zero|one|random` selects defaults for uninitialized four-state integral variables and fresh memory elements, while preserving explicit initializers and standard invalid-read values (CLI.md 2.2).
- `--report-pulses` reports pending transitions cancelled by supported inertial-delay paths, with source positions and cancellation times (CLI.md 2.2).
- `--max-procs=<n>` limits unfinished runtime-created child processes; exceeding the limit runs final procedures and exits with code 6 (CLI.md 2.7).
- Mixed fixed/dynamic/packed `foreach` dimensions and supported omissions execute in declaration order, retaining loop state across waits; runtime array-query dimensions work for the documented fixed, dynamic-array, queue and string types (SIR_SPEC.md 5; SYSTEM_TASKS.md 8).
- Fork children share supported captured automatic variables and retain their storage across parent completion, following the approved activation and lifetime contract (SIR_SPEC.md 7.5; RUNTIME_ABI.md 4).
- Source event-controlled NBAs retain captured values, targets and controls independently of the issuing process, for the documented typed subset (SCHEDULER_SPEC.md 8; SIR_SPEC.md 7.3).
- Automatic scalar/fixed-array events get fresh declaration defaults, preserve identity through supported input arguments and declaration copies, and support runtime fixed-array event selection (SIR_SPEC.md 7.4/8; RUNTIME_ABI.md 6).
- Non-parameterized class static properties use shared typed storage and pre-time-zero initialization; object construction and parameterized static storage remain unsupported (SIR_SPEC.md 7.1; VALUE_SEMANTICS.md 1.4).
- Whole fixed-unpacked input/output ports and compatible net inout connections execute in declaration order, with element-wise net resolution and supported constant-element force/release and delays (SIR_SPEC.md 3.5; VALUE_SEMANTICS.md 5).
- All six directed MOS and six passive switch kinds execute on eligible static terminals with complete strength transport and shared-kernel timing; registered-net source force and broader partial-port identities remain unsupported (VALUE_SEMANTICS.md 5; SCHEDULER_SPEC.md 14).

- Common simulator input spellings: attached or separate `-I` include paths,
  `-D` macro definitions and `-y` library directories, plus `--libdir=<dir>`.
  Existing plus forms remain available. Omitted macro values mean `1`;
  explicit empty values and punctuation are preserved. Include and library
  search remain distinct. Both execution modes support these options.

- Runtime array reduction, stable ordering and min/max for fixed arrays,
  dynamic arrays and queues, including typed `with`, nested-container keys,
  retained element refs and snapshotting before effectful extrema keys.
  Four direct unit tests and 270 original source cases cover the approved
  contract. Effectful/unverified-pure ordering keys and unsupported aggregate
  representations remain explicit limitations.
- Binary input into multidimensional fixed integral memories, using numerical
  low-to-high traversal with the rightmost dimension varying fastest and
  linear start/count positions. Selected prefix expressions are captured
  once before later arguments; one-dimensional indexing stays unchanged.
  Add 156 original byte-model cases.

- `$countbits`, `$countones`, `$onehot`, `$onehot0` and `$isunknown` accept
  supported fixed unpacked arrays, records and arrays of records with integral
  leaves. They reuse the existing streaming conversion and kernel counter;
  136 original cases check wide/two-/four-state values and argument evaluation.
  Unsupported storage forms and dynamic/string bit streams remain separate.

- Typed pattern layouts, verification, text and `pattern.format` execution
  connect to the shared renderer. Eleven independent SIR tests cover nested
  values, packed fields, containers, guards, monitors and resource limits.
  Source `%p` still requires front's literal/runtime format bridge.

- A shared-kernel assignment-pattern renderer handles borrowed typed values,
  nested aggregates, enums, quoted SV strings and supplied handle identities.
  Iterative traversal, explicit shape/cycle/resource errors and C++20 header
  checks are covered by new tests. Source `%p` remains unsupported pending
  typed SIR/front integration.

- UDP lowering, verification and shared-kernel/VM transport accept more than
  32 inputs. Original sources through 257 inputs and independent value/SIR
  checks cover matching, state order, X/Z, delay and strength. Dense edge
  tables retain a pinned-slang compilation-scaling limitation, recorded with
  bounded original reproducers; no warning or dependency was relaxed.

- Fork-local declarations execute through the parent's existing lifetime and
  initialization rules; static storage is shared, declarations are not child
  processes, and declaration-only forks need no wait. Seventy-two original
  cases cover eight contexts, wide values, all join kinds and typed storage.
  Automatic capture still requires its shared-lifetime contract. The old
  rejection expectations are reviewed separately (6.21, 9.3.2).

- Three-state gates retain full-width L/H side masks across word boundaries,
  including 33–64-bit nets whose side operands occupy multiple words and
  short-circuit control expressions. Another 73 original cases match both
  measured Icarus versions. Delayed three-state outputs on resolved
  nets, unsupported at this step, are under the entry on their propagation
  below (28.6, 28.12; VALUE_SEMANTICS 5.8 and SIR_SPEC 3.5).

- Whole fixed-array, unpacked-structure and structure-array blocking
  intra-assignment delay/event/repeat controls retain typed private snapshots
  across waits and evaluate the actual target afterwards. Another 74 original
  cases cover eight contexts, wide four-state values, automatic ref calls,
  container roots and differing declared bounds. Structure-array copies now
  match each side by position for ordinary assignments and NBAs too. The six
  historical rejection expectations are reviewed separately from implementation
  (7.6, 9.4.5; existing SCHEDULER_SPEC 8).

- Whole fixed subarray assignment targets selected at run time, including
  structure elements' array members, and function return storage for structures
  containing fixed-array members. Explicit automatic aggregate array
  declarations retain their existing restriction.

- Blocking intra-assignment `repeat(count) @(...)` controls retain the full
  count once, preserve the earlier RHS and select the target after waiting.
  Nonpositive/X/Z counts skip the wait. Seventy-five original source cases
  cover typed counts, eight execution contexts, mixed/guarded events and
  scalar/container snapshots. Event-controlled NBAs remain unsupported
  (9.4.5; existing SCHEDULER_SPEC 8).

- The shared strength resolver exposes complete signed intervals before
  four-state projection, for arbitrary input intervals and masked driver
  bits. Existing value APIs use the same calculation. Five new tests check
  full endpoints against the independent point enumerator, including all
  158,400 interval pairs across eleven net kinds. Four compiled mutations
  expose errors missed by the previous value-only tests. MOS/switch source
  integration and strength-aware formatting remain work (VALUE_SEMANTICS 5.2–5.4).

- The comparison utility adds seven original array-extrema probes and a
  `reference_mismatches` report field. Single-result expectations follow
  7.12.1 even for tied keys; reference mismatches remain separate from
  Icarus-passing execution gaps, with judging-tool regressions.

- Runtime unpacked concatenation combines scalar, fixed-array, dynamic-array
  and queue operands, including nested values and returned arrays. Queue
  rvalue slices use the same typed construction loop, with clipping, `$`,
  empty/X/Z ranges, wide unsigned bounds and source snapshots before bound
  side effects. Another 256 original source cases cover eight contexts and
  six widths (7.10.1, 7.10.4, 10.10; existing SIR_SPEC 5.8 operations).

- SystemVerilog dynamic arrays and queues execute through the shared typed
  heap: construction, deep value copies, integral/real/string/nested elements,
  queue methods, actual-bound refs, detached cells, whole-value delayed
  assignments, explicit heap waits, dynamic foreach and first-dimension
  queries. Original matrices add 240 source cases across eight execution
  contexts, plus 11 positioned CLI diagnostics. Forwarded refs retain
  empty-variable binding dependencies. Implicit heap sensitivity and remaining
  container forms are explicit unsupported cases; complete P1 parity remains
  unfinished (7.5, 7.6, 7.10, 10.4.2, 13.5; SIR_SPEC 5.8).

- Heap-dependent SIR watches/waits capture typed reads and reattach after
  index, structure or binding changes. The shared scheduler queues notices
  with monitor serials, excludes called-private containers, restores hook
  ownership and reports resource failures. Tests cover direct/called refs,
  detached cells, cancellation/reuse and bounded registrations.

- Typed heap read/change observation hooks distinguish container structure
  from cell values. Notifications follow committed changes and skip equal
  normalized writes, failed operations and invalid selections. Scheduler/VM
  monitor integration is covered by the entry above.

- Automatic typed-container collection after drained scheduling regions and
  slots, tracing typed storage, live activations, detached cell refs, deferred
  call arguments and owned scheduler values (RUNTIME_ABI 6). Root-only changes
  trigger collection; failed marking retains all values. This is tested with
  original SIR inputs.

- Tier 1 executes the 16 typed container SIR instructions through the shared
  heap, with actual-target reference metadata, stable element refs, snapshots,
  source-position method warnings and resource-error mapping (SIR_SPEC 5.8).
  Independent SIR tests cover calls, waits, packed writes and allocation
  failure. Typed-root collection and heap-change notification are covered by the
  entries above. Language integration is described above;
  complete container coverage remains unfinished.

- Nested container copies apply each destination queue's bound through the
  common heap copy engine, including element writes and queue methods, with
  truncation warnings and allocation-failure rollback. Actual-type snapshots
  preserve source bounds (6.22.2, 7.5, 7.10.5; SIR_SPEC 5.8, RUNTIME_ABI 6).
  VM integration is covered above.

- Typed container SIR descriptors, receiver references, 16 instructions,
  verification and text support, including explicit snapshot/copy/assignment
  operations and queue-bound equivalence for ref arguments (6.22.2, 7.5,
  7.10, 13.5.2; SIR_SPEC 5.8). VM and language integration are covered above;
  full container coverage remains unfinished.

- Context-owned typed container heap foundation: stable element references,
  deep copies, bounded queue operations, allocation-failure rollback and
  exact tracing with generation-checked table reuse (7.5, 7.10, 13.5.2;
  RUNTIME_ABI 6). Typed-root publication and collection are covered above.
  Language integration is covered above; this foundation alone does not
  establish full dynamic-array/queue coverage.

- Named events can share event controls with signal subscriptions and
  expression watches, each with its own `iff`. False guards retain their
  item and the first satisfied item cancels the whole wait. C ABI 0.3
  appends `wait_mixed` without changing old entries (9.4.2.3, 15.5;
  SIR_SPEC 7.2, SCHEDULER_SPEC 9.5, RUNTIME_ABI 4.2).

- Runtime child selections inside statically bounded packed members/parts
  preserve the parent boundary for writes and compound reads. Slots,
  automatic frames, refs and static NBA/delayed-NBA targets share kernel
  clipping, preserving neighbouring bits (7.4.5, 11.5.1; SIR_SPEC 5.3).

- Streaming NBA targets accept intra-assignment delays with the same
  reorder, snapshot and target lowering as ordinary streaming and delayed
  stores, including short final blocks and runtime selectors (10.4.2,
  11.4.14.3; VALUE_SEMANTICS 8).

- Delayed NBAs snapshot whole fixed arrays and unpacked structures,
  including nested fixed-array, real and string members. Aggregate copies
  retain runtime element prefixes and preserve each side's declared order
  through the common storage traversal (7.6, 10.4.2, 10.9; VALUE_SEMANTICS 3.13).

- Delayed NBAs capture runtime fixed-array indices, packed bit/part positions
  and concatenation targets, including wide values and partial ranges. The
  shared kernel retains their captured updates across task/fork completion
  and uses NBA/Re-NBA according to the issuing thread (10.4.2, 9.4.5;
  SIR_SPEC 5.3, SCHEDULER_SPEC 5, 13).

- Program execution uses Reactive/Re-Inactive/Re-NBA through calls and
  forks, with named program identities and anonymous-program subroutines.
  The shared kernel ends descendants on program completion, implements
  `$exit` by dynamic origin and finishes after all programs with initials
  end. Empty programs and confirmed report calls keep their existing rules
  (24.3, 24.3.1, 24.6, 24.7; SIR_SPEC 7.6, SCHEDULER_SPEC 16.1).

- `$sscanf` and `$fscanf` read binary `%u`/`%z` fields at arbitrary integral
  widths, including runtime formats and automatic/ref destinations. Raw
  whitespace and NUL remain payload; incomplete fields leave targets
  unchanged. Width zero follows the approved omitted-width rule
  (SYSTEM_TASKS.md 6.3, SIR_SPEC.md 8).

- `%u` and `%z` write unformatted 2-state and 4-state words, including
  arbitrary-width integral and packed values, through console, file and
  string-format APIs. Packed destinations preserve zero bytes; string
  destinations omit them (SYSTEM_TASKS.md 3.11, VALUE_SEMANTICS.md 7.6).
- Memory-file tasks accept fixed memories through `ref` arguments, with
  `const ref` for writing files, forwarding and waiting calls, and
  references to rows of multidimensional arrays (SYSTEM_TASKS.md 7,
  SIR_SPEC.md 8).
- `--autoflush` publishes stdout after display/write/strobe/monitor output,
  including file tasks directed to stdout (CLI.md 2.2, SYSTEM_TASKS.md 2).
- `--stop=finish|ignore|error` selects normal termination, continuation,
  or exit code 1 for `$stop`; ignored `$stop(2)` still reports statistics
  at the eventual end (SCHEDULER_SPEC.md 16.2, SYSTEM_TASKS.md 10.2).
- `--max-wall-time=<seconds>` limits elapsed simulation time, excluding
  compilation. It checks VM branches and kernel event boundaries, runs
  final procedures to completion and ends with `wall_time_limit` / code 4,
  even with `--max-time-ok` (CLI.md 2.7, SCHEDULER_SPEC.md 16.2).
- `--bounds-check=off|warn` reports out-of-range or X/Z-containing indices
  in packed selections and fixed unpacked arrays, including wide values,
  automatic/ref storage and NBA targets. Warnings are given once per source
  position, with a count at the end; values and event counts stay the same
  (CLI.md 2.2, VALUE_SEMANTICS.md 3.11).
- `$sformat` and `$sformatf` accept formats evaluated at run time, including
  strings, packed values and function results. They share numeric/string
  conversion, `%t` scaling and `%m`/`%l` handling; missing or extra values
  warn and continue (SYSTEM_TASKS.md 3.13; 21.3.3).
- `$value$plusargs` accepts a string or packed format evaluated at each
  call, including function results. Matching still uses the first plusarg,
  and unmatched calls leave the output and its index expressions untouched
  (SYSTEM_TASKS.md 9, SIR_SPEC.md 8; 21.6).
- `$sscanf` and `$fscanf` accept formats evaluated at run time, from strings
  or packed values. Missing output arguments warn and stop reading before
  the missing field; X/Z bits in a packed format return -1 without reading
  (SYSTEM_TASKS.md 6.3; 21.3.4.3).
- Streaming assignment targets wider than 64 bits, including arrays,
  structures, automatic variables and ref arguments, with the inverse
  block order of `<<` and with NBA value capture (VALUE_SEMANTICS.md 8;
  11.4.14.3).
- Enumeration `next(n)` and `prev(n)` accept counts evaluated at run time,
  including calls with side effects, and wrap in declaration order for
  two-state, four-state and wide base types (VALUE_SEMANTICS.md 7.7;
  6.19.5.3, 6.19.5.4).
- `--mintypmax=min|typ|max` selects delay expressions throughout the
  design, including expressions evaluated at run time (CLI.md 2.2,
  SCHEDULER_SPEC.md 12).
- `for` loops with an omitted condition, including `for (;;)`, with
  ordinary loop control and time waits (SIR_SPEC.md 7.2; 12.7.1, 12.8).
- The `kirimasim` command: compile and run a design (`kirimasim
  <file>...`), `kirimasim parse`, `--version`; the input options `-f`,
  `+incdir+`, `+define+`, `--top` and `--timescale`; run-time plusargs
  for `$test$plusargs` and `$value$plusargs` (CLI.md 1, 2).
- Limits on a run: `--max-time` and `--max-time-ok`, and `--max-zero-delay`
  and `--max-steps` for runs where time does not advance, each ending with
  its own exit code and message (CLI.md 2.5, 2.6, 5).
- Every construct that is not supported yet is reported at its source
  position, and kirimasim exits with code 2 before the simulation starts;
  nothing is skipped silently (CLI.md 5).
- `--dump-sir`, which prints the intermediate representation in its text
  form, and `--stats=json`, which prints the event counters at the end of a
  run (SIR_SPEC.md 9, PERFORMANCE.md 3).
- The execution kernel's scheduler: every region of the IEEE 1800-2023
  time slot with the reference algorithm, including pending reports
  settled in the Observed region and `$strobe` and `$monitor` in the
  Postponed region (SCHEDULER_SPEC.md). Tier 1 runs designs by
  interpreting SIR.
- Design structure: modules, ports (`input`, `output`, `inout`),
  parameters and `defparam`, `generate`, arrays of instances, interfaces
  and modports, packages and `$unit`, hierarchical names, specparams.
- Data types: two-state and four-state integral types of any width,
  `real`, `shortreal`, `realtime`, `string`, enumerations, packed and
  unpacked structures, packed unions, fixed-size unpacked arrays (several
  dimensions, arrays of structures), unpacked array parameters, named
  events, `chandle` (null only).
- Nets: `wire`, `tri`, `wand`, `wor`, `tri0`, `tri1`, `supply0`,
  `supply1` and `uwire`; drive strengths and the resolution of several
  drivers; continuous assignments and net delays; built-in gates and
  pulls; user-defined primitives; `alias` (VALUE_SEMANTICS.md 5).
- Procedures and timing: `initial`, `always`, `always_comb`,
  `always_latch`, `always_ff`, `final`; blocking and nonblocking
  assignments with intra-assignment delays; delay and event controls on
  signals and on expressions, with `iff`; `wait (expr)`; named events;
  `fork` with `join`, `join_any` and `join_none`; `wait fork`, `disable
  fork` and `disable`; `assign`/`deassign` and `force`/`release`.
- Functions and tasks: static and automatic, recursion, `input`,
  `output`, `inout` and `ref` arguments, default argument values, unpacked
  structures and arrays as arguments and return values.
- Statements and expressions: `if`, `case`, `casez`, `casex` and `case
  inside`; `unique`, `unique0` and `priority` with their violation
  reports; every loop with `break`, `continue` and `return`; every
  operator, including streaming, `inside`, wildcard equality, assignment
  operators and increments; assignment patterns (VALUE_SEMANTICS.md 3).
- Immediate assertions (`assert`, `assume`, `cover`) and deferred ones
  (`#0`, `final`).
- System tasks and functions: display and formatting (`$display`,
  `$write`, `$strobe`, `$monitor`, `$sformat`, `$sformatf`, `$swrite`),
  `$sscanf`, time (`$time`, `$realtime`, `$timeformat`,
  `$printtimescale`), ending a run (`$finish`, `$stop`), severity tasks
  (`$fatal`, `$error`, `$warning`, `$info`), conversions, `$bits`,
  `$typename`, the array queries, `$clog2` and the real math functions,
  the bit-vector functions, `$test$plusargs` and `$value$plusargs`
  (SYSTEM_TASKS.md).

- The format flags `-` (the value at the left of its field, the written
  width or the automatic one) and `0` (`%d` padded with 0 after the sign)
  in `%d`, `%h`, `%o`, `%b`, `%c`, `%s` and `%t`, with one warning for each
  format that uses them, as the standard does not define them; `+`, space,
  `#` and a precision outside `%e`, `%f` and `%g` are reported as
  unsupported (SYSTEM_TASKS.md 3.12). Before, `-` stopped the run with an
  internal error (code 3), and `0` was read as part of the width.
- File output: `$fopen`, `$fclose`, `$fflush`, `$fdisplay`, `$fwrite`,
  `$fstrobe` and `$fmonitor` in their b, o and h forms, to an mcd or an fd,
  and `$fgets` into a string. `$fclose` ends the `$fstrobe`s and
  `$fmonitor`s of the files it closes; a descriptor that names no open file
  gives one warning for each place (SYSTEM_TASKS.md 6). Before, each of them
  was reported as unsupported.
- File input: `$fgetc`, `$ungetc`, `$fscanf`, `$fread` into a variable or a
  memory, `$ftell`, `$fseek`, `$rewind`, `$feof` and `$ferror`, and
  `$fgets` into an integral variable; STDIN reads standard input. Reading
  an mcd or a closed file gives one warning for each place, and reading a
  file opened only for writing fails with an error that `$ferror` reports
  (SYSTEM_TASKS.md 6.3, 6.4). Before, each of them was reported as
  unsupported, and `$fgets` on STDIN read nothing.
- `$stime`, `$timeunit` and `$timeprecision` (with no argument, an
  instance, `$unit` or `$root`), and the `%l` format, which prints
  `work.<module>` (SYSTEM_TASKS.md 3.8, 5.1, 5.2). Before, each was
  reported as unsupported.
- `$readmemb`, `$readmemh`, `$writememb` and `$writememh`, with and without
  address arguments, on memories of one or more dimensions; an address out
  of the range and a count of words that does not match give warnings, and
  a file that cannot be read ends the run with code 2 (SYSTEM_TASKS.md 7).
  Before, each was reported as unsupported.
- `$random` and `$dist_uniform`, `$dist_normal`, `$dist_exponential`,
  `$dist_poisson`, `$dist_chi_square`, `$dist_t` and `$dist_erlang`, which
  give the values of IEEE 1800-2023 Annex N, written from a description in
  SYSTEM_TASKS.md 12; an argument of 0 or less where it is to be above 0
  gives the warning `kirima-dist-argument`. Before, each was reported as
  unsupported.
- Waveforms: `$dumpfile`, `$dumpvars`, `$dumpoff`, `$dumpon`, `$dumpall`,
  `$dumplimit` and `$dumpflush` write a 4-state VCD file with the values
  at the end of each time slot, and `--wave=<file>.vcd`, `--wave-scope`
  and `--wave-glitches` dump from the command line (WAVEFORM.md). A
  `$dumpvars` or `$dumpfile` called too late, or under `--wave`, is
  ignored with a warning. Before, the tasks were reported as unsupported
  and the options were unknown. FST is not supported yet.
- `$readmemb` and `$readmemh` into a memory of an enumerated type: a word
  that is the value of none of its items ends the run with code 2, the
  words before it loaded (SYSTEM_TASKS.md 7.1, 21.4.2). Before, it was
  reported as unsupported.
- `$fread` into a memory of unpacked structures reads each element's
  members in declaration order (SYSTEM_TASKS.md 6.3, 21.3.4.4). Before, it
  was reported as unsupported.
- `$stacktrace`, as a task and as a function: the call's scope and place,
  then each call that led there (SYSTEM_TASKS.md 10.3). Before, it was
  reported as unsupported.
- `$urandom` and `$urandom_range`, from a generator of each procedure and
  fork branch seeded as 18.14 asks, and `--seed`, which the version line
  now shows (SYSTEM_TASKS.md 13). Before, the functions were reported as
  unsupported and `--seed` was an unknown option.
- `randcase`, which takes a branch by its weights from the process's
  generator (SYSTEM_TASKS.md 13.3, 18.16). Before, it was reported as
  unsupported.
- `--max-call-depth=<n>`: how deep the calls of one process may nest,
  10000 by default; above the default, the stack of the simulation thread
  grows in proportion (CLI.md 2.7, RUNTIME_ABI.md 5).
- Whole fixed-array ports: a net-array connection shares its elements with
  the port, each declaration keeping its own bounds, and a value connection
  copies them; net arrays resolve the strengths of their drivers element by
  element. Constant element force and release, delays, and unconnected
  defaults and pulls work through them (7.6, 23.3.3; SIR_SPEC.md 3.5,
  VALUE_SEMANTICS.md 5). Before, these ports were reported as unsupported.
- Delayed three-state gates that drive resolved nets propagate their whole
  state: a delayed change of the L/H side is a change even when the
  four-state value stays x, and an equal pending state keeps its deadline
  (28.6, 28.16; SCHEDULER_SPEC.md 12, VALUE_SEMANTICS.md 5.8). Before, they
  were reported as unsupported.

### Changed

- Update unmodified slang to `6fbb158f`: a program's parameters can be named from outside it, as by a `defparam` (slang #2093) ([validation](docs/notes/slang-6fbb158f-update.md)).
- Update unmodified slang to `8ffdcdd8`: in `a ? b : c -> d` the conditional operator binds tighter than the implication, as 11.3.2 says, where the implication went into its false branch (slang #2116, reported from kirimasim; #54) ([validation](docs/notes/slang-8ffdcdd8-update.md)).
- `--top=<module>` uses the config of the sources whose design statement names that module, and a config that another config uses (`use <cell>:config`) no longer counts as a second config, so hierarchical configs need no `--top` (CLI.md 2.1, 33.4.2, 33.5.4; #58).
- Update unmodified slang to `62affeb0`: a UDP table row with no fields is a syntax error and no longer an assertion failure (slang #2104), and a `defparam` on a parameter with no type takes the type of the new value (slang #2105) ([validation](docs/notes/slang-62affeb0-update.md)).
- The judge of the test suites now gives `--single-unit` to kirimasim for `:compilation_unit: single`, the use model a) of 3.12.1 that a test of the test suite repository needs (TEST_SUITE.md; #102).
- The judge of the test suites now gives `:incdirs:` and `:defines:` to kirimasim, as `+incdir+` and `-D` (TEST_SUITE.md).

- slang's errors `index-oob`, `string-int-concat` and `string-in-constraint` are now warnings by default, as the standard allows the code they reject (7.4.5, 11.4.12.2, 18.3); `-Werror=<name>` makes one an error again (CLI.md 2.1).

- The judge of the test suites compares the exit code only when a test gives `:expected_exit:`; an internal error or a crash still fails a test without it (TEST_SUITE.md).

- P1 now ends at a closed list instead of aiming at execution coverage at least as
  broad as Icarus 13.0: four conditions, including 188 fixed probes compared with
  Icarus 13.0. Forms beyond the list move to P4 and P5, and no design changes its
  result ([P1_SCOPE](docs/spec/P1_SCOPE.md#closed-exit-list-approved-2026-11-07),
  [proposal](docs/notes/p1-closed-exit-proposal.md)).

- Update unmodified slang to `d02b7cda`, including #2072 recovery and static
  function return lifetimes; retain strict executable driver checks under the
  new array compatibility relaxation ([validation](docs/notes/slang-d02b7cda-update.md)).

- P1 no longer requires Icarus's `wire real` extension. The confirmed `real_net`
  probe is reported out of scope without changing its raw failure; standard
  real features and independent faults retain their existing treatment
  ([decision](docs/notes/p1-wire-real-exception.md)).

- `atoi`, `atohex`, `atooct` and `atobin` read one leading `-`, as slang's
  constant evaluation does, so `"-5"` gives -5 where it gave 0 (6.16.9;
  VALUE_SEMANTICS.md 7.6, approved 2026-10-28). Underscores before the first
  digit are still read (`"_5"` gives 5), which slang does not, so front
  computes these conversions at run time wherever the call stands; only a
  parameter keeps slang's value. With `P = "-5"`, `P.atoi()` was -5 in an
  assignment and 0 as an argument of `$display`.

- P1 now targets Icarus Verilog 13.0-or-broader execution coverage, bringing
  necessary later-phase mechanisms into P1. Binary `%u`/`%z` input semantics
  are approved, including width-zero, raw whitespace/NUL and partial-EOF
  choices (P1_SCOPE, SYSTEM_TASKS 6.3).

- Nonblocking updates without a delay use their saved values directly,
  avoiding a temporary heap allocation for each update while retaining
  the values until the time slot ends (SCHEDULER_SPEC.md 5, 13; #28).
- Less overhead in tier 1 when starting and resuming processes, by reusing
  the queue for reclaiming ended processes and skipping file-monitor
  completion checks when no file monitors remain (SCHEDULER_SPEC.md 10.8,
  SYSTEM_TASKS.md 6.2; #28).
- Building and testing need Python 3.10 or later (the test tools already
  used its syntax; CMake asked for 3.8).
- Run-time errors of the design end the run with exit code 2 and one line
  `<file>:<line>: error: <text> [<instance> @ <time>]` at the statement,
  and `final` still runs (CLI.md 5, SCHEDULER_SPEC.md 16.2): a write or an
  event from the Postponed region, which went unreported or stopped with an
  internal error (code 3); a disable from a function of a block outside
  it, an internal error before; and a delay that takes the time past the
  largest time, whose event was lost without a word.
- Calls nested deeper than the limit now end the run with the reason
  resource_limit and exit code 6, not error and code 2, and the line names
  the option: `calls nested more than <n> deep (--max-call-depth=<n>)`
  (SCHEDULER_SPEC.md 16.2, CLI.md 2.7).
- `$ungetc` on a file opened only for writing returns 0, as for any
  open file, and the reads that follow return the characters pushed back,
  the last first, before they fail with EBADF (21.3.4.3, SYSTEM_TASKS.md
  6.3). It returned -1 before, as the C library of macOS does.
- A `$fmonitor` whose last file closes lets go of the frame and the
  process it made, so a design that opens and closes monitors many times
  keeps its memory flat instead of growing with each call
  (SYSTEM_TASKS.md 6.2; #37).
- A checker instantiated under a module's default clocking no longer
  stops with "no inferred clock in this context": `kirimasim parse`
  accepts the design, and running it reports the clocking block and the
  checker as unsupported (P4, P3 before the 2026-10-24 renumbering;
  16.14.7, 17.4; #24).
- The phases are renumbered: a new P2 makes SIR v1 and the kernel boundary
  ready for tier 2, and C++ generation moves to P3, broader testbench
  features to P4, and switch-level work, multithreading and embedding to
  P5. Tier numbers and the coverage P1 must reach are unchanged
  (docs/notes/phase-renumbering.md).
- A write that another process makes, through a task it calls or through
  the action of a deferred assertion it runs, to a variable that
  `always_comb`, `always_latch` or `always_ff` writes is no longer an
  error: kirimasim follows slang, which keeps such writes legal on purpose
  because the standard is not clear on them (slang issue #2040). The design
  runs, and each write is an ordinary write of the variable
  (SCHEDULER_SPEC.md 6.4, SIR_SPEC.md 3.4). Before, front reported them
  with exit code 2.

### Fixed

- A system function called in a void cast is called as a function, its value discarded. `void'($stacktrace)` used to print the call stack as the task does, and `void'($test$plusargs("a"))` and `void'($value$plusargs(...))` were reported as unsupported system tasks (13.4.1, 20.17.2; SYSTEM_TASKS.md 10.3).
- A class with a static property in a generate block that is not instantiated, with a variable of that class, no longer stops the compilation with an internal error when the block is in a module below the top or in an interface (27.5).
- `%t` prints a signed argument with its sign and an argument wider than 64 bits whole. A negative value used to print as a large unsigned number that differed with the time scale (`int t = -1` gave 4294967295 or 18446744073709550616), and the upper bits of a wide value were dropped (SYSTEM_TASKS.md 3.7).
- An address in the file of `$readmemb` and `$readmemh` that needs more than 64 bits is outside the range. Only its low 64 bits used to be taken, so `@10000000000000002` loaded the word at address 2 without a warning (21.4, SYSTEM_TASKS.md 7.1).
- A variable that a continuous assignment drives takes the driver's value again when it is released from VPI (`vpiReleaseFlag`), as the `release` statement does. It used to keep the forced value, also after the driver changed, unless the design forced the same variable with a statement too (10.6.2, SCHEDULER_SPEC.md 14.3).
- `$monitor` and `$fmonitor` evaluate each argument once when they run. They used to evaluate it once to compare and again to print, so a function that counts its calls printed 2, 4, 6 for 1, 2, 3, and a `$urandom` argument printed another value than the one compared (21.2.3, SYSTEM_TASKS.md 4).
- `$writememb` and `$writememh` end the run with an error when the text cannot be written whole or the file cannot be closed, as they do when the file cannot be opened. A failed write used to be ignored (SYSTEM_TASKS.md 7.2).
- A VPI `cbAfterDelay` callback with delay 0 that is registered in the middle of a time slot is called in that time slot, as an Active event (a Reactive event when registered from a program). It used to be called only after that time slot had ended, after `$strobe` and `$monitor` had printed (SCHEDULER_SPEC.md 17.2).
- A port whose variable is an unpacked structure, or an array of them, is connected. Such a port used to be left unconnected without a message: an input kept its initial value and an output never reached the variable outside (23.3.3).
- A conditional operator with an x or z condition gives x for the bits that differ when both sides have one 2-state type that is not a plain vector, such as an enumeration. `c ? e1 : e2` used to print 0 for those bits, while the same expression with `int` sides, or stored in an `integer`, gave x (11.4.11, VALUE_SEMANTICS.md 3.9).
- An input port of a real, queue or dynamic array type declared with no `var` keyword (`input real r`, `input int q [$]`) runs, as the variable that `input var` declares. It used to end with an internal error of the SIR verifier.
- `%v` prints a 2-state value (a `bit` variable, a constant, an expression of them) with the strong strength, as it prints a 4-state value that is no net. It used to end with an internal error of the SIR verifier (SYSTEM_TASKS.md 3.10).
- A format with a width or a precision over 100000 is an error at the format (`format width over 100000`), and the design does not run. A width over the limit used to end with an internal error, and a precision near the largest integer printed `?` (SYSTEM_TASKS.md 3.3).
- An output port that is a variable has the initial value written on it: `output logic [3:0] y = 4'b1010`, and `output reg [2:0] q = 3'd4` among the port declarations. The value used to be ignored without a message, and the variable started as x or 0 (23.2.2.2, 6.8).
- A port expression that selects a bit or a part of a vector (`module m (.q(v[5:2]));`, `module m (v[5:2]);`) connects those bits alone. The select used to be ignored without a message, and the port was connected to the low bits of the whole vector (23.2.2.1).
- A chain of conditional operators whose result is a string or a class handle compiles in time and memory that grow with its length. With calls or reads through handles on its sides, the size used to double with each level: 14 levels took about two minutes and over 1 GB, and 16 ran out of memory (VALUE_SEMANTICS.md 3.9).
- `$fgets` and `%s` of `$fscanf` leave the zero bytes of a file out of a string variable, which holds none. The string used to keep them, so its length and its comparisons counted bytes that a string cannot have (6.16, VALUE_SEMANTICS.md 7.6).
- A constant part-select that reaches outside its vector (`v[5:2]` of a `logic [3:0]`) is a warning by default, `range-oob`, and runs as 11.5.1 says: the bits outside read as x (0 for a 2-state vector) and are dropped when written. It used to be an error; `-Werror=range-oob` makes it one again (CLI.md 2.1).
- An input port of an unpacked structure type declared with no `var` keyword (`input st_t s`) runs, as the variable that `input var` declares. It used to be reported as unsupported (P1_SUPPORT.md, Hierarchy).
- An `assert` or `assume` with no else that fails reports `error: Assertion failed [<scope> @ <time>]`. The message used to be empty (SYSTEM_TASKS.md 10.1).
- `vpi_put_value` rejects a binary, octal, decimal or hexadecimal string that holds a character outside its format anywhere, and the object keeps its value. A bad character after the first used to end the number without an error: `"10q1"` wrote 2, and `"fg"` wrote 0f (VPI_SPEC.md).
- A report of an unsupported construct names it in the words of the language where it used slang's name of the kind: `let declaration`, `sequence declaration`, `concurrent assertion`, `wait_order statement`, `randsequence statement` for `module member 'LetDecl'`, `statement 'WaitOrder'` and the like. A variable of a built-in class type (`process`, `mailbox`, `semaphore`) is reported at its declaration; it used to be reported at `:0:0:`.
- `%m` and the scope in the reports of the severity tasks write an escaped name of a named block (`begin : \b+1 `) with its backslash and the space that ends it, as they write one of an instance, a generate block or a subroutine. The name of a block used to be written bare (SYSTEM_TASKS.md 3.8).
- A run that ends because memory could not be had says so, `kirimasim: error: the memory for the run ran out`, before the line of the reason for ending (resource_limit, code 6). The same line and code are given when memory runs out while compiling, which used to be reported as an internal error with code 3 (CLI.md 2.7).

- A chain of conditional operators whose sides call functions (or, since the fix above, read through class handles) no longer takes time and memory that double with each level to compile; a chain 18 deep did not finish in ten minutes and now takes a fraction of a second (11.4.11).

- An assignment to a part or a bit of a packed element of a queue or dynamic array whose element type is signed, such as `q[0][1] += 1` for `logic signed [3:0][7:0] q[$]`, no longer ends with an internal error (7.4.5, 11.8.1).

- `%m`, `%l` and `$printtimescale` print a name that holds a `%` (an escaped identifier) as it is; such a name used to be read as part of the format and ended the run with an internal error (21.2.1.6; SYSTEM_TASKS.md 3.8).

- `&&`, `||`, `->` and `<->` with a real operand beside an integral operand wider than 64 bits now take the real as true unless it is 0.0; it was always taken as false (11.4.7; VALUE_SEMANTICS.md 3.5).

- An operand that `&&`, `||`, `->` or `?:` skips is no longer evaluated when it reads a member through a class handle, so the guard `h != null && h.v == 3` no longer ends with "null class handle access" when `h` is null (11.3.5, 11.4.11; VALUE_SEMANTICS.md 3.1).

- Reading or writing `type_option` of a covergroup no longer crashes kirimasim; it reports that this is not supported yet.

- `===` and `!==` on strings no longer stop with an internal error; they compare as `==` and `!=` do (table 6-9, 11.4.5).

- `===` and `!==` on a real or shortreal operand, and `==?` and `!=?` on a class handle, are now rejected with a diagnostic instead of an internal error (table 11-1).

- A class that extends a base whose constructor has default arguments no longer stops with an internal error when no call of `super.new` is written. The implied call takes the default values, and `function new(default)` and `super.new(default)` pass the expanded arguments on (8.7, 8.17, 13.5.3).

- A `priority case` now stops evaluating its items at the first match, as a case without a qualifier does. Items after the match used to be evaluated too, and their side effects happened (12.5, 12.5.3; SCHEDULER_SPEC.md 15.1).

- At time 0, continuous assignments now start first, then other `always` procedures, then `initial` procedures, however the source orders them (SCHEDULER_SPEC.md 6.1). An `initial` written before an `assign` used to read x instead of the assigned value.

- A run that ends because every program has ended, or through `$exit`, now writes the line of the reason for ending (`kirimasim: info: finish at <time>`) on standard error. The implicit `$finish` of 24.3 and 24.7 has no argument, so it takes level 1 (20.2); an explicit `$finish(0)` stays silent. Standard output and exit codes do not change.

- VPI `cbNextSimTime` now ignores numeric time payloads and permits registration from read-only callbacks, while retaining format checks and actual next-slot delivery ([scope and checks](docs/notes/vpi-next-time-callback.md)).

- Ordinary `always @*` function bodies may read supported containers without false implicit-observer rejection; argument-only triggers and actual-read boundaries are preserved ([scope](docs/notes/wildcard-function-dependencies.md)).

- Packed VPI bit selections are unsigned independently of their parent declarations, preserving positive integer, real, decimal and callback values for a selected 1 ([scope and checks](docs/notes/vpi-packed-bit-values.md)).

- Source driver conflicts exposed by relaxed warnings or compatibility now produce source-position compilation errors before SIR lowering, preserving the strict executable writer rules.

- Keep class SIR metadata compact so deeply nested expression lowering retains
  its existing native stack budget in sanitizer builds.
- An output or inout argument of an unpacked structure type, or an array
  of them, is copied back to the element its indices choose on return,
  as SIR_SPEC.md 8 says (4.9.7). The indices were found at the call: a
  callee that changed them wrote back into the old element, and a task
  that waited stopped with an internal verifier error.
- NBAs that keep waking each other within one time slot, which run on
  only with `--max-slot-events=0`, no longer hold memory without bound:
  the values of NBAs with no delay are freed as soon as none of them waits
  (SCHEDULER_SPEC.md 5, approved 2026-10-30). Such a loop grew by about
  840 MiB a second; `--stats=json` reports the new counter
  `nba.slot_peak`.
- An NBA to a character of a string writes its byte into the string held
  when it applies, with or without a delay or an event control
  (SCHEDULER_SPEC.md 13, approved 2026-10-30). It wrote back the whole
  string as it was when the NBA was issued, so `s[0] <= "a"; s[1] <= "b";`
  kept only the second character and undid any write in between.
- `&&`, `||`, `->` and `?:` skip a function call in the operand they do
  not evaluate also when the call stands inside `inside`, an assignment
  pattern or a streaming concatenation (11.3.5, 11.4.11; VALUE_SEMANTICS.md
  3.1, 3.9). The call ran, and its side effects happened.
- `atoi` of a constant string with an underscore before the first digit,
  and a unary plus of a constant with x or z bits, give their run-time
  value also inside `inside`, an assignment pattern or a streaming
  concatenation (SIR_SPEC.md 6). slang's constant was used there.
- `priority if` evaluates its conditions in the order written only up to
  the first true one (12.4.2; SCHEDULER_SPEC.md 15.1). It evaluated every
  condition, as `unique` and `unique0` do, so the side effects of the
  later ones happened.
- The SIR verifier rejects a value instruction with a slot operand, a
  `load` of anything but a slot, a `repl` count past 64 bits or whose
  product with the width wraps, and a `partsel` position that wraps
  (SIR_SPEC.md 5.1, 10). These passed, and the tiers then read past
  their buffers or gave different results.
- An integer converted to `shortreal` is rounded once to the nearest
  float (VALUE_SEMANTICS.md 1.5). It went through a double, so a value
  of more than 53 significant bits just past a tie, such as
  `64'h1000_0010_0000_0001`, came out one step low.
- kirimasim's own code is built with `-ffp-contract=off`, as CODEGEN_SPEC.md
  ("Floating point") says, so that a `real` result has the same bits on
  arm64 and x86-64; arm64 builds fused a multiply and an add before.
- A sequential UDP instance with a delay has the value of its `initial`
  statement on its output from time 0, as one without a delay does; only
  the later changes take the delay (29.7, VALUE_SEMANTICS.md 5.9). It was
  x until the delay had passed (#26).
- An array of sequential UDP instances runs: its elements got one name
  between them, so the slots of their states clashed and kirimasim stopped
  with an internal error (28.3.6). Each element is now named with its
  indices, as an element of an array of module instances is.
- Tier 1 is fast again on designs without wide values: since values wider
  than 64 bits ran, every instruction looked at the widths of its operands
  to choose the wide path, which made the bench designs 8 to 22% slower;
  the choice is now made once, when the design is loaded (#28).
- Tier 1 runs 4 to 9% faster on three of the bench designs: the check that
  nothing is written from the Postponed region, made at each instruction,
  is marked as the rare case it is, so that the compiler lays the common
  path out first (#28).
- The action of a deferred assertion is no part of the `always_comb`,
  `always_latch` or `always_ff` that runs it: several such blocks, and
  other processes, may write what their actions write, where kirimasim
  stopped with an internal error of the SIR verifier. A write through
  the action of another process's deferred assertion to what such a
  block writes is an error at the write with a note at the assertion,
  which slang does not report (SCHEDULER_SPEC.md 6.4; #22).
- An immediate assertion waits only where its action blocks do, and a
  deferred one not at all: `always_ff` with an assertion in its body was
  reported as unsupported, and a task with one that `always_comb`,
  `always_latch` or `always_ff` calls stopped kirimasim with an internal
  error of the SIR verifier (16.3, 16.4).
- A task that `always_comb`, `always_latch` or `always_ff` calls may
  write a variable that another process writes, as 9.2.2 allows, where
  kirimasim stopped with an internal error of the SIR verifier; and
  another process that writes such a block's variable through a task is
  an error at the write with a note at the call, which slang does not
  report (SCHEDULER_SPEC.md 6.4; #21).
- `always_comb` and `always_latch` no longer run again when a variable
  changes that only the body of a task they call reads, or only an action
  block of an assertion in them or in a function they call; the arguments
  of the task and the expression of the assertion still count
  (SCHEDULER_SPEC.md 6.3; #21).
- A `fork` or a named block with one statement is placed at its first
  token, not at that statement: a run-time error at such a `fork` named
  the statement's line, and `--dump-sir` placed the `fork`, the processes
  of its statements and the block's scope instructions there (#20).
- A function that writes a variable can be called from several continuous
  assignments: its writes are procedural (6.5), so the variable takes the
  value written last, where kirimasim stopped with an internal error of
  the SIR verifier. Such a variable also keeps its value when released
  after `force` (10.6.2), where it lost the forced value (#19).
- A real constant delay is rounded to the precision as the same value in a
  variable is, from the double times the power of ten, half away from
  zero (SCHEDULER_SPEC.md 1). The constant was rounded as its decimal
  text reads, so `#1.005` at 1ns/10ps waited 101 steps and the same value
  in a `real` variable 100 (#18).
- A function that schedules work to run after it returns (a nonblocking
  assignment, `->>` or `fork ... join_none`, in it or in a function it
  calls) is an error at compile time when the initial value of a static
  variable, a continuous assignment, the right side of a procedural
  `assign` or `force`, or a `final` procedure calls it, as 13.4.4 asks
  (SCHEDULER_SPEC.md 6.5). Such calls ran, or in `final` did nothing,
  without a word (#13).
- The initial value of a static variable that may read another static
  variable before that one is set gets a warning, as SCHEDULER_SPEC.md 3
  says: a variable of another instance, or one of its own instance,
  package or compilation unit set after it in kirimasim's order. The
  value read depended on that order without a word (#16).
- A negative real constant delay, such as `#(-2.0)`, waits as the same
  value held in a real variable does: rounded to the precision, then read
  as an unsigned 64-bit count of its steps (9.4.1, SCHEDULER_SPEC.md 8).
  It was reported as unsupported, as were NaN and infinite constants,
  which now give a delay of 0 (#12).
- An input port left unconnected where `` `unconnected_drive pull1`` or
  `pull0` is in effect is pulled up or down, as 22.9 says: a `pullup` or
  `pulldown` on every bit of its net (VALUE_SEMANTICS.md 5.3). It stayed
  `z` without a word. A variable input port keeps the initial value of
  its type, with a warning (UNSPECIFIED_BEHAVIOR.md N10; #17).
- Without `--top`, a config in the sources gives the top, as 33.5.4
  says: the cells its design statement names are the tops, and its rules
  bind the instances. The config was ignored without a word, and every
  module that nothing instantiated ran. With more than one config, an
  error at the second asks for `--top` (CLI.md 2.1).
- A continuous assignment, gate or UDP instance that reads what it
  drives, and a procedural `assign` or `force` that reads what it holds,
  are evaluated again when their own change alters what they read, as
  for any other change. They changed their target once and stopped, so
  `assign a = en ? ~a : 1'b0;` settled instead of looping until
  `--max-slot-events` (SCHEDULER_SPEC.md 5, 12; #15).
- Compiling a design with many processes no longer takes time that grows
  with the square of their number: the SIR verifier's check of what
  processes write in common (SIR_SPEC.md 10, rule 6) sorts the writes of
  each slot instead of comparing every pair of processes. 40000 `always`
  blocks that each write one bit of a vector took 1.8 s to compile and now
  take 0.12 s; the errors are the same, in the same order (#14).
- Calls nested more than 10000 deep in one process stop the run at the
  call, with `final` (exit code 6, as under Changed); they were an
  internal error (code 3), the calls of tasks that wait had no limit, and
  builds whose stack ran out first, such as asan, crashed. The simulation
  runs on a thread with a stack of 512 MiB (RUNTIME_ABI.md 5; #6).
- SIGINT (Ctrl-C) stops a run before the next event or at the next branch
  of a loop, runs `final`, keeps the output written so far and ends with
  exit code 130; a second SIGINT ends at once. kirimasim was killed at
  once, losing `final` and the buffered output (SCHEDULER_SPEC.md 16.2;
  #9).
- Processes that wake each other inside one region without time advancing
  are stopped by the new limit `--max-slot-events`, the events run in one
  time slot (100000000 by default), with exit code 5 and `final`; neither
  `--max-zero-delay` nor `--max-steps` counted them, and the run never
  ended (CLI.md 2.6; #8).
- A delay that takes the time past the largest time is a run-time error of
  the design whatever its form: one computed at run time wrapped around
  silently when its conversion to steps did not fit in 64 bits, and a
  constant one was reported as an unsupported delay value (#7).
- A unique or priority violation in a function that the initializer of a
  static variable calls is reported at time 0, like any other; kirimasim
  crashed (#5).
- A wait on several items, such as `@(posedge clk or negedge rst_n)`, no
  longer keeps the items that did not wake it: memory grew with every
  clock for as long as the other signal stayed still (#4).
- A `case` on a real compares the expression and the items as reals; they
  were rounded to integers first, so 1.6 matched 2.0. A `case` on a string
  compares strings; it was reported as an unsupported value of no bits (#10).
- A DPI-C import (`import "DPI-C" ...`) is reported as not supported yet at
  its declaration, whether it is called or not; it ran as an empty
  subroutine that returned at once (#11).
- `$finish` and `$stop` with 1 (the default) or 2 report the call on standard error,
  `<file>:<line>: $finish at <time>`, and with 2 write the statistics at the
  end of the run (SYSTEM_TASKS.md 10.2); they reported nothing.
- A range select of a packed array whose elements are wider than one bit,
  such as `a[2:1]` or `a[i +: 2]` of `logic [3:0][7:0] a`, reads and
  writes whole elements; it took the indices as bit positions (#3).
- A wait in a task on a `ref` argument that comes after an argument or
  variable wider than 64 bits wakes when the variable it names changes;
  it waited on another variable, or could crash (#1).
- A conditional operator (`?:`) wider than 64 bits with a function call
  or an assignment in an operand keeps its whole value; the bits above
  the lowest 64 were lost (#2).
- A system task or function whose first argument is a string, such as
  `$fopen`, `$dumpfile` or `$readmemh`, is reported as an unsupported
  system task or function; it was reported as a string method.
- A static variable of a function named by a hierarchical name before the
  function is called stays the function's own: an event expression or a
  `$strobe` argument that calls the function may write it. It was
  rejected as an event expression that writes a variable, or stopped as a
  write in the Postponed region, depending on which came first in the
  source.
- A wait on an expression or on a condition, and `$monitor`, that read a
  function's static variable by a hierarchical name wake when it changes;
  they never woke. A function in a wait's expression that triggers an
  event no longer makes the wait depend on that event, which could make
  the run loop without end.
- `$sformat` and `$sformatf` printed a format that is not a string
  literal, such as a string parameter, as a value to show. A constant
  format is now read as a format, and a wrong number of arguments for it
  is an error; formats known only at run time are under Added
  (SYSTEM_TASKS.md 3.13).
- A function or task called by a hierarchical name from another instance
  (`m1.f()`) was a second copy of it, whose static variables were
  initialized once more. It is now the declaring instance's subroutine,
  with its static variables initialized once (SIR_SPEC.md 3.3).
- An element of a function's array value passed as an array argument
  (`sum(g()[1])`) called the function twice. An input argument is now
  evaluated once, at the call (SIR_SPEC.md 8).
- A pending unique or priority violation, or failed deferred assertion,
  was dropped when its process went on after a `fork`'s `join` or
  `join_any`, after `wait fork`, or after a block was disabled. Only
  resuming from an event control or `wait`, or a new start of
  `always_comb`, drops it now (SCHEDULER_SPEC.md 15.4).
- A design whose statements or expressions nest about 1000 deep, which
  slang accepts, no longer crashes kirimasim on macOS while it compiles:
  slang now does all its work on the thread the driver sized, not on a
  thread pool with the system's default stack of 512 KiB (RUNTIME_ABI.md
  5; #35).
- kirimasim stops before the stack of the thread it runs on runs out,
  on any thread and in any build, not only on the driver's thread of 512
  MiB: a call of the design with 1 MiB or less of stack left ends the run
  with the reason resource_limit (exit code 6) and the line `<file>:<line>:
  error: the stack of this thread is nearly used up [<instance> @ <time>]`,
  and front stops with the diagnostic `nested too deeply for the stack of
  this thread` (RUNTIME_ABI.md 5; #38). slang's own recursion, while it
  binds a deeply nested expression before front lowers it, is not
  checked.
- Killing a display/file monitor callback now detaches its registration and
  heap dependencies before its frame can be released. Ended callbacks are
  not invoked again on later cell changes; other file monitors remain live.
  Twenty new source cases and scheduler lifetime/resource-failure tests cover
  queue/dynamic values, file closure, descriptor reuse and hook restoration.

- A display monitor can observe a change in an existing queue cell without
  replacing its container handle. Heap reads are captured during the actual
  Postponed callback and detached with the registration's lifetime. The new
  heap-backed file-monitor combinations are now covered by the follow-up
  matrix and callback lifetime checks described above.

- Aggregate blocking and nonblocking assignments capture all RHS values
  before runtime target selectors under the approved evaluation policy.
  Container leaves snapshot before later field effects. Seventy-two original
  source cases cover eight contexts, wide/two-/four-state payloads,
  real/string members, runtime prefixes and deep values (VALUE_SEMANTICS
  3.1/3.13, SIR_SPEC 7.3; IEEE leaves relative side order unspecified).

- Integral `$fread` again follows the approved SIR_SPEC 8 copy-in/copyback
  interpretation of 4.9.7. A written result finds its target at copyback;
  a zero-byte result has no copyback. The earlier capture-once target rule
  and nine mechanism oracles were incorrect. Expectation correction and
  implementation are isolated in separate review branches.

- Integral `$fread` destinations accept optional start/count arguments without
  using their values to limit input (21.3.4.4). Supplied expressions run once
  in the approved left-to-right order. Copy-in and copyback follow SIR_SPEC 8
  as corrected above. An original matrix adds 153 source cases across nine
  contexts, eight widths and both state domains; existing expectations remain.

- Diagnose a container-cell NBA as illegal under 6.21/10.4.2, with its source
  position, and correct the integration inventory: this is a standard
  restriction, not a missing P1 feature. New source tests cover dynamic arrays
  and queues with whole-element, bit and part targets; whole-value NBAs to
  eligible static container variables remain separate.

- `string.atoreal()` reads one leading `+` or `-` and then a real constant
  as 5.7.2 writes it, so a negative number written by `realtoa` reads back
  (6.16.10, 6.16.15; VALUE_SEMANTICS.md 7.6, approved 2026-10-28). Since
  5eae2ecf a leading sign gave 0, and four tests of the P1 population
  failed. Underscores are dropped, and leading white space, a leading point
  or a sign not followed by a digit still give 0 (#57).
- A process that keeps forking no longer takes time that grows with the
  square of the number of its children: the list of children was moved
  whole at every `fork`. With 1,000,000 children of one process that are
  alive at once, the release build took 75 s and now takes 0.9 s.
- Making many processes that are alive at once no longer takes time that
  grows with the square of their number: the list of free variable sets
  was moved whole for each new one. With 4,000,000 children that each
  wait for a delay, the release build took 16 s and now takes 6.7 s.

[Unreleased]: https://github.com/kurochan001/kirimasim/compare/v0.7.6...HEAD
[0.7.6]: https://github.com/kurochan001/kirimasim/compare/v0.7.5...v0.7.6
[0.7.5]: https://github.com/kurochan001/kirimasim/compare/v0.7.4...v0.7.5
[0.7.4]: https://github.com/kurochan001/kirimasim/compare/v0.7.3...v0.7.4
[0.7.3]: https://github.com/kurochan001/kirimasim/compare/v0.7.2...v0.7.3
[0.7.2]: https://github.com/kurochan001/kirimasim/compare/v0.7.1...v0.7.2
[0.7.1]: https://github.com/kurochan001/kirimasim/compare/v0.7.0...v0.7.1
[0.7.0]: https://github.com/kurochan001/kirimasim/compare/v0.6.2...v0.7.0
[0.6.2]: https://github.com/kurochan001/kirimasim/compare/v0.6.1...v0.6.2
[0.6.1]: https://github.com/kurochan001/kirimasim/compare/v0.6.0...v0.6.1
[0.6.0]: https://github.com/kurochan001/kirimasim/compare/v0.5.0...v0.6.0
[0.5.0]: https://github.com/kurochan001/kirimasim/compare/v0.4.1...v0.5.0
[0.4.1]: https://github.com/kurochan001/kirimasim/compare/v0.4.0...v0.4.1
[0.4.0]: https://github.com/kurochan001/kirimasim/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/kurochan001/kirimasim/compare/v0.2.2...v0.3.0
[0.2.2]: https://github.com/kurochan001/kirimasim/compare/v0.2.1...v0.2.2
[0.2.1]: https://github.com/kurochan001/kirimasim/compare/v0.2.0...v0.2.1
[0.2.0]: https://github.com/kurochan001/kirimasim/compare/v0.1.3...v0.2.0
[0.1.3]: https://github.com/kurochan001/kirimasim/compare/v0.1.2...v0.1.3
[0.1.2]: https://github.com/kurochan001/kirimasim/compare/v0.1.1...v0.1.2
[0.1.1]: https://github.com/kurochan001/kirimasim/compare/v0.1.0...v0.1.1
[0.1.0]: https://github.com/kurochan001/kirimasim/releases/tag/v0.1.0
