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

## タグ kirimasim-93c005b9-2（2026-12-19）

基準は `93c005b9` のままです。slang の規則を直すパッチを 2 件加え、固定するコミットを [`5b6a6baf`](https://github.com/kurochan001/slang/commit/5b6a6bafb4a6b158957ffd7728835980ce68100e)、タグ [`kirimasim-93c005b9-2`](https://github.com/kurochan001/slang/tree/kirimasim-93c005b9-2) にしました。

- **パッチ 50**（[#286](https://github.com/kurochan001/kirimasim/issues/286)）：10.6.1 と 10.6.2 では、`assign`、`deassign`、`force`、`release` は singular な変数を対象にでき、変数のビットや部分の選択は対象にできません。slang は選択をすべてエラーにしていました。固定長のアンパック配列の要素と、アンパック構造体のメンバーは、それぞれが 1 つの変数です（6.5）。これらを受け付けるようにしました。要素やメンバーの中のビット、動的配列・キュー・連想配列の要素、クラスのプロパティは、今もエラーです。パッチ 47 は、連続代入と手続き代入の両方がある変数の `force` を拒否します。対象が要素やメンバーのときは、そこに届く代入だけを数えます。
- **パッチ 51**（[#287](https://github.com/kurochan001/kirimasim/issues/287)）：11.4.6 の最後の段落では、クラスのハンドル、インターフェースクラスのハンドル、chandle、`null` に対する `==?` と `!=?` は、`==` と `!=` と同じです。整数の被演算子だけを挙げる表 11-1 は一般の規則です。event、カバーグループ、仮想インターフェース、文字列、実数、アンパック配列は、今もエラーです。

2 件を加えた slang のテストはすべて通りました（`ctest` 20 件中 20 件、単体テスト 3,168 ケース、macOS arm64）。パッチがないと、[`force_element`](../../tools/gen_force_element_matrix.py) の正しい設計 74 件と、[`wildcard_handle`](../../tools/gen_wildcard_handle_matrix.py) の正しい設計 43 件が失敗します。違法な設計 44 件は、どちらでも通ります。

kirimasim-tests の `c4e6f66d7`（数える対象 22,862 本、macOS arm64）では、0.7.0 が 19,698 本、新しい pin が 19,700 本に合格します。変わったのは 2 本で、どちらも失敗から合格になりました：`ch11/test_equality_class_interface_chandle_handles`（#287）と `ch38/test_vpi_force_release_fixed_memory_word_keeps_other_words_independent`（#286）です。

## タグ kirimasim-93c005b9-3（2026-12-19）

基準は `93c005b9` のままです。P16 M2 とともに `let`（11.12）のパッチを 3 件加え、固定するコミットを [`c8486122`](https://github.com/kurochan001/slang/commit/c8486122aee7f421e72ccea39709f7ed3bf9851d)、タグ [`kirimasim-93c005b9-3`](https://github.com/kurochan001/slang/tree/kirimasim-93c005b9-3) にしました。

- **パッチ 52**（[#292](https://github.com/kurochan001/kirimasim/issues/292)）：仮引数 `y` を持つ `let` の本体に `dbl(inc(y))` と書くと、実引数 `y` は 2 つの呼び出しを通ります。slang は仮引数を 1 つ前の呼び出しまでしか探さず、見つからないと診断なしで式を無効にしていました。宣言まで順にたどるようにしました。シーケンスとプロパティでも同じです。
- **パッチ 53**（[#293](https://github.com/kurochan001/kirimasim/issues/293)）：static でないクラスのメソッドの中の `let` は、クラスのプロパティと `this` を参照できます。slang は `let` のスコープで探すのをやめ、どちらもエラーにしていました。static なメソッドの中では、今もエラーです（8.10）。
- **パッチ 54**（[#294](https://github.com/kurochan001/kirimasim/issues/294)）：`let` の型付き仮引数の型は、`event` か、16.6 が許す型に限ります。slang は chandle とクラスのハンドルを受け付けていました。検査はパッチ 36 と同じものなので、slang が受け付ける範囲は狭くなります。

3 件を加えた slang の単体テストはすべて通りました（3,171 ケース、macOS arm64）。

## タグ kirimasim-93c005b9-4（2026-12-20）

基準は `93c005b9` のままです。上限のあるキューのパッチを 2 件加え（[#305](https://github.com/kurochan001/kirimasim/issues/305)）、固定するコミットを [`79e5421f`](https://github.com/kurochan001/slang/commit/79e5421f633587424fb6ffbb8ed55e30e28613a0)、タグ [`kirimasim-93c005b9-4`](https://github.com/kurochan001/slang/tree/kirimasim-93c005b9-4) にしました。

- **パッチ 55：** 上限だけが違うキューの型は等価なので（6.22.2）、slang はその間に変換を入れていませんでした。このため、定数式と定数関数では、`b_t'(P)`、引数、戻り値、代入のどれでも、`b_t` の上限を超える要素が残りました。上限のない変数が代入元の上限を引き継ぎ、後から加えた要素を失うこともありました。上限が違うときは変換を入れ、変換が自分の型の上限を適用するようにしました。ほかの配列の中のキューでも同じです。
- **パッチ 56：** `u_t'(b_t'(q))` では、slang が内側のキャストの型を外側の型に書き換えて外側を省いていたため、`b_t` の上限が失われていました。2 つの型が一致するときだけ、そうするようにしました。

上限の違うキューの間の代入では、構文木の変換が 1 つ増えます。変数が自分の上限を適用するので、フロントエンドはこの変換を素通しにします。kirimasim 自身のテストの SIR は、1 本で一時配列 2 個の順序が入れ替わるほかは、変わりません。

2 件を加えた slang の単体テストはすべて通りました（3,172 ケース、macOS arm64）。パッチがないと、[行列](../../tools/gen_bounded_cast_matrix.py)の `bounded_cast_constant` と `bounded_cast_twice` が失敗します。kirimasim-tests の `dd3aacc44` では、結果は変わりません。

## タグ kirimasim-93c005b9-5（2026-12-22）

上流の基準は `93c005b9` のままです。[修正 57 と 58](slang-patches.ja.md) を加え、固定版を [`56f69139`](https://github.com/kurochan001/slang/commit/56f69139b47d1f5de7c266ef33d608c260361f57) に更新しました。両件とも上流への報告は保留中です。

- [#336](https://github.com/kurochan001/kirimasim/issues/336) では、定数関数の後置演算が 1 ビットの幅を超えました。変数全体と選択した部分の両方で、更新前の値と更新後の格納幅を検査します。
- [#337](https://github.com/kurochan001/kirimasim/issues/337) では、シーケンスとプロパティの型付き仮引数に渡す和が上位の桁を失いました。仮引数の幅が和に伝わり、外側の比較の幅が伝わらないことを検査します。

## タグ kirimasim-93c005b9-6（2026-12-24）

上流の基準は `93c005b9` のままです。[修正 59 と 60](slang-patches.ja.md) を加え、固定版を [`fb7324e7`](https://github.com/kurochan001/slang/commit/fb7324e76b723cfc815ef46615f2281f342e1fe6) に更新しました。両件とも上流への報告は保留中です。

- [#352](https://github.com/kurochan001/kirimasim/issues/352) では、複数の信号をまとめた `inout` ポートが、幅の狭い接続とインスタンス配列で違うビットにつながりました。同じ修正で `input` と `output` のポートも正しいビットを受け取り、フロントエンドが実行できるようになりました（[提案](multi-signal-ports-proposal.ja.md)）。
- [#353](https://github.com/kurochan001/kirimasim/issues/353) では、定数関数で packed の tagged union をパターンと照合すると、内部エラーで停止しました。
- 2 件を加えた slang の単体テストはすべて通りました（3,174 ケース、macOS arm64）。うち 2 つは新しいテストです。既存のテスト 1 つには警告を 1 件加えました。複数の信号をまとめたポートの接続にも、普通のポートと同じ幅の警告が出るようになったためです。

## タグ kirimasim-93c005b9-7（2026-12-24）

上流の基準は `93c005b9` のままです。[修正 61 と 62](slang-patches.ja.md) を加え、固定版を [`7be3e515`](https://github.com/kurochan001/slang/commit/7be3e51508ad7046dea054c790005a9d4c1e3021) に更新しました。両件とも上流への報告は保留中です。修正 61 により、slang の単体試験の期待値が 1 つ変わります。「Clock resolution tests 15」の中で、コメントが不正と書いているプロパティを、報告するようになりました。この変更を加えて、slang の単体試験は 2 件の修正で通ります（3,176 件、macOS arm64）。うち 2 件は新しい試験です。

## タグ kirimasim-93c005b9-8（2026-12-24）

上流の基準は `93c005b9` のままです。[修正 63 から 65](slang-patches.ja.md) を加え、固定版を [`0de79fe0`](https://github.com/kurochan001/slang/commit/0de79fe02e46aab1e1197f26461aa53818959f76) に更新しました。3 件とも上流への報告は保留中です。slang の単体試験の期待値は変わりません。新しい 6 件を含む 3,182 件がすべて成功しました。

## タグ kirimasim-93c005b9-9（2026-12-25）

上流の基準は `93c005b9` のままです。[修正 66 から 69](slang-patches.ja.md) を加え、固定版を [`c20764af`](https://github.com/kurochan001/slang/commit/c20764af4ca84652769ee8de851a957e152c5de1) に更新しました。4 件とも上流への報告は保留中です。slang の単体試験の期待値は変わりません。新しい 3 件を含む 3,185 件がすべて成功しました。

## タグ kirimasim-93c005b9-10（2026-12-25）

上流の基準は `93c005b9` のままです。[修正 70](slang-patches.ja.md) を加え、固定版を [`0e3e7680`](https://github.com/kurochan001/slang/commit/0e3e7680b35046d5200467d33feecca66182903c) に更新しました。上流への報告は保留中です。slang の単体試験の期待値は変わりません。新しい 1 件を含む 3,186 件がすべて成功しました。

## タグ kirimasim-93c005b9-11（2026-12-25）

上流の基準は `93c005b9` のままです。[修正 71](slang-patches.ja.md) を加え、固定版を [`dd1a0924`](https://github.com/kurochan001/slang/commit/dd1a0924f3b595ed82b01cd6d26920b94a2396ce) に更新しました。上流への報告は保留中です。slang の単体試験の期待値は変わりません。新しい 1 件を含む 3,187 件がすべて成功しました。

## タグ kirimasim-93c005b9-12（2026-12-27）

上流の基準は `93c005b9` のままです。[修正 72 から 79](slang-patches.ja.md) を加え、固定版を [`fb260a86`](https://github.com/kurochan001/slang/commit/fb260a86c2ed4f496b68a028ddaedd6a0220b91a) に更新しました。8 件とも上流への報告は保留中です。修正 76 は、ポート参照の構文ノードに、2 つ目以降の選択を入れるメンバーを 1 つ加えます。ほかのメンバーは変わらないので、このノードを読むコードはそのままビルドできます。slang の単体試験の期待値は変わりません。新しい 14 件を含む 3,201 件がすべて成功しました。

## タグ kirimasim-93c005b9-13（2026-12-27）

上流の基準は `93c005b9` のままです。[修正 80 から 83](slang-patches.ja.md) を加え、固定版を [`cf72559c`](https://github.com/kurochan001/slang/commit/cf72559cf224aee785ad1900a3d859a46a77d6f9) に更新しました。修正 80 から 82 は、モジュールがインターフェースのために定義するメソッド（25.7）についてのものです。修正 83 は、非正規化数の実数リテラル（5.7.2）についてのものです。4 件とも上流への報告は保留中です。slang の単体試験の期待値は変わりません。新しい 4 件を含む 3,205 件がすべて成功しました。

## タグ kirimasim-93c005b9-14（2026-12-27）

上流の基準は `93c005b9` のままです。[修正 84 から 86](slang-patches.ja.md) を加え、固定版を [`03ba7172`](https://github.com/kurochan001/slang/commit/03ba71723e28c2addb445f2fe2e202a8455275a1) に更新しました。修正 84 は、シーケンスのマッチ項目の代入先（16.10）についてのものです。修正 85 と 86 は、ストリームとキャストでのオブジェクトの大きさ（11.4.14.1、11.4.14.4）についてのものです。3 件とも上流への報告は保留中です。slang の単体試験の期待値は変わりません。新しい 3 件を含む 3,208 件がすべて成功しました。

## タグ kirimasim-93c005b9-15（2026-12-28）

上流の基準は `93c005b9` のままです。[修正 87 と 88](slang-patches.ja.md) を加え、固定版を [`9ab65473`](https://github.com/kurochan001/slang/commit/9ab65473c609d8795d266ed3d085b7756dca42c5) に更新しました。どちらも、パターンが指すファイルについてのものです。修正 87 は、ワイルドカードのファイルを、どのホストでも名前の順に並べます。修正 88 は、1 つのライブラリが同じファイルを 2 度以上名指すことを認めます（33.3.1）。2 件とも上流への報告は保留中です。slang の単体試験の期待値は変わりません。新しい 2 件を含む 3,210 件がすべて成功しました。
