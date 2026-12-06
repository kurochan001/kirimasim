# P6 M7：モジュールパス、タイミングチェックとその遅延の VPI

[English](p6-vpi-delays-execution.md) · この日本語版は英語版に従います。食い違うときは英語版が優先します。

日付：2026-12-06。[承認された提案](p6-vpi-delays-proposal.ja.md)の段階 1〜4 と、M7 の終わりの記録です。M7 は [P6 タイミング計画](p6-timing-plan.ja.md)の一つです。段階 1 は、4 種類のオブジェクトとそのプロパティと関係を読み取り専用で与え、それらを映す SIR の行を加えます（提案の 2、6、8 節）。段階 2 は、パスとチェックの `vpi_get_delays` を与えます（3 節）。段階 3 は、パルスの限界を含む、パスへの `vpi_put_delays` を与えます（4 節）。段階 4 は、タイミングチェックへの `vpi_put_delays` を与え（4 節）、パスを Icarus 13.0 と比べ、M7 の行列を両方の段で走らせます。

## 段階 1：オブジェクト

### 動くもの

- **オブジェクト**（37.39、37.40）。ほかの静的オブジェクトと同じく反映が有効なとき（VPI ライブラリか、DPI の context import があるとき）、各モジュールインスタンスは `vpi_iterate(vpiModPath, instance)` でパス宣言を、`vpi_iterate(vpiTchk, instance)` でタイミングチェックを、ソースの順に与えます。ほかのスコープはどちらも与えず、呼び出しは理由を付けて失敗します。一つの `vpiModPath` は、書かれたままの一つの宣言で、そのすべての端子を持ちます。
- **プロパティと関係**は提案の 2 節のとおりです。パスの `vpiPathType`、`vpiPolarity`、`vpiDataPolarity`、`vpiModPathHasIfNone`、パス端子の `vpiDirection` と `vpiEdge`、チェックの `vpiTchkType` とその端子の `vpiEdge`、4 種類すべての `vpiLineNo` と `vpiFile` です。パスは `vpiModPathIn`、`vpiModPathOut`、`vpiModDataPathIn` で端子を、チェックは `vpiTchkRefTerm` と `vpiTchkDataTerm` で端子を、`vpiTchkNotifier` で通知の変数を与えます。`vpiModule` と `vpiInstance` はインスタンスを与え、端子は自分のパスかチェックを与えます。端子は `vpiExpr` で、ネットか、ビット選択なら `vpiNetBit` を与えます。
- **理由を付けて失敗するもの：** `vpiName` と `vpiFullName`、`vpiCondition`、`vpiDelay`、チェックの `vpiExpr` の反復、部分選択の端子と式であるデータソースの `vpiExpr`、`vpi_get_value` と `vpi_put_value`、表にないプロパティです。
- **提案が決めていなかった読み方**を、保守者の、推奨どおりの選択を承認するという常設の承認により決めました。エッジ感応パスのデータソースの向きです。提案はパス端子に、それが指すポートの宣言された向きを与えます。データソースはポートでないネットを指すことも、式であることもあり、そのときは `vpiNoDirection` を与えます。
- **`--timing-checks=off` では**チェックを下ろさないので、インスタンスはチェックのオブジェクトを与えません。パスは与えます。**`--negative-timing-checks=on` では**、チェックの端子は書かれたままのネットを指し、実行が読む遅延信号（O14）は指しません。
- **どちらの層でも**、これらのオブジェクトは VM が登録し（`prepareVpiTiming`）、ネイティブ層はそれらについて何も変えません（提案の 6 節）。

### 規則の置き場所

