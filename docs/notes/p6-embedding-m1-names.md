# Embedding M1, step 1b: the names of rule 8

[日本語](p6-embedding-m1-names.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. Status: approved the same day under the maintainer's standing approval of the recommended options, and implemented ([execution record](p6-embedding-m1-execution.md), step 1b). This note replaces the part of [M1 proposal 2](p6-embedding-m1-proposal.md) that put the root of the names in the kernel's formatting of `%m`, which the code does not allow ([execution record](p6-embedding-m1-execution.md), "Step 1b").

## What the code shows

LIB_EXPORT_SPEC 4, rule 8, asks that M's hierarchical names begin with W's hierarchical name in place of the top's name, so that they read as in a direct run of H's design with the top in place of W. A survey of the code (2026-12-06) found three routes by which a name of the design reaches what M prints or does:

1. **Tables of the SIR:** the instance table (`scopeName`), the slot names and the name table, the names of processes and subroutines, the dump table, and the tables of foreign objects. About 18 groups of sites in the VM and the kernel print from them: run-time errors and limits, timing violations, `$stacktrace`'s callers, internal errors naming a process, and others. The instance table's names also seed `$urandom`, so they decide values, not only text.
2. **Text operands that carry the calling scope:** severity tasks, `$stacktrace`, `report.defer`, a format given at run time (`$sformatf.runtime.*`), `$vpi.call`, the scope of a DPI-C context import, and `$coverage.new`.
3. **Text that the front fixes:** `%m` in a constant format is replaced by the scope's name when the front lowers the call (`withScope`), and `$printtimescale` writes its scope into a constant text. At run time this text cannot be told from the user's own text. `$typename` of a type declared in a module also gives a constant text with the instance's path.

No one function prints all names.

## Proposal 1: rename the root in the design, at creation, in one place

`sir::renameRoot(design, root)` finds the top (`sir::topPath`) and rewrites every hierarchical name of the top's subtree that the design holds, before the model is made from it: the fields of route 1 and the operands of proposal 2. A name is in the subtree when it is the top's path or begins with it followed by `.`; the rows of packages and compilation units, whose names are not paths, are left as they are. The core calls it at `<p>_create` with the scope it is given (rule 1), and binds the ports by their renamed names. A null or empty scope keeps the names.

- Every site then prints the new names, with no change at the sites, and `$urandom` seeds are those of a direct run of H's design with the top in place of W, as rule 8 reads.
- **Not chosen:** a rename at each site of printing through one function of the kernel. It changes about 18 groups of sites, leaves the seeds out, and a new site could miss it.

## Proposal 2: a hierarchical name in an operand is an operand of its own kind

A new operand kind, `name`, holds a hierarchical name of the design that the front writes: the scopes of route 2, and the values of proposal 3. It is used as a text operand is; `renameRoot` renames every `name` operand in the subtree, and no other operand. The role is in the operand, not in its position, so one rule covers every instruction.

- **Not chosen:** a column of `systasks.def` giving which operand of each system task is a scope. The values of proposal 3 sit at places that depend on each format, and `report.defer` and the DPI-C imports are not system tasks, so it would be several places.

## Proposal 3: `%m` of a constant format becomes a value

The front lowers each `%m` of a constant format as `%s` with a `name` operand of the scope at that place among the values, in place of the scope's text inside the format; `$printtimescale` does the same for its scope. The kernel's formatting prints such a value as its text, so the output of a direct run does not change. `%l` stays as it is: `work.<cell>` is not a hierarchical name.

- **`$typename`** keeps the top's name in its constant text: changing it would need the type name built at run time. It is recorded as a difference under rule 8, not confirmed against other simulators.

## SIR, dumps and tests

- **SIR_SPEC** gains the operand kind `name` and the rule of proposal 3 (5.14), written `name "<text>"` in format 0 and as the kind tag `name` in format 1. A design saved before keeps its meaning and loads as before; a reader that does not know the tag rejects a design that has it (section 1), as additions to version 1 have done. A scope of code in a package or in `$unit` stays a text, as its bare name is not a hierarchical name and a package can have the top's name. The dumps (`--dump-sir`) of designs with these operands change; their expected files change in a commit of their own, with the maintainer's approval.
- **Tests:** a generated matrix of places (a module's `initial` and `always`, a task, a function, a named block, a fork branch, a generate block, a class method declared in the module) × ways of printing a name (`%m` in `$display`, in `$sformatf` and in a format given at run time, a severity task, `$stacktrace`, a `unique case` violation, a run-time error of the VM) × the root (a path of several levels, an escaped identifier; the top's own name in the unit tests). Each row compares a library made from the design, created with a scope, with a direct run of a testbench that instantiates the design at that path. Unit tests of `renameRoot` cover each table and the packages left alone.

## Approvals this note needs

1. Proposal 1: the rename in the design at creation, by `sir::renameRoot` (recommended).
2. Proposal 2: the operand kind `name` (recommended).
3. Proposal 3: `%m` of a constant format as a `name` value, and `$typename` left as it is (recommended).
4. The amendment of SIR_SPEC, and the changes of the dumps' expected files in their own commit (recommended).
