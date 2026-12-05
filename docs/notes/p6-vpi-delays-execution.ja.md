# P6 M7：モジュールパス、タイミングチェックとその遅延の VPI

[English](p6-vpi-delays-execution.md) · この日本語版は英語版に従います。食い違うときは英語版が優先します。

日付：2026-12-06。[承認された提案](p6-vpi-delays-proposal.ja.md)の段階 1 の記録です。M7 は [P6 タイミング計画](p6-timing-plan.ja.md)の一つです。段階 1 は、4 種類のオブジェクトとそのプロパティと関係を読み取り専用で与え、それらを映す SIR の行を加えます（提案の 2、6、8 節）。`vpi_get_delays` と `vpi_put_delays` は段階 2 から 4 で入ります。

## 動くもの

- **オブジェクト**（37.39、37.40）。ほかの静的オブジェクトと同じく反映が有効なとき（VPI ライブラリか、DPI の context import があるとき）、各モジュールインスタンスは `vpi_iterate(vpiModPath, instance)` でパス宣言を、`vpi_iterate(vpiTchk, instance)` でタイミングチェックを、ソースの順に与えます。ほかのスコープはどちらも与えず、呼び出しは理由を付けて失敗します。一つの `vpiModPath` は、書かれたままの一つの宣言で、そのすべての端子を持ちます。
- **プロパティと関係**は提案の 2 節のとおりです。パスの `vpiPathType`、`vpiPolarity`、`vpiDataPolarity`、`vpiModPathHasIfNone`、パス端子の `vpiDirection` と `vpiEdge`、チェックの `vpiTchkType` とその端子の `vpiEdge`、4 種類すべての `vpiLineNo` と `vpiFile` です。パスは `vpiModPathIn`、`vpiModPathOut`、`vpiModDataPathIn` で端子を、チェックは `vpiTchkRefTerm` と `vpiTchkDataTerm` で端子を、`vpiTchkNotifier` で通知の変数を与えます。`vpiModule` と `vpiInstance` はインスタンスを与え、端子は自分のパスかチェックを与えます。端子は `vpiExpr` で、ネットか、ビット選択なら `vpiNetBit` を与えます。
- **理由を付けて失敗するもの：** `vpiName` と `vpiFullName`、`vpiCondition`、`vpiDelay`、チェックの `vpiExpr` の反復、部分選択の端子と式であるデータソースの `vpiExpr`、`vpi_get_value` と `vpi_put_value`、表にないプロパティです。
- **提案が決めていなかった読み方**を、保守者の、推奨どおりの選択を承認するという常設の承認により決めました。エッジ感応パスのデータソースの向きです。提案はパス端子に、それが指すポートの宣言された向きを与えます。データソースはポートでないネットを指すことも、式であることもあり、そのときは `vpiNoDirection` を与えます。
- **`--timing-checks=off` では**チェックを下ろさないので、インスタンスはチェックのオブジェクトを与えません。パスは与えます。**`--negative-timing-checks=on` では**、チェックの端子は書かれたままのネットを指し、実行が読む遅延信号（O14）は指しません。
- **ネイティブ層**はモジュールパスかタイミングチェックのある設計を断るので（提案の 6 節）、これらのオブジェクトはいつも VM が与えます。

## 規則の置き場所

