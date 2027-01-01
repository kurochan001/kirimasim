# よくある質問（FAQ）

[English](FAQ.md) · [文書案内](README.ja.md) · [プロジェクトREADME](../README.ja.md)

ツールを使う前に、[オープンソースツールと認められた用途](OPEN_SOURCE_TOOLS.ja.md)で、期待値の根拠にできる範囲や利用条件を確認してください。


検証済みの構文と制限は[対応機能一覧](P1_SUPPORT.ja.md)、用語は[用語集](GLOSSARY.ja.md)を参照してください。

- [実行の開始と確認](#実行の開始と確認)
- [対応範囲と比較結果](#対応範囲と比較結果)
- [値・スケジューリング・寿命](#値スケジューリング寿命)
- [波形・上限・性能](#波形上限性能)
- [開発と貢献](#開発と貢献)

<a id="start-and-inspect-a-run"></a>

## 実行の開始と確認

<a id="can-i-use-kirimasim-on-my-project-now"></a>

### 今すぐ自分の設計で使えますか？

0.7.6 では対応範囲の RTL と UVM を含むテストベンチを共通カーネルで実行できます。まず既定の 4 値 VM で試し、対応する RTL では `--tier=native` も試してください。[ユーザーマニュアル](USER_MANUAL.ja.md)、[言語機能の制限](P1_SUPPORT.ja.md)、[UVM の検証記録](notes/p5-uvm-bringup.ja.md)で設計に必要な機能を確認できます。

<a id="what-should-i-record-when-a-result-needs-reproducing"></a>

### 再現のために何を残せばよいですか？

入力の順序、top、作業ディレクトリ、指定、seed、stdout、stderr、終了コードを残します。
実行ファイルが古い場合もあるため、`git rev-parse HEAD`と実行ファイルの`--version`の両方を保存します。
[検証ガイド](VALIDATION.ja.md)と[不具合調査](DEBUGGING.ja.md)に手順と独自の最小例があります。

<a id="why-can-parse-succeed-while-simulation-reports-unsupported"></a>

### parse が通っても、実行時に未対応になるのはなぜですか？

`parse`はslangの前処理・構文解析・型検査・エラボレーションを行います。
通常実行では、さらにSIRへの変換・検証・対応済みruntimeでの実行が必要です。
`--dump-sir`は変換と検証をしてテキストを出し、シミュレーションはしません。
完全な実行ファイルの保存でもありません。[3つの実行形式](REFERENCE_MANUAL.ja.md#起動形式と表記)を参照してください。

<a id="why-does-it-stop-at-an-unsupported-construct-instead-of-skipping-it"></a>

### 対応していない構文を、飛ばさずに止まるのはなぜですか？

飛ばすと、正しく見える誤った結果を出すおそれがあるためです。通常の未対応ソースは、
デザインを動かす前に位置付きの診断と終了2で報告します。入力の不正・未対応・実行時の
デザインエラーが終了2を共有するため、診断文も残してください。
内部の失敗（終了3）は別の報告対象です。[終了コード](REFERENCE_MANUAL.ja.md#終了と終了コード)で区別します。

<a id="can-i-pass-every-slang-option-including---compat"></a>

### --compat など、slang のすべての指定を渡せますか？

いいえ。driverが公開するのは[一覧にある入力指定](REFERENCE_MANUAL.ja.md#入力オプション)です。
`-W<name>`・`-Wno-<name>`・`-Werror[=<name>]`はフロントエンドの警告方針を指定順で渡しますが、
実行時エラーや資源上限を無効にはしません。`--compat=default|vcs|all`とエラボレーション上限4種は
直接指定できます。モードは固定版フロントエンドのプロファイルで、省略時は厳格です。
受理されても実行の対応がない形は残り、緩めたwriter競合はコンパイルエラーとして拒否します。
成功や隠れた検証器の不具合にはしません。[モードの違い](notes/compatibility-execution.ja.md)を参照してください。
一覧にない単体slangの指定が、driverでも自動的に使えるわけではありません。

<a id="why-is-a-header-module-or-data-file-not-found"></a>

### ヘッダ・module・データファイルが見つからないのはなぜですか？

includeの探索先（`-I`・`+incdir+`）、moduleライブラリ（`-y`・`--libdir`）、実行時のファイル名は別のものです。
`-f`内のパスと`$fopen`・`$readmemh`の名前は、ファイルリスト自身の配置先ではなく、
作業ディレクトリが基準です。[入力の探索](USER_MANUAL.ja.md#入力と実行モードの選択)を参照してください。

<a id="where-do-design-output-statistics-and-diagnostics-go"></a>

### デザイン出力・統計・診断はどこへ出ますか？

デザイン出力と最後の`--stats=json`の要約はstdout、診断・infoはstderrへ出ます。
統計を有効にすると、stdoutは一つのJSON文書とも、デザインの文章だけとも限りません。
出力を分けて保存し、最後の要約の行を解析してください。必要な場合はdriverがJSONの前に改行を挿入します。

```sh
build/dev/src/driver/kirimasim --stats=json demo.sv > run.out 2> diagnostics.log
tail -n 1 run.out
```

[出力と統計](USER_MANUAL.ja.md#出力と統計の取得)に詳しい説明があります。

<a id="coverage-and-comparison-results"></a>

## 対応範囲と比較結果

<a id="document-states"></a>

### 仕様が承認済みなら、その機能は今使えますか？

いいえ。**提案中**は判断を求める段階、**承認済み**は合意した契約、**実装済み**は明記した制限内での実行対応、**検証済み**は記録した版で実施した確認を表します。利用できる範囲は[P1対応機能](P1_SUPPORT.ja.md)、根拠の読み方は[検証ガイド](VALIDATION.ja.md#根拠の種類を分ける)を確認し、日付付きの記録や将来のインターフェースの承認だけで、現在の対応やP1完了を判断しないでください。四つの段階は次の順です。

```mermaid
flowchart LR
    proposed["提案中<br/>判断を求める"] --> approved["承認済み<br/>契約が合意された"]
    approved --> implemented["実装済み<br/>明記の制限内で動く"]
    implemented --> validated["検証済み<br/>記録した版で確認された"]
```

矢印は、次の段階まで済んでいる意味ではありません。各段階はそれぞれ独立した記録を要します。

<a id="is-p1-complete-now-that-the-numerical-gates-pass"></a>

### 数値の条件を満たしたら P1 は完了ですか？

P1 は、2026-11-15 にコミット `241e6aaf` で完了と判定しました（[M8 の報告](notes/p1-m8-report.ja.md)）。
数値だけでは足りず、P1 は [P1_SCOPE](spec/P1_SCOPE.ja.md) の閉じた完了一覧で終わります。承認済みの値とスケジューリングの規則を保ち、
それらの数値に加えて、Icarus 13.0 と比べる固定プローブ、名前を挙げた機構、差のあるプローブごとの根拠、
M8 の報告が必要です。人による仕様照合は P7 以降に実施します。
有限のプローブ、固定1,466件の母集団、sv-testsの件数、連続したfuzzは別の根拠です。
[P1の条件](../README.ja.md#p1-の合格条件)と[残作業](P1_SUPPORT.ja.md#残っている作業と対象範囲)を確認してください。

<a id="why-do-the-comparison-counts-change-from-95-to-131-to-145"></a>

<a id="比較件数が-95131145156-と変わるのはなぜですか"></a>
<a id="why-do-the-comparison-counts-change-from-95-to-131-to-145-to-156"></a>

### プローブ・CTest・固定母集団の件数が違うのはなぜですか？

11月19日の[Icarus 13.0との比較](measurements/2026-11-19/slang-e81bcd25-probes.json)では、固定188プローブのうち187件を評価しました。対象外の1件は `wire real` 拡張を使う入力です。

[`8ebbc67a0c9c`](VALIDATION.ja.md#p7-checks) の CTest は dev・ASan・UBSan が各 23,991 件、Release が 23,992 件です。P1固定母集団は1,466入力です。CTestの1件で複数のソースを実行する場合があり、sv-testsも専用の母集団を使います。それぞれの分母と測定日は[検証件数の記録](VALIDATION_COUNTS.ja.md)にあります。

<a id="what-are-the-five-gaps-in-the-latest-finite-inventory"></a>

<a id="what-are-the-three-gaps-in-the-latest-finite-inventory"></a>

### 残る生の差のうち、P1で必須なのはどれですか？

P1完了時点と11月19日の固定版のどちらでも**必須範囲の不足は0件**です。完了時点では密なUDPの入力がフロントエンドで時間切れとなり、そのソースに限る例外を適用しました。固定版slang `e81bcd25` ではこの入力が通り、対象外は `real_net` のみです。参照出力と期待値の不一致25件は別に記録しています。[完了判定の根拠](notes/p1-m8-report.ja.md)・[固定版の比較](measurements/2026-11-19/slang-e81bcd25-probes.json)

ポートに関する当時の結果は、[145件](measurements/2026-11-01/icarus13-port-effective-kinds.json)・[156件](measurements/2026-11-01/icarus13-converting-ports.json)・[171件](measurements/2026-11-01/icarus13-partial-inout-ports.json)の測定記録にあります。


<a id="my-design-prints-something-different-from-icarus-verilog-or-verilator-which-is-right"></a>

### Icarus Verilog や Verilator と違う値を表示します。どちらが正しいですか？

記載した期待値を保ち、規格と承認済みの契約を確認します。[参照側の不一致](GLOSSARY.ja.md#reference-mismatch)と
[参照側が通る不足](GLOSSARY.ja.md#passing-reference-gap)は別です。順序や任意のポートcollapseによっては、
複数の結果が合法です。固定プローブでは、参照出力が期待値と異なる25件について個別に根拠を記録しています。[不一致のレビュー](notes/p1-reference-mismatch-grounds.ja.md)

<a id="how-does-it-differ-from-icarus-verilog-and-verilator"></a>

### Icarus Verilog や Verilator と何が違いますか？

kirimasimは承認済みの4値と全リージョンのスケジューリングを、共有カーネルで実行することを目指します。
第1層はSIRを解釈し、第2層は対応するRTLをC++にコンパイルします。他の処理系は比較の根拠であり、期待値の正本ではありません。
機能と速さの比較は[測定記録](BENCHMARKS.ja.md)に書いた版・入力・指定の範囲で読み、
すべての設計や他ツールの現在の版についての一般的な優劣とは扱いません。

<a id="how-does-it-differ-from-lyra"></a>

### Lyra と何が違いますか？

[記録したLinux比較](BENCHMARKS.ja.md#linuxwsl2での開発版比較2026-10-25)の対象はLyra `63922502ff0a`と、
そこに記載したkirimasimの版です。backend、ビルドできた設計、時間は、その版の観測として読んでください。
今回の文書更新ではLyraの現在の版や機能を再測定していません。コマンドの移行は[移行ガイド](PORTING.ja.md)を参照してください。
外部ツールの例も、それぞれ根拠と制限を記載しています。

<a id="do-you-check-against-commercial-simulators"></a>

### 商用シミュレータでも確認していますか？

本プロジェクトでは、商用SystemVerilogシミュレータのライセンスを保有していません。
商用製品では確認しておらず、今後も本プロジェクトでは実行・比較を行わない方針です。商用シミュレータのリバースエンジニアリング、逆コンパイル、内部の調査も行いません。
第三者が得た商用シミュレータの出力・診断も、テスト期待値の作成や実装判断へ流用しません。
結果を非公開にするだけで利用条件を満たすとは判断しません。期待値はIEEE 1800-2023と
承認済みのプロジェクト仕様に基づき、独立した参照モデルと、文書に記録した比較環境で確認します。

公開契約の例として、[Synopsys Cloud Service Agreement 2024](https://www.synopsys.com/cloud/service-agreement.html)の
§9.3.2・§9.3.5・§9.3.7には、リバースエンジニアリング、競合製品の開発・改良への利用、
ベンチマーク目的の利用・結果開示に関する禁止事項があります。2026-11-01には、ログインや
製品ライセンス認証なしで本文を閲覧できる公開ページでした。公開契約文の閲覧と製品ライセンスの
保有は別で、この例示は、本プロジェクトが当該契約を締結していることや、当該契約が
本プロジェクトへ適用されることを示すものではありません。

適用条件は製品・契約・法域によって異なり、通常の動作確認が常に禁止される、または
リバースエンジニアリングに当たるという断定ではありません。商用製品を利用しないのは、
このプロジェクトの運用方針です。商用製品での実行可否や期待値との一致は未確認です。
[投稿方針](#may-i-include-commercial-simulator-output-or-diagnostics-in-an-issue)も参照してください。

<a id="does-it-support-class-objects-or-only-static-properties"></a>

### class は static プロパティだけでなく、オブジェクトも動きますか？

どちらも使えます。[クラスオブジェクト](P1_FEATURES.ja.md#class-objects-and-virtual-dispatch)は型付きフィールド、段階的な構築、継承、直接・仮想メソッド、待機するタスク、浅いコピー、受け手の保持に対応します。static プロパティは同じ特殊化の中で共有します。
プロパティのビットへの書き込み、対応するプロパティの関数への `ref` 渡し、単一のイベントフィールドの発火、手続き内での `wait (obj.ready)` が可能です。
イベントとコンテナのプロパティ、オブジェクトの中の配列や構造体の全体への NBA と、オブジェクトの状態に依存する `@*` と連続代入には[制限](P1_SUPPORT.ja.md#クラスのstaticプロパティと残るオブジェクトの境界)があります。`h == null` のように、ハンドルそのものを読むことはできます。

<a id="can-an-explicitly-clocked-process-use-class-objects"></a>

### 明示的なクロック処理からclassを使えますか？

はい。通常の`always @(posedge clock)`と`always_ff`の本体で、対応済みのプロパティ操作、
メソッド、確保を実行できます。プロパティの値を、static変数への通常のNBAのRHSとして保持することも
できます。`always @(obj.v)`、`always @(posedge obj.clk)`、`always @(obj.e)` と書いたプロセスは、
プロパティの変化やイベントの発火でも動きます。プロパティを待つ `always_ff`、`always` の中でプロパティを読む `iff`、
プロパティへの `@*` は未対応です。nullの受け手は
引き続き位置付きの実行時エラーです。[範囲と検証](notes/class-clocked-execution.ja.md)を参照してください。

<a id="can-a-wildcard-function-read-a-queue-internally"></a>

### ワイルドカードが呼ぶ関数の中でqueueを読めますか？

使えます。[実引数だけに反応する規則](notes/wildcard-function-dependencies.ja.md)により、関数内だけで読むキューの変更では `always @*` は再開しません。スカラーの実引数が変わると、関数がその時点のキューを読みます。
[静的な整数キュー](notes/implicit-container-execution.ja.md) `q` を `q.size()` と直接読む場合も、`length(q)` のように関数に渡す場合も、キューの変更で `always @*` が再開できます。
`always_comb` と `always_latch` では、関数本体の読み取りに別の規則が適用されます。

<a id="can-comblatch-bodies-use-class-operations"></a>

### comb/latch本体でclass操作を使えますか？

[実装済みの範囲](notes/class-implicit-execution.ja.md)で使えます。暗黙感度へ加えるのは通常の実引数の式で、
受け手・propertyの変更、instance・constructor本体の読取りは加えません。本体は時刻0に実行し、
後で通常の実引数が変わると現在のobjectを読みます。staticメソッドは通常関数の読取り規則を保ちます。
実際にobject依存の明示監視と`@*`の境界は残ります。旧単体期待値2箇所は承認・適用済みで、
除外なしのdevは12,140/12,140件が成功しました。

<a id="does-it-run-uvm"></a>

### UVM は動きますか？

0.5.0 から、[P5 の制限](notes/p5-exit.ja.md#left-for-later)の範囲で動きます。新しい検証には [Accellera UVM 2020.3.2](COMPATIBILITY.ja.md) を使います。DPI-C を有効にして UVM をコンパイルした場合は、実行時に `--uvm-dpi` を指定すると、コマンドライン、正規表現、HDL アクセスの関数を使えます（[リファレンスマニュアル](REFERENCE_MANUAL.ja.md#dpi-scalar-imports)）。

[P5 の試験](notes/p5-uvm-bringup.ja.md)には UVM 2020.3.1 と `-DUVM_NO_DPI` を使いました。kirimasim-uvm-tests の短いセット 31 件が、macOS と Linux arm64 の両方の実行方式で、シード 1 と 73 で一致しました。

<a id="does-it-support-vpi-dpi-c-or-cocotb"></a>

### VPI・DPI-C・cocotb は使えますか？

0.5.0 から使えます。`--vpi=<file>` で VPI のライブラリを読み込みます。ライブラリは kirimasim の
`vpi_user.h` と `sv_vpi_user.h` を使えます。Annex M の型を持つオブジェクトと反復、
`vpi_put_value` の遅延モードを含む値の読み書き、force と release、タイムスロットのすべての領域の
コールバックに対応します（[VPI_SPEC](spec/VPI_SPEC.ja.md)）。`parse`と`--dump-sir`はcompiletfまで実行し、calltfは呼びません。
`-sv_lib`、`-sv_root`、`-sv_liblist` で DPI-C のライブラリを読み込み、関数とタスク（待つタスクを含む）の
インポートとエクスポートを使えます（[リファレンスマニュアル](REFERENCE_MANUAL.ja.md)）。cocotb 2.1.0 のテストは
`tools/run_cocotb_checks.py` で kirimasim に対して実行し、Icarus 13.0 と照合できます。
後回しにした形は [P5 終了の記録](notes/p5-exit.ja.md#left-for-later)にあります。

[次時刻のコールバック](notes/vpi-next-time-callback.ja.md)は、読み取り専用のコールバックから登録した場合も次の実際のタイムスロットを観測し、記述子は返す形式を選ぶもので、数値の値は無視します。

<a id="does-a-vpi-bit-selection-inherit-its-parents-sign"></a>

### VPIのビット選択は親の符号を引き継ぎますか？

引き継ぎません。[packedビットのview](notes/vpi-packed-bit-values.ja.md)は符号なしです。
符号付きベクトルの1を選択すると、整数・実数・十進文字列では1を返し、親全体は符号付きの
解釈を保ちます。引数handle、名前からの取得、callbackで選択結果の型を共有します。
netの書込みやforceの対象を追加する変更ではありません。

<a id="can-a-vpi-plugin-select-bits-of-an-automatic-variable"></a>

### VPIプラグインでautomatic変数のビットを選択できますか？

[対応する整数引数全体](notes/vpi-argument-declarations.ja.md)で可能です。
引数は昇順・負の添字も含めた宣言範囲を保ちます。ビット・親のviewはその呼出しを捕捉し、
フレームが再利用されても、期限切れのviewはVPIエラーを返します。即時書込みもconst-refなどの
アクセス検査を保ちます。`vpi_handle_by_name` でも見つかります。値は[フレーム](spec/VPI_SPEC.ja.md)を通して読みます。

<a id="how-do-vpi-net-deposits-differ-from-forcerelease"></a>

### VPIのnetへのdepositとforce/releaseはどう違いますか？

対応するpoint netのdepositは、driverを変えず公開値を一時的に変えます。その物理netのdriverの
確定寄与が実際に変わると、通常の解決結果が同じでも、宣言全体のdepositを解除します。
同じ寄与を再実行しただけでは解除しません。

forceはdriverの更新を継続しながら公開値を保持し、releaseは現在のdriverを公開します。
force中のdepositはrelease後に残りません。HDLとVPIはビットごとのforce所有を共有します。
vector全体の確定後にcallbackを呼び、そこで対応する別の書込みもできます。
[範囲と検証](notes/vpi-net-write-execution.ja.md)を参照してください。

<a id="is-slang-modified"></a>

### slang は改変していますか？

はい。上流への取り込みを待つバグの修正 88 件を載せています。それぞれの根拠、テスト、上流への報告は[台帳](notes/slang-patches.ja.md)にあります。[フォークの運用規則](notes/slang-fork-proposal.ja.md)に従って、上流で修正されたものから外します。
フロントエンドのソース処理の上限とカーネルの実行上限は別なので、切り分けには`parse`も使ってください。
上流の新しい版で例が通っても、リポジトリの固定版が通る証拠にはなりません。実際の版を残してください。

<a id="values-scheduling-and-lifetime"></a>

## 値・スケジューリング・寿命

<a id="which-version-of-the-standard-does-it-follow"></a>

### 規格のどの版に従っていますか？

IEEE 1800-2023を目標とし、slangを`--std=1800-2023`で動かします。公開の版切り替え指定はありません。
フロントエンドの診断は既定で厳格に保ち、レビューした選択は[未規定の動作](spec/UNSPECIFIED_BEHAVIOR.ja.md)に記録します。
これは契約であり、規格の全機能の実装済みという主張ではありません。

<a id="is-there-a-two-state-mode-for-speed"></a>

### 速くするために 2 値モードにできますか？

0.7.6 では、どちらの実行層でも `--state=2` で 2 状態近似を選べます。X/Z はリセットやエッジの動作に影響します。4 状態の結果を確かめるときは既定の `--state=4` を使ってください。
[値の型](spec/VALUE_SEMANTICS.ja.md#12-4-値の型と-2-値の型)を参照してください。

<a id="can-i-replace-unknown-initial-values-without-changing-explicit-initializers"></a>

### 明示的な初期化を保ち、不定の初期値だけを変えられますか？

`--init-values=x|zero|one|random`で、対象となる未初期化の4値変数を選べます。
明示初期化、net解決、すべての型の既定値を置き換えるものではありません。randomの再現には`--seed`も残します。
初期値の変更でリセット不足が見えなくなる場合があるため、指定を記録してください。
[初期値の範囲](P1_FEATURES.ja.md#ソース変数の初期値)に詳しい説明があります。

<a id="why-does-display-after-a-nonblocking-assignment-show-the-earlier-value"></a>

### NBA の直後の display が以前の値を出すのはなぜですか？

NBAは更新を予約するので、発行元の次の文は更新より先に動く場合があります。programの処理は通常のNBAではなくRe-NBAを使います。
意図した更新の後になる観測点を選んでください。`#0`は「すべてのNBAの後」という意味ではありません。
[用語](GLOSSARY.ja.md#スケジューリング)と[Reactive側の例](P1_FEATURES.ja.md#programとreactive側の実行)を参照してください。

<a id="can-always_ff-wait-on-a-computed-expression-or-runtime-index"></a>

### always_ff で計算した式や実行時の添字を待てますか？

[明示的な式のイベント制御の範囲](P1_FEATURES.ja.md#expression-events-in-always_ff)で対応します。
型付きwatchを使い、整数の式・実行時選択・固定項目との混在を扱い、単一writerとタイミングの制限も保ちます。
最初の基準値の登録だけでは本体を動かしません。class/eventの観測との組み合わせや、本体の追加の待機には制限が残ります。

<a id="does-changing-an-iff-condition-wake-the-process-by-itself"></a>

### iff の条件が変わるだけで再開しますか？

いいえ。`iff`はイベントが起きたときに評価する条件で、`wait (condition)`の代わりではありません。
式のedge/変化とguardは別です。イベント・guardで使う関数にも、外側への書き込みに関する制限が適用されます。
[watchの動作](notes/always-ff-expression-execution.ja.md)を参照してください。

<a id="what-does-disabling-a-named-fork-cancel"></a>

### 名前付き fork の disable は何を止めますか？

`disable workers`は対象の名前付きparallel scopeと、その保持された子の活動を止めます。
`join_none`や呼び出しから戻った後に残る子も対象です。無関係の活動、予約済みNBA、確定済みの報告は保ち、
対象の待機を取り消します。同じ名前の綴りを持つ全processを一つの対象にする意味ではありません。
[例と制限](P1_FEATURES.ja.md#disable-of-a-named-fork)を参照してください。

<a id="are-copying-a-class-handle-and-copying-an-array-the-same-operation"></a>

### class のハンドルと配列は、同じようにコピーされますか？

違います。ハンドルの代入は同じオブジェクトを参照し、浅いオブジェクトコピーでは新しいオブジェクトの内部にある
ハンドルの参照先を保ちます。対応済みの動的配列・キューの値代入は、型の規則に従って所有する値をコピーします。
`ref`は値のスナップショットではなく、呼び出し元の記憶域を参照します。[記憶域と寿命](GLOSSARY.ja.md#記憶域オブジェクト寿命)を参照してください。

<a id="why-can-differently-numbered-fixed-array-ports-share-elements"></a>

### 添字の数値が違う固定配列ポートを共有できるのはなぜですか？

互換な次元は宣言順に対応し、数値が逆向きでも左端同士を合わせます。各宣言のindexやqueryのviewは保持します。
対象となる静的な要素・packed部分・連結のinput/outputは物理的な強度も保ちます。
[wired・pull・supplyの実効種別をbitごとに扱います](notes/port-kind-execution.ja.md)。
[変換を伴う整数ポート](notes/converting-port-execution.ja.md)はstrongの方向付き代入を使います。
[静的な部分inout](notes/partial-inout-port-execution.ja.md)はidentityです。
整数型でない inout の変換と、force を観測する identity 接続には制限が残ります。
[二つのポートの形](P1_FEATURES.ja.md#固定配列ポート)を参照してください。

<a id="why-does-a-width-changing-net-port-use-strong-strength"></a>

### 幅を変えるnetポートの強度がstrongになるのはなぜですか？

変換は値の演算です。承認済みのポート契約に従い方向付きの暗黙連続代入を使うため、変換した寄与は
接続先へ通常のstrongで入ります。ローカルのドライバがその代入を逆流することはありません。
同型の対象となる構造接続では、identityで元の物理的な強度を保ちます。明示castは入れ子や同じ幅の
結果も値の演算として扱います。[実行の記録](notes/converting-port-execution.ja.md)を参照してください。

<a id="does-a-partial-inout-port-create-two-value-drivers"></a>

### 部分inoutポートは値のドライバを二つ作りますか？

対象となる静的なnet同士のinoutのbitは、identityで物理的な出所を共有します。両側に駆動がない
場合も、ポートによる値のcarrierや根は増えません。supplyの強度はidentityをそのまま通ります。
通常のinput/outputのcastは、文書にあるstrongの値変換を使います。
[部分inoutの記録](notes/partial-inout-port-execution.ja.md)に、静的な配列要素・種別・循環と
残る合法性の境界を示しています。

<a id="waveforms-limits-and-performance"></a>

## 波形・上限・性能

<a id="can-it-write-waveforms"></a>

### 波形を書き出せますか？

4値のVCDを、デザインのdump taskか`--wave=<file>.vcd`で書けます。
native FST は `--wave=<file>.fst` で明示的に選び、静的な対象選択・alias・slot の時刻・glitch モード・制御を共有します。
`--wave` がないソースの `$dumpfile("name.fst")` は VCD のままです。FST の `$dumplimit` は圧縮 block 単位の
緩い制限で、階層・block・終了処理により最終ファイルは指定サイズを超える場合があります。reader の検査は
成功しましたが、viewer 互換性と性能は未確認です。承認済みの [P13 計画](notes/p13-waveform-viewer-plan.ja.md)の M1 で、
ビューア Surfer の読み込みライブラリを使って確かめます。[波形指定](REFERENCE_MANUAL.ja.md#波形のオプション)と
[実行の証拠](notes/fst-execution.ja.md)を参照してください。

<a id="why-is-a-signal-or-transition-missing-from-vcd"></a>

### VCD に信号や遷移がないのはなぜですか？

scopeと深さ、`--wave-scope`、dump on/off、値が変わったかを確認します。通常出力は時刻slot内の確定した変化をまとめ、
`--wave-glitches`は対応する途中の変化も残します。unpacked配列やclass/objectの観測には別の未対応の境界があります。
型の実行対応が波形対応も意味するとは限らないため、[VCDの制限](USER_MANUAL.ja.md#vcd波形の記録)を確認してください。

<a id="how-do-i-stop-a-run-that-does-not-end"></a>

### 終わらない実行を止めるには？

`--max-time`はデザイン時刻の上限（終了4、`--max-time-ok`なら0）、`--max-wall-time`はコンパイルを除く
シミュレーションの実時間上限（終了4）です。時刻が進まない処理はzero-time上限で止めます（終了5）。
Ctrl-Cは正常な停止を要求します（130）。`--max-time-ok`は実時間・zero-time・資源・デザインエラーを免除しません。
コンパイル時の階層・generate・定数評価には、独立した[フロントエンドの上限](REFERENCE_MANUAL.ja.md#フロントエンドのエラボレーション上限)があります。
シミュレーション前に終了2で拒否し、0でも無制限にはなりません。
[実行上限](USER_MANUAL.ja.md#実行とリソースの上限)を参照してください。

<a id="why-can-a-process-limit-be-reached-with-few-initial-blocks"></a>

### initial が少ないのに process の上限に達するのはなぜですか？

`--max-procs`はソースのinitialだけではなく、登録待ち・待機中を含む未終了のruntimeの子を数えます。
終了した子は、子孫のために管理記録を保持していても容量を返します。メモリ、stack、命令回数の上限とは別です。
[process上限の例](P1_FEATURES.ja.md#未終了のruntime-processの上限)を参照してください。

<a id="does-exit-0-prove-my-self-check-passed"></a>

### 終了 0 なら自己検査も成功したと言えますか？

いいえ。通常のfinish、quiescent、許可した時刻上限でも0になり、判定器には期待出力の検査も必要です。
このシミュレータでは`$error`だけでOSの終了コードは非0になりません。失敗させる自己検査には`$fatal`などを適切に使い、
stderrも残してください。[終了の規則](REFERENCE_MANUAL.ja.md#終了と終了コード)を参照してください。

<a id="how-fast-is-it"></a>

### どのくらい速いですか？

日付付きの[ベンチマーク](BENCHMARKS.ja.md)を参照してください。設計規模、フロントエンド、実行、出力、
ビルド構成、ツールの版によって経過時間は変わります。`--stats=json`とPerfCountは処理回数であり、実時間ではありません。
[SPI の UVM 測定](BENCHMARKS.ja.md#p7-g6)、[Ibex と CVA6 の比較](BENCHMARKS.ja.md#p15-coremark-2026-12-13)、[固定 25 回路](BENCHMARKS.ja.md#p7-daily-2026-12-12)に実測値があります。

### いつ native C++ を試すとよいですか？

短い確認は VM から始め、実行が長い場合や同じ設計で試験を繰り返す場合は
`--tier=native` を試してください。初回とキャッシュ再利用時を計測し、生成 C++ を
実行したプロセスを `--report-tier` で確認できます。[native の使い方](USER_MANUAL.ja.md#native-workflow)・[レポートの読み方](USER_MANUAL.ja.md#read-the-tier-report)

<a id="does-it-use-more-than-one-thread"></a>

### 複数スレッドで実行しますか？

既定では 1 スレッドで実行します。`--tier=native --sim-threads=4` を指定すると、条件を満たす静的アイランドのうち独立な部分を最大 3 つのワーカーで評価できます。シミュレーションスレッドが結果を順番に反映します。VM、層間照合、依存関係のある処理は逐次実行です。上限を増やしても速くなるとは限りません。[並列実行](notes/p6-parallel-execution-plan.ja.md#実装)

<a id="which-platforms-does-it-run-on"></a>

### どの環境で動きますか？

LinuxとmacOSを対象にしています。[ビルド手順](USER_MANUAL.ja.md#ビルドとバージョンの確認)と
コミット済みのCI/nightlyが、対応するコンパイラと構成を示します。Windowsは未確認です。
一回の測定に使ったホストを、対応環境全体の一覧とは扱いません。

<a id="development-and-contributions"></a>

## 開発と貢献

<a id="does-checking-mutation-anchors-prove-the-tests-catch-mistakes"></a>

### 変異の適用位置を調べれば、誤りの検出も証明できますか？

いいえ。`tools/mutants.py --check`は置換を適用できることだけを確認します。
検出には、選んだ変異をそれぞれコンパイルし、テストが失敗することを確かめて、ソースとビルドを復元する必要があります。
選んだテストとログを保ち、[検証ガイド](VALIDATION.ja.md)に従って適用可否と検出を区別します。

<a id="is-the-code-written-by-ai"></a>

### コードは AI が書いているのですか？

大部分はClaude Code・Codex・OpenCodeなどのAIツールが生成しています。コミットの`Assisted-by`にツールとモデルを記録します。
仕様、期待値、レビューの判断は人が担い、[AI方針](spec/AI_POLICY.ja.md)で境界を定めます。
テストの`ai`という記録は、人のレビュー完了を意味しません。

<a id="may-i-include-commercial-simulator-output-or-diagnostics-in-an-issue"></a>

### Issueに商用シミュレータの出力・診断を載せてもよいですか？

受け付けません。Issue本文・コメント・Discussionsに加え、ログ、画像、波形、添付ファイル、
外部リンクも対象です。匿名化した抜粋・要約や第三者の実行結果も持ち込まないでください。
報告のために商用製品を実行したり、他の投稿者へ実行を求めたりすることも避けてください。

期待する動作は、IEEE 1800-2023の条項番号と自分の言葉による説明、自作の最小例で示します。
実行証跡はkirimasimか、文書に記録した本プロジェクトの比較環境の結果に限り、版・コマンドと
ソースのコミットを記録します。規格本文、他人のコード、非公開情報も転載しないでください。
該当内容を見つけても引用・要約・取り込みは行わず、投稿者または管理者による対応を求めます。

4種類すべての[Issueフォーム](../.github/ISSUE_TEMPLATE/)に投稿前の案内と必須確認欄を置きます。
一般投稿者向けの空欄Issueは引き続き無効です。ただし内容の自動検査ではなく、管理者等の空欄投稿、
API・CLIからの投稿、投稿後のコメントや添付を完全に防げるものではありません。
[GitHubのテンプレート設定](https://docs.github.com/en/communities/using-templates-to-encourage-useful-issues-and-pull-requests/configuring-issue-templates-for-your-repository)も参照してください。

<a id="how-can-i-help"></a>

### どうすれば手伝えますか？

独自の最小再現、不具合、期待値の懸念、仕様案は[Issues](https://github.com/kurochan001/kirimasim/issues)、
質問やアイデアは[Discussions](https://github.com/kurochan001/kirimasim/discussions)で受け付けます。
プルリクエストは現在停止しています。再現できる入力、関連する節や契約、版、投稿方針で認める出力を添え、
[投稿方針](#may-i-include-commercial-simulator-output-or-diagnostics-in-an-issue)に従い、非公開の設計情報は避けてください。
[貢献の案内](../CONTRIBUTING.ja.md)を参照してください。

### 配列や構造体を`%p`で表示できますか？

[対応する型付きの範囲](notes/source-pattern-formatting.ja.md)で表示できます。
`%p`は構造体のメンバ名を表示し、`%0p`は位置形式にします。定数/実行時の書式、
ファイル/文字列への出力、合法な遅延表示で同じ意味を保ちます。
[実行例](P1_FEATURES.ja.md#assignment-pattern-formatting)は構造体と動的配列を示します。
[クラスハンドル](spec/SYSTEM_TASKS.ja.md#39-p-と-0p)では、`%p` がオブジェクトのクラス名と生成順の番号を表示します。最初の `Item` を指すハンドルが 2 つあれば、どちらも `Item@1` と表示します。null のクラスハンドルは `null` と表示します。

### `%b`が`1`なのに、`%v`が`631`なのはなぜですか？

`%b`は4値への射影です。`%v`は捕捉した強度区間を保ちます。`[3,6]`は既知の1で、
可能な強度がWeakからStrongまであるため、`631`と表示します。net以外の整数式はStrongの表示です。
ベクトルはスカラーのトークンを`_`で結びます。実行時書式もnetの由来を保ちますが、
固定版slangは`%0v`などのリテラル幅指定を拒否します。
[例](P1_FEATURES.ja.md#捕捉した強度の出力)と[範囲](notes/strength-format-execution.ja.md)を参照してください。

### specify pathを通る短いパルスが消えるのはなぜですか？

[最初のスカラー実装](notes/specify-execution.ja.md)は、承認済みの既定の慣性規則を使います。予約した立上がりの公開前に確定した寄与へ戻ると、そのパルスを取り消します。予約値が同じなら期限を保ちます。forceは公開netを固定し、その間も下の更新は続け、releaseは現在の確定した寄与を読みます。同じセル内では、分布遅延の機能到着とpath期限の大きい方を使います。直列に接続した別のセルは、前段の公開到着から自分のpathの時計を更新します。[単純な条件付き・既定パス](notes/specify-state-execution.ja.md)は、変化した機能値の到着時に条件を読み、LSBが1/X/Zなら有効、0なら無効にします。条件だけの変化では予約済みの出力期限を変えません。ベクトルのパス、条件付きのエッジ依存パス、パルス制御、タイミングチェックには、[P6](notes/p6-timing-plan.ja.md) で対応しました。
