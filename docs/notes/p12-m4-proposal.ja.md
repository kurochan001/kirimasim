# P12 M4：式カバレッジ — 提案

[English](p12-m4-proposal.md) · 英語版が正本です。この日本語版はそれに従い、食い違うときは英語版が優先します。

日付：2026-12-14。基準 `84430350`。状態：**2026-12-14 に承認。** どの問いも推奨のとおりです。 [2026-12-14 の引き継ぎ](claude-code-handoff-2026-12-14.ja.md)の項目 A4 です。[P12 計画](p12-code-coverage-plan.ja.md)のマイルストーン M4 を扱います。計画の承認項目 7 は、式の規則を別の提案にするよう求めています。この文書で `docs/spec/`、コード、試験は変わりません。下に提案する文言は、M4 のコードより前に、M4 の仕様の commit で `docs/spec/` に入れます。M5 は始めていません。

**動かしたもの。** 調査には三つの道具を使いました。

- kirimasim 0.6.1。基準で release プリセットでビルドしました。`--version` はコミット `84430350b381` と AppleClang 21.0.0 を示します。バイナリの SHA-256 は `4250eb92` で始まります。
- 構文木には、固定したコミットの slang 12.2.0+1340a98f4 を使いました。
- 作業用ディレクトリに置いた Python のスクリプト。コミットしていません。方法はこの文書に書きます。

ホストは Apple M5 Max、macOS 27.2 です。他の作業で負荷が 6 から 9 だったため、**時間は測っていません**。下の数はすべて数えたものか、すでに記録された測定から取ったものです。

## 要約

- **規則。** 推奨は論理演算子だけ、つまり `!`、`&&`、`||`、`->`、`<->` です。
  - 点は、実行時に評価される式のうち項が二つ以上のものすべてから作ります。
  - 評価のたびに、各項は六つのアームのうちちょうど一つに数えます。値が結果を決めたときは `true` か `false`、値は分かっていたが決めなかったときは `true-masked` か `false-masked`、それ以外は `unknown`、短絡評価で調べられなかったときは `skipped` です。
  - この規則は MC/DC ではなく、ファイルも MC/DC とは称しません。
- **ファイル。** 新しい種類は `expression` です。選んだときは `code-3` を使います。選ばないファイルは `code-1` と `code-2` のまま、バイト単位で変わりません。
  - Ibex は計測行が 425、CVA6 は 6,168 増えます。M2 での行数はそれぞれ 3,916 と 24,463 でした。
- **コスト。**
  - Ibex で項が二つ以上の式が評価される回数は、行と分岐のヒットの 1.2% です。
  - CVA6 では 19.9% で、その 63% が継続代入です。
  - 時間は測っていません。測定の計画は M2 の手順に従います。
- **K1 と K4。**
  - 基準では K1 に答えていません。ファイルにソースの表がありません。すべての種類と機能カバレッジの行にかかわるので、別の提案にするのがよいと考えます。
  - この提案は、式について K4 を定めます。
- **P10 M2b。** P5.5 が M2a より前に M2b を実現していました。文書が古いので、そのことを記録するべきです。

## 1. 規則：標準が決めていることと選択肢

### IEEE 1800-2023 の定め

以下は、挙げた節を言い換えたものです。標準の本文は引用していません。

- **40 章（コードカバレッジの制御と API）。** 40.2.1 は、API が少なくとも扱うカバレッジの種類として、文、トグル、FSM、アサーションの四つを挙げます。ツールが種類を加えることは認めています。40.2.2 が定義するのはこの四つだけです。40.3.1 の定数と 40.5.1 の VPI プロパティには、式の種類も分岐の種類もありません。
  - したがって標準は式の規則を kirimasim に任せており、ここに書く規則は 40 章と矛盾しません。
  - これで、P12 計画の「未確認」にある、節の番号と節が決めることの項目が片づきます。
  - 40.4 は、ソースのコメントで FSM を認識します。P12 の決定 10 はプラグマを読まないので、これは M5 にかかわります。
- **11.3.5。** `&&`、`||`、`->`、`?:` は短絡評価をします。評価されないオペランドの副作用は起きません。ツールがほかの評価を省いてよいのは、規則に従った場合と同じ結果になるときだけです。
- **11.4.7。**
  - 論理演算子の結果は 1、0、x のいずれかです。あいまいな値の `!` は x です。
  - `a -> b` は `!a || b` を意味します。`a <-> b` は `(a -> b) && (b -> a)` を意味しますが、各オペランドはちょうど一度だけ評価します。
  - 最初のオペランドは必ず評価します。`&&` と `->` では、最初のオペランドが偽なら二つ目は評価しません。`||` では、最初のオペランドが真なら同じです。
- **11.6.1、表 11-21。** `&&`、`||`、`->`、`<->` のオペランドは自己決定で、結果は 1 ビットです。
- **11.4.11。** 条件があいまいな `?:` は、両方のアームを評価して組み合わせます。
- **12.4 と 12.7.1。** `if` やループの条件が 0、x、z なら偽です。
- **11.4.8。** ビット演算子はビットごとに働きます。標準はこれに真理値も短絡評価も与えていません。
- **12.4.2 と 12.5.3。** `unique`、`unique0`、`priority` の追加の検査です。

kirimasim の [VALUE_SEMANTICS](../spec/VALUE_SEMANTICS.ja.md) 3.5 は、幅の広いオペランドや不定のオペランドの真理値をすでに決めています。どれかのビットが 1 なら真、すべて 0 なら偽、それ以外は不定です。左辺が不定なら右辺も評価します。

### 選択肢

