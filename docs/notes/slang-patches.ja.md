# slang のパッチ

[English](slang-patches.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

2026-12-02 に承認した規則（[提案](slang-fork-proposal.ja.md)、CLAUDE.md「slang へのパッチ」）のもとで、上流を待つ間、固定した slang に当てるパッチの一覧です。ピンを更新するたびに、この台帳も最新にします。

**現在（2026-12-04）**　上流の基準 `8970e0b1e3a9a142817e62079ea3c3b22ac3def0` に修正を1件載せています。タグは [`kirimasim-8970e0b1-1`](https://github.com/kurochan001/slang/releases/tag/kirimasim-8970e0b1-1)。

2026-12-03 の上流コミット `54666003` は、別プロセスがタスクを経由して `always_comb`、`always_latch`、`always_ff` の変数に書き込む場合も診断します。現行の固定版では従来どおりこの設計を受理します。上流版を試す Nightly はこの書き込みで `-Wmultiple-always-assigns` を期待します。`--compat=all` では解析のみを許容し、実行または SIR 出力ではドライバの衝突を診断します。 [slang 54666003](https://github.com/MikePopoloski/slang/commit/54666003e0fb2adb8ff65fa34798ba62a3ba6dee)

## ピンに入っているパッチ

| # | フォークのコミット | 根拠（規格の節かクラッシュ） | kirimasim の issue とテスト | 上流の issue とプルリクエスト | 入れた日 | 状態 | 期限（90 日） |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | [`1340a98f`](https://github.com/kurochan001/slang/commit/1340a98f4ff8bf99fbde96724772d7c2caace103) | §§6.22.1、8.25.1。同じ型引数のクラス特殊化で列挙型を共有する。 | [#185](https://github.com/kurochan001/kirimasim/issues/185) · [`matching_specialization`](../../tools/gen_matching_specialization_matrix.py) | [slang #2175](https://github.com/MikePopoloski/slang/issues/2175) | 2026-12-04 | 上流の対応待ち | 2027-03-04 |

## 断られた後、または期限を過ぎて残すパッチ

最大 5 件で、どれも保守者の判断によります。規格の読み方が違う場合は、両方の読み方を書きます。現在 5 件中 0 件です。

| # | フォークのコミット | 残す理由 | 決めた日 |
| --- | --- | --- | --- |
| — | なし | | |

## 外したパッチ

| # | 上流での結果 | 外したピンの更新 |
| --- | --- | --- |
| — | なし | |
