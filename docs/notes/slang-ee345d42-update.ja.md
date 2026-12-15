# slang の固定版を ee345d42 に更新

[English](slang-ee345d42-update.md) · 2026-12-15

固定版を、上流のリポジトリから取得する、手を加えていない上流 master の `ee345d42`（2026-12-14。`8970e0b1` から 175 コミット後）に移します。保守者は 2026-12-15 にこの更新を承認しました。フォークのパッチ 1 件（kirimasim #185、slang issue 2175 のための `1340a98f`）は外します。上流はこの issue を別の方法で `3b19131c` により直し、2026-12-05 に閉じました。`matching_specialization` 行列の 29 件の確認は上流で通ります（[台帳](slang-patches.ja.md)）。ビルドに API の変更は要りません。[上流の比較](https://github.com/MikePopoloski/slang/compare/8970e0b1e3a9a142817e62079ea3c3b22ac3def0...ee345d4253afc7ffa4e3be0b84169d5af0c17780)

同じ日のうちに、固定版をフォークの [`08aff25c`](https://github.com/kurochan001/slang/commit/08aff25c63b943a87f2754f5893b203549c68019)（タグ `kirimasim-ee345d42-1`）に移しました。上流の `ee345d42` にパッチ 1 件を載せたもので、slang が `$sscanf` と `$fscanf` の余分な引数を報告しないようにします（21.3.4.3。#244）。上流への報告は保守者が保留しており、2026-12-15 に改めた規則（CLAUDE.md「Patches to slang」）に従って、[台帳](slang-patches.ja.md)に保留と記しています。パッチを当てた slang の単体テストはすべて通り（3,105 件）、[`scan_excess_arguments`](../../tools/gen_scan_excess_arguments_matrix.py) 行列の 40 件は、パッチがあれば通り、なければ失敗します。

2026-12-16 に、固定版をフォークの [`f905ac4c`](https://github.com/kurochan001/slang/commit/f905ac4ccc9d8b910ebcecdd06c8f2c99d82bb01)（タグ `kirimasim-ee345d42-2`）に進めました。`08aff25c` の後にパッチを 10 件加えたもので、どれも規格の節を根拠とするバグの修正です。上流への報告は最初の 1 件と同じく保留しています（[台帳](slang-patches.ja.md)の 2〜11 行）。パッチを当てた slang の単体テストはすべて通ります（3,112 件）。テスト用リポジトリの 23,214 ファイルを slang だけで処理すると、結果が変わるのは 9 ファイルで、どれも拒否から受理への変化で、どれもこれらの issue のテストです。各パッチには、パッチがあれば通り、なければ失敗する場合を含む行列があります。kirimasim 自身も、パターンで書いた別名のメンバーのネットを結ぶようにしました。以前は slang がそのメンバーを捨てていました（#206）。利用者定義の nettype のネット（#173）と covergroup の継承（#95）はまだ実行できないので、それらの行列はエラボレーションを確かめます。

| Issue | 節 | 行列 | テスト |
| --- | --- | --- | ---: |
| #126 | 12.7.3 | [`foreach_no_loop_variable`](../../tools/gen_foreach_no_loop_variable_matrix.py) | 32 |
| #175 | 7.12 | [`array_method_index_argument`](../../tools/gen_array_method_index_argument_matrix.py) | 42 |
| #245 | 7.9.8 | [`assoc_traversal_argument_width`](../../tools/gen_assoc_traversal_argument_width_matrix.py) | 46 |
| #75 | 20.7 | [`array_query_dimension_range`](../../tools/gen_array_query_dimension_range_matrix.py) | 43 |
| #174 | 33.4.1 | [`config_use_named_parameters`](../../tools/gen_config_use_named_parameters_matrix.py) | 25 |
| #188 | 33.4.3 | [`config_reset_defparam`](../../tools/gen_config_reset_defparam_matrix.py) | 11 |
| #120 | 25.7 | [`modport_prototype_default`](../../tools/gen_modport_prototype_default_matrix.py) | 35 |
| #206 | 10.11, A.8.5 | [`alias_pattern`](../../tools/gen_alias_pattern_matrix.py) | 63 |
| #173 | 6.22.6, 28.8 | [`switch_nettype_alias`](../../tools/gen_switch_nettype_alias_matrix.py) | 34 |
| #95 | 19.4.1 | [`covergroup_cross_override`](../../tools/gen_covergroup_cross_override_matrix.py) | 30 |

同じ 2026-12-16 に、固定版をさらに [`6bc32948`](https://github.com/kurochan001/slang/commit/6bc32948d8bbb479f559c4467ff33168ef499af2)（タグ `kirimasim-ee345d42-3`）へ進めました。`f905ac4c` の後にパッチを 6 件加えたもので、上流への報告はほかと同じく保留しています（[台帳](slang-patches.ja.md)の 12〜17 行）。2 件は規格が禁じるものを slang が拒否するようにし（20.6.1、8.15）、1 件は定数呼び出しで static の変数をシミュレーションと同じ値から始め（13.4.3）、2 件はストリームの中のクラスハンドルの大きさを規格どおりに数え（11.4.14）、1 件は宣言を閉じるファイルまでコンパイル単位を続けます（3.12.1）。パッチを当てた slang の単体テストはすべて通ります（3,118 件）。テスト用リポジトリの 23,214 ファイルを slang だけで処理すると、前の固定版から結果が変わるのは 4 ファイルです。ストリームのテスト 2 件が受理になり、20.6.1 と 8.15 が禁じるコードのテスト 2 件が、期待どおり拒否になります。ストリームの中のクラスハンドルは kirimasim ではまだ実行できないので、その 2 つの行列はエラボレーションを確かめます。

| issue | 節 | 行列 | テスト数 |
| --- | --- | --- | ---: |
| #68 | 13.4.3 | [`constant_call_static_initializer`](../../tools/gen_constant_call_static_initializer_matrix.py) | 11 |
| #171 | 20.6.1 | [`typename_dynamic_element`](../../tools/gen_typename_dynamic_element_matrix.py) | 11 |
| #176, #121 | 8.15 | [`super_parameter_constant`](../../tools/gen_super_parameter_constant_matrix.py) | 12 |
| #222 | 11.4.14.1, 11.4.14.3 | [`stream_null_handle`](../../tools/gen_stream_null_handle_matrix.py) | 48 |
| #177 | 11.4.14.1 | [`stream_recursive_class`](../../tools/gen_stream_recursive_class_matrix.py) | 50 |
| #124 | 3.12.1 | [`unit_across_files`](../../tools/gen_unit_across_files_matrix.py) | 19 |

同じ日に、固定版を [`6605778a`](https://github.com/kurochan001/slang/commit/6605778a246f5cb90b2b6001d47cf4180829c591)（タグ `kirimasim-ee345d42-4`）へ進めました。`6bc32948` の後にパッチを 21 件加えたもので、上流への報告はほかと同じく保留しています（[台帳](slang-patches.ja.md)の 18〜38 行）。19 件は規格が禁じるものを slang が報告するようにします。対象は、プリプロセッサ（22.2、22.4、22.12）、generate ブロック（23.9）、config（33.4、33.4.3）、インターフェースポートと modport（25.3、25.3.3、25.7）、文字列のエスケープ（5.9.1）、型演算子（6.23）、構造体（7.2.2）、アサーション（16.4、16.8.1）、クロッキングのスキュー（14.3）、モジュールパス（30.4.4.3、30.4.4.4）、`$width`（31.4.4）です。1 件はほかのオペランドが持つ共用体をストリームし（11.4.14）、1 件はモジュールの外から指すインターフェースポートを通した呼び出しに modport のプロトタイプを使います（25.7）。パッチを当てた slang の単体テストはすべて通ります（3,140 件）。テストリポジトリの 23,214 ファイルに slang だけを走らせると、前の固定版と比べて結果が変わるのは 24 ファイルです。ストリームのテスト 1 件を受け付け、規格が禁じるコードのテスト 23 件を、期待どおり拒否します。アンパックドの共用体は kirimasim ではまだ実行できないので、共用体の行列はエラボレーション、定数評価、エラーを確かめます。

| issue | 節 | 行列 | テスト数 |
| --- | --- | --- | ---: |
| #200 | 30.4.4.3, 30.4.4.4 | [`timing_path_duplicate`](../../tools/gen_timing_path_duplicate_matrix.py) | 18 |
| #200 | 31.4.4 | [`width_notifier_threshold`](../../tools/gen_width_notifier_threshold_matrix.py) | 10 |
| #82 | 5.9.1 | [`numeric_escape_logic_digit`](../../tools/gen_numeric_escape_logic_digit_matrix.py) | 17 |
| #80 | 25.3.3 | [`generic_interface_port_connection`](../../tools/gen_generic_interface_port_connection_matrix.py) | 48 |
| #80 | 25.3 | [`interface_port_hierarchical_actual`](../../tools/gen_interface_port_hierarchical_actual_matrix.py) | 45 |
| #79 | 22.4 | [`include_absolute_path`](../../tools/gen_include_absolute_path_matrix.py) | 28 |
| #79 | 22.4 | [`include_trailing_text`](../../tools/gen_include_trailing_text_matrix.py) | 45 |
| #79 | 22.12 | [`line_directive_trailing_text`](../../tools/gen_line_directive_trailing_text_matrix.py) | 38 |
| #79 | 22.2 | [`directive_split_line`](../../tools/gen_directive_split_line_matrix.py) | 61 |
| #79 | 23.9 | [`generate_unselected_duplicate`](../../tools/gen_generate_unselected_duplicate_matrix.py) | 45 |
| #79 | 33.4.3 | [`config_parameter_hierarchical`](../../tools/gen_config_parameter_hierarchical_matrix.py) | 28 |
| #80 | 25.7 | [`modport_call_arguments`](../../tools/gen_modport_call_arguments_matrix.py) | 128 |
| #79 | 33.4 | [`config_cell_package`](../../tools/gen_config_cell_package_matrix.py) | 20 |
| #83 | 11.4.14.1, 11.4.14.3 | [`stream_union_member`](../../tools/gen_stream_union_member_matrix.py) | 102 |
| #80, #120 | 25.5, 25.7 | [`modport_prototype_default`](../../tools/gen_modport_prototype_default_matrix.py) | 60 |
| #82 | 6.23, 8.19 | [`type_operator_dynamic_element`](../../tools/gen_type_operator_dynamic_element_matrix.py) | 23 |
| #82 | 7.2.2 | [`struct_union_member_initializer`](../../tools/gen_struct_union_member_initializer_matrix.py) | 12 |
| #82 | 16.4 | [`ref_actual_deferred_dynamic`](../../tools/gen_ref_actual_deferred_dynamic_matrix.py) | 15 |
| #195 | 16.8.1, 16.8.2, 16.12.18 | [`assertion_formal_type`](../../tools/gen_assertion_formal_type_matrix.py) | 14 |
| #195 | 16.8.1 | [`assertion_event_formal`](../../tools/gen_assertion_event_formal_matrix.py) | 13 |
| #195 | 14.3 | [`skew_real_constant`](../../tools/gen_skew_real_constant_matrix.py) | 12 |

同じ日に、固定版を [`6f9a1e9b`](https://github.com/kurochan001/slang/commit/6f9a1e9bd3bdf7cbbd36d4f6a3d0a8cff0f4bac1)（タグ `kirimasim-ee345d42-5`）へ進めました。`6605778a` の後にパッチを 10 件加えたもので、そのうち 9 件の上流への報告はほかと同じく保留しています（[台帳](slang-patches.ja.md)の 39〜48 行）。7 件は規格が禁じるものを slang が報告するようにします。一致が要る場所で決して一致しないシーケンス（16.12.22）、実引数を通した名前付きシーケンスの循環（16.8）、出力のクロック変数の対象への手続き的連続代入（14.16.2）、複数の信号に掛かるタイミングチェックの条件（31.7）、トップレベルのモジュールがない設計（23.3.1）、自身の定数式の中で定数関数を呼ぶ関数の定数としての呼び出し（13.4.3）、連続代入と手続き代入が混ざる変数の force と release（10.6.2）です。2 件は規格が許すものを slang が受け付けるようにします。タイミングチェックの条件にある specify ブロックの specparam（6.20.5）と、inout ポートの uwire ネットです。後者では、まとまったネットについて単一ドライバの規則を確かめます（6.6.2、23.3.3.6）。もう 1 件は、上流が同じ仕組みの slang issue 1976 を変更なしで閉じた後も残すパッチです。値が `real` に行く `shortreal` の式は、実行時と同じく定数でも単精度を保ちます（11.8.1、11.8.2。同じ日に改めた VALUE_SEMANTICS.md 1.5）。上流は `real` と `shortreal` を文脈が伝える大きさとして読んでおり、台帳には両方の読み方を書きました。これにより、front は `shortreal` の条件演算子の型を計算し直さなくなりました（f66bbe09 の回避策を除きました）。パッチを当てた slang の単体テストはすべて通ります（3,151 件）。slang を単独でテストリポジトリの 23,214 ファイルに走らせると、前の固定版と結果が変わるのは 17 ファイルです。#71 の uwire のテスト 7 本が受け付けられ、10.6.2、13.4.3、14.16.2、16.8、16.12.22、23.3.1、31.7 が禁じるコードのテスト 10 本が、期待どおり拒否されます。

| issue | 節 | 行列 | テスト数 |
| --- | --- | --- | ---: |
| #195 | 16.12.22 | [`sequence_nondegenerate`](../../tools/gen_sequence_nondegenerate_matrix.py) | 96 |
| #195 | 16.8 | [`sequence_cycle_actual`](../../tools/gen_sequence_cycle_actual_matrix.py) | 62 |
| #200 | 31.7 | [`timing_condition_signals`](../../tools/gen_timing_condition_signals_matrix.py) | 48 |
| #195 | 14.16.2 | [`clockvar_target_proc_assign`](../../tools/gen_clockvar_target_proc_assign_matrix.py) | 84 |
| — | 6.20.5, 31.7 | [`specparam_specify_ref`](../../tools/gen_specparam_specify_ref_matrix.py) | 28 |
| #71 | 6.6.2, 23.3.3.6 | [`uwire_bidirectional`](../../tools/gen_uwire_bidirectional_matrix.py) | 92 |
| #79 | 23.3.1 | [`top_level_absent`](../../tools/gen_top_level_absent_matrix.py) | 16 |
| #82 | 13.4.3 | [`constant_function_nested_call`](../../tools/gen_constant_function_nested_call_matrix.py) | 27 |
| #82 | 10.6.2 | [`force_mixed_assign`](../../tools/gen_force_mixed_assign_matrix.py) | 20 |
| #125 | 11.8.1, 11.8.2, 11.4.11 | [`floating_context_propagation`](../../tools/gen_floating_context_propagation_matrix.py) | 60 |

同じ日に、固定版を [`6a300f10`](https://github.com/kurochan001/slang/commit/6a300f10f981d2e9bc5d59948c98743c1fe8cd06)（タグ `kirimasim-ee345d42-6`）へ進めました。`6f9a1e9b` の後にパッチを 1 件加えたものです（[台帳](slang-patches.ja.md)の 49 行）。同じ日に slang issue 2233 として上流へ報告しており、上流の返事があるまでこのパッチを残します。名前でない仮想インターフェース型の式（`get_vif().x`、`c.get().f()`、`get_cfg().vif.x`、`(h).x` など）に対するメンバー選択は、変数を通すときと同じく、その値が指すインスタンスの要素に届くようになりました（13.4.1、25.9、25.9.1、25.9.2）。slang は不正なメンバーアクセスとして報告していました。modport に挙げられていないメンバー、modport の入力への書き込み、値として使ったクロッキングブロック、手続きのコードの外での使用は、引き続きエラーです。kirimasim の front はこの選択をすでに変換できたので、変更は要りません。パッチを当てた slang の単体テストはすべて通ります（3,152 件）。slang を単独でテストリポジトリの 23,214 ファイルに走らせると、`6f9a1e9b` と結果が変わるのは 1 ファイル、`ch13/test_function_return_type_handle_categories` だけで、テストの期待どおり受け付けるようになりました。

| issue | 節 | 行列 | テスト数 |
| --- | --- | --- | ---: |
| #131 | 13.4.1, 25.9, 25.9.1, 25.9.2 | [`interface_expression_select`](../../tools/gen_interface_expression_select_matrix.py) | 103 |

## 直るもの

固定版の更新だけで、開いている issue が 4 件直ります。それぞれに仕組みの行列を新しく加えました。新しい固定版で通り、一部は古い固定版で失敗します。

| Issue | 節 | 行列 | テスト | 古い固定版での失敗 |
| --- | --- | --- | ---: | ---: |
| #123、DPI の結果の列挙型 | 35.5.5、35.5.6、H.7.3 | [`dpi_enum_result`](../../tools/gen_dpi_enum_result_matrix.py) | 22 | 18 |
| #132、パラメータポートを持つ入れ子のプログラムとモジュールの暗黙のインスタンス | 23.4、24.3、6.20.1 | [`nested_implicit_instance`](../../tools/gen_nested_implicit_instance_matrix.py) | 28 | 16 |
| #172、モジュールからプログラムの要素への参照 | 24.3、24.5 | [`program_reference`](../../tools/gen_program_reference_matrix.py) | 30 | 26 |
| #240、1 つの無名の宣言の定数の `$typename` | 6.22.1、20.6.1 | [`typename_anonymous_constant`](../../tools/gen_typename_anonymous_constant_matrix.py) | 16 | 12 |

題に slang か triage を含む開いた issue 37 件の説明にある名前付きのテストのうち、テストリポジトリにあるのは 159 件（28 issue）です。146 件は解析の結果が変わりません。正のテスト 4 件が新たに受理され、3 件は判定に通り（#123、#132）、1 件は未対応の実行で止まります（#77）。負のテスト 9 件が新たに解析で拒否されます（#79、#82、#195）。[各テストの結果](../measurements/2026-12-15/slang-ee345d42-issues.json)

## kirimasim にとって変わること

slang は、規格が禁じる形をより多く報告します。kirimasim はそれを緩めません（CLAUDE.md「既定では違法な入力を拒否する」）。これに当たったテストは、slang の診断を期待するようにしました。ただし、新しいエラーのうち 1 つは正しい入力を拒否するもので、CLI.md 2.1 で切っています（下のモジュールパス）。

- **タスクを経由する書き込み**（上流 `54666003`。9.2.2.2、9.2.2.4）：ほかのプロセスがタスクを経由して `always_comb`、`always_latch`、`always_ff` の変数に書くとエラーになります。SCHEDULER_SPEC 6.4 と SIR_SPEC 3.4 をそのように改訂しました。手続き自身がそのタスクを経由して書くものは、制約の外のままです。
- **イベントと wait の式の仮想メソッド**（9.4.2 は仮想でないメソッドを許す）：エラーです。仮想でないメソッドが仮想メソッドを呼ぶことはでき、その中まで見る wait（#165）のテストは残ります。
- **モジュールパス：** 定数でない端子の選択（30.4.2）と、端子としてのインタフェースの変数はエラーです。選択に対する kirimasim 自身の検査は slang の後ろに残します。どのテストも届かなくなったその変異は外しました。slang はデータソースのないエッジ感応のパスもエラーにします（`edge-path-no-data-source`）。しかし 1800-2023 の Syntax 30-4（A.7.2）は、エッジ感応のパスのそれぞれにデータソースのない形を与えており、30.4.3 もデータソースを省略できるものとしています。CLI.md 2.1 でこのエラーを切り（2026-12-15 に改訂、承認済み）、モジュールパスの行列はそうしたパスを残します。slang への報告は下書きのみで、送っていません。
- **カバーグループ：** `ref` のビンの数、無視・違法・配列のビンでの長さに上限のない遷移、長さ 0 の遷移、クロスが交差させないカバーポイントの `binsof`。
- **そのほか：** 1 ビットでもインスタンスごとに 1 ビットでもない、スイッチの配列の端子（28.3.6）、引数が足りないか不明な指定子のある `$sscanf` の書式、ポートの強制の警告の文言。
- **新しく既定でエラーになるもの：** slang の既定の基準に 24 の名前が加わりました。どれも、slang の文書が規格の禁じる形として説明するものです：`blocking-in-always-ff`、`lhs-pattern-width`、`lhs-pattern-rhs-width`、`type-ref-var`、`qualifier-not-first`、`empty-class-params`、`const-no-initializer`、`generic-class-scope`、`nonstandard-pattern-context`、`randomize-override-visibility`、`bind-type-not-found`、`format-type`、`format-unspecified-type`、`format-no-arg`、`nonrand-struct-member`、`nonstandard-config-select`、`nonstandard-null-edge`、`nonstandard-stream-size-cast`、`ifnone-edge-sensitive`、`edge-path-no-data-source`、`timescale-repeat-adds`、`udp-row-conflict`、`udp-init-val-form`、`virtual-iface-hier-ref`。`-Wno-error=<名前>` で警告にできます。kirimasim は `edge-path-no-data-source` を切っています（上のモジュールパス）。
- **カバレッジのビンの値：** slang は 19.5.7 b) のビンの値に警告を出すようになりました（`coverage-bin-value`）。kirimasim はすでに、値がどう扱われるかを添えて警告を出しており（UNSPECIFIED_BEHAVIOR L12）、slang の文言は、型が持たない値が別の値になると述べます。そこで CLI.md 2.1 は既定で slang のこの群を切ります。`-Wcoverage-bin-value` で有効にできます。
- **互換プロファイル：** `vcs` と `all` は、要素が 2 値か 4 値かだけ違うアンパック配列どうしの代入（要素ごとに変換する）と、グレーブアクセントと指令の名前の間の空白も受け付けます。それぞれ `cli/compatibility_modes` に確認があります。[プロファイルの一覧](../measurements/2026-12-15/compatibility-ee345d42-profiles.json)

## macOS arm64 での確認

- kirimasim `0ded42c6` とこの更新で、dev の全テストは 21,503 件中 21,503 件が通りました（新しいテスト 111 件を含む）。期待値を slang に合わせる前は、新しい固定版で 21,392 件中 91 件が失敗しました。それぞれの群は上に挙げたとおりです。モジュールパスの修正は、CLI とツールのテスト 503 件で確かめました。
- テストリポジトリ（`edd2ecc5`）の 23,132 件のうち、新しい固定版の release ビルドで通るのは 19,719 件、古い固定版では 19,684 件です。通らなかった 40 件（失敗 16 件、未対応で飛ばした 24 件）が通るようになり、7 件が通らなくなりました。2 件はデータソースのないエッジ感応のパスで、slang のエラーを切ると再び通ります。エッジを書く 30・31・32・37 章のテスト 181 件のうち、ほかに結果の変わるものはありません（dev ビルド）。これで 19,721 件になります。2 件は kirimasim の後退でした。slang は `$sscanf` と `$fscanf` の余分な引数を `format-too-many-args` で拒否しますが、21.3.4.3 はそれを無視すると定めています（[#244](https://github.com/kurochan001/kirimasim/issues/244)）。フォークのパッチで 2 件とも再び通り、19,723 件になります。残る 3 件はテスト自身の問題です。1 件はモジュールポートのプロトタイプのエラーをプロトタイプか呼び出しの位置に期待しますが、slang は関数の引数の位置に報告します（[kirimasim-tests#139](https://github.com/kurochan001/kirimasim-tests/issues/139)）。2 件は、手続きの中で書かれるネットに対する slang の新しい文言にない語を期待します（[kirimasim-tests#140](https://github.com/kurochan001/kirimasim-tests/issues/140)）。
- slang は mimalloc を v3.7.2 にしました。fmt、toml++、boost_regex は変わりません。slang、fmt、mimalloc、toml++ のライセンスのファイルは、前の固定版とバイト単位で同じです。[ライセンスの確認](../measurements/2026-12-15/slang-ee345d42-licenses.json)