| 問い | 選択肢 | 推奨 |
| --- | --- | --- |
| 演算子 | **A**：`!`、`&&`、`\|\|`、`->`、`<->`。**B**：A に 1 ビットのビット演算 `&`、`\|`、`^`、`~^`、`~` を加える | A |
| 点とは何か | 項が二つ以上の式の各項。項とは、規則の演算子ではない最大のオペランドです。対象の式は (a) 実行時に評価されるすべての式、または (b) 条件だけ | (a)。問い 2 を参照 |
| 何を数えるか | **R1**：各項の値（真、偽、不定、省略）。**R2**：各項が結果を決めた回数（計画の出発点）。**R3**：式ごとの短絡評価の真理値表の行。**MC/DC の対** | R2 と R1 を合わせた、項ごとに互いに素な六つのアーム |
| 短絡評価で調べられなかった項 | 専用のアームにする、偽として扱う、数えない | 言語の規則で決まる専用のアーム `skipped` |
| x、z、幅の広いオペランド | 3.5 による真理値と `unknown` アーム、またはビットごとの点 | 3.5 による真理値。`unknown` アームは 4 値型の項だけ |
| いつ数えるか | 評価のたび、またはタイムスロットの終わりでのサンプリング | 行と分岐と同じく評価のたび |

**根拠。**

1. **演算子。**
   - 標準が真理値と短絡評価を定めているのは論理演算子だけです（11.4.7 と 11.4.8 の対比）。規則 A なら「結果を決めた」と「省略された」は標準の意味のままです。
   - 規則 B ではビット演算子にも真理値の規則が要り、しかもそれらは決して省略されません。
   - 規則 B は、CVA6 で式が 5 倍、行が 7 倍になります（2 節）。
2. **R2 と R1 を合わせる。**
   - 計画の表は「項が結果を決めた回数」（R2）を求めています。
   - kirimasim-unr の U4b は、短絡評価で調べられなかった項と、評価されて偽だった項を区別するよう求めています。
   - 互いに素な六つのアームなら両方に応えられます。`true` と `true-masked` の和は項が真だった回数なので、R1 は足し算で得られます。
   - 評価のたびに各項はちょうど一つのアームに加わります。したがって式のすべての項で合計が等しく、これは試験で確かめられる性質です。
3. **R3 や MC/DC の対を選ばない理由。**
   - R3 は式の形に応じて増えます。CVA6 で最大の 14 項の式は、短絡評価の行が 150、真理値表全体なら 16,384 です。
   - MC/DC の対は二つの評価の関係です。足し合わせられる回数ではないので、足して併合することができません。計画の併合の規則は回数を足すことです。
   - 読み手は、ある項の決めたアームが両方とも 0 でないことを求めることはできます。一度だけ現れる項で、演算子が `!`、`&&`、`||`、`->` だけのとき、これはその項の「masking MC/DC」に当たると論じられます。この形は FAA の報告 DOT/FAA/AR-01/18（Chilenski、2001）が名づけたものです。報告自身の定義との一致は**未確認**で、シミュレータはこの名前を使いません。
4. **評価のたびに数える。**
   - 行と分岐は、あるスケジュールのもとで実際に訪れた回数をすでに数えています（P12 の決定 7）。
   - タイムスロットの終わりでのサンプリングには式をもう一度評価する必要がありますが、プローブは何も評価しません（SIR_SPEC、`code.hit`）。
   - アイランドのメンバーは VM の評価回数を保ちます（CODEGEN_SPEC、アイランドの実行）。そのため継続代入も、一つのスケジュールの中ではどの段でも同じ回数になります。

## 2. 調査：Ibex と CVA6 の式

**入力。**

- [M2 の測定](../measurements/2026-12-13/p12-m2/summary.ja.md)と同じビューを使いました。Ibex の 37 ファイルと Ibex のアダプタ、CVA6 の 165 ファイルの合成ビューとそのアダプタです。
- 各ファイルの SHA-256 は[入力の一覧](../measurements/2026-11-27/p4-coremark-profile.json)と一致します。
- 基準で `--code-coverage=line,branch` の有無それぞれで保存した SIR は、M2 と同じ正規化ハッシュになりました。Ibex は `329a15f9` と `6dba920d`、CVA6 は `60e6dace` と `26666e08` です。ソース名は序数に置き換えています。
- 8,192 サイクルのネイティブ実行のカバレッジファイルは、M2 のものとバイト単位で同じでした。CoreMark 全体の実行も同じで、Ibex は `8825f9d2`、CVA6 は `51d962c5` です。

**方法。**

- 固定した slang で、同じファイルと引数から、ソースの位置と詳しい型の付いたエラボレーション後の構文木を JSON に書き出しました。
- スクリプトはインスタンスの木をたどり、共有されたインスタンスの本体を解決しました。訪れたのは次のものです。
  - 手続きブロック、サブルーチン、継続代入、ネット宣言、変数の初期化子、ポート接続。
  - アサーションは、ほかと分けて扱いました。
- 根が規則の演算子である式ごとに、次を記録しました。
  - 項。
  - 各項の幅、4 値かどうか、エラボレーション後に定数かどうか、短絡演算子で省略されうるかどうか。
  - 演算子の混在と、同じオペランドの繰り返し。
- **数え方が忠実である理由。** スクリプトが見つけた `if` と手続きの `?:` の判定の数は、アダプタを含めて、kirimasim の分岐の行のもとになる判定の数と一致します。
  - Ibex：468。計測 403 と `constant-folded` 65 で、それぞれ 2 行です。
  - CVA6：インスタンスのあるものが 2,142。計測 2,136 と畳み込み 6 です。
  - CVA6 にはさらに、インスタンスのない判定が 65 あり、`true` と `false` の行 130 になります。

**規則 A、インスタンスごと、アダプタを除いた設計。** 「複数項」は項が二つ以上のことです。

| 場所 | Ibex：箇所 / 複数項 / 項 | CVA6：箇所 / 複数項 / 項 |
| --- | --- | --- |
| `if` と手続きの `?:` の条件 | 456 / 29 / 71 | 2,180 / 514 / 1,344 |
| 継続代入の中の `?:` の条件 | 87 / 3 / 7 | 1,927 / 40 / 83 |
| 継続代入とネット宣言のその他の論理式 | 2 / 2 / 6 | 201 / 197 / 414 |
| 手続きコードのその他の論理式 | 0 | 57 / 53 / 138 |
| ポート接続 | 0 | 1 / 1 / 2 |
| ループの条件 | 5 / 0 / 0 | 166 / 0 / 0 |
| **複数項の式すべて** | **34、項 84** | **805、項 1,981** |

