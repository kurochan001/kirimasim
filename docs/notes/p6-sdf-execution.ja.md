# P6 の M6：SDF のバックアノテーションが動く

[English](p6-sdf-execution.md) · 英語版が正本です。この日本語版はその後に従い、両者が食い違うときは英語版が優先します。

日付：2026-12-06。この記録は、[承認済みの提案](p6-sdf-proposal.ja.md)（[P6 のタイミング計画](p6-timing-plan.ja.md)の M6）の実装を、段階ごと（提案の 14 節）に記すものです。段階 1 が終わりました。段階 2〜5 は、入るたびにここへ書き足します。

## 動くもの

| 段階 | コミット | 動くもの |
| --- | --- | --- |
| 1. 読み取り器とモジュール経路 | `fca67a2f` とこの記録のコミット | `$sdf_annotate` をすべての引数とともに、両方の層で動かします。IEEE 1497-2001 附属書 A の構文全体を読み、ファイル自体についての規則を、何かを注釈する前に検査します。セルは `INSTANCE` の経路、`*`、範囲で見つけます。`ABSOLUTE` と `INCREMENT` の中の `IOPATH`・`COND`・`CONDELSE`・`PATHPULSE`・`PATHPULSEPERCENT` が、モジュール経路の遅延とパルス限界を行ごとに注釈します。値は `mtm_spec`・`scale_factors`・`scale_type` で選んで倍率を掛け、セルのモジュールの精度に丸めます。警告とログファイルは SYSTEM_TASKS.md の 16 節に従います |

- **その段階まではエラーのままのもの：** 見つけたセルに `TIMINGCHECK`（段階 2）、`DEVICE`（段階 3）、`PORT`・`INTERCONNECT`・`NETDELAY`（段階 4）があると、その項目の位置で実行時エラー `unsupported: SDF <キーワード> (not implemented yet)` となり、何も注釈しません。ファイル全体はそれでも読んで検査します。
- **ネイティブ層：** システムタスクを呼ぶプロセスは層 1 に残る（`analysis`）ので、呼び出しはどちらの層でも VM で動きます。呼び出しは共有するカーネルの経路に書き込み、生成コードはそれを使います。

## 規則の置き場所

- **読み取り器：** `kernel::sdf::read`（`src/kernel/sdf_reader.cpp`）。ファイルを読むただ 1 つの場所です。ファイルのモデル（`kirimasim/kernel/sdf.h`）か、行と列を持つ最初のエラーを返します。
- **注釈器：** `kernel::sdf::annotate`（`src/kernel/sdf_annotate.cpp`）。まずすべてのセルを見つけ、まだ対応しないものを検査し、それから各項目をファイルの順に適用します。`Annotator::rowsFor` がポート・ビット・エッジ・条件で行を選び（6 節）、`Annotator::conditionMatches` が条件の木を比べ（9 節）、`Annotator::delays` と `Annotator::pulses` が新しい遅延と限界を作り（5 節）、`Scheduler::writeModulePathDelays` がそれを書き込みます（エラー限界が棄却限界を下回る書き込みは拒みます）。`kernel::sdf::readOptions` が `mtm_spec`・`scale_factors`・`scale_type` を読みます（2 節）。
- **12 の遷移：** `kernel::spreadTransitions`（`kirimasim/kernel/module_path.h`）。宣言と `vpi_put_delays` が与える遅延（M7）と共有し、空の値も受け取るようになりました。
- **割合のまま保つ限界：** `Scheduler::pulseLimitsOf` が限界ごとに種類を返すので、刻みの棄却限界と割合のエラー限界（またはその逆）が並べます。`Scheduler::modulePathLimits` が注釈器のためにそれを読み戻します。
- **設計のモデル：** フロントエンドが、経路の宣言ごとに、端子の名前と宣言上の添字、条件の木を書きます（`src/front/lower_module_path.cpp` の `Lowerer::writtenTerminal` と `Lowerer::conditionTree`。SIR のレコード `conditionNode` と、`pathDeclaration`・`modulePath`・`timingCheck` の新しい欄。SIR_SPEC.md）。これらは設計が `$sdf_annotate` を呼ぶときだけ残すので、ほかの設計の SIR は変わりません。VM は注釈器のモデルをそこから一度だけ作ります（`src/vm/sdf_interpreter.inc` の `sdfDesign`）。
- **呼び出し：** フロントエンドが範囲を検査し、`--mintypmax`・`--pulse-reject`・`--pulse-error` をオペランドとして渡します（`src/front/lower_system.cpp`）。`verifySyscall` がそれを検査し、VM の `sdfAnnotate` がファイルを読み、報告し、ログを書きます。

## 段階 1 で決めた読み方

提案が開いたままにしていたものです。どれも提案の規則から導いたもので、規則は変えていません。

