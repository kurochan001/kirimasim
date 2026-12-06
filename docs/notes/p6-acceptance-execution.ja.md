# P6 の M8：合成したネットリストでの受け入れ

[English](p6-acceptance-execution.md) · 英語版が正本です。これはその日本語版で、両者が食い違うときは英語版に従います。

日付：2026-12-06。この文書は、[P6 のタイミングの計画](p6-timing-plan.ja.md)の M8 である[承認済みの提案](p6-acceptance-proposal.ja.md)の実装を、ステップごとに記録します（提案の 9 節）。ステップ 1 から 3 が済みました。

## 動くもの

| ステップ | コミット | 動くもの |
| --- | --- | --- |
| 1. ほかのネットと結ばれたパスの出力先 | `43ab5366`（変えた期待値）と `5eb1827a` | モジュールパスの出力先は、ほかのネットと結ばれていてもよくなりました。ネットのビットや部分につながるポート（併合されない）、そのようにつながる `inout` ポート、`alias`、28.8 のスイッチのどれでもよく、セルの中でも外でもかまいません。セルの中の出力先のドライバは網の 1 つのドライバで、M1 と同じくパスがそれを遅らせます。網はそれをほかのドライバと合わせて解決し、ほかのドライバにはパスの遅延をかけません。出力先を読む MOS スイッチは遅れた値を見ます |
| 2. 選択の上の負荷点 | `71821e12`（変えた期待値）、`1d7268a1`、`3910ddfc`（訂正） | `$sdf_annotate` を呼ぶ設計では、ポートと同じ幅の、ネットの定数のビット選択や部分選択につながる入力ポートは、ビットごとに負荷点で、その根は外のビットです。位置でも名前でも、generate ブロックの中でも、どの深さでもかまいません。`PORT`、`NETDELAY`、`INTERCONNECT` は、ネットの全体のときと同じく、両方の実行層でそれを遅らせます（SYSTEM_TASKS 16、O17）。選択につながる源のポートはそのビットのネットの源なので、`n[1]` につながるセルの出力からの `INTERCONNECT` はそれを見つけます。1 つのビットの上の複数の源はそれぞれの遅延を保ち、源のセルはモジュールパスを持っていてもかまいません（ステップ 1） |
| 3. SDF なしの設計と流れ | この文書のコミット | `bench/acceptance/`（設計とそのテストベンチ）と、手で走らせる `tools/acceptance_flow.py`。Yosys が設計から作る sg13g2 のセル 358 個のネットリストは、両方の実行層で RTL と並んで 20,000 サイクル走り、不一致はなく、Icarus 13.0 と同じチェックサムを出します |

## ステップ 1：ほかのネットと結ばれたパスの出力先

- **エラーのまま残るもの：** 出力先のネット自身が `wire` でも `tri` でもないもの（たとえば `trireg`、`wand`、`tri1`）は、結ばれていてもいなくても `unsupported: specify destination other than wire or tri (not implemented yet)` のままです。それと結ばれるネットはどの種類でもかまいません。ステップ 1 までは、結ばれた出力先はすべて `unsupported: specify destination with passive connectivity (not implemented yet)` のエラーでした。
- **ネット自身が遅延を持つ出力先**は M1 の動き（O13）を保ちます。パスが公開する値はネットの 1 つのドライバで、ネットの遅延はその後にかかります。網は遅延の手前の側につながるので（O16、M5 のステップ 5）、それと結ばれたネットはパスの期限で変わり、ネット自身はそれに自分の遅延を足した時刻で変わります。

### 規則のある場所

- **ただ 1 つの場所：** カーネルの強度の網です。`Scheduler::driveStrength` はパスが遅らせた起源をこれまでどおり確定し、それが属する成分は辺とともに解かれます（`Scheduler::resolveStrengthComponent` と、`src/kernel/strength_drivers.cpp` と `src/kernel/strength_network.cpp` の網の解）。ほかの起源と同じです。
- **取り除いた 3 つの拒否：** `Lowerer::checkModulePathDrivers`（`src/front/lower_module_path.cpp`）、検証器の規則 `module-path destination requires no passive connectivity`（`verifyModulePaths`、`src/sir/module_path.cpp`）、`Scheduler::configureModulePaths`（`src/kernel/module_path.cpp`）の辺の検査です。どれも、出力先のネット自身が `wire` か `tri` であることの検査は残します。
- **ほかの入口：** kirimasim が辺にする接続はどれも同じ網の解に届きます。選択につながるポート（`Lowerer::connectPartialNetPorts`）、`inout` の接続、`alias`（`Lowerer::aliasNets`）、28.8 のスイッチ（`Lowerer::lowerPassive`）です。行列はそれぞれを走らせます。どれにも専用の分岐はありません。

