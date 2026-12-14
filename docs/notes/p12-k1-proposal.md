# P12 K1: the source names of the coverage file — proposal

[日本語](p12-k1-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-14. Base `a3b617a4` (the M4 specification commit; its code is that of `280775f7`). Status: **approved on 2026-12-14**, with the recommended answer to each question. This is request K1 of [kirimasim-unr](https://github.com/kurochan001/kirimasim-unr), which the maintainer took on 2026-12-14 as its own small proposal that lands before M4's code ([P12 M4 proposal](p12-m4-proposal.md#questions-for-the-maintainer), question 3), so that the readers of the coverage file update once. This note leaves `docs/spec/`, the code and the tests unchanged.

**What ran.**

- kirimasim 0.6.1, built at the base with the release preset. `--version` reports commit `a3b617a4df1f` and AppleClang 21.0.0; the result file names slang `1340a98f`. The SHA-256 of the binary begins `032f6a6b`.
- Small designs written for this note in a scratch directory (not committed): two to four files, `-I` directories, an include found next to the including file, macros that expand statements, a `cover property` and a covergroup, and a `` `line `` directive. They were run from the directory of the sources, from a subdirectory, from `/`, through a symbolic link, with relative and absolute arguments, and from a saved SIR.
- The reader of kirimasim-unr at `b9e2bd5` (its handoff of 2026-12-14; `749e2ab` for the code), called on these files from a clone outside this repository. kirimasim-regress was read at `1ecc11f`.
- slang's `SourceManager` at the pin, read for how it names files (slang is under the MIT licence).

No timing was taken. Nothing here quotes IEEE 1800.

## Summary

- **What K1 needs.** Every row of the coverage file gives `source` as [index, line, column], and the index points into a table that the file does not hold. Readers cannot tell which file a row is in, and the index changes with the design's content and with the code coverage selected.
- **Recommendation.**
  - Every coverage file gets an array `sources`: the name of each entry of the design's source-name table, in index order.
  - Names are written relative to a root: by default the working directory of the run, or the directory that a new option `--coverage-root=<dir>` names. A name outside the root is written as the empty string, so no host path outside the root reaches the file.
  - The names stay outside the design digest and every point identity. `definitions`, the code versions and the schema number do not change.
  - Merging keeps `sources` when all inputs carry equal tables, and leaves it out otherwise.
  - A stated rule for the numbers is not recommended: it would change saved SIR and the digests, and readers would still need the names.
- **Readers.** kirimasim-unr rejects unknown fields of the coverage file, against the P10 plan's rule that readers ignore them; so does kirimasim's own `tools/merge_coverage.py`. Both must accept `sources` before kirimasim writes it. kirimasim-regress has no reader yet.
- **Found on the way** (outside K1): a covergroup declared through a macro is an internal error (exit 3); `tools/merge_coverage.py` rejects toggle (`code-2`) files; a `cover property` inside a macro gets the number of a macro buffer and column 0.

## 1. What K1 asks, and why

kirimasim-unr lists K1 among its requests to kirimasim (`docs/development-priorities.ja.md`): put a source table (numbers and the paths as given) in the coverage file, or write down how the numbers are chosen. Its plan review (finding R1) measured that adding one declaration initializer to a testbench changed the DUT's number from 0 to 1. Its specification (IN-04) therefore treats the number as opaque. It matches rows by kind, instance, line, column and, for code rows, ordinal; it warns `SOURCE_FILE_NUMBER_CHANGED` when only the number differs; and it stops with `MAPPING_ERROR` (`DUPLICATE_NAME`) when only the number tells two rows apart.

The [M4 proposal](p12-m4-proposal.md#5-k1-and-k4-of-kirimasim-unr), section 5, found K1 unanswered at its base and named three things a rule must settle: names as given on the command line can be absolute host paths; two machines can give different names when files are merged; and names stay out of the digest.

## 2. What the file holds at the base

Measured on the base binary.

1. **Every row kind uses the index.** Code rows (`code.points`, `code.unmeasured`), functional rows (`points`, `unmeasured`) and directive rows (`directives`) all give `source` as [index, line, column] into `design.sources` of the SIR. The coverage file and the result file hold no table. `--dump-sir` shows it as `sources=[...]`.
2. **Names are relative to the working directory, not as given.** slang names each file by the path from the working directory to the file, after resolving symbolic links (`fs::proximate` of `fs::weakly_canonical`), unless a program disables this; kirimasim does not.
   - Absolute arguments from the sources' directory gave `tb/tb3.sv`, `rtl/dut3.sv` and `rtl/inc/tasks.svh`, the same names as relative arguments.
   - From a subdirectory, `../tb/tb3.sv`; from `/`, the whole path without its leading slash (`private/tmp/.../tb3.sv`).
   - From a working directory outside the home directory, a file inside it was named `../../../../../../../../Users/<user>/Projects/...`. The user name reaches every place that writes the name.
   - The result file's `first_error.file` uses the same names (`m2/bad.sv` from the parent directory). Its `args` echo the command line as given.
3. **The order of the table depends on the design and on the selection.** Numbers are given in the order in which lowering first records a position in each buffer. The command-line order did not matter. For one design (testbench, DUT, include), the order was testbench, DUT, include without code coverage and with `toggle`, and testbench, include, DUT with `line` or `branch`.
4. **One file can have several numbers.** Each macro expansion is a buffer of its own, and its entry carries the name of the file where it expands: one design gave `["tb/tb.sv","rtl/dut.sv","rtl/dut.sv","rtl/dut.sv"]`.
   - Code rows follow M1's rule (the invocation position) and used only 0 and 1.
   - A `cover property` written inside a macro gave the directive row `source` [1, 5, 0]: entry 1 is a macro buffer, and column 0 is no column of the source.
5. **Two working directories give the same file today.** The same design run from its directory and from a subdirectory gave the same digest and byte-identical coverage files. A table of names would make them differ.
6. **`` `line `` directives.** In a file with `` `line 40 "gen/orig.v" 0 ``, the branch rows after the directive had line 41, but the table kept the name of the first position lowered in that buffer (`ld.sv`). Which name an entry gets depends on which position comes first.
7. **Saved SIR keeps the names.** A design saved with `--dump-sir=1` in the sources' directory and loaded from a subdirectory printed `tb/tb3.sv:4: $finish`, a name relative to the saving run's directory. Its digest equalled that of the run from source.
8. **Readers.**
   - kirimasim-unr's reader accepted a line and branch file and a toggle file, and rejected the same file with a top-level `sources` added: `sources: 未知の項目です` (unknown field). It also rejects unknown fields in `code`, its rows and the functional rows (`require_object` without `allow_unknown`), while it reads the result file with `allow_unknown=True`.
   - `tools/merge_coverage.py` rejected the file with `sources` ("unexpected or missing fields").
   - kirimasim-regress `1ecc11f` has no reader of `kirimasim.coverage/1` in `src` or `tests`.

## 3. The choices

| Question | Options | Recommended |
| --- | --- | --- |
| How K1 is answered | **A**: a table of names in the coverage file. **B**: a stated rule for the numbers. **A+B** | A |
| Where the table goes | Top level, for every row kind; inside `code` only; in the result file | Top level |
| What the table lists | Every entry of the design's table, in index order; only the entries that rows use; one entry per file, with new numbers | Every entry |
| Form of an entry | A JSON string; an object such as `{"name": ...}` | A string |
| How names are written | See section 4 | Relative to a root, empty outside it |
| Merging different tables | Leave the table out; reject; keep the first input's | Leave it out |

**Grounds.**

1. **A, not B.**
   - A rule that readers can use must not depend on lowering. The obvious one numbers the files in command-line order, then included files in order of first inclusion.
   - It would change the SIR of multi-file designs and their digests, so caches and saved designs made before it no longer match. Readers would still need the names of included files, which only the run knows.
   - The current rule (section 2, item 3) could be written down, but no reader can reproduce it.
   - With A the numbers may stay as they are: a reader compares names.
2. **Top level.** Functional and directive rows use the same index as code rows, so a table inside `code` would leave them out. The result file is not merged and is not read with the coverage file by kirimasim-unr.
3. **Every entry.** The array's length is that of the design's table, which a reader can check, and no row needs a renumbering. Two entries may name the same file (section 2, item 4). Renumbering would change the identity of every row (`source` is part of it), so files written before and after would no longer merge.
4. **Strings.** An entry needs one name. A later per-file value, such as a content hash, can go in a parallel array; nothing such is proposed (see "Not proposed now").
5. **Leave it out when tables differ.** Runs of one design from two working directories merge today (section 2, item 5). Rejecting them would take that away. Keeping the first input's table would make the result depend on the order of the inputs.

## 4. How host paths are written

The names in item 2 of section 2 are relative, but they can still carry a user name or the layout of a home directory when the working directory and the files lie in different trees. A coverage file is shared more widely than the run: it is merged, attached to reports, and committed as test data (kirimasim-unr keeps coverage files written by kirimasim in its public `tests/fixtures`).

| Option | What the file holds | Leaks a path outside the project | Useful by default |
| --- | --- | --- | --- |
| **H1** | The design's names as they are | Yes, when the trees differ | Yes |
| **H2** | Names relative to the working directory; empty when the name leaves it | No | When kirimasim runs in the project's root |
| **H3** | H2, and `--coverage-root=<dir>` chooses another root | No | As H2, and for tools that run each test in its own directory |
| **H4** | A table only with `--coverage-root` | No | No |

**Recommended: H3.**

- **Rule.** Resolve the design's name against the working directory of the run, the way slang resolves opened files, symbolic links included. If the result lies under the root, write the path from the root, with `/` between components and no `.` or `..` components. Otherwise write the empty string. The root, too, is resolved with its symbolic links. Names that come from `` `line `` directives follow the same rule.
- **Why a root option.** kirimasim-regress runs each test in a directory of its own, and its kirimasim adapter makes every file argument absolute against the plan's root (its PLAN, "Running"; `run/adapters.py`). Under H2 all its names would be empty. The adapter already rewrites `first_error.file` from the attempt's directory to the plan's root, so it would pass `--coverage-root=<plan root>`.
- **Why empty outside the root.** The root is the user's statement of what may appear in shared files. A library outside it, such as an installed UVM, keeps its number and its rows, and readers see that it lies outside.
- **What the option changes.** Only the names in `sources`. Not SIR, the digest, `--dump-sir`, the result file or any message: kirimasim's own messages (for example the place of `$finish`) keep the design's names. P12's rule "counting never changes what the design prints" holds.
- **The P10 and P12 rules on paths.** "Paths appear only as they were given on the command line" (P10 plan, P12 plan) was already not literal: section 2, item 2 shows names relative to the working directory. The approval should restate it: paths given on the command line are echoed in `args`; source names are written relative to the coverage root.
- **Saved SIR.** A saved SIR keeps the names of the run that saved it, relative to that run's working directory (section 2, item 7). A `--load-sir` run in another directory would resolve them against the wrong directory; its messages already show those names. This note proposes to state the limit, not to change SIR (question 5).

**Not confirmed.**

- Systems other than macOS: slang uses `std::filesystem` there too, but other systems were not run. On a system with drive letters, a path on another drive has no relative form; the rule above writes it empty.

## 5. What it means for each kind, the versions and merging

- **Every kind.** `sources[i]` names entry i of the design's table for every row of `points`, `unmeasured`, `directives`, `code.points` and `code.unmeasured`. This holds for `line`, `branch` and `toggle` now, for `expression` (M4: the start of the root expression) and for the FSM kind of M5, with no rule of their own.
- **Positions inside macros.** Code rows use M1's rule (the invocation position, the included file), so their number names the file of that position. Functional and directive rows have no such rule. A `cover property` written in a macro gets a macro buffer's number and column 0 (section 2, item 4). The table names that file correctly, but not the column. One position rule for every kind is a separate fix (question 4).
- **Versions.** The table does not change what is counted or how. `definitions` stays `functional-1`, the code versions stay `code-1`, `code-2` and, with M4, `code-3`, and the schema stays `kirimasim.coverage/1`. Under the P10 rule, a field is added under the same number.
- **Identity and digest.** Names stay outside the design digest and outside every point identity, as ASSERTION_COVERAGE_SPEC says today ("Host paths ... do not enter those identities"). Two files whose only difference is `sources` describe the same points.
- **Merging.** The output carries `sources` when every input carries it and all are equal entry by entry. Otherwise the output has none, and `tools/merge_coverage.py` says so on standard error. This is commutative, and it never rejects a merge that works today. Inputs written before K1 have no table, so a merge with them has none.
- **Size.** One string per entry of the design's table. For Ibex and CVA6 the count of entries was **not measured**.

## 6. What the readers change, and in which order

| Step | Who | What |
| --- | --- | --- |
| 1 | Maintainer | Approve this proposal (questions below) |
| 2 | kirimasim | Specification commit: the wording below in ASSERTION_COVERAGE_SPEC, CLI 2.3 and TEST_SUITE, English and Japanese, and the path rules of the P10 and P12 plans |
| 3 | kirimasim-unr | One reader update for K1 and M4. Accept a top-level `sources` (strings), `--coverage-root` among the accepted options (IN-02.2), `code-3` and the arms of `expression`. Preferably ignore unknown fields in the coverage file, as the P10 plan says, while still rejecting duplicate members. Then match by name: compare `sources[source[0]]` instead of the number when both sides have a non-empty name; keep IN-04's warning only for files without a table; resolve `DUPLICATE_NAME` cases that names tell apart |
| 4 | kirimasim | Implementation: the writer in `src/driver`, `--coverage-root`, `tools/merge_coverage.py` in the same commit, and the tests. No change to SIR, `kernel`, `vm`, `codegen` or PerfCount |
| 5 | kirimasim | M4's code (`code-3`) |
| 6 | kirimasim-regress | Its coverage adapter, when it is written, reads `sources`. It passes `--coverage-root` with the plan's root, and shows an empty name as "outside the root" |

Steps 3 and 4 may swap only if kirimasim-unr ignores unknown fields first. Otherwise a kirimasim file with `sources` stops it (section 2, item 8).

kirimasim's own merge tool rejects unknown fields too. A merger cannot ignore them safely, because it writes a new file and would drop them. So rejecting is right there, and step 4 updates it with the writer.

## 7. Proposed specification text

### ASSERTION_COVERAGE_SPEC: new section after "Functional file layout and instance identity"

> ### Source names in the coverage file (P12 K1)
>
> Write the array `sources` after `design`. Entry i is a JSON string naming entry i of the design's source-name table, the index that `source` gives in the rows of `points`, `unmeasured`, `directives` and `code`. List every entry in order; two entries may name the same file, for example when text is expanded from a macro. Resolve the design's name against the working directory of the run, resolving symbolic links as for opened sources, and write it relative to the coverage root (CLI 2.3 `--coverage-root`, by default the working directory, resolved the same way), with `/` between components and no `.` or `..` component. Write the empty string for a name that does not lie under the root. Names enter neither the design digest nor any point identity, and they change neither `definitions` nor the code version. Merging writes `sources` when every input has it and all are equal entry by entry, and otherwise omits it. A saved SIR keeps the names of the run that saved it, so load it from that run's working directory for correct names.

### CLI 2.3: new row after `--coverage=<file>`

> | `--coverage-root=<dir>` | The directory that the names of `sources` in the coverage file are written relative to (ASSERTION_COVERAGE_SPEC, "Source names in the coverage file"). The default is the working directory of the run. Accepted once, wherever `--coverage` is accepted. A missing directory, a path that is not a directory, an empty value or a second occurrence is an input error (exit 2). It changes only those names: not SIR, the design digest, the result file or any message | P12 K1 |

### TEST_SUITE: new section after "P12 M4 expression matrix"

> ### P12 K1 source names
>
> Generate runs over relative and absolute arguments, `-f`, `-I` and includes found next to the including file, macro expansions, `` `line `` directives and symbolic links. Run them from the root, from a subdirectory and from a directory outside the sources, with no root, the sources' root, an ancestor and an unrelated directory. Check every row kind against the table, and that no name is absolute or has a `.` or `..` component. Check that the digest and all other bytes are those of a run without the option, from source and saved SIR, on every tier. Check merges of equal tables, different tables and a file without a table, in both orders, and input errors of the option. Include mutants that write the design's name unchanged, shift the table by one, put names in the digest, or keep a table that differs.

### Notes on approval

- P10 plan, "Rules for these outputs", and P12 plan, "Rules that hold for P12": paths given on the command line are echoed in `args`, and source names are written relative to the coverage root.
- The P12 plan names K1 beside M4.
- CHANGELOG gets its line with the implementation.

## 8. Tests

`tests/cli/` gains a generated matrix with the axes of the TEST_SUITE text above. The expected names come from the generator, which lays out its own directories and knows each file's path from the root, so they do not come from slang. Checks:

- **Table and rows.** `len(sources)` equals the length of the design's table in `--dump-sir`. Each row's `sources[source[0]]` names the file written at that line, for line, branch, toggle, a coverpoint, a cross, a `cover property` and a `cover sequence`, and later `expression`.
- **Paths.** Relative and absolute arguments give the same table from the same directory. A subdirectory run with the default root gives empty names for `../` files; with `--coverage-root=..` it gives the root run's table. A run from a directory outside the sources gives no name with `..`. A symbolic link to the root and the root itself give the same table.
- **No leak.** No entry is absolute or has a `.` or `..` component. The test's home-like directory name never appears in the file.
- **Nothing else changes.** The digest, the rows and the result file are the same with and without `--coverage-root`, from source and from saved SIR, on the VM, native and `--tier-check`. A run that writes no coverage file adds no field anywhere.
- **Merging.** Equal tables are kept. Different tables, and a file without a table, are left out with a note, in either order. The counts are unchanged.
- **Input errors.** A missing directory, a file, an empty value and a repeated option give exit 2 before the simulation.
- **Mutants.** As in the TEST_SUITE text.

kirimasim-unr adds its own tests with its reader (step 3).

## 9. Questions for the maintainer

**Answered on 2026-12-14:** (a) to all five: 1 a top-level `sources` table, numbers unchanged; 2 names relative to the coverage root (`--coverage-root=<dir>`, by default the working directory), empty outside it; 3 a merge of files whose tables differ leaves the table out, with a note on standard error; 4 positions inside macros as a separate fix with its own matrix (it was started the same day, because a covergroup declared through a macro was an internal error); 5 the limit for a saved SIR loaded from another directory stated in the specification.

1. **How K1 is answered.**
   - (a) A top-level `sources` table in every coverage file, numbers unchanged. **Recommended.**
   - (b) A stated rule for the numbers (command-line order, then includes).
   - (c) Both.

   Grounds: section 3, item 1. (b) changes SIR and the digests of multi-file designs and still leaves readers without names.
2. **How host paths are written.**
   - (a) H3: relative to a root, by default the working directory, `--coverage-root=<dir>` to choose another; empty outside the root. **Recommended.**
   - (b) H1: the design's names as they are, which may hold a user name.
   - (c) H2: the working directory only, no option.
   - (d) H4: a table only with the option.

   Grounds: section 4.
3. **Merging files whose tables differ.**
   - (a) Leave the table out, with a note on standard error. **Recommended.**
   - (b) Reject the merge.
   - (c) Keep the first input's table.

   Grounds: section 3, item 5.
4. **Positions inside macros for functional and directive rows.**
   - (a) A separate fix after K1: M1's position rule (the invocation position, the included file) for every row kind, with its own matrix. **Recommended.**
   - (b) Fold it into K1.
   - (c) Leave it.

   Grounds: section 5. It changes the identity of the rows it moves, so it should not ride with a change that adds only names.
5. **A saved SIR loaded from another directory.**
   - (a) State the limit in the specification. **Recommended.**
   - (b) Record the saving run's directory in SIR. This is a format change, and it would put a host path into saved designs.

## Found on the way (outside K1)

Measured at the base; not fixed here. Each needs its own issue or fix.

- **A covergroup declared through a macro is an internal error.** A module that declares `covergroup ... endgroup` inside a macro expansion ends with exit code 3 and "SIR verifier: ... invalid coverage item location or threshold", also with no coverage option. The same covergroup written out runs. No issue with this text was found on GitHub.
- **`tools/merge_coverage.py` rejects toggle files.** It accepts only `code-1` and the kinds `line` and `branch`. Merging two `--code-coverage=toggle` files fails with "incompatible code coverage definitions", although ASSERTION_COVERAGE_SPEC "Toggle points (P12 M3)" keeps the merge rule for them.
- **`cover property` inside a macro** gets a macro buffer's number and column 0 (section 5, question 4).
- **`` `line `` directives** give rows the directive's line numbers but the buffer's first name (section 2, item 6). Which name and which line a coverage row should carry under `` `line `` is not specified.
- In one sample, a `cover property` module item had a `line` row with count 0 although it had 4 attempts. This was not investigated.

## Not proposed now

- A per-file content hash or size. P10 M3 (the design's fingerprint) covers the identity of the inputs.
- The root for the result file's `first_error.file`, which has the same naming (section 2, item 2).
- Renumbering the table (option B), or one entry per file.
- Names inside the digest.

## Not confirmed

- The number of entries, and so the bytes, for Ibex and CVA6.
- Systems other than macOS, and paths on other drives (section 4).
- Readers other than kirimasim-unr, `tools/merge_coverage.py` and kirimasim-regress.
- Whether the expected outputs of the kirimasim-tests repository pin a whole coverage file. In this repository no test stores one: the tests compare files of two runs, or read fields.
- Why a `cover property` module item had a `line` row with count 0 (above).