- **フロント：** `Lowerer::writtenTerminal`（`src/front/lower_module_path.cpp`）は、書かれたままの端子を記録します。宣言と、それが指すビット（全体、1 ビット、部分、式）です。`Lowerer::prepareModulePaths` は宣言ごとに一つの `PathDeclaration` を作り、各端子のポートの宣言された向きとデータソースのネットを持たせ、その行から宣言を指させます。`Lowerer::lowerTimingCheck`（`src/front/lower_timing_check.cpp`）は、O11 と O14 の前の、選択と換算をした書かれたままの限界と、書かれたままの端子を残します。`Lowerer::buildForeignReflection` は反映が無効なとき両方を捨てるので、反映のない SIR は変わりません。
- **SIR：** `sir::PathDeclaration`、`sir::WrittenTerminal`、`sir::WrittenTimingCheck` と、SIR v1 の省略可能な欄 `Design::pathDeclarations`、`ModulePath::declaration`、`TimingCheck::written` です。レビュー済みの契約 `docs/spec/sir-v1-contract.txt` もこれらを持ちます。検証器（`verifyModulePaths`、`verifyTimingChecks`、`writtenTerminalValid`）は、行が反映のあるときだけにあること、入力が input か inout のポート、出力が output か inout のポートであること（30.4.2）、データソースがエッジ感応パスにだけあること（30.4.3）、行の宣言とチェックの端子が実行の使う行と合うことを確かめます。
- **カーネル：** `Vpi::timingObject` がオブジェクトとその端子を持ち、`timingHandle` と `timingProperty`（`src/kernel/vpi_api.cpp`）が関係とプロパティを与えます。スコープの関係の表には `vpiModPath` と `vpiTchk` が加わります。`vpi_user.h` には Annex K の番号が加わり、新しく書き起こして `tests/unit/vpi_abi.c` で規格と照らしています。
- **VM：** `prepareVpiTiming` が SIR の行からオブジェクトを登録します。各宣言のカーネルの行（その行ごとのビットの組ごとに一つ、その順）と各チェックの番号を持たせ、段階 2 から 4 で使います。SIR の値を VPI の番号に写すだけで、何も判断しません。

### 実装中に分かったこと

- **データソースは、すべてのビューができたあとにそのネットを指すスロットで指します。** あとの端子やパスの条件が、ポートのつなぐネットのビューを作ることがあるので（`Lowerer::modulePathDeclaration`）、フロントはインスタンスのすべてのパスのあとでデータソースを解決します。最初の版はすぐに解決し、検証器が入れ子のインスタンスの行を拒みました。
- **ポートが記憶域を共有するとき、** 端子は自分のインスタンスの反映オブジェクトを指します。VM は同じスロットを持つものの中から、端子と同じスコープのものを選びます。端子は自分のビューを持つので、親のネットを共有するのは、ほかの端子が指さないポートを指すデータソースだけです。行列にはその形があります。
- **Icarus 13.0** は入力と出力の組ごとに一つのモジュールパスのオブジェクトを作り、行番号を持たず、タイミングチェックのオブジェクトを持ちません（2026-12-06 の調査、提案に記載）。遅延についての比較は段階 4 で行います。

### テスト

- `tools/gen_vpi_timing_matrix.py` を `cli/vpi_timing` が、シミュレーションの始めにすべてのスコープを歩くライブラリ `tests/probes/vpi/timing.c` で走らせます。5 個の設計と 614 行の期待値です。各設計はソースから走らせ、さらに SIR format 1 で保存して読み直したものからも走らせます。
  - すべてのパスの形。複数の端子を持つ並列と全結合、両方の極性、ベクトルとビット選択の端子、部分選択の端子、`inout` の入力、各エッジのエッジ感応パス、入力ポートを指す各極性のデータソース、端子がほかに指さないポート（インスタンスの中ではそのネットが親のネットです）、ポートでないネット、式のデータソース、`ifnone` と並ぶ条件付きパスです。
  - すべての種類のチェック。通知の変数とデータのイベントのあるものとないもの、エッジ制御指定子です。
  - 入れ物。トップのセル、入れ子のインスタンス、generate のループの中のセル（generate のスコープはパスを与えません）、`--timing-checks=off`、`--negative-timing-checks=on` での負の限界です。
- 期待値は、生成器の中で 37.39、37.40、Annex K から書いた宣言のモデルから作り、kirimasim とコードを共有しません。
- 新しい単体テスト：`ModulePathSir.PathDeclarationsPrintVerifyAndSurviveFormat1` と `ModulePathSir.MalformedPathDeclarationsFail`（13 個の不正な行と、3 つの正しいデータソース）、`TimingCheckWritten.RowsKeepTheLimitsAndTerminalsAsWritten` と `TimingCheckWritten.VerifierRefusesRowsThatDisagree` です。
- 新しいミュータントは 19 個で、どれも上のテストが捕まえます。ほかの 2 個は新しいコードに合わせました。

## 段階 2：`vpi_get_delays`

### 動くもの