### 読み方

- **ほかのネットと結ばれた出力先は、それらのドライバのうちの 1 つです**（UNSPECIFIED_BEHAVIOR.md O12、ステップ 1 で改訂）。ほかのネットのドライバには、セルの中でも外でも、パスの遅延をかけません。パスが遅らせるのはセルの中の出力先のドライバで、セルの中のスイッチが結ぶのは別のネットであり、そのドライバはそのネットのものです。例 `join_inside_driven` では、セルの三状態ゲートが切れているあいだ、そのようなネットの弱いドライバがすぐに出力先に届きます。
- **時刻 0。** 網は、ドライバの最初の値の前に、時刻 0 で x を通ることがあります。これはステップ 1 の前からで、パスがなくても同じです（ゲートからの `tran` は時刻 0 に x を表示し、続いてゲートの値を表示します）。時刻 0 の事象の順序は決まっていないので（4.7）、行列は時刻 0 より後の変化を見ます。

### テスト

- **行列** `tools/gen_path_join_matrix.py`。`cli/specify_p6` が両方の実行層で走らせます。31 例、62 回の実行、期待する行は 10,482 行です。
  - 格子：結合（select、part、`inout`、`alias`、`tran`、`rtran`、`tranif1`、`nmos`）× 遠い側のドライバ（なし、`pullup`、強い 1）× セルの中のドライバ（ゲート、三状態ゲート）× パスの形（単純、posedge 依存、定数の入力による条件と `ifnone` で両方の値）× 遅延の数（単純なパスで 1、3、12）× パルスの制限（既定、`PATHPULSE$ = (1, 3)`）。`tranif1` と `nmos` は終わり近くにしばらく切れ、それぞれの側が自分のドライバを見せます。`rtran` は、弱められた強度（Table 28-8）でのそれぞれの側の解決を見せます。
  - 手で書いたもの：セルの中の `tran`（`tools/gen_specify_matrix.py` が前に拒否していた形）、セルの中で `tran` の向こうにある弱いドライバ、`tran` で結ばれ、セルが切れたときに電荷で出力先を保つ `trireg`、ネット自身が遅延を持つ出力先。
  - エラー：`tran` で結ばれた `trireg`、`wand`、`tri1` の出力先。
  - 期待する値は `tools/module_path_reference.py`（公開される値）と、`tools/charge_reference.py` の 28.12 と Table 28-8 の解決から作り、シミュレータの出力からは作りません。`rtran` を足す前、この解決は、ほかの結合について、それらのためだけに書いた前の簡単なモデルと同じ行を出しました。
- **単体テスト：** `ModulePaths.DestinationJoinedToAnotherNetIsOneDriverOfItsNetwork`（遠い側に弱い 1 がある `tran` と `rtran`。28.12 と 28.14 から）、`ModulePaths.DestinationNodeOtherThanWireOrTriIsRefusedWithOrWithoutEdges`、`ModulePathSir.DestinationJoinedByAnEdgeVerifiesAndPublishesThroughTheNetwork`、`ModulePathSir.DestinationOfAnotherNetKindFailsWithOrWithoutEdges`。
- **ミュータント：** `tools/mutants.py` に新しく 3 つ、`wire` か `tri` の規則を残す場所ごとに 1 つです。すべて捕まりました。網の既存のミュータント 2 つも、新しいテストだけに対して走らせました。`passive network: graph resolution bypassed` は捕まり、`passive network: edges omit strength reduction` は抵抗のあるスイッチを持たない最初の行列では生き残りました。`rtran` を足し、どちらも捕まります。
- **変えた期待値**（別のコミット、承認済み）：古いエラーを期待していた `tools/gen_specify_matrix.py` の `reject_passive` を外しました。その形は `join_inside_tran` として走ります。

### 照合

- **Icarus 13.0**（`-gspecify`。`alias` と `trireg` に対応しないので、その写しからは外しました）：
  - セルの中がゲートで既定の制限のとき、どの結合も、どの形と遅延の数でも、kirimasim と同じ行を表示します。
  - セルの中の例も同じ行を表示します。
  - 違いは 3 つで、どれも結合によるものではありません。(1) M2 で記録したとおり、`PATHPULSE$` を無視します。(2) 制御が x の三状態ゲートは H か L を出しますが、Icarus はそれをパスを通して強い x として公開し、範囲を失います（M1 で記録済み。結合がなくても同じで、パスがなければ kirimasim と一致します）。(3) 条件付きの形で条件が 0 のとき、時刻 0 の最初の遷移に、Icarus は条件付きのパスの遅延を、kirimasim は定数の入力で条件を評価して `ifnone` の遅延を使います。入力は時刻 0 に定まり、その順序は決まっていません（4.7）。
