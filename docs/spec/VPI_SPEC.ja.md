# VPI_SPEC：VPI

[English](VPI_SPEC.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

**読み方：** [VPI](../GLOSSARY.ja.md#vpi)は登録した呼び出しやコールバックを通じてC pluginからシミュレーションを読み書きする仕組みで、実行できる範囲は[pluginの手順](../USER_MANUAL.ja.md#c-pluginのvpiを使う)から確認してください。

**改訂（2026-10-24）：** 旧P2→P3・旧P3→P4・旧P4→P5と付け替え、新しいP2（SIR v1）を設けました（tier番号は不変）。[対応表](../notes/phase-renumbering.ja.md)。

**改訂 (2026-11-26)：** P3〜P7 ロードマップ改訂により、旧 P4→P5・旧 P5→P6 と付け替えました。[ロードマップ改訂](../notes/p3-p7-roadmap-revision.ja.md)。

**段階の範囲の修正（2026-10-23承認）：** [P1_SCOPE](P1_SCOPE.ja.md)に従い、
後続段階・対象外のうちIcarus対応に必要な部分をP1へ前倒しします。既存の意味の規則は
保ち、不足する詳細は実装前にレビューします。以下の段階表記には本修正を適用します。

優先度：Icarus対応に必要な部分はP1、それ以外はP5。
状態：**最初の実行契約を2026-11-01に承認済み。**

保守者が[P1のVPI契約の1〜6節](../notes/vpi-p1-proposal.ja.md)を承認しました。
本書、CLI 2、SCHEDULER_SPEC 7/17、RUNTIME_ABI 9.6の有効な詳細改定です。
実装状況と有限の参照一覧は、承認とは区別します。

**変数releaseの結果の修正（2026-11-03）：** `vpiReleaseFlag`は、nullでない`value_p`に
解除後の値を返します（38.34）。既存の読取り変換と所有bufferを使い、拒否時は呼出し元の出力を
保持します。[実装と確認](../notes/vpi-release-results.ja.md)。

**`vpi_put_value` に渡す数値の文字列（2026-11-12 に追加、承認済み）：** `vpiBinStrVal`、`vpiOctStrVal`、
`vpiDecStrVal`、`vpiHexStrVal` の文字列は、全体が 1 つの数です。どの文字もその書式の文字でなければなりません。
その基数の数字、`x`、`z`、`?`、`_`、および 10 進のときの先頭の符号です。それ以外の文字を含む文字列と、
空の文字列は不正です。呼び出しはエラーを設定し、対象は値を保ちます（これまでは、最初の不正な文字より前の
数字が使われていました）。

## 対応する VPI の関数

最初のhost API、明示した`--vpi=<file>`の読込み、startup、システムtask/関数の登録は
契約2〜3節に従います。未対応のAPIの形は診断し、この部分だけでVPI全体の同等性は示しません。

### 登録したアプリケーションの呼び出し（36.3.2、36.4、37.3.5、37.42）

**登録情報と呼び出し位置ごとのデータ（37.42、38.8、38.12、38.14、38.33）。** 登録ハンドルの型はシステムタスク・関数では `vpiUserSystf`、コールバックでは `vpiCallback` です。`vpi_get_systf_info` は登録した名前、種類、関数型、各関数ポインター、登録時のデータをアプリケーション側の構造体にコピーする。登録ハンドルか、そのユーザー定義の呼び出しのハンドルを使う。`vpi_iterate(vpiUserSystf, NULL)` は登録順に列挙する。これらの呼び出しでは `vpi_get(vpiUserDefn, call)` は真となる。`vpi_get_cb_info` はシミュレーションのコールバックの登録情報をコピーする。返した時刻と値の記述子は、同じ Context で次にコールバック情報を問い合わせるまで有効となる。値の記述子には要求した形式が入る。`vpiFuncType` は、`vpiFuncCall` と `vpiSysFuncCall` の関数の種類を返す。ユーザー定義システム関数では登録した種類、そのほかでは結果の型が決める種類である。メソッドの呼び出しには `vpiUserDefn` があり、クラスが宣言したメソッドでは 1、組み込みのメソッドでは 0 である。`vpiUserSystf` と `vpi_get_systf_info` は、実行中の呼び出しだけでなく、引数などオブジェクトモデルにある登録済みルーチンの呼び出しすべてで使える（2026-12-27 に改定）。登録と呼び出し位置の間は `vpiUserSystf` と `vpiSysTfCall` でたどる。`vpi_handle(vpiCallback, object)` は、信号、端子、そのほかの式、文、時刻キューに登録中のコールバックのうち、最初に登録したものを返し、なければ NULL を返す。`vpi_iterate` はすべてを返す。親に null を指定すると、オブジェクトからもキューの時刻からもたどれないコールバックを返す（37.80。2026-12-27 に改定）。問い合わせでは引数の評価もコールバックの実行も行わない。

エラボレーション後の各システム呼び出し位置には、初期値が null のアプリケーション用ポインターがある。`vpi_put_userdata` で設定または消去し、成功時は 1 を返す。`vpi_get_userdata` で読み出す。同じ位置の `compiletf` と `calltf` で共有し、別の位置や Context とは共有しない。指すデータはアプリケーションが所有する。ハンドルが不正なら VPI エラーを設定し、戻り値がある場合は 0 または NULL を返す。リセットと再開は対象外。

起動時にシステムタスクや関数の登録を拒否した場合は、ソース入力があれば、受理済みの宣言を使ってエラボレーションまで進め、ソースの診断も表示する。登録エラーを保持し、終了コードは 2 とする。コンパイル終了時のコールバックやシミュレーションは実行しない。ライブラリを開けない場合、起動シンボルがない場合、リソース不足の場合、保存 SIR を入力とする場合は、この追加処理を行わない。

P1 VPI 提案の第 2、3 節の該当箇所に優先します。登録により符号変換を含む組み込みシステムタスク・関数を置き換えられます。タイミングチェックの置き換えとアプリケーション同士の重複登録は認めません。結果の型と幅は登録したシグネチャで決まります。`vpiTimeFunc` の結果は符号なしの 64 ビット 4 状態値です（表 6-8、38.37.1、附属書 K）。

アプリケーションを呼び出しただけでは実引数を評価しません。式の値を求めるたび、呼び出し元の有効な実行環境で副作用も含めて 1 回評価します。使わない式の副作用は起きません。属性の照会では評価しません。パラメータ、システム関数呼び出し、演算、文字列リテラルはそれぞれのオブジェクト種別を保ち、リテラルは定数種別も保ちます。添字に副作用がある選択には書き込めません。`o.n`、`q[i]`、`m["a"].n` のようなオブジェクトのプロパティと、動的配列・キュー・連想配列の要素は、ソースの先頭の変数が静的なら、そのオブジェクト自身であり、書き込めます。先頭が automatic 変数のときとメソッドの中では、その型の変数です。automatic の文字列と同じく、読めますが、書き込めません。そこにある動的配列、キュー、連想配列は、呼び出しの間は要素を持ちますが、要素への書き込みはできません（2026-12-25 に改定）。文字列の値はそのテキスト（`vpiStringVal`）で、ほかの形式は理由を示して失敗します。呼び出しで省いた引数は、演算子が `vpiNullOp` の `vpiOperation` です。`null` は、種類が `vpiNullConst` の `vpiConstant` です（37.42 詳細 8）。どちらも値を持ちません（2026-12-24 に改定）。ソース、保存設計、両実行ティアに同じ規則を適用します。未対応の引数形式は位置付きの未対応診断とします。評価を遅らせる式の表現は [SIR_SPEC](SIR_SPEC.ja.md#vpi-引数の評価36437353742) で承認済みです。[実装](https://github.com/kurochan001/kirimasim/commit/2b9be11277c4)は 0.6.2 公開後の `main` に入っています。

## オブジェクト

承認済みの宣言情報の保持は、対応するautomaticの整数引数全体にも適用します。
[引数宣言の実装](../notes/vpi-argument-declarations.ja.md)は、範囲とscalar/vector情報を保ち、
新しいアクセス権限を与えず、一時的な記憶域を全体のreflectionへ追加しません。
捕捉したビット・親のviewは元の呼び出しを保持し、フレーム再利用も含め、終了後のアクセスを拒否します。

静的reflection、引数評価時の値と書込みbinding、変換、Context所有、handle/iteratorの
寿命、エラーは3〜5節に従います。[ネット全体の改定](../notes/vpi-net-write-execution.ja.md)で物理ネットの権限に従って書き込めるようになりました。[遅延モードとネットのビット](#値遅延モード予定されたイベントp56-スライス-2)では、書き込み可能なネット全体と `vpi_handle_by_index` で取得した `vpiNetBit` への即時・遅延付き deposit を定めます。ほかの部分への書き込みと、一部への force と release は、[ネットの一部、要素、強度](#ネットの一部要素強度)が定めます。受動接続への deposit は対象外です。

## コールバックとその領域

4〜5節は既存の時刻callbackの領域を保ち、同期的な値変更の再入、登録の保持、取り消し、
終了処理を定めます。5節で具体的なallowlist項目を承認した、guard付きのcurrent-Context
ポインタ1個の既存例外を適用します。

受入れには6節のソース・寿命・不正入力・コンパイル変異・構成別の検査を要求します。
[参照一覧](../notes/vpi-reference-inventory.ja.md)は可用性の証拠で、native実装の証拠ではありません。

実装状況：[第1層の最初の実行範囲](../notes/vpi-execution.ja.md)を接続済みです。
[検証記録](../notes/vpi-validation.ja.md)と、未対応API・型の境界を参照してください。

**net全体への書込みの改定（2026-11-03承認）：** [net書込み契約1〜8節](../notes/vpi-net-write-proposal.ja.md)が、検証済みの物理的な権限を通す、point netの即時depositとnet全体のforce/releaseを定めます。この範囲では、最初の契約のnet書込み拒否より優先します。[nativeの範囲は実装済み](../notes/vpi-net-write-execution.ja.md)です。2023年版の直接照合は未確認です。物理origin件数の1アサーション・2ケースは別途承認を受けて移行し、ほかの既存期待値移行の規則は維持します。

**held を使うnet書込みの改定（2026-12-05承認）：** 1つのドライバだけが書く、またはドライバのないnetで、自身のpullやsupplyを持たず、強度ネットワークに載っていないものは、VPIのdeposit、force、releaseを、HDLの`force`と同じheld記憶域で受けます（SCHEDULER_SPEC 14）。VPIやDPI-Cのライブラリが届きうる時に強度ネットワークへ移すことはしません。net書込み契約の3節と4節の意味は変わりません。depositは、ドライバの書込みがnetのいずれかのビットを変えるまで、指定したビットを置き換え、その後netはドライバの値を示します。同じ値の書込みではdepositは残ります。forceが優先し、その下のdepositを消します。releaseはすぐにドライバの値を示します。このnetの強度は、これまでどおりstrongとして、zはhighzとして読めます。強度ネットワークが運ぶnet（複数のドライバが共有するビット、pullとsupply、駆動強度、スイッチ、モジュールパス）は、契約の経路のままです。理由：すべてのnetを強度ネットワークに移すと、何もしないVPIライブラリを読み込んだだけで、固定25本が最大49倍遅くなりました（P5.6の完了条件、BENCHMARKSの「P5.6後のVPI」）。

### コンパイル終了時のコールバック

エラボレーションに成功すると、ホストは参照可能な静的オブジェクトを公開し、登録されたシステム呼び出しの各箇所で `compiletf` を実行します。その後、有効な各登録に対して `cbEndOfCompile` を登録順に1回ずつ呼びます。ここでは静的オブジェクトを検索し、シミュレーション開始後のコールバックを登録できます。取得した静的ハンドルは、同じ Context でシミュレーションを開始した後も同じオブジェクトを指します。

ソース入力、保存した SIR、両方の実行ティアで同じ順序を使います。VPI を有効にしたソースの構文解析や SIR 出力も、成功時にこのコールバックを呼んで終了します。エラボレーションや呼び出し箇所の検査に失敗した場合は、コールバックを呼ぶ前に終了します。通知を開始した後に `cbEndOfCompile` を追加登録するとエラーになります。呼び出し前に解除した登録は通知されません。各 Context が自身の登録と通知済みの状態を管理します（IEEE 1800-2023 第37章・第38章）。

### ハンドルの解放とスコープの走査

システム呼び出しの引数が反映済みのモジュールまたは generate スコープを指す場合、`vpiArgument` でそのスコープのハンドルを取得できます。データ値は持ちません。同じように、静的な配列、構造体、文字列、イベント、クラス変数、仮想インターフェース、`chandle` の全体を渡すと、その宣言のオブジェクトになります（2026-12-24 と 2026-12-27 に改定）。automatic 変数の配列や構造体の全体は未対応です。プリミティブの引数は引き続き未対応です。

**オブジェクトの同一性（37.2.2、38.3）。** `vpi_compare_objects` は、
現在の Context で有効な 2 個の参照が、実在する同じオブジェクトを指すときに 1 を返す。
変数とネットは、記憶領域、unpacked の要素と残りの次元数、選択したビットで識別する。
呼び出しの引数には現在の参照先を、取得済みの automatic 変数の選択には取得時の
呼び出しを使う。選択先が存在しない場合や呼び出しの寿命が切れた場合は、自身と
比較しても 0 を返す。比較で式を評価せず、書き込み権限も要しない。範囲や上下限・
添字の定数は親と次元または関係で区別する。それ以外の反映済みオブジェクトは個別に識別する。
無効または解放済みのハンドルでは VPI エラーを記録して 0 を返す。

**添字と包含関係（37.10、38.19、38.20）。**
`vpi_handle_by_multi_index` は `vpi_handle_by_index` と同じ選択を宣言の左の次元から
順に行い、末尾にビットの添字も指定できる。空のリスト、リストの欠落、無効な選択では
ヌルハンドルを返す。反映済みのモジュール階層では `vpi_handle(vpiModule, object)` は
外側のスコープをたどり、最も近い包含モジュールを返す。該当するものがなければヌルを返す。

`vpi_release_handle` は現在の Context が有効なハンドルを受理すると 1、失敗すると 0 を返す。従来の名前 `vpi_free_object` でも同じ操作を行う。イテレータを明示的に解放するか、末尾を越えて走査すると、その要素一覧を解放する。静的オブジェクトへの参照を解放しても、別に取得した参照と登録済みコールバックは引き続き使える。コールバックの登録解除には `vpi_remove_cb` を使う。IEEE 1800-2023 の 37.2.2、38.38、C.2.4 を参照。

公開ヘッダ `sv_vpi_user.h` は `vpi_user.h` を取り込む。最初に対応する SystemVerilog の名前は、レジスタとネットの種別を表す `vpiLogicVar` と `vpiLogicNet`、インスタンスの関係を表す `vpiInstance` である。ルートからインスタンスを走査すると公開済みの最上位モジュールを返し、続けてパッケージを返す。モジュールまたは generate スコープからの走査では、直下の公開済みモジュールインスタンスを返す。公開済みの値からインスタンスを一つ取得すると、途中の名前付きスコープをたどり、値を含むモジュールを返す。公開済みスコープからの `vpiVariables` の走査では、直下に宣言したレジスタ、整数、実数、変数のメモリを返す。順序は既存の宣言順に従う。36.12.1、37.10、37.12 および附属書 K、M を参照。

`vpi_get(vpiTimeUnit, NULL)` と `vpi_get(vpiTimePrecision, NULL)` は、どちらもシミュレーションの 1 tick を秒で表したときの 10 の指数を返します。これはインスタンス化された設計全体で最も細かい時間精度です。モジュールのハンドルを渡した場合はそのモジュールの時間単位と精度を返します。IEEE 1800-2023 37（モジュールのプロパティ）および 38.6。

### エラボレーション後の値パラメータ

VPI リフレクションを有効にすると、モジュールと generate スコープが直下の整数・実数・文字列の値パラメータと localparam を公開します。名前で検索するか、`vpiParameter` で列挙できます。`vpi_get_value` はコンパイル終了時と実行中に、上書きと localparam の依存式を反映した値を返します。整数値は幅、符号、X、Z を保ちます。実数は `vpiRealVal`、文字列は `vpiStringVal` で取得できます。`vpiLocalParam` はローカルな宣言かどうかを返します。パラメータへの書き込み、deposit、force、release はエラーになります。IEEE 1800-2023 37.28 および 38 章。

### すべての領域の時刻のコールバック、読み出し専用での書き込み、制御（P5.6 スライス 1）

*2026-12-05 に、P5 のおすすめの選択肢についての保守者の継続的な承認の下で承認（[P5.6 の提案](../notes/p5-vpi-proposal.ja.md)、決定 1〜3）。*

**理由と領域。** 上の理由に加えて、`vpi_register_cb` は `cbAtStartOfSimTime`（Pre-Active）、`cbNBASynch`（Pre-NBA）、`cbAtEndOfSimTime`（Pre-Postponed）を受け付けます。他の時刻のコールバックと同じく、それぞれ 1 回呼んだら終わります。IEEE 1800-2023 4.4、4.5、38.36.2。

**時刻。** `cbAtStartOfSimTime` と `cbAtEndOfSimTime` の時刻はシミュレーションの絶対の時刻です。`cbAfterDelay`、`cbReadWriteSynch`、`cbReadOnlySynch`、`cbNBASynch` の時刻は今の時刻からの遅延です。どちらも `vpiSimTime` の tick か、コールバックのオブジェクトのモジュール（オブジェクトがなければ最も細かい精度）の単位での `vpiScaledRealTime` で読みます。`vpiSuppressTime` と NULL の時刻はこれまでどおり誤りです。

**動く位置。** Pre-NBA のコールバックは、能動の部分の Active と Inactive の領域が空になり、NBA 領域のイベントが能動になる前に動きます。タイムスロットのその位置を過ぎてから登録した遅延 0 の `cbNBASynch` は、能動の部分をもう一度動かし、同じタイムスロットの次の同じ位置で呼ばれます。Pre-Postponed のコールバックは、能動と反応の部分が空になったときに動きます。そこでの書き込みやイベントは、読み出し専用の部分の前にタイムスロットをもう一巡させます。

**誤り。** 次の場合、登録は失敗して NULL を返し、`vpi_chk_error` が返す理由を設定し、コールバックは作られません。今の時刻より前の絶対の時刻。タイムスロットが始まった後の、今の時刻への `cbAtStartOfSimTime`（`cbAtStartOfSimTime` のコールバックの中で登録した場合を除く）。タイムスロットの読み出し専用の部分で登録した、今の時刻への時刻のコールバック。`cbAtStartOfSimTime` のコールバックの中で登録した今の時刻への `cbAtStartOfSimTime` は、同じ Pre-Active 領域で、すでにあるコールバックの後に呼ばれます。タイムスロットが始まる前（たとえば `cbStartOfSimulation` や `cbEndOfCompile` の中）に登録した時刻 0 のコールバックは、そのタイムスロットで動きます。

**要素のコールバック。** オブジェクトがアンパック配列の要素（`vpi_handle_by_index` か `vpiMemoryWord` の反復で得たもの）である `cbValueChange` は、その要素の値が変わったときに、その要素の値とともに呼ばれます。他の要素が変わっても呼ばれません。クラス変数のコールバックは、保持するオブジェクトが変わったときに呼ばれます。値は取得できないので、登録時の形式によらず、呼び出しの `value` は NULL です（38.36.1。2026-12-24 に改定）。

**コールバックの中で起きるコールバック。** コールバックの中の書き込みは、P1 の契約のとおり、`vpi_put_value` が戻る前に、変えたオブジェクトの値変化のコールバックを呼びます。コールバックの中で登録した時刻のコールバックは、その領域を待ちます。

**読み出し専用の部分での書き込み。** タイムスロットの読み出し専用の部分（`cbReadOnlySynch` のコールバックや、そこで呼ばれたシステムタスク・関数）で、`vpiForceFlag` と `vpiReleaseFlag` を含むどのフラグで呼んだ `vpi_put_value` も失敗します。NULL を返し、何も書かず何も予定せず、`vpi_chk_error` が理由とともに `vpiError` を返します。実行は続き、終了コードは変わりません。これは、そのような書き込みがこれまで起こしていた実行時エラーに代わるものです。そこで呼ばれたシステム関数の返す値の設定（その呼び出しのハンドルへの `vpi_put_value`）は設計への書き込みではなく、これまでどおり働きます（2026-12-05 明確化）。

**シミュレーションの制御。** `vpi_control(vpiStop, level)` は `$stop(level)` と、`vpi_control(vpiFinish, level)` は `$finish(level)` と同じことを実行の終わりの同じ診断（終了理由と、レベル 2 では統計）とともに行い、`--stop` が両方の停止を決めます（CLI.md 2）。`$stop` と `$finish` がレベル 1 と 2 で出す、呼び出しのソース行を示す行に当たるものはありません。VPI の呼び出しにはソース行がないためです（2026-12-05 明確化）。`--stop=suspend` で `$stop` か `vpi_control(vpiStop)` が実行を一時停止すると、待つ前に `cbEnterInteractive`、待った後に `cbExitInteractive` のコールバックを、`obj` を NULL にして呼びます（38.36.3）。その間にアプリケーションが `vpiStop` を求めても何も起こらず、`vpiFinish` を求めれば、待たずに、または待った後に実行が終わります。ほかの `--stop` では、この 2 つは登録できますが呼ばれません（2026-12-28 に追加、メンテナの包括承認による、#233）。シミュレーション中、`vpiSetInteractiveScope` は現在の Context の対話スコープとして、設計の名前付きスコープ（インスタンス、generate ブロック、名前付きブロック、タスク、関数、クラス、パッケージ、clocking ブロック）を選択します。成功するたびに、`cbInteractiveScopeChange` のコールバックを、`obj` にそのスコープのハンドルを入れて呼びます。すでに選択中のスコープでも呼びます（38.36.3。2026-12-27 に改定）。成功時には 1 を返します。コンパイル中、スコープが無効な場合、未対応の操作では 0 を返し、理由を設定します。IEEE 1800-2023 38.4、20.2。

### 値、遅延モード、予定されたイベント（P5.6 スライス 2）

*2026-12-05 承認。P5 で推奨の選択肢を承認するという保守者の常設の承認による（[P5.6 の提案](../notes/p5-vpi-proposal.ja.md)、スライス 2）。この節と提案が異なるところでは、この節に従います。*

**時刻の値。** `vpiTimeVal` での `vpi_get_value` は、64 ビット以下の整数のオブジェクトを `vpiSimTime` の時刻として読みます。`high` と `low` はその値の上位と下位の 32 ビットを符号なしで持ち、x と z のビットは `vpiIntVal` と同じく 0 として読みます。`vpiTimeVal` での `vpi_put_value` は `vpiSimTime` の時刻を受け取り、その 64 ビットの数をオブジェクトの幅に切って書きます。実数のオブジェクト、64 ビットより広いオブジェクト、他の型の時刻は、理由とともに失敗します。IEEE 1800-2023 38.15、38.34。Icarus Verilog 13.0 はこの形式で内部エラーにより止まる（2026-12-05 のプローブ）ため、規則は規格だけから決めます。`time` 変数への `vpiObjTypeVal` は、リフレクションが宣言の種類を記録してから（スライス 3）`vpiTimeVal` になります。

**強度の値。** `vpiStrengthVal` での `vpi_get_value` は、ビットごとに一つの `s_vpi_strengthval` を最下位ビットから順に、次の呼び出しまでホストが持つ記憶域で返します。ネットでは、`logic` はそのビットの 4 状態の値（`vpi0`、`vpi1`、`vpiX`、`vpiZ`。`vpiH` と `vpiL` は使いません）です。`s0` はビットの強度の範囲が 0 の側に届くときのその 0 の端の強度、`s1` は 1 の側に届くときのその 1 の端の強度で、それぞれ `vpiSupplyDrive` から `vpiHiZ` までのコードの一つです。highz の端は `vpiHiZ`、範囲が届かない側は 0 です。変数は strong として読みます。Icarus Verilog 13.0 は 2026-12-05 のプローブの場合（St0、St1、HiZ、We0、Pu1、Su1、StX、`35X`、StL、PuH、WeX）で同じ読みを返します。`vpiStrengthVal` での[書き込み](#ネットの一部要素強度)はスカラーに限り、ベクトルでは理由とともに失敗します（38.34。2026-12-25 に改定）。`vpiStrengthVal` の `cbValueChange` はスカラーのオブジェクトにだけ登録でき、ネットでは値が変わるかどうかにかかわらず強度が変わるたびに呼ばれます（38.36.1）。ベクトルでは登録が失敗します。他の形式の `cbValueChange` は値が変わるときにだけ呼ばれます。Icarus Verilog 13.0 は強度だけの変化でも呼びます（2026-12-05 のプローブ）。

**配列のルーチンの形式。** `vpiShortIntVal`、`vpiLongIntVal`、`vpiShortRealVal`、`vpiRawTwoStateVal`、`vpiRawFourStateVal` は `vpi_get_value_array` と `vpi_put_value_array`（38.16、38.35）の形式で、`vpi_get_value` のものではありません。提案は誤ってこれらを挙げていました。五つの形式は `vpi_get_value` と `vpi_put_value` では未対応として失敗します。

`vpi_user.h` は `PLI_UBYTE8`、`PLI_INT16`、`PLI_UINT16`、配列値の記述子 `s_vpi_arrayvalue` とそのポインター型 `p_vpi_arrayvalue`、配列用フラグ `vpiUserAllocFlag`、`vpiOneValue`、`vpiPropagateOff` を定義する（38.16、38.35、K.2）。共通の整数型は `PLI_TYPES`、64 ビットの整数型は `SVPI_TYPES` で二重定義を防ぐ。`vpiHandle` の公開型は K.2 の `PLI_UINT32*` とし、用途は引き続き不透明なハンドルに限る。プラグインは参照先を読み書きしない。

**連続する配列要素の一括転送（38.16、38.35）。** VPI に公開された静的な unpacked 配列の残りの各次元に、開始添字を一つずつ指定します。宣言の左端から右端へ、右端の次元から順に進みます。要素数は 1 以上で、末尾までが配列内に収まる必要があります。転送前に範囲、要素の型、形式、フラグ、格納先を検査します。

- `vpi_get_value_array` で変数配列とネット配列を読み取ります。バッファは Context が所有し、次の配列の読み取りで再利用できます。`vpiUserAllocFlag` を指定したときは呼び出し側が要素数に見合う領域を用意します。失敗すると結果のポインターは null になり、`vpi_chk_error` でエラーを取得できます。
- `vpi_put_value_array` は書き込み可能な配列を即座に更新します。ネットの配列にはデポジットします。フラグは既定の 0、`vpiNoDelay`、先頭の値を繰り返す `vpiOneValue`、変数の配列への `vpiPropagateOff` に対応します（[詳細](#ネットの一部要素強度)。2026-12-25 に改定）。読み取り専用領域での実行は、更新前にエラーとします。
- 整数要素一つに対し、`vpiVectorVal` は A/B の組を `ceil(幅 / 32)` 個使います。raw 形式は下位から `ceil(幅 / 8)` バイトを一組とします。`vpiRawFourStateVal` では各要素の A の直後に B を置き、`vpiRawTwoStateVal` では A だけを転送します。2 状態要素に raw 形式で書き込むときは B を無視します。
- 32 ビット以下の整数要素には `vpiIntVal`（読み出しでは X と Z を 0 に変換）、`byte` と `shortint` には `vpiShortIntVal`、`byte` と `shortint` と `longint` には `vpiLongIntVal`、`time` には `vpiTimeVal`、`real` には `vpiRealVal`、`shortreal` には `vpiShortRealVal` を使います。時刻の入力は `vpiSimTime` に限ります。値一つにつき対応する型のバッファの 1 要素を使います。

**標準出力とファイルのチャネル（38.5、38.24～30、38.41）。** `vpi_printf` と `vpi_vprintf` は現在の Context の出力先に書き込み、`vpi_flush` はそのバッファを送り出す。出力をログにも記録するときは同じ内容が届く。2 つの `vprintf` 関数は開始済みの可変引数リストを受け取る。出力したバイト数は複数のチャネルに同じ内容を書いても 1 回分を返し、書式変換や書き込みの失敗時は `EOF` を返す。フラッシュは成功すると 0、失敗すると 0 以外を返す。

`vpi_mcd_open` は Context のファイル表を `$fopen` と共有する。指定した名前ですでに開いているチャネルを再利用し、なければ書き込み用のマルチチャネル記述子を開く。失敗時は 0 を返す。`vpi_mcd_name` は開いている単一のチャネルまたはファイル記述子の元の名前を返す。次の名前の問い合わせまで使える。閉じたチャネルや複数のチャネルには NULL を返す。`vpi_mcd_printf` と `vpi_mcd_vprintf` は標準出力のビット 0 を含むチャネルマスクを扱い、ファイル記述子を拒む。`vpi_mcd_flush` は指定したチャネルのバッファを送り出す。`vpi_mcd_close` はマスクまたはファイル記述子が示すファイルを閉じ、閉じられなかったビットを返す。定義済みの標準出力は開いたままにする。

**遅延モード。** `vpiInertialDelay`、`vpiTransportDelay`、`vpiPureTransportDelay` での `vpi_put_value` は、その時刻が与える遅延（`vpiSimTime` のティック、またはオブジェクトのモジュールの単位での `vpiScaledRealTime`）の後に書き込みを予定します。NULL の時刻は失敗します。変数、そのビット選択とメモリのワード、ネット全体とそのビット選択（デポジットとして、下記）に適用されます。予定する前に、慣性の書き込みは同じオブジェクトで待っているすべての遅延書き込みを、輸送の書き込みはそのうち自分より後に予定されたものを取り除き、純粋な輸送の書き込みは何も取り除きません（38.34）。同じオブジェクトとは、同じ宣言、要素、ビットのことです。ビット選択への書き込みはその親への書き込みを取り除かず、その逆もありません。取り除かれた書き込みは起きません。同じ時刻に予定された書き込みは、行われた順に起きます。遅延付きで書かれた文字列は、呼び出しのときに変換され、その後は他の値と同じく遅延モードに従います（UNSPECIFIED_BEHAVIOR J7）。Icarus Verilog 13.0 は三つのモードのどれでも待っている書き込みを取り除かず、`vpiReturnEvent` に NULL を返します（2026-12-05 のプローブ）。そのため、これらの規則と予定されたイベントの規則は規格だけから来ています。

**予定されたイベント。** 三つの遅延モードのどれかに `vpiReturnEvent` を加えると、`vpi_put_value` は予定した書き込みを指す `vpiSchedEvent` 型のハンドルを返します。遅延なし、force、release では NULL を返し、エラーではありません（38.34）。`vpi_get(vpiScheduled, event)` は書き込みが待っている間 1 で、起きたか取り除かれた後は 0 です。`vpi_put_value(event, NULL, NULL, vpiCancelEvent)` は書き込みがまだ待っていれば取り除き、待っていなくてもエラーではなく、ハンドルを解放します。その後ハンドルを使うと失敗します。取り消した書き込みが予定されたときに取り除いた書き込みは、取り除かれたままです。`vpi_release_handle` はハンドルを解放し、書き込みは予定されたまま残します。他のオブジェクトへの `vpiCancelEvent` と、`vpiSchedEvent` への他のフラグは、理由とともに失敗します。

**ネットのビット。** 宣言全体が VPI の書き込みを受け付けるネットのビット選択（`vpiNetBit`）への、遅延なしまたは遅延モードでの `vpi_put_value` は、そのビットをデポジットします。その値は、ネットのドライバが変わるまでそのビットの解決された値に代わり（ネット全体のデポジットと同じく。38.34、物理ネットワークの契約）、他のビットは解決された値のままです。force と release、ネットのほかの部分は、[ネットの一部、要素、強度](#ネットの一部要素強度)に従います（2026-12-25 に改定）。

### オブジェクトと反復（P5.6 スライス 3）

*2026-12-05、P5 の推奨案に対するメンテナーの包括承認のもとで承認（[P5.6 の提案](../notes/p5-vpi-proposal.ja.md)、スライス 3）。この節と提案が異なるときは、この節に従います。*

**スライス 3 の範囲。** 提案は、cocotb と UVM が届くオブジェクトをまず確かめるよう求めています。cocotb 2.1.0 の VPI 層（BSD ライセンスの GPI のソース、2026-12-05 に読んだもの）は、スコープの関係を反復してオブジェクトを見つけ、範囲を `vpiRange`、または `vpiLeftRange` と `vpiRightRange` で読み、ベクトルと配列を `vpi_handle_by_index` で添字付けし、ハンドルを 37 章と Annex M の型で分けます。ポート、部分選択、typespec は使いません。UVM は kirimasim の `uvm_hdl` ルーチン（`--uvm-dpi`）を通して設計に届き、それらは名前、サイズ、値、force、release を使います。そのためスライス 3 は、オブジェクトに型を与え、cocotb が使う範囲と反復の関係を加え、`sv_vpi_user.h` を同梱します。ポート、部分選択、`vpi_handle_by_multi_index`、文字列の変数、構造体と共用体のメンバー、typespec、インターフェースとパッケージのスコープは P5 の範囲外で、終了記録に載せます。

**変数の型。** 変数は、宣言したデータ型が与える型を持ちます（37.17、Annex M）。`logic` と `reg` は `vpiLogicVar`（`vpiReg` と同じ番号）、`bit` は `vpiBitVar`、`byte` は `vpiByteVar`、`shortint` は `vpiShortIntVar`、`int` は `vpiIntVar`、`longint` は `vpiLongIntVar`、`integer` は `vpiIntegerVar`、`time` は `vpiTimeVar`、`real` と `realtime` は `vpiRealVar`、`shortreal` は `vpiShortRealVar`、列挙は `vpiEnumVar`、`chandle` は `vpiChandleVar` です。`chandle` の値は VPI では取得できません（2026-12-27 に改定）。構造体は `vpiStructVar`、共用体は `vpiUnionVar`、要素が列挙、構造体、共用体の packed 配列は `vpiPackedArrayVar` です（[後述](#構造体共用体packed-配列)）。ビットだけの型は、packed 次元がいくつあっても `vpiLogicVar` か `vpiBitVar` です（2026-12-24 に改定）。タスクと関数の引数も同じ規則に従います。システムタスク・関数の引数は、`real` と同じように `shortreal` でも渡せます。VPI は、どちらの値も double で扱います（2026-12-27 に改定）。ネットも、データ型から同じ規則でネットの型を持ちます。`logic` は `vpiNet`（`vpiLogicNet`）で、ほかに `vpiIntNet`、`vpiTimeNet`、`vpiEnumNet`、`vpiStructNet` などがあります（37.16、2026-12-24 に改定）。Verilog の互換モードでは、どれも `vpiNet` です。`vpiNet` の列挙にはすべてを含めます。`vpiScalar`、`vpiVector`、`vpiSize`、`vpiSigned` の意味は変わりません。

**配列とその要素。** 変数の unpacked 配列は型 `vpiArrayVar`（`vpiRegArray` と同じ番号）を、ネットの unpacked 配列は `vpiNetArray` を持ちます（36.12.1、C.4.3）。`vpiMemory` は関係としてだけ残ります。`vpi_handle_by_index` や反復から得た要素は、要素型の変数の型（上記）か `vpiNet` を持ちます。`vpiMemoryWord` は関係としてだけ残ります。

**範囲。** `vpi_iterate(vpiRange, object)` は、ベクトルの packed 次元の範囲、または配列の unpacked 次元の範囲を左から、型 `vpiRange` のオブジェクトとして返します。`vpi_handle(vpiLeftRange, range)` と `vpi_handle(vpiRightRange, range)` はその境界を定数として、`vpi_get(vpiSize, range)` は添字の数を返します。スカラーには範囲がなく、呼び出しはエラーなしに NULL を返します。packed 次元が複数ある変数は、そのすべてを返します。範囲の決まっていない次元を持つ配列は「[構造体、共用体、packed 配列](#構造体共用体packed-配列)」に従います（2026-12-24 に改定）。オブジェクト自身への `vpiLeftRange` と `vpiRightRange` の意味は変わりません。

**反復。** `vpi_iterate(relation, parent)` は、親の種類と関係の組を一つの表で引き、その行が示すオブジェクトを反映の行の順に返します。表にない組は理由とともに失敗し、表にあって返すものがない組はエラーなしに NULL を返します。スコープとは、モジュールのインスタンス、generate スコープ、名前付きの `begin` と `fork` のブロック、タスク、関数のことです。タスクと関数は、設計がそれを呼び、かつ波形のスコープと同じく（WAVEFORM.md 2）静的変数を持つか、登録されたシステムタスク・関数の呼び出しを含むときに反映の行を持ちます。kirimasim は呼ばれるサブルーチンだけを lowering し、そのような行のないものはどの関係も返しません。ほかのものは、下のオブジェクトモデルが返します。表は次のとおりです。

| 親 | 関係 | 返すもの |
| --- | --- | --- |
| NULL | `vpiModule` | 最上位のインスタンス |
| NULL | `vpiInstance` | 最上位のインスタンス、続けてパッケージ |
| スコープ | `vpiModule`、`vpiGenScope`、`vpiNamedBegin`、`vpiNamedFork`、`vpiTask`、`vpiFunction` | 直下にあるその型のスコープ |
| スコープ | `vpiInternalScope` | 直下にあるすべてのスコープ |
| スコープ | `vpiNet` | 配列でないネット |
| スコープ | `vpiNetArray` | ネットの配列 |
| スコープ | `vpiReg` | 型が `vpiLogicVar` で配列でない変数 |
| スコープ | 上記の他の変数の型の一つ | その型で配列でない変数 |
| スコープ | `vpiRegArray`（`vpiArrayVar`） | 変数の配列 |
| スコープ | `vpiMemory` | unpacked 次元が一つで、要素の型が `vpiLogicVar` の変数の配列（37.20） |
| スコープ | `vpiVariables` | すべての変数と変数の配列 |
| スコープ | `vpiParameter` | パラメータ |
| ベクトルのネットか変数 | `vpiBit` | 左の境界から順のビット。型は `vpiNetBit` か `vpiVarBit`（`vpiRegBit` と同じ番号） |
| ベクトルか配列 | `vpiRange` | その範囲（上記） |
| unpacked 次元が一つの配列 | `vpiMemoryWord`。変数の配列では `vpiReg`、ネットの配列では `vpiNet` も | 左の境界から順の要素 |
| システムタスク・関数の呼び出し | `vpiArgument` | その引数 |

**`sv_vpi_user.h`。** kirimasim は `vpi_user.h` の隣に `sv_vpi_user.h` を同梱します。これは `vpi_user.h` を取り込み、上記の型（`vpiLongIntVar`、`vpiShortIntVar`、`vpiIntVar`、`vpiShortRealVar`、`vpiByteVar`、`vpiEnumVar`、`vpiBitVar`、`vpiLogicVar`、`vpiArrayVar`、`vpiVarBit`）の Annex M の番号を、新たに書き起こして定義し、コンパイル時に規格の番号と照合します。`vpi_user.h` には、Annex K の番号で `vpiTimeVar`、`vpiNetArray`、`vpiRange`、`vpiRegArray`、`vpiBit`、`vpiInternalScope` を加えます。Annex K と M の数値定数は、対応する操作を実装する前でもヘッダーで定義できます。定数の有無だけで操作の対応を判断できません。未対応の操作は VPI エラーを返し、対応する検索で対象が存在しない場合は空の結果を返します。関数は呼び出せる実装とともに宣言します。

**SIR。** 名前を持つ foreign object 行と foreign argument 行に、変数の宣言した型を表す省略可能なフィールドを加えます（SIR_SPEC）。それを持たない行は、従来の形式 1 の行と同じく、従来の意味（`integer` の行は `vpiIntegerVar`、それ以外は `vpiLogicVar`）を保ちます。

### オブジェクトモデル

*推奨案への包括承認のもとで 2026-12-24 に承認（[提案](../notes/vpi-object-model-proposal.ja.md)の V2：モジュールの動作）。上の「オブジェクトと反復」に加わる節で、異なるところは本節が優先します。*

**内容。** エラボレーション後の設計の文、式、プリミティブ、インスタンスの配列のそれぞれを、一つの行が表します。行は、型、プロパティ、ほかのオブジェクトへの関係を附属書 K と M の番号で持ちます。VPI ライブラリを読み込むとき、DPI-C のルーチンを import または export する設計を DPI-C ライブラリとともに実行するとき（context import は VPI を呼べます。35.5.3）、または `--vpi` を付けてコンパイルした設計を `--dump-sir` が書くときに、`front` が一か所（`object_model.cpp`）で行を作ります。カーネルは行から答えるだけで、言語の構文を知りません。こうしたライブラリなしの実行には行がなく、費用もかかりません。VM、ネイティブコード、保存した設計は同じオブジェクトを返します。

**関係。** 「一つ」は `vpi_handle`、「複数」はソースの順の `vpi_iterate` です。表にある関係で、設計に行き先がないものは、エラーなしに NULL を返します。この表にも上の表にもない関係は、理由とともに失敗します。

| オブジェクト | 一つ | 複数 | 節 |
| --- | --- | --- | --- |
| スコープ | | `vpiContAssign`、`vpiProcess`、`vpiInitial`、`vpiAlways`、`vpiFinal`、`vpiPrimitive`、`vpiGate`、`vpiSwitch`、`vpiUdp`、配列の `vpiPrimitiveArray`、`vpiGateArray`、`vpiSwitchArray`、`vpiUdpArray`、`vpiInstanceArray`、`vpiModuleArray`、`vpiInterfaceArray`、`vpiProgramArray` | 37.10 |
| インスタンスやプリミティブの配列 | `vpiLeftRange`、`vpiRightRange`、`vpiDelay`、接続のリストの `vpiExpr` | `vpiRange` と、型ごとの要素 | 37.11、37.35 |
| プリミティブ | `vpiDelay`、`vpiIndex`、それを含む配列 | `vpiPrimTerm` | 37.35 |
| プリミティブの端子 | `vpiExpr`、`vpiPrimitive`、`vpiGate`、`vpiSwitch`、`vpiUdp` | | 37.35 |
| 属性を持てるオブジェクト | | `vpiAttribute` | 37.83 |
| 属性 | `vpiParent` | | 37.83 |
| ユーザー定義プリミティブ | `vpiUdpDefn` | | 37.36 |
| その定義 | `vpiInitial` | `vpiIODecl`、`vpiTableEntry` | 37.36 |
| 定義の io 宣言、表の行、initial 文 | `vpiUdpDefn` | | 37.36 |
| `vpiContAssign` | `vpiLhs`、`vpiRhs`、`vpiDelay` | `vpiBit` | 37.47 |
| プロセス、タスク、関数 | `vpiStmt` | | 37.41、37.60 |
| `vpiBegin`、`vpiNamedBegin`、`vpiFork`、`vpiNamedFork` | | `vpiStmt` とブロックの宣言 | 37.12、37.61 |
| `vpiAssignment`、`vpiAssignStmt`、`vpiForce` | `vpiLhs`、`vpiRhs`。代入はさらに `vpiDelayControl`、`vpiEventControl`、`vpiRepeatControl` | | 37.64、37.76 から 37.78 |
| `vpiDeassign`、`vpiRelease` | `vpiLhs` | | 37.77、37.78 |
| `vpiIf`、`vpiIfElse`、`vpiWhile`、`vpiDoWhile`、`vpiRepeat`、`vpiForever`、`vpiWait` | 文が持つものに応じて `vpiCondition`、`vpiStmt`、`vpiElseStmt` | | 37.66、37.67、37.71 |
| `vpiFor` | `vpiCondition`、`vpiStmt` | `vpiForInitStmt`、`vpiForIncStmt` と、文が宣言する変数 | 37.74 |
| `vpiForeachStmt` | `vpiVariables`、`vpiStmt` | `vpiLoopVars` | 37.75 |
| `vpiCase` | `vpiCondition` | `vpiCaseItem` | 37.72 |
| `vpiCaseItem` | `vpiStmt` | `vpiExpr`：式、範囲、パターン。`default` は何も返さない | 37.72 |
| `vpiDelayControl`、`vpiEventControl`、`vpiRepeatControl` | `vpiDelay`、`vpiCondition`、`vpiExpr` と `vpiEventControl`、および `vpiStmt` | | 37.65、37.68、37.69 |
| `vpiEventStmt`、`vpiDisable`、`vpiReturnStmt` | `vpiNamedEvent`、`vpiExpr`、`vpiCondition` | | 37.63、37.73、37.79 |
| `vpiOrderedWait` | `vpiStmt`、`vpiElseStmt` | `vpiCondition` | 37.67 |
| 即時アサーション | `vpiExpr`、`vpiStmt`、`vpiElseStmt` | | 37.55 |
| 呼び出し | `vpiFunction`、`vpiTask`、`vpiPrefix`、`vpiWith` | `vpiArgument` | 37.42 |
| `vpiOperation` | | `vpiOperand` | 37.59 |
| 選択 | `vpiParent`、`vpiIndex`、`vpiLeftRange` と `vpiRightRange`、`vpiBaseExpr` と `vpiWidthExpr` | `vpiIndex` | 37.58、37.59 |
| パターン | `vpiPattern` | `vpiPattern` | 37.72 |

どのオブジェクトも `vpiScope`、`vpiModule`、`vpiInstance` を、文は `vpiProcess` を返します。37 章の関係のうちここにないものは、提案の後の部分に属します。

**同一性。** 宣言済みのネット、変数、パラメータ、イベントを指すオペランド、代入先、引数は、そのオブジェクト自身です。`vpi_compare_objects` は、`vpi_handle_by_name` のハンドルと等しいと答えます。ほかはすべて、ソースの場所ごとに別のオブジェクトです。

**式（37.59）。** 式は書いたとおりに表します。言語が加える変換と、括弧にはオブジェクトがありません。`a += b` の演算子は `vpiAddOp`、右辺は `b` です。キーを持つ代入パターンは、要素の順にオペランドを返します。`vpiDecompile` は、二項演算子の前後に空白を一つ置き、単項演算子の後には置かず、優先順位に必要な括弧だけを書きます。ネットの配列と変数の配列のテキストは、その名前です（2026-12-27 に改定）。式の含意 `->` は `vpiImplyOp` です。等価 `<->` には附属書 M に専用の番号がなく、kirimasim は `vpiIffOp` を返します。別の番号が意図されているかは未確認です。

**定数。** `vpiConstType` は書き方に従います。基数付きのリテラルはその基数、`'1` のような基数もサイズもないものは `vpiBinaryConst`、ほかの数は `vpiDecConst`、`vpiRealConst`、`vpiTimeConst` です。`vpiSize` はビット数で、文字列は 1 文字につき 8 です。

**選択。** 変数の unpacked 配列の要素は、次元ごとに一つの `vpiIndex` を持つ `vpiVarSelect`、ベクトルのビットは `vpiBitSelect`、ネット配列の要素はネットです。`vpiConstantSelect` は、すべての添字が定数で、選択の元が実行中に場所を変えないとき 1 です。静的変数かネットで、途中に動的配列、キュー、連想配列、文字列がない場合です。元に書けて、添字が何かを選んでいるとき、選択に書けます。添字はアクセスのたびに読みます。`vpiBitSelect` と `vpiVarSelect` の完全な名前は、選択元の完全な名前に、書いたとおりの添字を続けたものです（37.58）。値については「[式の値](#式の値)」に書きます。

**文のスコープ（37.12）。** 名前のないブロックは宣言を持つとき、`for` 文と `foreach` 文は変数を宣言するときにスコープになります。このスコープは完全な名前に何も加えません。複数のブロックが変数に同じ名前を付けるとき、`vpi_handle_by_name` は最初のものを、`vpi_iterate(vpiVariables, block)` はそれぞれを返します。タスクや関数の中の名前付きブロックは、そのタスクや関数に属します。automatic 変数は、ルーチンの引数や結果の変数も含めて、静的な変数の後に並び、名前でも見つかります。この宣言自身は値を持ちません（[スレッドとフレーム](#スレッドとフレーム)）。一度も呼ばれないルーチンは記憶域を持たないので、一覧に出るのは、多くても automatic な整数型の変数だけです。

**タスク、関数、パッケージ（37.10、37.41）。** モジュール、generate ブロック、パッケージが宣言するすべてのタスクと関数を、呼び出しの有無によらず返します。`vpi_iterate(vpiTaskFunc, scope)` は両方を返します。`vpi_iterate(vpiInstance, NULL)` は、最上位のインスタンスの後にパッケージを返します。パッケージの完全な名前は `::` で終わり、`vpi_handle_by_name` は付けても付けなくても受け付けます。コンパイル単位のスコープは「[スコープ](#スコープ)」に従います。

**インスタンスの指示子と束縛（37.10、33.7）。** モジュール、インターフェース、プログラム、パッケージの `vpiDefNetType` は、定義が始まる位置で効いている既定のネット型を返します。`` `default_nettype none `` の後では `vpiNone` です。`vpiUnconnDrive` も同じように `vpiPull0`、`vpiPull1`、`vpiHighZ` のどれかを返します。附属書 E の指示子は適用しないので（UNSPECIFIED_BEHAVIOR.md の O16）、`vpiDefDelayMode` はいつも `vpiDelayModeNone` です。暗号化されたソースは読まないので、`vpiProtected` は 0 です。`vpiTop` は、最上位のインスタンスだけで 1 です。`vpiLibrary` と `vpiCell` は、インスタンスが束縛されたライブラリとセルの名前で、`%l` が表示するものと同じです。`vpiConfig` は、束縛を決めた構成の `library.cell` の名前で、なければ NULL です（2026-12-27 に追加）。

**属性（37.83、5.12）。** 図にあるオブジェクトは、ソースがそれに付けた属性を返します。属性のない構文は、エラーなしに NULL を返します。プリミティブの端子やモジュールパスのように、文法が属性を許さない種類のオブジェクトも同じです。属性には、`vpiName`、値、`vpiDefFile`、`vpiDefLineNo`、`vpiParent` があります。引用符で囲んだ値は文字列です。値を書かない属性は、1 ビットの 1 です。いくつかのオブジェクトの宣言は、それぞれに属性を付けます。ポートは、その宣言の属性を持ちます。同じ宣言が作るネットや変数も、その属性を持ちます。`vpiParamAssign` は、パラメータの宣言の属性を持ちます。文法には、ほかに書く場所がありません。`vpiDefAttribute` は、インスタンス、ポート、パラメータの定義にある属性と、パッケージの属性では 1 です。インスタンスや接続のある場所に書いた属性と、ほかのオブジェクトの属性では 0 です。インスタンスは、両方の属性を返します（2026-12-27 に追加）。

**ユーザー定義プリミティブの定義（37.36、38.15）。** `vpi_iterate(vpiUdpDefn, NULL)` は、設計にインスタンスのある定義を返します。オブジェクトは、一つの定義のすべてのインスタンスに一つです。表の行は、`vpiStringVal` では、ソースに書いたとおりの記号を返します。記号の間は空白一つ、部分の間は ` : ` で、`(01) ? : 0 : 1` のようになります。`vpiVectorVal` では、記号の文字を返します。記号ごとに 2 バイトで、2 つの値で書いたエッジでなければ 2 バイト目は NUL です。一つの要素に、`aval` の上半分から `bval` の下半分まで、4 つの記号が入ります。ほかの形式はエラーです。定義の名前は `vpiDefName` です。`vpiInitial` は initial 文です。出力の宣言の中の初期値（`output reg q = 1`）は含みません。ゲート、スイッチ、組み合わせ回路のプリミティブへの `vpi_put_value` は、そのことを述べるエラーです（38.34、2026-12-27 に追加）。

**遅延（38.10）。** 継続的代入、プリミティブ、遅延制御の `vpi_get_delays` は、定数の遅延を書いたとおり、立ち上がり、立ち下がり、ターンオフの順に返します。`vpi_put_delays` はエラーです。宣言に遅延のあるネットは、その遅延の式を `vpiDelay` で返します（37.16）。継続的代入のビットは、代入の遅延の式を返します（37.47）。

**版の選択（36.12.2.1、附属書 L.2、#479）。** アプリケーションとコールバックの全体で指定できる VPI 互換版は一つまでとする。ヘッダーは複数版の指定を検出してから、1800-2017 と 1800-2023 を 1800-2012 の入口に対応付ける。指定を省くと版の付かない関数名を使う。

**仮想インターフェースの列挙（36.12.1、表 36-10 項目 8・9、#478）。** 1800-2005 と 1800-2009 ではクラス定義からも仮想インターフェースを列挙できる。この 2 版では列挙で `vpiRefObj` を返す。現行の扱いではクラス定義からの列挙はできず、クラスの型仕様から列挙すると `vpiVirtualInterfaceVar` を返す。

**互換モード（36.12.2.1、附属書 M.2、#477）。** `vpi_get(vpiCompatibilityMode, NULL)` は呼び出した関数に結び付いた版を返す。IEEE 1364 の 1995・2001・2005 年版と IEEE 1800 の 2005・2009 年版では、対応する `vpiMode` 定数を返す。無指定と 1800-2012 の入口は従来どおり 0 を返す。

**値の名前。** `vpi_get_str` は、`vpiType`、`vpiOpType`、`vpiConstType`、`vpiPrimType`、`vpiNetType`、`vpiAlwaysType`、`vpiCaseType`、`vpiJoinType`、`vpiDirection`、`vpiStrength0`、`vpiStrength1`、`vpiIndexedPartSelectType`、`vpiArrayType`、`vpiRandType`、`vpiFuncType`、`vpiAccessType`、`vpiDPICStr`、`vpiDefNetType`、`vpiUnconnDrive`、`vpiDefDelayMode` に定数の名前を返します。

### 式の値

*2026-12-25 承認。推奨の選択肢を承認するという保守者の常設の承認による（[提案](../notes/vpi-values-proposal.ja.md)、V8a）。*

**値があるもの（37.3.5、37.59）。** 演算、関数の呼び出し、ストリーム、添字が変わりうる選択には値があります。設計がその時点で計算する値で、型は、その式がその場所で持つ型です。尋ねるたびに、式を副作用も含めて 1 回評価します。文字列の形式は `vpiStringVal` か `vpiObjTypeVal` で、ほかの形式は理由とともに失敗します。添字が範囲外か不定の選択の値は、設計がそこを読んだときの値です（[VALUE_SEMANTICS](VALUE_SEMANTICS.ja.md)）。

**値がないもの。** 次の式の値を尋ねると、理由とともに失敗します。ただし、実行中の呼び出しの引数なら値があります。

- automatic 変数、`this` のプロパティ、アサーションのローカル変数、`with` 句の変数を名指す式。
- アプリケーションの関数、`randomize`、`triggered`、`matched`、サンプル値の関数（16.9.3、16.9.4）を呼ぶ式。
- クラスの定義の中の式（37.31 の詳細 2）。

**問い合わせは実行の一部ではない。** 副作用を除けば、値を尋ねても何も変わりません。null のハンドルや `$fatal` のように実行を終わらせるエラーは、問い合わせだけを終わらせ、その文は `vpi_chk_error` で得られます。問い合わせが実行したものは、コードカバレッジに数えず、`--cond-x`、`--bounds-check`、実行時の警告の対象にもなりません。実行中の呼び出しの引数は、その呼び出しのために評価するので、実行の規則に従います。

**継続的代入（37.47）。** 代入の値は、代入が駆動している値です。遅延がなければ、右辺を左辺の型にした値です。遅延があれば、遅延を通り終えた最後の値です。ネットのドライバーは、ネットの値にかかわらず、それぞれ自分の値を持ちます。代入のビットの値は、この値のビットです。遅延付きの代入がネットの唯一のドライバーで、設計がそのネットを force もするとき、代入には値がありません。

**コールバック（38.36.1）。** 式、継続的代入、そのビット、プリミティブの端子への `cbValueChange` は、値が変わるたびに知らせます。次のものへの登録は断ります。文字列、副作用のある式（変化を調べるたびに副作用が起きるため）、オブジェクト・動的配列・キュー・連想配列・ネットの強度を読む式です。

**使われる場所（37.58）。** ネット、変数、パラメータ、specparam、またはその一部への `vpi_iterate(vpiUse, object)` は、それを名指す式か、それと重なる部分を名指す式を持つ、文、アサーション、継続的代入、端子、ポートを返します。同じものは 1 回だけ返します。そのあとに、モジュールパスとタイミングチェックの端子が続きます。

**組み込みメソッド（37.42）。** `q.size()` のような組み込みメソッドの呼び出しは、`vpiMethodFuncCall` です。`vpiPrefix` はメソッドを適用するオブジェクトを、`vpiWith` は配列のメソッドの `with` の後の式を返します。`vpiFunction` は NULL です（詳細 11）。`std::randomize` は適用するオブジェクトがないので、`vpiFuncCall` です。`randomize() with {…}` の制約は、まだ提供しません。出力の引数は、書かれたとおりに返します。

### ネットの一部、要素、強度

*2026-12-25 に、推奨の選択肢に対するメンテナーの継続的な承認のもとで承認（[提案](../notes/vpi-values-proposal.ja.md)、V8b）。*

**書き込めるもの（38.34、10.6.2）。** オブジェクトは、名前、添字、反復、システムタスクの引数のどれから得たものでもかまいません。ネットは、宣言全体が書き込みを受け付けるものに限ります。

| オブジェクト | デポジット（遅延モードも） | force と release |
| --- | --- | --- |
| ネット、ネットの配列の要素、構造体のネットのメンバーと、それらのビット、部分選択 | できる | できる |
| データ型が整数型か実数型の、ユーザー定義の nettype のネット | 全体ならできる | 全体ならできる |
| nettype のネットのビット、要素、メンバー | できない。このネットは全体で書く（6.6.7） | できない。文でもできない |
| ビットが 1 本のネットの中にある、interconnect のネット、その配列の要素とビット | そのネットと同じ | そのネットと同じ |
| 変数、変数の配列の要素 | できる | できる |
| パックされた変数のビット、部分選択、メンバー | できる | できない。文でもできない |
| 文字列の変数、要素、プロパティ | できる。遅延モードは設計の変数だけ | できない |
| 動的配列、キュー、連想配列の要素と、その一部 | できる（[規則](#コンテナの要素)） | できない |
| ネットと変数全体の連結 | できない | できる |
| そのほかの式、文字列の値だけを持つ引数 | できない | できない |

**一部へのデポジット**は、ネットのドライバーが変わるまで、そのビットの値に代わります。ドライバーがどのビットを変えたかは問いません。配列の要素は、それぞれが一つのネットです。

**一部への force** は、そのビットだけを保持し、`force` 文と同じ規則に従います。両者は互いにビットを引き継ぎ、相手が force したビットも release できます。force は、そのビットのデポジットを終わらせます。release は、その後のオブジェクトの値を返します。

**連結**では、値の最も左のビットが最初の部分に入ります。最初の部分に書く前に、すべての部分を調べます。

**強度。** `vpiStrengthVal` で書けるのはスカラーです。パック次元のないネットや変数と、1 ビットの選択が当てはまります。`s0` と `s1` のコードは読み出しと同じで、`logic` がこれらに合わない書き込みは理由とともに失敗します。強度なしで書いたビットは strong です。`vpiH` と `vpiL` は、highz と 1、または highz と 0 の間にあるビットを表し、形式 `vpiScalarVal` でも使えます。この形式でスカラーのネットを読むと得られ、書くとその側が strong になります。変数には値だけが残ります。

**配列へのコールバック（38.36.1）。** ネットや変数の配列、またはその部分配列への `cbValueChange` は、変わった要素ごとに呼ばれます。`value` は要素の値、`index` は最も右の次元での添字です。文字列、クラスのハンドル、ほかの配列を要素に持つ配列と、`vpiStrengthVal` は拒否します。

**名前付きイベントへのコールバック（38.36.1、15.5）。** 名前付きイベントへの `cbValueChange` は、その変数がそのとき保持しているイベントがトリガーされるたびに、トリガーがどの変数を名指したかによらず、そのイベントを待つプロセスが動く前に呼ばれます。null の変数へのコールバックは呼ばれません。イベントには値がないので、呼び出しの `value` は NULL です。イベントの配列では、`index` は、トリガーされた要素の最も右の次元での添字です。フレームの中のイベントは、ほかの自動変数と同じく拒否します（2026-12-27 に追加、#415）。

**配列への一括の書き込み（38.35）。** `vpi_put_value_array` は、ネットの配列に要素ごとにデポジットします。`vpiPropagateOff` を付けると、変数の配列は新しい値になり、後の読み出しで見えますが、変化を待つものには伝わりません。プロセス、継続的代入、コールバック、波形のどれにもです。force された要素は、force の値のままです。ネットの配列は、このフラグを拒否します。

**対象外のもの。** スイッチでほかのネットとつながるネットは、これまでどおりデポジットを受け付けません。

### 接続

*2026-12-24、推奨どおりの選択に対するメンテナーの常設の承認のもとで承認（[提案](../notes/vpi-object-model-proposal.ja.md)の V3）。*

**関係。** オブジェクトモデルの表に加わります。

| オブジェクト | 一つ | 複数 | 箇条 |
| --- | --- | --- | --- |
| インスタンス | | `vpiPort`、`vpiIODecl` | 37.13、37.14 |
| タスク、関数 | | `vpiIODecl` | 37.13 |
| `vpiPort` | `vpiHighConn`、`vpiLowConn` | `vpiBit` | 37.14 |
| `vpiPortBit` | `vpiHighConn`、`vpiLowConn`、`vpiParent` | | 37.14 |
| `vpiIODecl` | `vpiExpr` | | 37.13 |
| `vpiRefObj` | `vpiActual`、`vpiParent`、`vpiTypespec`、`vpiTaskFunc`、そのポートまたは宣言 | `vpiUse`、`vpiPorts`、`vpiPortInst` | 37.15 |
| ネットとその一部 | | `vpiDriver`、`vpiLoad`、`vpiLocalDriver`、`vpiLocalLoad`、`vpiPorts`、`vpiPortInst`、`vpiPathTerm`、`vpiTchkTerm`。スカラーとビットは `vpiPrimTerm`、`vpiContAssign` も | 37.16 |
| 変数とその一部 | `vpiPathTerm`、`vpiTchkTerm`：それを名指す端子。いくつもあれば最初のもの、なければ null（2026-12-28 承認） | `vpiDriver`、`vpiLoad`、`vpiPorts`、`vpiPortInst`、`vpiPrimTerm`、`vpiContAssign` | 37.17 |

**事実は一か所に。** `front` は、ソースのその場所が述べることだけを渡します。両側を持つポート、ネットを持つ端子、代入先を持つ代入です。逆向きの関係は、最初に尋ねられたときに、カーネルがこれらの行から作ります（`vpi_connect.cpp`）。ネットも変数も同じです。

**ポート（37.14）。** ポートの両側は、書いたとおりの式です。既定値は `vpiHighConn` になりません（詳細 10）。配列の一つのインスタンスの `vpiHighConn` は、接続のうちそのインスタンスが持つ部分です。配列のリストは、書いたとおりの接続を持ちます。複数の信号のポート `.p({a, b})` の `vpiLowConn` は連結で、方向は slang が全体に与えるものです。null ポートは、サイズが 0 で名前がありません。ポートのビットは最下位から並びます。各ビットは、両側のネットや変数のビットを返し、片側がほかの式のときはその式を返します。ポートのビットには名前も番号もありません（詳細 7）。

**入出力宣言の方向（37.13 詳細 3、#476）。** `vpiExpr` が `vpiVirtualInterfaceVar` のとき、宣言の `vpiDirection` は `vpiUndefined` を返す。実引数の渡し方は変わらない。

**ポートと引数の宣言（37.13）。** `vpiIODecl` は、宣言したオブジェクトを `vpiExpr` で返し、そのサイズと符号を持ちます。参照渡しの引数は `vpiRefObj` を返します。呼び出しごとに別のオブジェクトを指せるので、`vpiActual` はありません。インターフェースのポートの `vpiRefObj` は、`vpiActual` でインターフェースか modport を返します。インターフェースの配列のポートでは、宣言された `vpiInterfaceArray` を返します。その配列を受け取るどのポートからも同じオブジェクトになり、ポートや途中のポートの範囲にはよりません。`vpiDefName` はインターフェースの名前です。ポートが modport を指定するときはその名前になります。規格には modport の配列が無いためです。`bus[0:1]` のような配列の一部や、多次元の配列の 1 行は、独立した 1 つの `vpiInterfaceArray` で、それを受け取るすべてのポートに共通です。名前には添字が付き、名前による検索では見つかりません（2026-12-28 に改訂、メンテナの包括承認による、#469）。

**`ref` ポートの参照オブジェクト（37.15。メンテナの継続的な承認のもとで 2026-12-27 に承認）。** `ref` ポートの `vpiLowConn`、その宣言の `vpiExpr`、モジュールの中でその名前を使う所は、ポートの名前を持つ同じ 1 つの `vpiRefObj` です。`vpiActual` は、ポートがつながる変数、要素、メンバー、イベントです。間に何段のインスタンスがあってもその先を返し、別の参照は返しません。ポートの一部（`r[1]` や `r.m`）も `vpiRefObj` です。その `vpiParent` は全体の参照で、`vpiActual` は実体のその部分です。添字が定数でなければ、`vpiActual` は添字に従う select です。参照は、実体の値、サイズ、符号、要素を持ちます。参照に書いた値は実体に入り、参照に登録した値変化のコールバックは、実体に登録したものになります（`vpi_connect.cpp` の `referred`）。システムタスクの引数に書いたポートも `vpiRefObj` です。`vpiPorts` は参照が内側にあるポートを、`vpiPortInst` は参照をつないだインスタンスのポートを、`vpiUse` は、内側にあるポートを除いて、参照やその一部を名指すものをすべて返します。`ref` ポートは値を渡さないので（SIR_SPEC.md の 3.5 節）、変数のドライバーでもロードでもありません。ポートを通して変数を読み書きするものは、変数を直接名指した場合と同じように、ドライバーやロードになります（`vpi_connect.cpp` の `actualRow`）。インスタンスの変数の反復と `vpi_handle_by_name` では、変数の全体につないだポートは、ポートの名前を持つ変数です。インターフェースのポートが、外側のインスタンスのインターフェースのポートにつながるときは、そのポートの参照を `vpiHighConn` が返します。

**式の中の参照（37.15。メンテナの継続的な承認のもとで 2026-12-30 に改訂、#475）。** `s.v` のようにインターフェースのポートを通して参照する信号は `vpiRefObj` です。`vpiActual` は接続先のインターフェースにある信号を返します。タスクや関数の `ref` 仮引数を丸ごと使うと、その宣言の参照を返します。実行中のシステムタスクやシステム関数がこれを受け取ると、呼び出しの引数に対する `vpiActual` は、その回に結び付いた設計中の変数または固定長の非パック配列の要素を返します。名前のある変数全体またはその配列の要素全体と特定できる場合に限ります。宣言自体は束縛を保持しません。フレームの変数は引き続き `vpiAutomatics` で取得できます（37.43）。

**ドライバーとロード（37.16、37.21、37.46）。**

- ドライバーは、継続的代入、プリミティブの出力端子、ポート、そのオブジェクトへの `force` か手続き的な `assign` です。ロードは、これらのうちそのオブジェクトを読むもので、添字やオペランドで読むものも含みます。手続き的代入はどちらでもありません。
- ネットでは、ネット同士をつなぐポートを階層の上下に通り抜け、ポートの代わりにその先で見つけたものを返します。ネットを変数やほかの式とつなぐポートは、それ自体がドライバーかロードです。変数につながるポートは、その変数のドライバーになり、ロードにはなりません。
- `vpiLocalDriver` と `vpiLocalLoad` は、ネットのモジュールから出ません。返すのはそのモジュール自身のポートで、中にあるインスタンスのポートではありません（詳細 17）。
- ベクトル全体には、ドライバーやロードの全体を返します。ビットには、ビットを持つ代入やポートのビット（`vpiContAssignBit`、`vpiPortBit`）を返し、`a + 1` のように対応する一つのビットがないときは全体を返します。幅の狭い側が切り落とすビットは加わりません（詳細 8）。
- `force` と `assign` は、効いている間だけ数えます（詳細 14、15）。ビットのドライバーとしては、そのビットを保持している間だけです。後からのそのビットへの `force` や `release` で終わります。
- `vpiPrimTerm` と `vpiContAssign` もポートを通り抜けます（詳細 4）。ベクトルのネットに尋ねると、理由とともに失敗します（詳細 5）。
- `vpiPorts` は、そのオブジェクトがなっているモジュールのポートを、`vpiPortInst` は、つながっているインスタンスのポートを返します。

**ネットのプロパティ（37.16）。** `vpiNetType`、`vpiNetDeclAssign`、`vpiImplicitDecl`、`vpiExplicitScalared`、`vpiExplicitVectored`、`vpiStrength0`、`vpiStrength1`、`vpiChargeStrength` は宣言に従い、ネットの一部はネットの値を持ちます。強度は、宣言に代入がなければ `vpiUndefined` です。`vpiChargeStrength` は、`trireg` 以外では `vpiUndefined` です。暗黙のネットの行番号は 0 です。

**構造体のネットと、ユーザー定義の nettype のネット（37.16。2026-12-25 に、推奨の選択肢に対するメンテナーの継続的な承認のもとで承認、[提案](../notes/nettypes-proposal.ja.md)）。** ネットは、データ型が与える型を持ちます（`vpiStructNet`、`vpiUnionNet`、`vpiRealNet`、`vpiBitNet` など）。ネットの配列は、共用体の中のものも含めて `vpiNetArray` で、その要素は `vpiNet` で得られます。アンパック構造体のネットのメンバーはネットなので、ほかのネットと同じように読み、監視し、書き込めます。ポートの両側のネットは、ポートによって 1 つのネットになる場合も、それぞれのスコープのオブジェクトです（2026-12-28 に追加、メンテナの包括承認による、#455）。nettype のネットと、その配列の要素の `vpiNetType` は `vpiNettypeNet` です。このネットの一部、つまりメンバー、データ型の要素、ビットの `vpiNetType` は `vpiNettypeNetSelect` です。ドライバーはネット全体を駆動するので、一部の `vpiDriver` と `vpiLocalDriver` の反復は NULL を返します（詳細 11）。

**nettype の宣言（37.23。2026-12-25 に、メンテナーの継続的な承認のもとで承認）。** インスタンスとそのほかのスコープは、宣言した nettype を、反復 `vpiNettypeDecl` でソースの順に返します。37.10 と 37.85 の図は、この関係を `vpiNetTypedef` と呼びますが、附属書 K と M のヘッダーには、この名前の番号がありません。そのため、オブジェクトの型で指定します。それぞれが、名前、宣言の位置、三つの関係を持ちます。`vpiTypespec` はネットのデータ型、`vpiWith` はネットを解決する関数（なければ NULL）、`vpiNetTypedefAlias` は、別名の元の nettype（6.6.7。別名でなければ NULL）です。別名は、元の nettype のデータ型と関数を持ちます。

**`interconnect` のネット（37.16、37.24。2026-12-25 に、メンテナーの継続的な承認のもとで承認）。** このネットは、自分の型を持ちません（6.6.8）。ほかのことは、つながる相手で決まります。

| オブジェクト | 型と部分 | `vpiTypespec`、`vpiSize`、値 |
| --- | --- | --- |
| `interconnect n` | `vpiInterconnectNet`。メンバー、要素、ビット、範囲は、つながる相手の型のもので、どれも interconnect のネット | つながる相手のもの（詳細 13 と 24）。ネットにつながっていなければ、NULL、0、値なし |
| `interconnect a [0:3]` | `vpiInterconnectArray`。`vpiElement` は、要素を一次元ずつ返す | NULL、要素の数、値なし（詳細 13、24、30） |
| `interconnect [3:0] v` | `vpiPacked` が真の `vpiInterconnectArray`。`vpiElement` はビットを返す | 配列と同じ |

- `vpiNetType` は、どれも `vpiInterconnect` です。`vpiResolvedNetType` は、シミュレーションでそれにあたるネットの種別です（詳細 12）。
- **`vpiSimNet`（詳細 20）。** ポート、`alias`、interconnect のネットがつなぐネットは 1 本のネットで、どれも同じオブジェクトを返します。それは、interconnect のネットより、型を持つネットを先に、次に幅の広いものを先に、次に設計の順で選んだ、最初のネットです。ビットと要素は、そのネットの対応する部分を返します。ビット全体を持つ一つのオブジェクトがなければ、NULL を返します。要素が複数のネットに属する配列や、並びの違う配列です。プリミティブの端子だけ、またはネットの部分選択だけにつながる interconnect のネットでは、それ自身がこのオブジェクトです。
- ビットが 1 本のネットの中にあるネットと要素は、そのネットと同じように、読み、書き、変化を知らせます。複数のネットにまたがるときは、値は各ビットにあり、全体にはありません。interconnect のネットの配列には、書き込みも `force` もできません。
- `vpi_iterate(vpiNet, scope)` には、これらのネットは現れません。`vpiInterconnectNet` と `vpiInterconnectArray` で得られます。IEEE 1364 の版のアプリケーション（36.12）には、`vpiNet` と `vpiNetArray` に見えます。

**まだ提供しないもの。** 入力ポートの遅延です（V8）。汎用インターフェースの `vpiRefObj` は、接続されたインターフェースを持ちます。

### 型

*2026-12-24、推奨どおりの選択に対するメンテナーの常設の承認のもとで承認（[提案](../notes/vpi-object-model-proposal.ja.md)の V4）。*

**関係。** オブジェクトモデルの表に加わります。

| オブジェクト | 一つ | 複数 | 箇条 |
| --- | --- | --- | --- |
| ネット、変数、パラメータ、ポート、`vpiIODecl`、メンバー、配列の要素、名前付きイベントとその配列、キャスト、代入パターン | `vpiTypespec` | | 37.13 から 37.17、37.28、37.59 |
| インスタンスとそのほかのスコープ | | `vpiTypedef`、`vpiTypespec`、`vpiNettypeDecl`。インスタンスは `vpiParamAssign`、`vpiDefParam` も | 37.10、37.12、37.23、37.28 |
| `vpiNettypeDecl` | `vpiTypespec`、`vpiWith`、`vpiNetTypedefAlias` | | 37.23 |
| すべての typespec | `vpiTypedefAlias`、`vpiInstance` | | 37.25 |
| `vpiLogicTypespec`、`vpiBitTypespec`、`vpiPackedArrayTypespec`、`vpiArrayTypespec` | `vpiElemTypespec`、`vpiLeftRange`、`vpiRightRange`。連想配列は `vpiIndexTypespec` も | `vpiRange` | 37.25 |
| `vpiEnumTypespec` | `vpiBaseTypespec` | `vpiEnumConst` | 37.25 |
| `vpiEnumConst` | `vpiEnumTypespec`、`vpiTypespec` | | 37.25 |
| `vpiStructTypespec`、`vpiUnionTypespec` | | `vpiTypespecMember` | 37.25、37.26 |
| `vpiTypespecMember` | `vpiTypespec`、`vpiExpr`（既定値） | | 37.26 |
| `vpiParameter`、`vpiTypeParameter` | `vpiExpr`（宣言の既定値）。範囲を付けて宣言したものはその範囲も | | 37.28 |
| `vpiParamAssign`、`vpiDefParam` | `vpiLhs`、`vpiRhs` | | 37.28 |
| `vpiFunction` | `vpiReturn`、`vpiLeftRange`、`vpiRightRange` | | 37.41 |
| `vpiVariables` | `vpiExpr`（初期値） | | 37.17 |

**一つの型に一つのオブジェクト。** `typedef`、列挙、構造体、共用体は、その型を持つオブジェクトがいくつあっても、それぞれ一つの typespec を持ちます。名前のない配列は、要素、種類、範囲が同じなら一つを共有します。そのため、二つのオブジェクトの typespec が同じかどうかを `vpi_compare_objects` で調べられます。

**名前（37.25）。** `vpiName` を持つのは、`typedef` が名付けた typespec だけです。ほかは NULL です。`vpiTypedefAlias` は、`typedef` が別の名前を付けた元の型を返します。別の `typedef` か、`time` のような組み込みの型です。`typedef` 自身が配列、列挙、構造体、共用体を記述しているときは、元の型がないので NULL です。`vpiInstance` は、型を宣言したインスタンスかパッケージを返し、組み込みの型と名前のない配列では NULL です。

**型パラメータと列挙（37.25。2026-12-27 に改定）。** クラスの定義では、その型パラメータが名指す型は `vpiTypeParameter` 自身です。ほかの型の要素、添字、メンバーになっているときも同じで、それに `typedef` で付けた別名も同じ `vpiType` を持ちます（詳細 6 と 11）。それ以外の場所では、パラメータの値は決まっています。typespec は与えられた型のもので、`typedef` の名前を持つのは、その型に名前があるときだけです。列挙の定数からは、その列挙を宣言した `typedef` の typespec に、`typedef` がなければ列挙自身の typespec に戻れます。変数の型が別の名前を持っていても同じです。

**配列。** `vpiElemTypespec` は最も左の次元を一つ外します。`vpiRange` は、途中の `typedef` の次元も含めて、すべての次元を左から返します。種類 `vpiArrayType` は、最も左の次元のものです。`[]`、`[$]`、`[string]` のように範囲のない次元の `vpiRange` は、サイズが 0 で、両端は NULL です。

**パラメータ（37.28）。** パラメータの `vpiExpr` は、インスタンスが別の値を与えたときも、宣言の既定値を返します。有効な値は `vpi_get_value` で読みます。`vpiParamAssign` はインスタンス文に書いたものを表し、`vpiConnByName` を持ちます。`vpiDefParam` は、`defparam` を書いたスコープにあります。型も範囲もなく宣言したパラメータは、値の型を持ち、範囲を持ちません。

**関数。** `vpiFuncType` は、`integer` か `int` を返す関数で `vpiIntFunc`、`time` で `vpiTimeFunc`、実数の型で `vpiRealFunc`、そのほかの整数的な型で `vpiSizedFunc` か `vpiSizedSignedFunc`、残りの、文字列や unpacked 構造体などで `vpiOtherFunc` です。`vpiIntFunc` の説明は Verilog の `integer` の時代のものなので、`int` をこれとする解釈は確認できていません。

**外部言語インターフェースのルーチン（37.41、詳細 6〜10）。** `vpiAccessType` は、インポートしたタスクと関数では `vpiDPIImportAcc`、エクスポートしたものでは `vpiDPIExportAcc` です。`vpiDPICStr` は、宣言の版の文字列を `vpiDPIC` か `vpiDPI` で返し、`vpiDPICIdentifier` は C での名前を返します。宣言が名前を与えなければ、ルーチンの名前です。`vpiDPIPure` と `vpiDPIContext` はインポートの修飾子を返し、ほかのルーチンでは 0 です。インポートしたルーチンにも、ほかと同じく io 宣言、サイズ、`vpiReturn` があり、文はありません（2026-12-27 に追加）。

**式。** どの演算が typespec を持つかを、37.59 は実装に任せています。kirimasim では、キャストと代入パターンが持ちます。

### 構造体、共用体、packed 配列

*2026-12-24、推奨どおりの選択に対するメンテナーの常設の承認のもとで承認（[提案](../notes/vpi-object-model-proposal.ja.md)の V4）。「オブジェクトと反復」と「型」に加わります。*

| オブジェクト | 一つ | 複数 | 箇条 |
| --- | --- | --- | --- |
| `vpiStructVar`、`vpiStructNet`、`vpiUnionVar`、`vpiUnionNet` | `vpiTypespec`、`vpiParent` | `vpiMember`（宣言の順） | 37.16、37.17、37.26 |
| `vpiPackedArrayVar`、`vpiPackedArrayNet` | `vpiTypespec`、`vpiParent`、`vpiLeftRange`、`vpiRightRange` | `vpiElement`（左の端から）、`vpiRange` | 37.16、37.18 |
| `vpiArrayVar` | `vpiTypespec`、`vpiParent`、`vpiLeftRange`、`vpiRightRange` | `vpiVarSelect`（[コンテナ](#コンテナの要素)でも）、`vpiRange` | 37.17、37.22 |

**メンバー。** メンバーは、自分の型を持つネットまたは変数です。名前、`top.s.a` のような完全な名前、値、値の変化のコールバックを持ち、変数のメンバーには `vpi_put_value` で書けます。`vpi_handle_by_name` で得られます。`top.a[1].b.c[0]` のように添字の後ろにあっても構いません。データのないメンバー（`void`）にはオブジェクトがありません。スコープの列挙に、構造体のメンバーは現れません。共用体のメンバーはビットを共有します。一つに書くとほかも変わり、それぞれに付けたコールバックが呼ばれます。

**全体と部分。** packed の構造体、共用体、配列は、自分のビットの値を持ちます。unpacked の構造体と共用体には値がありません。読み書きは理由を付けて失敗し、`vpiSize` はメンバーの数です（37.17、37.26）。4 状態の packed 構造体にある 2 状態のメンバーは、X と Z を 0 と読みます（7.2.1）。構造体と、それと同じビットを持つメンバーは、`vpi_compare_objects` では別のオブジェクトです。

**packed 配列の要素。** 要素が列挙、構造体、共用体の packed 配列は、`vpiElement` または `vpi_handle_by_index` で、要素を 1 次元ずつ返します。その要素もこのような配列なら、やはり `vpiPackedArrayVar` または `vpiPackedArrayNet` です。

**親（37.16、37.17）。** メンバーの `vpiParent` は、それを持つ構造体または共用体です。packed 配列の要素では、それを囲む最も大きい packed 配列、unpacked 配列の要素では、最も大きい unpacked 配列です。ほかのオブジェクトの部分でない宣言には、配列も含めて親がなく、NULL を返します。

**プロパティ。** `vpiStructUnionMember` は、メンバーで 1 です。`vpiPackedArrayMember` は、packed 配列の要素で、列挙、構造体、共用体、packed 配列であるものについて 1 です。`vpiPacked`、`vpiTagged`、`vpiSoft` は構造体と共用体の性質を表します。packed 配列とその要素の `vpiPacked` は 1 です。`vpiArrayType` は unpacked 配列の種類です。列挙は、基底の型に従ってスカラーかベクトルになり、その型の範囲を持ちます。

**範囲。** 構造体と共用体には範囲がありません。packed 配列の範囲は自分の次元だけで、要素の次元を含みません。動的配列とキューの最初の範囲は、いまある要素の範囲、0 から「要素数 − 1」までです。要素のない次元、連想配列、2 番目以降の範囲の決まっていない次元は、サイズが 0 で両端が NULL の範囲になります。

**packed でもタグ付きでもない共用体（2026-12-25 承認、[提案](../notes/untagged-unions-proposal.ja.md)）。** このような共用体と、その中の構造体や配列は、unpacked 構造体の中と同じように見つかります。`vpiUnionVar` と `vpiStructVar` には値がなく、配列には要素があります。メンバーは一つの記憶領域を共有する（SIR_SPEC 4.5）ので、一つに書くとほかも変わります。メンバーに付けたコールバックは、その値が変わるたびに呼ばれます。`vpi_get_value_array` と `vpi_put_value_array` は、共用体の中にある、単独の値の配列に使えます。値変化のコールバックは要素ごとに付けられますが、配列全体には付けられません。

### コンテナの要素

*2026-12-25 に、推奨の選択肢に対するメンテナーの継続的な承認のもとで承認（[提案](../notes/vpi-values-proposal.ja.md)、V8c）。「構造体、共用体、packed 配列」と「ネットの一部、要素、強度」に加わります。*

ここでいうコンテナは、動的配列、キュー、連想配列のことです（37.17、37.22）。要素は、大きさの決まった配列の要素と同じ方法で得られます。

| 方法 | 得られるもの |
| --- | --- |
| `vpi_iterate(vpiVarSelect, array)` | 内側のコンテナと固定の次元も通した、すべての要素。添字の順 |
| `vpi_handle_by_index(array, i)` | `i` の要素。整数の添字を持つ連想配列では、`i` のエントリ |
| `vpi_handle_by_name("top.q[1].v[\"key\"]", scope)` | その名前の要素。文字列の添字は引用符で囲み、64 ビットを超える添字は `<幅>'h<数字>` と書く |
| `q[i]` や `q[$]` のようなシステムタスクの引数 | ソースが名指す要素。`vpiVarSelect` になる |

そこにない要素を尋ねると、エラーなしで NULL が返ります。尋ねても要素は作られません。文字列の添字を持つ要素は、番号ではなく名前で得られます。それ以外の型の添字、たとえばオブジェクト、unpacked 構造体、キューには VPI での値がないので、その要素は理由を付けて拒否します。

**要素とは。** 要素の型を持つ変数です。`top.q[1]` のような名前、値、typespec、添字と、自分のメンバー、ビット、要素を持ちます。配列である要素は `vpiArrayVar` で、その要素も同じ方法で得られます。`vpiConstantSelect` は 0 です。コンテナの `vpiSize` は要素の数で、内側の配列の要素は数えません。要素の `vpiParent` は、それを囲む最も大きい配列です（37.17）。

**ハンドルは、そこにあるものではなく、場所を表します。** ハンドルは添字を保ち、使うたびに要素を探し直します。

```
q = '{7, 8, 9}          h = q[1] のハンドル         値は 8
q.push_front(6)         q は '{6, 7, 8, 9}          値は 7
q = '{5}                q[1] はない                 h の操作は理由を示して失敗する
q = '{1, 2}             q[1] がまたある             値は 2
```

**書き込み（38.34、10.6.2）。** `vpi_put_value` は、数か文字列の要素と、その一部に書き込みます。代入と同じく、そのコンテナを待つすべてのものに伝わります。遅延モードでは、その時刻になったときに添字の場所にあるものへ書きます。何もなければ、どこにも書きません。要素への force はできません。配列と unpacked 構造体は、全体では値を受け付けず、要素とメンバーが受け付けます。書き込みが要素を作ることはなく、大きさもエントリの数も変わりません。

**コールバック（38.36.1）。** 数かクラス変数の要素と、そのビット、部分選択、メンバーへの `cbValueChange` は、その添字の場所の値が変わると呼ばれます。要素がずれたときも、コンテナ全体が置き換わったときも同じです。要素がない間は何も知らせず、また現れた要素の値が、最後に知らせた値と違えば、変化として知らせます。`cbSizeChange` はコンテナを見張ります。別のコンテナの中にあるものでもかまいません。文字列、配列、構造体の全体への値変化のコールバックは、理由を付けて拒否します。その部分は見張れます。

**実行中の呼び出しのコンテナ。** フレームの変数にも要素があります（[スレッドとフレーム](#スレッドとフレーム)）。読み書きできますが、遅延モードとコールバックは使えず、フレームとともに終わります。`const ref` と宣言した引数は、型によらず、読めますが書けません。

**制限。** 構造体の連想配列では、メンバーに書く前にエントリを作ります。そのためコールバックは、新しいエントリの既定値も先に知らせます（7.8.7）。添字に副作用がある引数は、値だけを持ちます。イベントの配列の要素は、まだシステムタスクの引数にできません。

### スコープ

*2026-12-24、推奨どおりの選択に対するメンテナーの常設の承認のもとで承認（[提案](../notes/vpi-object-model-proposal.ja.md)の V5 のうち、クラスと制約を除く部分）。「オブジェクトと反復」と「オブジェクトモデル」に加わります。異なるときは、この節に従います。*

**インスタンス。** インターフェースのインスタンスは `vpiInterface`、プログラムのインスタンスは `vpiProgram` です。以前はどちらも `vpiModule` でした。モジュールを含む三つがインスタンスです。`vpiInstance` は、これらとパッケージを返します。この文書でモジュールのインスタンスが持つとした関係は、ほかの二つも持ちます。`vpi_handle(vpiModule, object)` は、オブジェクトを囲む最も近いモジュールを返します。設計の最上位にあるインターフェースの要素には、それがありません。

| オブジェクト | 一つ | 複数 | 箇条 |
| --- | --- | --- | --- |
| スコープ | | `vpiParameter`、`vpiTypedef`、`vpiLetDecl`、`vpiSequenceDecl`、`vpiNamedEvent`、`vpiNamedEventArray`、`vpiVirtualInterfaceVar`、`vpiAliasStmt`、`vpiClockingBlock`、`vpiGenScopeArray`、`vpiInterface`、`vpiProgram`、`vpiImport` | 37.10、37.12 |
| インスタンス | `vpiDefaultClocking`、`vpiDefaultDisableIff`。モジュールとインターフェースは `vpiGlobalClocking` も | `vpiSpecParam`。インターフェースは `vpiModport` も | 37.5、37.6、37.9 |
| `vpiModport` | | `vpiIODecl` | 37.7 |
| `vpiInterface` | | `vpiInterfaceTfDecl` | 37.6 |
| `vpiInterfaceTfDecl` | `vpiTask`、`vpiFunction` | `vpiTask`、`vpiFunction` | 37.8 |
| `vpiClockingBlock` | `vpiClockingEvent`、`vpiInputSkew`、`vpiOutputSkew` | `vpiClockingIODecl`、`vpiSequenceDecl`、`vpiPropertyDecl` | 37.48 |
| `vpiClockingIODecl` | `vpiExpr`、`vpiInputSkew`、`vpiOutputSkew` | | 37.48 |
| `vpiAliasStmt` | `vpiLhs`、`vpiRhs` | | 37.76 |
| `vpiGenScopeArray` | `vpiGenVar` | `vpiGenScope` | 37.85 |
| `vpiGenVar` | | `vpiGenScopeArray` | 37.85 |
| 配列の中の `vpiGenScope` | `vpiIndex`、`vpiGenScopeArray` | `vpiIndex` | 37.85 |
| `vpiNamedEventArray` | `vpiLeftRange`、`vpiRightRange` | `vpiNamedEvent`、`vpiRange` | 37.27 |
| `vpiVirtualInterfaceVar` | `vpiExpr`、`vpiActual`、`vpiTypespec` | | 37.29 |
| `vpiInterfaceTypespec` | `vpiParent` | `vpiParamAssign` | 37.30 |

**オブジェクトのスコープ。** `vpiScope` は、オブジェクトを宣言する最も近いスコープを返します。インスタンス、パッケージ、generate ブロック、タスクや関数、名前付きのブロック、何かを宣言する名前のないブロック、clocking ブロック、modport のいずれかです。generate ブロック、clocking ブロック、インターフェース、modport、プログラムの中のオブジェクトは、そのスコープを型でも返します。例えば `vpi_handle(vpiModport, io)` は、入出力宣言 `vpiIODecl` が属する modport を返します（37.7、37.13）。別の種類のスコープに属する宣言なら NULL を返します。

**clocking ブロック。** 名前のないもの（14.3）は `vpiName` も `vpiFullName` も持たず、それを宣言するスコープからたどります。`vpiInputSkew` と `vpiOutputSkew` は遅延制御を返し、その `vpiDelay` は書いたとおりの定数です。`#1step` の定数の型は `vpiOneStepConst` です。`vpiInputEdge` と `vpiOutputEdge` は、skew のエッジです。どれも宣言を表します。自分の skew を持たない信号は NULL と `vpiNoEdge` を返し、既定値はブロックが返します。`vpiDefaultClocking` と `vpiDefaultDisableIff` は、そのインスタンスで効くものです（14.12、16.15）。`vpiGlobalClocking` は、14.14 に従ってそのインスタンスか上の階層に見つかる clocking ブロックです。

**generate ブロック。** ループのブロックは `vpiGenScopeArray` を作り、その `vpiSize` はブロックの数です。それぞれの `vpiArrayMember` は 1 で、添字を持ちます。宣言した `genvar` を使うループは、同じものを使うほかのループとそれを共有します。ループの見出しで宣言した `genvar` は、そのループだけのものです。名前のないブロックは、27.6 の名前を持ち、`vpiImplicitDecl` が 1 です。

**仮想インターフェース。** `vpiActual` は、変数がいま指しているインスタンスです。型が modport を指定していれば、その modport です。null の間は NULL です。`vpiExpr` は、宣言の初期値です。`vpiIsModPort` は、型が modport を指定しているかを表します。modport を指定した型の typespec は、指定のない typespec を `vpiParent` に持ちます。`vpiParamAssign` は、値が既定値と違うパラメータを返します。式としては、インターフェースの名前は `vpiInterface`、modport の名前 `bus.r` は `vpiModport` です（2026-12-27 に改定）。モジュールのポートで始まる名前は `vpiRefObj` です。その `vpiName` は書いたとおりの名前で、`vpiActual` は、名前が選ぶインターフェース、配列の要素、modport のどれかです。

**モジュールがインターフェースのために定義するタスクと関数（37.8。2026-12-27、メンテナーの包括承認に基づき承認）。** インターフェースには、`extern` で宣言したタスクと関数、および modport の `export` だけが宣言したものごとに、`vpiInterfaceTfDecl` が 1 つずつあります。`vpiAccessType` は、`extern forkjoin` のタスクなら `vpiForkJoinAcc`、ほかは `vpiExternAcc` です。`vpiTask` か `vpiFunction` の `vpi_iterate` は、すべての定義を返します。それぞれは、定義を書いたモジュールの `vpiTask` か `vpiFunction` です。`vpi_handle` はその先頭を返します。定義が無ければ、どちらも NULL です。呼び出しの `vpiTask` と `vpiFunction` は、その呼び出しが実行する定義です。複数のモジュールの定義を実行する呼び出しと、仮想インターフェースを通してこうしたメソッドを呼ぶ呼び出しでは、ソースの名前が 1 つのルーチンに決まらないので NULL です。定義の完全名には、`top.mem.bus.read` のようにポートの名前が入ります（25.7.4）。

**ネットの alias（37.76）。** `alias a = b = c` は、最後の名前を除く名前ごとに一つ、`a = c` と `b = c` の `vpiAliasStmt` になります。

**import（37.12 の詳細 4）。** `vpiImport` は、import 元のパッケージのうち、そのスコープが使うものを名前の順に返します。パラメータ、変数、イベント、タスク、関数、typedef、列挙定数、`let` とシーケンスの宣言です。import で見えるようになっただけのものは返しません。

**パッケージとコンパイル単位（3.12.1、37.10）。** `std` を除くすべてのパッケージが、何を宣言していてもオブジェクトです。すべてのコンパイル単位もオブジェクトで、名前が `$unit`、`vpiUnit` が 1 のパッケージになります。`vpi_iterate(vpiInstance, NULL)` は、最上位のインスタンスの後に両方を返し、宣言のない単位も返します。ファイルごとに 1 つの単位で、`--single-unit` を付けると全体で 1 つです。単位はパッケージと同じ関係を持ち、単位が宣言したものの完全な名前は `$unit::` で始まります（detail 5）。2 つの単位が別のオブジェクトに同じ完全な名前を付けることがあるので、スコープなしの `vpi_handle_by_name` はどれも返しません。スコープに単位か、その中のものを渡せば、その単位が宣言したものを返します。

**まだないもの。** どこからも呼ばれないタスクと関数の static 変数には、オブジェクトがありません。kirimasim は、呼ばれるものだけを下ろすからです。

### クラスと制約

*2026-12-24、推奨どおりの選択に対するメンテナーの常設の承認のもとで承認（[提案](../notes/vpi-object-model-proposal.ja.md)の V5 の後半）。「オブジェクトモデル」と「スコープ」に加わります。異なるときは、この節に従います。*

**クラスの二つのオブジェクト。** `vpiClassDefn` はソースが定義したままのクラス、`vpiClassTypespec` はパラメータの値が決まったクラスです。パラメータのないクラスは、それぞれを一つずつ持ちます。パラメータのあるクラスは、定義を一つと、設計が使う特殊化ごとの typespec を持ちます。`vpi_iterate(vpiClassDefn, scope)` はスコープが宣言するクラスを、NULL からは設計全体のクラスを返します。`std` のクラスには定義がありません。`mailbox`、`semaphore`、`process` の typespec は、`vpiClassType` でそれと分かります。

| オブジェクト | 一つ | 複数 | 条項 |
| --- | --- | --- | --- |
| `vpiClassDefn`、`vpiClassTypespec` | `vpiExtends` | `vpiVariables`、`vpiNamedEvent`、`vpiNamedEventArray`、`vpiMethods`、`vpiConstraint`、`vpiParameter`、`vpiTypedef`、`vpiInternalScope` | 37.31、37.32 |
| `vpiClassDefn` | | `vpiClassTypespec`、`vpiDerivedClasses`、`vpiClassDefn` | 37.31 |
| `vpiClassTypespec` | `vpiClassDefn` | `vpiParamAssign`、`vpiVirtualInterfaceVar` | 37.32 |
| `vpiExtends` | `vpiClassTypespec` | `vpiArgument` | 37.31 |
| `vpiConstraint` | | `vpiConstraintItem` | 37.34 |
| `vpiConstraintOrdering` | | `vpiSolveBefore`、`vpiSolveAfter` | 37.34 |
| `vpiDistribution` | `vpiExpr` | `vpiDistItem` | 37.34 |
| `vpiDistItem` | `vpiValueRange`、`vpiWeight` | | 37.34 |
| `vpiImplication`、`vpiConstrIf`、`vpiConstrIfElse` | `vpiCondition` | `vpiConstraintExpr`。`vpiConstrIfElse` は `vpiElseConst` も | 37.38 |
| `vpiConstrForEach` | `vpiVariables` | `vpiLoopVars`、`vpiConstraintExpr` | 37.38 |
| `vpiSoftDisable` | `vpiExpr` | | 37.38 |

**定義が示すもの。** パラメータのあるクラスの定義は、既定の特殊化を示します。パラメータに既定値がないときは、設計にある特殊化の一つを示します。そのメンバーに値はありません。定義が示す型は、ソースに書いたとおりです。基底クラス `base#(N * 2)` は、右辺が演算 `N * 2` の `vpiParamAssign` を持ちます。特殊化の typespec は、値の決まった基底クラスを返します。パラメータのあるクラスの中で宣言したクラスも定義は一つで、囲む特殊化ごとに typespec を持ちます。

**メンバー。** `vpiVisibility`、`vpiRandType`、`vpiConstantVariable`、`vpiAutomatic` はプロパティの宣言を、`vpiVisibility`、`vpiVirtual`、`vpiMethod`、`vpiAccessType` はメソッドの宣言を表します。本体がクラスの外にあるとき、`vpiAccessType` は `vpiExternAcc` です。宣言なしでクラスが持つメソッドは返しません。`vpi_handle(vpiClassDefn, member)` と `vpi_handle(vpiClassTypespec, member)` は、クラスへ戻ります。特殊化の static プロパティは変数そのもので、値を持ちます。static でないものの値は、オブジェクトの中にだけあります。

**名前。** メソッド、パラメータ、制約、static プロパティの完全な名前は `<クラス>::<名前>` です。特殊化では、`top.box#(7,byte)::one` のように、クラスを値とともに書きます。`vpi_handle_by_name` は、定義のメンバーを値のない名前で見つけ、特殊化の static プロパティも見つけます。

**制約。** `vpiConstraint` は制約ブロックをソースの順に返します。`extern` のものの位置は、プロトタイプの位置です。NULL からは、すべての定義の制約を返します。項目は、上の表の種類、分布、または単なる式です。soft のものの `vpiSoft` は 1 です。重みのない分布の項目は、重み 1 と `vpiEqualDist` を持ちます（18.5.3）。`default` の項目に `vpiValueRange` はありません。`unique {…}` の制約にはオブジェクトがありません。37 章にそのためのものがないからです。インラインの制約は返しません（37.31、詳細 3）。

**割り当て。** クラスの外の変数の `vpiAllocScheme` は、automatic なら `vpiAutomaticScheme`、そうでなければ `vpiOtherScheme` です（37.3.7）。

クラスのオブジェクトと、そのメンバーの値は、「クラスのオブジェクト」にあります。

### アサーション

*2026-12-24、推奨どおりの選択に対するメンテナーの常設の承認のもとで承認（[提案](../notes/vpi-object-model-proposal.ja.md)の V6 の、静的な前半）。「オブジェクトモデル」と「スコープ」に加わります。異なるときは、この節に従います。*

| オブジェクト | 一つ | 複数 | 条項 |
| --- | --- | --- | --- |
| `vpiAssert`、`vpiAssume`、`vpiCover`、`vpiRestrict` | `vpiProperty`、`vpiPropertySpec`、`vpiPropertyInst`、`vpiClockingEvent`、`vpiClockingBlock`、`vpiStmt`、`vpiElseStmt` | | 37.50 |
| `vpiExpectStmt` | `vpiPropertySpec`、`vpiStmt`、`vpiElseStmt` | | 37.73 |
| `vpiPropertyDecl` | `vpiPropertySpec` | `vpiPropFormalDecl`、`vpiVariables` | 37.51 |
| `vpiPropertyInst` | `vpiPropertyDecl`、`vpiDisableCondition` | `vpiArgument` | 37.51 |
| `vpiPropertySpec` | `vpiClockingEvent`、`vpiDisableCondition`、`vpiPropertyExpr` | | 37.52 |
| `vpiClockedProp` | `vpiClockingEvent`、`vpiPropertyExpr` | | 37.52 |
| `vpiCaseProperty` | `vpiCondition` | `vpiCasePropertyItem` | 37.52 |
| `vpiCasePropertyItem` | `vpiPropertyExpr` | `vpiExpr` | 37.52 |
| `vpiSequenceDecl` | `vpiExpr` | `vpiSeqFormalDecl`、`vpiVariables` | 37.53 |
| `vpiSequenceInst` | `vpiSequenceDecl` | `vpiArgument` | 37.54 |
| `vpiPropFormalDecl`、`vpiSeqFormalDecl` | `vpiTypespec`、`vpiExpr` | | 37.51、37.53 |
| シーケンスの中の式、`vpiSequenceInst`、仮引数 | | `vpiMatchItem` | 37.54 |
| `vpiMulticlockSequenceExpr` | | `vpiClockedSeq` | 37.56 |
| `vpiClockedSeq` | `vpiClockingEvent`、`vpiExpr` | | 37.56 |
| `vpiLetDecl` | `vpiExpr` | `vpiSeqFormalDecl`、`vpiExpr` | 37.57 |
| `vpiLetExpr` | `vpiLetDecl` | `vpiArgument` | 37.57 |

**どのアサーションか（37.49、39.3.1）。** `vpi_iterate(vpiAssertion, NULL)` は、設計のすべてのアサーション文（並行と即時）と、それらや `expect` 文が使うプロパティとシーケンスのインスタンスを返します。宣言の中のインスタンスは返しません。それ自身のアサーションに属さないからです。モジュール、インターフェース、プログラム、その他のスコープからは、その中にあるものを返しますが、下のインスタンスの中のものは返しません。`vpiConcurrentAssertion` は、そのスコープ自身が持つ並行アサーションを返します。`expect` 文は文であって、アサーションではありません。ラベルはアサーションの名前で、`vpi_handle_by_name` で見つかります。スコープではありません。ラベルのないアサーションの名前は NULL です。チェッカーのアサーションはまだ返しません。

**位置。** `vpiStartLine`、`vpiColumn`、`vpiEndLine`、`vpiEndColumn` は、アサーションやインスタンスが書かれた場所を、ラベルから最後の文字まで表します。

**プロパティ。** `vpiProperty` は、アサーションが宣言済みのプロパティだけを持つとき `vpiPropertyInst`、それ以外は `vpiPropertySpec` です。`disable iff` は、それを持つオブジェクトに属します。spec か、宣言に `disable iff` があるインスタンスです。`default disable iff` は、モジュールなどのインスタンスの `vpiDefaultDisableIff` です。

**クロック。** アサーションの `vpiClockingEvent` は、その先頭のクロックです。アサーションに書いたもの、使っている宣言に書いたもの、プロセスや既定の clocking から得たもののどれでもかまいません。後の二つ（プロセスと既定の clocking）では `vpiIsClockInferred` が 1 です。`vpiClockingBlock` は、クロックの元の clocking ブロックです。`vpiPropertySpec` は、クロックで始まるときだけ clocking event を持ちます。イベント `@(cb)` は、clocking ブロックそのものです。

**演算。** シーケンスとプロパティは、Annex M の `vpiOpType` を持つ演算です。`a ##1 b ##2 c` は、`a` の後の `b` の遅延の、さらに後の `c` の遅延です。遅延と繰り返しの範囲は、ほかのオペランドの後に続くオペランドです。書いたとおりの式で、一つの数なら一つ、範囲なら二つです。`$`、`*`、`+` で終わりがないところは、上限のない定数になります。`vpiOpStrong` は、strong と書いた演算子やシーケンスで 1、それ以外で 0 です。文の種類によってシーケンスが strong や weak になるところ（16.12.2）でも 0 です。シーケンスやプロパティの演算に `vpiDecompile` はありません。オペランドが式なら、その式にはあります。

**複数のクロック（37.56）。** 自分のクロックを持つシーケンスは `vpiMulticlockSequenceExpr` で、クロックが一つの部分ごとに `vpiClockedSeq` を持ちます。したがって、先頭のクロックが一つだけのものは、部分も一つです。二つの部分の間の `##0` や `##1` は両者をつなぐもので、オブジェクトはありません。プロパティの中のクロックは `vpiClockedProp` になります。

**match item と strong。** 式が指す名前は、どこで使っても一つのオブジェクトです。一致したときに実行する項目と `vpiOpStrong` は一つの場所に属するので、そこの式は別のオブジェクトになります。`vpi_compare_objects` は、それを名前のオブジェクトと等しいとします。

**宣言。** 宣言は、インスタンスが与えるものの代わりに仮引数を置いて、自分自身を表します。仮引数を指すオペランドは、`vpiPropFormalDecl` か `vpiSeqFormalDecl` です。引数の向きは、ローカル変数の引数でなければ `vpiNoDirection` です。`vpiExpr` は既定値です。`vpiVariables` は、本体の変数を返します。

**let（37.57）。** `let` を使うオペランドは `vpiLetExpr` です。引数は、宣言の式の中で仮引数の場所にあるもので、既定値も含みます。式がすべての仮引数を使っていないときは、引数がありません。`vpiLetExpr` の値はその式の値なので、式が演算のときは V8 が必要です。

### アサーションのコールバックと制御

*2026-12-24、推奨どおりの選択に対するメンテナーの常設の承認のもとで承認（[提案](../notes/vpi-object-model-proposal.ja.md)の V6 の後半）。「アサーション」と、[ASSERTION_COVERAGE_SPEC](ASSERTION_COVERAGE_SPEC.ja.md) の「アサーションの制御」に加わります。*

**アサーションの出来事を知る 2 つの方法（39.4）。** `vpi_register_assertion_cb` は、一つのアサーション文にコールバックを置きます。`vpi_register_cb` は、表 20-8 の理由のうち名前に `Sys` を含むもので、アサーションシステムにコールバックを置きます。どちらも `vpi_remove_cb` に渡せるハンドルを返します。

| アサーションに置くコールバックの理由 | いつ | `attemptStartTime` | 詳細 |
| --- | --- | --- | --- |
| `cbAssertionStart` | 試行が始まる | あり | |
| `cbAssertionSuccess`、`cbAssertionVacuousSuccess` | 試行が成功する。空虚でない成功と、空虚な成功（16.14.8） | あり | |
| `cbAssertionFailure` | 試行が失敗する | あり | `failExpr` |
| `cbAssertionDisabledEvaluation` | `disable iff` が試行を終わらせる | あり | |
| `cbAssertionStepSuccess`、`cbAssertionStepFailure` | ステップを有効にした試行が、クロックイベントで進む。どちらの理由で置いても、両方で呼ばれる | あり | `step` |
| `cbAssertionKill` | `vpiAssertionKill` か `$assertkill` が試行を終わらせる。試行ごとに 1 回 | なし | |
| `cbAssertionLock`、`Unlock`、`Enable`、`Disable`、`Reset`、アクションの 6 つ | 制御が、このアサーションを名指しして届く | なし | |

**対象になるオブジェクト。** 並行と即時のアサーション文は、すべての理由を受け付けます。`vpiPropertyInst` と `vpiSequenceInst` は、開始、成功、失敗を受け付けます。対応しているのは、クロックと無効化の条件を除いて、そのインスタンスがアサーションのプロパティの全体であるときです。このとき、インスタンスの試行はアサーションの試行です。空虚な成功は、インスタンスにはその理由がないので伝えません。宣言の中のインスタンスは受け付けますが、始まることはありません（39.4.2）。プロパティの一部でしかないインスタンスは、kirimasim がそれだけの試行を持たないので、エラーで断ります。

**コールバックを呼ぶとき。** 並行アサーションのコールバックは、Observed 領域で、試行のアクションより前に呼びます。即時アサーションのものは文を実行したときに、遅延アサーションの結果は報告が成熟したときに呼びます。取り消された遅延の結果（16.4.2）は伝えません。`cb_time` は出来事の時刻です。グローバルクロックの次のティックを読む関数を持つアサーションでは、コールバックはそのティックで呼び、`cb_time` は出来事の時刻のままです（39.4.2.1）。コールバックの中では、システムタスクにできることができ、コールバックを足したり取り除いたりもできます。出来事の途中で置いたものは、次の出来事から呼ばれます。

**失敗した式。** `failExpr` は、試行の最後のクロックイベントで成り立たなかった式です。そこで複数の式を読むときは、成り立たなかったうちの最後の式です。否定したプロパティのように、一つの式では決まらないときは、成り立ったうちの最後の式です。式がなければ、プロパティです。

**ステップ。** `vpi_control(vpiAssertionEnableStep, assertion, start, vpiAssertionClockSteps)` は、`start` に始まる試行のステップを有効にします。試行が始まる前でも後でもかまいません。ステップは、読んだ式を示します。成り立った式が先で、失敗したときは、成り立たなかった式が最後です。状態の番号は、0 が始点、1 が成功、ほかの番号が試行の残りです。同じ残りは、一回の実行の中で同じ番号です。番号にそれ以上の意味はなく、版によって変わることがあります。試行が何も読まず、状態も変わらないクロックイベントは、ステップになりません。

**制御（39.5）。** どの制御も、20.11 の制御タスクと同じことをし、カーネルの同じ場所を通ります。

| 制御 | 一つのアサーション | アサーションシステム | タスク |
| --- | --- | --- | --- |
| ロックと解除 | `vpiAssertionLock`、`Unlock` | `vpiAssertionSysLock`、`SysUnlock` | `$assertcontrol` 1、2 |
| オンとオフ | `vpiAssertionEnable`、`Disable` | `vpiAssertionSysOn`、`SysOff` | `$asserton`、`$assertoff` |
| 中止 | 試行の開始時刻を付けた `vpiAssertionKill` | `vpiAssertionSysKill` | `$assertkill` |
| アクション | `vpiAssertionDisablePassAction` など 6 つ | `vpiAssertionSysDisablePassAction` など 6 つ | `$assertpassoff` など |
| リセット | `vpiAssertionReset` | `vpiAssertionSysReset` | なし |
| 終了 | なし | `vpiAssertionSysEnd` | なし |

- **範囲。** システムの制御は、NULL かスコープを取ります。スコープは、その中と、その下のインスタンスにあるアサーションを指します。
- **届く種類。** 引数のない `$assertoff` が届く種類です。並行、単純な即時、2 種の遅延に届き、`expect` と違反の報告には届きません。
- **中止。** `vpiAssertionKill` は一つの試行を終わらせ、アサーションはオンのままです。`vpiAssertionSysKill` は、`$assertkill` と同じく、すべての試行を終わらせてアサーションをオフにします。
- **リセット。** 試行を伝えずに捨て、アサーションとそのアクションをすべてオンにします。システムのリセットは、ステップのコールバックも取り除きます。ロックされたアサーションのものも含みます。
- **終了。** 試行を捨て、すべてのコールバックを取り除き、アサーションをオフのままにします。その後の制御は効きません。スコープを指定した終了は、そこのアサーションだけを終わらせます。
- **ロック中。** ロックされたアサーションは、解除と終了のほかの制御を無視します。
- **早すぎる制御。** 一つのアサーションの制御は、`cbAssertionSysInitialized` のコールバックが戻るまで、エラーで断ります（39.5.2）。

**制御を伝える相手（表 20-8）。** 一つのアサーションの制御と、リストのある制御タスクは、届いたアサーションのそれぞれに伝えます。スコープのないシステムの制御と、リストのない制御タスクは、システムに 1 回伝えます。リストのある `$assertkill` は、アサーションに、中止した試行、`cbAssertionReset`、`cbAssertionDisable` の順で伝えます。

**実行の流れ。** `cbAssertionSysInitialized` は `cbStartOfSimulation` の後に来ます。アプリケーションがアサーションをオフにしていなければ、続いて `cbAssertionSysOn` が来ます。`cbAssertionSysEnd` は `cbEndOfSimulation` の後に来ます。ただし、先に `vpiAssertionSysEnd` があったときは来ません。その後の登録はエラーになります。

**まだないもの。** checker のアサーションにはオブジェクトがないので、コールバックも、ハンドルによる制御もありません。

### 文のコールバック

*2026-12-24 承認（推奨案をすべて承認するという指示による。[提案](../notes/vpi-running-objects-proposal.ja.md)の V7a）。*

`vpi_register_cb` は、38.36.1 の次の理由を受け付けます。どの文を対象にするかは、登録のときに、渡したオブジェクトで決まります。対象の文がいくつあっても、コールバックは一つ、ハンドルも一つです。

| 理由 | いつ呼ぶか | 登録に渡すオブジェクト | 呼び出しの `obj` | `value` |
| --- | --- | --- | --- | --- |
| `cbStmt` | 文を実行する直前 | 文、プロセス、スコープ、インスタンス | その文 | NULL |
| `cbForce`、`cbRelease` | `force` や `release` を実行した後 | その文、変数やネットの全体、ネットのビット。NULL なら設計のすべて | その文 | 左辺の値 |
| `cbAssign`、`cbDeassign` | 手続き的な `assign` や `deassign` を実行した後 | その文、または変数の全体 | その文 | 左辺の値 |
| `cbDisable` | `disable` が、名指したものの動作を終わらせた後 | 名前付きブロック、タスク、関数。または、その中にあるシステムタスクやシステム関数の呼び出し | 登録したオブジェクト | NULL |
| `cbValueChange` | イベントを起動した後 | `->` や `->>` の文 | その文 | NULL |

**スコープに含まれる文（38.36.1.3）。** プロセスやスコープへのコールバックは、その中のブロックも含めて、すべての文について呼ばれます。インスタンスへのコールバックは、下位のインスタンスの文では呼ばれません。ルーチンとクラスの文は、どこから呼ばれても、そのルーチンやクラスのものです。モジュールへのコールバックは呼び出しの文について、ルーチンへのコールバックはルーチンの中の文について呼ばれます。クラスの文はクラスの定義に属し、一つのコールバックがすべての特殊化について呼ばれます。

**順序。** 文のコールバックは、その中にある文のコールバックより先に呼ばれます。コールバックは、文を実行するプロセスの中で動きます。ある文のコールバックの中で同じ文に登録したコールバックは、次の実行から呼ばれます。コールバックがシミュレーションやそのプロセスを終わらせたときは、その文を実行しません。

**ループ（表 38-6）。**

| ループ | いつ呼ぶか |
| --- | --- |
| `while` | 条件を評価する直前のたびに |
| `for` | 見出しを評価する前と、その後は、繰り返しごとに増分の式を評価する前 |
| `repeat`、`forever` | 始めと、2 回目以降の繰り返しの前 |
| `do`-`while` | 始めと、条件を評価する直前のたびに（表には載っていない） |
| `foreach` | 始めの一度だけ（表には載っていない） |

`for` の見出しにある代入は、それ自身が一つの文です。

**プロセスを起動するイベント制御。** `always @(posedge clk)` の `@` は文です。プロセスは、シミュレーションの開始からそこで待っています。それまでに登録したコールバックは、開始時に一度呼ばれ、その後はプロセスがそこへ戻るたびに呼ばれます。

**左辺。** 信号へのコールバックは、左辺がその信号と共通のビットを持つ文について呼ばれます。連結の値は、すべての部分をつないだ値です。値の形式は、`cbValueChange` と同じく登録に従います。`vpi_put_value` による force は文ではないので、呼ばれません。

**受け付けないもの。** 種類の違うオブジェクト、変数のビット選択（38.36.1）、その理由が起こらない文への登録は、理由を示して失敗します。

**実行。** 生成コードは、文ごとに止まることができません。そのため、これらのコールバックが初めて登録されると、残りの実行はすべて VM が行います。VM では、コールバックのある命令だけに費用がかかります。

**まだ提供しないもの。** `randcase` と `randsequence` の中の文にはオブジェクトがないので、コールバックもありません。

### スレッドとフレーム

*2026-12-24 承認（推奨案をすべて承認するという指示による。[提案](../notes/vpi-running-objects-proposal.ja.md)の V7b）。*

スレッドは、今あるプロセスです。`initial`、`always`、`final` の手続きか、`fork` の分岐です（37.44）。フレームは、スレッドが入り、まだ出ていないスコープです（37.43）。次は、`$show` で止まったときの例です。

```
initial begin : main            スレッド ─ vpiOrigin ─▶ begin : main
  automatic int a = 1;            │
  t(a + 1);                       ├─ initial のフレーム        vpiStmt ─▶ begin : main
end                               ├─ main のフレーム {a = 1}   vpiStmt ─▶ t(a + 1);
task automatic t(input int b);    └─ t のフレーム    {b = 2}   vpiStmt ─▶ $show;      （vpiActive）
  $show;
endtask
```

**フレームを持つもの。** すべての手続き、タスク・関数・メソッドの呼び出しのそれぞれ、名前か宣言のあるブロックです。`for` や `foreach` の変数のスコープも含みます。名前も宣言もないブロックは、スコープではないので、フレームを持ちません。そのため、`fork` の分岐がそうしたブロックや一つの文のとき、そのスレッドは、スコープに入るまでフレームを持ちません。

| 元 | 関係 | 得られるもの |
| --- | --- | --- |
| NULL | `vpi_iterate(vpiThread, …)` | すべてのスレッド |
| NULL | `vpiFrame` | 実行中のスレッドの、最も内側のフレーム。なければ NULL |
| スレッド | `vpiParent`、`vpi_iterate(vpiThread, …)` | それを作ったスレッド（まだあれば）と、それが作ったスレッド |
| スレッド | `vpiOrigin` | 本体の最も外側の文 |
| スレッド | `vpiFrame` | 最も内側のフレーム |
| フレーム | `vpiThread`、`vpiParent` | そのスレッドと、一つ外側のフレーム |
| フレーム | `vpiOrigin` | そのフレームを起動した呼び出し、またはそのブロック。手続きでは、それを持つインスタンスか generate のスコープ |
| フレーム | `vpiStmt` | その中で実行中の文、または待っている文。内側に別のフレームがあれば、それを起動した呼び出しかブロック。フレームが始まるときと終わるときは、ブロックならそのブロック自身、手続きとルーチンなら NULL |
| フレーム | `vpi_iterate(vpiAutomatics, …)` | その automatic 変数、イベント、イベントの配列。宣言の順で、引数と、関数の結果の変数も含む |
| automatic 変数 | `vpiFrame` | そのフレーム |

`vpiActive` は、実行中のスレッドと、各スレッドの最も内側のフレームで 1 です。

**スレッドがある期間。** 手続きは、シミュレーションの開始から、どれかを実行する前からスレッドです。`final` の手続きは、実行を始めたときからです。手続きのフレームは、実行とともに始まります。起動条件のリストで待つことから始まる手続きでは、シミュレーションの開始とともに始まります。`fork` の分岐は、`fork` を実行したときからスレッドです。終わったスレッドが作ったスレッドには、親がありません。

**automatic 変数。** フレームの変数は、宣言と同じ型、名前、プロパティを持ちます。`vpiHasActual` は 1、`vpiAllocScheme` は `vpiAutomaticScheme` です。値と、そのビット、要素、メンバを読み出せます。`vpiNoDelay` で書き込むこともできます。`ref` 引数は、それが参照する変数です。`vpi_handle_by_name` で得られる宣言だけでは、値がありません（37.3.8）。値変化のコールバックと、遅延のある書き込みは受け付けません（37.43 の詳細 2 と 3）。

**コールバック（38.36.1）。** 呼び出しの `obj` はスレッドかフレームで、`value` は NULL です。

| 理由 | いつ呼ぶか | 登録に渡すオブジェクト |
| --- | --- | --- |
| `cbStartOfThread` | スレッドができた後、実行を始める前 | NULL |
| `cbEnterThread` | 止まっていたスレッドが再開するとき。最初の実行では呼ばない | すべてなら NULL、またはスレッド |
| `cbEndOfThread` | スレッドが終わるとき。そのフレームが終わった後 | すべてなら NULL、またはスレッド |
| `cbStartOfFrame` | スコープの宣言を初期化した後、最初の文の前 | NULL |
| `cbEndOfFrame` | スコープを出るとき。変数はまだ読める | すべてなら NULL、またはフレーム |
| `cbEndOfObject` | スレッドやフレームが終わるとき。上のコールバックの後 | スレッドかフレーム |

飛び越しの文、`return`、`disable` でいくつものスコープを出るときは、内側のフレームから順に終わります。`disable` がスレッドを終わらせるときは、それぞれのフレームが先に、スレッドが後に終わります。スレッドは、それが作ったスレッドより先に終わります。

**ハンドル。** スレッドとフレームは、どの経路で得ても、それぞれ一つのハンドルを持ちます。終わると、そのハンドル、その変数や変数の一部のハンドル、それらのイテレータは無効になり、操作は理由を示して失敗します。同じ値のハンドルが再び使われることはありません。

**実行。** アプリケーションがスレッドかフレームを尋ねるか、これらのコールバックを登録するまでは、何も記録しません。その後は、文のコールバックと同じく、残りの実行をすべて VM が行います。

**提供しないもの。** アンパック構造体型の automatic 変数は、一覧に出ません。動的配列、キュー、連想配列の要素や、クラスのプロパティを参照する `ref` 引数には、値がありません。実行中のスレッドの値変化のコールバックの中で初めて尋ねたときは、そのスレッドのフレームは、スレッドが次に止まったときに分かります。ユーザー定義の解決関数の呼び出しには、フレームがありません。

### クラスのオブジェクト

*2026-12-25 承認（推奨案をすべて承認するという指示による。[提案](../notes/vpi-running-objects-proposal.ja.md)の V7c）。*

クラスのオブジェクト（`vpiClassObj`）は、作られてから、メモリ管理が回収するまで存在します（37.33）。アプリケーションは、クラス変数からたどります。

```
top.p（宣言は Packet）── vpiClassObj ──▶ オブジェクト ── vpiClassTypespec ──▶ LinkedPacket
   │                                       │
   └─ vpiClassTypespec ──▶ Packet          └─ vpiVariables ──▶ Packet のメンバー、続いて LinkedPacket のメンバー
```

| 元 | 関係・プロパティ | 得られるもの |
| --- | --- | --- |
| クラス変数 | `vpiClassObj` | 今指しているオブジェクト。null なら NULL |
| オブジェクト、クラス変数 | `vpiObjId` | このオブジェクトが生きている間、ほかのオブジェクトが持たない番号。null の変数では 0。`vpi_get` は 32 ビットに収まる間だけ、`vpi_get64` は常に返します |
| オブジェクト | `vpiClassTypespec` | 作られたときのクラス |
| オブジェクト | `vpiVariables`、`vpiNamedEvent`、`vpiNamedEventArray`、`vpiMethods`、`vpiConstraint`、`vpiParameter`、`vpiInternalScope` | メンバー。static のものも含みます。最も上の基底クラスのものから並びます。派生クラスが宣言し直したメソッドと制約は、派生クラスのものを一度だけ返します（8.20、18.5.2）。宣言し直したプロパティは別のものなので、両方を返します（8.14） |
| オブジェクト | `vpiVirtualInterfaceVar` | 仮想インターフェース。配列は要素ごとに返します（37.33 の詳細 7） |

**メンバー。** static でないプロパティは、このオブジェクトの変数です。型、名前、性質は宣言のとおりで、`vpiHasActual` は 1、`vpiAllocScheme` は `vpiDynamicScheme` です。フルネームはありません（37.17 の詳細 25）。`vpiIsRandomized` は、`rand_mode` で有効なままかどうかを示します（配列では、配列自身のモード）。制約の `vpiIsConstraintEnabled` は、`constraint_mode` について同じことを示します（18.8、18.9）。値と、そのビット、要素、メンバーは読めます。`const` のプロパティでなければ、`vpiNoDelay` で書けます。遅延のある書き込みは拒みます。static のプロパティは変数そのもので、フルネームを持ちます。

**名前。** `vpi_handle_by_name` は、`top.p.id` や `top.p.next.id` のように、クラス変数の先にあるメンバーを見つけます（37.33 の詳細 9）。名前の意味は、変数を宣言したときのクラスが決めます（8.15）。得られるのは、呼び出したときに変数が指しているオブジェクトのメンバーです。後で変数が変わっても、そのオブジェクトのもののままです。変数が null の間は、見つかりません。

**接頭辞（37.61）。** `vpiPrefix` は、ソースの中か、`vpi_handle_by_name` に渡した名前の中で、名前の前にあるクラス変数、仮想インターフェース、クロッキングブロックを返します。それがないときと、オブジェクトからたどったメンバーでは、NULL です。クラス変数や仮想インターフェースの先では、`vpiAllocScheme` は接頭辞のものと同じで、`vpiHasActual` は接頭辞が何かを指している間 1 です。このメンバーの `vpiParent` も接頭辞です（37.17 の詳細 26）。`a[i].m` のように、添字が実行時に決まるときは、`vpiHasActual` をまだ提供しません。仮想インターフェースを通して呼ぶタスクと関数は、この接頭辞を持つ `vpiTaskCall` と `vpiFuncCall` で、メソッドの呼び出しではありません。

**コールバック（38.36.1）。** 呼ばれるときの `obj` はオブジェクトで、`value` は NULL です。

| 理由 | いつ | 登録するときのオブジェクト |
| --- | --- | --- |
| `cbCreateObj` | このクラスのオブジェクトが作られたとき。コンストラクタが戻った後か、オブジェクトを添えた `new` で複写した後 | クラス typespec |
| `cbReclaimObj` | オブジェクトが回収される直前。メンバーはまだ読めます。`time` は NULL | クラス typespec か、オブジェクト |
| `cbEndOfObject` | 同じとき、上のコールバックの後 | オブジェクト |
| `cbValueChange` | プロパティの値が変わったとき | 値を一つ持つプロパティ（文字列を除く）か、オブジェクトの中のクラス変数 |

クラス typespec は、ちょうどそのクラスとして作られたオブジェクトを表します。派生クラスのオブジェクトは含みません。一つのオブジェクトやそのプロパティへのコールバックは、オブジェクトとともに終わります。

**回収されるとき。** ハンドルは、オブジェクトを生かしておきません（37.3.8）。設計がもう指していないオブジェクトは、いつかの回収でなくなります。既定では、メモリが育ったときにだけ回収します（[UNSPECIFIED_BEHAVIOR](UNSPECIFIED_BEHAVIOR.ja.md) の J10）。そのため、小さな設計は、一つも回収しないまま終わることがあります。シミュレーションの終わりに残っているオブジェクトについては、知らせません。`--collect=every-safe-point` は安全点ごとに回収するので、設計が手放した後、すぐに知らせが届きます。コールバックが戻ると、オブジェクト、メンバー、その部分のハンドルと、それらのイテレータは無効になります。操作は、理由を付けて失敗します。そのハンドルの値は、二度使いません。

**実行。** アプリケーションがオブジェクトを求めるか、これらのコールバックを登録するまで、何も記録しません。生成したコードは、そのまま実行を続けます。

**まだないもの。** パックされていない構造体のプロパティは、一覧に出ません。接頭辞のある式は、ソースの中の位置では値を持ちません。値を持つのは、実行中の呼び出しの引数だけです。

### 待っているプロセス

*2026-12-25 承認（推奨案をすべて承認するという指示による。[提案](../notes/vpi-running-objects-proposal.ja.md)の V7d）。*

`vpi_iterate(vpiWaitingProcesses, …)` は、呼び出した時点で同期のオブジェクトを待っているスレッドを返します。`vpi_iterate(vpiMessages, …)` は、メールボックスの中身を返します。

```
             vpiWaitingProcesses                          vpiMessages
イベント ──────────┐                        メールボックス ─────────────▶ メッセージ 1、メッセージ 2、…
セマフォ ──────────┼──▶ スレッド、スレッド、…  （オブジェクト）              get が取り出す順
メールボックス ────┘
```

| 元 | 関係 | 得られるもの |
| --- | --- | --- |
| 名前付きイベント | `vpiWaitingProcesses` | そのイベントの次の `->` が起こすか、条件を調べるスレッド。`@e`、`@(e or f)`、`@(e iff c)`、`wait (e.triggered)`、`wait_order`、`@e` の付いた代入、起動条件のリストに `e` を持つ手続きです（37.27 の詳細 1） |
| セマフォのオブジェクト | `vpiWaitingProcesses` | `get` で待つスレッド（37.33 の詳細 3） |
| メールボックスのオブジェクト | `vpiWaitingProcesses` | `get` と `peek` で待つスレッド。満杯なら、`put` で待つスレッド（37.33 の詳細 3） |
| メールボックスのオブジェクト | `vpiMessages` | メッセージ（37.33 の詳細 4） |

スレッドは、上の「スレッドとフレーム」のものと同じです。待つスレッドがないとき、メールボックスが空のとき、イベントが null のとき、セマフォでもメールボックスでもないオブジェクトのときは、反復するものがないので、`vpi_iterate` はエラーなしで NULL を返します。待っている間に `disable` や `process::kill` で終わったスレッドは、もう待っていません。イベント制御を持つノンブロッキング代入が待つものは、スレッドではありません。一つのオブジェクトを待つスレッドの並び順は、決めていません。

**イベントへの代入の後。** 別のイベントを代入したイベント変数は、そのイベントを表します（15.5.5.1）。どちらの名前からも、同じスレッドが得られます。

**メッセージ。** メッセージは、メールボックスを宣言した型の変数です。値、typespec、ビットを読めます。ソースには、それを入れているものの名前がないので、名前も添字も親もありません。ハンドルは、次に `get` が取り出すものから数えた、メールボックスの中の位置を表します。そのため `get` の後は、その位置に移ってきたメッセージの値になります。そこに何もなければ、キューの終わりを越えた要素と同じく、型の既定値になります（7.4.5）。

**まだないもの。** 整数型でないメッセージ（クラスハンドル、文字列、実数、アンパック構造体など）は、理由を付けて拒みます。メールボックスにはメッセージの型が要るので、型を書かない `mailbox` は設計の側で未対応です。メッセージへの書き込みと、値変化のコールバックはできません。

### モジュールパス、タイミングチェックとその遅延（P6 の M7）

*2026-12-06、推奨どおりの選択に対するメンテナーの常設の承認のもとで承認（[M7 の提案](../notes/p6-vpi-delays-proposal.ja.md)の 2〜4 節。規則の全体はそこにあります）。この節と提案が異なるときは、この節に従います。オブジェクトは M7 の段階 1 で、`vpi_get_delays` は段階 2 で実装しました（2026-12-06、[記録](../notes/p6-vpi-delays-execution.ja.md)）。`vpi_put_delays` は、モジュールパスへのものを段階 3 で、タイミングチェックへのものを段階 4 で実装し（同じ日、同じ記録）、M7 を終えました。*

**オブジェクト。** 反映が有効なとき（VPI ライブラリを読み込んだとき、または DPI の context import があるとき）、各モジュールインスタンスは `vpi_iterate(vpiModPath, instance)` でパスの宣言を、`vpi_iterate(vpiTchk, instance)` でタイミングチェックを、ソースの順に与えます（37.39、37.40）。1 つの `vpiModPath` のオブジェクトは、書いたとおりの 1 つの宣言を表し、その端子をすべて持ちます。`vpiModPathIn`、`vpiModPathOut`、`vpiModDataPathIn` は、型 `vpiPathTerm` の端子を反復します。`vpiTchk` は、`vpiTchkRefTerm` と `vpiTchkDataTerm` で型 `vpiTchkTerm` の端子を、`vpiTchkNotifier` で通知の変数を与えます。端子は `vpiExpr` で、それが指すネット、またはその 1 ビットを与えます。部分選択など、ほかの形のときは書いたとおりの式を与えます。プロパティは提案の 2 節のとおりです。パスの型、極性、データの極性、`vpiModPathHasIfNone`（`ifnone` で宣言したパスで 1）、パスの端子の方向とエッジ、チェックの型とその端子のエッジです。エッジ感応パスのデータソースは、それが指すポートの方向を与え、ポートでないネットを指すときや式のときは `vpiNoDirection` を与えます（段階 1 で常設の承認により決めました）。`vpiCondition` は、モジュールパスの条件、またはチェックの端子の条件を与えます。無条件のパスと `ifnone` のパスには条件がありません。`vpiDelay` は、パスの遅延を書いたとおりの式、または式の並びで与え、チェックでは限界を与えます。`vpi_iterate(vpiExpr, check)` は、チェックの引数を順に与えます。イベントは端子として、ほかは式として返ります（37.40。これらの式は P5 の V8d から）。インタフェースの中の specify ブロック、`vpiName`、`vpiFullName` は、理由を付けて失敗します。`--timing-checks=off` ではチェックを下ろさないので、チェックのオブジェクトはありません。`--negative-timing-checks=on` では、チェックの端子は遅延信号ではなく、書いたとおりのネットを指します。

**最上位の変数出力（O12、38.10、38.32）。** 変数出力で終わるパスの遅延は、値がインスタンスから出るときに適用します。受け側の接続がない最上位ポートにはその転送がありません。そのため実行時の行がないパスでは、遅延の読み書きはともに失敗し、転送先がない旨を伝えます。モジュール内で変数が駆動されていても起こります。宣言したパスは引き続き見えます。接続のある出力とネット出力の規則は変わりません。

**`vpi_get_delays` と `vpi_put_delays`**（38.10、38.32）の、モジュールパスとタイミングチェックでの規則です。ほかのオブジェクトと `mtm_flag` は[後述](#遅延)します。`time_type` は、オブジェクトのモジュールの時間単位の `vpiScaledRealTime` か、全体の精度の刻みの `vpiSimTime` です。パスは 1、2、3、6、12 個の遅延を取ります。*n* 個読むと 30.5.1 の順の 12 の遷移の最初の *n* 個になり、*n* 個書くと、*n* 個の値を持つ宣言と同じように 12 個を設定し、宣言の端子のすべての組に入れます。`pulsere_flag` を付けると、各遅延に reject と error の限界が刻みで付きます。百分率は、それ以上の最小の整数の刻みとして読みます。遅延だけを書くと、限界は時間として保ちます。チェックは限界の数だけ値を取ります（1 つ。`$setuphold`、`$recrem`、`$fullskew`、`$nochange` は 2 つで、`$nochange` の 2 つはオフセットです）。値は、O11 と O14 が変える前の、ソースに書いたとおりに読みます。書き込みは、実行が書いたとおりに使う値、つまり負でない値と、`$nochange` の開始のオフセットならどの値も、`--negative-timing-checks=on` では `$setuphold` と `$recrem` の限界ならどの値も受け付けます（後者は P6 の M6 の手順 2b から）。遅延線（SIR_SPEC.md、P6 の M6 の手順 2b）を持つインスタンスのチェックへ書くと、カーネルがそのインスタンスの O14 を解き直します。解が最大の時刻を超えるときは、書き込みは理由を付けて失敗し、何も変えません。出力をモジュールの中のどのドライバも駆動しないパスは、遅らせるものがないので（O12）、その遅延の読み書きは理由を付けて失敗します。実行はパスの行を `cbEndOfCompile` のあとに作るので、パスの遅延はシミュレーションの開始から与え、それより前の呼び出しは理由を付けて失敗します。チェックの限界はコンパイルの終わりから与えます（どちらも段階 2 で常設の承認により決めました）。`append_flag`、`vpiSuppressTime`、`cbReadOnlySynch` での書き込みは、理由を付けて失敗します。P6 の M6 の手順 2b までは、O14 が遅延した信号を解いたチェックへの書き込みも失敗しました。確かめることはすべて、何かを書いたり変えたりする前に確かめます。書いたものは、その後に予定するパスの遷移と、その後にチェックが評価するイベントに効きます（UNSPECIFIED_BEHAVIOR の M7）。

**`vpi_user.h`** に、`s_vpi_delay`、`p_vpi_delay`、2 つのルーチン、M7 が実装する附属書 K の番号を加えます。slice 3 と同じく新しく書き起こし、コンパイル時に規格と照合します。

**M7 の外：** `append_flag`。ほかのオブジェクトの遅延と `min:typ:max` は P5 の V8d で（[後述](#遅延)）、モジュール間のパスは V7e で加わりました（[後述](#モジュール間のパス)）。

### モジュール間のパス

*2026-12-24 承認（推奨案をすべて承認するという指示による。[提案](../notes/vpi-running-objects-proposal.ja.md)の V7e）。*

`vpi_handle_multi(vpiInterModPath, from, to)` は、output か inout のポートから、それがつながる input か inout のポートまでのパスを返します（37.37、38.22）。どちらもポートのビットでもかまいません。`vpi_iterate(vpiPort, path)` は、二つのポートを返します。同じパスをもう一度尋ねると、同じハンドルが得られます。

```
   module a                 module top                module b
┌────────────┐                                     ┌───────────┐
│  output y ─┼──────────────── net n ──────────────┼─ input x  │
└────────────┘                                     └───────────┘
      from ──────────────  vpiInterModPath  ────────────▶ to
```

**パスを持つポート。** パスが通るのは、ポートと、ポートがつなぐネットと変数だけです。階層は上にも下にもたどります。代入、ゲート、スイッチ、alias、複製は通りません。変数は、ポートの向きにだけ通ります。`from` の各ビットが、`to` の同じ位置のビットに届く必要があります。接続がビットを入れ替えるときは、一つずつのビットの間にパスがあります。

| 尋ねたもの | 答え |
| --- | --- |
| つながっていないポート、または同じポート | NULL。エラーではない |
| `from` が input、`to` が output、または幅が違う | エラー（38.22） |
| unpacked の型のポート | エラー。それ自身のパスを持たない |

**遅延（38.10、38.32）。** パスは、立ち上がり、立ち下がり、ターンオフの 2 個か 3 個の遅延を、シミュレーションの開始から持ちます。`pulsere_flag` を付けると、それぞれに reject と error の限界が付きます。SDF ファイルの `INTERCONNECT` と `PORT` が書くものと同じ遅延で（32.4.4）、`to` の中にあるポートの遅延もいっしょに書きます。時間の単位は、`to` のモジュールのものです。限界を付けない書き込みは、限界を変えません。百分率のままのものも、そのままです。

| | `--vpi-delays` なし | あり、または `$sdf_annotate` を呼ぶ設計 |
| --- | --- | --- |
| `vpi_get_delays` | どのパスも 0 | パスの遅延 |
| `vpi_put_delays` | オプションの名前を挙げたエラー | ネットの次の変化から効く |
| inout ポートがつなぐネットで、ほかのドライバと並ぶ、遅延のある 3 状態ゲート | ポートと外のネットは一つのネットなので、最初の出力まで何も出さない（z） | 二つのネットはネットワークになるので、それまで x を出す（VALUE_SEMANTICS.md の 5.3 節） |

オプションを付けても、次の場合の `vpi_put_delays` は、理由を示して失敗します。

- `to` の中の何かがネットを駆動するので、ポートが外のネットと一つのネットになっている（23.3.3）。
- `to` が `wire` か `tri` のネットではない、配列である、複数の名前からなる、または連接につながる。
- スイッチがそのネットを別のネットにつなぐ、または別の種類のネットがそれと一つになっている。

パスのビットごとに遅延が違うとき、パス全体を読むとエラーになります。ポートの二つのビットの間のパスから、それぞれの遅延を読めます。

### 遅延

*2026-12-25 承認（推奨案をすべて承認するという指示による。[提案](../notes/vpi-values-proposal.ja.md)の V8d）。*

`vpi_get_delays` と `vpi_put_delays`（38.10、38.32）は、次のオブジェクトに使えます。

| オブジェクト | 読み出し | 書き込み | 遅延の数 |
| --- | --- | --- | --- |
| モジュールパス（37.39） | シミュレーションの開始から | シミュレーションの開始から | 1、2、3、6、12 |
| タイミングチェック（37.40） | できる | できる | 限界の数 |
| モジュール間のパス（37.37） | シミュレーションの開始から | `--vpi-delays` を付けたとき | 2 か 3 |
| input と inout のポート、そのビット（37.13） | シミュレーションの開始から | `--vpi-delays` を付けたとき | 2 か 3 |
| プリミティブ（37.35） | できる | `--vpi-delays` を付けたとき、シミュレーションの開始から | 読み出しは 1〜3、書き込みは 2 か 3 |
| ネット、継続的代入、そのビット | できる | できない | 1〜3 |
| 遅延制御 | できる | できない | 1 |

`$sdf_annotate` を呼ぶ設計では、オプションがなくても書けます。ほかのオブジェクトでは、理由を付けて失敗します。

**`mtm_flag`（11.11）。** 遅延、reject の限界、error の限界のそれぞれが、最小、標準、最大の三つの値を取ります。実行は `--mintypmax` が選んだものを使い、フラグのない読み出しもそれを返します。

| ソースの書き方 | 三つの値 |
| --- | --- |
| `1:2:3`。括弧の中、パラメーターや `specparam` の名前の先、型変換の中でもよい | 1、2、3 |
| 一つの値（`defparam` の値も含む） | 同じ値を三つ |
| `(1:2:3) * 2` のように、そのような遅延を含む式 | 実行の値を三つ |

フラグを付けた書き込みは三つの値を保ち、実行は選んだものを使います。その後のフラグのない書き込みと `$sdf_annotate` は、書いた値を三つとも同じにします。両方のフラグを付けたときの順序は、表 38-2 と 38-4 のとおりです。三つの遅延、三つの reject の限界、三つの error の限界の順です。

**プリミティブ。** 遅延は、立ち上がり、立ち下がり、ターンオフです（28.16）。三つ目がないとき、ターンオフの遅延は二つのうち小さいほうです。書いた遅延は、出力の次の変化から効きます。プルのソース、`tran`、`rtran` は遅延を取らないので、0 を読み、書けません。reject と error の限界を持つのは、パスと input のポートだけです。

**ポート。** 遅延は、どのソースから来たものでも、そのポートを通るすべてのものに掛かります。何かが書くまでは 0 です。ビットごと、またはソースごとに遅延が違うポートを読むと、エラーになります。そのビットとソースの間のパスから、それぞれを読めます。それ自身のパスを持たないポート（前述）は、0 を読み、書けません。

**まだないもの。** `append_flag`。シミュレーションの開始より前に、パス、ポート、プリミティブの遅延を書くこと。

### カバレッジ

*保守者の、推奨案への常設の承認の下で 2026-12-25 に承認（[提案](../notes/coverage-control-proposal.ja.md)の段階 3、[オブジェクトモデルの計画](../notes/vpi-object-model-proposal.ja.md)の V9）。*

アプリケーションは、40.5 のコードカバレッジを読み、制御できます。項目と計数は[カバレッジ関数](ASSERTION_COVERAGE_SPEC.ja.md#カバレッジ関数ieee-1800-2023-4032026-12-25-承認)と同じなので、アプリケーション、設計、カバレッジファイルの結果は一致します。何を数えるかは `--code-coverage` で選び、`--vpi` があれば `--coverage=<file>` は要りません。関数と同じく、どの呼び出しも先に信号を読みます。

**オブジェクトの持つもの。** `vpi_get` は次のプロパティを返します。

| オブジェクト | `vpiCoveredMax` | `vpiCovered` | `vpiCoveredCount` | 種類 |
| --- | --- | --- | --- | --- |
| 文 | その文と、中の文の数 | そのうち実行された数 | 実行回数の合計 | `line` |
| 変数、ネット、その一部やビット | ビットの数 | 0 と 1 の両方になったビットの数 | そのようなビットごとの、立ち上がりと立ち下がりの多いほうの回数（少なくとも 1）の合計 | `toggle` |
| 状態機械 | 状態の数 | 到達した状態の数 | 到達した回数の合計 | `fsm` |
| 状態 | 1 | 到達していれば 1 | 到達した回数 | `fsm` |
| アサーション | 1 | 成功したことがあり、一度も失敗していなければ 1。`cover` は、一致したことがあれば 1 | 空虚でない成功の回数 | `assertion` |

アサーションは、40.5.2 の計数 `vpiAssertAttemptCovered`、`vpiAssertSuccessCovered`、`vpiAssertVacuousSuccessCovered`、`vpiAssertFailureCovered`、`vpiAssertDisableCovered`、`vpiAssertKillCovered` も持ちます。

- **文。** ブロック、フォーク、空文、宣言は、それ自体は文に数えません。ただし、ブロックは中の文を持ちます。`for` のヘッダーの代入はループに含めます。
- **数えていないもの。** `vpiCoveredMax` は `--code-coverage` がなくても返します。オブジェクトの項目を一つも数えていないとき、ほかのプロパティは `vpiUndefined` になり、エラーがオプションの名前を示します。配列や automatic 変数のビットと、クラスの文も同じです。文の中の一部だけを数えているときは、その合計を返します。
- **断るもの。** 実数、文字列、コンテナ、アンパック構造体には項目がありません。`int` に収まらない回数はエラーです。

**インスタンス。** モジュール、インターフェース、プログラム、パッケージのインスタンスの `vpiAssertCoverage`、`vpiFsmStateCoverage`、`vpiStatementCoverage`、`vpiToggleCoverage` は、下のインスタンスを除いて、その種類の覆われた項目の数を返します。`` $coverage_get(type, `SV_COV_MODULE, instance) `` の結果と同じです。カバレッジがなければ 0 です。

**状態機械。** `--code-coverage` がなくても得られます。

```
インスタンス ── vpi_iterate(vpiFsm) ──▶ vpiFsm ── vpi_iterate(vpiFsmStates) ──▶ vpiFsmHandle：00、01、10
                                          └────── vpiFsmStateExpression ──────▶ state、state[3:2]、{a, b} など
```

`--code-coverage=fsm` が測れる機械を、コードから見つけたものも [40.4 のコメント](ASSERTION_COVERAGE_SPEC.ja.md#状態機械のプラグマ2026-12-25-承認)のものも返します。`vpiName` はコメントの名前か、変数の名前です。`vpiFullName` はその前にインスタンスのパスが付きます。状態は値の昇順で、`vpi_get_value` で符号が読めます。状態の式は、変数、`vpiPartSelect`、連結のどれかで、今の値が読めます。

**制御。**

| 呼び出し | すること |
| --- | --- |
| `vpi_control(vpiCoverageStart, type, handle)`、`vpiCoverageStop`、`vpiCoverageReset`、`vpiCoverageCheck` | このインスタンス一つ、またはこのアサーション一つに、`$coverage_control` と同じことをする |
| `vpi_control(vpiCoverageSave, type, name)`、`vpiCoverageMerge` | `$coverage_save` と `$coverage_merge` |

`type` は四つのカバレッジの種類のどれかです。アサーションでは `vpiAssertCoverage` に限ります。結果は関数と同じです。関数が `` `SV_COV_ERROR `` を返す場合は 0 を返し、`vpi_chk_error` で理由が分かります。

**まだないもの。** `randcase` と `randsequence` の中の文にはオブジェクトがありません。`$coverage_get_max` はこれらの文も数えるので、ハンドルから得られる文の数のほうが少ないことがあります。checker には、オブジェクトもカバレッジもありません。

### 逐次 UDP のインスタンス

リフレクションが有効な場合、単一のスカラー出力を駆動する名前付き逐次 UDP インスタンスを、階層名で `vpiUdp` として取得できます。出力ネットや同じ定義の別インスタンスと区別します。各インスタンスの状態とドライバーはエラボレーション時に対応付けます。内部記憶域は書き込み可能な変数として公開しません。

通常のシミュレーションの書き込み権限に従い、`vpiNoDelay` を指定した `vpi_put_value` は、インスタンスに遅延があっても、状態とそのドライバーの出力を直ちに更新します。直前の入力サンプルは維持します。次の入力遷移には更新後の状態と通常のインスタンス遅延を使います。ネットの解決と通知は既存のドライバー経由で行います。他の遅延モードでは VPI エラーを返し、状態、出力、保留中のイベントを変更しません。IEEE 1800-2023 の 38.34 と 29、VALUE_SEMANTICS.md の 5.9 に従います。

組合せ UDP、プリミティブ端子、テーブルの行は対象外です。
