# 2026-12-06 の文書レビュー：残っていること

[English](doc-review-handoff-2026-12-06.md) · この日本語版は英語版に従います。食い違うときは英語版が優先します。

日付：2026-12-06、コミット `ae90751c` の時点。保守者の依頼で、`0444094d` 以降に変わった文書をレビューしたセッションの Claude Code（claude-opus-5-5）が書きました。レビューでは `src/`、`tests/`、`tools/` の下のファイルは変えていません。

## 済んだこと

| コミット | 中身 | 承認 |
| --- | --- | --- |
| `36040a8a`、`feeb2711`、`b90ec203`、`abc2f57c`、`56865c48` | 利用者向けの文書、変更履歴、P5・P6・SIR v1 のノート：数、リンク、古くなった記述 | 不要 |
| `e95ec951`、`38ba9ba9` | `docs/spec/` の修正：古い記述、抜けていた行と名前、引用、日付の違う見出しの下にあった段落 | `Approved-by` |
| `6da684b7` | P5 の提案 4 本の状態の行を承認済みにし、仕様に取り込んだコミットを書き添えた | `Approved-by` |
| `ae90751c` | P6 のタイミングの計画で、窓の参照実装を M2 と M3 の提案のとおり `tools/` に置いた | `Approved-by` |

## 保留：仕様とコードが食い違うもの

どの項目も、まず保守者がどちらに合わせるかを決めます。`docs/spec/` を変えるなら、承認と `Approved-by` が要ります。コードを変えるなら、CLAUDE.md の「意味は 1 か所で決める」に従い、規則、その 1 か所、ほかの入口、行列の試験を示します。「勧め」はレビューの意見で、決定ではありません。特に断りがなければ、下の結果は、このセッションが 2026-12-06 に、`src/` が `208bb03d` と同じ dev のビルドで動かし直したものです。

### 1. 範囲外のカバレッジのオプションが終了コード 3 で終わる

- **規則：** ASSERTION_COVERAGE_SPEC「P5.5 のサンプリング、引数とオプション」：負の `weight` は実行時のエラー、1 未満の `at_least` は未対応。CLI.md 5 は、終了コード 3 を kirimasim 自身の不具合に当てています。
- **起きること：** `g.option.weight = z - 1;`（`int z = 0`）は `internal error: … a negative coverage weight` を出して終了コード 3 で終わります。`g.option.at_least = z;` は `internal error: … unsupported: a coverage at_least below 1` を出して終了コード 3 で終わります。
- **場所：** `src/vm/coverage_interpreter.inc` の `coverageCall`、上の 2 つのメッセージ。
- **勧め：** コード。重みは終了コード 2 の実行時のエラーに、`at_least` はその場所の未対応のエラーにします。

### 2. `restrict` のプロパティを名指す `$assertoff` が終了コード 3 で終わる

- **規則：** SIR_SPEC 5.12 の `$assertcontrol` の syscall：リストの項目 `"site"` は、サイトを持たないアサーション（`restrict` のプロパティなど）に `kNone` を取ります。
- **起きること：** `r1: restrict property (@(posedge clk) a);` と `initial $assertoff(0, r1);` は `internal error: SIR verifier: … names a scope or assertion that is no row of its table` を出して終了コード 3 で終わります。前段は仕様のとおり `kNone` を書き、検証器がそれを拒みます。
- **場所：** `src/sir/verify.cpp` の、そのメッセージを出す検査。
- **勧め：** 検証器。

### 3. 連想配列の構造体の要素を `ref` の実引数にすると終了コード 3 で終わる

- **規則：** SIR_SPEC の `assoc.cell` の段落（`38ba9ba9` で直したもの）：アンパック構造体の要素やそのメンバーを `ref` の実引数にするのは未対応のまま。選択を通したメンバーへの書き込みは動きます（確認済み）。
- **起きること：** `s_t aa[int]` で、`task automatic set(ref s_t s)` に `set(aa[3])`、または `task automatic bump(ref int x)` に `bump(aa[1].a)` と渡すと、`internal error: SIR verifier: … ref.make: ref result does not describe its target` を出して終了コード 3 で終わります。クラスのハンドルの要素を `ref` の実引数にすると、正しくその場所で未対応のエラーになります。
- **場所：** 前段が連想配列の要素に作る `ref.make` と、そのメッセージを出す検証器の検査。
- **勧め：** コード。その場所で未対応のエラーにするか、機能を作ります。

### 4. 添字付きの `object.ref`