- **提案のプロトタイプのネットリスト**（2 節：IHP sg13g2 `e73adb40` に Yosys 0.70、Yosys が書くままのベクタのポート）：前はポートを手で分けたときだけ動きました。今は書かれたまま両方の実行層で動き、20,000 サイクルで RTL との食い違いは 0、最後の値は Icarus 13.0 と同じです。

## ステップ 2：選択の上の負荷点

- **前のままのもの：** 添字が定数でない選択、連結、ポートと幅の違う選択、中に駆動元を持つポート、`uwire`、それ自身の遅延を持つネットは負荷点ではありません。それを名指す項目には M6 のステップ 4 の警告が出ます。`.name` と `.*` はいつもポートと同じ名前のネットの全体をつなぐので（23.3.2.3、23.3.2.4）、ステップ 4 の例 `connections` のままです。提案はそれらを挙げましたが、それらで試せる選択はありません。
- **変わるエラー：** 源が 2 つ以上あり、駆動元を源ごとに分けられないネットの上の負荷への `INTERCONNECT` は、スイッチでほかのネットと結ばれたネットと、`wire` と `tri` 以外の種類のネットでは、エラーのままです。畳み込まないポートは、もう駆動元を分けられなくしません。メッセージもそれを挙げなくなり、`unsupported: SDF INTERCONNECT on a net with several sources whose drivers are not apart: joined to another net by a switch, or of a kind other than wire and tri (not implemented)` になりました。

### 規則のある場所

- **どのポートが負荷点か：** `Lowerer::mergePorts`（`src/front/lower.cpp`）の 1 つの判定 `loadPoint` で、ネットの全体にも定数の選択にも同じく使います。続いて `Lowerer::connectPartialNetPorts`（`src/front/lower_net_ports.cpp`）が選択のビットを組にし（`staticNetBits`）、`Lowerer::makeLoadPoints` がネットの全体と同じく行を作ります。
- **ビットのネットの名前：** `Lowerer::finishLoadPoints` は、畳み込まないポートが結ぶビットを、どの深さでも両方の向きにたどります。それらは `Lowerer::connectPartialNetPorts` が記録します。
- **恒等の辺のネットの上の分けた行：** front の `Lowerer::loadGroups`、検証器の `verifyLoadPoints`（`src/sir/module_path.cpp`）、カーネルの `Scheduler::configureLoadPoints`（`src/kernel/load_point.cpp`）は、恒等の辺が何段でも根につなぐノードを取ります。それらがすべて `wire` か `tri` のネットのもので、ほかの辺がつながっていないときです。`Scheduler::publishLoadPoints` は、これまでどおり各行の駆動元を解決します。強度の成分はネットではありません。1 つのベクタのいくつものビットを含むことがあります（下の訂正）。
- **ほかの入口：** 位置や名前による接続、generate ブロック、負荷点のネットの中での選択、output と `inout` のポートを通る源、モジュールパスを持つ源のセルは、どれもこれらの関数に届きます。どれにも専用の分岐はありません。

### 読み方

- **畳み込まないポートはビットを 1 つのネットに結びます**（23.3.3）。それが結ぶビットの上の駆動元はそのネットのもので、選択につながる源のポートは、そのビットのネットの源です。32.4.4 は源をそのポートで名指すからです。スイッチは今までどおり別のネットを結び（28.8）、その駆動元は 1 つの遅延を保ちます。

### テスト

