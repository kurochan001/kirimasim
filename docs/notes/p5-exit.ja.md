# P5 の終了：テストベンチの機能、その根拠と計測

[English](p5-exit.md) · 英語版が主で、この日本語版はそれに従う。両者が食い違うときは英語版が優先する。

2026-12-05、終了候補 `7ce341c4`。P5 の終了（[計画の 2 節](p5-plan.ja.md#exit)と「P5 の終了」）の根拠をまとめた記録で、[P4](p4-exit.ja.md) と同じく、保守者はこれをもとに P5 の完了を判定する。この記録自体は `docs/spec/` を変えない。これが片付ける UNSPECIFIED_BEHAVIOR と SCHEDULER_SPEC の行は、保守者の承認のもと同じコミットで変わる。

## 条件

| 条件（計画の 2 節） | 根拠 | 状態 |
| --- | --- | --- |
| 各マイルストーンの根拠と計測 | 下の[マイルストーン](#milestones)と[計測](#measurements) | 満たした |
| P5.1 は確認点 C で終わる | 0.4.1（2026-12-04）で、kirimasim-uvm-tests の短いセット 31 件（確認点 A、B、C のテストを含む）がシード 1 と 73、両方の層で一致した。macOS と Linux arm64 のそれぞれで 124 回（[記録](../measurements/2026-12-04/p5-uvm-sensitivity-platforms.json)）。2026-12-05 も macOS で 124 回中 124 回一致（[記録](../measurements/2026-12-05/p5-uvm-rtl-and-short-sets.json)） | 満たした |
| 必須テスト（`cb/input_sample_1step` と `context_resume_thread` を含む）がすべて通る | TEST_SUITE の一覧は Linux と macOS の CI で走る。`context_resume_thread` は P5.2 から CTest のテスト（`tests/context`）。`cb/input_sample_1step` はスイートで走り、native の層でも期待どおりの出力を出した（`7ce341c4` で確認）。この記録を加えるコミットについて、macOS のローカル CI と Linux・macOS の GitHub CI がこれらを走らせる。0.5.0 のタグはその実行が通ってから付ける | その実行が通れば満たす |
| UVM：正しさ、各機能を有効・無効にしたときの時間、トランザクションあたりの時間 | 正しさ：短いセット、RTL テスト 14 件中 12 件（残る 2 件は固定したライブラリが計算するとおりに出力する）、DPI-C のフィクスチャ 61 件中 57 件（[立ち上げのノート](p5-uvm-bringup.ja.md)）。時間：[計測](#measurements) | 計測した。関門になるのは P7（PERFORMANCE 2） |
| RTL の追跡 | Ibex、CVA6、固定 25 は [RTL の追跡](#rtl-tracking) | 報告した。目標は P5 の条件ではない |
| Verilator と比べた sv-tests | [決定 12](#decisions)：macOS で 344 件中、kirimasim 283、Icarus 210、Verilator 321。Verilator と同じ定義を渡すと kirimasim は 316 | 決めた：記録し、条件にはしない |

計画が終了に挙げる項目：

1. **必須テストがすべて Linux と macOS で通る**：上の表の 3 行目。
2. **決定 12 が定めるとおりの、Verilator と比べた sv-tests の件数**：[決定 12](#decisions)。
3. **計測を 1 つの表に、ライセンスを確かめた UVM の負荷**：[計測](#measurements)と[決定 16](#decisions)。
4. **両言語の README、マニュアル、CHANGELOG と、リリース 0.5.0**：この記録のコミットと、それに続くリリースで。

<a id="milestones"></a>

## マイルストーン

| マイルストーン | 完了の条件（計画の 4 節） | 根拠 |
| --- | --- | --- |
| P5.0・棚卸し | 台帳つきのノートが両言語で `main` にある。行列が CI で通る。ライセンスの行が埋まる。順序が確認されるか、変更が提案される | 台帳つきの[立ち上げのノート](p5-uvm-bringup.ja.md)。台帳は今「なし：短いセットのテストはすべて一致」。`tools/gen_static_reach_matrix.py` の `--check` は CTest にあり、そのセルは `tests/suite/` にある。uvm-core 2020.3.1 を Apache-2.0 のもとで外部テストに使うことは 2026-12-03 に承認された。順序は 2026-12-02 に改めた（P5.3 を P5.2 の前に） |
| P5.1・最小の UVM | A と B の後、確認点 C のテストがシード 1 と 73 で一致する。台帳がステージ 2 から 4 の最初の障害を示す | 上の 0.4.1。台帳には、どのステージの短いセットにも障害が残っていない |
| P5.2・DPI-C | 往復の行列が Linux と macOS で通る。`context_resume_thread`。kirimasim-uvm-tests の DPI-C テスト（P5.6 まで追跡するものを除く）。計測 | macOS と Linux arm64 のそれぞれで、エクスポート関数の設計 61 件を 488 回、C からの呼び出し 12,192 回。エクスポートタスクの設計 32 件を 256 回。インポートタスク（状態、書き戻し、スコープ）の設計 30 件を 240 回（[エクスポート](p5-uvm-bringup.ja.md#exports-and-ordering)、[タスク](p5-uvm-bringup.ja.md#coverage-and-export-tasks)、[インポート](p5-uvm-bringup.ja.md#foreign-integration)）。`context_resume_thread` は通る。DPI-C のフィクスチャ 61 件中 57 件が両方の層と両方のシステムで一致し、残る 4 件（ベンダーの force の目印、フィールド名の正規表現、読めないパスへのエラー、終了回数）は kirimasim-uvm-tests が既知の差の中でライブラリを原因としている |
| P5.3・ランダム化 | RANDOMIZE_SPEC の分布のテストが、固定したシードで Linux と macOS、両方の層で通る。ステージ 4 の短いセットがランダム化で止まらない。計測 | 分布のフィクスチャをシード 1 と 73、両方の層で、各システム 64 回、両者で同じ出力（[記録](../measurements/2026-12-04/p5-random-distribution-platforms.json)）。ステージ 4 も他のステージとともに一致 |
| P5.4・アサーション | 棚卸しした CVA6 の構文が動く。演算子の行列が両方の層で通る。計測 | CVA6 の 22 か所（プロパティ 59 個）がすべて下ろされ、6 クロックにわたり両方の層で、ソースからも保存した SIR からも同じ数で動いた（[計画の P5.4](p5-plan.ja.md#p5-4)）。演算子の行列（497 セル、`tools/gen_sva_operator_matrix.py`）とクロッキングブロックの行列（787 設計、`tools/gen_clocking_matrix.py`）は VM、native の層、保存した SIR のいずれでも通る |
| P5.5・カバレッジ | カバレッジの行列が両方の層で通る。併合の規則をテストする。計測 | ビンの形、クロスの形、値の解決の行列が VM、native の層、保存した SIR で走る。`tests/cli/run_coverage_file_tests.py` が実際の結果ファイルを `tools/merge_coverage.py` で併合する |
| P5.6・VPI | VPI の行列が、名前を挙げたすべての領域のコールバックとともに通る。cocotb が記録した除外を除き Icarus 13.0 と同じ結果になる。何もしない VPI ライブラリを読み込んでも固定 25 が 10% の調査規則の内にある。計測 | すべての領域の時刻コールバック（259 件）、値と遅延モード（117 件）、オブジェクトと反復、ネット、解放、パック済みのビット、パラメータ（`tools/gen_vpi_*`）。cocotb 2.1.0：macOS と Linux arm64 のそれぞれで 60 回すべてが Icarus 13.0 と一致（決定 13：夜間ジョブ）。何もしないライブラリでの実行は [BENCHMARKS](../BENCHMARKS.ja.md#p56後のvpi2026-12-05) で調べた：`resolved_bus` は保持したネット書き込みの規則から、native の例は 2 版切り替えから来る |

<a id="measurements"></a>

## 計測

行に断りがなければ Apple M5 Max（論理 CPU 18）、macOS 27.2.1 arm64、Release。各記録がビルド、方法、マシンの負荷を示す。

| マイルストーン | 何を | 結果 | 記録 |
| --- | --- | --- | --- |
| P5.1 | 確認点 C のテストを UVM パッケージとともにソースからコンパイル。保存した SIR から実行 | 48.3 秒と 341 MiB。0.27 秒と 197 MiB | [FIFO の時間](../measurements/2026-12-04/p5-uvm-fifo-timing.json) |
| P5.1 | トランザクションあたりの時間（解析 FIFO の write と get、10,000 組、VM） | 3.83 µs | 同上 |
| P5.1 | VM インタプリタの自己時間の割合（標本） | トランザクションの実行の 26.8% | [プロファイル](../measurements/2026-12-04/p5-uvm-fifo-profile.json) |
| P5.1 | バイトコードの試行（決定 7） | 端から端までで最大 1.9% 速いだけで、10% の閾値に届かない | [比較](../measurements/2026-12-04/p5-uvm-bytecode-comparison.json) |
| P5.2 | CPU 秒あたりの DPI-C 呼び出し、VM と native | 459 万と 450 万。`pure` は 465 万と 470 万 | [BENCHMARKS](../BENCHMARKS.ja.md#dpi-c並行アサーション機能カバレッジ2026-12-04) |
| P5.2 | 同じ仕事を SV で、DPI-C なしと、何もしないライブラリありで | 1,450 万と 1,435 万。1,362 万と 1,348 万 | 同上 |
| P5.2 | インポートタスクの中断と再開 1 回（ファイバの実装、決定 9） | kirimasim 独自の切り替え 18.9 ns。Boost.Context 26.1 ns。スレッドの受け渡し 129.5 ns | [受け渡し](../measurements/2026-12-04/p5-fiber-handoff.json) |
| P5.3 | ステージ 4 のテストの `randomize() with`、毎秒の求解数、シード 73 | 両方の層で 957。最大 RSS 208〜217 MiB | [制約](../measurements/2026-12-04/p5-uvm-constraint-throughput.json) |
| P5.3 | Z3 のビルド（決定 11） | 8 ジョブで 101.6 秒、最大 RSS 559 MiB、アーカイブ 94.8 MB | [Z3 のビルド](../measurements/2026-12-04/p5-z3-build.json) |
| P5.4 | CVA6 の CPU 秒あたりのサイクル、59 プロパティなしとあり | 12,600 と 10,897（負荷 68〜91） | [スループット](../measurements/2026-12-04/p5-dpi-assertion-coverage-throughput.json) |
| P5.4 | プロパティ 1 つのときの CPU 秒あたりのクロックイベント、VM | なし 286 万。ブール式 141 万。`##[1:4]` 114 万。`\|-> ##[1:$]` 115 万 | [SVA のスループット](../measurements/2026-12-05/p5-sva-throughput.json) |
| P5.4 | クロッキングブロックの CPU 秒あたりの駆動と標本（出力 8、入力 8） | VM で 690 万、native で 730 万 | [クロッキング](../measurements/2026-12-05/p5-clocking-rate.json) |
| P5.4 | 仮想インタフェースとクロッキングブロックの前と後の kirimasim-uvm-tests の RTL テスト | 14 件中 0 件と 12 件 | [RTL テスト](p5-uvm-bringup.ja.md#rtl-tests) |
| P5.5 | CPU 秒あたりの `sample()` の反復、収集なしとあり、VM | 1,069 万と 186 万。最大 RSS の中央値 17.6 と 17.8 MiB | [カバレッジ](../measurements/2026-12-05/p5-coverage-sampling-throughput.json) |
| P5.5 | エッジで標本を取るカバーグループの CPU 秒あたりのクロックサイクル、なしとあり、VM | 299 万と 144 万 | 同上 |
| P5.6 | `cbAfterDelay` の連鎖、毎秒のコールバック | コールバック 1,000〜100,000 回で 270 万〜330 万 | [コールバックの速さ](../measurements/2026-12-04/p5-vpi-callback-rate.json) |
| P5.6 | 何もしない VPI ライブラリを読み込んだ固定 25、比の幾何平均 | VM で 1.05、native で 1.16。10% を超えた例は調査済み | [何もしない実行](../measurements/2026-12-05/p5-vpi-idle.json) |

<a id="rtl-tracking"></a>

## RTL の追跡

- **Ibex/CoreMark**（2026-12-04、`82056b45`）：4 状態 native は P4 開始時ビルドの 0.992 倍の時間。2 状態は 1 スレッドの Verilator 5.054 の **0.903%** で、目標の 1.40% に届かない（[記録](../measurements/2026-12-04/p5-ibex-tracking.json)）。
- **CVA6** の 2 状態 0.30% への追跡：P5 では Verilator と比べて計っていない。プロパティありとなしのスループットは上の表にある。
- **固定 25。** 2026-12-04 に、そのうち 7 件が開始時ビルド 0.4.0 の 1.16〜2.08 倍の時間を両方の層で要した（[記録](../measurements/2026-12-04/p5-rtl-fixed25.json)）。アロケータの変更のあるなしで同じソースを比べると、すべてがアロケータによるものだった（[比較](../measurements/2026-12-04/p5-rtl-allocator-comparison.json)）。`7847213c` から、Z3 入りの macOS のビルドはシステムの malloc を使っていた。Z3 の静的デストラクタが、mimalloc がプロセスの終わりの処理をした後に走るためである。`7ce341c4` は実行の終わりに Z3 のプロセス全体のメモリを解放し、mimalloc が再び malloc を置き換える。1 分間の負荷が 10 前後の VM での大まかな比較では、その後 `wide_arith`、`func_call`、`dyn_queue` はシステムの malloc のときの 0.48、0.57、0.88 倍の時間だった。0.4.0 と比べた固定 25 は、マシンが静かなときに 2026-12-04 の方法で測り直す。それまでは、7 件は上に報告したとおりとする。

<a id="decisions"></a>

## 終了で決まったこと

- **決定 7、バイトコードの試行。** インタプリタの自己時間の割合が 25% の閾値を超えたので試行した。端から端までの改善は 10% に届かず、VM は SIR を直接解釈し続ける。UVM の負荷の計測が変わったときにだけ、この決定を開き直す。
- **決定 12、sv-tests。** 「Verilator と同数以上」は P5 の条件にせず、PERFORMANCE 2 が追跡する目標のままとする。2026-12-05 に `7ce341c4` の macOS で、シミュレーションのテスト 344 件のうち kirimasim は 283 件、Icarus 14.0 devel（`04cc493`）は 210 件、Verilator 5.054 は 321 件に通った。同じ日の夜間ジョブでは Linux でも kirimasim は 283 件だった（[記録](../measurements/2026-12-05/p5-svtests-comparison.json)）。差 38 件のうち 28 件は UVM の章にある。sv-tests の Verilator の実行器はすべてのテストに `UVM_NO_DPI` を定義するが、TEST_SUITE は kirimasim に各テストの定義だけを渡すので、UVM の DPI-C のインポートが解決されず、実行はコード 2 で終わる。同じ定義を渡すと、kirimasim は UVM のテスト 37 件中 33 件に通り、全体で 316 件になる。そのとき Verilator だけが通る 21 件のうち、9 件は `randsequence`（18.17）を使う。3 件は失敗したアサーションの `$error` で実行が 0 以外のコードで終わることを期待し、kirimasim がそうするのは `--fail-on-error` のときだけである。残る 9 件は未対応の形で止まる：連想配列の代入パターン、配列のメソッド `index`、非パック配列の `shuffle`、非パックの共用体とタグ付き共用体、クラスのパラメータの中のメンバアクセス、シーケンスに対するイベント制御、`$dumpports`、副作用のある標本化オペランド。UVM ライブラリのテストに kirimasim にも同じ定義を渡すことは TEST_SUITE の起動方法の改訂になるので、後回しにする。
- **決定 16、PERFORMANCE 2 の UVM の負荷。** mbits-mirafra の AVIP 3 つで、どれも `LICENSE` ファイルのとおり MIT ライセンス：`apb_avip`（`main`、`b9e0f885`、2025-06-02）、`spi_avip`（`main`、`04d4c3ad`、2025-06-03）、`i3c_avip`（`production`、`1b0637b2`、2026-05-28）。同じグループの `axi4Lite_avip` にはライセンスファイルがなく、使わない。kirimasim で動くかは未確認で、P7 で計る。他のシミュレータの数値とは比べない（クリーンルーム）。

<a id="left-for-later"></a>

## 後回しにしたもの

どれも P5 の終了条件ではない。各提案は P5 の外の形を P6 に置いたが、[P6 計画](p6-parallel-execution-plan.ja.md)（提案中で未承認）は並列実行だけを扱う。そこで、下の各形はそれぞれ提案を要し、その計画が承認されるときに保守者が置き場所を決める。

- **アサーション（P5.4）：** 非同期の `accept_on` と `reject_on`、再帰プロパティ、複数クロックのシーケンスとプロパティ、手続きの中の並行アサーション、推論されたクロッキングの関数、`expect`、グローバルクロッキングの関数、`$past` のゲート式（[提案](p5-sva-proposal.ja.md)）。
- **クロッキングブロックと仮想インタフェース（P5.4）：** エッジのスキュー。グローバルクロッキングと `$global_clock`。`iff` のない 1 つの信号イベント以外のクロッキングイベント（仮想インタフェースを通す場合も）。非整数型、または動的・自動の記憶域のクロック変数。モードポート式。lint の警告 `kirima-comb-dynamic-read`。固定した slang が拒むクロック変数のメンバ選択への `##`（[提案](p5-clocking-vif-proposal.ja.md)）。
- **カバレッジ（P5.5）：** 実数のカバーポイントと許容範囲。`type_option.strobe = 1` と `distribute_first = 1`。コンストラクタ引数以外の変数を読むビン、`with` 節、集合式。定数でない実引数でビンが読むか、標本化イベントが読むコンストラクタ引数。標本化イベントのブロックイベント。`$load_coverage_db`。基底クラスのものを拡張する埋め込みカバーグループ。64 ビットより広いカバーポイントの `default` と遷移ビン（[提案](p5-coverage-proposal.ja.md)）。
- **VPI（P5.6）：** 文、force、assign、disable、クラスオブジェクト、大きさの変化、フレーム、スレッドのコールバック。開始、終了、コンパイルの終わり以外の動作と保存・再開のコールバック。`vpi_get_delays`、`vpi_put_delays`、`vpi_get_data`、`vpi_put_data` とタイミングチェック。VPI を通すクラスオブジェクト、キュー、動的配列と連想配列。39 節と 40 節のインタフェース。typespec（P8 M2）と、イントロスペクションと共有する 1 回のエラボレーション（P8 M1b）。スイッチ網の中のネットへの預け入れ。ポート、部分選択、`vpi_handle_by_multi_index`、文字列変数、構造体と共用体のメンバ、インタフェースとパッケージのスコープ、設計が呼ばないサブルーチン、`shortreal` の変数と引数。パックした集合体のメンバと次元（サブルーチンの引数でも、ベクタの型のまま）（[VPI_SPEC](../spec/VPI_SPEC.ja.md)）。VPI ライブラリを読み込むと、native の層は静的な島だけをコンパイルする。書き込みを VPI に報告する生成コードがあれば、その費用はなくなる。
- **ランダム化（P5.3）：** 計画の作業項目 2 が挙げた `randsequence`（18.17）と配列のメソッド `shuffle`（7.12.2）。
- **イベントとクラスの実行時：** `process` の `suspend` と `resume`。型パラメータのないメールボックス。`wait_order`、値として使うイベント（併合、比較）（UNSPECIFIED_BEHAVIOR D9、SCHEDULER_SPEC）。`--stats=json` の GC の回数と停止時間（J1）。ヌル参照のエラーにおける呼び出しの連鎖と名前（J2）。コンストラクタの中の仮想呼び出しの規則（J4：2026-12-05 には、その呼び出しは派生クラスのオーバーライドに届き、それが自分のプロパティの既定値を読んだ。規則とテストは書いていない）。`front` の `std::weak_reference`（J6。2026-12-25 に[対応](weak-reference-proposal.ja.md)）。DPI-C のシード関数（K6）。
- **UVM：** フィクスチャか固定したライブラリから差が来る DPI-C のフィクスチャ 4 件と RTL テスト 2 件（kirimasim-uvm-tests の既知の差に載っている）。レジスタ層と、短いセットの外の長いセット。
- **sv-tests：** UVM ライブラリのテストで、Verilator の実行器が渡す `UVM_NO_DPI` の定義を kirimasim にも渡すこと（TEST_SUITE の起動方法の改訂。[決定 12](#decisions)）。
- **slang：** 上流の `main` は `bins t[] = (1 => 2[->1]);` を新しい診断で拒むようになった。そのため `cli/coverage_bin_forms` は次の固定の更新に合わせる（失敗してよい夜間ジョブ `slang-main`）。
- **人による確認：** 145 件は P6 以降に移る（TEST_SUITE、2026-12-03 改訂）。145 件中 0 件済み。
- **目標：** Ibex の 2 状態は 1.40% へ、CVA6 は 0.30% へ。
