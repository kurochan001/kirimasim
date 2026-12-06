# P5.5 の提案：機能カバレッジの残り

[English](p5-coverage-proposal.md) · 英語版が正で、この日本語版はその後に続きます。両者が異なるときは英語版に従います。

日付：2026-12-05。基準：ASSERTION_COVERAGE_SPEC（「カバレッジのモデル」と「カバレッジの JSON の形式」）の covergroup の部分を持つ `main`。状態：**2026-12-05 に承認**。P5 のおすすめの選択肢についての保守者の継続的な承認（2026-12-03、Claude Code に対して 2026-12-04 に更新）のもとで、仕様がスライスごとに取り込んだ：スライス 1〜4 は ASSERTION_COVERAGE_SPEC の `ed66eeef`、`e0e5d9dd`、`d51df27d`、`c586d3b5`。Claude Code が書いたもので、下の各決定は、保守者が別に言わない限りおすすめのとおりとした。

## なぜ

P5.5 は、カバレッジの行列が両方の層で通り、まとめ方の規則を試し、測定を記録したときに終わる（[計画](p5-plan.ja.md#p5-5)）。今は、モジュール、インタフェース、クラスの covergroup が動き、整数の coverpoint の明示の値と範囲の bin、bin の配列、ワイルドカードの bin、自動の bin、`ignore_bins` と `illegal_bins`、2 つの coverpoint の cross とその自動の bin、`sample()`（その形式引数を含む）か静的な 1 ビット信号のガードのない 1 つのエッジでのサンプリング、インスタンスとまとめた型の問い合わせ、カバレッジのファイルとそのまとめ方がある。front は 19 章の残りをその場所で診断する：`default` の bin、`with` や `iff` を持つ bin、集合の式、遷移の bin、ほかの数の cross とその明示の bin、コンストラクタの引数、covergroup の継承、ほとんどのオプション、ほかのサンプリングのイベント、point と cross の `start` と `stop` のメソッド、`set_inst_name`、カバレッジのシステム関数。

## この提案が扱うもの

計画の作業 1〜4 を 4 つの部分で扱う。各部分は自分の行列と記録を持つ：

1. **部分 1、bin（19.4、19.5）。**
   - `default` の bin。その point のほかの bin が取らない値を数え、カバレッジには入らない（19.5.1）。
   - 値が定数である `with` 節と集合の式を持つ bin（19.5.1.1、19.5.1.2）、`iff` を持つ bin。
   - 遷移の bin（19.5.2）：`=>` でつないだ項目の列、値か範囲の項目、繰り返し `[*n]`、`[*m:n]`、`[->m:n]`、`[=m:n]`、遷移の bin の配列、`default sequence`、遷移の `ignore_bins` と `illegal_bins`。遷移は `stop()` と実行の始まりをまたがない。
   - x や z を持つ bin の値。`===` で照らし合わせる（19.5.4）。
2. **部分 2、cross（19.6）。**
   - 任意の数の coverpoint の cross と、暗黙の coverpoint を宣言する変数の cross。
   - 選択の式を持つ明示の cross の bin：`binsof(point)`、`binsof(point.bin)`、`intersect`、`!`、`&&`、`||`、`with`、cross の集合の式（19.6.1.4）。
   - cross の `ignore_bins` と `illegal_bins`（19.6.2、19.6.3）と、残る自動の cross の bin。
3. **部分 3、サンプリング、メソッド、オプション（19.3、19.7、19.8）。**
   - イベントの制御が取る任意のイベントの式（式のエッジ、`iff`、`or`、名前付きのイベント）のサンプリングのイベント。入力はスコープかレシーバの任意の式で、イベントが起きたときに読む。
   - covergroup のコンストラクタの引数（input と `ref`）で、bin、オプション、ガード、サンプリングのイベントが読むもの（19.3）と、構築時に変数を読む集合の式と `with` 節。
   - coverpoint と cross の `start` と `stop`、`set_inst_name`。
   - 19.7 と 19.7.1 のオプションと型のオプション：`goal`、`comment`、`name`、`per_instance`、`cross_num_print_missing`、`detect_overlap`（重なる bin の組ごとに警告）、`cross_retain_auto_bins`、`strobe`。報告の形だけを決めるオプションはカバレッジのファイルに残す。
4. **部分 4、結果（19.9、19.11、P10 M2b）。**
   - すべての covergroup の型の全体のカバレッジを返す `$get_coverage`。
   - `--coverage` が名付けないときにカバレッジのファイルを名付ける `$set_coverage_db_name`（`--coverage` が優先）。
   - P5.4 の `cover property` と `cover sequence` の指示を、種類 `cover-property` と `cover-sequence` として試行と一致の数とともにカバレッジのファイルに入れ、回数を足してまとめる。

**P5 の外（完了の記録に書く）：** real の coverpoint と許容の範囲（19.5、`type_option.real_interval`）、`type_option.strobe = 1` と `type_option.distribute_first = 1`（19.7.1）、構築時にコンストラクタの引数でない変数を読む bin、`with` 節、集合の式、定数でない実引数を bin が読むコンストラクタの引数とサンプリングのイベントが読むもの（2026-12-05 改訂）、サンプリングのイベントのブロックのイベント `@@(begin ...)` と `@@(end ...)`、`$load_coverage_db`、基底クラスの covergroup を拡張する埋め込みの covergroup（19.4.1。オブジェクトのクラスで選ぶ構築と、2 つの名前の後ろの 1 つのインスタンスが要る）、64 ビットより広い coverpoint の `default` の bin と遷移の bin。計画の設計（UVM、kirimasim-uvm-tests、CVA6）はどれも使わない。

## エンジン

各 covergroup のインスタンスは、point ごとに値の bin と遷移の bin の状態を持つ。`default` の bin と遷移の bin は、どちらのサンプリングの仕方でも kernel がサンプルの値と照らし合わせ、ほかの bin は今の一致のビットを保つ。遷移の bin は項目の列で、各項目は値の集合と繰り返しを持つ。kernel はインスタンスと bin ごとに、それまでのサンプルの値が達した位置の集合を持ち、サンプルごとに進める。位置の集合は、項目とその繰り返しの数の上のビットの集合なので、サンプルあたりの費用は生きている位置の数となる。cross の bin は、その point の bin の上の述語で、それが成り立つ point の bin の組の集合として展開時に一度求める。cross のサンプリングは今と同じ引き当てになる。`with` を持つ選択の式は、19.6.1.2 の定義どおり、展開時に bin の値の上で評価する。

## SIR

covergroup のレコードは形を保ち（SIR_SPEC「形式 1 の機能カバレッジ記録」）、遷移の bin（項目、範囲、繰り返し）、`default` の bin、point の bin の組としての cross の bin のレコードを足す。コンストラクタの引数は構築のオペランドとし、それに依る bin は構築時に並べる。フォーマット 1 はスキーマ番号を保つ。新しい欄は省略できるので、`main` の保存した SIR はそのまま読める。

## 試験とオラクル

- **オラクル。** 各生成器の中の 19 章のモデルで、規格の本文から書く：宣言が定める bin（19.5.1〜19.5.7、19.6.1）、サンプルの列が与える当たり、19.11 のカバレッジ。front や kernel とコードを共有しない。
- **行列。** 部分 1：bin の形 × 値の型 × サンプリング（`sample()`、イベント）× ガード。部分 2：数 × 選択の式 × 除外。部分 3：イベントの形 × メソッド × オプション。部分 4：システム関数とファイル。各セルは、ファイルの数、問い合わせ、報告をモデルと照らし合わせ、両方の層で、ソースからと保存した SIR から行う。
- **まとめ方の規則。** 新しい種類と P5.4 の種類を持つファイルで tools/merge_coverage.py を試す。
- **対応しない形** は位置付きの診断を保ち、`tests/cli/` で確かめる。
- 各規則の**変異体**。

## 測定

各種類の covergroup を毎クロックでサンプルする設計で、カバレッジを切ったときと入れたときの CPU 秒あたりのサンプル数と常駐メモリ。普通の RTL に対する、使われていない covergroup の費用。

## 改める仕様

ASSERTION_COVERAGE_SPEC（「カバレッジのモデル」と「カバレッジの JSON の形式」）、SIR_SPEC（covergroup のレコード）、SYSTEM_TASKS（カバレッジのシステム関数）、CLI.md（`--coverage` と `$set_coverage_db_name`）、UNSPECIFIED_BEHAVIOR（19 章が選択を残すところの新しい項目：`detect_overlap` の警告の順、`stop()` をまたぐ遷移）、CHANGELOG とリファレンスマニュアル。

## 決定

1. **部分とその順：1、2、3、4（おすすめ）。** bin と cross はテストベンチが最もよく書くもので、サンプリングとオプションがそれに続き、部分 4 で P10 M2b のファイルを閉じる。
2. **遷移の bin は、インスタンスごとの位置の集合で kernel に置く（おすすめ）。** P5.4 のエンジンは使わない。遷移の bin は 1 つのインスタンスのサンプルの上の値の集合の列で、自分のクロックも空虚さも持たない。
3. **cross の bin は展開時に並べる（おすすめ）。** point の bin の組の集合として並べるので、cross のサンプリングの費用は今と同じになる。
4. **P5 の外：real の coverpoint、ブロックのイベント、`$load_coverage_db`、covergroup の継承、64 ビットより広い point の `default` の bin と遷移の bin（おすすめ）。** P6 での場所とともに完了の記録に書く。
5. **`$set_coverage_db_name` は `--coverage` が名付けないときだけファイルを名付ける（おすすめ）。** コマンドラインが常に結果の行き先を決めるようにする。
