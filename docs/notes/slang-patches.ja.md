# slang のパッチ

[English](slang-patches.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

2026-12-02 に承認した規則（[提案](slang-fork-proposal.ja.md)、CLAUDE.md「slang へのパッチ」）のもとで、上流を待つ間、固定した slang に当てるパッチの一覧です。ピンを更新するたびに、この台帳も最新にします。

**現在（2026-12-15）**　上流の基準 `ee345d4253afc7ffa4e3be0b84169d5af0c17780`（2026-12-14 の master）に修正 1 件を加えたものです。その報告は保守者が保留しています（CLAUDE.md「Patches to slang」、2026-12-15 に改訂）。タグは [`kirimasim-ee345d42-1`](https://github.com/kurochan001/slang/releases/tag/kirimasim-ee345d42-1) です。変わった点は[更新の記録](slang-ee345d42-update.ja.md)にあります。

2026-12-03 の上流コミット `54666003` はこの固定版に入っており、別プロセスがタスクを経由して `always_comb`、`always_latch`、`always_ff` の変数に書き込む場合も診断します（SCHEDULER_SPEC.md 6.4）。`--compat=all` では解析のみを許容し、実行または SIR 出力ではドライバの衝突を診断します。 [slang 54666003](https://github.com/MikePopoloski/slang/commit/54666003e0fb2adb8ff65fa34798ba62a3ba6dee)

## ピンに入っているパッチ

| # | フォークのコミット | 根拠（規格の節かクラッシュ） | kirimasim の issue とテスト | 上流の issue とプルリクエスト | 入れた日 | 状態 | 期限（90 日） |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | [`08aff25c`](https://github.com/kurochan001/slang/commit/08aff25c63b943a87f2754f5893b203549c68019) | §21.3.4.3。`$fscanf` と `$sscanf` の余分な引数は無視されるので、診断しない。 | [#244](https://github.com/kurochan001/kirimasim/issues/244) · [`scan_excess_arguments`](../../tools/gen_scan_excess_arguments_matrix.py) | 保留（2026-12-15） | 2026-12-15 | 報告を保留中 | 報告から 90 日 |

## 断られた後、または期限を過ぎて残すパッチ

最大 5 件で、どれも保守者の判断によります。規格の読み方が違う場合は、両方の読み方を書きます。現在 5 件中 0 件です。

| # | フォークのコミット | 残す理由 | 決めた日 |
| --- | --- | --- | --- |
| — | なし | | |

## 外したパッチ

| # | 上流での結果 | 外したピンの更新 |
| --- | --- | --- |
| 1 | [`1340a98f`](https://github.com/kurochan001/slang/commit/1340a98f4ff8bf99fbde96724772d7c2caace103)（#185。§§6.22.1、8.25.1）：上流は [slang #2175](https://github.com/MikePopoloski/slang/issues/2175) を別の方法で [`3b19131c`](https://github.com/MikePopoloski/slang/commit/3b19131c7) により直し、2026-12-05 に閉じた。[`matching_specialization`](../../tools/gen_matching_specialization_matrix.py) の行列は上流で通る | [`ee345d42`](slang-ee345d42-update.ja.md)、2026-12-15 |