- **行列** `tools/gen_sdf_matrix.py` の `select_runs`。`cli/sdf` が両方の実行層で走らせます。11 例、22 回の実行です。
  - `select_bits`：位置と名前によるビット、部分、添字つきの部分。`select_force`：外のベクタへの force は遅延の後に、中の負荷への force はすぐに届きます。`select_generate`：genvar の添字。`select_nested`：インスタンスの中での負荷点のネットの選択は、その中の負荷点です。
  - `select_sources` と `select_sources_whole_load`：1 つのビットの上の 2 つの源と、どの源の後ろにもない駆動元。負荷はそのビットの上か、ベクタの全体の上です。各行はそれぞれの遅延で遅れます。`select_source_output`：源は 1 つで output のポート。`INTERCONNECT` は警告なしにそれを見つけます。`select_source_path`：出力がモジュールパスの出力先である源のセル（ステップ 1）。パスの遅延の後に負荷の遅延がかかります。この例では呼び出しを 5 ns にしました。パスの最初の公開は 1 ns で、そうしないと 2 つが同じ時刻に重なり、その順序は決まっていないからです（4.7）。
  - `select_source_neighbour_dp` と `select_source_neighbour_dr`：負荷のセルがベクタの別のビットを駆動します（`n[2]` を読んで `n[3]` を駆動します）。源のセルにモジュールパスがあるものとないものです（下の訂正）。
  - `select_no_load_point`：前のままの形。それぞれに警告が出ます。
  - 期待する値は、M6 と同じく `tools/sdf_reference.py` と `tools/module_path_reference.py` から作ります。ビットを遅らせる補助関数は、参照が時刻 0 に何も公開しないとき（x で始まるビット）、時刻 0 のそのビットの値を書くようになりました。前からの例は変わりません。
- **単体テスト：** `LoadPointRows.SelectsAreLoadPointsAndSourcesOnThemNamesOfTheirBit`（選択の上の front の行と、恒等の辺の中のスイッチやほかの種類のノードを検証器が拒むこと）と `LoadPoints.RowsOfSourcesReachDriversJoinedByIdentityEdgesOnly`（カーネル）。訂正では、`LoadPointRows.ADriverOfAnotherBitOfTheVectorIsNoneOfTheNets`（front）、1 つめのテストの中の別のビットの駆動元（検証器）、2 つめのテストの中の辺のない成分のノード（カーネル）を足しました。
- **ミュータント：** `tools/mutants.py` に新しく 9 個です。`mergePorts` の判定、ポートを通る名前、front と検証器とカーネルの恒等の辺の規則のものです。M6 のステップ 4 と 5 のもの 7 個は、今その規則を持つコードの上に書き直しました。訂正では、front と検証器とカーネルで成分全体を取るものを 3 個足し、6 個を新しいコードの上に書き直しました。すべて捕まりました。
- **変えた期待値**（別のコミット、承認済み）：`tools/gen_sdf_matrix.py` の `interconnect_sources` と `interconnect_sources_switch` のエラーの文言で、畳み込まないポートを挙げなくなりました。どちらの例もエラーのままです（`wor` のネットと、`tran` で結ばれたネット）。

### 照合

- **Icarus 13.0**（`-gspecify -ginterconnect`。呼び出しのスコープは top）：`n[1]` につながるセルの出力から `n[1]` の上の負荷への `INTERCONNECT` と、`n[2]` の上のモジュールパスを持つセルからのものは、両方の実行層の kirimasim と同じく負荷を遅らせます（3 ns。パスの 1 ns の後に 4 ns）。時刻 0 に kirimasim は負荷を x と表示し、Icarus は何も表示しません。時刻 0 より後の行は同じです。
- **複数の源：** そのようなネットでは Icarus はどちらの項目も注釈しないので（M6 のステップ 5 で記録済み）、それらの例は参照だけと照らし合わせます。

### 訂正（同じ日）

- **誤り：** 最初の実装（`1d7268a1`）は、3 か所で根の強度の成分全体を取っていました。成分は 1 つのベクタのいくつものビットを含むことがあります。そのため、セルがベクタの 1 つのビットを読んで同じベクタの別のビットを駆動すると（ネットリストのセルはそうします）、2 つめのビットの駆動元が 1 つめのビットの源の行になり、負荷は 2 つのビットをいっしょに解決していました。
- **見つけた経緯：** ステップ 4 の準備で、ステップ 3 のネットリストに OpenSTA が書いた SDF ファイルで注釈すると、最初のサイクルからすべての出力が x になりました。Icarus 13.0 では x になりませんでした。ファイルを 1 つのセルまで削り、続いて設計を、モジュールパスを持つインバータとその出力を読むバッファまで削って、形がわかりました。
- **直し方：** 3 か所とも、恒等の辺が根につなぐノードを取ります（SIR_SPEC の段落もいっしょに直しました）。カーネルはネットワークの隣接をたどります。辺のないネットワークには隣接がありません。
- **テスト：** `select_source_neighbour_dp` は直す前には失敗します。`select_source_neighbour_dr` は直す前にも通りました。パスがないと両方のセルがベクタ自身のノードを駆動し、恒等の辺はなく、ビットの行は 1 つのままだからです。これは隣の形として残します。規則のミュータント 14 個を新しいテストに対して走らせ、すべて捕まりました。

## ステップ 3：SDF なしの設計と流れ

