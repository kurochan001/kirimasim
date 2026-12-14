# P12 M5：FSM カバレッジ — 提案

[English](p12-m5-proposal.md) · 英語版が正本です。この日本語版はそれに従い、食い違うときは英語版が優先します。

日付：2026-12-14。基準 `280775f7`。状態：**2026-12-14 に承認。** どの問いも推奨のとおりです。 [2026-12-14 の引き継ぎ](claude-code-handoff-2026-12-14.ja.md)の項目 A4 です。引き継ぎは、M5 も M4 と同じ二段階で進めるよう求めています。[P12 計画](p12-code-coverage-plan.ja.md)のマイルストーン M5 を扱います。計画の承認項目 7 は、FSM を認識する規則を別の提案にするよう求めています。形は[承認された M4 の提案](p12-m4-proposal.ja.md)に倣います。この文書で `docs/spec/`、コード、試験は変わりません。下に提案する文言は、M5 のコードより前に、M5 の仕様の commit で `docs/spec/` に入れることになります。基準では M4 の規則は承認済みで、そのコードはまだ `main` にありません。

**動かしたもの。** 調査には三つの道具を使いました。

- kirimasim 0.6.1。基準で release プリセットでビルドしました。`--version` はコミット `280775f7f110` と AppleClang 21.0.0 を示します。バイナリの SHA-256 は `96d6170b` で始まります。
- エラボレーション後の木には、固定したコミットの slang 12.2.0+1340a98f4 を使いました。
- 作業用ディレクトリに置いた Python のスクリプト。コミットしていません。方法はこの文書に書きます。

ホストは 18 CPU の Apple M5 Max、macOS 27.2.1 でした。ほかの作業で負荷の平均が 19〜100 あったため、**時間は測っていません。** 下の数はすべて、実行か木から数えた回数です。

## 要約

- **規則。** 推奨は規則 R です。
  - **候補**は、エッジで制御されるプロセスで書かれる変数のうち、列挙型を持つか、`case` 文で選ばれるものです。
  - 候補は、四つの条件を満たすとき**認識**されます。
    - エッジで制御されるプロセスだけで、変数全体として書かれる。
    - 次の値は常に、定数、自分自身、または次状態の変数一つで、その変数の値も定数か保持である。
    - レジスタを読む条件のもとで定数が書かれる。
    - 異なる定数が二つ以上書かれる。
  - **認識されない候補はどれも未計測の行を一つ持ちます。** 理由は、最初に満たさない条件です。
  - **状態**は、書かれる定数、レジスタに対する `case` の定数の項目、列挙型のメンバーです。
  - **遷移**は、次状態の論理が名指す弧です。各弧は、囲む `case` 項目の状態から、書かれる定数へ向かいます。
- **数え方。** レジスタは、M3 がトグルをサンプルするのと同じ所、つまり完了した各タイムスロットの終わりでサンプルします。
  - 最初のサンプルと、前と異なる各サンプルは、その状態、`unknown`（x か z）、`other`（状態でない値）のどれかへの入場として数えます。
  - 二つの状態の間の変化は、その弧を数えます。コードがその弧を名指さないときは `arc@other` を数えます。
  - 自己遷移は点ではありません。
- **調査。**
  - **Ibex**（インスタンス 34、設計のレジスタ 69）：候補 7。認識 5 で状態 28、弧 58。認識されないもの 2。
  - **CVA6 の合成ビュー**（インスタンス 333、レジスタ 402）：候補 20。認識 14 で状態 76、弧 182。認識されないもの 6。
  - 調べたほかの規則のうち、列挙型の規則は、列挙型のない Ibex のビューでは何も見つけず、CVA6 ではデータのレジスタを 4 個取ります。次の値が定数のレジスタすべてを取る規則は、1 ビットのフラグを取ります。Ibex で 1、CVA6 で 4、CVA6 のアダプタで 3 です。
- **どの段でも同じ回数。** 8,192 サイクルの実行 16 回で、両方の設計、両方の状態モード、四つの経路を試しました。アイランドなしの VM、アイランドありの VM、ネイティブ、`--tier-check` です。
  - 各タイムスロットの終わりの値を記録する FSM のスコープの波形は、四つの経路でバイト単位で同じでした。そこから導いた FSM の回数も同じでした。
  - 行と分岐の回数は、M2 のとおり、アイランドを使う三つの経路で等しく、アイランドなしの VM では違いました。
  - CVA6 のトグルの回数も、アイランドなしでは 12 行が違いました。これらは FSM のレジスタではありません。6 節を見てください。
- **コスト。**
  - 8,192 サイクルの実行にはタイムスロットが 16,386 あります。FSM のサンプルは各スロットで Ibex で 5 個、CVA6 で 14 個のレジスタを読みます。トグルのビットは 17,292 と 204,627 です。
  - FSM の行が数えた入場は、最初のサンプルを含めて 4,540 回と 7,205 回です。行と分岐のヒットの 0.044% と 0.035% です。
  - ファイルは計測行が 99 と 289 増えます。
- **kirimasim-unr。**
  - U4c は、状態と遷移の別々の点を得ます。名前が符号化を持ち、数え方はその監視が再現できます。
  - その例 L0 は、状態を 1 ビットのレジスタ二つに持ち、`case` も列挙型もありません。調べたどの規則も認識しません。

## 1. 規則：標準が決めていることと選択肢

### IEEE 1800-2023 の定め

以下は言い換えです。標準の文は引用していません。この文書を書いたセッションは、ライセンスを受けた本文を持っていませんでした。各項目にどこから来たかを書きます。