- **フロント：** `Lowerer::writtenTerminal`（`src/front/lower_module_path.cpp`）は、書かれたままの端子を記録します。宣言と、それが指すビット（全体、1 ビット、部分、式）です。`Lowerer::prepareModulePaths` は宣言ごとに一つの `PathDeclaration` を作り、各端子のポートの宣言された向きとデータソースのネットを持たせ、その行から宣言を指させます。`Lowerer::lowerTimingCheck`（`src/front/lower_timing_check.cpp`）は、O11 と O14 の前の、選択と換算をした書かれたままの限界と、書かれたままの端子を残します。`Lowerer::buildForeignReflection` は反映が無効なとき両方を捨てるので、反映のない SIR は変わりません。
- **SIR：** `sir::PathDeclaration`、`sir::WrittenTerminal`、`sir::WrittenTimingCheck` と、SIR v1 の省略可能な欄 `Design::pathDeclarations`、`ModulePath::declaration`、`TimingCheck::written` です。レビュー済みの契約 `docs/spec/sir-v1-contract.txt` もこれらを持ちます。検証器（`verifyModulePaths`、`verifyTimingChecks`、`writtenTerminalValid`）は、行が反映のあるときだけにあること、入力が input か inout のポート、出力が output か inout のポートであること（30.4.2）、データソースがエッジ感応パスにだけあること（30.4.3）、行の宣言とチェックの端子が実行の使う行と合うことを確かめます。
- **カーネル：** `Vpi::timingObject` がオブジェクトとその端子を持ち、`timingHandle` と `timingProperty`（`src/kernel/vpi_api.cpp`）が関係とプロパティを与えます。スコープの関係の表には `vpiModPath` と `vpiTchk` が加わります。`vpi_user.h` には Annex K の番号が加わり、新しく書き起こして `tests/unit/vpi_abi.c` で規格と照らしています。
- **VM：** `prepareVpiTiming` が SIR の行からオブジェクトを登録します。各宣言のカーネルの行（その行ごとのビットの組ごとに一つ、その順）と各チェックの番号を持たせ、段階 2 から 4 で使います。SIR の値を VPI の番号に写すだけで、何も判断しません。

## 実装中に分かったこと

- **データソースは、すべてのビューができたあとにそのネットを指すスロットで指します。** あとの端子やパスの条件が、ポートのつなぐネットのビューを作ることがあるので（`Lowerer::modulePathDeclaration`）、フロントはインスタンスのすべてのパスのあとでデータソースを解決します。最初の版はすぐに解決し、検証器が入れ子のインスタンスの行を拒みました。
- **ポートが記憶域を共有するとき、** 端子は自分のインスタンスの反映オブジェクトを指します。VM は同じスロットを持つものの中から、端子と同じスコープのものを選びます。端子は自分のビューを持つので、親のネットを共有するのは、ほかの端子が指さないポートを指すデータソースだけです。行列にはその形があります。
- **Icarus 13.0** は入力と出力の組ごとに一つのモジュールパスのオブジェクトを作り、行番号を持たず、タイミングチェックのオブジェクトを持ちません（2026-12-06 の調査、提案に記載）。遅延についての比較は段階 4 で行います。

## テスト

- `tools/gen_vpi_timing_matrix.py` を `cli/vpi_timing` が、シミュレーションの始めにすべてのスコープを歩くライブラリ `tests/probes/vpi/timing.c` で走らせます。5 個の設計と 614 行の期待値です。各設計はソースから走らせ、さらに SIR format 1 で保存して読み直したものからも走らせます。
  - すべてのパスの形。複数の端子を持つ並列と全結合、両方の極性、ベクトルとビット選択の端子、部分選択の端子、`inout` の入力、各エッジのエッジ感応パス、入力ポートを指す各極性のデータソース、端子がほかに指さないポート（インスタンスの中ではそのネットが親のネットです）、ポートでないネット、式のデータソース、`ifnone` と並ぶ条件付きパスです。
  - すべての種類のチェック。通知の変数とデータのイベントのあるものとないもの、エッジ制御指定子です。
  - 入れ物。トップのセル、入れ子のインスタンス、generate のループの中のセル（generate のスコープはパスを与えません）、`--timing-checks=off`、`--negative-timing-checks=on` での負の限界です。
- 期待値は、生成器の中で 37.39、37.40、Annex K から書いた宣言のモデルから作り、kirimasim とコードを共有しません。
- 新しい単体テスト：`ModulePathSir.PathDeclarationsPrintVerifyAndSurviveFormat1` と `ModulePathSir.MalformedPathDeclarationsFail`（13 個の不正な行と、3 つの正しいデータソース）、`TimingCheckWritten.RowsKeepTheLimitsAndTerminalsAsWritten` と `TimingCheckWritten.VerifierRefusesRowsThatDisagree` です。
- 新しいミュータントは 19 個で、どれも上のテストが捕まえます。ほかの 2 個は新しいコードに合わせました。

## まだのもの

- 段階 2 から 4。`vpi_get_delays`、パルス限界を含むパスへの `vpi_put_delays`、チェックへの `vpi_put_delays` と、Icarus との比較、M7 の終わりです。