- **モジュールパスでは**（38.10、30.5.1）、`no_of_delays` は 1、2、3、6、12 のどれかで、呼び出しはパスの 12 の遷移の遅延のうち、30.5.1 の順（`01`、`10`、`0z`、`z1`、`1z`、`z0`、`0x`、`x1`、`1x`、`x0`、`xz`、`zx`）で最初のその数だけを、実行が選ぶとおりに与えます。`pulsere_flag` があると、各遅延は 3 つの要素を取ります。遅延、その棄却の限界、そのエラーの限界で、単位は刻みです。`PATHPULSE$` の限界はその刻みです。遅延 *d* の百分率 *p*（`--pulse-reject`、`--pulse-error`）は、*p* × *d* / 100 を下回らない最小の整数の刻みとして読みます。これは実行が当てる限界です（O15 は丸めずに比べます）。
- **タイミングチェックでは、** `no_of_delays` は限界の数で、1 つ、`$setuphold`、`$recrem`、`$fullskew`、`$nochange` では 2 つです。限界は、O11 と O14 が変える前の、書かれたままの値として読みます。負の限界は `vpiScaledRealTime` では負として読みます。
- **時間の型：** `vpiSimTime` は全体の精度の刻みを `high` と `low` に与え、`vpiScaledRealTime` はオブジェクトのモジュールの時間単位で `real` を与えます。各要素の `type` には、求められた時間の型を入れます。
- **理由を付けて失敗し、何も書かないもの：** パスでもチェックでもないオブジェクト（インスタンス、端子）、遅らせるもののないパスと、シミュレーションの開始より前のパス（下記）、記述子や配列がないとき、`vpiSuppressTime` やほかの時間の型、`mtm_flag`、`append_flag`、オブジェクトが取らない数、チェックへの `pulsere_flag`、2<sup>64</sup> 刻み以上の遅延、`vpiSimTime` での負の限界です。確認はすべて、最初の要素を書く前に行います。

### 規則の置き場所

- **カーネル：** `vpi_get_delays`（`src/kernel/vpi_api.cpp`）がカーネルの行を読みます。パスの遅延と限界は、その宣言のカーネルの最初の行から取ります。一つの宣言の行は、M1 と M2 が作ったとおり、どちらも共有するからです（パスを指す `PATHPULSE$` はその宣言全体に当たります。[M2 の提案](p6-pulse-control-proposal.ja.md)の 3 節）。`configureModulePaths` は行を出力先と入力で並べ替え、それぞれの行の行き先を残すので、`Scheduler::modulePathAt` は与えられた順で行を見つけます。`pulseLimitTicks`（`module_path.h`）は限界を刻みで与え、実行が使う `pulseBelow` の隣にあります。チェックの書かれたままの限界は、段階 1 が SIR から作った VPI オブジェクトから取ります。
- **`vpi_user.h`** には `s_vpi_delay`、`p_vpi_delay`、`vpi_get_delays` が加わり、新しく書き起こしました。`tests/unit/vpi_abi.c` が 38.10 の欄の順と大きさを確かめます。
- SIR、フロント、VM は変わりません。

- **提案が決めていなかった 2 つの読み方**を、保守者の、推奨どおりの選択を承認するという常設の承認により決めました。
  - 出力をモジュールの中のどのドライバも駆動しないパスです。M1 はこのパスに遅らせるものを与えないので（O12）、実行にはその行がありません。その遅延の読み取りは理由を付けて失敗し、書き込みも同じにします。
  - パスの遅延を与える時期です。提案はオブジェクトをコンパイルの終わりから与えますが、実行はパスの行を `cbEndOfCompile` のあとに、強さのネットワークとともに作ります（`Interpreter::initializeStrengthNetwork` in `src/vm/vm.cpp`）。そこでパスの遅延はシミュレーションの開始から与え、それより前の呼び出しはそう述べる理由を付けて失敗します。チェックの限界は SIR から取るので、コンパイルの終わりから与えます。

### 実装中に分かったこと

- **カーネルの行は与えた順ではありません。** `configureModulePaths` が並べ替えるので、VPI オブジェクトの行の一覧には、順から置き場所への表が要ります。行列は並べ替えで行が動くようにパスを宣言します。出力の順にパスを並べた最初の版では並べ替えが何も変えず、表のない引き方でも通っていました。

### テスト