| 複数項の式の形 | Ibex | CVA6 |
| --- | ---: | ---: |
| 一つの式の最大の項数 | 5 | 14 |
| 短絡演算子で省略されうる項 | 50 | 1,176 |
| 4 値型 / 2 値型の項 | 84 / 0 | 1,383 / 598 |
| 1 ビットより広い項 | 0 | 0 |
| エラボレーション後に定数の項 | 4 | 499 |
| 根で定数の式 | 3 | 225 |
| インスタンスのない式（パッケージのコード） | 0 | 16 |
| `&&` と `\|\|` が混ざる式 | 6 | 105 |
| 同じオペランドが二度書かれた式 | 0 | 27 |
| 演算子 `&&` / `\|\|` / `!` | 27 / 23 / 14 | 970 / 206 / 206 |
| `->` と `<->` の使用 | 0 | 0 |

**ほかに分かったこと。**

- `!` だけの単一項の条件には式の行を作りません。分岐の行がすでに数えているからです。Ibex に 81、CVA6 に 162 あります。
- 複数項の式に 1 ビットより広い項はありません。CVA6 の単一項の条件のうち 5 個は 32 ビットです。
- 計測される式のうち、Ibex の 2 個と CVA6 の 11 個は、省略されうる位置に入れ子になっています。短絡演算子で省略されうる項の中か、`?:` のアームの中です。
- イベント制御、`wait`、`&&&`、アサーション、カバーグループ、制約の中の式は**数えていません**。

**規則 B。** 複数項の式は Ibex で 178 個（項 473）、CVA6 で 4,033 個（項 10,074）です。このうち継続代入の右辺は、Ibex で 124 個（項 338）、CVA6 で 3,289 個（項 8,142）です。

**ファイルの行数（インスタンスごと、設計）。** 推奨のアームでは、定数でない項に四つのアームがあります。型が 4 値なら一つ、省略されうるならさらに一つ加わります。

| | Ibex | CVA6 |
| --- | ---: | ---: |
| 計測する式 / 計測行 | 31 / 425 | 564 / 6,168 |
| 未計測：`constant-folded` の式 / `no-instance` の式 / `constant` の項 | 3 / 0 / 1 | 225 / 16 / 237 |
| 比較用：項ごとに `true` と `false` だけの R1 | 152 | 2,194 |
| 比較用：推奨のアームで規則 B | 2,370 | 44,416 |
| M2 の行（行と分岐、計測 + 未計測） | 3,169 + 747 | 14,232 + 10,231 |

slang は Ibex の判定条件のうち 152 個を定数と判断しますが、分岐の種類が畳み込むのはそのうち 65 個だけです。理由は**未確認**です。下の式の規則は「定数」を言語で定めるので、下げの処理が何を畳み込むかには左右されません。