- **設計**（`bench/acceptance/acc.v`、このために書いたもの）：プロトタイプの、ロードつきの累算器、16 ビットの LFSR、3 状態のハンドシェイクに、レジスタつきの 8 x 4 の乗算器と 4 段の FIFO を足しました。1 つのクロックと非同期のリセットで動き、ベクタのポートを持ちます。
- **テストベンチ**（`bench/acceptance/tb.v`）は、xorshift の生成器からの同じ入力で、ネットリストと RTL を並べて走らせます。入力は立ち下がりで変えます。立ち下がりごとに 65 ビットの出力を比べ、違った比較の数を数え、ネットリストの出力のチェックサムを表示します。
- **流れ**（`tools/acceptance_flow.py`。手で走らせ、CI では走らせません）は次のことをします。
  - IHP-Open-PDK を `e73adb40` で、リポジトリの外の作業ディレクトリに取ってきます（Verilog のモデル、UDP のファイル、typical の Liberty ファイルを、ほかの blob を取らない sparse checkout で）。中のディレクトリは拒みます。これは `tools/negative_controls` が確かめます。
  - 提案のプロトタイプと同じく、Yosys で設計を合成し（`synth -flatten`、`dfflibmap`、`abc -liberty`、`hilomap`）、ネットリストのモジュールを `acc_net` と名づけます。
  - ネットリストを、両方の実行層でタイミングチェックをオンとオフにして走らせ、Icarus 13.0 でも走らせます。
  - JSON の報告を表示します。版、ホスト（CPU、コア、メモリ、OS。特定できるものは入れません）、前と後の負荷、種類ごとのセル、各実行のサイクル、不一致、チェックサム、時間の中央値です。
  - 時間は PERFORMANCE 5.3 に従って測ります。実行は交互に、順番を入れ替えながら走ります。native の実行層は、測る前に一度走らせます。キャッシュが残す C++ のビルドを時間から外すためです。
  - 実行に不一致があるか、チェックサムが違うとき、終了コードは 1 です。

### 結果

- **ホスト：** Apple M5 Max、論理 CPU 18、128 GiB、macOS 27.2.1（arm64）。負荷は前が 2.35、後が 3.87 で、CPU の半分より低いので、時間は探索扱いではありません。
- **版：** kirimasim `3910ddfc`（release ビルド、AppleClang 21.0.0）、Yosys 0.70+post（`0c11ea09`）、IHP-Open-PDK `e73adb40`、Icarus 13.0（stable）。
- **ネットリスト：** 23 種類のセル 358 個（どれも `sg13g2_`）。`dfrbpq_1` が 77、`nand2_1` が 39、`xnor2_1` が 39、`mux2_1` が 32、`xor2_1` が 23、`a21oi_1` が 17、`inv_1` が 17、`o21ai_1` が 16、`nor2b_1` が 14、`nand2b_1` が 13、`and2_1` が 11、`nor2_1` が 10、`mux4_1` が 8、`nand3_1` が 7、`nor3_1` が 7、`a21o_1` が 6、`or2_1` が 5、`and3_1` が 4、`or3_1` が 4、`a22oi_1` が 3、`buf_1` が 3、`and4_1` が 2、`nand3b_1` が 1 です。kirimasim は PDK のモデルをどれもそのまま走らせます。
- **20,000 サイクル：** どの実行も RTL との不一致は 0 で、チェックサムは同じ `0da0d7c30927282ea` です。両方の実行層でチェックがオンでもオフでも、Icarus でも同じです。
- **時間**（各コマンドを 5 回走らせた中央値）：

  | 実行 | 中央値（秒） |
  | --- | --- |
  | kirimasim VM、チェックはオン | 13.33 |
  | kirimasim VM、チェックはオフ | 13.10 |
  | kirimasim native、チェックはオン | 13.28 |
  | kirimasim native、チェックはオフ | 13.10 |
  | Icarus 13.0 | 1.82 |

- **1 サイクルあたりの仕事**（`--stats=json`、VM、チェックはオン、ネットリストと RTL を合わせて）：Active のイベントが約 2,180、スロットの変化が約 2,010、プロセスの起床が約 1,410 です。

### 読み方

- **ここではチェックはほとんど費用になりません。** 限界値がすべて 0（SDF ファイルなし）で、オフにしても 2% も減りません。
- **この設計では native の実行層は速くありません。** 理由は確かめていません。プロファイルを取っていないからです。
- **Icarus は約 7 倍速い**（1.82 秒と 13.1 秒）。速さは M8 ではなく P7 の課題なので、ここでは基準として記録します。

## まだのもの

提案のステップ 4：SDF ファイルとそのチェックと意図した違反。