- `tools/gen_vpi_delay_matrix.py` を `cli/vpi_delays` が、シミュレーションの始めにすべてのインスタンスのすべてのパスとチェックを読むライブラリ `tests/probes/vpi/delays.c` で走らせます。8 個の設計と 1,290 行の期待値です。各設計はソースから走らせ、さらに SIR format 1 で保存して読み直したものからも走らせます。
  - パス：宣言した 5 つの数 × 読む 5 つの数 × 2 つの時間の型 × `pulsere_flag` のあるなしを、トップの単位より細かいものと粗いものの 2 つの時間尺度で、既定の限界、切り上げの要る百分率、モジュールと一つのパスの `PATHPULSE$` のもとで確かめます。一つの出力への 2 本のパスを入力の順と逆に宣言し、カーネルの並べ替えで行が動くようにします。
  - チェック：12 種類すべてを両方の時間の型で確かめ、`--negative-timing-checks=on` のもとで `$setuphold`、`$recrem`、`$nochange` の書かれたままの負の限界を確かめます。
  - エラー：失敗する形のそれぞれと、2<sup>64</sup> 刻み以上の遅延と、遅らせるもののないパスと、`cbEndOfCompile` でのパスです。どれも配列に触れないことを確かめます。そこでもチェックは読めます。
- 期待値は、12 の遷移の遅延を与える `tools/module_path_reference.py` の `table()`（表 30-2、30-3）と、生成器の中に書いた提案の 3 節から作ります。
- 新しい単体テスト：`ModulePathPulses.LimitInTicksIsTheBoundaryThatPulseBelowApplies` は、すべての百分率と 401 までの遅延で `pulseLimitTicks` を素直な切り上げと照らし、それらと 2<sup>64</sup> に近い遅延で境界を `pulseBelow` と照らします。
- 新しいミュータントは 18 個で、どれも捕まります。

## 段階 3：モジュールパスへの `vpi_put_delays`

### 動くもの

- **引数と値**（38.32、提案の 4 節）：引数、数、順は読み取りと同じです。形は `time_type` が与えるので、各要素の `type` は見ません。`vpiSimTime` は 64 ビットの刻みを与えます。`vpiScaledRealTime` はパスのモジュールの時間単位で `real` を与え、`vpi_put_value` に与えた遅延と同じように刻みに丸めます（SCHEDULER_SPEC 1）。
- **遅延：** *n* 個の値は、*n* 個の値を持つ宣言と同じように 12 の遷移の遅延になり（30.5.1）、宣言のすべての行、つまり入力と出力のビットのすべての組に及びます。
- **パルスの限界：** `pulsere_flag` があると、各遅延はその棄却とエラーの限界を伴い、遅延と同じように 12 の遷移に広げます。ないときは、各遷移は限界を時間として保ちます。百分率は書き込みの前の遅延の刻み、つまり読み取りが与えた数になり、刻みの限界はそのままです。
- **時期：** 読み取りと同じくシミュレーションの開始からです。ただし `cbReadOnlySynch` の中では、`vpi_put_value` と同じように失敗します（A13）。書き込みのあとに予定したパスの出力の遷移は、新しい遅延と限界を取ります。すでに予定した遷移は時刻を保ちます。パルスは、それを終える遷移を予定する時に、その遷移の限界で判定します。書き込みのあとに終わるパルスは、新しい限界で判定します。
- **理由を付けて失敗し、何も変えないもの：** 読み取りで失敗する形、負の値、数でない値、無限大、2<sup>64</sup> 刻み以上の値、棄却の限界を下回るエラーの限界、`cbReadOnlySynch` の中の書き込み、段階 4 で入るタイミングチェックへの書き込みです。確認はすべて、何かを変える前に行います。

### 規則の置き場所

