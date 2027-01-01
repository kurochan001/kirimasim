# SVG図

[English](README.md)

既存のkirimasimの動作と境界を説明する独自の図です。SVGファイル自体を編集用のソースとして
保守します。テキスト・線・図形と、内蔵のスタイル・白い背景を使い、Mermaidの描画器、
外部フォント、スクリプトなしで表示できます。

- [開発の進捗](development-progress.ja.svg)：段階と、進行中の段階のマイルストーン。
  [README](../../README.ja.md) の冒頭
- [5 本のテストベンチの時間](p18-m0-shares.ja.svg)：VM で動かしたときの内訳。
  [P18 M0 の測定結果](../notes/native-testbench-m0-measurements.ja.md)
- [関連リポジトリ](related-repositories.ja.svg)：kirima-meta が管理する 21 リポジトリと、そのつながり。kirima-meta の図を使っています。
  [README](../../README.ja.md#関連リポジトリ)
- [不具合調査の段階](debugging-stages.ja.svg)：[不具合調査ガイド](../DEBUGGING.ja.md)の
  検査と、失敗した段階に応じた診断の分岐。
- [VPIの起動順序](vpi-lifecycle.ja.svg)：[VPI実行ノート](../notes/vpi-execution.ja.md)の
  コンパイル時の登録・検査と、実行モードによる実行時処理の境界。
- [代入値の保持](assignment-capture.ja.svg)：[構成資料](../ARCHITECTURE.ja.md#代入値の保持と待機)の
  フレームによるスナップショットの保持と、独立した保留処理による保持の比較。
- [実行層と共有カーネル](execution-tiers.ja.svg)は、ソース・保存済み SIR の入力、キャッシュ、VM への切り替えを示します。
- [VM と native の計測](native-cache-runs.ja.svg)は、単発と繰り返し実行の比較に初回ビルドをどう含めるかを示します。[ユーザーマニュアル](../USER_MANUAL.ja.md#native-workflow)
- [静的アイランドのレベル](static-island-levels.ja.svg)は、[アーキテクチャ](../ARCHITECTURE.ja.md#static-islands)で通常の経路とレベル関数を比べます。
- [レベル関数の中の帰還ループの周回](level-function-loop.ja.svg)は、1 つのループの各周回を、[提案書](../notes/loop-level-functions-proposal.ja.md#2-帰還ループの周回)と[アーキテクチャ](../ARCHITECTURE.ja.md#static-islands)で順に示します。
- [同じクロックの 4 個のフリップフロップ](level-function-clock.ja.svg)は、通常の経路とレベル関数を、[提案書](../notes/clocked-level-functions-proposal.ja.md#2-1-回のエッジを-1-回で処理する)と[アーキテクチャ](../ARCHITECTURE.ja.md#static-islands)で比べます。
- [CVA6 で VM に残る処理](native-body-locals.ja.svg)は、生成コードがローカル変数を扱う前と後の VM 命令数を、[提案書](../notes/native-body-locals-proposal.ja.md#1-cva6-で-vm-に残っていたもの)で理由ごとに比べます。
- [2026-12-26 の P15 の各段階](p15-steps-2026-12-26.ja.svg)は、Ibex と CVA6 の 1 サイクルあたりのホスト命令数を、[計画](../notes/p15-fewer-events-plan.ja.md)で段階ごとに示します。
- [Ibex で kirimasim から Verilator までの差の内訳](two-state-gap-ladder.ja.svg)と[回路の分かれ方で決まる手間](two-state-gap-circuits.ja.svg)は、2 状態モードの 1 サイクルあたりのホスト命令数を、試作ビルドと試作のモデルとともに[差の分析](../notes/two-state-verilator-gap.ja.md)で示します。
- [ほかのシミュレータが通し、kirimasim が通せないテスト](feature-gaps-2026-12-24.ja.svg)は、[機能の比較](../notes/feature-gaps.ja.md)で本数を機能ごとに示します。
- [VPI が配列を読む順序](vpi-array-order.ja.svg)は、[ユーザーマニュアル](../USER_MANUAL.ja.md#vpi-プラグインから配列を読む)の例が読む要素に番号を付けて示します。
- [ノンブロッキング代入の観測](nba-observation.ja.svg)は、取り込んだ値を Active、NBA、Postponed の順で追います。[リファレンスマニュアル](../REFERENCE_MANUAL.ja.md#階層手続きスケジューリング)
- [融合アイランドの照合](fusion-tier-check.ja.svg)は、生成コードの書き込み記録と実状態を更新する VM の関係を示します。[構成資料](../ARCHITECTURE.ja.md#正しさと性能の確かめ方)
- [0.7.6 での Ibex / CoreMark の実行時間](ibex-coremark-0.7.6.ja.svg)に 4 値と 2 値の[中央値と範囲](../BENCHMARKS.ja.md#ibex-0-7-6)を示します。
- [0.7.6 での CVA6 / CoreMark の実行時間](cva6-coremark-0.7.6.ja.svg)に 4 値と 2 値の[中央値と範囲](../BENCHMARKS.ja.md#cva6-0-7-6)を示します。
- [0.7.5 での Ibex / CoreMark の実行時間](ibex-coremark-0.7.5.ja.svg)は、[kirimasim 0.7.5、0.7.4、0.7.3](../BENCHMARKS.ja.md#ibex-0-7-5) を Xezim 0.11.8、Verilator と比べます。
- [0.7.4 での Ibex / CoreMark の実行時間](ibex-coremark-0.7.4.ja.svg)は、[kirimasim 0.7.4 と 0.7.3](../BENCHMARKS.ja.md#ibex-0-7-4) を Xezim 0.11.8、Icarus、Verilator と比べます。
- [Xezim 0.11.8 と kirimasim 0.7.4 native の速度比](daily25-xezim-0.7.4.ja.svg)は、[固定 25 回路](../BENCHMARKS.ja.md#daily-0-7-4)で Xezim の 2 つの構成と 4 値の速度を比べます。
- [12 月 26 日の Ibex / CoreMark の実行時間](ibex-coremark-2026-12-26.ja.svg)は、[kirimasim 0.7.3 と Xezim 0.11.8](../BENCHMARKS.ja.md#ibex-2026-12-26)（標準、JIT、PGO＋AOT）を、ほかのシミュレータとともに比べます。
- [Xezim 0.11.8 と kirimasim 0.7.3 native の速度比](daily25-xezim-2026-12-26.ja.svg)は、[固定 25 回路](../BENCHMARKS.ja.md#daily-2026-12-26)で Xezim の 2 つの構成と 4 値の速度を比べます。
- [12 月 12 日と 23 日の Ibex / CoreMark の実行時間](ibex-coremark-2026-12-23.ja.svg)は、次の図に kirimasim の [12 月 23 日の測定](../BENCHMARKS.ja.md#ibex-2026-12-23)を加えたものです。
- [Ibex / CoreMark の完走時間](ibex-coremark-2026-12-12.ja.svg)は、Xezim を含む [7 条件の中央値](../BENCHMARKS.ja.md#p7-ibex-2026-12-12)を 4 値と 2 値に分けて示します。
- [Xezim と kirimasim native の速度比](daily25-xezim-2026-12-12.ja.svg)は、[固定 25 回路](../BENCHMARKS.ja.md#p7-daily-2026-12-12)のうち両者の出力を確認できた回路を比較します。
- [Ibex/CoreMark の実行時間](ibex-coremark-p3-exit.ja.svg)。VM と native を、4 状態では Icarus、2 状態では単一スレッドの Verilator と比較します。[測定条件と P3 完了時の記録](../BENCHMARKS.ja.md#ibex-coremark-replay)
- [Lyra を含む Linux での Ibex/CoreMark](ibex-coremark-linux-lyra.ja.svg)。12 月 1 日の Linux での 1 回のセッションで測った Icarus、Verilator、kirimasim に、既定と `-O3` の Lyra を加えます。[測定条件と実測](../BENCHMARKS.ja.md#ibex-coremark-linux-lyra-single-unit)
- [0.3.0 の VM と native の固定25回路比較](simulation-speed-0.3.0-vm-native-daily25.ja.svg)は、既定の VM を基準に、0.3.0 のキャッシュ準備後の実行速度と生成 C++ の有無を示します。
- [0.2.2 の VM と native の固定25回路比較](simulation-speed-0.2.2-vm-native-daily25.ja.svg)は、既定の VM を1倍としてキャッシュ準備後の実行速度を示します。
- [0.1.3 と 0.2.2 の固定25回路比較](simulation-speed-0.1.3-0.2.2-daily25.ja.svg)は、各測定日の Icarus を1倍として両版の速度倍率を示します。
- [0.1.3 と 0.2.1 の固定25回路比較](simulation-speed-0.1.3-0.2.1-daily25.ja.svg)は、各測定日の Icarus を1倍として両版の速度倍率を示します。
- [0.1.3 と 0.2.0 の固定25回路比較](simulation-speed-0.1.3-0.2.0-daily25.ja.svg)は、各測定日の Icarus を1倍として両版の速度倍率を示します。
- [0.2.0 と Icarus の固定25回路比較](simulation-speed-0.2.0-daily25.ja.svg)は通常設定の4状態 VM の速度倍率を示します。[実測値と測定条件](../BENCHMARKS.ja.md#v020-daily25)
- [25回路でのシミュレーション速度比較](simulation-speed-0.1.3-daily25.ja.svg)は、IcarusのΔをkirimasim 0.1.3のΔで割った値を示します。Δの定義と各回路の測定値・条件は[ベンチマーク表](../BENCHMARKS.ja.md#v013-daily25)にあります。

P5 と P8〜P14 の計画の図は、各計画が提案している、または承認された内容を示すもので、今の動作ではありません。図と計画が食い違うときは計画に従います。

- [P5 のマイルストーン](p5-milestones.ja.svg)：[P5 計画](../notes/p5-plan.ja.md)の、マイルストーンの順序、それぞれが届けるもの、必要な判断、並行して進める作業。
- [1 つのデザインモデルと、いくつかの見え方](p8-design-model.ja.svg)：[P8 計画](../notes/p8-design-introspection-plan.ja.md#層の構成)の照会モデルとその出力。
- [プロトコルによる実行の制御](p9-control-protocol.ja.svg)：[P9 計画](../notes/p9-simulation-control-plan.ja.md)のクライアント、ソケット、命令のキュー、止まれる位置。
- [実行ごとに 1 つの結果ファイル](p10-result-file.ja.svg)：[P10 計画](../notes/p10-regression-outputs-plan.ja.md)の、`kirimasim.result/1` を書く段階と、それを読む kirimasim-regress。
- [分岐と最初の違い](p11-checkpoint-branches.ja.svg)：[P11 計画](../notes/p11-checkpoint-triage-plan.ja.md)のチェックポイントからの分岐と、スロットごとのダイジェスト。
- [コードカバレッジの流れ](p12-coverage-flow.ja.svg)：[P12 計画](../notes/p12-code-coverage-plan.ja.md)の、点を決める所と数える所、1 つのカバレッジのファイル。
- [kirimasim と Surfer](p13-surfer-links.ja.svg)：[P13 計画](../notes/p13-waveform-viewer-plan.ja.md)の波形ファイル、WCP のクライアント、CDSP のブリッジ。
- [統合デバッグ表示](p14-debug-architecture.ja.svg)：[P14 計画](../notes/p14-integrated-debug-plan.ja.md)の VS Code の拡張機能、Python のサービスと、そのつなぎ先。
- [VS Code の回路図](p14-m1-flow.ja.svg)：[P14 M1 の提案](../notes/p14-m1-proposal.ja.md)での、RTL から `inspect --schematic` を経て、ソースを開ける表示までの流れ。

- [生成コードと VM の間のフィードバック](p15-mixed-feedback.ja.svg)は、[構成資料](../ARCHITECTURE.ja.md#生成コードと-vm-の間のフィードバック)の 2 ビットの例が収束する過程を示します。
- [同じエッジで動く 2 つのフリップフロップ](p15-clock-edge.ja.svg)は、[P15 計画](../notes/p15-fewer-events-plan.ja.md#m2-で-2-つのフリップフロップを動かす例)の例で Active と NBA の値を追います。

`.svg`と`.ja.svg`を一緒に保守し、接続・所有関係・範囲を合わせます。ラベルと座標を直接編集し、
ルートの`viewBox`、矢印の線と先端の座標、アクセシビリティ用の`title`・`desc`、埋込み先の代替テキストを
整合させてください。編集後は、日本語の代替フォントを含めて文字と線の表示を確認します。

図は、リンク先の説明と承認済み契約を要約したものです。矢印は処理順や所有関係を示し、
代入の図には時間幅やスケジューラのリージョン順を持たせていません。ソースの形・型の制限と
例外は、本文の説明を保ちます。
