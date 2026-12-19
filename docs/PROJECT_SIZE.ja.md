# プロジェクトの規模

[English](PROJECT_SIZE.md) · 英語版が正本です。

0.6.2 公開後の `main`（[`8ebbc67a0c9c`](https://github.com/kurochan001/kirimasim/commit/8ebbc67a0c9c643bf54588230717e8ad420d93ad)）を 2026-12-17 に集計しました。[前回の 0.3.0 の記録](https://github.com/kurochan001/kirimasim/blob/8ebbc67a0c9c/docs/PROJECT_SIZE.ja.md)

## ライブラリごとの C++ のソース

[ライブラリの依存規則](../CLAUDE.ja.md#ライブラリの依存の規則)の区分を使います。`src/` 直下の
共用ヘッダーは別に数えます。行数は `wc -l` と同じく改行を数え、空行を除く列では空白だけの行も除きます。

| ライブラリ | ファイル | 行数 | 空行を除く行数 |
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
| 共用ヘッダー（`src/` 直下） | 2 | 87 | 80 |
| **合計** | **395** | **124,834** | **119,635** |

## テスト・道具・文書

| 種類 | ファイル | 行数 |
| --- | ---: | ---: |
| 単体テスト（C++、`tests/unit/`） | 132 | 62,080 |
| スイート（`tests/suite/**/*.sv`） | 21,643 | 1,218,024 |
| スイートの期待出力 | 20,865 | 170,466 |
| テストスクリプト（Python、`tests/`） | 171 | 28,597 |
| ツール（Python、`tools/`） | 472 | 109,771 |
| 英語文書（`docs/`） | 374 | 58,180 |
| 日本語文書（`docs/`） | 366 | 51,096 |
| 仕様書、日英（`docs/spec/`） | 36 | 15,513 |

テストジェネレータは 419 本、Git の追跡ファイルは 46,380 件です。履歴は 2,858 コミットで、最初は 2026-10-14 です。

## このコミットでの状態

この測定は [P7 完了](notes/p7-exit.ja.md)前の記録です。dev の CTest 23,991 件と Release の 23,992 件はすべて合格しました。[検証結果](VALIDATION.ja.md#p7-checks)・[SPI の測定](BENCHMARKS.ja.md#p7-g6)

## 数えないもの

Git が追跡していないファイル、ビルド時に取得する依存のソース、ビルド出力を除きます。
[第三者の著作権表示](../THIRD_PARTY_NOTICES.ja.md)

## 数え直し方

現在の版は未コミットの変更がない状態で次のように集計します。

```sh
python3 tools/project_size.py
```

表を再現するには更新後の集計ツールを記録時の版に対して使います。当時のツールは `solver_adapter`、`embed`、`introspect` を認識できません。リポジトリ直下で、未使用の作業ツリーのパスを選んで実行します。

```sh
git worktree add --detach ../kirimasim-size-8ebbc67a 8ebbc67a0c9c
(cd ../kirimasim-size-8ebbc67a/tools && python3 -) < tools/project_size.py
git worktree remove ../kirimasim-size-8ebbc67a
```