- **カーネル：** `Scheduler::writeModulePathDelays`（`src/kernel/module_path.cpp`）が、宣言のすべての行に遅延を、与えられたときは限界も書きます。先にすべての行を確かめ、保つ限界を計算するので、失敗する書き込みはどの行も変えません。限界が遷移ごとに異なるようになった行は種類 `ModulePathPulseLimits::Transitions` を取り、刻みの限界を行の隣の表（`modulePathTransitionLimits_`）に持ちます。こうしてほかの宣言の行は形を変えません。`pulseLimitsOf` は、一つの遷移についての行の限界を、実行と読み取りに与えます。実行が遅延を選ぶときは選んだ遷移も残すようにし、`modulePathTransition` が 12 の遷移の番号を両方のために一か所で決めます。
- **VPI：** `vpi_put_delays`（`src/kernel/vpi_api.cpp`）は引数の確認を `vpi_get_delays` と共有し（`delayRequest`）、値を刻みに直し、カーネルの `modulePathDelays` で広げて、カーネルを呼びます。単体テストが、各数について、`modulePathDelays` がフロントの使う `sir::normalizeModulePathDelays` と一致することを確かめます。
- **`vpi_user.h`** に `vpi_put_delays` が加わりました。SIR、フロント、VM は変わりません。
- 2<sup>64</sup> 刻み以上の遅延で遷移を予定すると、宣言した遅延と同じように、実行はすでにエラーで終わります。書いた遅延も同じ確認を通ります。

### 実装中に分かったこと

- **何がパルスか。** 最初の単体テストは、立ち上がりの遅延 4 のもとで 7 刻み離れた 2 つの変化からパルスを期待していました。立ち上がりは立ち下がりが来る前に公開されるので、パルスはありません。誤っていたのはテストで、カーネルではありません。テストは今、パルスより長い立ち下がりの遅延と、新しい遅延の百分率とは異なる、前から保った限界を使います。
- **行列は読み方を見分けなければなりません。** `--pulse-reject=30 --pulse-error=70` と `PATHPULSE$` のもとで、最初の版のパルスの幅は、限界を刻みとして保っても、新しい遅延の百分率として取り直しても、同じ出力になりました。幅 15 で見分けられます。生成器は今、どの実行の場合でも、期待値がもう一方の読み方の出力と異なることを確かめます。

### テスト

- `tools/gen_vpi_delay_write_matrix.py` を `cli/vpi_delay_writes` が、書き込みと読み取りの台本を plusarg `+writes=<file>` で受け取るライブラリ `tests/probes/vpi/delay_writes.c` で走らせます。13 個の設計と 1,390 行の期待値です。各設計はソースから走らせ、さらに SIR format 1 で保存して読み直したものからも走らせます。
  - 往復：20 本のパスに、シミュレーションの開始で、5 つの数 × 2 つの時間の型 × `pulsere_flag` のあるなしの一つずつを書き、限界とともに 12 個として読み戻します。続いて時刻 5 に、各パスに遅延 1 つだけを書き直し、限界が保たれることを確かめます。2 つの時間尺度で、既定の限界、切り上げの要る百分率、モジュールと一つのパスの `PATHPULSE$` のもとで行います。
  - 実行：1 ビットのパスと、2 つの入力を持つフルパス（2 行）に、実行中に 3 回書きます（立ち上がりと立ち下がりだけ、それらとその限界を scaled の実数で、前に書いた限界を保つ 12 個の値だけ）。限界のそれぞれの種類のもとで行います。3 回目の書き込みのあと、入力は `x` と `z` を通って 12 の遷移を一度ずつたどるので、書いた値はどれも 1 ビットのパスの出力に表れます。公開される変化は `tools/module_path_reference.py` から作ります。その `run()` は、時刻を持つ書き込みと、遷移ごとの限界を受け取るようになりました。
  - エラー：失敗する形のそれぞれのあとに、何も変わっていないことを示す読み取りを置きます。`cbEndOfCompile` での書き込み、2 つの時刻での `cbReadOnlySynch` の中の書き込み、遅らせるもののないパスへの書き込み、タイミングチェックへの書き込みも確かめます。書く各要素の `type` はもう一方の時間の型にしてあり、呼び出しはそれを見ません。
- 新しい単体テスト：`ModulePathWrites.KernelSpreadsValuesAsTheFrontDoes`、`ModulePathWrites.RefusedWritesChangeNothing`、`ModulePathWrites.LaterTransitionsTakeTheWrite`。
- 新しいミュータントは 13 個で、どれも捕まります。コードが動いた M2 と段階 2 のミュータントも走らせ直し、どれも捕まります。

## 段階 4：タイミングチェックへの `vpi_put_delays` と M7 の終わり

### 動くもの

