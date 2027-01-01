# P1 の対応機能一覧

**コンテナの暗黙監視（2026-11-06）：** [型付きの値全体の監視](notes/implicit-container-execution.ja.md)で、適格な静的な整数配列・キューに対応しました。596ソースの検査と既存11拒否判定の別途移行が成功し、選択・automatic/refなどの後続の形は残作業です。

**ワイルドカード関数の更新（2026-11-05）：** `always @*`が呼ぶ[関数内のcontainer読み取り](notes/wildcard-function-dependencies.ja.md)を、暗黙監視が必要なものとして過剰に拒否しなくなりました。Icarus通過の差4件を解消し、その時点では実際のcontainer依存は未対応でした。

**comb/latchのclass更新（2026-11-05）：** [実引数だけを暗黙感度へ加える接続](notes/class-implicit-execution.ja.md)により、
対応するclass操作を本体で実行できます。新しいIcarus 13.0の差4件を解消し、期待値2箇所も
[別途承認](notes/class-implicit-expectation-migration.ja.md)を得て`4e177301`へ適用しました。
除外なしのdevは12,140/12,140件成功、失敗・skipなしです。外部測定は元の日付を保ちます。

**固定プローブ（2026-11-19）**　slang `e81bcd25` で `dense_udp_coverage` が通りました。devビルドとIcarus 13.0の比較では188入力中187件を評価し、対象外は `real_net` のみ、必須範囲の不足と独立した失敗は0件でした。参照出力と期待値の不一致は従来と同じ25件です。[比較結果](measurements/2026-11-19/slang-e81bcd25-probes.json)


**クロック処理とclassの更新（2026-11-04）：** [明示クロック本体のobject操作](notes/class-clocked-execution.ja.md)で、新たに確認したIcarus通過の差3件を解消しました。180プローブでは、独立した不具合として記録するdense UDPの時間切れ1件が必須範囲の差に残り、P1全体の網羅は未確認です。

**状態依存specifyの更新（2026-11-03）：** [単純なスカラーの`if`／`ifnone`](notes/specify-state-execution.ja.md)を、機能到着時の条件で実行します。X/Zでの有効化と、宣言ごとの既定パスのグループを含みます。条件付きエッジ依存パスは P6 で加わりました。

**スカラーspecifyの更新（2026-11-02）：** 承認済みの最初のスカラー[module path](notes/specify-execution.ja.md)を、固定強度の機能ドライバ、遅延選択、慣性除去、force中の継続とともに実行します。残りの[時間処理の機能](notes/p6-timing-plan.ja.md)は P6 で完成しました。

**11月4日時点の記録**　`91139559` に含まれる機能とCI結果は[統合記録](notes/main-integration-2026-11-04.ja.md)にあります。

[English](P1_SUPPORT.md) · 英語版が主で、日本語版はそれに従います。

**改訂（2026-10-24）：** 旧P2→P3・旧P3→P4・旧P4→P5と付け替え、新しいP2（SIR v1）を設けました（tier番号は不変）。[対応表](notes/phase-renumbering.ja.md)。

[承認済みのP1の範囲](spec/P1_SCOPE.ja.md)は閉じた完了一覧を実行し、Icarus Verilog 13.0 と 188 プローブで比較します。以下の
未対応項目は引き続き未実装です。[比較の進捗](notes/p1-icarus-progress.ja.md)に
末尾では、P1 完了時に後の段階へ移した項目と、その後のリリースで実装した機能を分けています。

[ソースevent-NBA変換](notes/event-nba-source-execution.ja.md)`c4be8ade`の独自1,018設計を、
mainの修正`9a81a55e`・`b91bd3d7`と合わせます。過去の拒否期待は承認済みの別コミット`16c033a4`で移行しました。
[main統合の記録](measurements/2026-10-27/nba-front-main-integration.json)にpush前の検証を記録し、
過去の測定は当時の範囲を維持します。

mainのコンテナ条件式`a8bb17cc`とNBA保持値`7bc5fa85`を含みます
（[取り込み記録](measurements/2026-10-27/conditional-nba-main-integration.json)）。その区切りではソースevent-NBAは残作業でした。

[固定配列ref経由のevent-NBA](notes/event-nba-ref-arrays.ja.md)にも対応し、仮引数の次元・添字・
部分配列の基点を呼出し終了後も保持します。配列全体で回数を共有し、不正添字でも制御を保ちます。

[ref先のpackedな親範囲](notes/event-nba-ref-windows.ja.md)も位置・幅を保持し、実行時の子の
選択を親の内側へ切り詰めてから書き込みを予約します。不正・部分的に有効な子の位置でも、
隣接するメンバーや配列要素を書き換えません。

[スカラーref経由の遅延付きNBA](notes/delayed-ref-nba.ja.md)は、返った呼出しや転送された
refの静的な宛先を保持します。選択した静的配列の実引数と型付きコンテナの保持も対象です
（N01のスカラー形）。
[ref先の選択対象](notes/delayed-ref-selections.ja.md)も、固定配列要素・配列全体・部分配列転送・
静的なpacked親範囲へ拡張し、発行時の添字と適用時の隣接ビットを保持します。
同じ選択対象は遅延なしのNBA（`nba.ref.elem`、`nba.ref.bits`）も受け付け、発行した
タイムスロットのNBA領域（programからはRe-NBA）で反映します。
`tests/cli/run_ref_nba_selection_tests.py`が検査します。

10月27日時点の第1層にはprocess上限の実装 `624123b2` を取り込みました
（[取り込み記録](measurements/2026-10-27/process-limit-main-integration.json)）。クラスstatic記憶域の実装`9e6a149d`を含みます
（[取り込み記録](measurements/2026-10-27/class-static-main-integration.json)）。
mainの基準`ca72b91f`には[event初期化コピー](notes/event-initializer-execution.ja.md)が入り、
mainで[非パラメータ化クラスのstaticプロパティ](notes/class-static-execution.ja.md)を追加します。
既存の範囲は、固定集約値へのビット問い合わせ、ヒープを使うファイルモニターの生存期間検査、
動的配列・キュー、広い三状態マスク、集約値全体のブロッキング時間制御、
対象の副作用より前の集約値の保持、
繰り返しイベントのブロッキング代入、
整数の`$fread`の書き戻しの訂正、多次元整数メモリのバイナリ入力、
実行時の配列の縮約・整列・min/max、固定配列ポートと要素ごとのnet解決、
遅延付きNBAの値の捕捉、packed範囲内の選択、名前付きイベントの混合待ちを含めてまとめます。
強度区間のAPIと[方向付きMOSのソースの部分対応](notes/source-mos-execution.ja.md)は
[ソースの受動スイッチ](notes/source-passive-execution.ja.md)とともに別に記載します。
[登録netのforceと捕捉した強度の書式](notes/strength-format-execution.ja.md)を接続しました。上記以外の部分ポートの同一性は残作業です。
各ビルドのオプションは`kirimasim --help`、コミットは`--version`で確認してください。
[検証ガイド](VALIDATION.ja.md)に各テストの母集団と比較の再現方法を記載しています。

P1 は 2026-11-15 に `241e6aaf` で完了と判定しました（[M8 の報告](notes/p1-m8-report.ja.md)）。この一覧の「対応」は、記載した形を SIR に変換してインタプリタで
実行でき、リポジトリにテストがあることを表します。機能同士のすべての組み合わせを
保証するものではありません。`kirimasim parse` が通ることと、実行できることは別です。
[仕様書](spec/SIR_SPEC.ja.md)には今後の実装予定も含まれますが、この一覧は実装済みの
範囲を示します。

最近の機能の実行例は[使い方と制限](P1_FEATURES.ja.md)、ビルド手順と完成条件は
[README](../README.ja.md)を参照してください。

automatic event の実装は main の [`304e1aec`](notes/automatic-event-main-integration.ja.md) として公開済みです。これは当時の到達点で、最新のソース版を示すものではありません。
automatic scalar/固定配列 event の既定値、task/fork の保持範囲、公開済み命令境界での event 回収を含みます。

`string.atoreal()`は再び先頭の符号を1つ読みます（VALUE_SEMANTICS.md 7.6、2026-10-28に承認）。
`13fe2b65`と[依存更新の比較](notes/slang-e2d1021-update.ja.md)で失敗していた母集団の4件は通ります。
`atoi`、`atohex`、`atooct`、`atobin`はslangと同じく先頭のマイナスを読みます（VALUE_SEMANTICS.md 7.6、2026-10-28に改訂）。
負の文字列に0を期待していた母集団の6件は、kirimasim-tests `41085fe3`から両方の読み方を受け入れます。
以下の文字列メソッドの対応は検証した部分集合です。

## 言語と実行

