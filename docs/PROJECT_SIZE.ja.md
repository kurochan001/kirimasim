# プロジェクトの規模

[English](PROJECT_SIZE.md) · 英語版が正本です。

0.7.4 の直前の `main`（[`26cec9ced4f6`](https://github.com/kurochan001/kirimasim/commit/26cec9ced4f679e2b257c6f194108edd1fb705a6)）を 2026-12-26 に集計しました。[前回の 0.6.2 の後の記録](https://github.com/kurochan001/kirimasim/blob/26cec9ced4f6/docs/PROJECT_SIZE.ja.md)

## ライブラリごとの C++ のソース

[ライブラリの依存規則](../CLAUDE.ja.md#ライブラリの依存の規則)の区分を使います。`src/` 直下の
共用ヘッダーは別に数えます。行数は `wc -l` と同じく改行を数え、空行を除く列では空白だけの行も除きます。

| ライブラリ | ファイル | 行数 | 空行を除く行数 |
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
| 共用ヘッダー（`src/` 直下） | 2 | 91 | 84 |
| **合計** | **471** | **175,682** | **168,600** |

## テスト・道具・文書

| 種類 | ファイル | 行数 |
| --- | ---: | ---: |
| 単体テスト（C++、`tests/unit/`） | 147 | 70,315 |
| スイート（`tests/suite/**/*.sv`） | 26,333 | 1,571,018 |
| スイートの期待出力 | 25,099 | 263,377 |
| テストスクリプト（Python、`tests/`） | 228 | 50,331 |
| ツール（Python、`tools/`） | 566 | 150,401 |
| 英語文書（`docs/`） | 435 | 68,713 |
| 日本語文書（`docs/`） | 427 | 60,843 |
| 仕様書、日英（`docs/spec/`） | 36 | 19,928 |

テストジェネレータは 508 本、Git の追跡ファイルは 55,902 件です。履歴は 3,531 コミットで、最初は 2026-10-14 です。

## このコミットでの状態

P0 から P7、P15、P16 が完了しています（[状態](../README.ja.md#現在の状態)）。macOS で dev の 29,050 本と release の 29,051 本に全部合格しました。[テストの本数](VALIDATION_COUNTS.ja.md)

## 数えないもの

Git が追跡していないファイル、ビルド時に取得する依存のソース、ビルド出力を除きます。
[第三者の著作権表示](../THIRD_PARTY_NOTICES.ja.md)

## 数え直し方

現在の版は未コミットの変更がない状態で次のように集計します。

```sh
python3 tools/project_size.py
```

表を再現するには更新後の集計ツールを記録時の版に対して使います。その版のツールは `targets` を認識できません。リポジトリ直下で、未使用の作業ツリーのパスを選んで実行します。

```sh
git worktree add --detach ../kirimasim-size-26cec9ce 26cec9ced4f6
(cd ../kirimasim-size-26cec9ce/tools && python3 -) < tools/project_size.py
git worktree remove ../kirimasim-size-26cec9ce
```
