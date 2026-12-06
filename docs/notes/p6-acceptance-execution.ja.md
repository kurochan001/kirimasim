# P6 の M8：合成したネットリストでの受け入れ

[English](p6-acceptance-execution.md) · 英語版が正本です。これはその日本語版で、両者が食い違うときは英語版に従います。

日付：2026-12-06。この文書は、[P6 のタイミングの計画](p6-timing-plan.ja.md)の M8 である[承認済みの提案](p6-acceptance-proposal.ja.md)の実装を、ステップごとに記録します（提案の 9 節）。ステップ 1 が済みました。

## 動くもの

| ステップ | コミット | 動くもの |
| --- | --- | --- |
| 1. ほかのネットと結ばれたパスの出力先 | `43ab5366`（変えた期待値）と、この文書のコミット | モジュールパスの出力先は、ほかのネットと結ばれていてもよくなりました。ネットのビットや部分につながるポート（併合されない）、そのようにつながる `inout` ポート、`alias`、28.8 のスイッチのどれでもよく、セルの中でも外でもかまいません。セルの中の出力先のドライバは網の 1 つのドライバで、M1 と同じくパスがそれを遅らせます。網はそれをほかのドライバと合わせて解決し、ほかのドライバにはパスの遅延をかけません。出力先を読む MOS スイッチは遅れた値を見ます |

- **エラーのまま残るもの：** 出力先のネット自身が `wire` でも `tri` でもないもの（たとえば `trireg`、`wand`、`tri1`）は、結ばれていてもいなくても `unsupported: specify destination other than wire or tri (not implemented yet)` のままです。それと結ばれるネットはどの種類でもかまいません。ステップ 1 までは、結ばれた出力先はすべて `unsupported: specify destination with passive connectivity (not implemented yet)` のエラーでした。
- **ネット自身が遅延を持つ出力先**は M1 の動き（O13）を保ちます。パスが公開する値はネットの 1 つのドライバで、ネットの遅延はその後にかかります。網は遅延の手前の側につながるので（O16、M5 のステップ 5）、それと結ばれたネットはパスの期限で変わり、ネット自身はそれに自分の遅延を足した時刻で変わります。

## 規則のある場所

- **ただ 1 つの場所：** カーネルの強度の網です。`Scheduler::driveStrength` はパスが遅らせた起源をこれまでどおり確定し、それが属する成分は辺とともに解かれます（`Scheduler::resolveStrengthComponent` と、`src/kernel/strength_drivers.cpp` と `src/kernel/strength_network.cpp` の網の解）。ほかの起源と同じです。
- **取り除いた 3 つの拒否：** `Lowerer::checkModulePathDrivers`（`src/front/lower_module_path.cpp`）、検証器の規則 `module-path destination requires no passive connectivity`（`verifyModulePaths`、`src/sir/module_path.cpp`）、`Scheduler::configureModulePaths`（`src/kernel/module_path.cpp`）の辺の検査です。どれも、出力先のネット自身が `wire` か `tri` であることの検査は残します。
- **ほかの入口：** kirimasim が辺にする接続はどれも同じ網の解に届きます。選択につながるポート（`Lowerer::connectPartialNetPorts`）、`inout` の接続、`alias`（`Lowerer::aliasNets`）、28.8 のスイッチ（`Lowerer::lowerPassive`）です。行列はそれぞれを走らせます。どれにも専用の分岐はありません。

## 読み方

- **ほかのネットと結ばれた出力先は、それらのドライバのうちの 1 つです**（UNSPECIFIED_BEHAVIOR.md O12、ステップ 1 で改訂）。ほかのネットのドライバには、セルの中でも外でも、パスの遅延をかけません。パスが遅らせるのはセルの中の出力先のドライバで、セルの中のスイッチが結ぶのは別のネットであり、そのドライバはそのネットのものです。例 `join_inside_driven` では、セルの三状態ゲートが切れているあいだ、そのようなネットの弱いドライバがすぐに出力先に届きます。
- **時刻 0。** 網は、ドライバの最初の値の前に、時刻 0 で x を通ることがあります。これはステップ 1 の前からで、パスがなくても同じです（ゲートからの `tran` は時刻 0 に x を表示し、続いてゲートの値を表示します）。時刻 0 の事象の順序は決まっていないので（4.7）、行列は時刻 0 より後の変化を見ます。

