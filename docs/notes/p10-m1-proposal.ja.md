# P10 M1 提案：結果ファイル

[English](p10-m1-proposal.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

日付：2026-11-29。基準 `33930e7d`。状態：**2026-11-29 に承認**。10 個の決定は提案のとおりです。CLI.md、SCHEDULER_SPEC.md、SYSTEM_TASKS.md に入れる文面は、承認と同時に適用しました。RUNTIME_ABI の項目は、まだ承認されていません。実装と一緒に、レビュー用の差分で示します。実装はまだ何もなく、このノートでは `CLAUDE.md` とコードを変更しません。[P10 計画](p10-regression-outputs-plan.ja.md)のマイルストーン M1 の提案書です。その計画の M2 と M3 は、提案のままです。仕様書に入れる文面は、「仕様書に入れる文面の案」に全文を書いてあります。承認の対象を、文面そのものにするためです。

## 目的

`--result=<file>` は、実行について 1 つの JSON ファイルを書きます。回帰テストのツールが、人向けのメッセージではなく、文書化されたファイルを読めるようにするためです。最初に読むのは [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) です。その計画（コミット `a35ecac` で読みました）では、kirimasim 用のアダプターがこのファイルを読み、実行を pass、fail、error、timeout、not run に分類し、最初の失敗のメッセージを時刻とソースの位置とともに報告書に入れます。また、必要なものとして「`$error` で実行を失敗にするオプション」を挙げています。M1 でそのオプションを決めます。

## 基準の時点であるもの

`src/driver/main.cpp`、`src/front/`、`src/vm/vm.cpp` で読んだ内容です。

- driver の `run` は、順に `parseArgs`、`loadVpi`、そして `runParse` か `runDesign` を呼びます。`runDesign` は、版の行を書き、`prepareDesign`（保存した SIR を `readDesign` で読むか、`front::compile` を呼ぶ）を呼び、実行層が求めるときはネイティブのモジュールをビルドし、実行して、終了の理由を `exitCode` で終了コードに変えます。`--stats=json` は、最後に `run` の中で書きます。
- `front::CompileResult` は、`unsupported`、`numErrors`、`numWarnings` と、1 つの文字列にまとめた診断を持ちます。最初のエラーをフィールドとして返すものはありません。
- 重大度のタスクは、VM の中で整形され（`SysTask::Fatal`、`Error`、`Warning`、`Info`）、Context の出力に書かれます。数えているものも、最初の 1 件を覚えているものもありません。
- ほかの報告ファイル（`--report-islands`、`--report-tier`、`--report-fusion`）は、指定されたパスに直接書きます。書けなかったときは、`cannot write ... report` を出してコード 2 で終わります。
- `src/json_string.h` が JSON の文字列を書きます。M1 に JSON を読む機能は必要ありません。

## 提案する決定

1. **ファイルは 1 つ。最後に 1 回だけ書く。** driver は、`run` を通って終わるすべての経路で、`--stats=json` の後、`run` の最後の処理としてファイルを書きます。実行の途中では何も書きません。
2. **段階。** ファイルには、最後に実行した段階を書きます。段階は、driver にすでにあるものです。

   | `stage` | driver の中の場所 | 終了コード |
   | --- | --- | --- |
   | `command_line` | `parseArgs` | 2 |
   | `vpi_load` | `loadVpi` | 2、6 |
   | `sir_load` | `--load-sir` のときの `readDesign` | 2 |
   | `elaboration` | `front::compile` または `parseAndElaborate` の中の slang | 2 |
   | `lowering` | `front::compile` の中の、SIR の生成とその検証 | 未対応の構文は 2、検証のエラーは 3 |
   | `native_build` | ネイティブのモジュールのビルドまたは読み込み | 2 |
   | `simulation` | 実行 | CLI.md 5 のすべてのコード |

   求められた位置で終わる実行（`parse`、`--dump-sir`）は、届いた段階を、終了コード 0 とともに書きます。
3. **数えるのは kernel の仕事。** 構文の意味は `front` と `kernel` で決め、VM は実行するだけです（`CLAUDE.md`）。kernel に、重大度の報告のためにすべての実行層が呼ぶ場所を 1 つ作ります。そこで、報告を重大度ごとに数え、最初の `$error`、`$fatal`、またはデザインの実行時エラーを、メッセージ、ソースの位置、スコープ、時刻とともに保持します。VM の整形は、変えずにその呼び出しの後ろに移すので、標準エラーの行は SYSTEM_TASKS 10.1 のままです。
4. **この回数は、イベントのカウンタではない。** これはデザインの結果で、シミュレータの仕事量ではないので、`--stats=json` には入れません。PerfCount は、期待値にないカウンタがあると失敗します（PERFORMANCE 4.1）。入れると、すべての期待値のファイルが変わってしまいます。
5. **入力の最初のエラーは `front` が返す。** `front` は、今返している文字列に加えて、最初のエラーをフィールド（ファイル、行、桁、文面、slang のものか未対応の構文か）として返します。driver は診断の文字列を解析しません。
6. **アサーションの失敗。** else のない `assert` と `assume` は、メッセージ `Assertion failed` で `$error` を呼びます（SYSTEM_TASKS 10.1）。`front` がその呼び出しに印を付け、kernel がそれを `$error` としてもアサーションの失敗としても数えます。else のあるアサーションの失敗は、利用者の文を実行するもので、M1 では数えません。フィールドの名前は、P5 のアサーションの作業が、スキーマ番号を変えずに範囲を広げられるものにします。
7. **`$error` を数えるオプションは `--fail-on-error`、既定は無効。** これを付けると、`$error` が 1 回以上報告された実行は、コード 0 で終わるはずだったときにコード 1 で終わります。実行を途中で打ち切ることはなく、`final` はいつもどおり動き、終了の理由も変わりません。`--stop=error` が理由を stop のままにするのと同じです。既定を無効にするので、規格どおりの振る舞いも、既存の期待値も、すべてそのままです。unique、unique0、priority の違反の報告は警告で、数えません。これは SYSTEM_TASKS 10.4 がすでに定めています。
8. **原子的な書き込み。** ファイルは、同じディレクトリに `<file>.tmp` として書き、書き終えてから `<file>` に名前を変えます。ディレクトリが存在しないか、書き込めないパスは、コマンドラインの誤りとして、実行が始まる前に見つけます。
9. **最後にファイルを書けなかったとき。** ほかの報告と同じく、`kirimasim: error: cannot write result file <file>` を出してコード 2 で終わります。実行そのもののコードが 0 でないときは、そのコードを残します。デザインの失敗を隠さないためです。ファイルを書いても終了コードは変わらない、という計画の規則は、書けたファイルについての規則です。
10. **ファイルを書かない場合。** `--result` を読む前にコマンドラインが誤っていたとき。2 回目の SIGINT（すぐに終わります。SCHEDULER_SPEC 16.2）。プロセスが強制終了されたか、異常終了したとき。読む側は、ファイルがないことを「kirimasim が最後まで動かなかった」と扱い、プロセスの終了状態から報告します。

## ファイル

スキーマは `kirimasim.result/1` です。P8 の JSON と共通のキーは、P8 の名前（`schema`、`tool`、`args`）を使います。

```json
{
  "schema": "kirimasim.result/1",
  "tool": {"name": "kirimasim", "version": "0.3.0", "commit": "0123456789ab", "slang": "8970e0b1"},
  "args": ["--top=tb", "--seed=7", "--result=out/r.json", "core.sv", "tb.sv", "+mode=3"],
  "seed": 7,
  "stage": "simulation",
  "exit_code": 1,
  "end": {"reason": "fatal", "time": {"steps": "120000", "precision": "1ps", "text": "120 ns"}},
  "reports": {"info": 0, "warning": 2, "error": 1, "fatal": 1, "assertion_failures": 0},
  "diagnostics": {"errors": 0, "warnings": 3},
  "first_error": {
    "kind": "fatal", "message": "checksum mismatch",
    "file": "tb.sv", "line": 42, "scope": "tb.u_chk",
    "time": {"steps": "120000", "precision": "1ps", "text": "120 ns"}
  },
  "files": {"waveforms": ["out/w.fst"], "coverage": []},
  "timing": {"wall_s": 1.25, "cpu_s": 1.21}
}
```

| フィールド | 内容 | 書く場合 |
| --- | --- | --- |
| `tool` | 版の行（CLI.md 4）の版とコミット、slang のピン | 常に |
| `args` | 与えられたとおりの順序のコマンドライン。版の行が写すものと同じ | 常に |
| `seed` | `--seed` の値。指定がなければ 0 | 常に |
| `stage` | 最後に実行した段階（上の表） | 常に |
| `exit_code` | プロセスが終わるときのコード | 常に |
| `end.reason` | SCHEDULER_SPEC 16.2 の名前。`sim.end_reason` と同じ | `stage` が `simulation` のとき |
| `end.time` | 最後のシミュレーション時刻。デザインの精度での刻み数（10 進の文字列）、精度、CLI.md 4 の書き方の文字列 | `stage` が `simulation` のとき |
| `reports` | 実行中の重大度の報告の数（重大度ごと）と、アサーションの失敗の数（決定 6） | `stage` が `simulation` のとき |
| `diagnostics` | エラボレーションと SIR の生成のエラーと警告の数。`front` が数えたもの | エラボレーションを実行したとき |
| `first_error` | 最初のエラー。`kind` は、重大度のタスクなら `error` か `fatal`、デザインの実行時エラーなら `runtime`、slang の診断なら `input`、未対応の構文なら `unsupported`、そのほか `command_line`、`native_build`、実行を終わらせた上限の `limit`、`internal`。`message`。位置があるときは `file`、`line`、`column`。実行中のエラーには `scope` と `time` | エラーがあったとき |
| `files` | `--wave` と `$dumpfile` の波形ファイル。パスは与えられたとおり。カバレッジのファイルは M2 から | 常に（空のこともある） |
| `timing` | プロセスの実時間と CPU 時間（秒） | 常に |

[計画](p10-regression-outputs-plan.ja.md)の規則に加える規則：

- 入力、オプション、種が同じ 2 回の実行で値が変わるオブジェクトは、`timing` だけです。`timing` と `args` を除いて、ファイルは第 1 層と第 2 層で同じです。
- 時刻の刻み数は文字列にします。時刻は、JSON の数値が正確に持てる範囲を超えることがあるからです。
- キーは表の順に書きます。読む側は、知らないキーを無視します。同じスキーマ番号のままでは、キーの削除や意味の変更をしません。
- kirimasim は、ホスト名とユーザー名を足しません。パスは与えられたとおりに現れます。

## 仕様書に入れる文面の案

この提案書を承認すると、次の改訂を承認したことになります。2026-11-29 の承認のコミットで適用しました。表と規則の全文は、CLI.md の 2.8 節にあります。正本は英語版なので、文面は英語で示し、日本語版の仕様書には同じ内容の訳を入れます。

**CLI.md 2.2 に足す行：**

> | `--fail-on-error` | A run in which `$error` was reported at least once ends with code 1 when it would have ended with code 0. The run is not cut short, `final` runs, and the reason for ending does not change. An `assert` or `assume` with no else that fails counts, as it calls `$error` (SYSTEM_TASKS.md 10.1); reports of unique, unique0 and priority violations do not (SYSTEM_TASKS.md 10.4). Off by default | P10 |

**CLI.md 2.3 に足す行：**

> | `--result=<file>` | Write one JSON file about the run when it ends, schema `kirimasim.result/1` (2.8). The file is written also when the run ends before the simulation starts or at a limit. It does not change what the design prints, the waveforms or, once written, the exit code | P10 |

**CLI.md に足す 2.8 節「The result file」：** 上の「ファイル」の、段階の表、フィールドの表、規則と、決定 8〜10。

**CLI.md 5 のコード 1 の行：**

> | 1 | fatal | `$fatal`. With `--fail-on-error`, one or more `$error` in a run that would have ended with code 0 (the reason stays what it was). `$stop` with `--stop=error` is also 1 (the reason stays stop; approved 2026-10-19) |

**CLI.md 6：** 最初の項目「The name and default of the option that counts `$error`」を削除します。

**SCHEDULER_SPEC.md 16.2 の fatal の行：** 「With the option that counts `$error` enabled, one or more `$error`」を、表の下の次の文に置き換えます。

> With `--fail-on-error` (CLI.md 2.2), a run in which `$error` was reported ends with code 1 when its code would have been 0. Its reason for ending does not change, as with `--stop=error`.

**SYSTEM_TASKS.md 10.4：** 「The option that counts `$error` (CLI.md 6)」を「`--fail-on-error` (CLI.md 2.2)」にします。

**RUNTIME_ABI.md：** 重大度の報告のための kernel の呼び出し（決定 3）は、kernel の境界の一部です。その項目は実装と一緒に書き、承認のコミットの前にレビュー用の差分で示します。このノートでは承認の対象にしません。

## テスト

新しい CLI のテスト `tests/cli/run_result_tests.py` を 1 つ足します。既存のもの（`run_stop_tests.py`、`run_wall_time_tests.py`）と同じ形です。デザインは小さなもので、このテストのために書きます。

| 場合 | ファイルに期待する内容 |
| --- | --- |
| `$finish`、イベントが尽きる、`$stop` | `simulation`、コード 0、理由は `finish`、`quiescent`、`stop` |
| `$fatal`、`--stop=error` での `$stop` | コード 1。理由は `fatal`、`stop` |
| `$error`（`--fail-on-error` なしとあり） | コード 0 とコード 1。理由はどちらも `finish`。`reports.error` は 1、`first_error.kind` は `error` |
| else のない `assert` の失敗 | `reports.assertion_failures` が 1、`reports.error` が 1 |
| `--result` の後ろにある誤ったオプション | `command_line`、コード 2 |
| 構文エラー、未対応の構文 | `elaboration` と `lowering`、コード 2。`first_error` にファイル、行、桁 |
| 検証を通らない保存した SIR | `sir_load`、コード 2 |
| 存在しないコンパイラでの `--tier=native` | `native_build`、コード 2 |
| デザインの実行時エラー | `simulation`、コード 2、理由 `error`。`first_error.kind` は `runtime`、スコープと時刻付き |
| `--max-time`、`--max-wall-time` | コード 4。理由は `time_limit`、`wall_time_limit` |
| 遅延 0 のループ、`--max-procs` | コード 5 と 6。`first_error.kind` は `limit` |
| 1 回目の SIGINT | コード 130、理由 `interrupted`、ファイルは書かれる |
| `parse`、`--dump-sir` | `elaboration` と `lowering`、コード 0、`end` なし |
| 同じ実行を `--tier=vm` と `--tier=native` で、同じ実行を 2 回 | `timing` と `args` を除いて等しい。`timing` を除いて等しい |
| 存在しないディレクトリ | `command_line`、実行の前にコード 2、ファイルなし |
| 最後に書けない結果ファイル | エラーの行。実行のコードが 0 だったときはコード 2、そうでなければ実行のコード。`.tmp` のファイルが残らない |

コード 3 は、kirimasim の不具合なしには、コマンドラインから起こせません。内部の状態を直接与える、書き出し部分の単体テストで確かめます。

既存の期待値は変わりません。2 つのオプションを付けなければ、何も変わらないからです。

## 作業

1. `front`：最初のエラーをフィールドとして返す。
2. `kernel`：重大度の報告の呼び出し、その回数と最初のエラー。VM がそれを呼ぶ。
3. `driver`：`--result`、`--fail-on-error`、段階、書き出し、原子的な書き込み。
4. CLI のテストと単体テスト。
5. RUNTIME_ABI の項目を、実装と一緒にレビュー用の差分で示す。上のそのほかの改訂は、承認と同時に適用済み。

## この提案書に必要な承認

1. この提案書と、それに伴う P10 計画の M1。
2. 10 個の決定。特に、`--fail-on-error` の名前と既定値、それが実行を終わらせないこと（7）。M1 でアサーションの失敗として数えるもの（6）。ファイルを書けなかったときの終了コード（9）。
3. CLI.md、SCHEDULER_SPEC.md、SYSTEM_TASKS.md に入れる文面の案。
4. RUNTIME_ABI の項目（レビュー用の差分で）。