**固定の 25**（[kirimasim-tests `befffe90`](https://github.com/kurochan001/kirimasim-tests/blob/befffe9069ef17894f2559328d1b8494732917d3/bench/daily.json)、ソースはハッシュで照合）：

- 規則 A で複数項の式を持つ設計は二つだけです。
  - `bus_fabric`：式 8 個、項 16。継続代入が 4、`if` が 4。
  - `fifo_stream`：式 3 個、項 6。
- 規則 B では、`casez_struct`、`mem_rw`、`nba_shift` に一つずつ式が加わります。
- 日々の設計で融合するのは `comb_chain` だけで、これには複数項の式がありません。

## 3. どの段でも同じ回数

**方法。** M2 の仕組みがそのまま使えます。

- 評価ごとにプローブ一つを元の位置に置き、二度と評価しません。
- プローブは、下げ、生成、融合を通じて観測できる効果として保ちます。
- フォールバックは効果より前に行います。
- `--tier-check` は順序どおりのプローブを比べます。
- P7 の並列実行は、確定した実行についてだけカバレッジを一度数えます。

式では規則が一つ加わります。各項の状態は、言語の規則によって値から決め、ある段がたまたま何を計算したかからは決めません。

- 11.3.5 は、副作用のない右オペランドを段が評価することを許します。kirimasim はそのような木をすでに分岐なしの `land` と `lor` に下げており、生成器はそれをビット演算に変えることがあります。
- 項が `skipped` になるのは、3.5 で左オペランドが結果を決めたときちょうどです。`&&` と `->` では偽、`||` では真のときです。
- カーネルはこれを、左にある項の値から導きます。プローブに要るのは、評価された各項の真理値だけです。

**M2 の 98 条件で確かめられるか。** 一部だけです。

- 方法、つまりアイランドの設定ごとにファイルがバイト単位で同じことと、スケジュール同士の比較は、そのまま使えます。
- 98 条件のうち、規則 A で式の行を持つのは 12 だけです。
  - Ibex と CVA6 の両方の状態モード。
  - `bus_fabric` と `fifo_stream` の、両方の状態モードと両方の刺激の大きさ。
- 12 個すべてで生成コードが動きました。マニフェストの大きさで 2 値モードのとき、M2 はこの二つの日々の設計で 8,418,446 回と 2,159,643 回の生成呼び出しを記録しています。
- **98 個のどれも、融合した領域に式を持たず、項にわざと x や z を入れてもいません。** したがって 98 条件は回帰の確認として残します。正しさと融合した領域には、生成した行列が要ります（「試験」の節）。

**基準での M2 との違い。**

- 2 値モードの CVA6 全体の実行で、基準は生成呼び出し 753,172,677 回と VM への入場 84,423,475 回を記録しました。
- `7576f3bf` の M2 では 36,251,061 回と 801,345,091 回でした。
- 合計は等しく（837,596,152）、カバレッジファイルはバイト単位で同じです。
- つまり CVA6 のプロセスの多くが、いまは生成コードで動きます。原因はおそらく M2 以降の P15 の作業ですが、**未確認**です。
- Ibex は変わらず、生成呼び出しは 156,024,923 回です。
- したがって M2 の CVA6 の時間は基準を表しておらず、M4 の測定は自分の基準線を測り直す必要があります。

## 4. 種類を約束する前のコスト

代わりの指標には、基準での実行から得た回数を使います。2 値モード、ネイティブ、`line,branch` 付きの保存 SIR からの実行です。

- **E** は、複数項の式それぞれを、その評価回数を与える行またはプロセスに結びつけます。
  - `if` は二つの分岐の行の和です。
  - 手続きの `?:` は、その `?` の分岐の行です。
  - ほかの手続きの式は、その文の行の行です。
  - 継続代入の式は、その位置にある継続代入プロセスへの入場回数（VM と生成の和）で、`--report-tier` から取りました。
- **T = E × 項数** は、カーネルが分類する項の状態の数の上限です。
- 結びつけられなかった箇所：
  - CVA6：手続きの 24 箇所（インスタンスのないパッケージ関数 16 と、複数行にわたる `?:` 8）。その評価は数に入っていません。
  - Ibex：なし。

| 規則 A | Ibex 8,192 サイクル | Ibex CoreMark（433,198 サイクル） | CVA6 8,192 サイクル | CVA6 CoreMark（1,051,805 サイクル） |
| --- | ---: | ---: | ---: | ---: |
| 行と分岐のヒット | 10,352,627 | 555,892,751 | 20,526,394 | 2,757,534,427 |
| E、手続き | 114,695 | 5,912,385 | 1,526,007 | 207,116,764 |
| E、継続 | 11,669 | 646,273 | 2,556,403 | 333,702,101 |
| E（ヒットに対する割合） | 126,364 (1.22%) | 6,558,658 (1.18%) | 4,082,410 (19.9%) | 540,818,865 (19.6%) |
| T の上限（ヒットに対する割合） | 310,447 (3.0%) | 16,125,248 (2.9%) | 9,139,593 (44.5%) | 1,213,498,829 (44.0%) |
| 規則 B での E（ヒットに対する割合） | 657,124 (6.35%) | 35,568,234 (6.40%) | 6,096,422 (29.7%) | 811,622,957 (29.4%) |

全体の実行は CoreMark の CRC `e9f5 e714 1fd7 8e3a e714` と、ファームウェアの終了 0 を出力しました。

**時間への換算（仮定であり、測定ではありません）。**

- M2 で行と分岐が加えた時間は、ヒット 1 回あたり Ibex で約 4.0 ns、CVA6 で約 21.7 ns でした。2 値モードの中央値の差をヒット数で割ったものです。
- 式のプローブ 1 回がヒット 1 回と同じコストなら、規則 A は Ibex で約 0.2%、CVA6 で約 3% を加えます。
- この換算が弱い理由は二つです。
  - CVA6 の値は、3 節で述べた生成コードへの移行より前のものです。
  - オペランドの多いプローブが、生成や融合のいまの働きを妨げるかもしれず、回数ではそれが分かりません。
- したがってこの種類は、下の「測定」をしてから約束します。

**バイト数。** M2 のファイルの行の平均の大きさ、Ibex で約 116 バイト、CVA6 で 148 バイトから見ると、新しい行は約 50 KB と 1.0 MB を加えます。これは見積もりです。

## 5. kirimasim-unr の K1 と K4

kirimasim-unr は `749e2ab`、その引き継ぎは `b9e2bd5` で読みました。

- **K1（ソースの表、またはファイル番号の決まりを述べること）：基準では答えていません。**
  - コードの行、機能カバレッジのビンの行、ディレクティブの行はいずれも、`source` を設計のソース名の表への番号で示します。
  - カバレッジファイルにも結果ファイルにもその表はありません。試しに作ったファイルでも確かめ、この調査での結びつけには SIR のダンプが必要でした。
  - 設計のダイジェストは名前を序数に置き換えるので、名前は意図して同一性の外にあります。
  - kirimasim-unr は、種類、階層名、行、列で突き合わせ、番号は不透明なものとして扱います（その IN-04）。
  - **推奨：別の小さな提案にします。** K1 は式だけでなく、すべての種類と機能カバレッジの行にかかわります。また、この提案で決めるべきでない規則が要ります。
    - コマンドラインで与えたとおりの名前（ホストの絶対パスになりうる）。
    - 併合するとき、二台の機械で異なる名前。
    - ダイジェストの外に置く名前。
- **K4（点の名前、定義の版、数え方、未計測の理由）。** kirimasim-unr は 2026-12-14 に、M1〜M3 についてはこれで足りると確かめています。式について、この提案は四つすべてを定めます。
  - 名前 `<outcome>@<term>`。
  - 版 `code-3`。
  - 数え方（下の VALUE_SEMANTICS の文）。
  - 理由 `constant`、`constant-folded`、`no-instance`、`timing-control`。
- **シリーズの読み手。**
  - kirimasim-unr が受け付けるのは `code-1` と `code-2` だけで、`toggle` を選んだときちょうど `code-2` であることを求めます（`coverage.py`、`targets.py`）。また、カバレッジファイルとコードの行で知らないフィールドを拒みます。一方 P10 計画は、読み手は知らないフィールドを無視すると定めています。
  - したがって kirimasim-unr は、M4 のファイルを読む前に `code-3` と `expression` を加える必要があります。K1 のフィールドも、kirimasim-unr が更新するまでは読み込みを壊します。
  - kirimasim-regress には、まだ `kirimasim.coverage/1` の読み手がありません。2026-12-14 のその文書（`1ecc11f`）は、kirimasim が書くまでは式と FSM を未計測として示すアダプタを求めています。

## 6. 基準での P10 M2b

[P10 計画](p10-regression-outputs-plan.ja.md)は、M2b をまだ提案として挙げています。M2b は、スキーマの番号を上げずに同じファイルに機能カバレッジの種類を入れるもので、終了の確認は、二つの実行の併合が両方を含む一つの実行と等しいことです。この文書と README は、実際には起きなかった順序を述べています。

- P5.5 は M2a より前の 0.5.0 で出ました。すでに `definitions` が `functional-1` の `kirimasim.coverage/1` を書いています。中身はビン、未計測の項目、インスタンス、並行 cover 文の行です。`tools/merge_coverage.py` で併合します（ASSERTION_COVERAGE_SPEC の「The JSON format of coverage」「Merging functional coverage」「Cover statements in the file」）。
- `tests/cli/run_coverage_file_tests.py` は、カバーグループについて、二つの実行の併合が両方を含む一つの実行のファイルと等しいことを確かめます。`tests/cli/run_coverage_results_tests.py` は、ディレクティブの行が足し合わされることを確かめます。前者は [P5 の終了記録](p5-exit.ja.md)が挙げています。
- その後 M2a が、番号を上げずにこのファイルに `code` の節を加えました。計画とは逆の順序です。
- **違うところ。**
  - 即時の `cover` 文には行がありません。P5.5 の決定です。M2b の「アサーションの `cover` 文」はどちらとも言っていませんでした。
  - 計画は古い順序のままです。P10 計画の 5、21、29 行、P12 計画の 17、42、106、113、118 行、README の P10 の行です。
- 直した M2b は「直した P10 M2b」にあります。文書だけの変更です。

## 7. 基準での引き継ぎ文書

`5ddda733` 以降のコミットは四つで、引き継ぎと、試験を実行し直す道具です。A4 の状態は次の点を除いて成り立っています。

- **文書は、M3 がトグルのコストを測ったと述べています。** 基準の `docs/measurements`、BENCHMARKS、履歴にその記録はありません。PERFORMANCE の「P12 M3 toggle cost」は、M3 を完了とする前にそれを求めていますが、README は M1〜M3 を実装済みとしています。ほかの場所で行われたかは**未確認**です。
- **M2 の CVA6 の生成呼び出しの数は、基準を表していません**（3 節）。
- README と P10 計画は、まだ M2b を提案と呼んでいます（6 節）。

## 提案する規則

1. **式。** 規則の式は木です。
   - 内部の節点は `!`、`&&`、`||`、`->`、`<->` です。
   - 葉である**項**は、これらの演算子ではない最大のオペランドです。左から右に 0 から番号を振ります。
   - 括弧で囲んだ規則の部分式は、木の一部です。
   - 項は、規則の別の式を含むことがあり、それはそれで独立の点です。
   - 項が二つ以上の木だけが点です。
2. **どこで。** 実行時に評価されるすべての式です。入れ物を問いません。プロセス、サブルーチン、fork の枝、インタフェース、有効な generate ブロック、継続代入、ネット宣言の代入、ポート接続、変数の初期化子、`if`・`?:`・ループ・`case` 項目の条件、即時アサーションです。
   - エラボレーションのときだけ評価される式には行を作りません。パラメータ、generate の条件、範囲です。
   - 並行アサーション、シーケンス、プロパティ、カバーグループ、制約の式には行を作りません。これらはアサーションと機能カバレッジの結果に属します。
   - イベント制御と `wait` の条件の式は、理由 `timing-control` で未計測として示します。
   - パッケージとクラスのコードは、M1 と同じく `no-instance` です。
3. **数え方。** 根の評価のたびに、定数でない各項は次のアームのちょうど一つに加わります。

   | アーム | とき |
   | --- | --- |
   | `true` / `false` | 項が真 / 偽で、その値が結果を決めた |
   | `true-masked` / `false-masked` | 項が真 / 偽で、その値が結果を決めなかった |
   | `unknown` | 3.5 で項が不定（x か z） |
   | `skipped` | 言語がその項を評価しなかった（11.4.7） |

   「決めた」とは次の二つを満たすことです。
   - 結果が分かっている。
   - 項から根までの道にあるすべての演算子で、道の側のオペランドの真理値を変えると、その演算子の 3 値の結果が変わる。もう一方のオペランドは観測した状態のままとし、省略されたオペランドは不定とみなします。

   `unique`、`unique0`、`priority` の検査のためだけの評価は、分岐と同じく数えません。
4. **あるアーム。** 定数でないすべての項に、値の分かった四つのアームがあります。`unknown` は項の型が 4 値のときにあります。`skipped` は項が `&&`、`||`、`->` の右オペランドの中にあるときにあります。
5. **定数。** 定数かどうかは言語に従います。エラボレーション後の定数式（11.2.1）です。
   - 定数の項は、その値で判定に加わります。未計測の行を一つ、理由 `constant` で持ちます。
   - 根で定数の式は、未計測の行を一つ、理由 `constant-folded` で持ちます。
6. **名前。**
   - `source` は根の式の始まりです。マクロとインクルードされた文には M1 の規則を当てます。
   - 各アームは `<outcome>@<term>` です。例えば `true@0`、`skipped@2`。
   - 行は項の順、その中は表のアームの順に並べます。未計測の定数の項のアームは `<term>` です。式全体の行のアームは空です。
   - 序数は M1 に従い、種類、インスタンス、位置ごとに 0 からです。
7. **幅の広い項と実数の項。**
   - 項の真理値は 3.5 のものなので、幅の広い項も一つの真理値になり、ビットごとの行はありません。
   - 不定の値を持たない型の項には `unknown` アームがありません。2 値の整数型、実数、`chandle`、クラスのハンドルです。
8. **MC/DC ではない。** ファイルも仕様も、この回数を MC/DC と呼びません。項の決めたアームが両方 0 でないことのような目標は、読み手の側に置きます（P12 の決定 10）。

## カバレッジファイルに加わるもの

- `code.kinds` に `expression` が入りえます。`line`、`branch`、`toggle` の後です。
- **`code.definitions`：**

  | 選択 | 版 |
  | --- | --- |
  | `expression` を選んだ | `code-3` |
  | `expression` なしで `toggle` を選んだ | `code-2` |
  | それ以外 | `code-1` |

  `code-3` は四つの種類すべてを定義します。
- `expression` のないファイルは基準とバイト単位で同じままで、併合の規則（版と点の情報が同じであること）も変わりません。
- 行は既存の形 `kind`、`instance`、`source`、`ordinal`、`arm`、`count` または `reason` のままなので、フィールドは加わりません。
- **読み手にとって。**
  - スキーマ番号 `kirimasim.coverage/1` と機能カバレッジの節は変わりません。
  - `code-1` と `code-2` を知っている読み手が知らない版に出会うのは、`expression` を選んだときだけです。
  - kirimasim-unr は、そのようなファイルを読む前に `code-3` とアームの形を知る必要があります。これは kirimasim-unr 側の作業で、この提案は報告するだけです。
  - 次のリリースが M4 より前に行、分岐、トグルを含めても（引き継ぎの問い 2）、`code-1` と `code-2` は変わらないので、すでに書かれた読み手は動き続けます。

## 実装の概要

作業の大きさを示すためのものです。仕様の文は後に続きます。

- **`front`** は式の表と、評価ごとのプローブを作ります。
  - **表**は、`codeToggles` の後に置く SIR のリスト `codeExpressions` です。各式について、項の上の後置記法による形、項のフラグ（定数、4 値、省略されうる）、`codePoints` での最初の行の番号を持ちます。
  - **プローブ**は、元の評価の位置に置く `code.expr` 命令です。オペランドは式の番号と、各項の真理値です。
  - 分岐で省略された項は、合流点のブロック引数を通じて定数として届きます。カーネルはそれを無視します。
- **`valsem`** が分類の参照実装を持ちます。**`kernel`** は同じ規則を速い形で当て、試験で両者を照合します。**`vm`** と **`codegen`** は値を渡すだけです。
- **実行時サービス。** 生成コードはサービス 23 の版 2 を使います。サービス 10 と同じく、版 1 の先頭部分の後に `expr` を加えます。項の値は 1 項 2 ビットで詰めます。
- **`--tier-check`** は、順序どおりの式の番号と項の状態を比べます。
- **式が無効のとき**は何も出力せず、SIR の正準バイトと PerfCount は変わりません。

## 試験

生成器 `tools/gen_expression_coverage_matrix.py` が行列を作ります。期待する回数は、生成器の中にある規則の小さなモデルから求めます。このモデルは `valsem` とは独立で、単体試験が両者を照合します。行列は次を含みます。

- **演算子と形：**
  - `&&`、`||`、`->`、`<->` で作る 2 項と 3 項のすべての木。各節点と各項に `!` がある場合とない場合。
  - 4 項と 14 項の連鎖。
  - `&&` と `||` の混在。
  - 二度書かれたオペランド。
  - 項の中と `?:` のアームの中に入れ子になった式。
- **項の値：** 2 項と 3 項について 0、1、x、z のすべての組み合わせ。x と z が各演算子の両側に届くようにします。
- **幅と型：**
  - 1、2、63、64、65、129 ビット。ビットに 1 と x が混ざった幅の広い項を含みます。
  - `bit` と `logic`、符号付きと符号なし、パックド構造体、`real`、クラスのハンドル。
- **短絡評価：**
  - 副作用のある右の項（呼ばれた回数を数える関数）。その関数が動かず、`skipped` に数えられることを示します。
  - 副作用のない項で同じ木。下げの処理が値を計算しても、同じ回数になることを示します。
  - 不定の左オペランド。右も評価されます。
- **入れ物：**
  - `always_comb`、`always_ff`、`initial`、関数、タスク、fork の枝、インタフェース、有効な generate と無効な generate。
  - パラメータの異なる二つのインスタンス、パッケージの関数とクラスのメソッド（`no-instance`）。
  - 継続代入、ネット宣言の代入、ポート接続、変数の初期化子。
  - ループの条件、`case` 項目、`?:` の条件、即時アサーションと遅延アサーション、`unique if`。
  - イベント制御と `wait`（`timing-control`）、並行アサーション、カバーグループ、制約（行なし）。
- **定数：** パラメータの項（`constant`）と、根で定数の式（`constant-folded`）。
- **段：**
  - VM、`--tier=native`、`--tier-check`。アイランドの有効と無効の両方で。
  - 論理演算子を含む継続代入からなる融合した領域。
  - ソースからと、保存した SIR から。
  - `--sim-threads=2`。
  - 両方の状態モード。
  - 各スケジュールの中ではファイルがバイト単位で同じです。スケジュール間の違いは、TEST_SUITE の「P12 M2 tier comparisons」が求めるとおりに説明します。
- **併合：** 二つの実行を併合したものが両方を含む一つの実行と等しいこと、飽和が保たれること。
- **ミュータント：** 決めたアームとマスクされたアームを入れ替える、省略された項を偽と報告する、省略された副作用を実行する、項の番号を振り直す、段の検査を二度数える、融合したメンバーからプローブを落とす。

M2 の比較は、`line,branch,expression` で 98 条件について、Ibex と CVA6 の合成ビューを含めて実行し直します。

## 提案する仕様の文

提案する文言は、仕様の正本の言語である英語のまま示します。

### ASSERTION_COVERAGE_SPEC：「Toggle points (P12 M3)」の後に新しい節

> ### Expression points (P12 M4)
>
> Use `code-3` for `definitions` when `expression` is selected; otherwise keep `code-2` or `code-1` as above. Keep the envelope, identity, ordering, merge and saturation rules of "Code points in the coverage file".
>
> An expression of this kind is a tree of the operators `!`, `&&`, `||`, `->` and `<->` with at least two terms. A term is a largest operand that is not one of these operators, numbered from zero left to right. A term may contain further expressions, which are points of their own. Make points for every expression evaluated at run time in the containers of "Code points in the coverage file" and in continuous assignments, net declaration assignments, port connections, variable initializers, loop conditions and `case` items. Elaboration-time expressions, concurrent assertions, sequences, properties, covergroups and constraints have no rows. List expressions of event controls and `wait` with reason `timing-control`.
>
> Use the start of the root expression as `source`. For each term that is not constant emit, in this order, `true@<i>`, `false@<i>`, `true-masked@<i>`, `false-masked@<i>`, then `unknown@<i>` for a four-state term and `skipped@<i>` for a term in the right operand of `&&`, `||` or `->`. At each evaluation add one to exactly one arm of each such term, by the rule of VALUE_SEMANTICS "Expression coverage". An evaluation made only to check `unique`, `unique0` or `priority` does not count. A term that is a constant expression after elaboration has one unmeasured row with arm `<i>` and reason `constant`. An expression that is constant at the root has one unmeasured row with an empty arm and reason `constant-folded`. A non-instance body uses `no-instance` once per expression. These counts are not MC/DC.

### VALUE_SEMANTICS：「Toggle coverage (P12 M3)」の後に新しい節

> ## Expression coverage (P12 M4)
>
> Give each term of an evaluated expression one state: true, false or unknown by 3.5 when the language evaluated it, or skipped when the short-circuit rule of 3.5 left it unevaluated. Derive skipped from the values of the terms to its left, never from what a tier computed. A term with a known state decides the evaluation when the result is known and, at every operator on the path from the term to the root, changing the truth of the operand on that path, with the other operand in its observed state and a skipped operand taken as unknown, changes that operator's three-valued result. A known term that decides counts `true` or `false`; one that does not counts `true-masked` or `false-masked`; otherwise it counts `unknown` or `skipped`. For `a && b`: a false `a` decides and `b` is skipped; a true `a` decides only with a true `b`; an unknown `a` with a false `b` leaves `b` deciding. The reference operation belongs to `valsem`.

### SIR_SPEC：「Toggle bindings in format 1 (P12 M3)」の後に新しい節

> ### Expression instrumentation in format 1 (P12 M4)
>
> When `expression` is selected, append it last in `codeKinds`. Append the optional Design list `codeExpressions` after `codeToggles`; omit it when empty. Each record gives the expression's shape in postfix over its terms, one flag set per term (constant, four-state, may be skipped) and `first`, the index of its first row in `codePoints`. Append `CodeExpr` (`code.expr`): its first operand is a known unsigned two-state 32-bit constant indexing `codeExpressions`, followed by one one-bit integral truth value per term. A term that the program did not evaluate receives any constant. The instruction counts at the original evaluation point, has no result, consumes no time and yields no event. Verify shapes, flags, row ranges, arm texts, operand count and types. Keep probes as observable effects. Preserve all prior canonical bytes without expressions.

### RUNTIME_ABI：サービス 23 の版 1 の後

> #### Expression coverage (P12 M4, service 23, version 2)
>
> Version 2 appends `kirima_status (*expr)(kirima_context*, uint32_t expression, const uint64_t* states)` to the version 1 prefix. `states` packs two bits per term from the least significant end: 0 false, 1 true, 2 unknown; the value for a term that was not evaluated is ignored. The kernel classifies and increments with saturation, and returns `KIRIMA_DONE`, or `KIRIMA_ERROR` without a count for an invalid index. Require version 2 only in modules emitting `code.expr`. A check replay adds only to its isolated record.

### CODEGEN_SPEC：「Toggle observation (P12 M3)」の後に新しい節

> ## Expression coverage (P12 M4)
>
> Execute each `code.expr` once at its original position in the VM, islands, generated bodies and fused regions, with the term values the program computed. A probe alone does not exclude a body from generation or fusion. Turning a logical operation into a bitwise one stays allowed; the kernel derives skipped terms by the language rule. Fall back before any effect; never replay a prefix. With `--tier-check` compare the ordered expression indices and term states. When disabled, emit nothing.

### CLI 2.10

> Retitle to "Code coverage (P12 M1–M4, P10 M2a)". The kinds are `line`, `branch`, `toggle` and `expression`. With `--tier-check` also compare expression probes in order, number and term states.

### TEST_SUITE：「P12 M3 toggle matrix」の後に新しい節

> ### P12 M4 expression matrix
>
> Generate the matrix of operators and shapes, term values 0, 1, x and z, widths 1, 2, 63, 64, 65 and 129, two-state, real and handle terms, short-circuit evaluation with and without side effects, the containers and exclusions of ASSERTION_COVERAGE_SPEC "Expression points", constants and instances. Derive expected counts from a model in the generator and cross-check the model with `valsem`. Compare source and saved SIR, every tier of "P12 M2 tier comparisons" under each fixed schedule, a fused region and `--sim-threads=2`, in both state modes. Include merging, saturation and mutants that exchange decided and masked arms, report skipped as false, run a skipped side effect or count tier checking twice.

### PERFORMANCE：「P12 M3 toggle cost」の後に新しい節

> ### P12 M4 expression cost
>
> Before the kind is declared complete, use the P12 measurements with `line,branch` against `line,branch,expression`, and with `expression` alone against off, for Ibex/CoreMark and the CVA6 synthesis view in both state modes. Measure a fresh baseline at the same revision. Record points and unmeasured rows by reason, output bytes, expression evaluations, generated calls, VM entries, fused members and fallbacks. Track the ratio of medians with and without expressions for each CPU and state mode, together with the generated calls with and without. No new performance gate is set; a human decides any budget.

### 承認されたときの文書の更新

- P12 計画を更新します。
  - M4 の行。
  - 40 章についての「未確認」（1 節で答えました）。
  - 機能カバレッジの行と順序の文（6 節）。
- P10 計画と README を「直した P10 M2b」のとおりに更新します。
- CHANGELOG の行は実装と一緒に加えます。

## 測定

手順は M2 のものです。

- ネイティブ、温まったキャッシュ、保存した SIR、最初の 8,192 サイクル。
- 準備の実行を一度、その後に交互の対を五つ行い、中央値を取ります。
- 負荷の上限は 9、両方の状態モードで、一つのリビジョンで行います。

| モード | 選択 |
| --- | --- |
| off | なし |
| B | `line,branch` |
| C | `line,branch,expression` |
| X | `expression` |

**記録するもの：** 上の PERFORMANCE の文にある数です。4 節の代わりの指標は、実際の評価回数から計算し直します。

**追う数：** CPU と状態モードごとの中央値の比 C/B と X/off。あわせて、C と B での生成呼び出しの数。二つ目の数は、プローブのせいで設計が生成や融合を失っていないかを示します。

## 直した P10 M2b

- **P10 計画の M2b の行を次に置き換えます：**

  > | M2b | The functional kinds in the same file: covergroups and the concurrent `cover` statements of assertions, without raising the schema number (added 2026-11-30) | **Delivered by P5.5 in 0.5.0, before M2a.** ASSERTION_COVERAGE_SPEC "The JSON format of coverage", "Merging functional coverage" and "Cover statements in the file"; `tools/merge_coverage.py`; `tests/cli/run_coverage_file_tests.py` (merging two runs equals one run that covers both) and `tests/cli/run_coverage_results_tests.py` (directive rows add). Immediate `cover` statements have no rows (P5.5 decision) |

- **状態の行：** 「M1、M2a、M2b は main に実装済み（M2b は P5.5 とともに）。M3 は提案のまま。」
- **README の P10 の行：** 「M2b は P5.5 とともに入った。」
- **P12 計画：**
  - 機能カバレッジの行と決定 9 を、実際に起きた順序に直します。機能カバレッジが先で、コードの種類は M2a が加えました。

## 保守者への問い

**2026-12-14 の回答：** 1 は (a)、6 つの区分を持つ規則 A を評価ごとに数える。2 は (a)、実行時に評価されるすべての式で、継続代入、ネット宣言の代入、ポート接続を含む。3 は (a)、直した M2b を文書として今承認し（P10 と P12 の計画と README に反映）、K1 は M4 のコードより前に入る小さな別の提案にする。

1. **式の規則。**
   - (a) 規則 A と六つのアームで、評価のたびに数える。**推奨。**
   - (b) R1、項の値だけ。アームは四つで、「決めた」という考えはない。
   - (c) R3、式ごとの短絡評価の行。
   - (d) 規則 B、ビット演算子も含める。

   根拠は 1 節です。(a) は、足し合わせられる回数で計画の表と U4b に応えます。真理値と省略について言語の意味を保ちます。CVA6 で必要な行は規則 B の約 7 分の 1 です。
2. **式の点を置く場所。**
   - (a) 実行時に評価されるすべての式。継続代入、ネット宣言の代入、ポート接続を含みます。**推奨。**
   - (b) 行と分岐と同じく、手続きコードだけ。

   (a) なら入れ物で意味が変わりません。`assign` の中の `a && b` と `always_comb` の中の `a && b` が同じように計測されます。(a) は CVA6 で、複数項の式 805 個のうち (b) が取りこぼす 238 個（上の 197 + 40 + 1）を含みます。(b) は 8,192 サイクルでの CVA6 の評価の 63% を除きますが（4 節）、それらの式は `continuous` として未計測に示すことになります。
3. **K1 と M2b との順序。**
   - (a) 直した M2b を文書として今承認する。K1 は独立の小さな提案として、M4 のコードより前に入れ、読み手の更新を一度で済ませる。**推奨。**
   - (b) K1 を M4 に含める。
   - (c) M2b をそのままにする。

   引き継ぎの問い 3 への答えです。

## 今は提案しないもの

- 規則 B（ビット演算子）。後で別の種類かアームの組として、それだけで測ります。
- MC/DC の対や、目標や割合をシミュレータの中に置くこと。
- ファイルの中の項の位置。同一性を変えない任意のフィールドとして、後から加えられます。
- 継続代入の中の `?:` の分岐の行。基準では、行も専用の未計測の行もありません。代入の行の行 `continuous` が代わりになっているだけです。
- アサーション、カバーグループ、制約の式と、タイムスロットの終わりでのサンプリング。
- M5（FSM）と M6（実行中のアクセス。40 章に式の種類はありません）。

## 未確認

- 一度だけ現れる項について、演算子が `!`、`&&`、`||`、`->` だけのとき、決めたアームが両方 0 でないことが masking MC/DC に当たること。論じてはいますが、DOT/FAA/AR-01/18 自身の定義とは照合していません。
- 時間とメモリのコスト。
  - 数は回数と、プローブ 1 回が M2 のヒット 1 回と同じコストとみなした換算です。
  - ホストの負荷が 6〜9 だったため、時間は測っていません。
  - 実行は 2 値モードだけです。
- オペランドの多いプローブが、生成と融合の対象であり続けるか。
- 基準の CVA6 が、M2 の 36,251,061 回に対して 753,172,677 回の生成呼び出しを行う理由（おそらく P15 の作業）。
- slang が定数とする Ibex の条件 152 個のうち、分岐の種類が 65 個だけを畳み込む理由。
- イベント制御、`wait`、`&&&`、アサーション、カバーグループ、制約の中にある式の数。調査のスクリプトは数えていません。
- `front` が `unique if` の検査をどう下げるか。「検査のためだけ」がどこに当たるかはこれで決まります。
- 結びつけられなかった CVA6 の手続きの 24 箇所の評価回数。
- 引き継ぎが挙げる M3 のトグルのコストの記録（7 節）。
- kirimasim-unr と kirimasim-regress のほかに、カバレッジファイルを読むもの。
- 4 節のバイト数の見積もり。
