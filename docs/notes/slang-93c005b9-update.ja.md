# slang の固定版更新（93c005b9）

[English](slang-93c005b9-update.md) · 2026-12-18

[前回の基準](slang-ee345d42-update.ja.md)から[上流の 15 コミット](https://github.com/MikePopoloski/slang/compare/ee345d42...93c005b9)を取り込み、2026-12-17 の master を基準にしました。フォークのタグ [`kirimasim-93c005b9-1`](https://github.com/kurochan001/slang/tree/kirimasim-93c005b9-1) は [`e621df33`](https://github.com/kurochan001/slang/commit/e621df3315a6c557a06143b27f3cbbe460ac1e15) を指します。MIT ライセンスと依存ライブラリに変更はありません。

## 残したパッチ

[台帳](slang-patches.ja.md)に全 49 コミットを記載しています。46 件は上流への報告を保留中で、4 番と 48 番は上流が変更を見送った後も独自に維持しています。今回、丸ごと削除したパッチはありません。

[slang #2233](https://github.com/MikePopoloski/slang/issues/2233) の修正 [e078fb6d](https://github.com/MikePopoloski/slang/commit/e078fb6db3c553ca301bc384562144911fa6f16c) で、上流は `get().value` のような参照やインターフェース配列に対応しました。1～48 番だけを適用して [kirimasim #131 のテスト](../../tools/gen_interface_expression_select_matrix.py)を実行すると、103 件中 33 件が通りました。残る 70 件では、`get().cb.sig` の途中にあるクロッキングブロックを式として扱い、エラーになりました。

49 番は、途中のクロッキングブロックを元のハンドルからたどる処理に絞りました。期待値を変更せず 103 件すべてが通りました。slang の単体テストでは、配列の添字不足、modport から見えないメンバー、クロッキングブロックそのものを値として使う場合のエラーも確認しました。

## 互換モードを複数指定した場合

上流の [fb9cebc5](https://github.com/MikePopoloski/slang/commit/fb9cebc5af9f926da4447201b7be1a7722dc7be2) は、引数ファイル内の列挙型オプションで最初の指定を優先します。kirimasim では [CLI 2.1](../spec/CLI.ja.md) に従い、`--compat` だけは各指定を順に受け取り、最後の値を使います。引数ファイルの読み込みと各モードの設定は引き続き slang が行います。

## 診断の既定値

[互換モードの一覧](../measurements/2026-12-18/compatibility-93c005b9-profiles.json)にフォークの設定を反映しました。次の診断の扱いは `kirimasim parse` で確認しました。

| オプション | `default` | `vcs` | `all` |
| --- | --- | --- | --- |
| `-Wiface-method-default-not-const` | エラー | エラー | 警告 |
| `-Wnonstandard-empty-assoc-pattern` | エラー | 警告 | 警告 |
