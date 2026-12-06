# P5.0：UVM ライブラリの立ち上げ

[English](p5-uvm-bringup.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

日付：2026-12-02。基準 `0444094d`。[P5.0 提案](p5-uvm-inventory-proposal.ja.md)（2026-11-29 承認）の項目 1 のノートと項目 2 の台帳で、[P5 計画](p5-plan.ja.md#p5-0)の作業 2〜4 で行いました。固定した UVM ライブラリ、kirimasim のビルドに対して UVM のテスト集を流す方法、`main` での各立ち上げ段階の最初の障害を記録します。`docs/spec/` とコードはどちらも変更しません。

<a id="coverage-and-export-tasks"></a>

## カバレッジの除外値と DPI-C の同期エクスポートタスク

macOS arm64 と Linux arm64 の各環境で、ワイルドカードの52設計を416回、無視値・禁止値・符号付き範囲の78設計を1,872回実行しました。禁止標本1,248件ではグループ内の全カウンタを直前の状態と照合しました。全件でソースからの実行と保存 SIR の結果が一致しました。

DPI-C は32設計を各 OS で256回実行しました。C から同期タスクと関数に計1,536回入り、スコープの復元・引数の書き戻し・正常時の戻り値ゼロを確認しました。Verilator 5.054 との比較18件では、出力と副作用が一致しました。同ツールの生成ヘッダーはエクスポートタスクの戻り値を void と宣言するため、C に返す整数は kirimasim の両階層で検証しました。 [測定結果](../measurements/2026-12-04/p5-coverage-and-export-tasks.json)

<a id="exports-and-ordering"></a>

## DPI-C 関数の export と制約の順序（2026-12-04）

macOS arm64 と Linux arm64 で、それぞれ61設計を488回実行し、C から SV 関数への12,192回の呼び出しを検査しました。スコープの切り替え、再入、幅129ビットを含む4状態 packed 値、入出力が同じ記憶域を指す場合を検証しました。Accellera UVM 2020.3.1 の61設計を再実行し、VM と native の両方で合格57件と既知の差4件を確認しました。

`solve before` の8つの構成を各 OS で計262,144回抽選しました。制約の無効化や派生クラスでの上書きでは、同じシードの順序指定なしの対照と結果が一致しました。循環・非循環の81実行では動的なハンドルの別名と保存 SIR も検証しました。 [測定値と対照試験](../measurements/2026-12-04/p5-exports-and-ordering.json)

<a id="foreign-integration"></a>

## 2026-12-04 の DPI 有効試験

Accellera UVM 2020.3.1 と `--uvm-dpi` を使い、外部テスト集の HDL・コマンドライン VPI 指定61設計を実行しました。各 OS でソースからの VM 実行（seed 1）と保存 SIR からの native 実行（seed 73）がともに57/61で、同じ4設計に差が出ました。12設計では外部 HDL 呼び出しカウンタを併用しました。DPI 無効の短縮試験は別に両 OS で124/124です。

- HDL の force 試験はベンダー固有の `__VforceEn` マーカーがない設計にアクセス失敗を期待します。公開された信号に対する force・release・read がいずれも成功しました。
- config DB のフィールド名が正規表現の場合、digit を選ぶ照合が失敗します。UVM の `uvm_resource_pool.svh` はスコープの正規表現を評価する前にフィールド名を完全一致で検索します。
- 存在しないレジスタパスの試験は warning を期待します。UVM の `uvm_reg_mem_hdl_paths_seq.svh` はパスから読み込み、UVM_ERROR を出しました。
- 変更できない最大 quit 回数への設定要求で、UVM の `uvm_report_server.svh` は info を出し、試験が数える warning は 0 回でした。

cocotb 2.1.0 では macOS arm64 と Linux arm64 でそれぞれ60回、各回10個の値・時刻を照合しました。Icarus 13.0、kirimasim の VM と native で、リセット、クロック端、メモリ、選択、パラメータ、force と release が一致しました。DPI-C タスクでは各 OS で30設計を240回実行し、440回の C 呼び出しと1,600要素を確認しました。中断と再開、export、制約・アサーション・カバレッジ・VPI の残りは P5 の完了条件に残ります。 [データと各試験の差分](../measurements/2026-12-04/p5-foreign-integration.json)

<a id="rtl-tests"></a>

## 2026-12-05 の RTL テストと代表の組

kirimasim `4fb733d7`（Release、macOS 27.2.1 arm64）、kirimasim-uvm-tests `761b6441`、UVM 2020.3.1 を `UVM_NO_DPI` で、シード 1 と 73、VM と native 層でソースから。[記録](../measurements/2026-12-05/p5-uvm-rtl-and-short-sets.json)

- **14 本の RTL テスト**は、仮想インタフェースをクラスのプロパティに持ち、それを通して設計を動かします。P5.4 の[仮想インタフェースとクロッキングブロック](p5-clocking-vif-proposal.ja.md)の前は、どれもそのプロパティで止まっていました。スライス 3 の後は、どれも `src/base/uvm_resource.svh:93` で止まりました。そこでは `uvm_resource#(T)::m_value_as_string` が値を `%p` で書き、`T` は仮想インタフェースです。その形は SYSTEM_TASKS 3.9 が決めました（`bus@2`）。いまは 14 本のうち 12 本が、両方のシード、両方の層で一致します。
- **残る 2 本**は 4 回の実行のどれでも同じ行を書き、kirimasim-uvm-tests はその 2 本をどちらも、kirimasim が書く行のまま、[既知の違い](https://github.com/kurochan001/kirimasim-uvm-tests/blob/main/docs/known-differences.ja.md)に挙げています。`test_rtl_field_frontdoor_write_preserves_unmodeled_byte` では、固定版の `uvm_reg_map` が上位バイトのフィールドをずらすときに下位バイトも有効にするので、書き込みのマスクは 3 になり、モデルにないバイトを消します（原因：ライブラリ）。`test_rtl_hw_reset_sequence_reads_the_register_file_through_the_adapter_134` では、固定版の `uvm_reg_hw_reset_seq` は、ただ一つのフィールドが volatile のレジスタを読まないので、読むのは 4 つでなく 3 つです（原因：1800.2-2020 E.1 の解釈。その一覧の記録では Verilator 5.052 と 5.054 も 3 つ読みます）。
- **代表の組の 31 本**は、両方のシード、両方の層で一致します。2026-12-04 と同じく 124 回のうち 124 回です。

## 固定したライブラリ

kirimasim は UVM ライブラリを同梱も取得もリンクもしません。テスト集 [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) が `third_party/uvm.lock` でそれを固定し、`tools/fetch_uvm.py` で `third_party/uvm/<version>/`（コミットしない）に取得して、中身を確かめます。テスト集のコミット `8d22fb4c` で読んだロックファイルの項目は次のとおりです。

| 項目 | 値 |
| --- | --- |
| リリース | Accellera UVM 2020.3.1（IEEE 1800.2-2020 向け） |
| リポジトリ | `https://github.com/accellera-official/uvm-core` |
| タグとコミット | `2020.3.1`、`78c06547a2a0a29b3dc9dcafae62b75b2ff61544` |
| ロックファイルが記録するライセンス | Apache-2.0 |
| ファイル数と中身の SHA-256 | 326、`82e9ce0de0d8dfcae0fcc68a9115b5f3c79859af78443b88a4d754ffd918fb2b` |

2026-12-03、保守者は Apache-2.0 の Accellera uvm-core 2020.3.1 を、現在の運用どおり外部テスト用のライブラリとして使うことを承認しました。ライブラリ本体を kirimasim に同梱する場合は別途承認が必要です。 [LICENSE.txt](https://github.com/accellera-official/uvm-core/blob/78c06547a2a0a29b3dc9dcafae62b75b2ff61544/LICENSE.txt) · [NOTICE.txt](https://github.com/accellera-official/uvm-core/blob/78c06547a2a0a29b3dc9dcafae62b75b2ff61544/NOTICE.txt)

## ビルドに対してテスト集を流す

テスト集の段階、その代表の組、各段階の言語機能は、テスト集の [kirimasim の立ち上げ段階](https://github.com/kurochan001/kirimasim-uvm-tests/blob/main/docs/kirimasim-stages.ja.md)にあります。kirimasim-uvm-tests を取り出し、ライブラリを取得した状態で、次のように流します。

```sh
python3 tools/fetch_uvm.py
python3 tools/run_kirimasim.py --kirimasim <kirimasim>/build/release/src/driver/kirimasim -j 4 \
  --json results.json $(python3 tools/kirimasim_stages.py short)
```

ランナーは、各テストを `kirimasim --timescale=1ns/1ps +incdir+<uvm>/src -DUVM_NO_DPI <uvm>/src/uvm_pkg.sv <test>.sv` としてコンパイルし、`UT: ` で始まる行だけを比べます。コード 2 と `error: unsupported:` で終わる実行は未対応として報告します。ランナーにはシードのオプションがありません。P5.1 の確認点は、シード 1 と 73 で一致する必要があります（[P5.0 提案](p5-uvm-inventory-proposal.ja.md#p51-の-3-つの確認点)）。下の実行では、ランナーの `--kirimasim` に、kirimasim を `--seed=1` か `--seed=73` とランナーの引数で起動する 2 行のシェルスクリプトを渡しました。

これらの実行は手元で行います。kirimasim の CI でライブラリを取得するには、先に承認が要ります。

## 2026-12-02 の実行

kirimasim 0.4.0 の `4133d0df`（基準まで `src/` は変わっていない）、Release、macOS arm64。[記録](../measurements/2026-12-02/uvm-bringup-0.4.0.json)

- **P5.0 提案の 10 個の静的到達のプローブ**は、2026-11-29 の 0.3.0 と同じ終了コード、出力、診断を返しました。何も届かないクラスやメソッドは何も費やさず（v1、v2、v5、v9）、解かれない制約も何も費やさず（v4）、静的な記憶域は必ず下ろされます（v6）。
- **7 つの段階の代表の組の 31 本**は、シード 1 でも 73 でも、すべて同じ宣言 `src/base/uvm_policy.svh:51:19` でコード 2 で終わりました：`variable of type 'uvm_pkg::uvm_object$[uvm_pkg::uvm_object_wrapper]' (not implemented yet)`。実行時の検査に届くものはありません。
- **その宣言に要るもの。** クラスのハンドルを添字とする、オブジェクトのハンドルの連想配列です（1800-2023 7.8.3）。テスト集が 2026-12-02 に 0.4.0 で調べたところ、連想配列は整数の添字でも、クラスのメンバーでもモジュールのスコープでも（`int values[int]`）、シミュレーションで拒否されます。`parse` はそれらを受け付けます（[kirimasim の立ち上げ段階](https://github.com/kurochan001/kirimasim-uvm-tests/blob/main/docs/kirimasim-stages.ja.md)）。そのため最初の障害は、仕組みとしての連想配列で、ライブラリが宣言する添字の種類から始めます。

## 段階ごとの障害の台帳

各段階について、その代表の組が `main` で最初に出会う診断と、その仕組み、節、それを扱うマトリクスです。障害を直した行は下の履歴に移り、その段階には次の障害が入ります。

| 段階 | 代表の組のテスト | `main` での最初の障害 | 仕組み | IEEE 1800-2023 | マトリクス |
| --- | ---: | --- | --- | --- | --- |
| 0・`uvm_pkg` だけ | 1 | ない：代表の組のテストはすべて一致（[2026-12-05](#rtl-tests)） | | | |
| 1・最小の `run_test` | 5 | 同じ | | | |
| 2・ファクトリ | 5 | 同じ | | | |
| 3・`config_db` | 5 | 同じ | | | |
| 4・シーケンス | 5 | 同じ | | | |
| 5・TLM | 5 | 同じ | | | |
| 6・レジスタ層 | 5 | 同じ | | | |

kirimasim-uvm-tests の段階の表は、クラスのハンドルを添字とする連想配列を、ライブラリが自分のコードで使う段階 2 に置いています。静的な記憶域がそれを段階 0 で必要なものにします。これはそのリポジトリでの理由付きの上書きで、ここでの変更ではありません。

### 各段階が出会うもの全体

1 回の実行で、届く未対応の宣言をすべて報告するようになったので（[提案](p5-unsupported-declarations-proposal.ja.md)）、台帳には各段階の代表の組が出会うライブラリの中の箇所も、仕組みごとに数えます。箇所は段階ごとに 1 回数え、段階どうしは重なります。

| 段階 | 箇所 | `randomize` | `rand_mode` |
| --- | ---: | ---: | ---: |
| 0 | 5 | 5 | 0 |
| 1 | 5 | 5 | 0 |
| 2 | 5 | 5 | 0 |
| 3 | 5 | 5 | 0 |
| 4 | 6 | 6 | 0 |
| 5 | 5 | 5 | 0 |
| 6 | 8 | 6 | 2 |
| すべての段階 | 9 | 7 | 2 |

2026-12-02 の[構造体のコンテナの `%p` とロケータメソッド](p5-struct-container-values-proposal.ja.md)の後に測りました（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-struct-values.json)）。代表の組がまだ届く箇所はすべて制約付きランダム化で、それは P5.3 がもたらします：これらの組が未対応と報告する P5.1 の仕組みは残っていません。動かしたときに何をするかが、P5.1 の次の測りです。

### 履歴

- **2026-12-04、すべての段階の最初の障害：** `src/seq/uvm_sequencer_base.svh:1474:39`、既定のシーケンスの `seq.randomize()`（18.5、18.6）。P5.3 の制約付きランダム化（[提案](p5-randomization-proposal.ja.md)）で直りました。その後、代表の組は 124 回のうち 124 回一致しました（[記録](../measurements/2026-12-04/p5-uvm-short-sets.json)）。

- **2026-12-02、引数としての構造体のコンテナの後：**（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-struct-arguments.json)）：

  | 段階 | 箇所 | `randomize` と `rand_mode` | 構造体のコンテナ |
  | --- | ---: | ---: | ---: |
  | 0 | 7 | 5 | 2 |
  | 1 | 7 | 5 | 2 |
  | 2 | 7 | 5 | 2 |
  | 3 | 7 | 5 | 2 |
  | 4 | 8 | 6 | 2 |
  | 5 | 7 | 5 | 2 |
  | 6 | 10 | 8 | 2 |
  | すべての段階 | 11 | 9 | 2 |

  2026-12-02 の[サブルーチンの引数としての構造体のコンテナ](p5-struct-container-arguments-proposal.ja.md)の後に測りました（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-struct-arguments.json)）。引数の 2 か所は消えました。それを越えたことで、レジスタ層のランダム化の箇所がもう 2 つ見えました（`uvm_mem_mam.svh:717`、`uvm_reg_field.svh:706`）。残る構造体のコンテナは、構造体のキューの `find`（`uvm_factory.svh:2260`）と、構造体のキューの `%p`（`uvm_queue.svh:233`）です。

- **2026-12-02、段階 6 の最初の障害を修正：** `src/reg/uvm_reg_map.svh:68:55`、`ref` 引数としてのアンパック構造体のキュー（`order(ref uvm_reg_bus_op q[$])`。13.5.2）。[サブルーチンの引数としての構造体のコンテナ](p5-struct-container-arguments-proposal.ja.md)で直し、マトリクスは `tools/gen_struct_container_argument_matrix.py`。どの段階も、今は最初に `randomize`（P5.3）に出会います。
- **2026-12-02、ストリーミングの後：**（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-streaming.json)）：

  | 段階 | 箇所 | `randomize` と `rand_mode` | 構造体のコンテナ |
  | --- | ---: | ---: | ---: |
  | 0 | 8 | 5 | 3 |
  | 1 | 8 | 5 | 3 |
  | 2 | 8 | 5 | 3 |
  | 3 | 8 | 5 | 3 |
  | 4 | 9 | 6 | 3 |
  | 5 | 8 | 5 | 3 |
  | 6 | 10 | 6 | 4 |
  | すべての段階 | 11 | 7 | 4 |

  2026-12-02 の[動的な大きさのデータのストリーミング](p5-dynamic-streaming-proposal.ja.md)の後に測りました（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-streaming.json)）。ストリーミングの箇所は残っていません。レジスタマップのストリームのキャストを越えたことで、`ref` 引数としての構造体のキューの箇所がもう 1 つ見えました（`uvm_reg_map.svh:1926`）。構造体のコンテナは、構造体のキューの `find`、構造体のキューの `%p`、`ref` 引数としての構造体のキュー（2 か所）です。その型の入力の引数もまだ通らないので、仕組みは、引数としての、またメソッドの値と `%p` としての構造体のコンテナです。

- **2026-12-02、段階 0 から 5 の最初の障害を修正：** `src/base/uvm_misc.svh:740:30`、文字列のキューを文字列へ入れるストリーミング連結（`{>>{i}}`。11.4.14）。[動的な大きさのデータのストリーミング](p5-dynamic-streaming-proposal.ja.md)で直し、マトリクスは `tools/gen_dynamic_stream_matrix.py`。
- **2026-12-02、夕方、ストリーミングの前：**（[記録](../measurements/2026-12-02/uvm-unsupported-places-evening.json)）：

  | 段階 | 箇所 | `randomize` と `rand_mode` | ストリーミング | 構造体のコンテナ |
  | --- | ---: | ---: | ---: | ---: |
  | 0 | 11 | 5 | 4 | 2 |
  | 1 | 11 | 5 | 4 | 2 |
  | 2 | 11 | 5 | 4 | 2 |
  | 3 | 11 | 5 | 4 | 2 |
  | 4 | 12 | 6 | 4 | 2 |
  | 5 | 11 | 5 | 4 | 2 |
  | 6 | 13 | 6 | 4 | 3 |
  | すべての段階 | 14 | 7 | 4 | 3 |

  2026-12-02 の夕方に測りました（[記録](../measurements/2026-12-02/uvm-unsupported-places-evening.json)）。[クラスのプロパティへの参照](p5-property-ref-arguments-proposal.ja.md)、書式指定のないクラスのハンドル（[提案](p5-display-handles-proposal.ja.md)）、[オブジェクトのフィールドでの待ち](p5-object-field-waits-proposal.ja.md)、コンテナの要素への `$cast`（修正）、[関数を呼ぶ並べ替えのキー](p5-ordering-keys-proposal.ja.md)の後です。`randomize` と `rand_mode` は P5.3（制約付きランダム化。ソルバーはその作業項目 4 の前に選ぶ）に属します。ストリーミングは、動的な大きさの被演算子と行き先のまとめと展開です（11.4.14.4、6.24.3）：文字列のキューから文字列へ、ビットの動的配列と整数型の間の両向き、ストリームのキューの型へのキャスト。構造体のコンテナは、構造体のキューの `find`、構造体のキューの `%p`、`ref` 引数としての構造体のキューです。

- **2026-12-02、午後の仕組みの後：** 夕方の仕組みの前に各段階が出会っていたもの全体の表（[記録](../measurements/2026-12-02/uvm-unsupported-places-afternoon.json)）：

  | 段階 | 箇所 | インスタンスのプロパティでの待ち | `randomize` と `rand_mode` | クラスのプロパティとエントリへの参照 | ストリーミング | そのほか |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 29 | 11 | 4 | 5 | 3 | 6 |
  | 1 | 29 | 11 | 4 | 5 | 3 | 6 |
  | 2 | 29 | 11 | 4 | 5 | 3 | 6 |
  | 3 | 29 | 11 | 4 | 5 | 3 | 6 |
  | 4 | 30 | 11 | 5 | 5 | 3 | 6 |
  | 5 | 29 | 11 | 4 | 5 | 3 | 6 |
  | 6 | 31 | 11 | 5 | 5 | 3 | 7 |
  | すべての段階 | 32 | 11 | 6 | 5 | 3 | 7 |

  2026-12-02 の午後の P5.1 の仕組みの後に測りました（[記録](../measurements/2026-12-02/uvm-unsupported-places-afternoon.json)）：列挙型への `$cast` とクラスのプロパティへの `$cast`、クラスの `$typename`、文字列の `foreach`、配列のロケータメソッド、クラスのハンドルの `%p`、キューと動的配列の等値比較、構造体の全体の写しと条件演算子、時間リテラル、クラスのプロパティへのイベントの代入、派生と基底のハンドルの比較の修正。「メソッドの外のインスタンスのプロパティ」の箇所は、すべてオブジェクトのフィールドでの待ち（`wait (...)`、`@...`）で、SCHEDULER_SPEC 9.5 が P5 に予定するオブジェクトのフィールドの監視が要ります。「そのほか」は 1 か所ずつのものです：メソッドの呼び出しをキーにする並べ替え、構造体のコンテナの `%p` と `find`、構造体のキューの `ref` 引数、クラスのハンドルの `$swrite`、ストリームのキューへのキャスト 1 つ。

- **2026-12-02、値としての連想配列の後：** 午後の仕組みの前に各段階が出会っていたもの全体の表（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-associative-values.json)）：

  | 段階 | 箇所 | メソッドの外のインスタンスのプロパティ | `$typename` | クラスのプロパティへの参照 | 関数としての `randomize` と `$cast` | そのほか |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 58 | 10 | 8 | 6 | 8 | 26 |
  | 1 | 58 | 10 | 8 | 6 | 8 | 26 |
  | 2 | 58 | 10 | 8 | 6 | 8 | 26 |
  | 3 | 58 | 10 | 8 | 6 | 8 | 26 |
  | 4 | 59 | 10 | 8 | 7 | 8 | 26 |
  | 5 | 59 | 10 | 8 | 7 | 8 | 26 |
  | 6 | 59 | 10 | 8 | 6 | 8 | 27 |
  | すべての段階 | 61 | 10 | 8 | 8 | 8 | 27 |

  2026-12-02 に、[値としての連想配列](p5-associative-values-proposal.ja.md)の後に測りました（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-associative-values.json)）。連想配列の 16 か所のうち残るのは、クラス型の要素への参照の 1 か所です。「そのほか」は、それぞれ 4 か所までの 23 種類です：動的な次元の `foreach`、動的なコンテナのメソッド、全体として使う構造体のコンテナ、コンテナのストリーミング、いくつかの型の `%p`、1 か所だけのもの。

- **2026-12-02、パラメータ付きクラスの static の後：** 最初の障害は変わりませんでした。[値としての連想配列](p5-associative-values-proposal.ja.md)が、`gen_associative_values_matrix.py` とともに、73 か所のうち 15 か所を片付けました。それ以前の表（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-generic-statics.json)）：

  | 段階 | 箇所 | メソッドの外のインスタンスのプロパティ | `$typename` | 参照、読み書き、全体としての連想配列 | クラスのプロパティへの参照 | そのほか |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 66 | 10 | 8 | 13 | 5 | 30 |
  | 1 | 67 | 10 | 8 | 13 | 5 | 31 |
  | 2 | 67 | 10 | 8 | 13 | 5 | 31 |
  | 3 | 67 | 10 | 8 | 13 | 5 | 31 |
  | 4 | 69 | 9 | 8 | 15 | 6 | 31 |
  | 5 | 70 | 10 | 8 | 15 | 6 | 31 |
  | 6 | 68 | 9 | 8 | 14 | 5 | 32 |
  | すべての段階 | 73 | 10 | 8 | 16 | 7 | 32 |

  2026-12-02 に、[パラメータ付きクラスの static プロパティ](p5-generic-class-statics-proposal.ja.md)の後に測りました（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-generic-statics.json)）。static プロパティの 35 か所はなくなり、下ろしは前に届かなかった 13 か所に届きます。「そのほか」は、それぞれ 4 か所までの 25 種類です：関数としての `$cast` と `randomize`、動的な次元の `foreach`、動的なコンテナのメソッド、全体として使う構造体のコンテナ、コンテナのストリーミング、いくつかの型の `%p`、1 か所だけのもの。

