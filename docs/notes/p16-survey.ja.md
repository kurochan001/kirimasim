# P16 の調査：複数クロックのアサーションと言語の残り（M0）

[English](p16-survey.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

日付：2026-12-14。基準 `84430350`。状態：**2026-12-14 に計画とともに承認**。これは [P16 計画](p16-assertions-language-plan.ja.md)の M0 の記録です。保守者の依頼で書きました：[2026-12-14 の引き継ぎ](claude-code-handoff-2026-12-14.ja.md)の項目 A3、手順 1 です。コード、仕様、テストは何も変えません。節番号は IEEE 1800-2023 のものです。以下の数はすべて、この記録のために行った実行か数え上げから得たものです。確かめていないことには「未確認」と書きます。

## 1. 測り方

- **バイナリ：** コミット `84430350` の kirimasim 0.6.1。AppleClang 21.0.0 によるリリースビルドで、arm64 の macOS 上です。Linux のビルドは動かしていません。
- **実行層：** 各プローブを `--tier=vm` で動かしました。最後まで動いたプローブは、キャッシュディレクトリを付けた `--tier=native` でも、`--dump-sir=1` のあと `--load-sir=<file>` でも動かしました。3 つの標準出力を比べました。
- **プローブ：**
  - この記録のために小さなデザインを 87 個書きました。形 1 つ、または変種 1 つにつき 1 個です。2 節に挙げます。
  - コミットはしません。2 節の各行に、プローブを書き直せるだけのことを書きます。
  - 期待する結果は、挙げた節を人の手で読んで決めました。
- **コーパス：**

| コーパス | コミット | ライセンス | 用途 |
| --- | --- | --- | --- |
| [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) | `edd2ecc5`（2026-12-13）。`results` ブランチの夜間結果は kirimasim `29098508`、テスト集 `d7299b08`（5 コミット前の祖先）で作られたもの | Apache-2.0 | 3.1 節 |
| [sv-tests](https://github.com/chipsalliance/sv-tests) | `15490e95`（`tools/svtests.py` の固定版） | ISC | 3.2 節 |
| [CVA6](https://github.com/openhwgroup/cva6) | `0087380f`（2026-12-13） | Solderpad 0.51。Apache-2.0 と BSD のファイルを含む。ライセンス表示のある HDL ファイル 477 個だけを数え、表示のない 24 個は除いた | 4 節 |
| [lsi-verification-handbook](https://github.com/kurochan001/lsi-verification-handbook) | `7293e382`（2026-12-07） | Apache-2.0 | 4 節 |
| uvm-core | タグ `2020.3.1`（`78c06547`） | Apache-2.0 | 4 節と、ハンドブックの UVM の例を動かすため |
| `apb_avip`、`spi_avip`、`i3c_avip`（P7 の作業負荷） | `b9e0f885`、`04d4c3ad`、`1b0637b2` | MIT | 4 節 |

- **形を数えるスクリプト：**
  - この記録のために書いたもので、コミットしません。発見的な方法です。規則は次のとおりです。
    - コメントと文字列の中身を取り除いてから、字句に分けます。
    - プロパティとシーケンスの宣言、並行アサーション文、`expect` を見つけます。`,` や `(` のあとの `property` や `sequence` は仮引数の型なので数えません。
    - 標本値関数のクロック引数を除いたあと、異なる `@(...)` イベントを 2 つ以上含む範囲を、複数クロックを使うものとします。
    - 各範囲、各 `default clocking`、各クロッキングブロックのクロックを分類します：posedge、negedge、edge、選択、`iff`、複合、クロッキングブロック、`$global_clock`、値の変化。
    - `always` は、項目の終わり（`;`、`end`、`endtask`、閉じる `)` など）のあとでだけ手続きの始まりとします。それ以外ではプロパティの演算子です。
    - 手続き内の並行アサーションとは、`always`、`always_ff`、`always_comb`、`always_latch`、`initial`、`final` に続く文の中にあるアサーション文です。
    - 再帰プロパティとは、プロパティ宣言の間の循環です。
  - ほかの形はキーワードで見つけます。
    - `let`、`checker`、`randsequence`、`shuffle`、`wait_order`、`expect`。
    - `$inferred_clock` と `$inferred_disable`、`global clocking`、`$global_clock` とグローバルクロッキング関数。
    - `accept_on` と `reject_on`、`local output` と `local inout`、`.triggered` と `.matched`。
    - 第 3 引数が空でない `$past`。
    - シーケンス名の前の `@`、クロッキングブロック内のエッジスキューと `#1step` 出力スキュー。
    - 値として使うイベント。これも発見的で、`=`、`==`、`!=`、`null` の片側にあるイベントを数えます。
  - ですから数は近似です。実際のコードで形が見つかったところは、そのファイルを読んで確かめました。

## 2. プローブの結果

### 2.1 誤った結果

**P16 の形のプローブで、動いて誤った結果を出したものはありません。** 動いたプローブはどれも、挙げた節に合っていました。VM、ネイティブ実行、保存した SIR からの実行で、出力も同じでした。

すでに動く形で、誤った結果が 3 つ見つかりました。どれも未解決の issue があります。P16 の形ではありませんが、1 つ目は計画の M1 と同じコードにかかわります。

1. **[#166](https://github.com/kurochan001/kirimasim/issues/166)、14.15：**
   - 場合：クロッキング入力のスライスのエッジを待つ文で、待っている間に添字が変わるもの（`@(negedge cb.d[k])`）。
   - 規則：添字は、待ちが始まるときに 1 回だけ評価されます。
   - kirimasim がすること：新しい添字に従うので、待ちが起きません。
   - プローブ w16：待ちは 10 で `k == 1` のまま始まり、15 で `k` が 0 になり、25 で `d[1]` が下がります。14.15 によれば 30 で起きるはずですが、kirimasim は 3 つの実行層のどれでも起きません。
   - 普通のベクタで同じ待ちをするプローブ w17 は正しく動きます。
   - kirimasim-tests の `ch14/test_clocking_synchronous_events` も同じように失敗します。
2. **[#190](https://github.com/kurochan001/kirimasim/issues/190)：** 同じティックで終わるシーケンスの一致が 1 つにまとめられます。kirimasim-tests の `ch16/test_sequence_and_or_intersect` と `ch16/test_sequence_first_match` に現れます。
3. **[#191](https://github.com/kurochan001/kirimasim/issues/191)：** `triggered` を読むシーケンスインスタンスに渡したローカル変数から、値が外へ出てきません。`ch16/test_triggered_local_*` の 2 つのテストに現れます。

<a id="slang-acceptance"></a>

### 2.2 固定版の slang が受け付けるものの違い

これはフロントエンドの結果です。kirimasim の実行の結果ではありません。

- kirimasim-tests の `ch16/test_illegal_sequence_event_formal_as_boolean`：
  - slang は、インスタンス化されず、型 `event` の仮引数をブール値として使うシーケンスを受け付けます。
  - 16.8.1 b) はこれを不正とします。
- kirimasim-tests の `ch17/test_checker_covergroup_sample`：
  - slang は、チェッカーの手続きでカバーグループをサンプルすることを拒みます（"checker procedures cannot reference covergroups"）。
  - 17.5 はそこでサブルーチン呼び出しを許します。どちらの読みが正しいかは未確認です。
- kirimasim-tests の `ch17/test_checker_named_empty_binding_takes_precedence_over_wildcard`：
  - slang は、チェッカーのポートへの空の名前付き接続 `.gate()` を拒みます。
  - 未確認です。
- 引き継ぎノートも挙げているプローブ c10：
  - slang は、クロック変数のメンバ選択への `##1` 付きの同期駆動（`cb.s.f <= ##1 v`）を拒みます："intra-assignment cycle delays can only be used with clocking signals"。
  - 14.16 の文法ではクロック変数の式に `select` が付き、`select` はメンバ選択を含めます（A.8.4）。ですから、この拒否は厳しすぎるように見えます。未確認です。
- 次の拒否は規格に合っています。
  - プローブ a03：先頭クロックのない、単一クロックの 2 つのプロパティの `and`（16.16）。
  - a22：`ref` のシーケンスポート。文法にありません。
  - w02：クロックをまたぐ `triggered`（16.13.6）。
  - a25：グローバルクロッキング宣言のないグローバルクロッキング関数（16.9.4）。
  - w13：推論できるクロックのない `$past`（16.9.3）。

### 2.3 形ごとの結果

「動く」は、プローブが 3 つの実行層で期待どおりの出力を出したことを指します。診断は、kirimasim が `unsupported:` のあとに出すもので、その形のソース位置に出ます。

| 形（節） | プローブ | slang | kirimasim |
| --- | --- | --- | --- |
| 複数クロックのシーケンス（16.13.1） | a01 | 受け付ける | "a multiply clocked property" |
| クロックをまたぐ `\|=>` のある複数クロックのプロパティ（16.13.2） | a02 | 受け付ける | 同上 |
| 外側のクロックの下での、単一クロックの 2 つのプロパティの `and`（16.13.3、16.16） | a03b | 受け付ける | 同上 |
| 複数クロックのシーケンスの `cover sequence` | w07 | 受け付ける | 同上 |
| ほかのクロックのシーケンスの `matched`（16.13.5） | w15 | 受け付ける | 同上 |
| プロパティのクロックが `negedge`、`edge`、`iff`、`or`、値の変化、クロッキングブロック `@(cb)`（16.16、14.13） | a04〜a09 | 受け付ける | "this concurrent property clock" |
| プロパティのクロックを与える `negedge` の `default clocking`（14.12） | w06 | 受け付ける | 同上 |
| ビット選択や構造体メンバのプロパティのクロック | w05 | 受け付ける | "a concurrent property clock without a static one-bit slot" |
| 同じクロックを 2 回書いたものは 1 つのクロック（16.16） | w14 | 受け付ける | 動く |
| x から変わる 4 値信号のプロパティのクロック（9.4.2） | w12 | 受け付ける | 動く（0→x と x→1 のエッジでティックする） |
| 手続きのものと違う明示クロック付きの `$rose` と `$past`（16.9.3） | w01、w01b、w10 | 受け付ける | 動く |
| ゲート式付きの `$past`（16.9.3） | a19 | 受け付ける | "$past with a gating expression" |
| `always @(posedge clk iff en)` の中の `$past`（16.14.6、16.9.3） | w03 | 受け付ける | "sample history without a single unguarded posedge or negedge" |
| 本体で `rst_n` を読む `always_ff @(posedge clk or negedge rst_n)` の中の `$past`。16.14.6 c) により `posedge clk` がクロックになる | w04 | 受け付ける | 同上 |
| `default clocking` があり、2 つ目のイベント制御のあとの `$past` | w11 | 受け付ける | 同上 |
| `expect`（16.17） | a10 | 受け付ける | "concurrent assertion" |
| `always` の中の並行アサーション。そのままのものと `if` の下のもの（16.14.6） | a11、a12 | 受け付ける | 同上 |
| 既定引数としての `$inferred_clock`（16.14.7） | a13 | 受け付ける | "this concurrent property clock" |
| イベント制御としてのシーケンス（9.4.2.4） | a23 | 受け付ける | "event control on an expression of this type" |
| 手続きの中の `wait(s.triggered)`（16.13.6） | w09 | 受け付ける | "system function triggered" |
| `global clocking`。プロパティの中と `always @($global_clock)` の中の `$global_clock`（14.14） | a14、a24 | 受け付ける | "global clocking block" |
| グローバルクロッキング関数（16.9.4） | a15 | 受け付ける | 同上 |
| 非同期の `accept_on`、`reject_on`（16.12.14） | a16、a17 | 受け付ける | "asynchronous accept_on or reject_on" |
| 再帰プロパティ（16.12.17） | a18 | 受け付ける | "a recursive property" |
| `local output` と `local inout` の仮引数（16.8.2） | a20、a21 | 受け付ける | "an output or inout local variable argument" |
| 入力と出力のエッジスキュー（14.4） | c01、c02 | 受け付ける | "edge clocking skew" |
| `#1step` の出力スキュー（14.4） | c03 | 受け付ける | "#1step output skew" |
| `iff` 付きのクロッキングイベント。直接のものと仮想インタフェース経由のもの（14.3） | c04、c11 | 受け付ける | "guarded clocking event" |
| `negedge` のクロッキングイベント（14.3） | c05 | 受け付ける | 動く |
| `or` 付きのクロッキングイベント（14.3） | c06 | 受け付ける | "compound clocking event" |
| 型 `real` のクロック変数と、キューのクロック変数（14.3） | c07、c08 | 受け付ける | "nonintegral clocking input" |
| ポート経由のモードポート式。連結を含むもの（25.5.4） | c09、c09b | 受け付ける | 動く |
| 仮想インタフェース経由のモードポート式（25.5.4、25.9） | w08 | 受け付ける | "virtual interface member of this type" |
| モジュールの中のチェッカーインスタンス。チェッカー変数付き（17） | l01、l02 | 受け付ける | "checker instance" |
| 手続きの中のチェッカーインスタンス（17.3） | l22 | 受け付ける | "checker instance in a procedure" |
| 宣言しただけでインスタンス化しないチェッカー | l15 | 受け付ける | 動く |
| モジュール、generate ブロック、インタフェースの中の `let`、モジュールのアサーションで使う `let`（11.12） | l03、l03d、l03e、l04 | 受け付ける | "let declaration" |
| パッケージ（既定引数付き）、手続きのブロック、コンパイル単位の中の `let`（11.12） | l03b、l16、l03c、l03f | 受け付ける | 動く |
| 循環のない `randsequence`。重みのあるものとないもの（18.17、18.17.1） | l05、l17 | 受け付ける | 動く（重み 3:1 で 40,000 回引くと、5 つのシードでそれぞれ約 30,000 と 10,000） |
| `randsequence` の引数、戻り値、再帰（18.17.7） | l06、l13 | 受け付ける | "randsequence production arguments" と "... or return values" |
| `randsequence` の `if`、`case`、`repeat` の項目（18.17.2〜18.17.4） | l14、l18、l19 | 受け付ける | "a randsequence production control item" |
| `rand join`（18.17.5） | l07 | 受け付ける | "randsequence rand join" |
| コードブロックの中の `break`（18.17.6） | l20 | 受け付ける | "a transfer out of a randsequence code block" |
| `shuffle`（7.12.2） | l08 | 受け付ける | "system task shuffle"（sv-tests のテストでは "dynamic container method 'shuffle'"） |
| `wait_order`（15.5.4） | l09 | 受け付ける | "wait_order statement" |
| モジュールのイベントの、代入による併合、比較、`null` の代入（15.5.5） | l10、l11、l12 | 受け付ける | "event used as a value" |
| クラスのコンストラクタに渡すモジュールのイベント。自動ローカルのイベントから代入するモジュールのイベント | l21、l25 | 受け付ける | 同上 |
| 新しいローカルのイベント、またはモジュールのイベントから代入する、クラスメンバのイベント（15.5.5.1。`uvm_event::reset` の形） | l23、l24、u01 | 受け付ける | 動く。古いイベントをすでに待っているプロセスは、15.5.5.1 のとおり起きない |

<a id="differences"></a>

### 2.4 引き継ぎノートや文書との違い

ノートは `5ddda733` で書かれました。それと `84430350` の間には 4 つのコミットがあります。2 つはノートを足すもので、2 つは `tools/mutants.py` とそのテストを変えるものです。ノートが挙げる文書は、どれも変わっていません。ですから、以下の違いはノートとコードの違いです。新しいコミットによるものではありません。

1. **`randsequence` には動く最初の部分集合があります。** SYSTEM_TASKS 13.3 が P2 から定めています：引数のない循環しない生成規則と、正の定数の重みです。
   - [P1_SUPPORT](../P1_SUPPORT.ja.md) は、今も `randsequence` は実装されていないとしています。
   - sv-tests の肯定の `randsequence` シミュレーションテスト 12 個のうち 3 個が通ります。kirimasim-tests では 24 個のうち 4 個です。
2. **`let` は入れ物によって変わります。** パッケージ、コンパイル単位、手続きのブロックでは動きます。モジュール、インタフェース、generate ブロックでは診断されます。これは、入れ物で意味を変えないという CLAUDE.md の規則に反します。
3. **値として使うイベントも入れ物によって変わります。**
   - クラスメンバであるイベントへの代入は、15.5.5.1 の意味で動きます。
   - モジュールのイベントの併合、比較、`null`、モジュールのイベントをコンストラクタに渡すことは診断されます。
4. **プロパティのクロックは、クロッキングイベントより狭いです。**
   - ノートは「より広いクロッキングイベント」を複数クロックと一緒にしています。
   - クロッキングブロックは `negedge` と値の変化ですでに動きます。クロッキングブロックが診断されるのは、`iff`、`or`、`edge`、エッジスキュー、`#1step` 出力スキューだけです。
   - これに対して並行プロパティのクロックは、静的な 1 ビットのスロットの `posedge` でなければなりません。`negedge`、`edge`、`iff`、`or`、値の変化、`@(cb)`、`negedge` の `default clocking`、選択は、どれも診断されます。
5. **手続きの中の標本履歴は、ゲート式のほかにも診断されます。** イベント制御に `iff` があったり、イベントが 2 つあったりする手続き（w03、w04、w11）の中の `$past` やほかの標本値関数は診断されます。ノートはこれを挙げていません。w04 の `always_ff @(posedge clk or negedge rst_n)` は、非同期リセットのある RTL の普通の形です。
6. **ノートが挙げていない形：**
   - イベント制御としてのシーケンス（9.4.2.4）。
   - 手続きで読む `triggered`。
   - 手続きの中のチェッカーインスタンス。
   - 仮想インタフェース経由のモードポート式。
   - クロッキングブロックの中で宣言したシーケンス、プロパティ、`let`（14.3）。
   - 対応していない形の標本オペランドで止まる kirimasim-tests の 20 個のテスト（3.1 節）。
7. **モードポート式はポート経由で動きます。** 診断されるのは仮想インタフェース経由のときだけです。これを使う kirimasim-tests のテスト 6 個のうち 4 個が通ります。
8. **「`ref` のローカル引数」は文法にある形ではありません。** 16.8.2 は `local` を `input`、`inout`、`output` とだけ組み合わせることを許し、slang はそこでの `ref` を拒みます（a22）。リファレンスマニュアルの "Output and `ref` local arguments" は `output` と `inout` を指すようです。未確認です。
9. **ハンドブックの複数クロックの例 6 つは、複数クロックのプロパティを使っていません**（4 節）。
10. **P16 という番号は、前に 1 度出ています。** ノートは、P16 以降の番号を使うノートはないとしています。[P6 の並列実行の計画](p6-parallel-execution-plan.ja.md)は、保守者が並列実行について尋ねた新しいフェーズとして P16 を挙げています。答えは、その作業はすでに P6 にあるというものでした。この番号を持つフェーズはなく、README のどの行もこの番号を使っていません。

## 3. テストでの数

<a id="kirimasim-tests-counts"></a>

### 3.1 kirimasim-tests

- **選び方：** 1 節のスクリプトで、少なくとも 1 つの形を使うテストファイルを 728 個選びました。`84430350` の kirimasim で、テスト集の実行器 `tools/run_kirimasim.py` を使って動かしました。テストごとの結果は、`29098508` での夜間実行の結果と同じでした。違ったのは、テストではない補助ファイル 1 つだけです。
- **動くはずのテスト：**
  - 586 個です。85 個が通り、498 個が未対応で止まり、3 個が失敗します。
  - 失敗のうち 2 つは、2.2 節のチェッカーのテストで、slang が拒むものです。
  - 3 つ目は補助ファイルです。
- **失敗するはずのテスト：** 全部で 142 個です。136 個が通り、5 個が未対応で止まり、1 個が失敗します（`ch16/test_illegal_sequence_event_formal_as_boolean`、2.2 節）。

動くはずのテストについて、形ごとの数を次に示します。複数の形を使うテストは、それぞれの形で 1 回ずつ数えます。

| 形 | テスト | 通る | 未対応 | 失敗 |
| --- | ---: | ---: | ---: | ---: |
| `let` | 180 | 74 | 106 | 0 |
| チェッカー | 110 | 0 | 108 | 2 |
| ゲート式付きの `$past` | 67 | 0 | 67 | 0 |
| 値として使うイベント | 41 | 1 | 40 | 0 |
| `negedge` のプロパティのクロック | 29 | 0 | 29 | 0 |
| `randsequence` | 24 | 4 | 20 | 0 |
| クロッキングブロックのプロパティのクロック | 20 | 0 | 20 | 0 |
| 値の変化のプロパティのクロック | 17 | 0 | 17 | 0 |
| グローバルクロッキング宣言 | 17 | 0 | 17 | 0 |
| 手続きの中の並行アサーション | 17 | 0 | 17 | 0 |
| `expect` | 16 | 0 | 16 | 0 |
| `shuffle` | 15 | 0 | 15 | 0 |
| 非同期の `accept_on`、`reject_on` | 14 | 1 | 13 | 0 |
| 複数クロック | 13 | 0 | 13 | 0 |
| `iff` 付きのクロッキングイベント | 13 | 0 | 13 | 0 |
| グローバルクロッキング関数 | 9 | 0 | 9 | 0 |
| `wait_order` | 9 | 0 | 9 | 0 |
| イベント制御としてのシーケンス | 9 | 0 | 9 | 0 |
| `$global_clock` | 8 | 0 | 8 | 0 |
| `local output`、`local inout` | 7 | 0 | 7 | 0 |
| モードポート式 | 6 | 4 | 2 | 0 |
| 推論クロッキング関数 | 5 | 0 | 5 | 0 |
| `negedge` の `default clocking` | 5 | 0 | 5 | 0 |
| 再帰プロパティ | 4 | 0 | 4 | 0 |
| `matched` | 4 | 0 | 4 | 0 |
| `iff` 付きのプロパティのクロック | 3 | 0 | 3 | 0 |
| エッジスキュー | 2 | 0 | 2 | 0 |
| `$global_clock` のプロパティのクロック | 5 | 0 | 5 | 0 |
| 値の変化のクロッキングイベント | 2 | 1 | 1 | 0 |
| `edge` のクロッキングイベント | 1 | 0 | 1 | 0 |
| `or` 付きのプロパティのクロック | 1 | 0 | 1 | 0 |
| 値の変化の `default clocking` | 1 | 0 | 1 | 0 |

**最初に止まる形。** 夜間実行で通らなかった 3,951 個のテストをすべて `84430350` で動かし直しました。

- 13 個が今は通り、219 個が失敗し、3,719 個が未対応で止まり、1 個が既知です。
- 未対応のうち 1,306 個は "kirimasim cannot load C code yet" で止まります。これは DPI-C のテストについてのテスト集の実行器の制限で、ほかの理由を隠します。
- 残りのうち、最初の未対応の診断が P16 の形に当たるテストは 521 個です。

| 最初に止まる形 | テスト |
| --- | ---: |
| チェッカー | 104 |
| モジュール、インタフェース、generate ブロックの中の `let` | 93 |
| ゲート式付きの `$past` | 67 |
| 値として使うイベント | 57 |
| 1 つの `posedge` 以外のプロパティのクロック | 40 |
| 対応していない形の標本オペランド（ノートにない） | 20 |
| 最初の部分集合を超える `randsequence` | 18 |
| `shuffle` | 15 |
| `iff`、`or`、`edge` 付きのクロッキングイベント | 14 |
| 複数クロック | 14 |
| イベントとしてのシーケンス、手続きの中の `triggered` | 14 |
| `expect` | 12 |
| グローバルクロッキング | 12 |
| 非同期の `accept_on`、`reject_on` | 11 |
| 手続きの中の並行アサーション | 10 |
| 整数型のクロック変数以外のクロッキングブロックのメンバ：整数型でないクロック変数、またはブロックの中で宣言したシーケンス、プロパティ、`let`（14.3） | 6 |
| `wait_order` | 5 |
| `local output`、`local inout` | 5 |
| 再帰プロパティ | 3 |
| ガード付きのイベントや 2 つ目のイベントのある手続きの中の標本履歴 | 1 |

最初に止まる形は、最初のものにすぎません。テストはそのあとで別の形に止まることがあります。

### 3.2 sv-tests

- **実行：** 固定版 `15490e95` で、`84430350` の kirimasim は 344 個のシミュレーションテストのうち 283 個に通りました。P5 の終了時と同じです。37 個の UVM テストはすべて失敗します。実行器が `UVM_NO_DPI` を定義しないためです（P5 の終了、決定 12）。`--parse-only` では 593 個のうち 593 個が通ります。前処理だけの 90 個のテストは除いています。
- **形：** 24 個のファイルが形を使います。
  - そのうちのシミュレーションテスト 16 個のうち、3 個が通ります：`18.17--...randsequence_0`、`18.17--...randsequence_2`、`18.17.2--...if-else-production-statements_0`。
  - 失敗する 13 個は、どれも未対応で止まります。
    - `randsequence` のテスト 9 個：
      - `18.17.1` weights_0（正の定数でない重み）。
      - `18.17.2` if-else_2、`18.17.3` case_0、`18.17.4` repeat_0。
      - `18.17.5` rand-join_0 と _2。
      - `18.17.6` break-and-return_0 と _2。
      - `18.17.7` value-passing_0。
    - `shuffle`（`chapter-7/.../ordering-methods/shuffle.sv`）。
    - イベントとしてのシーケンス（`9.4.2.4--event_sequence`）。
    - UVM のテスト 2 個、`16.13--sequence-multiclock-uvm` と `16.17--expect-uvm`。この 2 個は、形に対応しても、実行器が `UVM_NO_DPI` を定義しない間は失敗します。
- **構文解析だけのテスト：**
  - 構文解析だけのテストのうち 4 個は `parse` に通ります。しかし、すべてを実行すると `let`（`11.12--let_construct`）、グローバルクロッキング（`14.3--global-clocking-block`）、`expect`（`16.17--expect`）、`18.14--random-stability_1` のアンパック配列の代入で止まります。
  - 否定の `randsequence` テスト 3 個は、期待どおり slang が拒みます。

## 4. 実際のコードでの数

| コーパス | 数えたファイル | 並行アサーション | P16 の形 |
| --- | ---: | ---: | --- |
| CVA6 `0087380f` | 477 | 62 ファイルに 271 個、すべて `posedge` | なし |
| `apb_avip`、`i3c_avip` | 77、140 | 0 | なし |
| `spi_avip` | 140 | 2 ファイルに 36 個、すべて `posedge`。これらのファイルの `negedge` のプロパティは、ブロックコメントの中にある | なし |
| uvm-core 2020.3.1 の `src` | 170 | 0 | `uvm_event.svh` の、値として使うイベント（クラスメンバのイベントへの代入、4 か所）。これは動く（プローブ u01） |
| ハンドブックの複数クロックの例 6 つ | HDL ファイル 18 個 | `local-uvm-multiclock/tb/top.sv` に 11 個（`assert` 1 個、`cover` 10 個）。どれも単一クロックで、`src_clk` か `dst_clk` | `local-uvm-multiclock/formal/mailbox_formal.sv` に `$global_clock` が 1 回。形式検証ツール専用のファイル（`always @($global_clock)`） |
| ハンドブックのすべての例 | 534 | 数えていない | 複数クロックのファイルが 1 つ（`local-sva-patterns/probes/accept_multiclock.sv`）。`iff` 付きのプロパティのクロックが 3 つ（`local-mxfp4/upstream/tb/mxfp4_bdp_sva.sv`）。`matched` が 2 回（`local-riscv-iss`） |

ハンドブックの例も動かしました（ソースにタイムスケールが要るので `--timescale=1ns/1ps` を付けました）。

- **`local-async-fifo`、`local-cdc-bridge`、`local-cdc-handshake`、`local-irq-cdc`、`local-clock-switch`：** テストベンチは、未対応の診断なしにエラボレートされました。どれも 0 ps で自分の `$fatal` で止まりました。刺激のファイルを指定するプラスアーグを求めるためです。刺激を付けて動かしてはいません。
- **`local-uvm-multiclock`。uvm-core 2020.3.1 と `+define+UVM_NO_DPI` で：**
  - `+CLOCK_PAIR=0`、1、2 のそれぞれで `$finish` まで動き、`UVM_ERROR` は 0、`UVM_FATAL` は 0 でした。1 回の実行は約 0.5 秒でした。
  - ペア 0 の計数は、試行 9,632、成功 2,045、空成功 617、失敗 6,942、無効化 28 でした。失敗には、一致しなかったカバーの試行が入ります。PERFORMANCE 3.2 が `assertion.failures` をそう定めているからです。
  - 出力は、例自身の参照結果と比べていません。

ですから、数えた実際のコードでは、P16 のどの形もほとんど重みがありません。2 クロックの例は、プロパティが単一クロックなので、今日動きます。形の重みは実際のコードからではなく、テストから来ます。

<a id="spec-places"></a>

## 5. 改訂が要る仕様の箇所

ここではどの改訂も書きません。どれも、そのマイルストーンの承認のあとに書きます。マイルストーンは[計画](p16-assertions-language-plan.ja.md#milestones)のものです。

| 仕様、節 | 今の内容 | マイルストーン |
| --- | --- | --- |
| ASSERTION_COVERAGE_SPEC、"Procedural sampled-value functions in P2" | ゲート式と、標本履歴の複合クロックやガード付きクロックを診断する | M1 |
| ASSERTION_COVERAGE_SPEC、"Module-scope single-clock properties" | 静的な 1 ビットの `posedge` のクロック 1 つ | M1、M5 |
| ASSERTION_COVERAGE_SPEC、"Sequences and properties (P5.4)" | 診断する形の一覧：複数クロック（16.13）、非同期の打ち切り、再帰、手続きのアサーション。エンジン：1 つのクロックでプロパティごとに残余グラフ 1 つ | M1、M3、M5、M6 |
| ASSERTION_COVERAGE_SPEC、"Assertion control" | `expect` は P5 の外 | M3 |
| ASSERTION_COVERAGE_SPEC、新しい節 | チェッカー（17）。どの節も扱っていない | M4 |
| SCHEDULER_SPEC 9.1 | イベント制御。イベントとしてのシーケンス（9.4.2.4） | M1、M3 |
| SCHEDULER_SPEC 9.4 | 名前付きイベント：`wait_order` と値としてのイベントは未対応 | M2 |
| SCHEDULER_SPEC 15 | 遅延アサーションの保留キューと吐き出し点。手続きの並行アサーション（16.14.6.2）がここに加わる | M3 |
| SCHEDULER_SPEC 19 | エッジスキュー、グローバルクロッキング、`iff` のない 1 つの信号イベント以外のクロッキングイベントを、P5 の外に残したものとして挙げる | M1、M5 |
| SCHEDULER_SPEC、"Approved module-scope concurrent properties (2026-12-04)" | クロックと無効化の観測者を、モジュールスコープのプロパティにだけ登録する。評価は Observed | M1、M3、M5、M6 |
| SCHEDULER_SPEC、"Approved clocking blocks (2026-12-05)"、Skews の項とクロッキングイベント | エッジスキュー、グローバルクロッキング、ほかのクロッキングイベントを除く | M1、M5 |
| SIR_SPEC 3.2.1、4.1 | イベントのスロットとその既定値。イベントのハンドル | M2 |
| SIR_SPEC 5.12 | アサーションの場所 | M1、M3、M4 |
| SIR_SPEC 5.13 | クロッキングのスキュー：エッジスキューなし、出力の `#1step` なし | M1 |
| SIR_SPEC 7 | プロセス：`expect` はプロセスを止める。チェッカーの手続き | M3、M4 |
| SIR_SPEC、`$assert.property` の記述子とプログラムの文法（形式 1） | 「静的な 1 ビットのクロックのスロット、エッジ名 `posedge`」。プログラムにクロックの節点がない | M1、M5、M6 |
| SIR_SPEC、形式 1：`Design.clockingBlocks` と標本履歴の記録 | クロッキングブロックのクロックの範囲とエッジ。`$past` のゲートには記録の変更が要る（P5.4 の提案、2026-12-05 の修正） | M1 |
| `docs/spec/sir-v1-contract.txt` | オペランド 9 個の `$assert.property`、`AssertionSite`、`clockingBlocks` | M1、M5 |
| RUNTIME_ABI 4.2、サービス 9（イベント）と報告のサービス | イベントの値。プロセスの保留アサーションの吐き出し | M2、M3 |
| RANDOMIZE_SPEC、"The constraints supported"（"Not yet" の一覧） | `shuffle` と、より広い `randsequence` | M7 |
| SYSTEM_TASKS 13.3 | `randsequence` の最初の部分集合。`shuffle` と残りは、残った P5 の作業 | M7 |
| UNSPECIFIED_BEHAVIOR D9（`wait_order`） | 「後で」 | M2 |
| UNSPECIFIED_BEHAVIOR L1、L2、L4、L5、L7 | 単一クロックのプロパティについて有効。L4 はそう書いている | M1、M3、M5、M6 |
| UNSPECIFIED_BEHAVIOR の K の行 | 乱数を引く順序：`shuffle`、`rand join`、チェッカーの `rand` 変数 | M4、M7 |
| PERFORMANCE 3.2 | `assertion.*` の計数。`assertion.residuals_peak` は「1 つのクロックイベントのあと」 | M5 |
| CLI.md 2.3 | `--assert-incomplete`。プロパティの保留中の試行について書かれている | M3（`expect`）、M5 |
| TEST_SUITE、"90% of our own tests" | 凍結した母集団から `randsequence` を除く | M7 |
| TEST_SUITE、sv-tests の実行 | `UVM_NO_DPI` のない UVM の呼び出し（P5 の終了、決定 12） | M8 |

仕様ではない文書も 2 つ変わります。

- [リファレンスマニュアル](../REFERENCE_MANUAL.ja.md)：クロッキングブロックの段落と、ローカル引数、クロック、打ち切り、再帰の段落。
- [P1_SUPPORT](../P1_SUPPORT.ja.md)：「分岐とループ」の行、`shuffle` の行、`let`、チェッカー、`randsequence` を挙げる後のフェーズの一覧。

VALUE_SEMANTICS（イベント制御のエッジを定める）と CODEGEN_SPEC もこれらの形について調べましたが、変更が要る箇所は見つかりませんでした。`posedge` 以外のクロックのために、生成コードに新しいサービスが要るかは未確認です。

<a id="reference-evaluator"></a>

## 6. kirimasim-tests の SVA 参照評価器

- **述べている範囲：** その文書（`docs/sva-reference-formal-verification.md`、英語版は `.en.md`）は、複数クロック、イベント領域の一般のスケジューリング、手続きのアサーションのキューを範囲の外としています。トレースの読み込みは、グリッチのないスカラーのクロック 1 つを受け付けます。
- **すでにモデル化しているもの：** モジュール `tools/sva_reference/clocking.py` は、有限の語の上で Annex F のクロックの書き換え（F.5.1.1、F.5.1.2）をモデル化しています。
  - 入れ子の `@(c2)` のためのクロックの節点。
  - `posedge`、`negedge`、`edge`、イベントの `or`、グローバルクロッキングのクロック関数。
  - 同期と非同期の打ち切り。
- **限界：** ローカル変数がありません。形式検証のケースでだけ使われています。そのマイルストーン M4 は、2 クロックのケース、チェッカーとプログラムのケースを先送りしました。
- **判断：**
  - おそらく広げられます：複数クロックと、グローバルなティックごとの文字を持つトレースの読み込みと、入れ子のクロックを `clocking.py` で評価するエンジンの経路です。
  - それでクロックをまたぐ `matched` とローカル変数に足りるかは未確認です。
  - 広げるのは kirimasim-tests での別の提案です。この記録はそこで何も提案しません。

## 7. 動かさなかったことと、未確認のこと

- Linux では、どのプローブも数え上げも動かしていません。
- ハンドブックのテストベンチは刺激を付けて動かしていません。UVM の例はその参照と比べていません。
- 4 値の振る舞いは、x からの 1 つのクロック（w12）でだけ調べました。
- CVA6 のアサーションは数えただけで、動かしていません。
- 形を数えるスクリプトは発見的です。数えた木の外のマクロや `include` ファイルで書かれた形は見ていません。
- 2.2 節の 2 つのチェッカーのテストについて、17.5 のどちらの読みが正しいかは未確認です。
- kirimasim-tests の評価器が、ローカル変数のある複数クロックまで扱えるかは未確認です。
- 動的な記憶域や自動の記憶域のクロック変数は、c08 のキューのほかには調べていません。

## 8. 再現の仕方

- **プローブ：**
  - 2.3 節の各行から、プローブを書きます。
  - `kirimasim parse <file>` を、続けて `kirimasim --tier=vm <file>` を動かします。
  - 動くプローブは、`kirimasim --tier=native --cache-dir=<dir> <file>` と、`kirimasim --dump-sir=1 <file> > f.sir` のあとの `kirimasim --load-sir=f.sir` でも動かします。標準出力を比べます。
  - u01 には、uvm-core の `src` ディレクトリを `-I` で、`+define+UVM_NO_DPI` と `uvm_pkg.sv` を足します。
- **kirimasim-tests：** テスト集のチェックアウトの中で `python3 tools/run_kirimasim.py --kirimasim <binary> -j 6 --json <out> <tests>` を動かします。それから、`results` ブランチの `latest/kirimasim.json` と比べます。
- **sv-tests：** `python3 tools/svtests.py --sv-tests <15490e95 のチェックアウト> --kirimasim <binary> --out <dir>` と、同じものに `--parse-only` を付けたものです。
- **ハンドブック：**
  - 各例のテストベンチを、その RTL と `--timescale=1ns/1ps --top=<bench>` でエラボレートします。
  - `local-uvm-multiclock` には、uvm-core 2020.3.1 と `+define+UVM_NO_DPI`、例の `run.py` が挙げるソースファイルとプラスアーグ、`+CLOCK_PAIR=<n>` を使います。