- **40 章。M4 の提案がライセンスを受けた本文から記録したもの**（[1 節](p12-m4-proposal.ja.md#ieee-1800-2023-の定め)）：
  - FSM カバレッジは、API が少なくとも扱う四つの種類の一つです（40.2.1）。40.2.2 はその四つだけを定義します。
  - 40.4 は、ソースの中のコメントで FSM を認識します。P12 の決定 10 は、コメントのカバレッジのプラグマを読みません。
- **固定した slang が持つ標準の VPI ヘッダ**（`external/ieee1800/sv_vpi_user.h`、ここで確かめました）：
  - カバレッジの種類のプロパティは、アサーション、FSM の状態、文、トグルのカバレッジです。`vpiAssertCoverage`、`vpiFsmStateCoverage`、`vpiStatementCoverage`、`vpiToggleCoverage` です。
  - FSM のプロパティは、FSM の状態 `vpiFsmStates` と、状態の式 `vpiFsmStateExpression` です。
  - `vpiFsm` と `vpiFsmHandle` はオブジェクトの型です。
  - ヘッダのどの名前も遷移を指しません。ただし 40.2.1 は、API が少なくとも扱う種類として、FSM の状態と並べて FSM の遷移を挙げています（下で確かめました）。遷移をどう数えるかは、分岐や式と同じく、kirimasim 自身の定義です。
  - これらの名前は M6、実行中のアクセスに属します。M5 では使いません。
- **2026-12-14 にライセンスを受けた本文で確かめたこと**（要旨。調査のあと、レビューしたセッションが確かめました）：
  - 40.2.1 は、API が少なくとも扱うカバレッジの種類に FSM カバレッジを挙げ、その中身を FSM の状態と FSM の遷移の二つとしています。
  - 40.2.2 は、FSM カバレッジを、その実行が到達した FSM の状態の数と定めています。FSM の自動抽出は求めず、抽出を強制する標準の方法を示しています。
  - 40.4 は、よくある FSM の書き方をツールが自動で認識することを期待しつつ、その仕組みは定めません。FSM を指定するコメントを定めています。現在の状態を持つベクタ（部分選択や信号の連結でもよい）、状態に名前を付ける列挙、任意で次の状態を持つ信号です。そうしたコメントがあれば、ツール自身の抽出より優先されます。
  - 40 章は、状態の x や z について何も言っていません。
- **下で使うほかの節。** kirimasim の仕様は、そのうち三つを確かめたものとして引いています。エッジのイベント（9.4.2）、`case` 文（12.5）、列挙型（6.19）です。残る二つ、`always_ff`（9.2.2.4）と定数式（11.2.1）は、2026-12-14 にライセンスを受けた本文の目次で確かめました。
  - エッジのイベントと `always_ff` が、エッジで制御されるプロセスを決めます。
  - `case` 文は最初に一致した項目を選び、なければ `default` に進みます。
  - 基底型を書かない列挙型は `int` を取ります。
  - 定数式は、エラボレーションで評価できる式です。
- **サンプル。** [SCHEDULER_SPEC](../spec/SCHEDULER_SPEC.ja.md#トグルカバレッジと-fsm-カバレッジの標本を取る時点p12-m3m5) の「トグルカバレッジの標本を取る時点」は、完了した各タイムスロットの終わり、Postponed の後に一度サンプルすると決めています。[VALUE_SEMANTICS](../spec/VALUE_SEMANTICS.ja.md#トグルカバレッジp12-m3) の「トグルカバレッジ」は三つの規則を加えます。
  - 最初のサンプルが基準になる。
  - 不定のサンプルも保つ。
  - 値は、選んだモードの状態の変換の後で取る。

  M5 はそのサンプルの点を使い、サンプルの分類を加えます。

### 選択肢

| 問い | 選択肢 | 推奨 |
| --- | --- | --- |
| 状態レジスタとは何か | **E**：列挙型のレジスタ。**C**：`case` で選ばれ、次の値が定数のレジスタ。**K**：次の値が定数で、自分の値で選ばれるレジスタすべて。**O**：ワンホットの形、つまりレジスタのビットを項目にした `case (1'b1)`。**R**：候補（E か `case` で選ばれるもの）のうち K の条件を満たすもの | R |
| 規則の外のレジスタ | 除く、または理由つきで未計測として示す | 示す：認識されない候補ごとに、最初に満たさない条件を理由にした未計測の行を一つ |
| 状態 | 列挙型のメンバー、書かれる定数、`case` の定数の項目、または型のすべての値 | 初めの三つの和 |
| 遷移 | **T2**：次状態の論理が名指す弧と、残りのための `arc@other`。**T1**：異なる状態の順序対すべて | T2 |
| いつ数えるか | トグルと同じく完了した各タイムスロットの終わり。または確定した書き込みごと | タイムスロットの終わり |
| 最初のサンプル | トグルと同じく基準だけ。またはその状態への入場 | 入場。弧はなし |
| x、z、状態でない値 | それぞれの行を持つ、または無視する | 4 値の型には `state@unknown`、型がほかの値を持てるときは `state@other`。弧はそれらを通らない |
| 自己遷移 | 書き込みから数える、または点にしない | 点にしない |

**根拠。**

1. **規則 R。**
   - 両方の設計で、R が取るレジスタは規則 C が取るものとちょうど同じです（2 節）。誤って取るものはなく、取りこぼすのは状態レジスタの配列一つだけで、それは理由つきで示します。
   - E だけでは、Ibex のビューで何も見つからず、CVA6 では列挙型のデータのレジスタを取ります。
   - K だけでは、立てて下ろす 1 ビットのフラグを取ります。
   - O は、どちらの設計でもワンホットの FSM を見つけませんでした。
   - R の候補は型と `case` 文から来ます。どちらも slang の意味モデルにあります（P12 の決定 3）。
   - 候補を絞ることで「認識されない」の一覧が短く意味のあるものになります。全レジスタ 69 と 402 に対して、Ibex で 2、CVA6 で 6 です。
   - R は、`if` の連鎖で書かれる列挙型のレジスタも扱えます。C はそれを拒みます。どちらの設計にもそのようなレジスタはありません。
2. **T2。**
   - 弧は、コードが取りうるものです。Ibex では順序対 166 に対して 58、CVA6 では 424 に対して 182 です。
   - 3 節のどの実行でも、二つの状態の間の変化はすべて名指された弧でした。`arc@other` は 0 のままでした。
   - T1 は、コードが決して起こさない対も並べます。`force` や VPI がなければ 0 のままで、読み手はそれを除くか、kirimasim-unr が到達不能を証明する必要があります。
   - T2 の代償は、各書き込みを囲む `case` 項目を読む `front` の規則です（「提案する規則」の項目 5）。
3. **タイムスロットの終わり。**
   - M3 のサンプルの点です。生成コードにプローブが要らず、カーネルが確定した値を一度サンプルします（CODEGEN_SPEC「Toggle observation」）。
   - エッジで制御されるプロセスだけで書かれるレジスタは、エッジごとに高々一度、そのエッジでプロセスが読んだ値から変わります。そのサンプルが評価の順序に依存するのは、読んだ値が依存するときだけで、6 節の `data_ft_n` がその例です。3 節では、認識したレジスタにそのような場合はありませんでした。
   - 書き込みごとに数えるには、すべての段のすべての書き込みの位置にプローブが要ります。値を保つ書き込み、つまり自己遷移が見えますが、同じスロットの後の書き込みに置き換えられる書き込みも見えてしまいます。
4. **最初のサンプルを数える。**
   - レジスタは、最初のサンプルからリセット状態にあり、そこから出ないことがよくあります。
   - 基準だけにすると、レジスタがその状態にいたのに入場が 0 になります。CoreMark の実行全体で、Ibex の `ls_fsm_cs` と CVA6 の 14 個のうち 9 個がそうでした。
   - 最初のサンプルは、前の状態がないので弧を数えません。
5. **`unknown` と `other`。**
   - レジスタの x や z、コードが名指さない値は、読み手が見たいものです。
   - どちらも状態ではないので、弧はそれらを通りません。A→x→B は `state@unknown` と B の行を数え、弧は数えません。

## 2. 調査：Ibex と CVA6 の状態レジスタ

**入力。**

- ビューは [M2 の測定](../measurements/2026-12-13/p12-m2/summary.ja.md)と M4 のものです。
  - Ibex の 37 ファイルと Ibex のアダプタ。
  - CVA6 の 165 ファイルの合成ビューとそのアダプタ。
- 各ファイル、アダプタ、ファームウェアのイメージの SHA-256 は、[入力の一覧](../measurements/2026-11-27/p4-coremark-profile.json)と一致します。
- Ibex のビューには列挙型がありません。状態レジスタは `reg` のベクタで、状態は `localparam` です。ファイルの横の README は、SystemVerilog のコアを Verilog に変換したものだと述べています。その README を上流のコミットと照合してはいません。

**方法。**

- 固定した slang が、M2 と同じファイルと引数から、エラボレーション後の木をソースの位置と詳しい型つきの JSON で書きました。
- スクリプトがインスタンスの木をたどり、共有された本体を解決しました。インスタンスは Ibex で 34、CVA6 で 333 で、`kirimasim inspect --depth=all` と同じです。
- 各手続きブロック、継続代入、`case` 文について、各書き込みを記録しました。書き込みは次を持ちます。
  - 対象。全体か一部か。
  - 値。パラメータと列挙型のメンバーを通した定数、変数、その他の式。`?:` のアームは分けます。
  - 囲む条件、`case` の式と項目。
  - プロセスがエッジのイベントを持つか。
- **レジスタ**は、エッジのイベントを持つプロセスだけで書かれる変数です。
- **手で読んだ基準：** 明示的な状態機械とは、設計者が列挙型かパラメータで状態に名前を付け、コードが現在の値からその名前の中で次の値を選ぶレジスタです。
  - Ibex に 5 個あります。
  - CVA6 には宣言 12、インスタンス 15 があります。その一つは 8 個の状態レジスタの配列です。
  - リテラルで書く 1 ビットのフラグ、列挙型のデータのレジスタ、カウンタは基準に入れません。

**各規則が取るもの。アダプタを除いた設計、インスタンスごと。** 宣言の数が異なるときは括弧に書きます。

| 規則 | Ibex：取る / 正しい / 誤り / 取りこぼし | CVA6：取る / 正しい / 誤り / 取りこぼし |
| --- | --- | --- |
| E：列挙型 | 0 / 0 / 0 / 5 | 18 (15) / 14 / 4 / 1 |
| C：レジスタに対する `case`、定数の次の値 | 5 / 5 / 0 / 0 | 14 (11) / 14 / 0 / 1 |
| K：自分の値で選ぶ定数の次の値 | 6 / 5 / 1 / 0 | 18 (15) / 14 / 4 / 1 |
| 2 ビット以上の K | 4 / 4 / 0 / 1 | 13 (10) / 13 / 0 / 2 |
| O：ワンホットの形 | 0 / 0 / 0 / 5 | 2 / 0 / 2 / 15 |
| **R：推奨** | **5 / 5 / 0 / 0** | **14 (11) / 14 / 0 / 1** |

- **E の誤り**は、CVA6 の列挙型のデータのレジスタです。`priv_lvl_q`、`icache_ex_valid_q`、`operator_q`、`amo_op_q` です。
- **K の誤り**は 1 ビットのフラグです。Ibex の `nmi_mode_q`、CVA6 の `fence_active_q`、`cmoh_flush_req_valid_q`、`reset_address_q`、`unaligned_q` です。アダプタでは、K は CVA6 のアダプタのフラグも 3 個取ります。どちらのアダプタにも候補はありません。
- **2 ビット以上の K** は、1 ビットの FSM、Ibex の `id_fsm_q` と CVA6 の `miss_req_fsm_q` を取りこぼします。
- **O。**
  - 取る二つは、要素ごとに書くスコアボードとコミットのキューです。
  - 定数の式を持つ `case` で、レジスタのビットを項目にしたものはありません。そのような `case` は Ibex に 7、CVA6 に 15 あり、どれも違います。
  - したがって、どちらの設計にもその形のワンホットの FSM はありません。
- **C と R の唯一の取りこぼし**は、`hpdcache_wbuf.sv` の `wbuf_dir_state_q` です。8 個の列挙型の要素を持つパックした配列で、各要素が状態機械です。ループの中の `case` で要素ごとに選ばれます。R はこれを理由 `array` で示します。
- 構造体のフィールドである状態レジスタはありません。レジスタのメンバーを選ぶ `case` はありません。

**R が認識するレジスタ。**「自分への書き込み」は、次状態の変数とは別に、エッジで制御されるプロセスの中でレジスタ自身に定数を書くことによる弧、つまりリセットです。

| 設計 | モジュール | レジスタ | 幅 | 状態の名前 | 状態 | 弧（自分への書き込み） | 順序対 |
| --- | --- | --- | ---: | --- | ---: | ---: | ---: |
| Ibex | `ibex_controller` | `ctrl_fsm_cs` | 4 | パラメータ | 10 | 18 (+9) | 90 |
| Ibex | `ibex_id_stage` | `id_fsm_q` | 1 | パラメータ | 2 | 2 | 2 |
| Ibex | `ibex_load_store_unit` | `ls_fsm_cs` | 3 | パラメータ | 5 | 9 (+1) | 20 |
| Ibex | `ibex_multdiv_fast` | `mult_state_q` | 2 | パラメータ | 4 | 5 (+1) | 12 |
| Ibex | `ibex_multdiv_fast` | `md_state_q` | 3 | パラメータ | 7 | 8 (+5) | 42 |
| CVA6 | `serdiv` | `state_q` | 2 | enum、`logic` | 3 | 4 | 6 |
| CVA6 | `store_unit` | `state_q` | 2 | enum、`logic` | 4 | 8 | 12 |
| CVA6 | `load_unit` | `state_q` | 4 | enum、`logic` | 9 | 37 (+2) | 72 |
| CVA6 | `cva6_icache` | `state_q` | 3 | enum、`logic` | 6 | 10 (+4) | 30 |
| CVA6 | `cva6_hpdcache_if_adapter` | `flush_fsm_q` | 32 | enum、`int` | 2 | 2 | 2 |
| CVA6 | `hwpf_stride`、4 インスタンスのそれぞれ | `state_q` | 32 | enum、`int` | 6 | 12 (+2) | 30 |
| CVA6 | `hpdcache_rtab` | `pop_try_state_q` | 32 | enum、`int` | 3 | 5 | 6 |
| CVA6 | `hpdcache_miss_handler` | `miss_req_fsm_q` | 1 | enum、`logic` | 2 | 2 | 2 |
| CVA6 | `hpdcache_miss_handler` | `refill_fsm_q` | 32 | enum、`int` | 4 | 6 | 12 |
| CVA6 | `hpdcache_uncached` | `uc_fsm_q` | 32 | enum、`int` | 9 | 15 (+6) | 72 |
| CVA6 | `hpdcache_cmo` | `cmoh_fsm_q` | 32 | enum、`int` | 10 | 22 (+3) | 90 |
| **Ibex** | | **レジスタ 5** | | | **28** | **42 (+16) = 58** | **166** |
| **CVA6** | | **レジスタ 14** | | | **76** | **159 (+23) = 182** | **424** |

ほかに分かったこと：

- 認識したどのレジスタでも、書かれる定数がその状態のすべてです。CVA6 ではちょうど列挙型のメンバーなので、コードが書かないメンバーはありません。
- 定数の `case` 項目が名指す状態は、`load_unit`（9 のうち 5）と `store_unit`（4 のうち 3）では書かれる状態より少なく、残りは `default` 項目が受けます。項目だけから状態を取ると、それらを落とします。
- 認識したレジスタで、x や z のビットを持つ定数を書くものはありません。
- CVA6 の列挙型のうち 6 個、インスタンスで数えてレジスタ 9 個は、基底型を書いていません。`int` を取るので 2 値、32 ビット幅で、`unknown` の行はありません。

**R が認識しない候補。**

| 設計 | モジュール | レジスタ | 幅 | 理由 | 何か |
| --- | --- | --- | ---: | --- | --- |
| Ibex | `ibex_load_store_unit` | `data_type_q` | 2 | `computed` | データ。`case` で選ばれる |
| Ibex | `ibex_load_store_unit` | `rdata_offset_q` | 2 | `computed` | データ。`case` で選ばれる |
| CVA6 | `hpdcache_wbuf` | `wbuf_dir_state_q` | 8 × 2 | `array` | 一つの配列にある 8 個の状態レジスタ |
| CVA6 | `csr_regfile` | `priv_lvl_q` | 2 | `computed` | 特権レベル。列挙型 |
| CVA6 | `hpdcache_memctrl` | `init_q` | 1 | `computed` | `case` で選ばれるフラグ。次の値は比較 |
| CVA6 | `multiplier` | `operator_q` | 8 | `computed` | 演算。列挙型 |
| CVA6 | `frontend` | `icache_ex_valid_q` | 2 | `no-self` | 例外の種類。列挙型 |
| CVA6 | `store_unit` | `amo_op_q` | 4 | `no-self` | アトミック演算。列挙型 |

**シリーズのほかの設計。** kirimasim-unr の例 L0（[`b9e2bd5` の `docs/example/fsm.sv`](https://github.com/kurochan001/kirimasim-unr/blob/b9e2bd50cb14a461f11a51e9c236b7267b9b354c/docs/example/fsm.sv)）は、上のどの規則でも候補になりません。

- 状態 `{hi, lo}` は 1 ビットのレジスタ二つです。
- 次の値は式で、定数ではありません。
- それらを選ぶ `case` はありません。

その例 L1 は別のシミュレータのコメントの属性を持ちますが、P12 の決定 10 はそれを読みません。状態レジスタは列挙型なので、R は CVA6 のものと同じように読むはずですが、試していません。

## 3. どの段でも同じ回数

**方法。** M5 はどの段にもプローブを加えません。FSM のレジスタは、M3 のトグルの結び付けと同じく、カーネルが完了した各タイムスロットの終わりにサンプルする結び付けです。

- カーネルが確定した値を一度読みます。段の確認の間も同じです。
- 生成と融合は値を保つか、効果より前にフォールバックします。
- 回数は Context にあります。

どの段も何も数えないので、与えたスケジュールについて回数は段に依存しえません。アイランドの設定に依存するかは設計によります。スロットの終わりに保存された値も、設計がそれを許すなら評価の順序に依存しえます（6 節）。

**動かしたもの。**

- 実行は `line,branch,toggle` を選んで保存した SIR と、シード 1 を使い、8,192 サイクル動かしました。
- 両方の設計を両方の状態モードで、それぞれ四つの経路で動かしました。アイランドなしの VM、アイランドありの VM、`--tier=native`、`--tier-check` です。合わせて 16 回です。
- 各実行は、認識したレジスタを持つインスタンスの VCD を書きました。波形の書き手は、各タイムスロットの終わりに、最後に書いた値と異なる値を書きます（WAVEFORM 4）。したがって VCD は、M3 のサンプラーが見るのと同じ、スロットの終わりの値の列を与えます。下の回数は、それから提案する規則で導きました。
- 続いて、CoreMark の一回分全体を、両方のモードでネイティブで動かしました。Ibex はサイクル 433,198 のファームウェアの終了まで、CVA6 はサイクル 1,051,805 のファームウェアの終了までです。四つの実行すべてで CRC は `e9f5 e714 1fd7 8e3a e714`、ファームウェアの終了コードは 0 でした。

| 設計 | モード | ヘッダの後の VCD | 導いた FSM の回数 | 行と分岐 | トグル |
| --- | --- | --- | --- | --- | --- |
| Ibex | 2 | 四つの経路で同じ | 同じ | アイランドを使う三つの経路で等しく、アイランドなしの VM では異なる | 四つの経路で同じ |
| Ibex | 4 | 四つの経路で同じ | 同じ | 同上 | 四つの経路で同じ |
| CVA6 | 2 | 四つの経路で同じ | 同じ | 同上 | アイランドありでは同じ、なしでは 12 行が異なる |
| CVA6 | 4 | 四つの経路で同じ | 同じ | 同上 | アイランドありでは同じ、なしでは 12 行が異なる |

- 生成コードは、ネイティブと確認のどの実行でも動きました。

  | 設計 | 生成呼び出し、2 値 | 生成呼び出し、4 値 |
  | --- | ---: | ---: |
  | Ibex | 2,861,543 | 2,876,997 |
  | CVA6 | 5,483,272 | 5,499,032 |

  どちらの設計も融合を使いません（M2）。
- 導いた回数は、両方の状態モードでも同じでした。4 値モードでも、VCD は認識したどのレジスタも時刻 0 でリセットの値にあることを示し、x や z のサンプルはありませんでした。最初のタイムスロットでリセットの枝が動く理由はたどっていません。

| | Ibex 8,192 サイクル | Ibex CoreMark | CVA6 8,192 サイクル | CVA6 CoreMark |
| --- | ---: | ---: | ---: | ---: |
| 入場した状態 / 状態 | 18 / 28 | 18 / 28 | 29 / 76 | 30 / 76 |
| 通った弧 / 弧 | 17 / 58 | 17 / 58 | 26 / 182 | 31 / 182 |
| 数えた入場 | 4,540 | 269,453 | 7,205 | 1,027,143 |
| `arc@other`、`state@unknown`、`state@other` | 0 | 0 | 0 | 0 |

**一つのタイムスロットで何度も変わるとき。** スロットの終わりの値だけを数えます。レジスタが一つのスロットで A→B→C と変わると、C への入場と A→C を数えます。コードがその弧を名指さないときは `arc@other` です。エッジで制御されるプロセスだけで書かれるレジスタはエッジごとに一度変わるので、これには一つのスロットに二つのエッジがあるか、`force` や VPI のようなコードの外からの書き込みが要ります。今回の実行では起こりえません。両方のアダプタはクロックを 50 時間単位ごとに反転し、ソースに `force` 文も VPI の呼び出しもありません。

**x と z。** どれかのビットが x か z のサンプルは `unknown` です。弧はそれを通りません。

- 2 値モードでは、状態の変換の後の保存値に x も z もないので、`state@unknown` は 0 のままです。
- その行は、M4 の `unknown` アームと同じく型で決まるので、行は両方のモードで同じです。

**M2 の比較で確かめられるか。**

- 方法、つまりアイランドの設定ごとにファイルがバイト単位で同じことと、スケジュール同士の比較は、そのまま使えます。
- その 98 条件のうち、ここで調べたのは CoreMark の四つだけです。固定の 25 が認識されるレジスタを持つかは**未確認**です。それらのソースにも同じスクリプトが要ります。
- 正しさは「試験」の節の行列が担います。x と z、一つのスロットでの複数の変化、融合した隣です。

## 4. 種類を約束する前のコスト

上の実行から数えた回数です。時間は測っていません。

| | Ibex 8,192 サイクル | Ibex CoreMark | CVA6 8,192 サイクル | CVA6 CoreMark |
| --- | ---: | ---: | ---: | ---: |
| 完了したタイムスロット | 16,386 | 866,398 | 16,386 | 2,103,612 |
| スロットごとに読む FSM のレジスタ | 5 | 5 | 14 | 14 |
| スロットごとに読むトグルのビット（M3） | 17,292 | 17,292 | 204,627 | 204,627 |
| 数えた入場（最初のサンプルと変化） | 4,540 | 269,453 | 7,205 | 1,027,143 |
| 行と分岐のヒット、2 値、ネイティブ | 10,352,627 | 555,892,751 | 20,526,394 | 2,757,534,427 |
| 行と分岐のヒットあたりの入場 | 0.044% | 0.048% | 0.035% | 0.037% |

- スロットの数：
  - 8,192 サイクルでは `--stats=json`（`sched.time_slots`）から取りました。
  - CoreMark では、カバレッジのない保存した SIR をネイティブで動かした `--stats=json` から取りました。
  - 行と分岐のヒットは、3 節の 2 値のネイティブの実行のものです。
- **スロットごとの仕事。** トグルを選ばないとき、FSM のサンプルは 5 個か 14 個の保存値を読み、前のサンプルと比べます。変わったときの仕事は、状態の探索一回と弧の探索一回で、どちらも整列した表です。変化はまれで、行と分岐のヒットの 0.035%〜0.048% です。
- **行。**

  | | Ibex | CVA6 |
  | --- | ---: | ---: |
  | 計測行（T2） | 99 | 289 |
  | 計測行（T1） | 202 | 517 |
  | 未計測行 | 2 | 6 |
  | 基準で `line,branch,toggle` のときの行 | 37,753 + 764 | 423,486 + 10,827 |

  - Ibex の T2 の行は、状態 28、`other` 3、`unknown` 5、弧 58、`arc@other` 5 です。
  - CVA6 は、状態 76、`other` 12、`unknown` 5、弧 182、`arc@other` 14 です。
  - T1 の行は、状態、`other`、`unknown`、すべての順序対です。
- **回数では分からないこと。** 結び付けは、各スロットの終わりにレジスタを観測できるように保ちます。M3 はすでにトグルにそれを求めており、上のどの実行もトグルを選んでいました。融合した領域の中だけにあるレジスタが領域をフォールバックさせるかは、どちらの設計も融合しないので、ここでは試していません。したがって、この種類は「測定」の節の測定の後にだけ約束します。

## 5. kirimasim-unr の求め

kirimasim-unr の `b9e2bd5` で、その仕様の 7 節、受け入れ試験 C03、C07、C13、開発の優先順位、2026-12-14 の引き継ぎを読みました。その `main` の後の二つのコミット（`1eed7d5` まで）は、U3a、U4a、判定の対応を変えるもので、U4c と FSM の行は変えていません。

- **U4c が求めること。**
  - 状態と遷移を別々に判定する（C03）。
  - 遷移は、リセットとイネーブルのもとで、前と次の状態とともに到達する。
  - 符号化と自己遷移を合わせる。
  - 生成した監視が、乱数の刺激を含む複数の実行で、すべての点で kirimasim の回数を再現する（C07）。
  - 証拠が、最初のヒットを kirimasim の観測の時刻で再現する（C13）。
- **この提案が与えるもの。**
  - 別々の行。状態は `state@<値>`、遷移は `arc@<元>-<先>` です。十進の値が、監視が比べる符号化です。
  - 観測の時刻はタイムスロットの終わりで、トグル（U4a）と同じです。
  - 自己遷移は点ではありません。自己遷移の監視には合わせる相手がありません。
  - レジスタ自身への定数の書き込み、つまりリセットからの弧は、ほかのすべての状態からの普通の弧です。
  - 数え方は VALUE_SEMANTICS にあり（下に提案する文）、C07 に足りるだけ完全です。最初のサンプル、変化したときだけの入場、`unknown` や `other` を通る弧はないことです。
- **例 L0。**
  - その状態 `{hi, lo}` は、調べたどの規則でも行を持ちません。そのままでは C03 を動かせません。
  - kirimasim-unr には、`case` で選ばれる 2 ビットのレジスタ一つの版、または列挙型の版が要ります。
  - その版では、コードは 00→01、01→10、10→00、11→00 を名指します。
    - T2 では、対 10→01 に行はありません。状態 10 と 01 にはそれぞれ行があります。通らない弧 11→00 は、kirimasim-unr が到達不能を証明できる点です。
    - T1 では、C03 の書き方のとおり、10→01 は回数 0 の行です。
  - これが問い 2 です。
- **K1**（ソースの表）：M4 から変わっていません。承認された答えは、M4 のコードより前の独立の提案です。基準ではまだ書かれていません。
- **FSM の K4：**
  - 名前 `state@<v>`、`state@other`、`state@unknown`、`arc@<v>-<w>`、`arc@other`。
  - 版 `code-4`。
  - 数え方。
  - 理由 `array`、`mixed`、`partial`、`computed`、`no-self`、`one-value`、`no-storage`。
- **読み手。**
  - kirimasim-unr は `code-1` と `code-2` だけを受け付け、知らないフィールドを拒みます（M4 の 5 節）。M5 のファイルを読む前に、`code-4` とアームの形が要ります。
  - kirimasim-regress にはまだ読み手がありません。

## 6. 基準での引き継ぎ文書

M4 の基準 `84430350` から 10 コミットあり、その中に M4 の提案とその承認があります。A4 の状態は変わらず、次の点があります。

- **M4 は承認済みで、実装されていません。** K1 にはまだ提案がありません。
- **M3 のトグルのコストの記録**は、M4 が述べたとおり、基準の `docs/measurements` にありません。
- **新たに：CVA6 でトグルの回数がアイランドの設定に依存します。**
  - 8,192 サイクルで、両方の状態モードで、トグルの 12 行（14 回）がアイランドなしとありの間で異なります。アイランドを使って動いたネイティブと段の確認は、アイランドありの VM と一致します。
  - 12 行はすべて、命令キューの下の `cva6_fifo_v3` の一つのインスタンスの `data_ft_n` のビットです。
  - その `always_comb` は、FIFO が取り出すときだけ `data_ft_n` を書きます。既定の書き込みは、ここでは偽のパラメータの下にあります。したがって変数は、ブロックの最後の評価の値を保ちます。
  - そのインスタンスの VCD は、時刻 22,050 µs にその変数で初めて違います。
  - 二つのスケジュールが、落ち着くまでの間にブロックを評価する回数が違う、というのが説明で、M2 が分岐について見つけたものと同じです。ソースを読んで出したもので、独立の対照では確かめていません（**未確認**）。
  - TEST_SUITE の「P12 M2 tier comparisons」は、そのような違いの説明を求めています。M3 の行列は、それぞれ固定したスケジュールの下でだけ段を比べます。
  - M5 にとっては、スロットの終わりのサンプルがスケジュールに依存しないのは、設計の保存値が依存しないところだけだと分かります。今回の実行で認識したレジスタはそうでした。

## 提案する規則

1. **候補。** 候補は、インスタンス（モジュールかインタフェースで、有効な generate ブロックを含む）の静的な変数のうち、少なくとも一つのエッジで制御されるプロセスで手続き代入によって書かれ、次のどちらかを満たすものです。
   - 列挙型を持つか、要素が列挙型の配列である。
   - `case`、`casez`、`casex`、`case inside` 文の式である。全体でも要素でもよい。

   エッジで制御されるプロセスとは、`always_ff` 手続きか、イベント制御がエッジのイベントを持つ `always` 手続きです。ほかの変数は候補ではなく、`fsm` の行を持ちません。
2. **認識。** 候補 `q` は、下の条件をすべて満たすとき認識されます。そうでなければ、空のアームと、下の順で最初に満たさない条件の理由を持つ未計測の行を一つ持ちます。

   | 満たさないときの理由 | 条件 |
   | --- | --- |
   | `array` | `q` は配列ではなく、その要素を選ぶ `case` もない |
   | `mixed` | 宣言の初期化子を除く `q` の書き込みは、すべてエッジで制御されるプロセスにある |
   | `partial` | `q` と下の `n` の書き込みは、すべて変数全体を対象にする |
   | `computed` | `q` に書く値はどれも、定数、`q`、またはエッジのイベントのないプロセスと継続代入だけで書かれる一つの変数 `n` である。`n` に書く値はどれも、定数、`q`、`n` である。`?:` のアームは分けて扱う |
   | `no-self` | `n`（`n` がなければ `q`）への定数の書き込みの少なくとも一つが、`q` を読む `if` の条件、`?:` の条件、`case` の式、`case` 項目の下にある |
   | `one-value` | 異なる既知の定数が二つ以上書かれる |
   | `no-storage` | トグルと同じく、`q` が読める保存値を持つ |

   定数とは、エラボレーションの後の定数式（11.2.1）で、パラメータと列挙型のメンバーを含みます。x や z のビットを持つ定数を書いてもかまいませんが、状態にはなりません。
3. **次状態の論理**は、`n`（`n` がなければ `q`）の書き込みと、`q` 自身への定数の書き込みです。
4. **状態**は次の和です。
   - 次状態の論理で書かれる既知の定数。
   - 式が `q` であるすべての `case` の、既知の定数の項目。
   - `q` の列挙型のメンバー。

   各状態は、その値を先頭の 0 のない符号なし十進で書いて名指します。
5. **弧。** 次状態の論理での既知の定数 `t` の書き込みごとに、それを囲む、`case` の式が `q` である最も内側の `case` 項目を取ります。元の集合の状態 s ≠ t ごとに (s, t) が弧です。
   - 項目の式がすべて既知の定数なら、それらが名指す状態。
   - `default` 項目なら、その `case` のほかの項目が名指さない状態。
   - そのような項目がないか、項目が既知の定数でないなら、すべての状態。

   自己の弧は点ではありません。
6. **数え方。** SCHEDULER_SPEC のサンプルの点で、選んだ状態モードの状態の変換の後の `q` の保存値を読み、サンプルを分類します。
   - どれかのビットが x か z なら `unknown`。
   - その値の状態。
   - それ以外は `other`。

   次のように数えます。
   - 最初のサンプルと、前のサンプルとどれかのビットで値が異なる各サンプルは、その分類の行に 1 を加えます。
   - そのサンプルと前のサンプルがどちらも状態なら、その弧の行に 1 を加えます。弧にならないときは `arc@other` に加えます。
   - 等しいサンプルは何も数えません。
7. **行。**
   - `source` は `q` の宣言です。インスタンスは M1 と同じです。序数は M1 に従い、種類、インスタンス、位置ごとに 0 から振ります。
   - 行は次の順です。
     - 状態ごとに `state@<v>`、値の昇順。
     - `q` の型が状態でない既知の値を持てるなら `state@other`。
     - `q` の型が 4 値なら `state@unknown`。
     - 弧ごとに `arc@<v>-<w>`、(v, w) の昇順。
     - `arc@other`。
8. **MC/DC ではなく、経路もない。** 回数は入場と弧です。弧の列、滞在時間、目標は読み手に任せます（P12 の決定 10）。

## カバレッジファイルに加わるもの

- `code.kinds` は `fsm` を含むことがあります。`line`、`branch`、`toggle`、`expression` の後に来ます。
- **`code.definitions`：**

  | 選択 | 版 |
  | --- | --- |
  | `fsm` を選ぶ | `code-4` |
  | `fsm` なしで `expression` | `code-3` |
  | どちらもなしで `toggle` | `code-2` |
  | それ以外 | `code-1` |

  `code-4` は五つの種類すべてを定義します。
- `fsm` のないファイルは、M5 より前に書いたものとバイト単位で同じままです。併合の規則（版と点のメタデータが同じこと、飽和する和）はそのまま適用します。
- 行は `kind`、`instance`、`source`、`ordinal`、`arm`、そして `count` か `reason` の形を保ちます。フィールドは加えません。
- **読み手にとって。** スキーマ番号 `kirimasim.coverage/1` と機能カバレッジの部分は変わりません。`code-1`〜`code-3` を知る読み手が知らない版に出会うのは、`fsm` を選んだときだけです。

## 実装の概要

作業の大きさを示すためのものです。仕様の文はその後に示します。

- **`front`** は、下げる前に slang の意味モデルで候補を見つけ、規則を当てます。手続きブロックとそのタイミング制御、代入、`case` 文、定数の評価を使います。行と、`codeExpressions` の後の SIR の一覧 `codeFsms` を作ります。各レコードは次を持ちます。
  - スロット。
  - 最初の行の番号。
  - 昇順の状態の値。
  - 状態の番号の対としての弧。
  - 二つのフラグ。`other` があること、`unknown` があること。
- **`valsem`** は、サンプルの対の分類の参照を持ちます。**`kernel`** は、Postponed の後に `sampleToggles` と並べて結び付けをサンプルします。前のサンプルを Context に保ち、状態と弧を二分探索で見つけ、飽和させて数えます。試験はカーネルを `valsem` と突き合わせます。
- **`vm`** と **`codegen`** には新しい仕事はありません。結び付けは、トグルの結び付けと同じく、タイムスロットの終わりの観測者です。RUNTIME_ABI は変わりません。
- **`--tier-check`** にも新しいものは要りません。カーネルだけが一度サンプルします。
- **FSM カバレッジを選ばないとき**は何も出さず、前の値も確保せず、正準の SIR のバイトと PerfCount は変わりません。

## 試験

ジェネレータ `tools/gen_fsm_coverage_matrix.py` が行列を作ります。期待する回数は、ジェネレータ自身が与えるスロットの終わりの値の列から、規則の小さなモデルで求めます。単体試験が、そのモデルを `valsem` と突き合わせます。行列は次を含みます。

- **規則が認識する書き方：**
  - 別の次状態の変数を持つ列挙型のレジスタと、一つのプロセスで書くもの。
  - パラメータの状態と、`case`、`unique case`、`priority case`、`casez`、`case inside`。
  - `default` 項目、`case` の前の保持、次の値の `?:`。
  - 同期と非同期のリセット。
  - 列挙型のレジスタに対する `if` の連鎖。
- **規則が拒む形**を理由ごとに一つと、候補でない変数。L0 のような 1 ビットのレジスタ二つと、カウンタ。
- **幅と型：** 1、2、32、65 ビット。2 値と 4 値の型。基底型のない列挙型。パラメータで名付けた状態。
- **値：**
  - 状態でない値。
  - レジスタに届く x と z。リセットなし、x の定数の書き込み、`force`。
  - 一つのタイムスロットに二つのエッジ。
  - 両方の状態モードでの最初のサンプル。
  - 中断したスロットと飽和。
- **入れ物：** モジュール、インタフェース、有効と無効の generate、インスタンスの配列、状態の異なる二つのパラメータ化、スコープの選択。
- **段：**
  - VM、`--tier=native`、`--tier-check`、それぞれアイランドありとなし。
  - 融合した領域の隣のレジスタ。
  - ソースからと、保存した SIR から。
  - `--sim-threads=2`。
  - 両方の状態モード。
  - ファイルは各スケジュールの中でバイト単位で同じです。スケジュールの間の違いは、TEST_SUITE の「P12 M2 tier comparisons」が求めるとおり説明します。
- **併合：** 二つの実行を併合したものが、両方を含む一つの実行と等しいこと。
- **変異体：** 自己の弧を数える、最初のサンプルを落とす、`unknown` をまたいで弧を作る、名指された弧を `arc@other` に送る、拒むべき形を認識する、状態の順を誤る、段の確認を二度数える。

M2 の比較を、Ibex と CVA6 の合成ビューで、両方のモードで、`line,branch,toggle,fsm` を選んでもう一度行います。

## 提案する仕様の文

提案する文言は、仕様の正本の言語である英語のまま示します。各節は M4 の節の後に、M4 の節がまだ入っていなければ M3 の節の後に置きます。

### ASSERTION_COVERAGE_SPEC：「Expression points (P12 M4)」の後に新しい節

> ### FSM points (P12 M5)
>
> Use `code-4` for `definitions` when `fsm` is selected; otherwise keep the version above. Keep the envelope, identity, ordering, merge and saturation rules of "Code points in the coverage file".
>
> A candidate is a static variable of an instance, written by a procedural assignment in at least one `always_ff` procedure or `always` procedure whose event control has an edge event, that has an enumerated type, is an array whose elements have one, or is the expression of a `case`, `casez`, `casex` or `case inside` statement, whole or by element. Other variables have no `fsm` rows. Recognize a candidate `q` when all of the following hold, and otherwise emit one unmeasured row with an empty arm and the reason of the first condition that fails: `array`, `q` is no array and no `case` selects an element of it; `mixed`, every write of `q` apart from its declaration initializer is in such procedures; `partial`, every write of `q` and of `n` targets the whole variable; `computed`, each value written to `q` is a constant, `q` or a single variable `n` written only in processes without edge events and continuous assignments, and each value written to `n` is a constant, `q` or `n`, taking the arms of `?:` apart; `no-self`, some write of a constant to `n`, or to `q` without `n`, lies under a condition, `case` expression or `case` item that reads `q`; `one-value`, at least two distinct known constants are written; `no-storage`, `q` has a readable stored value. A constant is a constant expression after elaboration; one with x or z bits names no state.
>
> The states are the known constants written to `q` or `n`, the known constant items of `case` statements on `q` and the members of `q`'s enumerated type, each named by its unsigned decimal value. For each write of a known constant `t` take the innermost `case` item on `q` around it: the states its expressions name when all are known constants, for `default` the states no other item of that `case` names, and otherwise every state; each state s ≠ t of that set forms the arc (s, t). Use the declaration of `q` as `source` and emit, in this order, `state@<v>` for each state in increasing value, `state@other` when the type can hold a known value that is not a state, `state@unknown` for a four-state type, `arc@<v>-<w>` for each arc in increasing order and `arc@other`. Count by VALUE_SEMANTICS "FSM coverage".

### VALUE_SEMANTICS：「Expression coverage (P12 M4)」の後に新しい節

> ## FSM coverage (P12 M5)
>
> Classify each sample of a recognized register as `unknown` when a bit is x or z, as the state with its value, or as `other`. The first sample, and each sample whose value differs from the previous sample in any bit, adds one to the row of its class. When that sample and the previous one are both states, add one to the row of their arc, or to `arc@other` when they form no arc. Equal samples count nothing, so a register that keeps its value counts no arc. Use the stored value after state conversion in the selected state mode. The reference operation belongs to `valsem`.

### SCHEDULER_SPEC：「Sampling for toggle coverage (P12 M3)」の中

> Retitle to "Sampling for toggle and FSM coverage (P12 M3, M5)". Add: FSM bindings are sampled at the same point under the same rules, whether or not toggles are selected.

### SIR_SPEC：「Expression instrumentation in format 1 (P12 M4)」の後に新しい節

> ### FSM bindings in format 1 (P12 M5)
>
> When `fsm` is selected, append it last in `codeKinds`. Append the optional Design list `codeFsms` after `codeExpressions`; omit it when empty. Each `codeFsm` contains `slot` (SlotId), `first` (uint32 index into `codePoints`), `states` (strictly increasing known constants of the slot's width), `arcs` (strictly increasing pairs of distinct state indices) and the flags `other` and `unknown`, in that order. Its rows follow `first` in the order of ASSERTION_COVERAGE_SPEC "FSM points". Verify selection, integral storage without unpacked dimensions, instance, a location common to the rows, arm texts, reasons, bounds and flags against the type, and that the ranges cover all and only the measured `fsm` rows. Reject overflow and any `code.hit` targeting an `fsm` row. Preserve all prior canonical bytes without FSM bindings.

### CODEGEN_SPEC：「Expression coverage (P12 M4)」の後に新しい節

> ## FSM observation (P12 M5)
>
> Treat each FSM binding as a time-slot-end observer, as toggle bindings are. Preserve its value through generation and fusion or use the existing fallback before effects. Include bindings in the design digest and cache identity. Only the kernel samples committed values, once, also during tier checking. Use no new generated service. With FSM coverage off allocate no previous values and run no sampling pass.

### CLI 2.10

> Retitle to "Code coverage (P12 M1–M5, P10 M2a)". The kinds are `line`, `branch`, `toggle`, `expression` and `fsm`.

### TEST_SUITE：「P12 M4 expression matrix」の後に新しい節

> ### P12 M5 FSM matrix
>
> Generate the coding styles that ASSERTION_COVERAGE_SPEC "FSM points" recognizes, one shape for each reason it refuses, and variables that are not candidates. Cover widths 1, 2, 32 and 65, two- and four-state types, states named by enumerations and parameters, values that are not states, x and z, two edges in one time slot, the first sample, interrupted slots, saturation, containers, instances and scope selection. Derive expected counts from the end-of-slot sequences the generator drives and cross-check its model with `valsem`. Compare source and saved SIR, every tier of "P12 M2 tier comparisons" under each fixed schedule, a register beside a fused region and `--sim-threads=2`, in both state modes, and compare the two schedules. Include merging and mutants that count a self-arc, drop the first sample, bridge an unknown sample, misroute a named arc to `arc@other`, recognize a refused shape or count tier checking twice.

### PERFORMANCE：「P12 M4 expression cost」の後に新しい節

> ### P12 M5 FSM cost
>
> Before the kind is declared complete, use the P12 measurements with `line,branch` against `line,branch,fsm`, and with `fsm` alone against off, for Ibex/CoreMark and the CVA6 synthesis view in both state modes, at one revision. Record recognized registers, states, arcs, unmeasured rows by reason, completed time slots, changed samples, output bytes, generated calls, VM entries and fallbacks. No new performance gate is set; a human decides any budget.

### RUNTIME_ABI

> No change.

### 承認されたときの文書の更新

- P12 計画の M5 の行を、選んだ規則で更新します。
- P12 計画の 40 章についての「未確認」は M4 で答えました。FSM について 40.2.1、40.2.2、40.4 が言うことは、1 節に足しました。
- CHANGELOG の行は実装と一緒に加えます。

## 測定

手順は M2 と M4 のものです。

- ネイティブ、温まったキャッシュ、保存した SIR、最初の 8,192 サイクル。
- 準備の実行を一度、その後に交互の対を五つ行い、中央値を取ります。
- 負荷の上限は 9、両方の状態モードで、一つのリビジョンで行います。

| モード | 選択 |
| --- | --- |
| off | なし |
| B | `line,branch` |
| F | `line,branch,fsm` |
| Y | `fsm` |

**記録するもの：** 上の PERFORMANCE の文にある数を、その実行自身のファイルから計算し直したもの。

**追う数：** CPU と状態モードごとの中央値の比 F/B と Y/off。あわせて、F と B での生成呼び出しの数。

## 保守者への問い

**2026-12-14 の回答：** 4 つとも (a)。1 は規則 R（規則から外れたレジスタは理由付きで挙げる）、2 は T2（次状態の論理が名指す弧と `arc@other`）、3 は完了したタイムスロットの終わりに数え、最初のサンプルも入場として数える、4 は P12 の決定 10 を保ち、40.4 のコメントは読まない（受け付けるのは、後の別の提案にできる）。

1. **状態レジスタを認識する規則。**
   - (a) 規則 R。列挙型か `case` で選ばれる候補を上の条件で認識し、残りを理由つきで示す。**推奨。**
   - (b) 規則 C。レジスタに対する `case` と定数の次の値だけ。
   - (c) 規則 E。列挙型だけ。
   - (d) 規則 K。自分の値で選ぶ定数の次の値を持つレジスタすべて。

   根拠は 2 節です。両方の設計で (a) と (b) は同じ 19 個のレジスタを取り、誤りはありません。(a) はさらに列挙型に対する `if` の連鎖を読み、8 個の候補を認識されないものとして示します。(c) は Ibex のビューをすべて取りこぼし、データのレジスタを 4 個取ります。(d) は 1 ビットのフラグを取ります。
2. **どの遷移を点にするか。**
   - (a) T2。次状態の論理が名指す弧と `arc@other`。**推奨。**
   - (b) T1。異なる状態の順序対すべて。

   (a) は分母をコードができることに保ちます。Ibex で 166 に対して 58、CVA6 で 424 に対して 182 です。名指された弧の外の変化はどの実行にもありませんでした。(b) は kirimasim-unr の C03 の書き方に合いますが、コードが決して起こさない変化の行が加わります（5 節）。
3. **入場と弧の数え方。**
   - (a) トグルと同じく、完了した各タイムスロットの終わりに数える。最初のサンプルを入場として数え、`unknown` と `other` に行を持たせ、自己遷移は点にしない。**推奨。**
   - (b) (a) と同じだが、トグルと同じく最初のサンプルは基準だけにする。
   - (c) 確定した書き込みごとに、自己遷移も含めて数える。すべての段にプローブが要る。

   根拠は 1 節の根拠 3〜5 と 3 節です。
4. **40.4 のコメント。**
   - (a) P12 の決定 10 を保つ。kirimasim はプラグマを読まない。L0 のような設計は FSM の行を持たず、kirimasim-unr は U4c の例を、`case` で選ぶか列挙型のレジスタ一つで書く。**推奨。**
   - (b) 決定 10 を改め、状態レジスタを名指す方法として 40.4 のコメントも受け付ける。

   注：40.4 は、そうしたコメントがあれば、ツール自身の抽出より優先されるとしています。(a) では、kirimasim の FSM カバレッジはそれに従いません。FSM をそのコメントだけで名指す設計には FSM の行がなく、利用者にはその理由が分かりません。(b) は、後の別の提案にすることもできます。

## 今は提案しないもの

- 状態レジスタの配列を、要素ごとに数えること。CVA6 に 8 要素のものが一つあります。
- レジスタのビットに対する `case (1'b1)` のワンホットの書き方。どちらの設計にもありません。
- L0 のように、いくつかのレジスタや連結に分かれた状態。
- 自己遷移、状態にいる時間、弧の列。
- ファイルの中の状態の名前（列挙型のメンバーやパラメータ）。読み手は値を受け取ります。後で、同一性を変えない任意のフィールドとして名前を加えられます。
- リセットの弧をほかの弧と区別すること。
- VPI ヘッダの FSM のオブジェクトを通した実行中のアクセス。M6 です。

## 未確認

- Ibex のビューの README が上流のコミットを正しく述べているか。ファイルは一覧と一致しますが、README は確かめていません。
- 時間とメモリのコスト。数は回数です。負荷の平均が 19〜100 だったため、時間は測っていません。
- レジスタを観測できるように保つことで、設計が生成や融合を失うか。どちらの設計も融合しないので、今回の実行では分かりません。
- アイランドの設定の間での CVA6 のトグルの違いの原因（6 節）。ソースを読んで説明したもので、プロセスの入場回数では確かめていません。
- 4 値モードで、認識したどのレジスタも最初のタイムスロットの終わりにすでにリセットの値を持つ理由（3 節）。VCD で見たもので、たどってはいません。
- 固定の 25 と UVM の負荷にある FSM。調べていません。
- kirimasim-unr の例 L1 は、調査のスクリプトに通していません。
- 次状態の変数が、プロセスから呼ぶ関数の中でも書かれるとき、`front` がそれをどう見つけるか。調査のスクリプトは呼び出しをたどりませんでした。
- 規則 R と規則 C が実在の設計で違うこと。この二つの設計では同じレジスタを取ります。
