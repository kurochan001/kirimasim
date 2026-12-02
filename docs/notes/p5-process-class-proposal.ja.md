# P5.1 提案：process クラス

[English](p5-process-class-proposal.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

日付：2026-12-02。基準 `24e6c8b6`。状態：**2026-12-02 に承認**。その日の保守者の一括承認（「おまかせ」）により、下の推奨どおりに承認しました。P5.1 の仕組み「`process` クラス：`self`、`status`、`kill`、`await`、`suspend`、`resume`」（[P5 計画](p5-plan.ja.md#p5-1)）の最初の部分です。「仕様の変更」に書いたとおり SIR_SPEC、SCHEDULER_SPEC 10.6、UNSPECIFIED_BEHAVIOR を改訂します。

## なぜ

連想配列と構造体の作業の後、kirimasim-uvm-tests の代表の組の 31 件は 145 の未対応の場所に届き、そのうち 119 が `std::process` の使用です（UVM の報告メッセージ、フェーズ、objection、シーケンス、トランザクションのデータベース）。UVM は `process::self()`（42 か所）、`get_randstate` と `set_randstate`（37）、`kill`（17）、`srandom`（5）、`status`（5）、`await`（3）を呼び、`suspend` と `resume` は呼びません。

## 今あるもの

SCHEDULER_SPEC 10.6 がこのクラスの意味を定めています（承認済み）。VM はプロセスごとに、カーネルのプロセス、親と子、終わったかどうか、乱数の生成器（SYSTEM_TASKS 13）を持つフレームを持ちます。`disable` と `disable fork` は、フレームごとの 1 つの関数 `ended` を通して、プロセスとその子孫をすでに終わらせています。

## 規則

1. **ハンドル。** `process::self()` は実行中のプロセスのハンドルを返し、そのプロセスが生きている間は毎回同じハンドルを返します。プロセスの外（static 変数の初期化子、継続的代入、`$strobe` と `$monitor` の引数）では null を返します（kirimasim の決まり。規格は self をプロセスについてだけ定めています）。ハンドルはプロセスが終わった後も有効です。
2. **`status()`** は、呼んだプロセス自身には RUNNING、終わっていない他のプロセスには WAITING、最後まで進んだものには FINISHED、`kill()` か `disable` で終わったものには KILLED を返します（10.6）。
3. **`kill()`** は、戻る前にプロセスとそのすべての子孫を終わらせます。終わったプロセスについても、その子孫は終わらせます（10.6）。実行中のプロセス自身を kill すると、自分の一番外側のブロックの `disable` と同じく、ただちに終わります。
4. **`await()`** は、プロセスが（普通にか強制的に）終わるまで待ちます。終わったプロセスについてはすぐに戻ります。実行中のプロセス自身を待つのは実行時のエラーです（10.6）。
5. **乱数の状態（18.13.3、18.13.4）。** `get_randstate()` はプロセスの生成器の状態を文字列で返し、`set_randstate(s)` は `get_randstate` が返した状態を戻し、`srandom(seed)` は、`$urandom(seed)` と同じく（SYSTEM_TASKS 13.3）、seed の下位 32 ビットの状態を生成器に与えます。kirimasim の文字列は、64 ビットの SplitMix64 の状態を 16 桁の小文字の 16 進数で書いたものです。ほかの文字列では、実行時の警告を出して状態を変えません。終わったプロセスについては、`get_randstate` は終わったときの状態を返し、ほかは何もしません。
6. **まだしないこと。** `suspend()` と `resume()` は未対応のままとし、呼び出しの位置で診断を出します。

## 実装する場所

- `front`：`std::process` はフィールドを持たないクラスの記述子になり、組み込みのメソッドは呼び出しの位置で下の命令に組み立てます。`discoverClasses` と `typeOf` はこれを受け付け、`mailbox` と `semaphore` は未対応のままです。
- `sir`：オブジェクトの命令の後に 7 つの命令：`%r = process.self`、`%r:s2<32> = process.status <handle>`（規格の列挙での状態の位置：FINISHED 0、RUNNING 1、WAITING 2、SUSPENDED 3、KILLED 4）、`process.kill <handle>`、`process.await <handle>, bbNext`（待ち）、`%r:string = process.randstate <handle>`、`process.randstate.set <handle>, <string>`、`process.srandom <handle>, <seed>`。検証器は、ハンドルが process クラスであることを確かめます。
- `vm`：フレームは、`process.self` がそれに作ったオブジェクトを持ちます。オブジェクトの識別から、そのフレーム、または終わったときの状態と生成器の状態への表が、ほかの命令に答えます。`ended` は状態を記録し（kill か disable が終わらせたときは KILLED）、それを待つプロセスを起こします。
- `codegen`：何もしません。これらの命令を含む本体は VM に残ります。

## 仕様の変更

- SIR_SPEC：7 つの命令（1 節の決まりで形式 1 に加える）、クラスの記述子としての `std::process`。
- SCHEDULER_SPEC 10.6：規則 1、3（自分自身の kill）、4（終わったプロセスについて）、5 と、suspend と resume はまだ実装しないこと。
- UNSPECIFIED_BEHAVIOR：I9、プロセスの外の `self()` は null を返すこと。I10、乱数の状態の文字列の形式。

## テスト

生成したマトリクス（`tools/gen_process_class_matrix.py`）を `tests/suite/` に置きます。プロセス（initial、fork の枝、always）× メソッド（self を 2 回呼んで比べる。status を、前、待っている間、普通に終わった後、kill と disable で終わった後に。待っているプロセスと fork した子孫を持つプロセスの kill。自分自身の kill。後で終わるプロセスと終わったプロセスの await。`$urandom` の並びを戻す乱数の状態の get と set。並びを繰り返す srandom）と、static の初期化子の中の self。ミュータント：kill されたプロセスに FINISHED を報告する status と、プロセスが終わる前に戻る await。

## 推奨

書いたとおりに実装します。UVM が使わない `suspend` と `resume` は、P5.1 の後の段で扱います。
