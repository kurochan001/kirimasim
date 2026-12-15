# slang のパッチ

[English](slang-patches.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

2026-12-02 に承認した規則（[提案](slang-fork-proposal.ja.md)、CLAUDE.md「slang へのパッチ」）のもとで、上流を待つ間、固定した slang に当てるパッチの一覧です。ピンを更新するたびに、この台帳も最新にします。

**現在（2026-12-16）**　上流の基準 `ee345d4253afc7ffa4e3be0b84169d5af0c17780`（2026-12-14 の master）に修正 17 件を加えたものです。どの報告も保守者が保留しています（CLAUDE.md「Patches to slang」、2026-12-15 に改訂）。タグは [`kirimasim-ee345d42-3`](https://github.com/kurochan001/slang/releases/tag/kirimasim-ee345d42-3) です。変わった点は[更新の記録](slang-ee345d42-update.ja.md)にあります。

2026-12-03 の上流コミット `54666003` はこの固定版に入っており、別プロセスがタスクを経由して `always_comb`、`always_latch`、`always_ff` の変数に書き込む場合も診断します（SCHEDULER_SPEC.md 6.4）。`--compat=all` では解析のみを許容し、実行または SIR 出力ではドライバの衝突を診断します。 [slang 54666003](https://github.com/MikePopoloski/slang/commit/54666003e0fb2adb8ff65fa34798ba62a3ba6dee)

## ピンに入っているパッチ

| # | フォークのコミット | 根拠（規格の節かクラッシュ） | kirimasim の issue とテスト | 上流の issue とプルリクエスト | 入れた日 | 状態 | 期限（90 日） |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | [`08aff25c`](https://github.com/kurochan001/slang/commit/08aff25c63b943a87f2754f5893b203549c68019) | §21.3.4.3。`$fscanf` と `$sscanf` の余分な引数は無視されるので、診断しない。 | [#244](https://github.com/kurochan001/kirimasim/issues/244) · [`scan_excess_arguments`](../../tools/gen_scan_excess_arguments_matrix.py) | 保留（2026-12-15） | 2026-12-15 | 報告を保留中 | 報告から 90 日 |
| 2 | [`a8e5b1ff`](https://github.com/kurochan001/slang/commit/a8e5b1ffc71200917025791e9a4d8c2ef027d166) | §12.7.3。ループ変数を一つも名指さない `foreach` は、実行時と同じく、定数評価でも一度も回らない。 | [#126](https://github.com/kurochan001/kirimasim/issues/126) · [`foreach_no_loop_variable`](../../tools/gen_foreach_no_loop_variable_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 3 | [`1adfea82`](https://github.com/kurochan001/slang/commit/1adfea82d9d3a482d6e3b660bdbd122e5bdb1a6b) | §7.12。配列メソッドの反復子の引数を省いて、添字の引数を書ける。 | [#175](https://github.com/kurochan001/kirimasim/issues/175) · [`array_method_index_argument`](../../tools/gen_array_method_index_argument_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 4 | [`e38052fc`](https://github.com/kurochan001/slang/commit/e38052fcd702b37f44d450c09c0a0d34fd14c4ff) | §7.9.8。`first`、`last`、`next`、`prev` の引数は、添字の型と大きさの異なる整数型の変数でもよい。 | [#245](https://github.com/kurochan001/kirimasim/issues/245) · [`assoc_traversal_argument_width`](../../tools/gen_assoc_traversal_argument_width_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 5 | [`2f762886`](https://github.com/kurochan001/slang/commit/2f7628863a5c82aa30461d241732cc4dec03eec0) | §20.7。定数の次元が範囲外の配列の問い合わせは、エラーではなく `'x` を返す。 | [#75](https://github.com/kurochan001/kirimasim/issues/75) · [`array_query_dimension_range`](../../tools/gen_array_query_dimension_range_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 6 | [`a1b88593`](https://github.com/kurochan001/slang/commit/a1b8859357b524b2fc02e96a3d1d01b87acc4482) | §33.4.1（A.1.5）。`use` 節は名前付きのパラメータ割り当てを `#( )` なしで書ける。 | [#174](https://github.com/kurochan001/kirimasim/issues/174) · [`config_use_named_parameters`](../../tools/gen_config_use_named_parameters_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 7 | [`d71ab250`](https://github.com/kurochan001/slang/commit/d71ab250a89d9ff0d0442eea4e96862292af60b8) | §33.4.3。`use #()` は、`defparam` が設定するものも含めて、すべてのパラメータを既定値に戻す。 | [#188](https://github.com/kurochan001/kirimasim/issues/188) · [`config_reset_defparam`](../../tools/gen_config_reset_defparam_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 8 | [`890b675d`](https://github.com/kurochan001/slang/commit/890b675d8ee19109525fdb52bca456d7cfb6e737) | §25.7。modport を通した呼び出しは、modport のプロトタイプの既定の引数を使う。 | [#120](https://github.com/kurochan001/kirimasim/issues/120) · [`modport_prototype_default`](../../tools/gen_modport_prototype_default_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 9 | [`a32e6995`](https://github.com/kurochan001/slang/commit/a32e6995eabdfa507711c59e16471f1a4ba6ce65) | §10.11、A.8.5。別名のメンバーは代入パターンを含むネットの左辺値で、捨てない。 | [#206](https://github.com/kurochan001/kirimasim/issues/206) · [`alias_pattern`](../../tools/gen_alias_pattern_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 10 | [`8826cdf3`](https://github.com/kurochan001/slang/commit/8826cdf315e311cbf203003746edf4cb5cca4fe4) | §§6.22.6、28.8。スイッチは、一致する nettype とその別名のネットをつなげる。 | [#173](https://github.com/kurochan001/kirimasim/issues/173) · [`switch_nettype_alias`](../../tools/gen_switch_nettype_alias_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 11 | [`f905ac4c`](https://github.com/kurochan001/slang/commit/f905ac4ccc9d8b910ebcecdd06c8f2c99d82bb01) | §19.4.1。派生 covergroup の cross は、基底の同じ名前の cross に置き換わる。 | [#95](https://github.com/kurochan001/kirimasim/issues/95) · [`covergroup_cross_override`](../../tools/gen_covergroup_cross_override_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 12 | [`0d1bb3a4`](https://github.com/kurochan001/slang/commit/0d1bb3a40713bd8a09a3440f3b8caae1b62e03a5) | §13.4.3。定数関数呼び出しでも、通常のシミュレーションと同じく、static の変数を初期化式の値から始める。 | [#68](https://github.com/kurochan001/kirimasim/issues/68) · [`constant_call_static_initializer`](../../tools/gen_constant_call_static_initializer_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 13 | [`38138b3d`](https://github.com/kurochan001/slang/commit/38138b3d5cc89dcaa95a3f44c3b10ea4a82b0b01) | §20.6.1。エラボレーション時の `$typename` の式が動的なオブジェクトの要素を参照するのはエラー。 | [#171](https://github.com/kurochan001/kirimasim/issues/171) · [`typename_dynamic_element`](../../tools/gen_typename_dynamic_element_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 14 | [`80ee02f8`](https://github.com/kurochan001/slang/commit/80ee02f88b8d5bd42aeac474b993049c8cd56e3c) | §8.15。`super` を通して読む基底クラスの値パラメータは定数式ではない。 | [#176](https://github.com/kurochan001/kirimasim/issues/176), [#121](https://github.com/kurochan001/kirimasim/issues/121) · [`super_parameter_constant`](../../tools/gen_super_parameter_constant_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 15 | [`f9804c13`](https://github.com/kurochan001/slang/commit/f9804c132adf801ff95b74b758eb25cc9eba6807) | §11.4.14.1, 11.4.14.3。null のハンドルはビットを足さないので、ストリームの中のクラスハンドルが足す（取る）ビット数は実行時にしか決まらない。 | [#222](https://github.com/kurochan001/kirimasim/issues/222) · [`stream_null_handle`](../../tools/gen_stream_null_handle_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 16 | [`a252e18d`](https://github.com/kurochan001/slang/commit/a252e18d03967803cc7ccd39593c0248108db324) | §11.4.14.1。メンバーが自身の型に戻るクラスもストリームのオペランドになる。未定義なのは循環するオブジェクトの階層だけ。 | [#177](https://github.com/kurochan001/kirimasim/issues/177) · [`stream_recursive_class`](../../tools/gen_stream_recursive_class_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |
| 17 | [`6bc32948`](https://github.com/kurochan001/slang/commit/6bc32948d8bbb479f559c4467ff33168ef499af2) | §3.12.1。ファイルの終わりで宣言が閉じていなければ、コンパイル単位は後のファイルへ続く。 | [#124](https://github.com/kurochan001/kirimasim/issues/124) · [`unit_across_files`](../../tools/gen_unit_across_files_matrix.py) | 保留（2026-12-16） | 2026-12-16 | 報告を保留中 | 報告から 90 日 |

## 断られた後、または期限を過ぎて残すパッチ

最大 5 件で、どれも保守者の判断によります。規格の読み方が違う場合は、両方の読み方を書きます。現在 5 件中 0 件です。

| # | フォークのコミット | 残す理由 | 決めた日 |
| --- | --- | --- | --- |
| — | なし | | |

## 外したパッチ

| # | 上流での結果 | 外したピンの更新 |
| --- | --- | --- |
| 1 | [`1340a98f`](https://github.com/kurochan001/slang/commit/1340a98f4ff8bf99fbde96724772d7c2caace103)（#185。§§6.22.1、8.25.1）：上流は [slang #2175](https://github.com/MikePopoloski/slang/issues/2175) を別の方法で [`3b19131c`](https://github.com/MikePopoloski/slang/commit/3b19131c7) により直し、2026-12-05 に閉じた。[`matching_specialization`](../../tools/gen_matching_specialization_matrix.py) の行列は上流で通る | [`ee345d42`](slang-ee345d42-update.ja.md)、2026-12-15 |
