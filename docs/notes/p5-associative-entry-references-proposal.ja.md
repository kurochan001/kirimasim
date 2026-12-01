# P5.1 提案：連想配列のエントリへの参照

[English](p5-associative-entry-references-proposal.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

日付：2026-12-02。基準 `1b8ab156`。状態：**2026-12-02 に承認**。その日の保守者の一括承認（「おまかせ」）により、下の推奨どおりに承認しました。[連想配列の提案](p5-associative-arrays-proposal.ja.md)の第 3 段の最初の部分で、要素がそれ自体コンテナであるエントリと、参照で渡すエントリを扱います。「仕様の変更」に書いたとおり SIR_SPEC と RUNTIME_ABI を改訂します。

## なぜ

第 1 段と第 2 段の後、UVM の段階 0 のテストの最初の診断は入れ子の連想配列 `uvm_policy::recursion_state_e m_recur_states[uvm_object][uvm_recursion_policy_enum]`（`uvm_printer.svh:150`）で、22 の診断のうち 5 つは、要素が連想配列である連想配列です（`uvm_printer`、`uvm_recorder`、`uvm_copier`、`uvm_comparer`、`uvm_component`）。代表の組はキューの連想配列（`uvm_resource_pool` の `table_q_t rtab[string]`）も使います。`aa[k1][k2] = v` や `aa[k].push_back(x)` は、エントリ `aa[k1]` が持つコンテナを変えるので、そのエントリへの参照が要りますが、kirimasim はそれを作りません（「reference to an associative array element」）。

## 規則

1. **コンテナの要素。** 連想配列の要素は、すでに対応している種類の動的配列、キュー、連想配列でもかまいません。存在しないエントリの読み出しは、7.8.6 の警告を出して空のコンテナを返します。
2. **参照による割り当て（7.8.7）。** 存在しないエントリは、選択を通した代入の対象（`aa[k1][k2] = v`）、コンテナを変えるメソッドの受け手（`aa[k].push_back(x)`、`aa[k].delete()`）、`ref` の引数の実引数になったとき、要素の既定値で作られます。X か Z を含むキーは何も作らず、7.8.6 の警告を出し、それを通した書き込みは無視されます。
3. **範囲外。** アンパック構造体の要素、エントリへの読み書きの演算子（`aa[k]++`、`aa[k] += v`）、連想配列全体を `ref` の引数に渡すことは、未対応のままです。

## 実装する場所

- `sir`：`%r:ref<...> = assoc.cell !T, <receiver ref>, <key parts>...` は、このキーのエントリの要素への参照を与え、エントリがなければ先に作ります。結果の型は、同じ要素型についての `container.cell` と同じです。検証器は、行、受け手、キーの部分、結果の型を確かめます。
- `front`：`Lowerer::referencePlace` は、今「reference to an associative array element」を報告している連想配列の要素について `assoc.cell` を作ります。`Lowerer::associativeType` はコンテナの要素を受け付けます。`Lowerer::refOf` は、連想配列の要素を `ref` の実引数として拒否しなくなります。
- `kernel`：エントリのセルは、キーの語の後に要素の語を持ちます。セル参照はそのセルの中の語を名指せます。`Heap::storeNested` に語を取る形を足し、既存の形は 1 語の決まりを保ちます。
- `vm`：ヒープ参照は、対象が始まる語を持ちます（参照の 2 語目のビット 33〜59。既存の参照はすべて 0）。ヒープ参照を読む 4 か所（`receiverType`、`readReceiver`、`storeReceiver`、要素の参照を通した読み書き）がそれを足します。`assoc.cell` は `Heap::locateKey` を使い、エントリがなければ要素の既定値で挿入して、参照を返します。
- `codegen`、回収器：何もしません。ヒープ参照は、どの語を名指していても、そのセルの根として公開されます。

## 仕様の変更

- SIR_SPEC 5.8：コンテナの要素と `assoc.cell`。`assoc.cell` は 1 節の決まりで形式 1 に加えます。
- RUNTIME_ABI 6：セル参照はセルの中の語を名指せること。語を取る `Heap::storeNested`。

## テスト

生成したマトリクス（`tools/gen_associative_entry_matrix.py`）を `tests/suite/` に置きます。要素のコンテナ（連想配列、キュー、動的配列）× 外側のキー（整数、文字列、クラス）× 操作（エントリを通した要素の書き込み、変える各メソッド、内側と外側のエントリの `delete`、存在しないエントリの読み出し、両方の段の `foreach`）× 置き場所（モジュールの変数、クラスのプロパティ）。整数の要素のエントリ（存在するものと、しないもの）への `ref` の引数（7.8.7）。ミュータント：要素でなくキーの語を名指す `assoc.cell` と、存在しないエントリを挿入しないもの。

## 推奨

書いたとおりに実装します。アンパック構造体の要素と読み書きの演算子は、アンパック構造体のコンテナ一般と一緒に扱います。
