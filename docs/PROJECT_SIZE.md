# Project size

[日本語](PROJECT_SIZE.ja.md) · This English text is the main version.

Measured on 2026-12-26 at [`26cec9ced4f6`](https://github.com/kurochan001/kirimasim/commit/26cec9ced4f679e2b257c6f194108edd1fb705a6) on `main`, just before 0.7.4. [Previous snapshot after 0.6.2](https://github.com/kurochan001/kirimasim/blob/26cec9ced4f6/docs/PROJECT_SIZE.md)

## C++ sources by library

The library names follow the [dependency table](../CLAUDE.md#rules-of-library-dependencies).
Headers shared at the root of `src/` have their own row. A line is a newline, as
`wc -l` counts. The last column excludes lines with only white space.

| Library | Files | Lines | Not blank |
| --- | ---: | ---: | ---: |
| kernel | 198 | 59,019 | 56,410 |
| front | 83 | 55,507 | 53,525 |
| vm | 34 | 22,617 | 22,026 |
| sir | 57 | 18,100 | 17,357 |
| valsem | 22 | 2,259 | 2,015 |
| driver | 32 | 4,848 | 4,627 |
| analysis | 13 | 1,592 | 1,497 |
| codegen | 8 | 4,430 | 4,317 |
| solver_adapter | 2 | 389 | 357 |
| embed | 10 | 2,048 | 1,886 |
| introspect | 8 | 4,026 | 3,797 |
| targets | 2 | 756 | 702 |
| Shared (`src/`) | 2 | 91 | 84 |
| **Total** | **471** | **175,682** | **168,600** |

## Tests, tools and documents

| Kind | Files | Lines |
| --- | ---: | ---: |
| Unit tests (C++, `tests/unit/`) | 147 | 70,315 |
| Suite tests (`tests/suite/**/*.sv`) | 26,333 | 1,571,018 |
| Expected outputs of the suite tests | 25,099 | 263,377 |
| Test scripts (Python, `tests/`) | 228 | 50,331 |
| Tools (Python, `tools/`) | 566 | 150,401 |
| Documents in English (`docs/`) | 435 | 68,713 |
| Documents in Japanese (`docs/`) | 427 | 60,843 |
| Specifications, both languages (`docs/spec/`) | 36 | 19,928 |

This revision has 508 test generators, 55,902 tracked files and 3,531 commits. Its first commit was on 2026-10-14.

## Status at this commit

P0 to P7, P15 and P16 are complete ([status](../README.md#current-status)). All 29,050 dev tests and 29,051 Release tests passed on macOS. [Test counts](VALIDATION_COUNTS.md)

## What is not counted

The count excludes untracked files, dependencies downloaded during the build,
and build outputs. [Third-party notices](../THIRD_PARTY_NOTICES.md)

## How to count again

For the current checkout, start with a clean working tree and run

```sh
python3 tools/project_size.py
```

To reproduce the tables above, run the updated counter against the recorded revision. The counter there does not recognize `targets`. From the repository root, choose an unused worktree path and run

```sh
git worktree add --detach ../kirimasim-size-26cec9ce 26cec9ced4f6
(cd ../kirimasim-size-26cec9ce/tools && python3 -) < tools/project_size.py
git worktree remove ../kirimasim-size-26cec9ce
```
