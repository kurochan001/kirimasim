# Project size

[日本語](PROJECT_SIZE.ja.md) · This English text is the main version.

Measured on 2027-01-01 at [`52ed108f77e2`](https://github.com/kurochan001/kirimasim/commit/52ed108f77e2), the commit of 0.7.6. [Previous snapshot before 0.7.4](https://github.com/kurochan001/kirimasim/blob/52ed108f77e2/docs/PROJECT_SIZE.md)

## C++ sources by library

The library names follow the [dependency table](../CLAUDE.md#rules-of-library-dependencies).
Headers shared at the root of `src/` have their own row. A line is a newline, as
`wc -l` counts. The last column excludes lines with only white space.

| Library | Files | Lines | Not blank |
| --- | ---: | ---: | ---: |
| kernel | 200 | 60,976 | 58,261 |
| front | 102 | 63,253 | 60,823 |
| vm | 46 | 27,517 | 26,688 |
| sir | 62 | 21,393 | 20,522 |
| valsem | 22 | 2,259 | 2,015 |
| driver | 36 | 5,537 | 5,262 |
| analysis | 13 | 1,599 | 1,504 |
| codegen | 8 | 4,432 | 4,319 |
| solver_adapter | 2 | 415 | 383 |
| embed | 10 | 2,050 | 1,888 |
| introspect | 8 | 4,026 | 3,797 |
| targets | 2 | 872 | 813 |
| Shared (`src/`) | 2 | 91 | 84 |
| **Total** | **513** | **194,420** | **186,359** |

## Tests, tools and documents

| Kind | Files | Lines |
| --- | ---: | ---: |
| Unit tests (C++, `tests/unit/`) | 153 | 74,279 |
| Suite tests (`tests/suite/**/*.sv`) | 29,694 | 1,822,808 |
| Expected outputs of the suite tests | 28,272 | 306,679 |
| Test scripts (Python, `tests/`) | 273 | 62,328 |
| Tools (Python, `tools/`) | 623 | 167,964 |
| Documents in English (`docs/`) | 442 | 70,421 |
| Documents in Japanese (`docs/`) | 434 | 62,502 |
| Specifications, both languages (`docs/spec/`) | 36 | 20,618 |

This revision has 564 test generators, 62,684 tracked files and 3,817 commits. Its first commit was on 2026-10-14.

## Status at this commit

P0 to P7, P15 and P16 are complete ([status](../README.md#current-status)). All 32,596 dev tests and 32,597 Release tests passed on macOS. [Test counts](VALIDATION_COUNTS.md)

## What is not counted

The count excludes untracked files, dependencies downloaded during the build,
and build outputs. [Third-party notices](../THIRD_PARTY_NOTICES.md)

## How to count again

For the current checkout, start with a clean working tree and run

```sh
python3 tools/project_size.py
```

To reproduce the tables above, run the counter of the recorded revision. From the repository root, choose an unused worktree path and run

```sh
git worktree add --detach ../kirimasim-size-52ed108f 52ed108f77e2
(cd ../kirimasim-size-52ed108f && python3 -B tools/project_size.py)
git worktree remove ../kirimasim-size-52ed108f
```
