# kirimasim の構成

[English](ARCHITECTURE.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

**改訂（2026-10-24）：** 旧P2→P3・旧P3→P4・旧P4→P5と付け替え、新しいP2（SIR v1）を設けました（tier番号は不変）。[対応表](notes/phase-renumbering.ja.md)。

これは短い概要です。詳細な仕様は [docs/spec/](spec/) にあります。

P1は `241e6aaf` で完了と判定しました。記載したP1の範囲は第1層のインタプリタと共有カーネルで実行し、0.3.0 では第 2 層の C++ 生成と Ibex/CoreMark の両目標がそろい、P3 が完了しました。0.4.0 では、待機をまたぐ生成 C++ と VM の呼び出しと島の融合評価がそろい、P4 が完了しました。0.5.0 では、テストベンチの機能がそろい、P5 が完了しました。0.6.0 では、スイッチレベルのモデル化、モジュールパス、タイミングチェック、SDF の注釈がそろい、P6 が完了しました。0.6.1 では、設計のモデルをほかの SystemVerilog のホスト向けの DPI-C のライブラリにする `lib-create`（`embed` ライブラリ）が加わりました。0.7.0 では UVM 高速化と並列実行の評価を終え、[P7 が完了](notes/p7-exit.ja.md)しました。[P1 完了報告](notes/p1-m8-report.ja.md)・[P3 完了時の実測](BENCHMARKS.ja.md#p3-performance-targets)・[P4 完了時の記録](notes/p4-exit.ja.md)・[P5 終了の記録](notes/p5-exit.ja.md)・[P6 受け入れの記録](notes/p6-acceptance-execution.ja.md)

[P4](notes/p4-exit.ja.md) で VM と生成 C++ をまたいで待機する呼び出しに対応し、観測できる途中の信号変化を保ちます。0.7.1 では `--sim-threads=N` を指定すると、条件を満たす native のアイランドのうち独立な部分をワーカーで評価できます。結果はシミュレーションスレッドが順番に反映します。[ワーカーの選択](notes/p6-parallel-execution-plan.ja.md#実装)

## 処理の流れ

ソースと保存済み SIR は異なる段階から入り、検証後の実行経路を共有します。

![ソースと保存済み SIR は検証で合流し、VM と生成 C++ が同じカーネルで動く。](diagrams/execution-tiers.ja.svg)

kirimasim は slang のフォークのコミットを固定しています。[パッチ台帳](notes/slang-patches.ja.md)には各修正と、[パッチの方針](../CLAUDE.ja.md)に基づく上流への報告状況や保留の判断を記録しています。

## フェーズP2：tier 2の前にSIR v1を確定

P2 は `241e6aaf` を基準に SIR 形式 1 と実行時の C ABI 0.5 を確定しました。フロントエンドと読み手は同じ検証済み Design を渡します。全実行層がスロットとフレームの記述子を共有し、フレームには 8 バイト整列の 16 バイトセルを使用します。省略できる解析表は正準 SIR と解析の版に結び付けます。VM はカーネルを直接呼び、別にビルドしたモデルは版付き C 関数表を使用します。0.3.0 は C ABI 0.5 を使い、ループ変数の集約反映に信号サービス 10 の版 2 を追加しました。[境界の検証](notes/p2-runtime-review.ja.md)・[実行 ABI](spec/RUNTIME_ABI.ja.md#42-カーネルの関数表)

## 3 つの実行の層と、1 つのカーネル

第1層と共有カーネルは、[P1の対応一覧](P1_SUPPORT.ja.md)に記載した現在の
範囲を実装しています。
第 2 層は対応する RTL を生成 C++ で実行し、同じシミュレーション内のその他のプロセスは VM が実行します。native のキャッシュには生成ソースと共有モジュールを保存します。第 3 層は今後の候補です。[native の使い方](USER_MANUAL.ja.md#native-workflow)

| 層 | 概要 | 役割 |
| --- | --- | --- |
| 1：VM | SIR を直接解釈する | 短い起動時間と、対応する機能の正しさの基準 |
| 2：C++ の生成 | SIR を前もって C++ にし、共有ライブラリとしてビルドする | 対応する RTL の高速化 |
| 3：JIT | テストベンチの頻繁に動く関数を、実行時にコンパイルする | 後で。第 2 層の後に決める |

どの層も、プロセスを同じ形で**実行カーネル**に登録します。再開関数と、プロセスの状態（automatic変数、再開位置、待機をまたいで保持する一時値、保留している違反とアサーションの報告）を持つフレームです。待機を伴う可能性があるタスク呼び出しでは、そこに呼び出しフレームを連結します。共有カーネルはスケジューリング、値演算、オブジェクトの記憶域と回収、波形、実装済みの VPI サービスを担当します。VM と native のプロセスが、SystemVerilog のイベントリージョンと効果の処理を共有します。P5 では制約付きランダム化、DPI-C、単一クロックの並行アサーションと機能カバレッジに対応しました。0.7.1 では[行・分岐・トグル・式・FSM のカバレッジ](USER_MANUAL.ja.md#code-coverage)も記録できます。

`kirimasim inspect` はより短い経路を通ります。ドライバはエラボレーション後の設計を `introspect` に渡し、SIR への変換やシミュレーションを行わずに静的な階層を組み立てます。[設計照会のモデル](spec/INTROSPECTION_SPEC.ja.md)

設計のもとにある考え：

- **名前ではなくスロット。** 信号と変数はフラットな格納領域に置き、スロットの番号で指します。名前は、VPI、波形、診断のためだけに持ちます。
- **4 値のワード。** 値は 64 ビットの `(a, b)` のワードの組の配列で、ビットの意味は VPI の aval と bval と同じです（0 = (0,0)、1 = (1,0)、Z = (0,1)、X = (1,1)）。どの入力にも X と Z が無いときは、演算は 2 値の高速パスを通ります。
- **既知入力の高速経路。** 対応するアイランドには、生成コードの専用経路を用意できます。4 状態の実行では、検査対象の入力に X/Z がないときにこの経路を使います。`--state=2` は別の 2 状態近似モードです。
- **意味の定義は 1 つ。** 各演算の意味は、`valsem`の遅い参照実装に定めます。整数演算は1ビットずつ計算し、コンテナの値は独立したセルのモデルを使います。速い版はそれと突き合わせてテストします。
- **大域の状態を持たない。** シミュレーションの状態はすべてコンテキストのオブジェクトに置くので、1 つのOSプロセス内で複数のシミュレーションを動かせます。

### 生成コードと VM の間のフィードバック

この例では、2 ビットの変数を使います。A は生成 C++ で動き、B は VM で
ループを使って 1 ビットずつコピーします。カーネルは元の順序で
各処理を実行します。A が 2 度目に `11` を書いても `a` は変化せず、B は起きません。
2 つの処理が同じ循環成分にあっても、[メンバー単位のフォールバック](spec/CODEGEN_SPEC.ja.md#静的アイランド内のメンバー単位のフォールバックp15-m1)
を適用します。

[![初期値 00 から、A と B が順に 01、次に 11 を書く。A が再び 11 を書いた時点で B は起きず、収束する。](diagrams/p15-mixed-feedback.ja.svg)](diagrams/p15-mixed-feedback.ja.svg)

## 型付きコンテナのヒープと第1層との接続

[GC root](GLOSSARY.ja.md#gc-root)は待機やコールバックをまたいで格納領域を保持するため、呼び出しから戻っても、その領域の寿命が終わるとは限りません。

[承認済みの契約](notes/dynamic-containers-proposal.ja.md)は、SIR_SPEC 4.2.1と
RUNTIME_ABI 6に反映済みです。Contextはスロットと文字列に加えて、
[`Heap`](../src/kernel/include/kirimasim/kernel/heap.h)を持ちます。配置の記述子はワードと
入れ子のコンテナへの辺を表し、slang・SIRに依存しません。空はトークン0、非空の
コンテナと安定した要素セルは世代付きトークンを使います。キューの移動は残るセルを
保ち、置換・削除で切り離したセルも参照から届く間は保ちます。値のコピーは独立した
要素を作り、入れ子のコンテナも深くコピーします。

確保はトランザクションを使い、失敗時は代入先を変える前に新しいオブジェクトを
巻き戻します。回収時は、先に確保した空き項目の格納域へ添字で戻します。コピーと
トレースは反復で行います。`Heap::collect`は明示したコンテナ・セルのルートをたどり、
到達不能な項目を世代を変えて再利用します。印付けに失敗すれば何も解放しません。
独立したモデル、確保失敗、深い入れ子、古いトークン、Context間の分離をテストします。

カーネルのAPIと型付きSIRの記述子・参照・命令、検証器・テキスト形式は実装済みです
（SIR_SPEC 5.8）。カーネルのコピーは入れ子の各段でコピー先の上限を適用し、
スナップショットは実際の元の型を保ちます。VMは型付きのオペランドをAPIへ写し、空でも
実際の対象型を保つ変数参照と、安定したトークンを持つセル参照を使います。
独自のSIRの24テストが実行・呼び出し・待機・エラーへの写像を検査します。
領域の処理完了後とスロットのarena解放後に、VMの実行中だけ登録するフックが
型付きスロット、生存中の実行フレーム、セル参照、遅延報告の引数、スケジューラの
保留値を公開します。通常の数値をハンドルとして解釈しません。
ヒープかルートの変化で回収し、マーキング失敗時は何も解放しません。
プロセス・guardの呼び出し中、終了要求後、final処理中は実行しません。
SSA一時値は待機をまたげません（SIR_SPEC 5.1）。classオブジェクトは下記の型付き記憶域とルート経路に対応します。
VPIの静的な数値bindingと、検証済みの物理net書込みは接続済みです。
object・コンテナhandle向けのDPI・VPIルートの提供は今後の実装です。
ヒープの読み取り・変更フックは要素列とセルの値を区別し、確定後に通知します。
スケジューラは読み取りを捕捉し、弱い型付きの依存先を付け直します。呼び出した関数の
関数ローカルのコンテナは読み取り専用の到達性の問い合わせで除外します。共通の変更順序へ通知を
入れ、VMは次の命令へ進む前に変更を公開します。最後の待機解除で元のフックへ戻し、
インタプリタのフレーム破棄前にVMの待機を外します。
frontは[検証済みの言語範囲](P1_SUPPORT.ja.md#動的コンテナの共通基盤)で、型付きヒープ命令、
結び付きのref、値の捕捉・コピーを生成します。動的foreachの境界は待機をまたぐフレームへ置き、
次元クエリはコンテナの長さを使います。パターンの一時値は全要素を保持し、同値なref型を
通す場合も実際の変数へ代入するときに上限を適用します。残る言語の形と暗黙のヒープ感度は
位置付きで未対応と診断します。実行時の連結とキューの読み取りスライスは同じ型付きループを
使います。上限なしの一時キューへ要素を変換してから、実際の言語の代入先で上限を適用します。
スライスの正規化は広い符号なし添字を保ち、X/Zの範囲は通常の分岐規則で空になります。
コンテナ全体とIcarusの範囲への対応は未完了です。

## 型付きpattern表示とmonitorの依存

`4c69843`では、SIRの独立したPatternIdと不変の表示レイアウトを、検証器・text・VMへ
接続しています。VMは型付きpayloadから借用viewを作り、共有カーネルのrendererが
表示規則を適用します。packed範囲・enum・入れ子の固定形状・動的コンテナを明示し、
実行中の名前検索やソース型の推測を増やしません。frontはソース引数を一度だけ保持し、
定数・runtimeの`%p`・`%0p`を[記載した型付きの範囲](notes/source-pattern-formatting.ja.md)で
接続します。runtimeでは元のスカラーと両形式の表示を保持し、パターンのmonitorは
表示文字列ではなく切り離した元の値を比較します。

schedulerは実際のPostponedのmonitor本体を実行する間にheap依存を捕捉し、要素値の変更を
再表示へ伝えます。依存は弱い参照で、登録の生存期間とともに外します。kernel APIとVMは
file monitorにも接続しています。heap file-monitorの組み合わせは、2026-10-25の
[独自ソース20件](notes/heap-file-monitor-lifetime.ja.md)で検査しました。コールバックからの
再登録・再確保と、その他のソースの文脈には、より広い証拠が必要です。
[実装と検証範囲](notes/pattern-sir-execution.ja.md)を参照してください。

## 代入値の保持と待機

[スナップショット](GLOSSARY.ja.md#snapshot)は先に選んだ値を保持するため、代入の待機中に元の値が変わる場合に意味を持ちます。

frontは集約代入の右辺の全leafを保持してから、対象の実行時の添字を評価します。
コンテナのleafは捕捉時にスナップショットを作るので、後のフィールド式が先に保持した
値を変更しません。通常代入・即時NBA・遅延付きNBAは共通の変換を使い、実行時に
選ぶ固定の部分配列と構造体要素の配列メンバーにも対応します。既存のSIR命令で
承認済みの評価順を実現し、VM命令やカーネルのスケジューリング規則は追加していません。
[集約値の保持](notes/aggregate-value-capture.ja.md)を参照してください。

ブロッキング代入内の`repeat(count) @(...)`は、先に評価した右辺と型・幅を保った
回数をフレームに保持し、通常のSIRの待機をまたぎます。回数は1回だけ評価し、
非正数・X/Zなら待機を省きます。実際の代入先は待機後に選びます。SSA一時値自体は
待機をまたぎません。[繰り返しイベント制御](notes/repeated-event-controls.ja.md)を
参照してください。集約値全体も専用の型付きフレームのスナップショットでブロッキングの
代入内制御をまたぎ、実際の添字を待機後に評価します。
[集約値の時間制御](notes/blocking-aggregate-timing.ja.md)も参照してください。
ソースのイベント制御付きNBAは、発行元プロセスから独立した保留処理として、捕捉した値・代入先・
イベント制御を保持します。発行元を停止したり、ブロッキングの繰り返し待機へ展開したりはしません。
[ソースevent-NBAの変換と残る制限](notes/event-nba-source-execution.ja.md)を参照してください。

図は、ブロッキング制御とイベント制御付きNBAで、待機中の状態を誰が保持するかを比較します。
対応するソースの形と型は、上記の各ノートで確認してください。

![ブロッキング制御はフレームに右辺を保持して待機後に代入先を選び、イベント制御付きNBAは独立した保留処理が捕捉済みの値と代入先を保持する。](diagrams/assignment-capture.ja.svg)

表には、集約代入に共通する捕捉の規則も含めます。

| 仕組み | 保持する値・状態 | 代入先を選ぶ時点 | 発行元プロセス |
| --- | --- | --- | --- |
| 集約代入の捕捉 | 右辺の全leafと、コンテナのスナップショット | 右辺の捕捉後に実行時の添字を評価 | 捕捉だけでは待機を追加しない |
| ブロッキングの代入内制御 | 型付きフレームのスナップショット。繰り返しイベント制御では評価済みの回数も保持 | 待機の後 | 制御を待つ間は停止 |
| イベント制御付きNBA | 保留処理が値・代入先・イベント制御を所有 | 処理を予約するときに捕捉 | 続行し、保留処理が待機を所有 |

[多入力UDPの実行](notes/wide-udp-inputs.ja.md)は、共有カーネルの一致判定と安定した入力getterを
使います。prefixビューで端子順を保ち、評価器の可変長の作業用確保を避けます。VMは
型付きの入力を転送し、密なソースの網羅性検査はslangの別のコンパイル境界として残します。

[fork内の宣言](notes/fork-local-declarations.ja.md)は、実行する子を作る前に、親で既存の
寿命の処理を使います。static記憶域は共有し、捕捉のないautomatic宣言は親フレームで
初期化します。宣言をプロセスにせず、宣言だけなら待機も出しません。カーネルAPIやSIR命令は
追加しません。子が捕捉するautomatic記憶域は、承認済みの[呼び出し/寿命の契約](notes/automatic-capture-proposal.ja.md)
（2026-10-25）に従います。[ソースからの捕捉の変換](notes/automatic-front-capture.ja.md)は、
対応する型の範囲で共有の字句環境を構築し、子孫プロセスが使う記憶域を保持します。
残る型・eventの制限は、[automatic記憶域の実行範囲](P1_SUPPORT.ja.md#automatic記憶域の実行境界)を参照してください。

## オブジェクトの同一性・式の監視・保持するscopeの活動

[classのソース変換](notes/class-source-execution.ja.md)は、canonicalな型・フィールド・メソッドの識別をSIRへ結び付けます。
Contextが所有する型付きオブジェクト記憶域とVMのルートが、対応する呼び出し・待機・回収をまたいで受け手と値を保持します。
仮想呼び出しは名前の実行時検索ではなく、数値のメソッド情報を使います。
[明示クロックの本体](notes/class-clocked-execution.ja.md)も同じobject/callの経路を使い、
トリガー評価は別の監視ルートとして検査します。object依存の観測、managedなフィールド、property対象には制限が残ります。

[式のイベント](notes/always-ff-expression-execution.ja.md)は通常の待機とフロントエンドの変換を共有します。
型付きwatch/iffは検証したprocessのframeを借り、VMがinitialの動作より先に監視を張ります。
既存カーネルの監視とffのwriter/待機の制限を使います。

[名前付きforkのdisable](notes/named-fork-disable-execution.ja.md)は、親子の寿命のリンクを通じて数値のscopeの活動を保ちます。
終了した親の管理記録が子孫に必要でも、生きた子の数には含めません。
[配列要素ポート](notes/array-element-port-execution.ja.md)も、aliasのソース範囲を物理位置へ変換して強度のidentity edgeを作ります。
ソース名の個別扱いではなく、共有する意味の経路です。用語は[用語集](GLOSSARY.ja.md)を参照してください。

## 値への射影前の駆動強度の区間

[物理ドライバの出所](GLOSSARY.ja.md#physical-origin)は独立した駆動の寄与を識別するもので、同じドライバの別名を追加のドライバとして数えないために使います。

共有カーネルはVALUE_SEMANTICS 5.2–5.4の完全な強度の区間を公開します。
`StrengthRange`が符号付きの両端点を保持し、`resolveStrengths`は任意の区間、
`resolveStrengthBit`は片側マスク付きドライバワードを解決します。`strengthValue`が
明示的な4値への射影です。既存の値の解決も同じ計算へ委譲し、メタデータの保持で
値の規則を分けません。

高速版の点状態集合は確保なしのC++20で、独立した`valsem::resolveSignals`は選択を
直接列挙します。全区間ペア、単一ドライバのマスク、順列、広いワードの各ビットを照合します。
[APIと検証範囲](notes/strength-range-foundation.ja.md)を参照してください。登録済みの強度ネットは、
完全な区間をContextが所有する記憶域に保持し、型付きSIR・VM命令で転送します。値の監視には
4値への射影を使い、内部の強度依存は射影値が変わらない強度だけの変化にも反応します。
[ネット状態の一括公開](notes/strength-store-publication.ja.md)と
[宣言済みネットワークの実行](notes/strength-network-execution.ja.md)を参照してください。

静的な強度のドライバは、L/Hの全幅の2値sideマスクを持ち、64ビットワードの途中で始まる
半分も保持します。[広いマスクのfront/VM経路](notes/wide-gate-strength.ja.md)は同じ
カーネルのネット解決処理を使い、新しい強度方針や解決済み区間の格納は追加しません。

[MOS・スイッチの調査](notes/mos-switch-investigation.ja.md)には、承認済みの
[MOS・スイッチの契約](notes/mos-switch-proposal.ja.md)の根拠となった観測を記録しています。
[有向MOS](notes/source-mos-execution.ja.md)と[受動スイッチのソース実行](notes/source-passive-execution.ja.md)は、
記載した静的端子に対し、物理ドライバの所有権、完全な強度の転送、共有スケジューラを使います。
[force基盤](notes/strength-force-foundation.ja.md)は、カーネルでノード単位の原子的な一括更新を提供します。
[ソースのforce/release](notes/strength-format-execution.ja.md)、[捕捉した強度の書式](notes/strength-format-execution.ja.md)、
[VPIのnet全体への書込み](notes/vpi-net-write-execution.ja.md)は、共有の物理ドライバモデルを使います。
より広いportの形と、VPIのnet部分・遅延書込みは残作業です。
現行の制限は[P1の対応一覧](P1_SUPPORT.ja.md)を参照してください。

## ライブラリ

依存は、ここに挙げた向きだけです。

| ライブラリ | 中身 | 依存してよいもの | 状態 |
| --- | --- | --- | --- |
| `front` | slang を呼び、その結果を SIR に変換する | slang、`sir` | P1 の範囲の構文を変換する。ほかは未対応として報告する |
| `sir` | SIR の定義、検証器、テキスト形式 | なし | 定義、型の表、検証器、テキスト形式 |
| `analysis` | X 到達解析、静的アイランド、レベル化、可観測性 | `sir` | 静的アイランドを選び、依存順と帰還の強連結成分を求める |
| `vm` | 第 1 層 | `sir`、`kernel`、ソルバーのインターフェース | SIR を解釈し、インターフェース経由でソルバーに制約を渡す |
| `codegen` | 第 2 層（C++ の生成とビルド） | `sir`、`analysis` | 対応する RTL の本体を C++20 に変換する |
| `kernel` | 実行カーネル | libfstapi（private な native FST backend）。任意の依存は `solver_adapter` と `fiber_backend` を通してだけ、C++ のインターフェースとして見る | すべてのイベントリージョンを持つスケジューラ、スロットの格納、4 値のワードの演算、ネットの解決、UDP の表、ファイル入出力、書式と読み取り、文字列、VCD/FSTの出力、型付きコンテナのヒープAPI、イベントの回数、コンテキスト |
| `solver_adapter` | 制約の求解 | `sir` と選択したソルバー | インターフェースは常に用意し、既定の実装は Z3 を使う |
| `fiber_backend` | DPI-C タスクの中断と再開 | ファイバーの実装だけ | 対応環境ではカーネルがスタックの切り替え処理をビルドする |
| `valsem` | 値の意味論の参照実装 | なし | 値演算命令、エッジ、駆動強度を考慮したネット値の解決、UDPの表、整数コンテナのセルのモデル |
| `embed` | DPI-C ライブラリの生成 | `sir`、`kernel`、`vm` | `lib-create` でライブラリ、ヘッダー、SystemVerilog のラッパーを出力 |
| `introspect` | 設計の静的な照会 | slang | `inspect` が表示するモデルを作成 |
| `targets` | 行と分岐の測定点の条件 | slang、`analysis` | 独立した実行ファイル `unr-targets` の対応表を作成 |
| `driver` | `kirimasim` のコマンドライン | すべて | コンパイルと実行、`parse`、`--version`、入力のオプション、`--dump-sir`、`--stats=json`、実行の上限、SIGINT での停止 |

同じ向きを図にしたもの（矢印は「依存する」。表と食い違ったときは表に従います）：

```mermaid
flowchart TD
    driver["driver<br/>the kirimasim command"]
    front["front"]
    vm["vm<br/>tier 1"]
    codegen["codegen<br/>tier 2"]
    analysis["analysis"]
    kernel["kernel"]
    valsem["valsem"]
    sir["sir"]
    slang["slang<br/>(external, pinned)"]
    solver["solver_adapter (P5)"]
    fiber["fiber_backend (P5)"]
    driver --> embed
    driver --> introspect
    driver --> targets
    embed --> sir
    embed --> kernel
    embed --> vm
    introspect --> slang
    targets --> slang
    targets --> analysis
    vm -.-> solver
    driver --> front
    driver --> vm
    driver --> codegen
    driver --> kernel
    front --> slang
    front --> sir
    vm --> sir
    vm --> kernel
    codegen --> sir
    codegen --> analysis
    analysis --> sir
    solver --> sir
    kernel -.->|"C++ interface only"| solver
    kernel -.->|"C++ interface only"| fiber
```

この配置から従う決まり：

- `kernel` は利用者の設計と一緒にリンクされるので、slang にも LLVM にも依存しません。公開ヘッダは、生成コードが読むので C++20 です。
- `-DKIRIMASIM_WITH_Z3=OFF` で Z3 の実装を外せます。[DPI のスタック切り替え](../src/kernel/dpi_fiber.S)はシミュレーションスレッドで行います。[カーネルのビルド設定](../src/kernel/CMakeLists.txt)で対応環境を選びます。

## 正しさと性能の確かめ方

- 速い値の演算は、乱数の入力で `valsem` と比べます。
- `--tier-check` は生成コードの書き込み、予約した NBA、ループ変数の集約効果を VM と照合します。Linux Release CI は 3 経路でもスイートの出力を比較します。[再現手順](VALIDATION.ja.md#compare-execution-modes)
- **イベントの回数**（`--stats=json`、`PerfCount` のテスト）で、機械の負荷によらず処理量の変化を検出します。このテストの通過だけでは実行速度は分かりません。実時間と最大 RSS は `tools/bench.py` で別に測ります。[性能の仕様書](spec/PERFORMANCE.ja.md)を参照してください。

[![P4 の融合評価では専用コピー上で生成コードの書き込みを記録し、実状態への VM の書き込みと順番に照合する。容量超過や不一致は終了コード3となる。](diagrams/fusion-tier-check.ja.svg)](spec/RUNTIME_ABI.ja.md)

VPIの[承認済みの入口](notes/vpi-execution.ja.md)には、1個のguard付きcurrent-Context TLS
ポインタを使い、入れ子の呼出しと復帰で元の値を復元します。登録、reflection、callback、
戻りbuffer、ライブラリの寿命の状態はContextが所有します。
