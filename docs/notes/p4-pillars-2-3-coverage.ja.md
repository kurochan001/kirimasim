# P4 の柱 2・3 と既存テストの突き合わせ

[English](p4-pillars-2-3-coverage.md) · 2026-12-01、`6703a5b0` のコードとテストを読んだ結果。このノートのために実行したものはない

[P4 の受入条件](p3-p7-roadmap-revision.ja.md#新-p4-の範囲と受入テスト)の 2a、2b、3a〜3c を既存のテストと比べる。ファイル名を示さないテストは[静的アイランドの CLI 回帰テスト](../../tests/cli/run_static_islands_tests.py)の関数である。

## 現在の融合の選び方

- **束縛時**（`src/vm/vm.cpp` の `prepareCombGroup`）。次のいずれかがあれば、VM は設計全体で融合をしない。VPI、グリッチ波形、サブルーチン、強度ノード、module path、外部オブジェクト。2 つ以上の島、SCC のメンバー。島の `comb` メンバー、`initial`、静的初期化以外のプロセス。中間信号を参照する `initial`。メンバーが 2 未満か 64 超。出力が 64 ビット以下の整数変数全体でない。
- **一括評価ごと**（`src/kernel/sim.cpp`）。VPI、グリッチの記録、有効なイベント NBA、保持中（force）のスロット、clocking、観測世代の変化、モニター、module path では従来経路に戻る（`observer_fallbacks`）。キュー、フェーズ、競合の条件でも戻る（`scheduling_fallbacks`）。`--max-wall-time` は融合を止める。
- **NBA をまとめて発行する仕組みはまだない。** `--report-fusion` の `nba_runs` は 0 固定で、融合するメンバーは `comb` プロセスだけである。

仕様はこれらの条件を分類として記している（CODEGEN_SPEC の P4 節、SCHEDULER_SPEC、RUNTIME_ABI 4.2、CLI.md の `--report-fusion`）。上の具体的な条件（島は 1 つ、`comb` と `initial` だけ、実時間の上限、force したスロット）は仕様に見つからなかった。

## 受入条件ごとの対応

| 項目 | テスト | 判定 | 足りないもの |
| --- | --- | --- | --- |
| 2a 観測者のあり・なし | `combinational_group`（両状態モード）：vm・native・`--tier-check` の出力と 6 つのカウンタが一致。観測者なしで `fused_calls > 0`、`fused_member_evals > fused_calls`。`always @(posedge mid[0])` があると融合呼び出しは 0 | 一部 | 観測者が `comb` 以外のプロセスなので、束縛時に設計全体が辞退し、「観測あり」の検査は空の領域一覧で成り立つ。`mid[0]` は 1 回しか変わらず、X/Z の遷移が観測者に届かない。`$monitor`、`iff`、clocking、中間信号を読む `initial` がない。適格でない形の `--report-fusion` の例がない。 |
| 2b 中間信号への force/release・VPI | 融合を伴うものはない。`run_vpi_tests.py` は VM だけで動く。`emitted_island.cpp` の "force-sites" は生成した出力をサービス 20 経由で force するが、融合しない | なし | 融合中の中間信号への force/release と VPI の読み書きを、native と `--tier-check` で VM と照合するもの。一括評価ごとの保持スロットの判定には一度も到達しない。 |
| 3a 非巡回区間の融合 | `combinational_group`（中間の入力だけの変化、ファンアウト、2 ビットだけを読む消費側、X/Z）、`fusion_repeated_writes`（同じ値の繰り返し書き込み、8 つのカウンタ、native と `--tier-check` で `fused_calls > 0`）、`fusion_check_cache`（壊した生成コードが書き込み順か上限超過のメッセージで失敗） | おおむね | 時刻 0 は出力でしか確かめておらず、最初の一括評価が融合したかを示すものがない。1 つの設計で融合できる領域は 1 つだけ。 |
| 3b 観測と終了 | `combinational_group` で 2 ns に観測者を加える版：そのときだけ `observer_fallbacks` が立ち、その前は融合呼び出しがあり、カウンタが一致 | 一部 | 後から付く観測者は中間信号ではなく最後の出力 `result` を見る。融合中の `iff` や `$monitor` がない。融合中の一括評価の途中での `$finish`、`--max-steps`、割り込みがない。 |
| 3c 連続発行区間の NBA | `mixed_wait_order`（島と外部の NBA が同じエッジで 3 経路とも同じ最終値。カウンタなし）、`aligned_clocked_writes`（メンバー 1 つ）、`tests/unit/nba_payload_test.cpp` のカーネルの NBA の単体テスト | なし | まとめて発行する仕組み自体（CODEGEN_SPEC の「クロック付きメンバーの遅延 0 の NBA を連続区間でまとめる」）が未実装。発行順と反映順、native での観測位置、メンバー間で重なるスライス、区間内の外部 NBA のテストがない。 |

全体として、カウンタと `--tier-check` の照合は 2a、3a、3b にはあるが、3c に関係するテストにはない。SCC は 3 経路で試しているが（`scc_iterations`、`scc_equal_writes`）、束縛時に辞退するので融合しない。独立した 2 つの Context で融合を動かすテストはない。生成キャッシュの再利用は `fusion_check_cache` が確かめるが、`comb_chain` の 2 状態だけである。

## 受入を閉じるのに要るもの

1. 2a と 3b：設計の他の部分は適格なまま中間信号を観測する例と、その X/Z 遷移。`iff` と `$monitor` の版。融合中の一括評価の途中での `$finish`、`--max-steps`、割り込み。辞退する形ごとの `--report-fusion` の例。
2. 2b：`initial` からの中間信号への `force`/`release` と、VPI の読み書きを、native と `--tier-check` で VM と照合する。
3. 3a：時刻 0 の一括評価の確認。
4. 3c：クロック付きメンバーの NBA をまとめて発行する仕組みを実装し、発行順、反映順、観測位置のマトリクスを作る。
5. 全体：2 つの Context での融合と、4 状態でのキャッシュ再利用。

1〜3 と 5 は既存の経路を確かめるテストである。4 は新しい実装で、着手前に範囲を決める必要がある。
