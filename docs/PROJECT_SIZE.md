# Project size

[日本語](PROJECT_SIZE.ja.md) · This English text is the main version.

Measured on 2026-12-17 at [`8ebbc67a0c9c`](https://github.com/kurochan001/kirimasim/commit/8ebbc67a0c9c643bf54588230717e8ad420d93ad) on `main`, after 0.6.2. [Previous snapshot at 0.3.0](https://github.com/kurochan001/kirimasim/blob/8ebbc67a0c9c/docs/PROJECT_SIZE.md)

## C++ sources by library

The library names follow the [dependency table](../CLAUDE.md#rules-of-library-dependencies).
Headers shared at the root of `src/` have their own row. A line is a newline, as
`wc -l` counts. The last column excludes lines with only white space.

| Library | Files | Lines | Not blank |
| --- | ---: | ---: | ---: |
| kernel | 168 | 42,492 | 40,507 |
| front | 59 | 34,318 | 33,140 |
| vm | 30 | 18,948 | 18,425 |
| sir | 54 | 15,222 | 14,557 |
| valsem | 18 | 2,111 | 1,882 |
| driver | 29 | 4,328 | 4,143 |
| analysis | 13 | 1,588 | 1,496 |
| codegen | 6 | 2,651 | 2,562 |
| solver_adapter | 2 | 389 | 357 |
| embed | 10 | 2,035 | 1,873 |
| introspect | 4 | 665 | 613 |
| Shared (`src/`) | 2 | 87 | 80 |
| **Total** | **395** | **124,834** | **119,635** |

## Tests, tools and documents

| Kind | Files | Lines |
| --- | ---: | ---: |
| Unit tests (C++, `tests/unit/`) | 132 | 62,080 |
| Suite tests (`tests/suite/**/*.sv`) | 21,643 | 1,218,024 |
| Expected outputs of the suite tests | 20,865 | 170,466 |
| Test scripts (Python, `tests/`) | 171 | 28,597 |
| Tools (Python, `tools/`) | 472 | 109,771 |
| Documents in English (`docs/`) | 374 | 58,180 |
| Documents in Japanese (`docs/`) | 366 | 51,096 |
| Specifications, both languages (`docs/spec/`) | 36 | 15,513 |

This revision has 419 test generators, 46,380 tracked files and 2,858 commits. Its first commit was on 2026-10-14.

## Status at this commit

This measurement predates [P7 completion](notes/p7-exit.md). All 23,991 dev tests and 23,992 Release tests passed. [Validation](VALIDATION.md#p7-checks) · [SPI measurements](BENCHMARKS.md#p7-g6)

## What is not counted

The count excludes untracked files, dependencies downloaded during the build,
and build outputs. [Third-party notices](../THIRD_PARTY_NOTICES.md)

## How to count again

For the current checkout, start with a clean working tree and run

```sh
python3 tools/project_size.py
```

To reproduce the tables above, run the updated counter against the recorded revision. The older counter there does not recognize `solver_adapter`, `embed` or `introspect`. From the repository root, choose an unused worktree path and run

```sh
git worktree add --detach ../kirimasim-size-8ebbc67a 8ebbc67a0c9c
(cd ../kirimasim-size-8ebbc67a/tools && python3 -) < tools/project_size.py
git worktree remove ../kirimasim-size-8ebbc67a
```
