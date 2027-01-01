# ほかのシミュレータのほうが進んでいる機能

[English](feature-gaps.md) · 英語版が正本です。日本語版はそれに従い、食い違うときは英語版が優先します。

日付：2026-12-24。対象は kirimasim 0.7.2（`67fd1147f`）。これは調査の記録で、初めに [0.7.6 での更新](#update-0-7-6)を載せています。[概要](#概要)から後は、2026-12-24 の時点のままです。最後の[進める順序](#進める順序)は **2026-12-24 に承認**されました。

<a id="update-0-7-6"></a>

## 0.7.6 での更新（2027-01-01）

ほかのシミュレータが合格し、kirimasim が合格しないテストは **36 本**です。0.7.2 の調査では 786 本でした。UVM のテスト集でも、期待値との一致数が最も多くなりました。

| シミュレータ | 合格（22,951 本中） | kirimasim が不合格で、合格した本数：調査時 → 現在 | kirimasim だけが合格した本数 |
| --- | ---: | ---: | ---: |
| kirimasim | 22,857 | — | — |
| Lyra `83528170` | 20,162 | 521 → 16 | 2,711 |
| Xezim 0.12.0 `aeb82d38` | 18,551 | 440 → 24 | 4,330 |
| Icarus Verilog 14.0 devel `3d9bdcc` | 13,103 | 115 → 6 | 9,760 |
| Verilator 5.055 devel `fbe7eba7` | 11,898 | 223 → 14 | 10,973 |

[2027-01-01 の夜間測定](https://github.com/kurochan001/kirimasim-tests/tree/90687317447feb368224b81b82c3db3d04853a34)の結果で、Linux、テスト集 `ecfba78` によります。測った kirimasim は `cca53658` で、0.7.6 との違いはバージョン番号だけです。テスト集は調査時より 49 本多く、ほかのシミュレータも新しい版です。

### 残る 36 本

| 内容 | テスト | 合格するシミュレータ |
| --- | ---: | --- |
| VPI：アプリケーションが `$save` と `$restart` のファイルに残すデータ | 6 | Xezim |
| キューと動的配列に依存する `always_comb` と `always_latch` | 4 | Verilator、Lyra、Xezim |
| ライブラリマップファイルとライブラリの順序。kirimasim には 0.7.6 から `--libmap` と `-L` がありますが、テスト集の実行スクリプトがまだ渡していません | 4 | Verilator、Xezim |
| `svdpi.h` と `vpi_user.h` のマクロと宣言 | 4 | Verilator、Lyra |
| covergroup：ビンの一部の関数と集合の式、拒否すべき不正な呼び出し 1 本 | 3 | 4 つとも 1〜2 本ずつ |
| `real` のランダム変数 | 2 | Xezim |
| 副作用のある関数を使う `iff` | 2 | Icarus Verilog、Lyra、Xezim |
| `vectored` のネットの選択 | 2 | Icarus Verilog、Verilator、Xezim |
| 1 本ずつ：`alias` で結んだ名前、`ref static` 引数を通した `force`、`$setuphold` の追加の条件、空の SDF 設定ファイル、クラスの項目の修飾子、ハンドルのイベント制御、`disable` を確認する DPI-C 関数、動的な選択への `$fread`、Icarus Verilog の `$simtime` | 9 | 1〜3 つ |

### 0.7.6 の UVM の結果

| シミュレータ | 測定日 | 一致 | 割合 |
| --- | --- | ---: | ---: |
| kirimasim `60bc8211` | 2026-12-31 | 2,376 | 84.0% |
| Lyra `3bdf49ae` | 2026-12-31 | 2,367 | 83.7% |
| Verilator 5.054 | 2026-12-31 | 2,351 | 83.3% |
| Xezim 0.12.0 `aeb82d38` | 2026-12-31 | 2,296 | 81.2% |
| iverilog-uvm `d199cc16` | 2026-12-31 | 2,254 | 79.7% |

[結果](https://github.com/kurochan001/kirimasim-uvm-tests/blob/891c2f16d9dfebe103d3ee8f56681afae3fb5b9d/README.ja.md)は、UVM 2020.3.2、DPI なしのものです。テスト集の版が違うので、小さな差に大きな意味はありません。[3 つの書き方](#uvm)で止まるテストは、kirimasim にはもうありません。未対応の 61 本は、すべて DPI が必要なテストです。

### 0.7.6 のツールの機能

| 機能 | 状態 |
| --- | --- |
| 最上位のパラメータの上書き | 0.7.3 から `-GW=5` |
| 拡張 VCD | 0.7.4 から `$dumpports` |
| 古い予約語の範囲でファイルを読む | 0.7.6 から `--keywords=1364-2005+*.v` |
| 途中で止めて値を調べ、続ける | 0.7.6 から一部だけ。`--stop=suspend` は `$stop` で止まり、`continue` で続けますが、値は表示できません |
| 保存と再開、UPF、SAIF、単体で動く実行ファイル、SystemC、`$deposit` | なし |

Ibex で CoreMark を 1 回実行する時間は、2 値で kirimasim 0.7.5 の native が 1.44 秒、Verilator 5.054 が 0.11 秒です（[結果](../BENCHMARKS.ja.md#ibex-0-7-5)）。

## 概要

- **言語機能と VPI：** kirimasim は、[kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) の合格数で Icarus Verilog、Verilator、Lyra、Xezim を上回ります。それでも、**4 つのどれかが合格し、kirimasim が合格しないテストが 786 本**あります。多いのは、アサーション、tagged union、複数の信号をまとめたポート、checker、制約です。
- **UVM：** 合格数は Lyra（2,359）と Verilator（2,351）が kirimasim（2,316）を少し上回ります。Verilator か Xezim が合格し、kirimasim が未対応で止まるテストは 58 本です。うち 57 本は、足りない 2 つの書き方のどちらかで最初に止まります。
- **ツールの機能：** ほかのツールには、コマンドラインからのパラメータの上書き、シミュレーションの保存と再開、途中で止めて値を調べる操作、電源設計（UPF）、SAIF の出力、単体で動く実行ファイルの作成があります。今の kirimasim には、どれもありません。

## テストの結果

| シミュレータ | 合格（22,902 本中） | kirimasim が不合格で、合格した本数 | kirimasim だけが合格した本数 |
| --- | ---: | ---: | ---: |
| kirimasim 0.7.2 | 21,511 | — | — |
| Lyra `bf6ca2bb` | 19,807 | 521 | 2,225 |
| Xezim 0.11.8 `a3a3ff9e` | 17,545 | 440 | 4,406 |
| Icarus Verilog 14.0 devel `eb2f75a2` | 12,834 | 115 | 8,792 |
| Verilator 5.055 devel `f838e6bb` | 11,875 | 223 | 9,859 |

「だけが合格」は、その行のシミュレータとの 1 対 1 の比較です。このテスト集は kirimasim のプロジェクトのものなので、kirimasim に有利な偏りがあり得ます。ほかの制限は[数え方](#数え方)にあります。

## 足りない言語機能と VPI

![kirimasim が合格しないテストの機能別の本数と、そのうちほかのシミュレータが 1 つ以上合格する本数。](../diagrams/feature-gaps-2026-12-24.ja.svg)

中央の 4 列は、kirimasim が合格しないテストのうち、各シミュレータが合格した本数です。

| 機能 | テスト | Icarus | Verilator | Lyra | Xezim | 計画 |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| VPI：オブジェクト、定数、関数 | 407 | 12 | 15 | 0 | 37 | [#265](https://github.com/kurochan001/kirimasim/issues/265)〜[#273](https://github.com/kurochan001/kirimasim/issues/273) |
| 並行アサーション：ほかの形のクロック、複数クロック、非同期の打ち切り | 144 | 2 | 42 | 78 | 50 | [P16](p16-assertions-language-plan.ja.md) の M1、M3、M5、M6 |
| checker | 104 | 0 | 51 | 0 | 52 | P16 の M4 |
| tagged union とパターン照合 | 98 | 1 | 1 | 95 | 16 | 手順 5 |
| `with` 付きの streaming と、その他の streaming | 78 | 1 | 1 | 5 | 3 | 手順 5 |
| `.p({a, b})` のように複数の信号をまとめたポート（67）と、modport のメソッド（9） | 76 | 66 | 1 | 74 | 70 | 手順 5 |
| 制約：`sum` と `product`、`disable soft`、関数呼び出しなど | 73 | 3 | 25 | 62 | 45 | 手順 5 |
| 連想配列：`[*]`、既定値付きのパターン、構造体のキー | 59 | 10 | 23 | 57 | 24 | 手順 5 |
| 型のない mailbox、弱参照、unpacked union など | 55 | 0 | 8 | 45 | 34 | 手順 5 |
| ユーザー定義の nettype と `interconnect` | 45 | 1 | 2 | 2 | 24 | [#274](https://github.com/kurochan001/kirimasim/issues/274) |
| covergroup：`real` の coverpoint、継承、ブロックイベントなど | 36 | 3 | 1 | 27 | 8 | 手順 5 |
| `$coverage_control` などのカバレッジ関数 | 28 | 0 | 1 | 1 | 17 | [#269](https://github.com/kurochan001/kirimasim/issues/269) |
| 拡張 VCD（`$dumpports`） | 24 | 0 | 0 | 17 | 6 | [2026-12-25 に完了](../spec/WAVEFORM.ja.md) |
| DPI-C：引数の型の追加 | 18 | 0 | 10 | 15 | 3 | 手順 5 |
| 小さな 8 分類 | 146 | 16 | 42 | 43 | 51 | 一部は手順 5 |

「手順 5」は、[未対応を減らす計画](unsupported-reduction-plan.ja.md#手順)で、これらの分類を 1 つずつ進める手順です。その中の順序はまだ決まっていません。

- **VPI は最も本数が多い分類ですが、ほかのシミュレータもほとんど合格していません。** 346 本では、kirimasim の `vpi_user.h` か `sv_vpi_user.h` に名前が足りず、C のコードをコンパイルできません。
- **`with` 付きの streaming は、どのシミュレータも弱い機能です。** 78 本のうち、ほかのシミュレータが合格するのは 7 本だけです。

## UVM

[kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) の結果です。測定日とテスト集の版が違うので、小さな差に大きな意味はありません。

| シミュレータ | 測定日 | 合格 | テスト |
| --- | --- | ---: | ---: |
| Lyra | 2026-12-05 | 2,359 | 2,826 |
| Verilator 5.054 | 2026-12-20 | 2,351 | 2,821 |
| kirimasim 0.7.1 | 2026-12-22 | 2,316 | 2,829 |
| Xezim 0.11.8 | 2026-12-22 | 2,256 | 2,829 |
| iverilog-uvm（Icarus Verilog の派生版） | 2026-12-22 | 2,251 | 2,829 |

kirimasim が未対応とする 132 本のうち、58 本は Verilator か Xezim が合格します。0.7.2 と UVM 2020.3.2 で実行し直しても、58 本すべてが止まりました。

| テスト | 止まる原因 | 例 |
| ---: | --- | --- |
| 33 | 連想配列のパターンの既定値。`uvm_sequence_library` が使っています | `int m[string] = '{default: 0};` |
| 24 | `pre_randomize` を定義した基底クラスがないときの `super.pre_randomize()` | — |
| 1 | 64 ビットより広い `rand` 変数 | `UVM_REG_DATA_WIDTH=96` |

## ツールの機能

| 機能 | 持っているシミュレータ | kirimasim |
| --- | --- | --- |
| コマンドラインから最上位のパラメータを上書き | Icarus Verilog（`-Pt.W=5`）、Verilator（`-GW=5`）、Xezim（`-gW=5`） | 0.7.2 にはなし。次の版に入れることを[承認済み](parameter-override-proposal.ja.md) |
| 古い予約語の範囲でファイルを読む（`bit` を名前に使えるようにする） | Icarus Verilog（`-g2005`）、Verilator（`--default-language 1364-2005`）、Xezim（`.v` ファイル、`--keywords`） | ソースに `` `begin_keywords `` を書いた場合だけ |
| シミュレーションの保存と再開 | Xezim（[チェックポイント](https://github.com/aionhw/xezim/blob/7fdc1905d1ade920fa5c52fb148d969f4c395dc8/docs/user-guide.md#checkpoints)）、Verilator（[`--savable`](https://verilator.org/guide/latest/simulating.html)） | [P11](p11-checkpoint-triage-plan.ja.md) で提案中。`$save` は未対応 |
| 途中で止めて値を調べる | Icarus Verilog（対話式：[`$stop`、`vvp -s`](https://steveicarus.github.io/iverilog/usage/vvp_debug.html)）、Xezim（ソケット経由：[`--control`](https://github.com/aionhw/xezim/blob/7fdc1905d1ade920fa5c52fb148d969f4c395dc8/docs/command-line.md)） | [P9](p9-simulation-control-plan.ja.md) で提案中（Python からの制御） |
| 電源設計（IEEE 1801 UPF） | Xezim（[ガイド](https://github.com/aionhw/xezim/blob/7fdc1905d1ade920fa5c52fb148d969f4c395dc8/docs/upf-guide.md)） | 計画なし |
| 消費電力の見積もりに使う SAIF の出力 | Verilator（`--trace-saif`） | 計画なし |
| Windows | Icarus Verilog（[MSYS2 か Cygwin](https://steveicarus.github.io/iverilog/usage/installation.html)） | [未確認](../FAQ.ja.md) |
| 設計を単体で動く実行ファイルにする | Verilator（`--binary`）、Lyra（[`lyra build`](https://github.com/hankhsu1996/lyra/blob/f793ad72451bc82e4d5f6c15b1daeae874e8e499/README.md)） | 計画なし。`lib-create` で DPI-C ライブラリは作れます |
| SystemC のモデル、中身を隠したライブラリ | Verilator（`--sc`、`--protect-lib`） | 計画なし |
| `$deposit`（規格にはない） | Icarus Verilog、Xezim | 計画なし。未対応と報告します |

**速度**は機能ではありませんが、選ぶときには重要です。Ibex で CoreMark を 1 回実行する時間は、2 値で Verilator が 0.10 秒、kirimasim の native が 5.96 秒です（[結果](../BENCHMARKS.ja.md#ibex-2026-12-23)）。`--sim-threads` を使っても、[Ibex と CVA6](../measurements/2026-12-23/native-parallel/README.ja.md) では、ほかのスレッドに移った処理はほとんどありませんでした。

## 進める順序

1. **UVM を止めている 2 つの書き方。** UVM のテスト 57 本が先へ進みます。同じ日にさらに調べると、`uvm_sequence_library` にはあと 3 つの書き方も必要でした（[提案](uvm-library-forms-proposal.ja.md)）。
2. **複数の信号をまとめたポート**（67 本）。Icarus Verilog、Lyra、Xezim は対応しています。2026-12-24 に対応しました（[提案と結果](multi-signal-ports-proposal.ja.md)）。
3. **tagged union とパターン照合**（98 本）。1 つの仕組みです。2026-12-24 に対応しました（[提案と結果](tagged-unions-proposal.ja.md)）。
4. **P16 の残り：** アサーションと checker（248 本）。2026-12-24 に完了しました（[終了記録](p16-exit.ja.md)）。
5. **VPI。** #265〜#273 に分けて進めます。[オブジェクトモデル](vpi-object-model-proposal.ja.md)を土台にします。最初の 2 部品は 2026-12-24 に終わりました。
6. **ユーザー定義の nettype と `interconnect`**（45 本）。nettype は、構造体のネットとともに 2026-12-25 に対応しました（[提案と選択](nettypes-proposal.ja.md)）。`interconnect` のネットも、続けて対応しました（[記録](interconnect-proposal.ja.md)）。

パラメータを上書きするオプションは小さく、上のどれにも依存しないので、いつでも入れられます。[CLI.ja.md](../spec/CLI.ja.md) の改定が必要です（[提案](parameter-override-proposal.ja.md)）。

[計画](unsupported-reduction-plan.ja.md#手順)では P16 が先でしたが、この順序では 1〜3 を P16 より先に進めます。`with` 付きの streaming と UPF は、必要とする人が現れるまで待てます。どの段階も、それぞれの提案から始めます。

先へ進んだテストが別の書き方で再び止まることもあるので、これらの本数は合格を約束するものではありません。

## 数え方

- **テスト：** [2026-12-23 の夜間測定](https://github.com/kurochan001/kirimasim-tests/tree/b4b3a8e863ed623170922027c16803a1751ea014)、テスト集は `bf2a0a8`、Linux。5 つのシミュレータが同じ 22,902 本を実行しました。
- **kirimasim 0.7.2：** 夜間測定の版は 0.7.1（`053feadaa`）でした。合格しなかった 1,391 本を 0.7.2 で macOS（arm64）上で実行し直し、合格したものはありませんでした。合格していたテストは、Linux では実行し直していません。別に macOS でテスト集を実行した比較では、`cc321c7e0` と 0.7.2 で結果の変わったテストはありませんでした。
- **分類：** 各テストは、kirimasim が最初に報告した書き方で 1 回だけ数えます。自動生成したテストには、ビット幅や置き場所だけが違うものが多くあります。本数は、実際の設計でよく使われるかどうかを表しません。
- **不正な入力：** 786 本のうち 14 本は、不正な入力を拒否することを確かめるテストです。
- **ツールの機能：** 2026-12-24 に読んだ公式文書によります。Icarus Verilog 14.0 devel と Verilator 5.054 は手元でも実行し、`$deposit`、`$save`、`$dumpports`、パラメータのオプション、古い予約語、`vvp` の対話操作、Verilator のオプション一覧を確かめました。
- **クリーンルーム：** Icarus Verilog、Verilator、Xezim のソースコードは読んでいません。

## 未確認

- Lyra と Xezim は手元で実行していません。両者の列は、夜間測定と公式文書によります。
- Verilator の文書は開発版 5.055 のもので、リリース版のものではありません。
- README にない Lyra の機能（波形、SDF、パラメータのオプションなど）。
- Verilator と Xezim が Windows で動くかどうか。読んだ範囲の文書には書かれておらず、Xezim の DPI ガイドにあるのはライブラリの説明だけです。Lyra をビルドできるのは x86-64 の Linux だけです。