- **2026-12-02、構造体のコンテナの後、段階 0 から 5 の最初の障害：** `src/base/uvm_callback.svh:593:9`、パラメータ付きクラスの static プロパティ。[パラメータ付きクラスの static プロパティの提案](p5-generic-class-statics-proposal.ja.md)で、`gen_generic_class_statics_matrix.py` とともに直しました。それ以前に各段階が出会っていたもの全体の表（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-struct-containers.json)）：

  | 段階 | 箇所 | パラメータ付きクラスの static プロパティ | メソッドの外のインスタンスのプロパティ | `$typename` | 参照、読み書き、全体としての連想配列 | そのほか |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 91 | 35 | 10 | 8 | 12 | 26 |
  | 1 | 92 | 35 | 10 | 8 | 12 | 27 |
  | 2 | 92 | 35 | 10 | 8 | 12 | 27 |
  | 3 | 92 | 35 | 10 | 8 | 12 | 27 |
  | 4 | 93 | 35 | 9 | 8 | 14 | 27 |
  | 5 | 94 | 35 | 10 | 8 | 14 | 27 |
  | 6 | 92 | 35 | 9 | 8 | 12 | 28 |
  | すべての段階 | 95 | 35 | 10 | 8 | 14 | 28 |

  2026-12-02 のその日の残りの P5.1 の作業（セマフォとメールボックス、クラスのプロパティとしてのイベント、[アンパック構造体のコンテナと集合体を返す仮想メソッド](p5-struct-containers-proposal.ja.md)）と仮想メソッドの表の修正の後に測りました（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-struct-containers.json)）。代表の組のどのテストも、今はクラスの発見を越えて下ろしを終え、コード 2 と箇所の一覧で終わります。最初の障害で止まるものはありません。パッケージ自身の static な記憶とクラスが先に来るので、段階どうしはほとんどの箇所を共有します。「そのほか」は、それぞれ 4 か所までの 28 種類です：関数としての `$cast` と `randomize`、動的な次元の `foreach`、動的なコンテナのメソッド、クラスのプロパティへの参照、全体として使う構造体のコンテナ、いくつかの型の `%p`、1 か所だけのもの。