- **12 未満の値の `INCREMENT`：** 増分をまず表 32-4 で 12 に広げます（x 遷移の増分はその 2 つの最小か最大になります）。それから各遷移の遅延に足します。空の値が与える遷移には増分がありません。
- **遅延だけの値**は、限界を新しい遅延に対する `--pulse-reject` と `--pulse-error` の割合にし、刻みとして保ちます（M2 が割合を丸めるのと同じく切り上げます）。**空の限界**は今の限界をそのまま保ち、割合は割合のままです。そのため `PATHPULSEPERCENT` の後の `((8) () ())` は、新しい遅延に従う限界を保ちます。
- **x 遷移の限界**は、遅延と同じく、その 2 つの遷移の限界の最小か最大です。2 つのどちらかが限界を保つなら、x 遷移も保ちます。
- **限界の `INCREMENT`** は、その項目より前の遅延での刻みの今の限界に足します。
- **`PATHPULSEPERCENT`** は `mtm_spec` で選び、割合は時間ではないので倍率を掛けず、整数の割合に丸めます（0 から遠い側へ）。
- **種類の混ざった限界：** 刻みの棄却限界と割合のエラー限界は、新しい遅延での刻みとして比べます。
- **セルより下のインスタンスを通したポート**（1497 の A.1.3）：2 つのポートは同じインスタンスを名指さなければなりません。そうでないとき、またはそのインスタンスがないときは、その項目に警告を出します。
- **大きすぎる値：** 2^64 刻み以上の遅延や限界には警告を出し、その項目は注釈しません。

## 試験

`cli/sdf` が `tools/gen_sdf_matrix.py` を `--tier=vm` と `--tier=native` で動かします。114 件、228 回の実行です。各件は設計と SDF ファイルと呼び出しで、実行器は終了コード、標準出力、警告、ログファイルを比べます。ログの行と警告の期待値は `tools/sdf_reference.py` から来ます。提案の 2〜10 節と表 32-4 から書いた素朴な参照注釈器で、正確な分数で計算し、項目を文字列ではなくデータとして受け取り、カーネルとコードを共有しません。

- **値：** 1・2・3・4・6・7・12 個の値。空の値。小数と丸め。delval の 1・2・3 個の値と空の限界。負の結果。単独の `INCREMENT` と `ABSOLUTE` の後の `INCREMENT`。新しい遅延をまたいで保つ割合。`--pulse-reject` と `--pulse-error`。棄却限界を下回るエラー限界。
- **要素：** 各種の `mtm_spec`、`--mintypmax` を伴う `TOOL_CONTROL`、`scale_factors` × すべての `scale_type` × 2 つの要素、10 ns から 1 ps までの `TIMESCALE`、最上位より粗い精度のセル。
- **照合：** M1 のすべての経路の形（parallel、full、ベクトルのビットと部分、宣言の中の選択、`posedge` と `negedge` の経路、`ifnone` と並ぶ条件）に対して、ポート全体・ビット・部分・エッジ、同じ式・書き方の違う式・等価な式・別の式・演算子の違う式の `COND`、定数を表す `b0`、`CONDELSE`。`RETAIN`、`LABEL`、ポートあり・なしの `PATHPULSE` と `PATHPULSEPERCENT`。
- **範囲：** `INSTANCE` の経路、generate の要素、より深いインスタンス、範囲の引数、範囲そのもの、最上位からと範囲からの `*`、ないインスタンス、区切り `/`、セルより下のインスタンスを通して名指すポート。
- **エラー：** 各引数、ないファイル、構文エラー、符号、単独の数と三つ組の混在、100 を超える割合、違うセル型、段階 2 より前のタイミング検査。
- **実行：** 1 ns に注釈し、その後の波形を遅らせて濾す 4 件。期待される出力は、注釈を書き込みとして扱った `tools/module_path_reference.py` から来ます。

単体試験：`tests/unit/sdf_reader_test.cpp` に読み取り器の試験が 11 個あります（ヘッダとその規則、注釈、エスケープ、すべての種類の項目、値とその規則、A.1.10 の優先順位に従う条件、ラベルとタイミング環境）。

fuzz：`kirimasim_fuzz_sdf`（`tests/fuzz/fuzz_sdf.cpp`）は各入力を読み、本物のカーネルの行を持つ小さな設計に対して注釈します。試験 `fuzz_sdf_matrix` は行列の SDF ファイルをそれに通し、続いて固定した種から 5 万個の変異した入力を通します。手元で 3 分間（191 万入力）動かして、何も見つかりませんでした。

`tools/mutants.py` に読み取り器と注釈器の誤りを 22 個加え、どれも加えたときに捕まることを確かめました。既存の誤り 8 個は、段階 1 が変えたコード（限界がそれぞれ種類を持つこと、12 の遷移を 1 つのテンプレートで広げること）に合わせて置き場所を移しました。

## ほかのシミュレータとの照合

Icarus 13.0（`-gspecify`。2026-12-06）で、条件付きの経路と `ifnone` の経路を持つセルについて：

- 条件のない `IOPATH`：kirimasim と同じで、両方の経路を注釈します。
- `COND` と `CONDELSE`：Icarus は警告なしに遅延を変えません。kirimasim は 6 節のとおり、合う経路を注釈します。
- `PATHPULSE`、`PATHPULSEPERCENT`、`IOPATH` の値の中の限界：Icarus は自分の限界を保ちます（最後のものには限界を無視するという警告を出します）。kirimasim は注釈した限界でパルスを濾します。
- 時刻 0 の後の最初の変化の時刻は違うことがあります。時刻 0 での呼び出しとセルの最初の評価の順は決まっていないからです（4.7）。

## まだのもの

- タイミング検査（段階 2）、`DEVICE` とゲートの遅延（段階 3）、負荷点（段階 4）、複数の源を持つ `INTERCONNECT`、セルライブラリでの Icarus との比較、M6 の終わり（段階 5）。
- sg13g2 のための公開フローの SDF（M8）。
