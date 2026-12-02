# P5.1 提案：書式指定のないクラスのハンドル

[English](p5-display-handles-proposal.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

日付：2026-12-02。基準 `503a78a9`。状態：**2026-12-02 に承認**。その日の保守者の一括承認（「おまかせ」）により、下の推奨どおりに承認しました。「仕様の変更」に書いたとおり SYSTEM_TASKS 3.9 を改訂します。

## なぜ

`uvm_pool#(KEY, T)::do_print` は、書式指定なしで `$swrite(v, pool[key])` と要素を書きます。オブジェクトのプールではそれはクラスのハンドルで、kirimasim は「display of a value of this type」と報告します。1800-2023 21.2.1 は、整数と実数の値の既定の書式だけを決めています。

## 規則

SYSTEM_TASKS 3.9 のための kirimasim の規則：どの書式指定も取らないクラスのハンドルは、`$display`、`$write`、`$swrite`、`$sformat` とそのファイルの形で、`%p` が書くとおり `<クラス名>@<番号>` か `null` と書きます。クラスのハンドルに `%p` 以外の指定をしたものは、報告したままです。

## 実装する場所

`front` だけ：表示のタスクの引数の下ろし（`lower_system.cpp`）が、そのような引数を `%p` の書式で書式化し、文字列を渡します。

## 仕様の変更

SYSTEM_TASKS 3.9 に次を足します。「どの書式指定も取らないクラスのハンドルは、`%p` が書くとおりに書く（この文書の規則、2026-12-02 承認）。」

## テスト

`tools/gen_display_handle_matrix.py` は、設計を `tests/cli/display_handle/` に書き（パッケージのクラスのハンドル、基底のハンドルを通した派生のオブジェクト、null）×（`$display`、`$write`、`$swrite`、`%p` との混在）、形が kirimasim のものなので `tests/cli/run_display_handle_tests.py` が確かめます。ミュータント：代わりに整数の値として渡すハンドル。

## 推奨

書いたとおりに実装します。