- **2026-12-02、セマフォ、メールボックス、イベントのプロパティの後、すべての段階の最初の障害：** `src/base/uvm_comparer.svh:116:16`、入れ子の連想配列の要素としてのアンパック構造体。[アンパック構造体のコンテナと集合体を返す仮想メソッドの提案](p5-struct-containers-proposal.ja.md)で、`gen_struct_container_matrix.py` と `gen_virtual_aggregate_return_matrix.py` とともに直しました。その後の実行は仮想メソッドの表を埋める間に異常終了し、`Lowerer::lowerClasses` で直しました。セマフォ、メールボックス、イベントのプロパティの前に各段階が出会っていたもの全体の表（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-p51.json)）：

  | 段階 | 箇所 | `std::semaphore` | `std::mailbox` | クラスのイベントのプロパティ | アンパック構造体 |
  | --- | ---: | ---: | ---: | ---: | ---: |
  | 0 | 15 | 5 | 1 | 4 | 5 |
  | 1 | 15 | 5 | 1 | 4 | 5 |
  | 2 | 15 | 5 | 1 | 4 | 5 |
  | 3 | 16 | 5 | 1 | 5 | 5 |
  | 4 | 33 | 5 | 18 | 5 | 5 |
  | 5 | 34 | 5 | 18 | 6 | 5 |
  | 6 | 55 | 24 | 18 | 6 | 7 |
  | すべての段階 | 56 | 24 | 18 | 7 | 7 |

  2026-12-02 のその日の P5.1 の作業（あらゆるキーの種類の連想配列、クラスのハンドルのキーと要素、オブジェクトが持つコンテナ、コンテナを持つエントリ、クラスのプロパティと仮想メソッドの引数としてのアンパック構造体、`process` クラス）の後に測りました（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-p51.json)）。連想配列と `std::process` はもう出てきません。アンパック構造体は、コンテナ（キューと連想配列）の要素と、パラメータ化されたクラスの仮想関数の戻り値（`uvm_queue#(T)::get`）です。箇所の数から、P5.1 が次に要るのは、組み込みのセマフォとメールボックス（15.3、15.4）、クラスのプロパティとしてのイベント（15.5）、アンパック構造体のコンテナです。

