# P4 の柱 2・3 とテストの突き合わせ

[English](p4-pillars-2-3-coverage.md) · 2026-12-01。最初の版は `6703a5b0` のコードとテストを読んだ結果だった。この版では、足りなかった点を埋めるために書いたテストと、それで分かったことを加えた。

[P4 の受入条件](p3-p7-roadmap-revision.ja.md#新-p4-の範囲と受入テスト)の 2a、2b、3a〜3c をテストと比べる。ファイル名を示さないテストは[静的アイランドの CLI 回帰テスト](../../tests/cli/run_static_islands_tests.py)の関数である。新しい検査は、その回帰テストが実行する [`check_p4_comb_observation.py`](../../tests/cli/check_p4_comb_observation.py) と、[生成アイランドのホスト](../../tests/context/emitted_island.cpp)の `fusion-host` モードにある。

## 現在の融合の選び方

- **束縛時**（`src/vm/vm.cpp` の `prepareCombGroup`）。次のいずれかがあれば、VM は設計全体で融合をしない。VPI、グリッチ波形、サブルーチン、強度ノード、module path、外部オブジェクト。2 つ以上の島、SCC のメンバー。島の `comb` メンバー、`initial`、静的初期化以外のプロセス。中間信号を参照する `initial`。メンバーが 2 未満か 64 超。出力が 64 ビット以下の整数変数全体でない。本体が `--max-steps` を超えうるメンバーは生成しないので、その場合も領域は束縛されない。
- **一括評価ごと**（`src/kernel/sim.cpp`）。VPI、グリッチの記録、有効なイベント NBA、保持中（force）のスロット、clocking、観測世代の変化、モニター、module path では従来経路に戻る（`observer_fallbacks`）。キュー、フェーズ、競合の条件でも戻る（`scheduling_fallbacks`）。`--max-wall-time` は融合を止める。
- **NBA をまとめて発行する仕組みはまだない。** `--report-fusion` の `nba_runs` は 0 固定で、融合するメンバーは `comb` プロセスだけである。

仕様はこれらの条件を分類として記している（CODEGEN_SPEC の P4 節、SCHEDULER_SPEC、RUNTIME_ABI 4.2、CLI.md の `--report-fusion`）。上の具体的な条件（島は 1 つ、`comb` と `initial` だけ、実時間の上限、force したスロット）は仕様に見つからなかった。

## 新しいテストで分かったこと

`check_p4_comb_observation.py` は、4 メンバーの領域 1 つ（中間の入力、ファンアウト、2 ビットだけを読む消費側、X と Z）を、VM、native、`--tier-check` 付きの native で、両方の状態モードで実行する。どの場合も、出力、終了コード、全信号の VCD、9 つの論理カウンタを VM と比べ、`--report-fusion` が示す経路を確かめる。

- **中間信号の静的な観測者があると、設計全体が従来経路に残る。** `always @(mid)`、`always @(mid iff gate)`、`always @(edge mid[3])`、`initial forever @(mid)`、2 ns から中間信号を待ち始める `initial`、`$monitor`（`postponed` プロセス）のどれでもそうなる。観測者は、4 状態モードの X も含めてすべての遷移を VM と同じ順で出力する。
- **設計内からの force/release と、VPI プラグインも、束縛時に融合をやめる。** 中間信号、最後の出力、入力への force を試した。force はどれも `override` プロセスで、`comb` メンバーではない。中間信号の変化をすべて出力し、そのあと force と release をする VPI プラグインは、どの経路でも VM と同じ値を見る。
- **波形出力では融合が続く。** `$dumpvars` を時刻 0 でも 2 ns でも、領域は融合し、VCD は VM と一致する。直接の書き込みのあとも、中間信号はタイムスロット末の標本どおりの値を持っている。
- **実行中に付く観測者では、一括評価ごとに従来経路に戻る。** 2 ns から始める `@(posedge result[0])` と `forever @(result)` は、融合した一括評価のあとに `observer_fallbacks` を立てる。`iff` のガードはガード用サブルーチンなので、`@(result iff gate)` は束縛時に融合をやめる。
- **時刻 0 の一括評価は従来経路をとる**（スケジューリングによる戻りが 1 回）。同じ刺激のあとの一括評価は融合する。プロセスが終わるステップの一括評価も従来経路をとる。終わったプロセスの通知が残っているためである。
- **終了。** 入力を変えたステップの `$finish` は一括評価の前に終わる。`#0` のあとの `$finish` は、融合した一括評価をちょうど 1 回終えてから終わる。`--max-steps` は 1 回の起動の命令数の上限である（CLI.md 2.6）。すべての起動が収まる最初の上限より小さい値では、VM はコード 5 で止まり、束縛は領域を辞退している。その上限からは領域が融合する。融合した一括評価の途中で上限に当たることはない。
- **融合中のホストからの force。** `fusion-host` モードは、融合するモデルと VM のモデルを `vm::Model` で動かし、中間信号を `Scheduler::vpiForce`（VPI が使う入口）で force と release する。スロットを保持している間、一括評価は従来経路をとり、メンバーの出力はすべて VM とワード単位で一致する。別の Context の 2 つ目の融合モデルは、その間も融合を続ける。**release のあと、最初の Context は二度と融合しない。** `heldOf_` は最初の force で確保され、空に戻らないので、一括評価ごとの判定が真のままになる。結果は正しく、代償は残りの実行が従来経路になることである。
- **キャッシュの再利用。** `comb_chain` では、状態モードごとに通常用と照合用のバイナリを 1 回ずつ作って再利用し、どちらのモードでも融合し、互いのバイナリを作り直さない。

ミュータントで 2 つの検査を確かめた（`tools/mutants.py`）。実行中に付いた観測者を無視して融合すると、観測者の出力が 1 行欠ける。保持中のスロットを無視して融合すると、ホストのモデルのメンバー出力が VM と食い違う。

## 受入条件ごとの対応

| 項目 | テスト | 判定 | 残るもの |
| --- | --- | --- | --- |
| 2a 観測者のあり・なし | `combinational_group`。`check_p4_comb_observation.py` の静的な観測者、波形、VPI の場合 | 満たす | `--report-fusion` は辞退した設計を空の領域一覧として示すだけで、理由を示さない。 |
| 2b 中間信号への force/release・VPI | `check_p4_comb_observation.py` の force と VPI の場合。`fusion-host` | 満たす | 最初の force のあと、その Context は二度と融合しない（結果の誤りではなく代償）。 |
| 3a 非巡回区間の融合 | `combinational_group`、`fusion_repeated_writes`、`fusion_check_cache`。時刻 0 の場合 | 満たす | 時刻 0 の一括評価は融合しない。仕様は「時刻 0 の入口を保つ」と求めるが、その一括評価を融合すべきかは書いていない。融合できる領域は 1 つの設計で 1 つ。 |
| 3b 観測と終了 | `combinational_group`。後から付く観測者、`$finish`、`--max-steps` の場合 | おおむね | 融合した一括評価の途中の割り込みは試していない。一括評価は生成コードの 1 回の呼び出しで、カーネルは割り込みをそのあとで受け取る。 |
| 3c 連続発行区間の NBA | `mixed_wait_order`、`aligned_clocked_writes`、`tests/unit/nba_payload_test.cpp` | なし | まとめて発行する仕組み（CODEGEN_SPEC の「クロック付きメンバーの遅延 0 の NBA を連続区間でまとめる」）が未実装。 |

全体として、独立した 2 つの Context での融合は `fusion-host` が、4 状態でのキャッシュ再利用はキャッシュの場合が確かめる。SCC は 3 経路で試しているが（`scc_iterations`、`scc_equal_writes`）、束縛時に辞退するので融合しない。

## 残るもの

1. 3c：クロック付きメンバーの NBA をまとめて発行する仕組みを実装し、発行順、反映順、観測位置のマトリクスを作る。新しい実装なので、着手前に範囲を決める必要がある。
2. 3b：融合した一括評価の途中で届く割り込み。
3. 任意：`--report-fusion` に辞退の理由を出すことと、release のあとに再び融合すること。どちらも結果の正しさには要らない。