- **引数と値**（38.32、提案の 4 節）：チェックは、限界の数だけの値を引数の順に取ります。1 つ、または `$setuphold`、`$recrem`、`$fullskew`、`$nochange` では 2 つです。チェックにはパルスの限界がないので、`pulsere_flag` は失敗します。時間の型とその変換はパスの遅延と同じですが、符号を持ちます。限界は 2<sup>63</sup> 未満の 64 ビットの刻みの数です。
- **実行がそのまま取る値：** 0 以上の限界と、`$nochange` の任意の開始のオフセットです。負の開始のオフセットを書くと、ソースに負のオフセットを書いたときと同じく、窓は先行エッジのあとに始まります。`$width` のしきい値は限界ではないので、値を保ちます。読み取りは書いた値を返します。
- **時期：** 読み取りと同じくコンパイルの終わりからです。ただし `cbReadOnlySynch` の中ではできません。チェックは事象を、それを評価する時に有効な限界と比べます。組のもう一方の事象が書き込みより前に来ていても同じです。
- **提案が決めていなかった 3 つの読み方**を、保守者の、推奨どおりの選択を承認するという常設の承認により決め、UNSPECIFIED_BEHAVIOR の M7 に記録しました。
  - タイマーが閉じる `$timeskew` と `$fullskew` の窓（`event_based` なし）は、開いた時の閉じる時刻と限界を保ちます。パスのすでに予定した遷移が時刻を保つのと同じです。
  - `$nochange` の窓は、後続エッジに、データの事象を評価する時に有効な終わりのオフセットを足した時刻に終わります。後続エッジのあとに書いた終わりのオフセットは、閉じつつある窓の終わりを動かします。
  - `--negative-timing-checks=on` のもとでは、O14 が遅延信号を今の限界に合わせて解いているので、すべての `$setuphold` と `$recrem`、および O14 が遅延信号を読ませたすべてのチェックへの書き込みは、そのオプションを名指す理由を付けて失敗します。ほかのチェックは書き込みを取ります。違反の限界とオフセットは、報告する時に有効なものを表示します。
- **理由を付けて失敗し、何も変えないもの：** 読み取りで失敗する形、チェックが取らない数、`pulsere_flag`、`$nochange` の開始のオフセット以外の負の値、数でない値、無限大、2<sup>63</sup> 刻み以上の値、`cbReadOnlySynch` の中の書き込み、O14 が解いたチェックへの書き込みです。

### 規則の置き場所

- **カーネル：** `Scheduler::writeTimingCheckLimits`（`src/kernel/timing_check.cpp`）が、数を `timingCheckLimitCount` と照らし、符号を確かめて、チェックの限界を書きます。`timingCheckLimitCount` は、各種類の限界の数を VPI とカーネルのために一か所で決めます。`Scheduler::timingEvent` の各評価は、もともとその時の限界を読みます。前もって計算した時刻を保っていた 2 つの種類は、読み方が必要とするものを保つようになりました。スキューの窓は開いた時の限界（`windowLimit`）を保ち、タイマーはそれを報告します。`$nochange` は後続エッジの時刻（`trailing`）を保ち、データの事象ごとに終わりのオフセットを足します。`Scheduler::timingViolation` が、その時に有効な `$nochange` の終わりのオフセットを元の項で与え（`TimingViolation::end`）、VM がそれを表示します。
- **VPI：** `vpi_put_delays`（`src/kernel/vpi_api.cpp`）は引数の確認を読み取りと共有し（`delayRequest`）、O14 が解いたチェックを拒み、値を符号ごと変換し、カーネルを呼び、値を VPI オブジェクトに保ちます。読み取りはそれを返します。
- **フロントと SIR：** `planNegativeTimingChecks`（`src/front/lower_timing_check.cpp`）が、組み合わせのチェックと、端子を遅延信号に移した各チェックに `WrittenTimingCheck::solved` の印を付けます。O14 が解いたチェックを決めるのはここ一か所です。SIR v1 の省略可能な欄 `solved`（テキストは `written-solved`）がそれを運び、レビュー済みの契約もそれを取りました。VM はそれを VPI オブジェクトに渡します。

### 実装中に分かったこと

- **参照は限界を時刻の関数として取る必要がありました。** `tools/timing_check_reference.py` は、各組を固定の限界と比べていました。その `violations()` は今、書き込みを受け取り、各事象を評価する時に有効な限界と比べます。タイマーの窓は開いた時の限界を取ります。書き込みがなければ、既存の 3 つのタイミングチェックの行列での結果はファイルごとに同じです。
- **Icarus 13.0 はインスタンスのパスを別の順でたどります**（最後の宣言が先。kirimasim はソースの順を与え、標準は順を決めていません）。位置でパスを選ぶプローブは、2 つのシミュレータで別のパスに書きます。比較では遅延でパスを選びます。

