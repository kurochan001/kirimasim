# slang pin update to 93c005b9

[日本語](slang-93c005b9-update.ja.md) · 2026-12-18

The [15 upstream commits](https://github.com/MikePopoloski/slang/compare/ee345d42...93c005b9) since the [previous base](slang-ee345d42-update.md) bring the pin to master of 2026-12-17. The fork tag [`kirimasim-93c005b9-1`](https://github.com/kurochan001/slang/tree/kirimasim-93c005b9-1) points to [`e621df33`](https://github.com/kurochan001/slang/commit/e621df3315a6c557a06143b27f3cbbe460ac1e15). The MIT license and third-party dependencies are unchanged.

## Which patches remain

The [ledger](slang-patches.md) lists all 49 commits. The maintainer holds 46 reports and keeps 4 and 48 after upstream closed the issues without changes. No patch was dropped in full.

Upstream [e078fb6d](https://github.com/MikePopoloski/slang/commit/e078fb6db3c553ca301bc384562144911fa6f16c) resolves [slang #2233](https://github.com/MikePopoloski/slang/issues/2233) for selections such as `get().value` and supports interface arrays. In the [matrix for kirimasim #131](../../tools/gen_interface_expression_select_matrix.py), 33 of 103 tests passed with patches 1–48 alone. In the remaining 70, the intermediate clocking block in a path such as `get().cb.sig` was rejected as an expression.

Patch 49 now handles that intermediate scope through the original handle. All 103 tests pass with unchanged expectations. The slang unit tests also cover incomplete array indexing, hidden modport members and the rejection of a bare clocking block as a value.

## Repeated compatibility options

Upstream [fb9cebc5](https://github.com/MikePopoloski/slang/commit/fb9cebc5af9f926da4447201b7be1a7722dc7be2) keeps the first enum value in a command file. For `--compat`, kirimasim receives each occurrence in order and keeps the last one as required by [CLI 2.1](../spec/CLI.md). Slang still reads the command files and applies the selected profile.

## Diagnostic defaults

The [profile inventory](../measurements/2026-12-18/compatibility-93c005b9-profiles.json) reflects the fork. The following severities were checked with `kirimasim parse`.

| Option | `default` | `vcs` | `all` |
| --- | --- | --- | --- |
| `-Wiface-method-default-not-const` | Error | Error | Warning |
| `-Wnonstandard-empty-assoc-pattern` | Error | Warning | Warning |
