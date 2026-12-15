# Package order and covergroup expressions checked in front — proposal

[日本語](front-order-and-bin-checks-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-16. Base `6b76b061` (work/pin4, slang pin `kirimasim-ee345d42-4`). Status: **approved on 2026-12-16**, under the maintainer's standing approval of recommendations.

Three tests of the test repository are illegal by 26.3 and one by 19.5, and kirimasim accepts all four: `ch26/test_illegal_package_imported_before_compiled`, `ch3/test_illegal_package_scoped_name_precedes_package`, `ch3/test_illegal_package_import_precedes_package` and `ch19/test_illegal_cg_outer_constant`. slang accepts them on purpose. Upstream accepts packages in any order (its unit tests "Package ordering dependency", GH #1424 and #1449, and "Cross-CU package import"), and it removed its constant check of bin values in `25702b81` (issues 1201 and 1520). A fork patch would undo those decisions, so the slang ledger does not change. CLAUDE.md decides the meaning of constructs in `front` and rejects illegal input by default, so `front` checks both rules itself.

## 1. A package is compiled before references to it (26.3, 3.12)

**Rule.** 3.12 leaves the order of compilation unspecified, with two exceptions: the boundaries of compilation units, and 26.3, which requires a package to be compiled before the scopes that import it. 26.3 names references through `::` and imports as the two ways to use a package. kirimasim's order of compilation is the files in the order of the command line, then the place within each file. This holds both with `--single-unit` and without it (CLI.md 2). Text that an `` `include `` brings in takes the place of its directive. Macro text takes the place where a diagnostic reports it, which is the use of the macro.

**What it rejects.** Three kinds of reference are rejected when the package comes later in that order:

- an import item (`import p::x;`, `import p::*;`, also in a module header or in the compilation unit's own scope);
- an export item (`export p::x;`);
- a scoped name `p::name`, also inside another package.

This covers a package that is declared lower in the same file, and one in a file listed after the file that uses it.

**What it accepts.** The following are not rejected:

- a reference after the package;
- the built-in package `std`;
- packages of library files that `-y` or `--libdir` finds, which have no place in the order.

A name before `::` that some class, typedef, covergroup or type parameter of the design also has is not checked either: slang's lookup takes such a type before a package of that name, and the check does not guess which one is meant.

**The one place.** `CompilationOrder` (`src/front/compilation_order.cpp`) decides whether one source location comes before another. `checkPackageReferences`, in the same file, finds every reference in the syntax trees and asks `CompilationOrder` about it. `checkElaboratedDeclarations` calls it, so `kirimasim parse`, runs, `--dump-sir` and `lib-create` all pass through it.

**Diagnostic.** The error is at the package name of the reference, with a note at the declaration:

`<file>:<line>:<col>: error: package 'p' is referenced before it is compiled: its declaration comes later in the order of compilation (IEEE 1800-2023 26.3, 3.12)`

**What slang accepts that this rejects.** Every design that references a package before its declaration, in the same file or across files, with or without `--single-unit`. For comparison, Icarus Verilog 14.0 (devel) rejects the three tests with a syntax error at the reference, and Verilator 5.054 accepts them.

**Option.** None. A user who has a file list in the wrong order puts the package files first. An option can be added later if one is needed; slang's `--compat` modes do not cover this.

## 2. What a covergroup expression may read (19.5)

**Rule.** 19.5 allows only three kinds of thing as variables in a `covergroup_expression`:

- constant expressions (11.2.1);
- global and instance constants, which shall be members of the enclosing class of an embedded covergroup (19.4, 8.19);
- arguments of the covergroup that are not `ref`.

The `covergroup_expression`s of a bin are its values, ranges and transitions, the size of a bin array, the set expression and the `with` clause (19.5.1, 19.5.1.1, 19.5.1.2, 19.5.2). In a cross bin they are the `intersect` lists, the `with` clause and `matches` (19.6.1). An argument of `sample` may be used only in a point or a guard (19.8.1). The guard `iff` is an `expression`, not a `covergroup_expression`, and stays unchecked.

**What it accepts.** These may be read:

- parameters, including localparams and package parameters;
- enumeration constants and specparams;
- the iterators of `with` clauses (`item`, and the points of a cross);
- the covergroup's own arguments that are not `ref`;
- `const` properties of the enclosing class or of a class it extends;
- a system function call that folds to a constant, such as `$bits(v)` (11.2.1).

A hierarchical name falls under the same rule as a simple one.

**What it rejects.** Any other name of a value:

- a `const` variable of a package, a module or the compilation unit;
- a property of the enclosing class that is not `const`;
- a property of another class;
- a module variable or a net;
- an argument of `sample`.

The other parts of 19.5 are left out: where instance constants are initialized, and functions without side effects (see the report on a shared analysis).

**The one place.** `Lowerer::checkCoverageDeclaration` (`src/front/lower_coverage.cpp`). It already applies the `ref` rule of 19.3 to the same expressions. Every covergroup declaration that is lowered passes through it, whether in a module, an interface or a class, constructed or not, and again at each construction. A class of a package that the design never uses is not lowered, so its covergroups are not checked; the `ref` rule has the same reach. A declaration that breaks a rule is reported once and is not laid out afterwards.

**Diagnostic.** The error is at the name:

`error: a covergroup expression that reads 'OUTER', which is not a constant expression, a constant of the enclosing class or an argument of the covergroup (19.5)`

The message for a `ref` argument (19.3) stays as it is.

**What slang accepts that this rejects.** slang checks only bin counts and transition repeat counts, and there it accepts any `const` variable. It does not check values, ranges, transitions, `with` or `intersect`. Examples are `bins b = {p::OUTER};` with a package `const`, and `bins b = {[0:lim]};` with a module variable `lim`. Verilator 5.054 rejects `ch19/test_illegal_cg_outer_constant` too, citing 19.5.

**Existing expectations.** Three cases of `tests/cli` read a module variable in a covergroup expression and expect an unsupported diagnostic: `bins s = arr;` in `run_coverage_bin_forms.py`, and `bins s = xy with (cx > q.size());` and `bins s = CrossQueueType'(q);` in `run_coverage_cross_forms.py`. Under this rule each is an error of 19.5 at the variable. They test the bin form, not the read, so a test-only commit with its own approval (CLAUDE.md) made each read a constant of the class that embeds the covergroup, which this rule allows and kirimasim does not evaluate yet; each keeps its message and column, before and after this check.

**Option.** None.

## 3. Tests

Each check gets a generated matrix, and both checks get mutants in `tools/mutants.py`. The illegal cases fail before the change and pass after it; the legal neighbours pass both before and after.

- **Package order** (`tools/gen_package_order_matrix.py`, `tests/suite/hier/package_order_*`). Axes:
  - the kind of reference: import, wildcard import, export, scoped name, import in a module header;
  - where the user is: a module, or another package;
  - where the package is: later in the same file, or in a later file;
  - compilation units: one per file, or `:compilation_unit: single`.

  Legal neighbours: the package earlier in the same file, the package in an earlier file, a package used by a package declared after it, and `std::`.
- **Covergroup expressions** (`tools/gen_covergroup_expression_variable_matrix.py`, `tests/suite/proc/covergroup_variable_*`). Axes:
  - the place: bin value, range bound, bin-array size, transition, `with` clause, cross `intersect`;
  - what is read:
    - illegal: a package `const`, a module variable, a module `const`, a non-`const` property, another class's constant, a `sample` argument;
    - legal: a parameter, a package parameter, an enumeration constant, a class constant, an inherited class constant, a covergroup argument, `$bits` of a variable;
  - the container: a module, or a class.
