# WAVEFORM: waveform output

[日本語](WAVEFORM.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** The dump format and the signals selected for recording are separate
choices; the [waveform workflow](../USER_MANUAL.md#record-vcd-waveforms) explains file
selection, filtering and dump controls.


**FST amendment (approved 2026-11-03):** [FST contract sections 1–8](../notes/fst-p1-proposal.md) are the operative amendment to sections 1–7 below for explicit `--wave=<file>.fst`. They define the shared selection/timing rules and FST-specific representation, controls, soft compressed-block limit and ownership. They supersede the earlier FST deferral and `.vcd`-only acceptance rule for this delivery; VCD semantics stay unchanged. [Native execution](../notes/fst-execution.md) and the separately approved [one-case CLI expectation migration](../notes/fst-expectation-migration.md) are implemented and verified.

**Embedded models (approved 2026-12-07):** section 8 sets how the dump of a model embedded with `lib-create` differs from a direct run's ([P6 embedding M4 proposal](../notes/p6-embedding-m4-proposal.md)).

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**Phase scope amendment (approved 2026-10-23):** [P1_SCOPE](P1_SCOPE.md)
advances the Icarus-required subset of later-phase or out-of-scope work into
P1. Existing semantic rules remain; missing details need review before code.
The [P3–P7 roadmap](../notes/p3-p7-roadmap-revision.md) gives the current phase assignments for later work.

Priority: P1. Status: **approved (2026-10-21)**. The same day, what the implementation found the text did not say was added: the sizes of reals and events and how a reference is spelled (2), how the header is laid out (3), the control tasks in the state they set, `$dumpvars` with levels alone and naming what is not dumped, the texts of the warnings and the comment of `$dumplimit`, a file that cannot be opened, the end of a run cut short (4), the forms of `--wave` and `--wave-scope` and what they do without `--wave` (5), and how the tests read a dump (6) (approved). On 2026-10-31, interface and program instances were made scopes of type `module` that count as levels of instances (2; approved).

This document sets what kirimasim writes as waveforms: the 4-state VCD file of 21.7.1 and 21.7.2, written by the dump tasks of the design or by the command line's `--wave` (CLI.md 2.2). The text of the standard is not copied; it is summarized in this document's own words, with clause numbers. "Checked", "interpretation", "rule of this document" and "for reference" mean what they mean in SYSTEM_TASKS.md.

## 1. Scope

- **In P1:** the 4-state VCD (21.7.1, 21.7.2) with `$dumpfile`, `$dumpvars`, `$dumpoff`, `$dumpon`, `$dumpall`, `$dumplimit` and `$dumpflush`, and `--wave=<file>.vcd` with `--wave-scope` and `--wave-glitches` (CLI.md 2.2).
- **Also in P1:** native binary FST through explicit `--wave=<file>.fst`, under the approved contract linked above. It shares VCD selection, scheduling and dump controls; representation and compressed-data limits follow that contract.
- **Since P16:** the extended VCD of 21.7.3 and 21.7.4, written by `$dumpports` and its control tasks (section 9).

## 2. What is dumped

- **Scopes (interpretation of 21.7.2.3 and 21.7.5):** module, interface, program and checker instances (scope type `module`; for an interface or a program a rule of this document, added 2026-10-31, approved, and for a checker one approved 2026-12-24: the 4-state VCD has no type for them; for reference, checked 2026-10-31, Icarus 13.0 writes them so), named `begin` and `fork` blocks (`begin`, `fork`), and tasks and functions that hold static variables (`task`, `function`). A named generate block is a `begin` scope (rule of this document; the 4-state VCD has no type for it). An unpacked structure variable is a `fork` scope whose members are its variables (checked: 21.7.5).
- **Variables and nets:** the nets and the static variables of those scopes, of the types of Table 21-11 and their 1364 equivalents. Unpacked arrays and automatic variables are left out (checked: 21.7.5), and with them a `ref` port that is connected to an element of an array (SIR_SPEC.md 3.5); nor are strings, chandles, class handles and other dynamic data, which have no VCD type (rule of this document), nor unpacked tagged unions, whose members have a value only while the tag names them (rule of this document, approved 2026-12-24, [proposal](../notes/tagged-unions-proposal.md)), nor parameters (rule of this document: the 4-state VCD can only list them with a value, outside the value changes).
- **Types (checked: 21.7.5, 21.7.2.3):**

  | Declared type | VCD type and size |
  | --- | --- |
  | `bit`, `logic`, packed arrays and structures | `reg` of their whole width |
  | `int`, `enum` | `integer` 32; an enum with a base type takes that type's row |
  | `byte`, `shortint`, `longint` | `reg` 8, 16 and 64 |
  | `integer` | `integer` |
  | `time` | `time` |
  | `real`, `shortreal` | `real` of size 64 (rule of this document) |
  | `realtime` | `realtime` of size 64 (rule of this document) |
  | Nets | their kind: `wire`, `tri`, `wand`, `wor`, `triand`, `trior`, `tri0`, `tri1`, `supply0`, `supply1`; `uwire` as `wire` (checked: 21.7.2.3). A net of an unpacked structure or union is written as a variable of it would be, each member with this kind; one of a user-defined nettype with `wire` for integral values and `real` for reals (rule of this document, approved 2026-12-25, [proposal](../notes/nettypes-proposal.md)) |
  | `event` | `event` of size 1 (rule of this document, added 2026-10-21, approved) |
  | A union that is neither packed nor tagged | `reg` of the size of its storage (rule of this document, as Table 21-11 has no unions; SIR_SPEC.md 4.5; approved 2026-12-25) |

  The size 64 of the real types is a rule of this document: 21.7.2.3 makes the size the number of bits, and Table 21-11 gives none for them (added 2026-10-21, approved).
- **Reference:** the variable's name, with `[msb:lsb]` when it was declared with one packed range, as declared, and `[width-1:0]` for the other integral types wider than one bit (rule of this document). The range follows the name after a space, as in `$var reg 4 ! a [3:0] $end` (added 2026-10-21, approved).
- **Escaped identifiers (added 2026-12-15, #147, approved):** the name of a scope or a variable that is an escaped identifier is written without its backslash and the white space that ends it, which are not part of the identifier (5.6.1), in both formats; the index of an element of an array of instances or of generate blocks follows it directly, as `u.x[0]`. For reference, checked 2026-12-15: Icarus 13.0 writes the names of such scopes so in a VCD file.
- **Order and identifier codes (rule of this document):** scopes depth first in the order of elaboration, and in each scope its nets and variables in the order of declaration, then its sub-scopes. Identifier codes are numbers in base 94 written with the characters `!` to `~` (33 to 126), most significant first, given in that order from `!`. Names that are one net after port collapsing (VALUE_SEMANTICS.md 5) share one code (checked: 21.7.2.3 allows it).

## 3. The VCD file

- **Header (checked: 21.7.2.1, 21.7.2.3):** `$date`, the date and time the run started, which the driver gives to the Context (RUNTIME_ABI.md 9.3 item 8), in UTC as `YYYY-MM-DD hh:mm:ss UTC` (rule of this document); `$version`, `kirimasim <version>` and, on its own line, the `$dumpfile` call as written in the source, or `--wave=<file>` (checked: 21.7.2.3 asks for the call as written); `$timescale`, the simulation's precision, such as `1 ps`; the scopes and variables; `$enddefinitions`. The text of `$date`, `$version` and `$timescale` goes on lines of its own, each after a tab (rule of this document, added 2026-10-21, approved).
- **Times:** `#<n>` in units of the simulation's precision (checked: 21.7.2.1).
- **Values (checked: 21.7.2.2):** a 1-bit variable as `0`, `1`, `x` or `z` followed by its code, with no space; a wider one as `b` and its bits in the shortest form of Tables 21-8 and 21-9, a space and its code; a real as `r` and the number in the form `%.16g`, a space and its code. An event is `1` and its code at each time it is triggered.

## 4. When values are written

- **Start (checked: 21.7.1.3):** `$dumpvars` makes dumping start at the end of the time slot in which it runs: the header, the time, and a `$dumpvars` section with every dumped variable's value then, events left out.
- **Changes (UNSPECIFIED_BEHAVIOR.md D3, approved 2026-10-19):** at the end of each later time slot, the time and the variables whose value differs from the value last written; with `--wave-glitches`, every change within the time slot, in order, each written as it happens.
- **The control tasks (rule of this document):** `$dumpoff`, `$dumpon` and `$dumpall` take effect at the end of the time slot in which they run, after its changes. `$dumpoff` writes a `$dumpoff` section with every variable as x (reals are left out, as they have no x), and no change is written until `$dumpon`, which writes a `$dumpon` section with the values then (checked: 21.7.1.3). `$dumpall` writes a `$dumpall` section with the values then (checked: 21.7.1.4). Before `$dumpvars`, they do nothing. `$dumpoff` while dumping is off, `$dumpon` while it is on, and `$dumpall` while it is off do nothing (rule of this document, added 2026-10-21, approved).
- **`$dumpvars` arguments (checked: 21.7.1.2):** with none, every scope. With `levels` and scopes or variables: a scope with 0 is dumped with every scope below it, with n with n - 1 levels of module, interface and program instances below it (named blocks, tasks, functions and generate blocks go with their instance; an interface or a program counts as a level as a module does, as Icarus 13.0 counts it, rule of this document added 2026-10-31); a variable is dumped alone. Several `$dumpvars` in one time slot add up. With levels alone, the top modules are dumped with those levels; a scope or variable named that is not dumped (an unpacked array, a string; 2) adds nothing (rule of this document, added 2026-10-21, approved). **A later `$dumpvars` (rule of this document):** the standard asks all of them to run at one time; one at a later time is ignored with the run-time warning `kirima-dumpvars-late`, `$dumpvars: dumping started at an earlier time; the call is ignored` (the text added 2026-10-21, approved).
- **`$dumpfile` (checked: 21.7.1.1):** names the file, `dump.vcd` when no `$dumpfile` ran. A later `$dumpfile` before dumping starts replaces the name; one after it started is ignored with the run-time warning `kirima-dumpfile-late`, `$dumpfile: dumping has started; the call is ignored` (rule of this document; the text added 2026-10-21, approved). The file is created when dumping starts, overwriting one of the same name, relative to the directory kirimasim was started in. A file that cannot be opened gives the warning `kirimasim: warning: the dump file "<name>" cannot be opened (<reason>); nothing is dumped`, and the run goes on (rule of this document, added 2026-10-21, approved).
- **`$dumplimit` (checked: 21.7.1.5):** when the file reaches that many bytes, dumping stops and a comment says the limit was reached. The size is looked at after the lines of each time slot are written, so the file can pass it by those lines; the comment is `$comment the dump limit of <n> bytes was reached $end` (rule of this document, added 2026-10-21, approved).
- **`$dumpflush` (checked: 21.7.1.6):** writes out what is buffered.
- **The end:** the file is written out and closed when the run ends, however it ends (as files, SYSTEM_TASKS.md 6.1); a final time line is not added (rule of this document). What changed after the end of the last time slot, in a time slot the end cut short or in a final procedure, is written then, as at the end of a time slot, and a `$dumpvars` of a time slot cut short starts the dump then (rule of this document, added 2026-10-21, approved).

## 5. `--wave`

- `--wave=<file>.vcd` dumps as if `$dumpfile("<file>.vcd"); $dumpvars;` ran at time 0 before every process; the design's `$dumpfile` and `$dumpvars` are then ignored, with one run-time warning `kirima-dump-command-line` for each place, `<task>: --wave sets what is dumped; the call is ignored`, and its `$dumpoff`, `$dumpon`, `$dumpall`, `$dumplimit` and `$dumpflush` still act (rule of this document; the text added 2026-10-21, approved). The approved FST amendment also accepts `.fst`, with the same time-zero selection and ignored-call warnings. The basename must be nonempty; other suffixes and bare `.vcd`/`.fst` are input errors. Without `--wave`, a source `$dumpfile` name ending in `.fst` still selects VCD.
- `--wave-scope=<pattern>[,<pattern>...]` keeps the scopes whose hierarchical name, or an enclosing scope's, matches one of the patterns, where `*` matches any characters and `?` one (rule of this document). Without it, every scope. An empty pattern is an error of the command line. Without `--wave`, the patterns choose among what the design's `$dumpvars` dumps (added 2026-10-21, approved).
- `--wave-glitches` (CLI.md 2.2): see 4. Without `--wave`, it applies to the design's own dump (added 2026-10-21, approved).

With `--wave-digest=sha256` (CLI.md 2.8), use a regular file in a private directory beside the destination. `$dumpflush` flushes that working file. Live readers of the destination should leave the option off. Close the writer before hashing, including the FST finalization, then rename the working file over the destination. Never reopen the published name to compute the digest. Do not publish a file after a reported writer error. If hashing alone fails, publish the waveform with a null digest and a warning. A later run can reuse the path. Use distinct paths for waveforms and other outputs.

## 6. Effect on the test suite

- The test tools compare a VCD file without its `$date` section, which changes with every run. The tests of the suite do it inside the design: after `$dumpflush`, it reads its dump back and prints it without the line of `$date` and the line `kirimasim <version>` of `$version`, which changes with every release (`tools/gen_dump_matrix.py`; added 2026-10-21, approved).

## 7. Not confirmed, to be written later

- FST viewer interoperability and performance; the pinned-reader execution checks are recorded separately, not viewer evidence.
- What a dump of the variables of a class gives (P5).

## 8. Embedded models

An embedded model (LIB_EXPORT_SPEC) dumps as a direct run of its design does (2 to 5), with these differences (rules of this document, added 2026-12-07, approved):

- **Its file.** The name a direct run would use is the design's `$dumpfile`, `dump.vcd`, or the `--wave` of `lib-create`. The model inserts a dot and its wrapper's hierarchical name, as `%m` writes it, before the last dot of that name's base name, or at its end when the base name has none. So `dut.vcd` of the instance `tb.u1` is `dut.tb.u1.vcd`.
  - Every byte of the inserted name other than an ASCII letter, a digit and `_ . [ ] $ -` is written as `%` and two upper-case hexadecimal digits. The file then stays in the directory of the name, whatever the instance's name holds.
  - A relative name is taken from the host's working directory. Two instances never write one file.
- **Its scopes.** The components of the wrapper's hierarchical name are written as nested scopes of type `module`, the last of which is the model's top. The file then reads as the subtree that a direct run of the host's design would write when it dumps that instance. The host's scopes above the wrapper may be generate or named blocks; the model cannot see their kinds and writes them as modules. The name is the one the host's `%m` writes: Verilator 5.054 writes an escaped identifier without its backslash and its space, so each part of it between dots becomes a scope of its own there, and the file's name holds those parts (checked 2026-12-07).
- **Its header.** `$date` is the time the model was made. `$version` names the version of kirimasim that made the library, then the call as in 3, or `--wave=<file>` as given to `lib-create`.
- **`--wave` at `lib-create`.** `--wave`, `--wave-scope` and `--wave-glitches` given to `lib-create` act in every instance of the library as in a direct run (5). The patterns of `--wave-scope` match the names of rule 8 of LIB_EXPORT_SPEC 4, which begin with the wrapper's hierarchical name.
- **Its end.** The file is written out and closed at the end of rule 10 of LIB_EXPORT_SPEC 4, in the wrapper's `final` block, as a direct run's is at its end (4).
  - When the model ends itself in a call (rule 6), it also writes out what it has buffered, as `$dumpflush` does. A host that then ends without final procedures (M14) leaves the file as it was after the last time slot that ended before that call.
  - An FST file is complete only when closed; what readers make of one that was never closed is not confirmed.
- **The last time slot.** A change that the host makes in the time slot in which it ends, after the wrapper last called the model, does not reach the model (UNSPECIFIED_BEHAVIOR M8). The file can then lack a last time that a direct run's has.

## 9. The extended VCD (approved 2026-12-25 under the maintainer's standing approval)

`$dumpports` writes the ports of module instances to a file of its own: for each bit its state, which tells the side that drives it, and the strengths of 0 and of 1 (21.7.3, 21.7.4). It is apart from the dump of `$dumpvars`: both can run in one design, `--wave` does not change it, and it has no FST form.

- **The call (checked: 21.7.3.1).** The arguments are module instances, then the file's name, a string or a value that holds one. Without an instance, or with an empty first argument, it is the instance that holds the call; without a name, `dumpports.vcd`. An instance named twice in one call is an error at compile time. Several calls at one time each write a file. A call that comes at a later time than the first, that names a file or an instance of an earlier call, is ignored with a run-time warning (rule of this document).
- **The ports (checked: 21.7.4.2).** The ports of the instances themselves, not those of the instances below them, in the order of the module's port list, with the codes `<0`, `<1` and so on through the file.
  - A port of integral type has its size as the range that section 2 gives its type, or `1`. Each signal of a port made of several, as `.p({a, b})`, has an entry of its own, with the signal's name.
  - A real port has the size 64 and the value `r` with 16 significant digits, as in section 3 (checked: 21.7.4.3).
  - Interface and `ref` ports and ports of unpacked types, strings, class handles, chandles and events are left out (rule of this document).
- **The file.** `$date` with the day, the month, the date, the time and the year (UTC, as in section 3), `$version` with the version of kirimasim and the call as written, and `$timescale`. The scopes are nested as in section 3, all of them of type `module`: a generate block is written with the name of the instance in it, as `g[0].u` (rule of this document; checked: 21.7.4.1 has no other type).
- **When (checked: 21.7.3.1, 21.7.3.2, 21.7.3.3).** As in section 4: a `$dumpports` section at the end of the time slot of the call, then the ports that changed at the end of each later slot, then the control tasks in the order they ran. `$dumpportsoff` writes a section with every bit as `N`, `X` or `?`, by the port's direction, and the strengths 6 and 6; real ports are left out. A control task without a name acts on every file, one that names no file of an earlier call on none, and one that asks for what the file does already is ignored.
- **`$dumpportslimit` (checked: 21.7.3.4).** As `$dumplimit` in section 4, for one file or all.
- **The end (checked: 21.7.3.6.1).** `$vcdclose #<time> $end` with the final time, also when the dump is paused or has reached its limit.
- **A file that cannot be opened** gives the warning `$dumpports cannot open the file "<name>" (<reason>); its ports are not dumped`, and the run goes on. The files of an embedded model get the wrapper's name as in section 8.

**The state of a bit (checked: 21.7.4.3.1, 21.7.4.3.2).** The strengths written are the greatest of 0 and of 1 that the value can have (28.12), 0 for none. A variable drives as `strong`.

| Port | 0 | 1 | x | z |
| --- | --- | --- | --- | --- |
| `input` | `D` | `U` | `N` | `Z` |
| `output` | `L` | `H` | `X` | `T` |

The state of an `inout` port compares its two sides. A driver is a primitive or a continuous assignment; it is inside when it stands in the port's instance or below it, and otherwise outside, through every net that is one with the port's. The drivers of a side are resolved together first.

| Sides that drive a value other than z | State |
| --- | --- |
| The outside alone | as an `input` port |
| The inside alone | as an `output` port |
| Both, one of them strong (5 to 7) and the other weak (1 to 4) | `d`, `u`, `N` for a strong outside, `l`, `h`, `X` for a strong inside, with its strengths |
| Both, in the same range of strength | `0`, `1`, `?` for equal values; `A`, `a`, `B`, `b`, `C`, `c` for the pairs of 21.7.4.3.1; with the greater strengths of the two |
| None | `f` when both sides have drivers, `Z` for the outside alone, `T` for the inside alone, `F` without a driver |

A net can hold a value that its drivers do not give: that of its own pull (`tri1`), a charge, a switch between two nets, or a force. Its direction is not known, and the state is `0`, `1` or `?`, or `F` for z (rule of this document).