## テスト

- **行列** `tools/gen_path_join_matrix.py`。`cli/specify_p6` が両方の実行層で走らせます。31 例、62 回の実行、期待する行は 10,482 行です。
  - 格子：結合（select、part、`inout`、`alias`、`tran`、`rtran`、`tranif1`、`nmos`）× 遠い側のドライバ（なし、`pullup`、強い 1）× セルの中のドライバ（ゲート、三状態ゲート）× パスの形（単純、posedge 依存、定数の入力による条件と `ifnone` で両方の値）× 遅延の数（単純なパスで 1、3、12）× パルスの制限（既定、`PATHPULSE$ = (1, 3)`）。`tranif1` と `nmos` は終わり近くにしばらく切れ、それぞれの側が自分のドライバを見せます。`rtran` は、弱められた強度（Table 28-8）でのそれぞれの側の解決を見せます。
  - 手で書いたもの：セルの中の `tran`（`tools/gen_specify_matrix.py` が前に拒否していた形）、セルの中で `tran` の向こうにある弱いドライバ、`tran` で結ばれ、セルが切れたときに電荷で出力先を保つ `trireg`、ネット自身が遅延を持つ出力先。
  - エラー：`tran` で結ばれた `trireg`、`wand`、`tri1` の出力先。
  - 期待する値は `tools/module_path_reference.py`（公開される値）と、`tools/charge_reference.py` の 28.12 と Table 28-8 の解決から作り、シミュレータの出力からは作りません。`rtran` を足す前、この解決は、ほかの結合について、それらのためだけに書いた前の簡単なモデルと同じ行を出しました。
- **単体テスト：** `ModulePaths.DestinationJoinedToAnotherNetIsOneDriverOfItsNetwork`（遠い側に弱い 1 がある `tran` と `rtran`。28.12 と 28.14 から）、`ModulePaths.DestinationNodeOtherThanWireOrTriIsRefusedWithOrWithoutEdges`、`ModulePathSir.DestinationJoinedByAnEdgeVerifiesAndPublishesThroughTheNetwork`、`ModulePathSir.DestinationOfAnotherNetKindFailsWithOrWithoutEdges`。
- **ミュータント：** `tools/mutants.py` に新しく 3 つ、`wire` か `tri` の規則を残す場所ごとに 1 つです。すべて捕まりました。網の既存のミュータント 2 つも、新しいテストだけに対して走らせました。`passive network: graph resolution bypassed` は捕まり、`passive network: edges omit strength reduction` は抵抗のあるスイッチを持たない最初の行列では生き残りました。`rtran` を足し、どちらも捕まります。
- **変えた期待値**（別のコミット、承認済み）：古いエラーを期待していた `tools/gen_specify_matrix.py` の `reject_passive` を外しました。その形は `join_inside_tran` として走ります。

## 照合

- **Icarus 13.0**（`-gspecify`。`alias` と `trireg` に対応しないので、その写しからは外しました）：
  - セルの中がゲートで既定の制限のとき、どの結合も、どの形と遅延の数でも、kirimasim と同じ行を表示します。
  - セルの中の例も同じ行を表示します。
  - 違いは 3 つで、どれも結合によるものではありません。(1) M2 で記録したとおり、`PATHPULSE$` を無視します。(2) 制御が x の三状態ゲートは H か L を出しますが、Icarus はそれをパスを通して強い x として公開し、範囲を失います（M1 で記録済み。結合がなくても同じで、パスがなければ kirimasim と一致します）。(3) 条件付きの形で条件が 0 のとき、時刻 0 の最初の遷移に、Icarus は条件付きのパスの遅延を、kirimasim は定数の入力で条件を評価して `ifnone` の遅延を使います。入力は時刻 0 に定まり、その順序は決まっていません（4.7）。
- **提案のプロトタイプのネットリスト**（2 節：IHP sg13g2 `e73adb40` に Yosys 0.70、Yosys が書くままのベクタのポート）：前はポートを手で分けたときだけ動きました。今は書かれたまま両方の実行層で動き、20,000 サイクルで RTL との食い違いは 0、最後の値は Icarus 13.0 と同じです。

## まだのもの

提案のステップ 2〜4：選択でのロードポイント、リポジトリの中の設計と流れ、SDF ファイルとそのチェックと意図した違反。