- **2026-12-02、すべての段階の最初の障害：** `src/base/uvm_policy.svh:51:19`、クラスのハンドルを添字とする連想配列。3 つの[連想配列の提案](p5-associative-arrays-proposal.ja.md)（[クラスのハンドル](p5-associative-class-handles-proposal.ja.md)、[エントリへの参照](p5-associative-entry-references-proposal.ja.md)）と、マトリクス `gen_associative_methods_matrix.py`、`gen_associative_class_matrix.py`、`gen_associative_entry_matrix.py` で直しました。その作業の前に各段階が出会ったもの全体の表（[記録](../measurements/2026-12-02/uvm-unsupported-places.json)）：

  | 段階 | 箇所 | 連想配列 | `std::process` | `std::semaphore` | `std::mailbox` | クラスのイベントのプロパティ | そのほか |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 43 | 34 | 8 | 0 | 0 | 0 | 1 |
  | 1 | 88 | 41 | 41 | 1 | 0 | 4 | 1 |
  | 2 | 54 | 34 | 19 | 0 | 0 | 0 | 1 |
  | 3 | 88 | 41 | 41 | 1 | 0 | 4 | 1 |
  | 4 | 134 | 45 | 79 | 4 | 1 | 4 | 1 |
  | 5 | 98 | 45 | 41 | 1 | 6 | 4 | 1 |
  | 6 | 108 | 62 | 32 | 5 | 1 | 5 | 3 |
  | すべての段階 | 176 | 62 | 92 | 8 | 6 | 5 | 3 |

  「そのほか」は、`string` のメンバーを持つアンパック構造体の型（`uvm_printer.svh:339`、`uvm_reg_model.svh:373`）と、連想配列の要素の型（`uvm_reg_map.svh:130`）です。したがって P5.1 の仕組みは、箇所の多い順に、`process` クラス（9.7）、連想配列（7.8、7.9）、組み込みのセマフォとメールボックス（15.3、15.4）、クラスのプロパティとしてのイベント（15.5）、2 つのアンパック構造体の型です。

## 次にすること

障害に出会う段階はありません。代表の組の 31 本と RTL テスト 14 本のうち 12 本が、両方のシード、両方の層で一致し、残る RTL テスト 2 本は固定版のライブラリが計算するとおりに書きます（[2026-12-05](#rtl-tests)）。代表の組と RTL テストのほかの kirimasim-uvm-tests のテストは、ここでは全体としては流しておらず、その実行は [P5 の終わり](p5-exit.ja.md#left-for-later)で後回しにしました。PERFORMANCE 2 の UVM の負荷は、P5 の終わりとともに扱います。