### Icarus 13.0 との比較

Icarus 13.0 が持つ形について（提案の 7 節「テスト」）：1 入力 1 出力の 2 本のパス `(a => y) = (6, 10)` と `(b => z) = (1, 2, 3)` を持つセルで、フラグなしに、5 つの数のそれぞれで `vpiSimTime` として読みます。シミュレーションの開始で 2 本目のパスに 1 個と 6 個の値を、1 本目に 2 個の値を書き、実行中に 1 本目に 3 個と 12 個の値を書き、それぞれ 12 個として読み戻します。そして、入力が `0`、`1`、`x` を通る実行での 1 本目のパスの出力を比べます。Icarus 13.0（`vvp`、Homebrew の cellar にあるリリース）と kirimasim の出力は、行ごとに同じでした（2026-12-06 のプローブ。リポジトリには置いていません）。Icarus にはタイミングチェックのオブジェクトがないので、チェックは比べていません。

### 両方の段

提案の終了条件（7 節）は、行列が両方の段で通ることです。`cli/vpi_timing`、`cli/vpi_delays`、`cli/vpi_delay_writes` は今、各場合を `--tier=vm` と `--tier=native` で、ソースからと、読み直した SIR format 1 から走らせます。どちらの段でもオブジェクトは VM が登録し（`prepareVpiTiming`）、書き込みは、両方の段が使うカーネルのパスとチェックの行を変えます。

### テスト

- `tools/gen_vpi_delay_write_matrix.py` にチェックの設計を 4 つ加えました。合わせて 17 個の設計と、標準出力の 1,504 行の期待値です。その実行器は、標準エラーの違反を期待するものと、その数とも比べるようになりました。
  - `check_run`：12 のチェックをそれぞれ自分のセルに置き、実行中に限界を、刻みで一度、scaled の実数で一度書くので、組が書き込みをまたぎます。コンパイルの終わりに書く `$setup` もあります。違反は 33 個で、`tools/timing_check_reference.py` から作ります。生成器は、書き込みがどのチェックの違反も変えることを確かめます。
  - `check_scaled`：精度 1 ps のもとの `1ns/100ps` のセルで、scaled の実数を刻みに丸め、セルの単位で読み戻します。`$nochange` の負の開始のオフセットも書きます。
  - `check_errors`：限界 1 つと 2 つのチェックで失敗する形のそれぞれのあとに、何も変わっていないことを示す読み取りを置きます。`$nochange` の負の開始のオフセットは取られ、`$setuphold` のものは取られません。`cbReadOnlySynch` の中の書き込みも確かめます。
  - `check_solved`：`--negative-timing-checks=on` のもとで、`$setuphold`、その遅延信号を読む `$setup`、遅延が 0 の `$recrem` への書き込みは失敗し、ほかの信号の `$setup` への書き込みは取られます。
  - 段階 3 のエラーの場合は、チェックに書かなくなりました（この段階のコミットの前の、別のコミットです）。
- 新しい単体テスト：`TimingCheckLimitWrites.RefusesWhatNoCheckTakes`、`TimingCheckLimitWrites.ThePairTakesTheLimitInForceAtItsEvaluation`、`TimingCheckLimitWrites.ATimerWindowKeepsTheLimitItOpenedWith`、`TimingCheckLimitWrites.TheEndOfANoChangeWindowIsTheOffsetAtTheDataEvent`、`TimingCheckWritten.ChecksWhoseDelaysWereSolvedAreMarked`。
- 新しいミュータントは 15 個で、どれも捕まります。`$nochange` のオフセットを元の項で確かめていた M4 のミュータントは、コードを追ってカーネルに移り、捕まります。

## M7 の終わり

M7 は完了です。モジュールパスとタイミングチェックのオブジェクト、その遅延と限界の読み取り、その書き込みが、VPI_SPEC.md「モジュールパス、タイミングチェックとその遅延」のとおりに動き、行列は両方の段で通り、パスは Icarus 13.0 と一致します。提案のとおり M7 の外にあるもの：プリミティブのオブジェクトとその遅延、モジュール間パス（M6 の SDF とともに）、条件と端子の式、`min:typ:max` の値、`append_flag`。