| 分野 | 対応する形 | 主な制限 |
| --- | --- | --- |
| フロントエンド | 版を固定した slang（[台帳](notes/slang-patches.ja.md)）によるプリプロセス、構文解析、型検査、エラボレーション | slang が受け付けても、kirimasim で実行できるとは限らない |
| 階層 | module、`input`・`output`・`inout`（選択したビットや、`.p({a, b[5:2]})` のように複数の信号をまとめたものを含む。[規則](notes/multi-signal-ports-proposal.ja.md)）、変数・要素・メンバにつないだ、すべての型の変数の `ref` ポート（[規則](spec/SIR_SPEC.ja.md#35-ポートの畳み込み)）、parameter、`localparam`、`defparam`、generate、インスタンス配列、階層名。`var` を付けずに宣言した real、string、queue、動的配列、unpacked 構造体の型の `input` ポートは、`input var` で宣言した変数として動かす（2026-11-12 に承認した決まり。23.2.2.3 ではこのポートはネットになり、6.7.1 がネットに認めるのは 4 状態の型だけだが、slang はこの宣言を受け付け、ポートの駆動元は接続の 1 つだけである） | 変数と境界の違う配列、添字が定数でない要素、モジュールの変数の一部を指す`ref`ポートは未対応。静的な部分`inout`接続は、[文書化した物理identityの範囲](notes/partial-inout-port-execution.ja.md)に対応 |
| 共有する宣言 | package、import、`$unit`、interface、modport | virtual interfaceは P5 で動く（[終了記録](notes/p5-exit.ja.md)）。クラスオブジェクトと、パラメータ付きクラスを含む static プロパティの実行範囲は下記参照 |
| 構成とモジュールの時間処理 | ソース内のconfigによるトップ選択と束縛、specparam、[最初のスカラーspecify module path範囲](notes/specify-execution.ja.md)。辺の資格、12遷移の遅延、force中の継続、[単純な条件付き・既定パス](notes/specify-state-execution.ja.md)を含む | P6 でベクトル端子、条件付きエッジ依存パス、パルス制御、タイミングチェック、[SDF の反映](notes/p6-sdf-execution.ja.md)に対応しました。[パスの出力先にほかのネットが結ばれていても](notes/p6-acceptance-execution.ja.md)動きます。0.7.6 からは、`--libmap` でライブラリマップファイルを読み、`-L` で探す順序を決められます（[CLI](spec/CLI.ja.md)）。 |
| 整数値 | 任意の幅の 2 値・4 値、符号付き・符号なしの演算、X/Z の伝播と変換 | 実際にはメモリと実行量の制約を受ける |
| その他の単一値 | `real`、`shortreal`、`realtime`、`string`、名前付きイベント、スカラー DPI-C import で受け渡す `chandle` と null | DPI-C の import、export、import タスクは P5 で動く（[リファレンス](REFERENCE_MANUAL.ja.md#dpi-scalar-imports)）。後回しにした形は [P5 の終了記録](notes/p5-exit.ja.md#left-for-later)にある |
| 複合型 | packed/unpacked 構造体、packed 共用体、packed と unpacked のタグ付き共用体（[規則](notes/tagged-unions-proposal.ja.md)）、固定長の unpacked 配列、多次元配列、static と automatic な構造体配列、unpacked 配列のパラメータ。固定長配列のスライス（`a[l:r]`、`a[b+:w]`、`a[b-:w]`）の読み書き、比較、input/output/inout への受け渡し | 動的配列・キューは下記の範囲に対応。連想配列は動く（[SIR_SPEC](spec/SIR_SPEC.ja.md)、[変更履歴](../CHANGELOG.ja.md)）。タグのない unpacked 共用体も動く（[変更履歴](../CHANGELOG.ja.md)）。スライスは `ref` の実引数、配列のメソッド、ストリーミングの代入先には使えない |
| 列挙型 | 列挙値と `first`、`last`、`num`、`name`、`next`、`prev` | 実行時の `next(n)` / `prev(n)` の移動数は 32 ビット符号なしに変換する。使用例を参照 |
| 式 | 算術、ビット、論理、リダクション、比較、シフト、三項式、連結、反復、キャスト、`inside`、ワイルドカード等価、代入演算子、増減、代入パターン、`tagged` の式、三項式の `matches` | パターンの中の定数は整数型に限る（12.6） |
| 選択 | packedのビット・部分範囲・indexed-part選択、packedの次元、固定unpacked配列の添字、構造体メンバー。静的な親範囲内の実行時の書き込み・複合読み取り（NBA・遅延付きNBAを含む） | 親も実行時に選ぶ場合は、ビットや要素の読み書きと、実行時の部分範囲の読み取りができます。そのような親の実行時の部分範囲への書き込みと、格納先の外にある定数の親への実行時の選択の書き込みは未対応です |
| ストリーミング | 定数のスライス幅による `>>`・`<<`。動的な大きさの部分を含むものも含めて、すべてのビットストリーム型の入力。64 ビット超を含む整数値・固定長配列・構造体への分解と、ストリーミングを含む代入先への分解（それぞれが自分の分を並べ替える）。動的配列とキューの `with` の範囲と、文字列の代入先。ブロッキング代入とNBA、ストリーミング対象への遅延付きNBA | automatic な代入先への NBA は不可 |
| 分岐とループ | `if`、`case`、`casez`、`casex`、`case inside`、`case … matches` と `if` の `matches`、`randcase`。`unique`・`unique0`・`priority` の違反報告。`for`（`for (;;)` も）、`while`、`do`、`repeat`、`forever`、`foreach`、`break`、`continue`、`return`。`wait_order`。`rand join`・引数・戻り値・再帰を含む `randsequence`（P16 M7） | `randsequence` のうち、`ref` 引数を持つ生成規則や自分自身の `rand join`。自分自身を生成する生成規則では、文の外側の自動変数を使ったまま残るプロセスと、関数の中で文の外側のブロックを終わらせる `disable` |
| 手続き | `initial`、`always`、`always_comb`、`always_latch`、`always_ff`、`final`、名前付きprogram、anonymous programのサブルーチン | programはReactive・Re-Inactive・Re-NBAとprogramの終了規則を使う。`final` は待てない |
| 代入と遅延 | ブロッキング代入と NBA、対応する代入内遅延、単一値・集約値全体のブロッキング代入内遅延・イベント・repeat、`#`、時間単位・精度と丸め、min/typ/max の選択。実行時に選ぶ固定配列要素・packedのビット/部分範囲・連結、固定配列・unpacked構造体全体、静的記憶域を指すスカラー／固定配列ref経由の遅延付き・遅延なしのNBA（packed選択も含む）。値/回数/対象を保持するソースevent-NBA、信号/名前付き/式の制御とguard。遅延・イベント制御の有無によらない文字列の文字へのNBA（変数、文字列配列の要素、`ref static`の文字列。反映時の文字列に書く。SCHEDULER_SPEC.md 13節）。実行時に選ぶpacked要素の中で実行時に選ぶビット・要素への書き込み（NBAも含む。無効な添字は何も書かない） | event-NBAのmanaged-event値の形は未対応または未確認。automaticな対象へのNBAは禁止。実行時に選ぶpacked要素の中の実行時の部分選択は未対応 |
| イベント制御 | 信号エッジ、整数の式、`iff`、`wait (式)`、信号・式と混ぜた名前付きイベント、項ごとの名前付きイベントの `iff`、`->`、遅延やイベント制御の付いた `->>`、`.triggered`、実行時indexでの固定配列event選択、値としてのイベント：代入、比較、条件、引数、戻り値、構造体とクラスのメンバ、`null`（15.5.5） | イベント式・`iff`・wait条件の変数書き込みに関する制約は従来どおり。`always_ff`の整数の式・実行時選択は下記の型付きwatchの範囲で対応。動的配列・キュー・連想配列の要素としてのイベント、イベントの `%p`、クラスのイベントのプロパティを渡す `ref` 引数は未対応 |
| 並行実行 | `fork` / `join`、`join_any`、`join_none`、`wait fork`、`disable fork`、親でのfork内宣言と共有static記憶域、字句的なautomatic共有捕捉、名前付きsequential/parallelブロックとタスクのdisable | 捕捉は下記の型付き部分集合に対応。object/eventとautomatic eventの制限は下記を参照。[名前付きforkの活動](notes/named-fork-disable-execution.ja.md)はスコープ/呼び出しの終了後の子孫も保持 |
| サブルーチン | static/automatic な関数とタスク、再帰、既定の引数、`input`・`output`・`inout`・`ref`・`const ref`。固定長配列、unpacked 構造体、構造体配列の引数・戻り値（構造体の `ref`・`const ref`・`ref static` の引数を含む。メンバごとの参照）。[集約型の戻り値変数も関数の寿命に従う](notes/static-aggregate-return-lifetimes.ja.md)。待つタスク | スライスを `ref` の実引数にはできない（13.5.2 が許すかは未確認） |
| ネットと解決 | `wire`、`tri`、`wand`、`wor`、`tri0`、`tri1`、`supply0`、`supply1`、`uwire`。複数ドライバと駆動強度 | 利用者定義の nettype のネットと、アンパックの構造体のネットも動く（[記録](notes/nettypes-proposal.ja.md)）。`interconnect` のネットも動く（[記録](notes/interconnect-proposal.ja.md)）。`trireg` は P6 の M5 で動く（[記録](notes/p6-charge-storage-execution.ja.md)）。幅・符号・domainが一致する4値のinput/outputで、wire/tri・wired・pull・supplyの実効種別をbitごとに解決する。固定配列要素と静的なpacked部分・連結も含む（[範囲](notes/port-kind-execution.ja.md)）。[整数の変換](notes/converting-port-execution.ja.md)は明示castも含めstrongの方向付き代入を使う。[静的な部分inout](notes/partial-inout-port-execution.ja.md)も物理的identityを使う。非整数の変換と、force を観測する identity 接続には制限が残る。ポートの反対側のネットと 1 つにならない `uwire` には警告を出す |
| 連続ドライバ | ネット宣言の代入を含む連続代入と、立ち上がり・立ち下がり・ターンオフの遅延 | `wire #5 n;` のようにネット宣言に書いた遅延は解決後のネットに適用します。[ネットの遅延](notes/p6-module-paths-execution.ja.md) |
| プリミティブ | 組み込み論理ゲートとプル、対応する固定端子での方向付きMOS全6種と受動スイッチ全6種、組み合わせ・順序 UDP | スイッチは部分対応：より広い部分・保持ポートは残作業。未接続ポートのあるUDPは未対応 |
| ネットの alias | 互換性のあるネットの全体、部分、連結、配列 | [P6 の alias とポートの規則](notes/p6-charge-storage-execution.ja.md)をビットごとに適用します。互換性のないネット型はエラーです。 |
| 手続きからの駆動 | 対応する整数型の代入先への `assign` / `deassign`、`force` / `release` | unpacked 配列全体への指定は未対応（定数配列要素と、ポートでつながったネットは対応） |
| アサーション | 即時の `assert`、`assume`、`cover`。遅延即時アサーション（`#0`、`final`）。[ラベル指定の待機報告取消し](notes/deferred-label-cancellation.ja.md) | P5 で[単一クロックの並行アサーション](spec/ASSERTION_COVERAGE_SPEC.ja.md)にも対応しました。0.7.1 ではサンプル履歴にイベントリストを、`$past` にゲート式を指定できます。0.7.2 ではサンプル値関数の結果に単項演算子を適用できます。述語では `$countones`、`$countbits` に加え、値渡しの整数引数と定数だけを使い整数を返す自動関数を呼べます。述語内では `$past` も含め、[実行時の添字のサンプル値](https://github.com/kurochan001/kirimasim/issues/228)で packed 信号のビットや固定長 unpacked 配列の要素を選択できます。0.7.4 からは、プロパティのクロックにどのクロッキングイベントでも使え、`#1step` でサンプルするクロッキングブロックの入力をオペランドに書けます（[例](P1_FEATURES.ja.md#並行プロパティのクロック)）。手続きの中に並行アサーションと `expect` を書くことも、シーケンスを待つこともできます（[例](P1_FEATURES.ja.md#手続きが始めるアサーション)）。0.7.5 からは、クロックにどのイベント制御でも使え、述語でキュー、動的配列、連想配列の要素を読み、状態を残さない関数を呼べます。0.7.6 からは、オペランドに `real` を使え、`pure` を付けてインポートした DPI-C 関数を述語で呼べ、マッチ項目が呼ぶサブルーチンに `ref` 引数を使えます。遅延アサーションのアクションから待機しうるタスクは呼べません。 |
| スケジューラ | タイムスロット内の全イベントリージョンと参照アルゴリズム。クロッキングブロックの入力、出力、入出力。 | クロッキングイベントでは `iff` を使えます。複数の項は `or` またはコンマでつなげます。入力は階層参照を含む副作用のない整数式をサンプリングでき、出力は `#1step` のスキューを指定できます。エッジ指定のスキューは未対応です。[クロッキングとアサーションの制限](REFERENCE_MANUAL.ja.md) |

mainの[NBA保持値の土台](notes/event-nba-payload-foundation.ja.md)で、kernelによる値の所有、
後からのready化、共通の保留発行順を追加します。独立した単体24件の成功は、ソースからのイベント制御付き
NBAの対応ではありません。mainの[具体的な購読の中核](notes/event-nba-concrete-controls.ja.md)で、
固定slot・名前付きイベントの持続する購読、全幅の回数、callback元の保持を追加しました。
mainの[式monitorの区切り](notes/event-nba-expression-monitors.ja.md)で、共通評価・
動的依存先の保持・heap/activation通知のまとめ方を追加しました。この区切りは下記の型付きSIR/VM対応より前です。

[型付きSIR/VMの区切り](notes/event-nba-sir-execution.ja.md)`6f43e387`で、独自SIR用の型付き命令・
配置表、verifier/text、新しいcallback転送を追加します。ソースevent-NBAの対応ではなく、
その区切りではfront変換と実ソース行列は残作業でした。[ソース段階](notes/event-nba-source-execution.ja.md)で値保持の順序とcallbackを検査します。

### クラスのstaticプロパティと残るオブジェクトの境界

[staticプロパティ](GLOSSARY.ja.md#class-static)はクラスの共有領域、インスタンスプロパティは個々のオブジェクトに属するため、一方への対応だけでは他方への対応は決まりません。

[非パラメータ化クラスのstaticプロパティ](notes/class-static-execution.ja.md)は、参照のない宣言も
含め、通常の型付きslotと時刻0前の初期化を使います。修飾名・別名・継承名・隠蔽した再宣言と
staticメソッドも、通常のstatic変数と同じ変換経路を使います。packedの2/4値、real/shortreal、
string、event、固定配列、対応するunpacked構造体、整数要素のqueue/動的配列に対応します。
待つtask・NBA・感度・各方向の引数は、それぞれの型の既存の制限を引き継ぎます。

[パラメータ付きクラスの特殊化](notes/p5-generic-class-statics-proposal.ja.md)ごとに、そのクラスで宣言した static プロパティの記憶域を確保します。
同じ特殊化の全インスタンスがその記憶域を共有します。継承した名前は宣言元のクラスの記憶域を使います。
パラメータ付きクラスの static メソッドもインスタンスを構築せずに使えます。
[ソースの class 実行](notes/class-source-execution.ja.md)を接続しました。canonical な型と特殊化、
構築の段階、型付きのプロパティと固定要素、継承、仮想・直接呼び出しと待機する task、interface view、
共変の戻り値、浅いコピー、関数形式の cast、オブジェクトの seed、VM での寿命と GC を扱います。

[明示クロック本体のobject操作](notes/class-clocked-execution.ja.md)を、通常の信号トリガー、
対応する条件・式イベントと併用できます。プロパティの読み書き、call、確保、通常のscalar/vectorの
NBAペイロードを実行します。objectに依存するトリガー評価と暗黙感度には制限を残します。

[クラスの実行時の規則](notes/class-runtime-proposal.ja.md)のうち、インスタンスのプロパティに関わる対応範囲は次のとおりです。

- [関数やタスクの `ref` または `const ref` 引数](notes/targets-proposal.ja.md)には、`const` でない整数型、`real`、`shortreal`、`string`、コンテナのプロパティと、その固定配列の要素や構造体のメンバを渡せます。
- 整数型、実数型、文字列、ハンドル（クラス、インターフェースクラス、`chandle`、仮想インターフェース）のインスタンスプロパティをノンブロッキング代入で更新できます。固定長配列の要素、構造体のメンバ、ビットや範囲の選択のほか、これらの型でできた固定長配列や構造体の全体も代入先にできます。遅延やイベント制御がある場合も[代入文を実行した時点のオブジェクトと添字](../tests/cli/run_sir_file_tests.py)を保持し、更新時には選択した部分だけを書き換えます（8.29、10.4.2）。オブジェクトと、書き込みを待つハンドルや文字列は、更新まで生き続けます。イベント、キュー、動的配列、連想配列へのノンブロッキング代入は未対応です。
- プロパティのビット、範囲、packed メンバーにブロッキング代入できます。コンテナの固定配列では、`obj.pool[port].push_back(pkt)` が選択したキューだけを変更します。上限付きキュー、動的配列、連想配列でも、添字で選んだ要素に対してそれぞれのメソッドを呼べます。
- `event` のフィールドと、その配列を使えます。手続き内の `wait (obj.ready)` はフィールドの変更で再開できます。[通常の監視](notes/class-independent-observers.ja.md)には信号やイベントの待機、モニター、対応するイベント制御付き NBA があります。`always @(...)` は、オブジェクトのプロパティやイベントを待てます。プロパティを待つ `always_ff`、`always` の中でプロパティを読む `iff`、`@*`、連続代入は、オブジェクトの状態に依存できません。ハンドルそのものは、これらのどれでも観測できます。`@h` は、`h` が別のオブジェクトを指すまで待ちます。`assign idle = h == null;` は、`h` の変化に追従します。監視の評価やイベント制御付き NBA のペイロードでの参照にも制限があります。
- オブジェクトを使う設計でも、ネットと変数への `force`・`release`、変数への手続き的な `assign`・`deassign` を使えます。右辺が直接または間接に呼ぶ関数を含め、上書き処理はオブジェクトに依存できません。非標準の初期値を指定する `--init-values` との併用は未対応です。

[46 プログラムの調査](notes/class-execution-investigation.ja.md)は当時の結果を記録しています。

[タスク形式のキャスト](notes/targets-proposal.ja.md)が失敗したときは、代入先を変えずに実行時エラーを報告し、実行を続けます。

### UDPの入力数とコンパイルの制限

評価器/転送の固定32入力の上限を外しました。[独自106ソース](notes/wide-udp-inputs.ja.md)は
257入力までを検査し、独立したkernel/SIRで端子、状態順、引数の検証も行います。
直接のkernel/参照検査には65,537入力も使いますが、その入力数のソースコンパイルは未確認です。
以前は時間切れになった33入力の保持行プローブは、[固定版slang `e81bcd25`](notes/slang-e81bcd25-update.ja.md)で通りました。さらに大きい密な表のコンパイル時間の上限は未確認です。

### 集約代入での値の保持

通常代入・NBAは、対象の実行時の添字より先に右辺全体を保持します。コンテナのleafは
後のパターンのメンバーが元を変更する前に捕捉します。実行時に選ぶ固定の部分配列と、
構造体要素の配列メンバーにも、通常代入・NBA・遅延付きNBAの共通の格納を使います。
自動・static functionは固定配列メンバー付き構造体を返せます。明示的なautomaticの
[固定leaf配列メンバー](notes/automatic-struct-array-members.ja.md)にも対応し、入れ子・
型付きコピー・保持された捕捉を扱います。automatic構造体配列は、メンバごとに配列の次元を
持つフレーム変数を持ちます。[独自72件と検証](notes/aggregate-value-capture.ja.md)を
参照してください。別の[独自74件](notes/blocking-aggregate-timing.ja.md)で、集約値全体の
ブロッキング遅延・イベント・repeat、活動ごとの型付き保持、異なる範囲の構造体コピーも
検査しています。イベントNBAのソース段階は上記を参照してください。

### 繰り返しイベントのブロッキング制御

ブロッキング代入内の`repeat(count) @(...)`は右辺・回数を保持し、待機後に対象を選びます。
0以下・X/Zの回数はイベントを待たず、回数の幅と符号を保ちます。名前付き・混合・式の監視・
項のguardは既存の待機処理を使います。[独自ソース75件](notes/repeated-event-controls.ja.md)は
自動変数、実数・文字列、packed連結、コンテナの値の保持も含みます。固定配列・unpacked
構造体全体にも同じブロッキング制御を適用します。イベントNBAのソース段階は上記を参照してください。

### 駆動強度の解決カーネル

三状態ゲートのL/Hマスクは広いベクトルと、64ビットワードの途中に来る境界にも対応しました。
別の[独自73件](notes/wide-gate-strength.ja.md)が、測定したIcarusの両版と一致します。
マスク付き・なしのドライバを既存の共有カーネルで解決し、任意のMOS区間の受け渡しとは
区別します。解決対象のpackedネットの遅延付き三状態出力は、値と両sideを所有した1状態で
伝播します。同じ射影の変更・取り消し・同値の予定の期限保持・遅延0・短絡ブロックを
[独自240件と直接3件](notes/delayed-gate-state-execution.ja.md)で検査します。
具体的な期待値移行も別に承認・統合され、ローカルCI全21項目が成功、失敗0・既知2件のみスキップです。

承認済みのVALUE_SEMANTICS 5.2–5.4に従い、共有カーネルで4値への射影前の完全な
強度の区間を取得できます。追加のユニットテスト5本で、ネット11種類の区間ペア158,400組
などの両端点を比較します。4種類の誤実装は従来の値だけの検査を通りますが、新しい
区間のアサーションが検出しました。[APIと根拠](notes/strength-range-foundation.ja.md)を
参照してください。この解決処理は、後述の完全な区間の公開、SIR・VMでの転送、ソースのMOS・
受動スイッチ実行の基盤です。[捕捉した強度書式と登録netのソースforce](notes/strength-format-execution.ja.md)も、この区間転送に接続しました。
[MOS・スイッチの調査](notes/mos-switch-investigation.ja.md)には、独自28プログラムの
参照での観測と、意味の未解決の点を記録しました。実装済み機能や承認済みの期待値の追加
ではありません。
[実行契約の全体案](notes/mos-switch-proposal.ja.md)は、初期化と完全な強度の時間規則も含め
2026-10-25承認済みで、全体の実装は残作業です。

[2026-10-30のforce基盤](notes/strength-force-foundation.ja.md)では、ネイティブのノード単位の
一括force更新、仮想ドライバの伝播、現在の基底ドライバからの同期的な解除を追加しました。
独立した値の参照実装とスケジューラのテストで共有カーネルを検査します。
[ソース・SIRのforce接続](notes/strength-format-execution.ja.md)を追加しました。既存拒否期待値は[別レビューで移行](notes/strength-format-expectations.ja.md)します。

[MOSの値演算の基盤](notes/mos-strength-operations.ja.md)で、MOS全6種類と、符号付きの恒等/
非抵抗性/抵抗性の写像を追加しました。新規10テストで全120区間と11,520の制御/素子の組を確認し、
コンパイルした9故障を検出しました。C++20のカーネル/値の意味論の部品です。
[型付きstrength SSAの実行](notes/strength-ssa-execution.ja.md)でmake/MOS/射影をVMへ接続し、
13テスト・手書きSIR 2,034設計・コンパイルした9故障を検査しました。全local CIの21確認も通ります。
[完全なnet状態の公開](notes/strength-store-publication.ja.md)で、各Contextに公開区間を持ち、
全区間/全値をcallbackより先に更新します。新規19公開/幅テストとコンパイルした16故障を検査し、
全local CIの21確認も通りました。[物理originの実行](notes/strength-driver-execution.ja.md)で、
安定したdriver表、スカラ単位の慣性更新、Active処理の集約と独立nodeの解決をこのpublisherへ接続しました。
新規16テストとコンパイルした13故障で完全区間と時間処理を検査しました。全local CIの21確認も通ります。
[宣言した網のSIR実行](notes/strength-network-execution.ja.md)で、検証した静的node/origin、捕捉したload、
スカラのdrive/delay、分離した強度感度を、VMから同じkernel APIへ接続しました。
新規19テストで手書きSIR 13,465実行を含み、コンパイルした16故障も検出しました。全local CIの21確認も通りました。
[方向付きMOSのソース実行](notes/source-mos-execution.ja.md)で、front変換、所有する
通常driverの取り込み、制御の独立した捕捉を接続しました。新規154ソースと境界6件が通り、
コンパイルした11故障を検出しました。Icarus 13.0とは113設計が完全一致し、
添字・初期状態・遷移の差41件を記録しています。古い nmos CLI 拒否期待の移行は main に別途
適用済みです（`6f301460`）。登録netのforce/releaseと完全な強度の書式は[後の接続](notes/strength-format-execution.ja.md)で追加しました。より広い部分・非結合portの同一性は残作業です。
[受動網のカーネル実行](notes/passive-network-execution.ja.md)で、物理originの経路、
不確定edgeのworld、スカラー導通の時間処理を実際のscheduler/publisherへ追加しました。
新規19テスト、参照14,445状態、コンパイルした28故障を確認しています。
[受動辺の SIR 実行](notes/passive-sir-execution.ja.md)で、検証した辺の表と所有するスカラーの
制御・遅延命令を tier 1 に接続しました。新規 7 テストは独立した参照設計 4,560 件を含みます。
[ソースの受動実行](notes/source-passive-execution.ja.md)で、静的な選択・連結と 1/9/65/129 bit
配列を含む全 6 種を変換します。独自 143 設計が通り、コンパイルした新規・既存故障 9 件を
検出しました。独立した網でも公開は一括のままです。Icarus 13.0 は 135 設計をコンパイルでき、
110 設計が一致し、ベクトル制御・初期状態・混在 wired の差を記録しています。
87プローブの差分は両参照で8件に減りました。古いtran拒否期待は別途承認後に
`77c9d188` で移行し、全ソース入力を保ちました。当時の結果は[10月26日の統合記録](notes/main-integration-2026-10-26.ja.md)にあります。
[main統合の検証](notes/main-integration-2026-10-26.ja.md)も参照してください。

### fork内の宣言

宣言は子にせず、親で既存の寿命/初期化を使います。static記憶域は共有し、捕捉のない
automatic初期化は入るたびに行います。宣言だけのforkにも対応します。
[独自72ソースと制限](notes/fork-local-declarations.ja.md)で8種類の実行場所と型を検査します。
後述のソース捕捉対応でautomatic変数を共有します。[automatic scalar/固定配列eventの
既定値](notes/instruction-event-execution.ja.md)は、宣言実行ごとに固有objectを作り、子孫の
活動まで保持します。[scalar/固定配列のevent入力](notes/event-input-execution.ja.md)でもobjectを
共有します。[宣言初期化](notes/event-initializer-execution.ja.md)でもnullと固定配列patternを含め
同じobjectを共有します。[automatic構造体のeventメンバー](notes/automatic-struct-events.ja.md)も、同じ型付き記憶域に接続しました。
入れ子の構造体、宣言時の初期化とinputコピー、待機、保持された子孫に対応します。

### automatic記憶域の実行境界

各[activation](GLOSSARY.ja.md#activation)は1回の呼び出しのautomatic記憶域を持ち、保持された参照やforkの捕捉により、元の呼び出しから戻った後も生存できます。

Context単位の世代付きscope・共有binding・lease・readonly・typed rootは
[独自14テストとkernel記憶域の全世代検査](notes/automatic-storage-foundation.ja.md)で確認します。
[待機への接続](notes/automatic-storage-observation.ja.md)14、
[SIR表現/検証](notes/automatic-sir-metadata.ja.md)16、
[値の転送](notes/automatic-vm-frame-access.ja.md)7、
[環境構築](notes/automatic-vm-environment.ja.md)21、
[scoped ref](notes/automatic-vm-scoped-refs.ja.md)11テストに加え、
[Interpreterへの接続](notes/automatic-vm-execution.ja.md)で妥当な表現済みhome・scope入退場・
共有fork環境・実際の待機taskのcallback・不変refを実行するようになりました。
独自19実行テストはcall/コピー戻し・再進入・全join・typed root・キャンセル・program終了・
resource失敗を含み、コンパイルした14故障を検出しました。通常フレームとレイアウト/値の境界を
共用し、scopeの値の複製を残しません。
frontは[ソースの共有字句捕捉](notes/automatic-front-capture.ja.md)を生成し、新規186設計と
全フィールド・寿命の確認器が通り、実際にコンパイルした5故障も検出しました。
その捕捉の区切りではautomatic forkプローブが通り、Icarus 13.0合格・native未成功差分は21件でした。
[現在の比較](notes/icarus-13-comparison.ja.md)は両参照とも7件です。
旧未対応3テストは承認済みの別コミット`11096dc3`で移行し、ソース入力は変更していません。
[管理eventのカーネル段階](notes/managed-event-registry.ja.md)で世代付き同一性・実行時pin・
保持スコープのevent rootを提供し、20テストと32ビット全世代を検査しました。
[実行時所有の段階](notes/managed-event-runtime.ja.md)で、型付きのカーネル待機・trigger・monitor操作と
保留操作のpin自動所有を追加し、新規23テストと実際にコンパイルした16故障の検出を確認しました。
[型付きフィールドのprovider](notes/event-activation-roots.ja.md)と
[VMでのSIR event実行](notes/event-vm-boundaries.ja.md)で、型付き記憶域・待機/trigger・
実際の対象読み取りの捕捉を、既存のregion/slot回収境界へ接続しました。
通常/捕捉配列と入力/戻り値の受け渡しを手組みSIRで検査しています。
後続の[automatic eventの区切り](notes/instruction-event-execution.ja.md)で、scalar/固定配列の
宣言時の固有object、現在のevent SIRに必要なnative/SSA/転送の完全公開、物理行を増やす前の
回収を実装しました。VM12テストのSIR32設計、新規生成ソース176件、コンパイルした12故障の
検出が通りました。コンテナheapの回収時点とfinalの除外は保ち、
[過去の拒否期待値1件の移行](notes/automatic-event-expectation-migration.ja.md)は承認後に`4ba6b63d`で適用しました。
[ソースのevent入力引数](notes/event-input-execution.ja.md)を型付き転送へ接続し、
待機する呼び出しと遅延アクションのsnapshotでも共有します。[宣言初期化](notes/event-initializer-execution.ja.md)も
scalarと固定配列patternで同じ型付きコピーを使います。automatic構造体のeventメンバーも対応し、
object/refのインターフェースとevent値全体の対応も部分的です。SSAは型付きbodyワード数に
応じて保守的に保持し、最終使用直後の生存解析ではありません。制限と計測は実装ノートを参照してください。

ソースの[実行時indexによる固定配列event選択](notes/indexed-event-execution.ja.md)は、
独自160設計と厳格な方針境界16件が通り、コンパイルした4故障も検出しました。
load済みの名前付き/混合待機・遅延対象・明示的な`.triggered`を含み、妥当な定数対象は
既存dumpを保ちます。旧CLI入力は1byteも変えず、[別途承認した移行](notes/indexed-event-expectation-migration.ja.md)で
受理項目1個を追加し、古い診断6行だけを除きました。その以前の区切りでは全CLI14件とlocal CI全21確認が通り、
dev/ASan/UBSanは5,139/5,141、releaseは5,140/5,142で、各失敗0・既知スキップ2件でした。
その後の受動スイッチ実装では、上に記した別件の古いtran拒否期待2か所が失敗しています。

### 固定長配列ポートとネット配列

固定unpacked配列全体のinput/outputと、互換net同士のinoutを実行します。
異なる範囲・方向と二次元も宣言順で対応し、コピーはRHS全体を先に捕捉します。
別名ビュー、要素ごとの強度解決、疎なドライバ領域、定数要素のforce/release・慣性遅延、
未接続時の既定値・pullを含みます。整数・real・shortreal・stringの対応する値を扱い、
programの起源も保ちます。[実装と358ソースの検証](notes/fixed-array-port-execution.ja.md)を参照してください。
refポートは後から対応しました（上の表の「階層」）。
二状態net・chandleポートに対する厳格な診断は緩めません。

### programの終了

programのinitialと連続代入はreactive側で実行し、呼び出し・forkは領域と起源programを
継承します。`$exit` は起源のprogramのinitialと子孫を終了し、programのinitialを
起源に持たなければ無視します。各programの全initialが終わると残る子孫を終了し、
initialを持つ全programが終わるとfinalを実行して終了します。空のprogramだけでは
暗黙のfinishを行いません。[programの行列](../tools/gen_program_execution_matrix.py)は
124本、カーネル7本・SIR1本のユニットテストは終了・再利用・メタデータを確認します。
CLIは15組の不正入力と2インスタンスの識別を確認します。クラスオブジェクト・クロッキングブロック・
並行アサーションの対応は含みません。VCDはprogramとinterfaceのインスタンスを、インスタンスの段に数えるmoduleのスコープとして書き出します（WAVEFORM 2）。


### always_ffの式のイベント

[型付きwatchと制限](notes/always-ff-expression-execution.ja.md)は、明示的な先頭のイベント制御で
計算式・実行時のビット/配列選択・外の変数やnetへ書き込まない関数を使い、固定の項目・各辺・iffと組み合わせます。
ffの単一writer、追加の待機禁止、借りるフレームの所有を保ち、最初のinitialより先に監視を張ります。
独自814ソース・10単体と12のビルドした変異で、4値・広い値・privateな関数内の作業変数・
ヒープの参照先の置き換えも検証しました。class/event観測など既存の未接続の範囲は保ちます。



### 固定配列要素のnetポート

[静的な物理位置の対応](notes/array-element-port-execution.ja.md)により、4値のinput/outputを
固定配列の要素・そのpacked部分・連結へ接続します。aliasはソースの宣言順で対応し、
[実効ネット種別](notes/port-kind-execution.ja.md)はwired・pull・supplyもbitごとに扱い、
identityでつながる組ごとに暗黙の根を1つ作ります。強度の出所と未接続の要素・bitは保ちます。
[変換を伴う整数input/output](notes/converting-port-execution.ja.md)はstrongの方向付き代入を保ちます。
[静的な部分inout](notes/partial-inout-port-execution.ja.md)は値carrierを作らないidentityです。
force を観測する identity 接続と、配列を使う clocking source は既存の境界を保ちます。


## 動的コンテナの共通基盤

[実行仕様の修正案](notes/dynamic-containers-proposal.ja.md)は2026-10-23に承認済みです。
`Context::heap()`に、型付きコンテナの格納、深いコピー、安定した要素セル、上限付き
キューの変更、正確なトレース回収を実装しました。確保失敗は新しいオブジェクトを
巻き戻し、回収した項目は世代を変えて再利用するので、古いトークンが別の値を指しません。
これらはカーネルのAPIで、[従来の15テスト](../tests/unit/heap_test.cpp)、
[変換・スナップショット・記述子・回収・監視の16テスト](../tests/unit/heap_conversion_test.cpp)と
[独立したvalsemのモデル](../src/valsem/include/kirimasim/valsem/containers.h)で検査します。
100回の試行で252万操作が通過し、意図的な6種類の誤りもすべて検出しました。
ヒープの行列はnightlyの参照検査にも含まれます。

コピーは上限が違う同値な入れ子のキュー配置を受け付け、保持する各段でコピー先の
上限を適用し、切り詰めの警告を返します。配置の同値性は登録時に計算し、実行時の
確保やネイティブな再帰は不要です。`Heap::snapshot`は実際の元の型・上限を保ちます。
追加の検査は型・上限・値の432組、9種類の値の入り口、分岐する複合値、2,500段、
コピー・変更・スナップショットの10経路の各段階での確保失敗を含みます。
追加した6種類の変換の誤りを実際のヒープのアサーションですべて検出し、復元後も通過しました。

型付きコンテナ記述子、対象変数への参照、17種類のSIR命令（2026-10-23の基盤で16種類、
2026-10-25から`container.swap.values`を追加）、検証器・テキスト形式は
実装済みです（SIR_SPEC 5.8）。新しい10テストが型・上限の96組、49種類の不正入力、
引数の結び付き、固定配列内のコンテナへの参照を確認します。
VMから17命令を共通ヒープへ接続しました。[独立したSIRの25テスト](../tests/unit/vm_container_test.cpp)が
要素型・上限・格納先の216組、ref呼び出し72組、固定配列の選択、taskの待機をまたぐ
切り離したセル、valsemと比較するpacked書き込み、引数の副作用、不正な添字、警告と
エラーを検査します。空の場合や、同値なref仮引数・固定配列の転送でも実際の型を保ちます。
サイズ異常・ヒープ確保失敗はソース位置付きのError/ResourceLimitへ写し、メソッドの
警告はソース位置ごとに1回返します。意図的なVMの8種類の誤りも検出しました。

領域・スロットの処理完了後に自動回収します。型付きルートはスロットと固定配列、
生存中のプロセス・taskの実行フレーム、切り離したセルへの参照、遅延報告の引数、
NBAの値、保留ドライバ、保持中の値を含みます。通常の数値をハンドルと推測しません。
反復置換・追加削除24組、NBA12組、固定配列8組、遅延報告16組と、ルートだけが変わる
場合を検査し、100回反復してもプールの表が増え続けないことを確認します。
マーキング失敗は全値を保持します。プロセスの呼び出し中、終了要求後、final処理中は回収しません。

ヒープには読み取り・変更フックも追加しました。要素列と個々のセルの値を区別し、
確定した変更を通知します。同値の正規化済みの書き込み、失敗した操作、不正な選択は
変更を通知しません。5テストで書き込み40組、上限、入れ子、確保失敗、所有権と隔離を
確認し、意図的な8種類の誤りも検出しました。スケジューラは監視式の型付き読み取りを
捕捉し、弱いオブジェクト・セルの監視印と共通の変更順序で通知します。
選択・結び付きの変更で付け直し、切り離したセルは固有の識別子を保ちます。
VMのguard/watchの呼び出しと転送したrefも同じ機構を使います。呼び出した関数の
関数ローカルのコンテナは除外し、グローバルと階層名で直接読む値は依存先に残します。
新しいスケジューラの5テストが再評価、解除・再利用、記録数の上限、所有権、確保失敗を検査し、
VMでも私有・グローバル・階層読み取り16組、直接・関数経由の待機8組、失敗・終了処理4組を
追加しました。意図的な監視の8種類の誤りも検出しました。

動的サイズ配列の要素へのNBAは、セル参照経由を含め規格で禁止されています
（6.21・10.4.2）。直接のソースはslangが拒否し、独自SIRもVMが同じ理由で診断します。
要素のNBAはP1の未実装機能ではありません。適格なstatic変数への値全体のNBAとは区別します。

frontから共通ヒープへ接続し、SystemVerilogから実行できるようにしました。
[独自のソース行列](../tools/gen_dynamic_container_matrix.py)は240件で、8種類の実行場所、
1・4・32・65・129ビット、2値・4値と各機構の組み合わせを検査します。
さらに[連結・スライスの行列](../tools/gen_container_sequence_matrix.py)256件を追加し、
同じ8種類の場所と64ビットも含む6種類の幅を横断します。ソースは合計496件です。
固定・動的・キュー、配列を返す関数、入れ子の実際の上限、値の独立性、保持したref、評価順を検査します。
[CLIの検査](../tests/cli/run_dynamic_container_tests.py)は11件の位置付きエラーを確認します。
既存のソース本体・期待値は変更していません。

- 動的配列の`new[size]`、固定・動的配列による初期化、サイズ変更、`size()`・`delete()`。
  キューのパターン、スカラーの連結、添字、`[$]`・`[$+1]`、delete・insert・push・popと実際の代入先の上限。
- 整数・real・shortreal・string・null chandle・入れ子のコンテナ。
  コンテナを含む固定配列・unpacked構造体。代入、初期化、input・output・inout引数、関数の戻り値は値をコピー。
- 入れ子を含め、同値なキュー型のref引数が実際の上限を保持。待機する呼び出しは移動・切り離したセルを保持。
  メソッドは引数より前に対象の結び付きを、代入は対象の添字より前に右辺の値を捕捉。
- 適格なstatic変数への値全体のNBA・遅延付きNBA、ブロッキング代入内の遅延。
  明示的な`wait`と式の監視は型付きヒープ依存を使い、空のrefを関数へ転送する場合も待機を解除。
- アンパック配列の連結（10.10）を、固定長配列、動的配列、キューに代入できます。要素が
  アンパック構造体でもかまいません。項目には、単独の要素、固定長配列、動的配列、連想配列、
  キューと、それらのスライスを書けます。関数の戻り値、型付きパターン、条件演算子、配列メソッドの
  結果も使えます。各項目は左から1回ずつ評価し、すべて評価してから書き込みます。
  [164件の行列](../tools/gen_array_concat_matrix.py)で、項目の種類、要素の型、代入先、代入の形、
  場所、大きさを検査します。
- キューと動的配列を、固定長配列に代入できます（7.6）。実行時に要素の数が合わなければ、
  エラーを報告し、何も代入せずに実行を続けます
  （[規則](spec/SCHEDULER_SPEC.ja.md#162-kirimasim-の決まり)）。
- 代入先に代入パターンを書けます（10.9、A.8.5）。`'{a, b, c} = arr` や
  `s_t'{a, '{x, y}} = s` のように、型は付けても付けなくてもかまいません。要素には、変数、
  ネット（継続的代入とポート接続の場合）、選択、メンバ、連結、配列や構造体の全体、入れ子の
  パターンを書けます。ブロッキング代入、ノンブロッキング代入、遅延付きの代入、継続的代入、
  outputとinoutの引数、出力ポートで使えます。すべての値を読んでから、要素に書き込みます
  （[規則](spec/VALUE_SEMANTICS.ja.md#313-集合の代入unpacked-の配列と構造体)）。
  [183件の行列](../tools/gen_pattern_target_matrix.py)で、要素の種類、型、代入元、代入の形、
  場所、順序を検査します。
- 引き続き未対応の形は、構造体のコンテナへのノンブロッキング代入と、構造体の連想配列を
  項目にする連結です。
- 構造体を要素とするキュー、動的配列、連想配列を、構造体のメンバや固定長配列の要素に
  できます。`struct {int k; item_t c[$];} p[2], q[$];` のように、何段でも入れ子にできます
  （[規則](spec/SIR_SPEC.ja.md#42-集合型)）。
  [62件の行列](../tools/gen_enclosed_struct_container_matrix.py)で、コンテナの種類、
  入れる先、場所を検査します。引き続き未対応なのは、`struct {item_t r[2][$];} x[$];` のように
  2つのコンテナの間に固定長配列があるもの、コンテナの要素の中でそのようなメンバに宣言した
  既定値、そのようなメンバを乱数変数にすることです。
- 配列、構造体、コンテナの全体は、どこにあっても同じ値として扱えます。変数、オブジェクト、
  パラメータ、仮想インターフェースの先、ほかの配列の要素のどれでも同じです
  （[代入](spec/VALUE_SEMANTICS.ja.md#313-集合の代入unpacked-の配列と構造体)、
  [比較](spec/VALUE_SEMANTICS.ja.md#314-集合の比較)）。コピー、比較、`?:`での選択、引数、初期値に使えます。連想配列は、キーと要素がどちらも等しいときに等しくなります。`byte`の配列は
  `%s`で文字として表示でき、`$swrite`、`$sformat`、`$sscanf`の書き込み先にもなります。
  [570件の行列](../tools/gen_whole_value_matrix.py)で、型、場所、操作を検査します。
- キュー、動的配列、連想配列の中の構造体に、整数型の 1 次元固定長配列を持たせられます。
  [試験](../tests/cli/run_struct_array_member_tests.py)では要素の更新、構造体のコピー、
  `int a[2] = '{1, 2};` のような定数の初期値を検査します。新しく確保した行や存在しない行には
  宣言した初期値を使います（7.2.2、7.4.5、7.5.1）。行の内側の添字が無効なら要素の型の
  デフォルト値を返します。キューと動的配列では、`%p` と `%0p` がメンバの配列を宣言順に
  表示します（21.2.1.6）。[表示の試験](../tests/cli/run_record_pattern_tests.py)では
  96 通りの型と配置、引数を評価した時点の値、`$monitor` と `$strobe` を確認します。
  連想配列は `'{キー:値, ...}` の形で表示します。
  [行列](../tools/gen_associative_pattern_matrix.py)でキーと要素の型を確認します。
  キーがクラスの連想配列の表示は引き続き未対応です。
- 固定長の行の 1 要素を `ref` または `const ref` 引数にできます。タスクの待機中に
  呼び出し元が要素を削除したり配列のサイズを変えたりしても、タスクは元の要素を参照し続けます
  （7.10.3、13.5.2）。
- キューと動的配列の行は、`ref` 引数に渡せ、`q[0].sort()` のように並べ替えられます。行への `$fread` は
  引き続き未対応です。
- `q[low:high]`の読み取りは、キューを1回評価して境界式より前に値を捕捉します。
  境界は左から1回ずつ評価し、`$`は捕捉した長さを使います。負の下限・過大な上限は切り詰め、
  逆順・X/Z・範囲が重ならない場合は空を返します。広い符号なし境界は符号用の1ビットを確保します。
- 添字を明記した動的次元と、固定／動的次元が混在する`foreach`。動的配列・キューを
  要素とする固定配列、その後の整数のpacked次元を、宣言の左端から右端へ反復します。
  合法な固定・末尾次元の省略と、省略した動的次元の後に固定次元だけを反復する形にも対応。
  待機中もループ状態を保ち、`break`はforeach全体を終了、`continue`は最内の名前付き次元を
  進めます。[実行例](P1_FEATURES.ja.md#混在次元のforeach)を参照してください。
  配列クエリの次元には実行時の式も指定できます。固定次元、要素の次元が固定された動的配列・
  キュー、文字列に対応します。[実行例と残る境界](P1_FEATURES.ja.md#実行時の配列クエリの次元)を参照してください。

mainの[コンテナ条件式](notes/container-conditional-execution.ja.md)では、対応済みの
動的配列・キュー表現の`?:`を実行します。既知条件は片側だけ、不定条件は左から両側を捕捉し、
長さが異なれば空、不一致・不定な等価の要素は型の既定値にします。入れ子は内容で比較し、結果の
記憶域は独立します。独自351設計が実行場所9種類、ref、関数、遅延NBA、明示的waitを検査します。
未対応の要素表現や固定/動的オペランドを混ぜる形は未対応または未確認です。
固定の非パック配列の条件式も、入れ子の配列や非パック構造体を含む外側の要素全体を比較します。
異なる要素はビットごとに統合せず、Table 7-1の型の既定値を取ります
（IEEE 1800-2023 11.4.11、7.4.5）。`int`なら0、`integer`ならXです（6.11.2）。
構造体の既定値は、入れ子の配列・構造体も含めメンバーの宣言初期値を保ちます（7.2.2）。
回帰テストは2値・4値の整数、広幅、real、string、メンバーの既定値、副作用、
左右のオペランドを独立して捕捉することを検査します。

[検索メソッド](spec/VALUE_SEMANTICS.ja.md#79-実行時の配列メソッド2026-10-25承認)は対応する固定配列、動的配列、キューで使えます。連想配列でも、キーの順に使えます。キューの要素にクラスハンドルを使えます。仕様で挙げた操作では unpacked 構造体の要素も扱えます。
キューのスライスへの代入、内側に可変サイズの次元を持つ型への実行時の照会、固定 unpacked 配列など一部の要素型は対象外です。
先行次元を省略した後の名前付き動的 foreach 次元は固定版の slang が拒否し、
ループ変数も引き続き読み取り専用です。[ワイルドカードが呼ぶ関数の本体](notes/wildcard-function-dependencies.ja.md)は
暗黙感度から除外され、内部で対応するcontainerを読めます。[型付きの値全体の監視](notes/implicit-container-execution.ja.md)により、
適格な静的な整数コンテナをcomb/latch、先頭の`always @*`、直接の連続代入へ接続します。
静的に依存先を選び、同値のコピーは起床せず付け直し、値の変化はX/Zと確定順序を保ちます。
comb/latchへ寄与する要素選択、automatic/refの結び付き、入れ子の制御、非整数・入れ子の配置、
呼出先本体でコンテナを読む連続代入は診断を保ちます。forkの捕捉は既存のSIR_SPEC 7.5の
契約に従います。コンテナ全体への対応と、Icarusとの全面的な同等性は未完了です。

[契約](notes/implicit-container-observers-proposal.ja.md)と
[期待値の別途移行](notes/implicit-container-expectation-migration.ja.md)は2026-11-06に承認済みです。
[検証](notes/implicit-container-execution.ja.md#確認と制限)に、実行584件・保持する拒否12件と、
コンパイルした12故障を記録します。

不正なキュー添字への書き込みは格納値を変えず、`--bounds-check=off`でも
必須の警告をソース位置ごとに1回出します。packed選択や、転送・待機を経たrefからの
書き込みも対象です。読み取りやrefの束縛だけでは警告せず、切り離された有効な要素refには
引き続き書き込めます。キューの現在の要素数と同じ添字への書き込みは、警告なしで末尾へ
追加します。[CLI回帰](../tests/cli/run_queue_write_warning_tests.py)で、bounds-checkの
各モードにおける値・診断・回数カウンタを確認します。

### 実行時の配列メソッド

固定配列・動的配列・キューの`sum`・`product`・`and`・`or`・`xor`・`reverse`・
`sort`・`rsort`・`min`・`max`・検索メソッド・`map`を、共通の型付き変換で実行します。
連想配列では、整列以外の同じメソッドを使えます。どの`with`句でも、`item.index`が
要素のインデックスを返します（7.12.4）。整数の縮約は要素または
`with`式の幅・符号を使い、空でなければ最初の値から始めるため、単独のZも保持します。
承認済みのプロジェクトの規則で、空のproductは1、andは全ビット1、その他は0です。
実行時の呼出し式にも同じ規則を使いますが、slangが先に畳み込むparameterの形は制限が残ります。

整列のキーは整数・real/shortreal・文字列に対応し、同値の順序を保ちます。比較が確実に真の
場合だけ移動し、X/Z/NaNから全順序を作りません。既存の要素refは添字位置に残り、入れ子の
所有値の内部を指すrefはその値と一緒に移動します。純粋なキーを移動前に要素ごと1回評価します。
副作用のあるキーと、純粋性を未確認のユーザー関数呼出しは、位置付きの未対応診断にします。

min/maxは独立した上限なしキューを返し、空入力なら0要素、その他は元の要素をちょうど1個
返します。キーの副作用より前に受信配列の値を保持し、最初も含めキーを1回ずつ評価します。
宣言順で走査し、同値・不明な比較では先の候補を保ちます。名前付き・入れ子の`with`と、
スカラーキーを使う入れ子の動的コンテナ要素も検査しています。

`map`は、元の配列の範囲、大きさ、またはキーを持つ配列を返します（7.12.5）。結果は、その型の
配列を書けるところならどこでも使えます。検索メソッド・`min`・`max`・`unique`・`map`の結果の
要素がunpacked構造体のときは、代入だけで受け取れます。次の形はまだ拒否します。

- 1 以外の次元を指定した`index`と、構造体をキーにする連想配列の`index`・`_index`の形
- `q[0].sort` のような、コンテナの中の 1 つの配列の並べ替えで、`with` 句が何かを書くもの
- 構造体のキューと動的配列の`sort`・`rsort`
- アサーションのサンプル値の中の、`size`、`num`、`exists` のほかの配列メソッド

[169件の行列](../tools/gen_array_map_index_matrix.py)で、配列の種類、キーと要素の型、場所、
結果の使い方、書き換える`with`句を検査します。
[独自270件と直接テスト4件](notes/runtime-array-methods.ja.md)で、
実行場所、広幅値、実数・文字列・NaNのキー、参照、副作用を検査します。
承認済みの[縮約・整列](notes/array-methods-proposal.ja.md)と
[min/max](notes/array-extrema-proposal.ja.md)の決定には参照実装との違いも記録しています。

## システムタスク・関数・メソッド

用途ごとにまとめます。display/write/strobe/monitor 系は、ファイル出力の形と
`$swrite` を含め、`b`・`o`・`h` の接尾辞のある形にも対応します。

| 用途 | 対応する名前・形 |
| --- | --- |
| コンソール出力 | `$display`、`$write`、`$strobe`、`$monitor`、`$monitoron`、`$monitoroff` |
| 文字列への出力 | `$swrite`、`$sformat`、`$sformatf`。`$sformatf` の別名として `$psprintf` |
| 診断と終了 | `$fatal`、`$error`、`$warning`、`$info`、`$finish`、`$stop`、`$stacktrace`（タスクと関数の形） |
| 時刻 | `$time`、`$stime`、`$realtime`、`$timeunit`、`$timeprecision`、`$timeformat`、`$printtimescale` |
| 変換 | `$signed`、`$unsigned`、`$rtoi`、`$itor`、`$realtobits`、`$bitstoreal`、`$shortrealtobits`、`$bitstoshortreal` |
| 型と配列の問い合わせ | 対応する型への `$bits`、`$typename`、`$isunbounded`、`$dimensions`、`$unpacked_dimensions`、`$left`、`$right`、`$low`、`$high`、`$increment`、`$size` |
| ビットの問い合わせ | `$countbits`、`$countones`、`$onehot`、`$onehot0`、`$isunknown` |
| 整数の数学関数 | `$clog2` |
| 実数の数学関数 | `$ln`、`$log10`、`$exp`、`$sqrt`、`$pow`、`$floor`、`$ceil`、`$sin`、`$cos`、`$tan`、`$asin`、`$acos`、`$atan`、`$atan2`、`$hypot`、`$sinh`、`$cosh`、`$tanh`、`$asinh`、`$acosh`、`$atanh` |
| 文字列メソッド | `len`、`getc`、`putc`、`toupper`、`tolower`、`compare`、`icompare`、`substr`、`atoi`、`atohex`、`atooct`、`atobin`、`atoreal`、`itoa`、`hextoa`、`octtoa`、`bintoa`、`realtoa`。文字の添字アクセス |
| プラス引数 | `$test$plusargs`、`$value$plusargs`。コマンドラインの `+name` / `+name=value` |
| ファイル管理・出力 | `$fopen`、`$fclose`、`$fflush`、`$fdisplay`、`$fwrite`、`$fstrobe`、`$fmonitor` |
| ファイル入力・位置 | `$fgetc`、`$ungetc`、`$fgets`、`$fscanf`、`$fread`、`$ftell`、`$fseek`、`$rewind`、`$feof`、`$ferror`。STDIN |
| 文字列の入力 | `$sscanf` |
| メモリファイル | アドレス範囲の指定を含む `$readmemb`、`$readmemh`、`$writememb`、`$writememh`。メモリは、動的配列、キュー、添字が整数型の連想配列、配列の行やスライスでもよい |
| 乱数 | `$random`、`$dist_uniform`、`$dist_normal`、`$dist_exponential`、`$dist_poisson`、`$dist_chi_square`、`$dist_t`、`$dist_erlang`。`--seed` を種とするプロセスごとの `$urandom`、`$urandom_range` |
| VCD 制御 | `$dumpfile`、`$dumpvars`、`$dumpoff`、`$dumpon`、`$dumpall`、`$dumplimit`、`$dumpflush`。module、interface、program のインスタンスがスコープになる |

`a`・`ab`・`a+`・`a+b`・`ab+`の追記出力では、EOFを越えたシークや
押し戻した入力の読み取り後も、`$ftell`・相対`$fseek`・後続の読み取りが
書き込んだデータの末尾に合うように位置を保ちます。連続した書き込みは
バッファリングを維持します。[新規の位置回帰テスト](../tests/suite/proc/file_append_positions.sv)で
通常の更新モードとの違いも確認し、[FIFOテスト](../tests/cli/run_append_fifo_tests.py)で
シークできないファイルへの出力も保ちます。

### 書式と入力の制限

[ソースの`%p`・`%0p`](notes/source-pattern-formatting.ja.md)は共有の描画処理と型付きSIRへ接続済みです。
対応済みのスカラー・列挙型・固定配列/構造体・動的配列/キューを、定数/実行時の書式、
ファイル/文字列への出力、合法な遅延表示で扱います。[クラスハンドル](spec/SYSTEM_TASKS.ja.md#39-p-と-0p)は `Item@1` のようにオブジェクトのクラス名と生成順の番号で表示します。
同じオブジェクトを指すハンドルは同じ識別子になります。null のクラスハンドルは `null` と表示します。連想配列はキーの順に表示します。キーがクラスのものと、イベントには制限が残ります。

[固定集約値へのビット問い合わせ](notes/aggregate-bit-queries.ja.md)は、整数の末端要素を持つ
固定配列・構造体・構造体配列を既存のストリーミング処理へ通します（新規ソース136件）。
対応済みのautomatic、配列ref、集約値を返す関数も同じ変換処理を使います。
未対応の集約値の格納形式や、動的コンテナ・文字列のビットストリームを有効にする変更ではありません。

`parse`・通常コンパイル・`--dump-sir`は、動的サイズの型を返す関数呼び出しを含む
`$bits`をエラーにします（IEEE 1800-2023 20.6.2）。
[共通のfront検査](notes/bits-query-validation.md)は、定数化された宣言、次元、generate条件、
サイズキャストも調べます。固定サイズの戻り値への問い合わせは式を実行せず、
動的変数や固定ハンドル値を引数に持つ呼び出しにも従来の意味を適用します。

既存queueの要素値を変えたときの`$monitor`再表示は、[実ソースと独自SIRで確認](notes/pattern-sir-execution.ja.md)しています。
[20件の実ソースとschedulerの失敗・生存期間テスト](notes/heap-file-monitor-lifetime.ja.md)で、
heapを使うfile monitor、配列の置き換え、ファイルを閉じる処理、記述子の再利用、コールバックの
終了も確認しています。再入によるコールバック登録と、全ソースコンテキストでの対応は未確認です。

- `$strobe` と `$monitor` の引数から automatic 変数は読めません。
- 出力の変換指定は `%b`、`%o`、`%h` / `%x`、`%d`、`%c`、`%s`、`%e`、`%f`、
  `%g`、`%t`、`%m`、`%l`、`%%`。幅と対応するフラグを指定できます。
  精度と `+`・空白・`#` のフラグは実数変換用です。`%u`・`%z` はホストのバイト順で
  32ビットの生データを下位のワードから出力し、幅の上の端数をゼロで埋めます。`%u` は
  X/Zを0にします。通常・ファイル・遅延・文字列への出力は共通処理を使います。
  packed 変数はNULのバイトを保ち、文字列型では取り除きます。`%p`・`%0p`は上記の型付きの範囲に対応します。[`%v`](notes/strength-format-execution.ja.md)は完全なnet区間を保ち、net以外の整数はStrongで表示します。固定版slangはリテラルの幅指定を拒否し、実行時書式ではベクトル全体への幅指定に対応します。
- `$sformat` と `$sformatf` は実行時の文字列・packed 整数の書式に対応します。
  引数の過不足は警告して続けます。packed 書式に X/Z を含む形は未対応です。
  書式の後の文字列リテラルは、パーセント記号を含んでいても値として扱います。
- `$sscanf` と `$fscanf` は実行時の書式に対応します。2・8・10・16 進数、文字・文字列、
  実数の変換、フィールド幅、代入抑止（`*`）、`%%` を使えます。無書式の `%u`・`%z`
  （大文字も可）はホストの32ビットワードを整数・列挙型・packedの集まりへ読みます。
  幅の省略と0は代入先の幅、正の幅は転送のビット数です。空白・NULもデータで、
  不足したフィールドは代入しません。`%t`・`%v`・`%m` は、時刻、ネットの強さ、呼び出し元のスコープを読みます。packed 書式に X/Z があると入力を読まず `-1` を返します。
  出力引数が足りない場合は警告し、その変換の前で止めます。
- `$value$plusargs` は変換指定が 1 つの実行時書式に対応します。`%d`、`%o`、`%h` / `%x`、
  `%b`、`%e`、`%f`、`%g`、`%s` と、その大文字・`%0` の形を使えます。最初の一致を選び、
  一致しなければ出力の値を保ちます。複数の変換、先頭に `%%` のある接頭辞、X/Z を含む
  packed 書式は未対応です。
- `$fread` はスカラー整数の代入先と、整数の多次元固定メモリに対応します。
  整数の代入先ではstart・countの値で入力を制限しませんが、指定した式は左から1回評価します。
  SIR_SPEC 8どおり、整数の実引数をコピー入力時に評価し、正のバイト数を書き戻す時に
  代入先を再評価します。ヒープ要素を直接書いた式はその時点のコンテナから選び、実際のrefは
  既存の参照規則を保ちます。部分入力では未入力ビットのコピー入力値を保ち、0バイトなら
  書き戻しません。[期待値と実装の訂正](notes/fread-copyback-correction.ja.md)も参照してください。
  [153件の行列](../tools/gen_scalar_fread_matrix.py)で8種類の幅、2値・4値、9種類の
  実行場所と、引数・格納先の機構を検査します。
  残る次元が2段以上の整数メモリでは、start/countは線形な位置を表し、数値の小さい添字から
  大きい添字へ、右端の次元を最速で進めます。選択済みの接頭添字は後の引数より前に保持し、
  残り1次元なら従来どおり実際の添字を使います。[156件の行列](notes/multidim-fread-execution.ja.md)で、
  方向・部分入力・回数・initial/automatic/refを検査します。unpacked構造体の一次元メモリは、
  整数の末端メンバと入れ子の構造体を持てます。動的メモリ、構造体の配列・実数メンバ、
  多次元の構造体メモリ、unpacked共用体は未対応です。
- メモリファイル操作は、`ref` で渡した固定メモリ、参照の転送、待機する呼び出し、
  自動変数、配列の行への参照に対応します。writemem は `const ref` も使えます。
  [システムタスク仕様](spec/SYSTEM_TASKS.ja.md)と
  [使い方と制限](P1_FEATURES.ja.md)を参照してください。


## コマンドラインと波形

オプションの書式、既定値、実行の終了結果は、
[リファレンスマニュアル](REFERENCE_MANUAL.ja.md#コマンドラインオプション)を参照してください。

| 用途 | 実装済みのインターフェース |
| --- | --- |
| 実行・確認 | `kirimasim [options] <files> [+plusargs]`、`kirimasim parse`、[`kirimasim inspect`](spec/INTROSPECTION_SPEC.ja.md)、`--help`、`--version` |
| ソースとトップ | slangを通した`-f <file>`、`--top=<name>`・`--top <name>` |
| インクルードパス | `-I<dir>`・`-I <dir>`、`+incdir+<dir>`。ローカル探索の後にユーザー指定順で探索 |
| マクロ | `-DNAME[=value]`・`-D NAME[=value]`、`+define+NAME[=value]`。値の省略は`1`、明示した空の値は空のまま、最初の事前定義を保持 |
| モジュールライブラリ | `-y<dir>`・`-y <dir>`、`--libdir=<dir>`、`+libext+<ext>`。includeの探索とは別 |
| 時間の選択 | `--timescale=<unit>/<precision>`、`--mintypmax=min\|typ\|max` |
| 実行時に生成された未終了の子プロセス | `--max-procs=<n>`。既定1000000、0で無効。実行時に生成された未終了の子プロセスを数え、静的プロセス・終了後の保持記録は除外。拒否した子は開始せず、finalを実行し`resource_limit`・終了コード6（[検証](notes/process-limit-execution.ja.md)） |
| シミュレーションの上限 | `--max-time`、`--max-time-ok`、`--max-zero-delay`、`--max-slot-events`、`--max-steps`、`--max-call-depth` |
| 実行中の出力 | `--autoflush`。display・write・strobe・monitor ごとに標準出力をフラッシュ。標準出力宛のファイルタスクも含む。既定は無効 |
| 停止の方針 | `--stop=finish\|ignore\|error`（既定 `finish`）。`ignore` は呼び出し元を継続。`error` は理由 `stop` のまま終了コード 1。`$stop(2)` は継続後の実行終了時にも統計を要求する |
| 実時間の上限 | `--max-wall-time=<秒数>`。整数秒、0 で無効。コンパイルは含めず、`final` を実行して終了コード 4・理由 `wall_time_limit` で終了。`--max-time-ok` は適用しない |
| 乱数シード | `--seed=<n>` |
| ソース変数の初期値 | `--init-values=x\|zero\|one\|random`（既定`x`）。初期値のない4値整数変数と新規メモリ要素の既定値を選ぶ。明示初期値と不正な読み出しの標準値は保つ |
| 内部の確認 | `--dump-sir`、`--dump-sir=1`、`--load-sir=<file>`、`--stats=json`、`--result=<file>`、`--coverage=<file>`、`--coverage-root=<dir>`、[コードカバレッジ](USER_MANUAL.ja.md#code-coverage) |
| 範囲の診断（`dec94ff` から） | `--bounds-check=off\|warn`（既定は `off`）。不正な packed 選択・固定長配列の添字をソース位置ごとに 1 回警告し、最後にアクセス回数を出す。通常の読み書き・NBA の値は保つ |
| 除去されたパルスの診断 | `--report-pulses`（既定off）。慣性遅延が取り消した保留中の変化を、ソース位置と取消時刻付きの注記として毎回報告。値・スケジューリング・カウンタは保つ |
| 条件の診断 | `--cond-x=off\|warn\|error`（既定は `off`）。`if`・`?:`の条件と`case`の選択式に含むX/Zを検出。`warn`はソース位置ごとに1回警告し、評価回数を集計。`error`は設計の実行時エラーにする。値と分岐結果は保つ |
| VCD 出力 | `--wave=<file>.vcd`、`--wave-scope=<pattern>[,<pattern>...]`、`--wave-glitches`。4 値の波形。上記の dump タスクからも制御できる |

共通の入力形式は、両実行モードを対象とする`cli/common_input`の93項目で検査しています。
ファイルリストのパス、引用符、マクロ値、ライブラリ探索は、
[実行例](P1_FEATURES.ja.md#共通の入力オプション)と
[マニュアル](USER_MANUAL.ja.md#ライブラリモジュールの探索)を参照してください。

ソースの警告オプション`-W<name>`、`-Wno-<name>`、`-Werror[=<name>]`は、
parseと実行の両方で、指定順のままslangに渡します。生成した`cli/slang_warnings`の行列で、
有効化・抑制・重大度・順序・未知の名前・引数ファイル・ソース位置を検査します。
slangのソース診断が対象で、実行時の診断は文書化した各オプションで制御します。

[互換プロファイル](notes/compatibility-execution.ja.md)を `--compat=default|vcs|all` で直接指定できます。
固定版フロントエンドの動作と、変換前の厳格な実行用writer検査を使います。通常parseの受理と実行対応は別です。

[フロントエンドのエラボレーション上限4種](notes/elaboration-limits-execution.ja.md)を、実行・parse・SIR 出力で固定版slangに渡します。既定値は変えず、拒否はコンパイルエラー（終了2）です。

P1 完了時点では `--max-scc-iter` は予約されていました。P3 では両方の層でアイランド内の帰還の反復を制限します。既定は 65,536 回です。
[CLI 仕様](spec/CLI.ja.md)にあるオプションがすべて実装済みというわけではありません。
各ビルドの `--help` で確認してください。`--init-values`の自動変数の寿命と
独立したシード付き乱数については[初期値の実行例](P1_FEATURES.ja.md#ソース変数の初期値)を参照してください。
[native FST](notes/fst-execution.ja.md)を `--wave=<file>.fst` で選べ、VCD と対象選択・時刻・制御を共有します。`$dumplimit` は圧縮 block 単位の緩い制限で、viewer 互換性と性能は未確認です。
実時間の上限は、イベント実行前と VM の分岐（静的初期化を含む）で検査します。
待っているホスト側の処理を強制的に中断するものではありません。final は期限に止められず完了します。

## 残っている作業と対象範囲

[最初のスカラーspecify path範囲](notes/specify-execution.ja.md)は、2026-11-01承認の契約を
実装しています。native行列121件と単体82件で時間処理、文脈、force、観測を検証し、
凍結した102入力の参照棚卸しは別の記録として残します。従来の`specify_path`プローブは通過しました。
[11月19日の固定版での比較](measurements/2026-11-19/slang-e81bcd25-probes.json)には、`dense_udp_coverage` の成功と `real_net` の除外も記録しています。

承認済みの[単純な状態依存specify契約](notes/specify-state-dependent-proposal.ja.md)を
[実装しました](notes/specify-state-execution.ja.md)。元の40入力はnativeの期待値を満たし、
実装前の比較記録にはIcarus 13.0との一致32件、X/Z条件の差8件を残します。
拡張した行列はソース322入力と追加のFST観測2件です。拒否テスト2件の分類移行は別途承認され、
元の121ソースをすべて保ちました。P1ゲートの分母と2023年版本文との直接照合未確認は変えません。

| 状態 | 機能 |
| --- | --- |
| P1 完了時に P5 へ移した項目 | 行列の範囲を超えるクラスと動的コンテナの形、最初の範囲を超えるVPI、`%p`の残るハンドル/格納の形、未対応の`$fread`の形、上記の制限 |
| P1 完了時に P6 へ移した項目 | 行列の範囲を超えるスイッチレベル、残るspecifyパス・pulse control・timing check |
| P1のコンテナの接続 | 共通ヒープ・型付きSIR/VM・自動回収・ヒープ依存の待機を接続し、ソース496件で検査済み。言語側の残作業は上記を参照 |
| P2（完了） | P1 完了時の `241e6aaf` を基準に、SIR 形式 1 と C ABI 0.5 の共有境界を確定。[検証結果](notes/p2-runtime-review.ja.md) |
| P3（0.3.0 で完了） | 第 2 層の C++ 生成、静的アイランド解析、Ibex/CoreMark の両目標達成。[完了時の実測](BENCHMARKS.ja.md#p3-performance-targets) |
| P4（0.4.0 で完了） | 待機をまたぐ VM・native の呼び出し、組み合わせ回路の中間値の可観測性、島の融合評価。[完了時の記録](notes/p4-exit.ja.md) |
| P5（0.5.0 で完了） | UVM、DPI-C、制約付きランダム化、並行アサーションとサンプル値の関数、クロッキングブロック、仮想インタフェース、機能カバレッジ、cocotb が使う VPI。[終了の記録](notes/p5-exit.ja.md) |
| P6（0.6.0 で完了） | `trireg` ネット、`alias`、ビットごとにつなぐ `inout` の接続、ネットに宣言した遅延、パルスの制御を含むあらゆる形のモジュールパス、負の制限を含む 12 種のタイミングチェック、モジュールパスとタイミングチェックの VPI、`$sdf_annotate`。[計画](notes/p6-timing-plan.ja.md)・[受け入れの記録](notes/p6-acceptance-execution.ja.md) |
| P6 の埋め込み（0.6.1 で完了） | `kirimasim lib-create`：設計の DPI-C のライブラリと、SystemVerilog のホストがトップの代わりにコンパイルするラッパーのモジュール。kirimasim と Verilator 5.054 がホストとして動かし、インスタンスごとに波形のファイルを書く。[埋め込みの計画](notes/p6-embedding-plan.ja.md) |
| 0.6.2 に収録 | 条件を満たす生成コードの[並列実行](notes/p6-parallel-execution-plan.ja.md#実装)、静的な設計照会、行・分岐・トグルのカバレッジ、[UVM 高速化の 5 項目](notes/p7-uvm-baseline.ja.md)。[各フェーズの現状](../README.ja.md#フェーズ) |
| 閉じた完了一覧と P5 を超える後続段階の予定 | [P5 終了の記録](notes/p5-exit.ja.md#left-for-later)が後回しにした形 |
| 棚卸しする拡張・外部インターフェース | 暗号化IP、古いPLI、ツール固有の拡張。独自のプローブと互換方針を確認してから対応を判定する |
| 現在の言語の対象外 | VHDL・言語混在・アナログ・混在信号 |

この分類には[承認済みの範囲](spec/P1_SCOPE.ja.md)を適用します。
対話的デバッガと独自のPython APIも今後の予定です。

この一覧の言語機能は VM で実行できます。`--tier=native` では対応する RTL を生成 C++ で
実行し、同じシミュレーション内の残りのプロセスは VM が担当します。[cocotb の試験](../tools/run_cocotb_checks.py)では P5 で追加した VPI の範囲を検証します。[実行オプション](REFERENCE_MANUAL.ja.md#p3-の実行オプション)

## VPIの最初の実行範囲

0.7.1 の [VPI プラグイン](REFERENCE_MANUAL.ja.md#vpi-でスコープを走査する)では、`vpi_compare_objects` で参照先が同じかを調べ、`vpi_handle_by_multi_index` で複数次元をまとめて選択し、`vpi_handle(vpiModule, ...)` で所属モジュールを取得できます。[DPI-C のインポート関数](REFERENCE_MANUAL.ja.md#dpi-scalar-imports)では、`svGetTime`、`svGetTimeUnit`、`svGetTimePrecision` でスコープの時刻、時間単位、精度を取得できます。

[automaticの整数引数全体](notes/vpi-argument-declarations.ja.md)は、宣言範囲、scalar/vectorと既存の整数分類を保ちます。
packedビットのviewで読み取りと許可された即時書込みを行え、保存した親は元の呼び出しを捕捉します。
期限切れ・読み取り専用のbindingの検査も保ちます。automatic 変数は名前の検索でも
見つかり、値は[フレーム](spec/VPI_SPEC.ja.md)を通して読みます。

[次時刻のコールバック](notes/vpi-next-time-callback.ja.md)は時刻形式を検査し、負値・非有限の実数も含めて数値の値を無視します。読み取り専用コールバックからも登録でき、次の実際のスロットを観測し、自らスロットを作りません。通常のtimerの遅延の検査と丸めは保ちます。

[packedビットのview](notes/vpi-packed-bit-values.ja.md)は、親ベクトルが符号付きでも符号なしです。
整数・実数・十進文字列・callbackの値に選択結果の型を使い、親の宣言と隣接ビットを保ちます。

`--vpi=<file>`で[承認済み範囲を実行](notes/vpi-execution.ja.md)できます。登録task/関数、
静的な数値reflection、変数の書込み・force/release、対応callbackを接続済みです。
[net全体の書込み](notes/vpi-net-write-execution.ja.md)で、point netの即時depositと登録netの
force/releaseにも対応しました。[即時・遅延付き deposit](spec/VPI_SPEC.ja.md#値遅延モード予定されたイベントp56-スライス-2) は書き込み可能なネットに使えます。
force/release と同じく、ネットの[一部や要素](spec/VPI_SPEC.ja.md#ネットの一部要素強度)にも使えます。受動接続への deposit とその他の API は対象外です。cocotb 2.1.0 が使う VPI は P5 で動きます。

[変数releaseの結果](notes/vpi-release-results.ja.md)を、解除成功後に呼出し元へ返します。対応するnet全体のreleaseも、現在の値を指定formatで返します。

対応するstatic数値宣言全体とpackedのbit handleでは、
[`vpiObjTypeVal`](notes/vpi-object-value-formats.ja.md)が宣言情報からscalar・integer・real・vectorを
選び、読み取り・callback・対応するreleaseで返します。1ビットのpacked宣言はvectorのままです。
式・選択の全般、集約型、time専用形式まで含めた自動分類は残作業です。

## 確認の根拠と更新方法

- [シミュレーションスイート](../tests/suite/)：`values`、`proc`、`sched`、`cont`、
  `nets`、`hier` などに分けた実行例と期待値。
- [ユニットテスト](../tests/unit/)：値の意味、スケジューラ、実行時処理の検査。
- [未対応の形の行列](../tools/gen_unsupported_matrix.py)と
  [CLI の入力](../tests/cli/unsupported_matrix/)：拒否する具体的な形とソース位置の診断。
  キーワードの一覧より細かい範囲を確認できます。
- 仕組みごとの行列：[ストリーミング](../tools/gen_stream_matrix.py)、
  [列挙型の移動](../tools/gen_enum_step_matrix.py)、
  [実行時の読み取り書式](../tools/gen_runtime_scan_matrix.py)、
  [文字列の書式](../tools/gen_runtime_string_format_matrix.py)、
  [プラス引数の書式](../tools/gen_runtime_plusargs_matrix.py)、
  [構造体のメモリ](../tools/gen_fread_struct_matrix.py)、
  [参照引数のメモリ](../tools/gen_ref_memfile_matrix.py)、
  [バイナリ出力](../tests/cli/run_binary_format_tests.py)、
  [範囲の診断](../tools/gen_bounds_check_matrix.py)。
- 実装：[変換処理](../src/front/)、[インタプリタ](../src/vm/)、
  [ランタイム](../src/kernel/)、[driver](../src/driver/main.cpp)。

対応範囲を変えたら、日英の一覧、README の要約、該当するテストを更新してください。
使用例は `P1_FEATURES`、規定する動作は `docs/spec/` に置きます。
仕様書に予定があることだけを、実装済みの根拠にはしません。
