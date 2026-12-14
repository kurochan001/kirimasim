# P15：Xezim のソースの調査の範囲

[English](p15-xezim-research-scope.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

状態：**2026-12-14 に承認。** 下の 4 つの判断は、どれも推奨のとおりです。 [AI_POLICY.ja.md の「クリーンルーム」](../spec/AI_POLICY.ja.md#クリーンルーム)（[#237](https://github.com/kurochan001/kirimasim/issues/237)）の 4 つの段階の、最初の段階です。調査を始める前に、保守者が範囲を承認して記録します。この下書きは、保守者の依頼で Claude Code が書き、保守者が書かれたとおりに承認しました。調査は、「調査の進め方」のとおり、専用のセッションでだけ始めます。

Claude Code は、この下書きを書くあいだ、Xezim と xezim-core のソースファイルを 1 つも開いていません。読んだのは、次のものだけです。
- 2 つのリポジトリについての GitHub の記録（ライセンス、コミット、タグ）
- ファイルの一覧（パスと大きさ）
- README と LICENSE のファイル
- Cargo のマニフェスト

下のファイルは名前と大きさだけで選んだので、名前が中身を表していないことがあります。

## 目的

調査は、[P15 計画](p15-fewer-events-plan.ja.md#xezim-のソースの調査2026-12-14-に承認) の問いに答えます。

1. 4 値の意味を保ちながら、どの条件で 2 値の演算を使えるか。
2. X や Z が現れるとき、何を省けるか。
3. クロックのファンアウトで、何を省けるか。
4. ノンブロッキング代入で、何を省けるか。

調査が渡すのは、設計メモ `docs/notes/p15-xezim-research.md` とその日本語版の 1 つだけです。
- **中身：** 原理、それが成り立つ条件、時間と空間の費用、当てはまらない例、kirimasim で確かめられる仮説、出典。
- **出典の示し方：** リポジトリ、コミット、パスで示します。
- **含めないもの：** コード、ソースを行ごとになぞる疑似コード、Xezim のテストや期待値。

## リポジトリとコミット

| リポジトリ | コミット | これを選ぶ理由 | 確かめたライセンス |
| --- | --- | --- | --- |
| [aionhw/xezim](https://github.com/aionhw/xezim) | [`d79a26a4fd0f`](https://github.com/aionhw/xezim/commit/d79a26a4fd0fb48aadbe785d97dae6566129713f)、2026-12-11、版 0.11.7（開発版） | [BENCHMARKS](../BENCHMARKS.ja.md#p7-ibex-2026-12-12) が 2026-12-12 に測った版で、読むコードと測ったコードが一致します | `LICENSE`：Apache License 2.0。README：「Apache License 2.0」。`Cargo.toml`：`MIT OR Apache-2.0`。GitHub の記録：Apache-2.0 |
| [aionhw/xezim-core](https://github.com/aionhw/xezim-core) | [`204702267b3a`](https://github.com/aionhw/xezim-core/commit/204702267b3a303e0f1a765e3a909ace39c3e7e6)、2026-12-08 | `d79a26a4` の `Cargo.toml` が固定している版です。値の型があります | `LICENSE`：Apache License 2.0。`Cargo.toml`：`MIT OR Apache-2.0`。GitHub の記録：Apache-2.0 |

マニフェストの `license` 欄は、LICENSE のファイルにはない MIT も選べるとしています。どちらに読んでも Apache-2.0 が当てはまります。調査ではコードを写さないので、どちらのライセンスからも義務は生じません。

ほかの選択肢は、次の 2 つです。どちらも BENCHMARKS の測定とは一致しません。
- タグ `0.11.7`（[`76251c0944e7`](https://github.com/aionhw/xezim/commit/76251c0944e7)、2026-11-22）
- 調査を始める日の `main`

## 範囲に入るファイル

範囲は 30 ファイル、3,107 KiB で、2 つのリポジトリの `src` の約 13% です。

| 群 | リポジトリ | ファイル | KiB |
| --- | --- | --- | ---: |
| A. 値 | xezim-core | `src/value.rs`、`src/bits2.rs`、`src/packed_value.rs` | 380 |
| B. 2 値の経路 | xezim | `src/compiler/bytecode/two_state.rs`、`src/compiler/simulator/two_state.rs`、`src/compiler/simulator/ts_x.rs`、`src/compiler/bytecode/widths.rs`、`src/compiler/simulator/word_ops.rs` | 673 |
| C. スケジューリング、エッジ、ファンアウト | xezim | `src/compiler/simulator/` の `event_loop.rs`、`scheduler_state.rs`、`sensitivity.rs`、`edges.rs`、`event_bits.rs`、`event_stamps.rs`、`event_waiters.rs`、`settling.rs`、`comb_network.rs`、`comb_compilation.rs`、`isolated_gates.rs`、`write_tracking.rs`、`processes/event_runs.rs`、`processes/scheduled.rs` | 1,358 |
| D. ノンブロッキング代入 | xezim | `src/compiler/simulator/signal_commits.rs`、`src/compiler/simulator/processes/intra_timing.rs`、`src/intra_delay.rs` | 192 |
| E. バイトコードの振り分け | xezim | `src/compiler/bytecode.rs`、`src/compiler/dispatch.rs`、`src/compiler/bytecode/instructions.rs`、`src/compiler/simulator/bytecode_runtime.rs`、`src/compiler/simulator/processes/process_bytecode.rs` | 503 |

文書はコードではなく、これまでの規則でも考え方の出典として使えます。
- xezim：`README.md`、`NOTES.md`、`AGENTS.md`、`CONTRIBUTING.md`、`docs/*.md`
- xezim-core：`AGENTS.md`

## 範囲に入らないもの

- **試験と例：** `tests/`、`examples/`、`bench/`、`reports/`、`simtest/`、`scripts/`、名前が `_tests.rs` で終わるファイルすべて、`src/compiler/bytecode/tests.rs`。
- **第三者のコード：**
  - Cargo のマニフェストが挙げる crate
  - `include/`（規格の C ヘッダ）
  - `dpi/`
  - `contrib/`
  - xezim-core の `xezim-parser/`（パッケージ名が `sv-parser` のパーサ。由来は未確認）
- **問いから外れるもの：**
  - JIT と事前コンパイルの経路（`jit.rs`、`ts_jit.rs`、`jit_runtime.rs`、`aot.rs`。測定は JIT なしでした）
  - パーサとエラボレーション
  - ランダム化と制約
  - クラス
  - VPI と DPI
  - カバレッジとアサーション
  - UVM
  - ファイル入出力と波形
- **そのほかのファイルすべて：** 調査は止まって尋ねます。保守者が、下の「範囲の変更」に日付の付いた 1 行を書いて、ファイルを足します。

## 読む前のライセンスの確認

調査のセッションは、どのファイルを読むよりも前に、30 ファイルに下の確認を流し、出力をこのノートに記録します。この確認が出すのは、各ファイルの先頭 30 行のうち、ライセンスか著作権を述べる行だけです。ヘッダが別のライセンスや別の権利者を挙げるファイルは、範囲から外して報告します。

```sh
for f in $FILES; do
  head -n 30 "$f" | grep -n -i -E 'spdx|licen|copyright' | sed "s|^|$f: |"
done
```

実装するセッションをファイルから遠ざけておくため、Claude Code は、下書きを書くあいだにこの確認を流していません。

## 調査の進め方

- **専用のセッション：** 調査は、専用のセッションで行います。そのセッションは、どの kirimasim のチェックアウトの外にあるディレクトリで始め、2 つのリポジトリを上のコミットで clone して使います。こうすれば、その会話と自動のメモリは、実装するセッションと共有されません。
- **書くもの：** kirimasim には、設計メモのほかは何も書きません。Xezim のコードは、メモにも、メモリにも、コミットのメッセージにも、issue にも書きません。
- **レビュー：** 保守者がメモをレビューし、自分で commit するか、commit させます。そのあと、人がメモから kirimasim 独自の仕様を承認します（3 段目）。
- **実装するセッション：** P15 を実装するセッションは、その clone も調査の作業領域も開きません（4 段目）。

## 保守者に決めていただくこと（2026-12-14 に回答）

1. **コミット：**
   - `d79a26a4` と xezim-core `20470226`（推奨。BENCHMARKS が測った版です）
   - タグ `0.11.7`
   - 調査を始める日の `main`
2. **ファイル：**
   - 上の 30 ファイル（推奨）
   - ディレクトリごと（`src/compiler/simulator/`、`src/compiler/bytecode/`、パーサを除く xezim-core の `src/`）
   - もっと少ないファイル
3. **調査する者：**
   - kirimasim のチェックアウトの外で始める、別の Claude Code のセッション（推奨）
   - Codex
   - ほかのツール
4. **ライセンスの確認：** 読む前に、上のとおりに行う（推奨）。

## 範囲の変更

まだありません。

## 承認

保守者が 2026-12-14 に、推奨のとおりに承認しました。1 はコミット `d79a26a4` と xezim-core `20470226`、2 は上の 30 ファイル、3 は kirimasim のチェックアウトの外で始める別の Claude Code のセッション、4 は読む前のライセンスの確認です。