- **規則：** SIR_SPEC「P5.1 の整数と文字列をキーとする連想配列」の `object.ref` と、[p5-associative-class-handles-proposal](p5-associative-class-handles-proposal.ja.md)：フィールドの固定の次元ごとに整数の添字を 1 つ取ります。
- **起きること：** 検証器（`src/sir/classes.cpp` の `object.ref` の検査）は、固定の次元を持つフィールドと、受け手の後の被演算子を拒みます。このセッションは動かしておらず、コードを読んだだけです。
- **勧め：** まず、固定の次元を持つフィールドを参照で使う構文があるかを確かめます。なければ仕様を検証器に合わせ、あれば機能が欠けています。

### 5. `--result` のファイルの `timing_violations`

- **規則：** CLI.md 2.8 の `reports` のフィールド：P6 M3 から `timing_violations` を持ち、条件はありません。
- **起きること：** `src/driver/result.cpp` は、設計にタイミングチェックがあるとき（`Scheduler::timingChecksConfigured`）だけ書きます。チェックのない設計の実行は `reports` にこれを書かず、1 回違反する `$setuphold` を持つ設計の実行は `"timing_violations": 1` を書きます。
- **勧め：** 仕様。「P6 M3 から、タイミングチェックを持つ設計では `timing_violations`」とします。フィールドを省けば、ほかの設計のファイルは変わりません。

### 6. 実行時の `kirima-constraint-unsupported`

- **規則：** RANDOMIZE_SPEC の「まだのもの」と UNSPECIFIED_BEHAVIOR 7.3：64 ビットより広い制約はコンパイル時のエラー。
- **起きること：** ソースからは、前段が 2 つの形とも（`rand bit [99:0] x` と、100 ビットの状態変数との `x < big`）コンパイル時に報告します（確認済み）。VM は自分の検査 `a constraint wider than 64 bits [kirima-constraint-unsupported]`（`src/vm/vm.cpp`）も持っていますが、そこに届くのは、そのような行を持つ SIR（たとえば `--load-sir` で読んだもの）だけです。
- **勧め：** 検証器が 64 ビットより広い制約の行を拒み、VM の検査を要らなくします。急ぎません。

### 7. `--compat=all` と、タスクを通した `always_comb` の変数への書き込み

- **規則：** SCHEDULER_SPEC の、上流の slang `54666003` についての段落：「`--compat=all` では構文解析が通り、実行と SIR の出力の両方が駆動の衝突を診断する」。
- **起きること：** 今のピンでは、`initial` から呼んだタスクが `always_comb` の代入する変数に書いても動き、`parse`、実行、`--dump-sir` のどれも、`--compat=all` の有無にかかわらず終了コード 0 で終わります。同じ段落は、ピンがこれらの設計を受け付けるとも書いています。
- **勧め：** 仕様。この文は、ピンが `54666003` を含んでから成り立つ、とします。

## 途中で見つけたコードの不具合

- 上の 1、2、3 は、kirimasim 自身の不具合を表す終了コード 3 で終わります。

## 足りない試験

- **`detect_overlap`（UNSPECIFIED_BEHAVIOR L16）。** 警告は出ます（`coverpoint 'v' has overlapping bins (detect_overlap): 'a' and 'b'`）が、`tests/` と `tools/` に `detect_overlap` を名指す試験がありません。そのため UNSPECIFIED_BEHAVIOR 8 のアサーションの試験のグループは、内容に生成する名前を挙げ、重なりの警告は挙げていません。

## 食い違いではなく、計画どおりのもの

- **kirimasim の名前と `-W`。** kirimasim 自身の名前のうち、ドライバが受け付けるのは `kirima-race-blocking` だけです（`-Wkirima-race-blocking` など）。`-Wno-kirima-negative-timing-limit` は `unknown warning option` になります。CLI.md 6 は名前の決まりを「未確認・後で書くこと」に置き、UNSPECIFIED_BEHAVIOR 4 は lint の警告への `-W` を承認していますが、仕様として有効とは書いていません。P6 の前段の警告 4 つは、ほかの lint の名前と同じく 7.3 の lint の行に入れました。

## わざとそのままにしたもの

- **見つからない基準のコミット。** `b99046f3`、`81339c10`、`8d255bf1` を基準に挙げる提案がありますが、どのコミットも手元にも GitHub にもありません。正しい値が分からないので変えていません。
- **作ったものと違う計画。** 承認済みの提案のいくつかは、試験の置き場所、被演算子の順、ファイルを、実際に作ったものと違えて計画していました（パターンのハンドルの行列、`clocking.drive` の被演算子、別のファイルにした SVA の参照の評価器）。仕様は作ったものを書いており、提案は当時の計画として残しています。
- **未確認。** IHP sg13g2 の条件付きのエッジに敏感なパスについて、Icarus 13.0 とセルライブラリの調査のどちらが正しいか。プロセスのクラスの提案の 119 か所という数（挙げた内訳の合計は 109）。
