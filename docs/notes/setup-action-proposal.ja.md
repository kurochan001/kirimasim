# D3：公開したアーカイブを入れるセットアップのアクション — 提案

[English](setup-action-proposal.md) · 英語版が正本です。この日本語版は英語版に従い、両者が異なるときは英語版が優先します。

日付：2026-12-08。基準 `9c2a624a`。状態：**2026-12-12 に承認、4 項目ともおすすめのとおり**。[2026-12-07 の引き継ぎ](claude-code-handoff-2026-12-07.ja.md)の D3 です。[D1](d1-release-binaries-proposal.ja.md) のリリースを実行機に入れるアクションで、ほかの CI がリリースをビルドせずに試せるようにします。

## 提案時点の状況（2026-12-08）

- `.github/workflows/release.yml`（D1）は、`ubuntu-24.04` で `kirimasim-<version>-linux-x86_64.tar.gz` を、`macos-26` で `kirimasim-<version>-macos-arm64.tar.gz` を作り、`kirimasim-<version>-SHA256SUMS` とともにリリースに付け、公開したアーカイブからカウンタの例を動かします。アーカイブは `bin/kirimasim`、`include/svdpi.h`、`share/kirimasim/examples/user_manual`、`LICENSE`、`THIRD_PARTY_NOTICES.md` を持ちます。
- Linux の実行ファイルは glibc 2.38 を求め、macOS のものは Apple シリコンの macOS 14 を宣言します（D1 の提案 3）。
- アーカイブを持つリリースはまだありません。release.yml は 0.6.1 の後に入ったので、最初のアーカイブは次のリリースで付きます。
- `.github/actions/` には、このリポジトリのワークフローが使う 3 つの複合アクション（`cocotb`、`fst-dependencies`、`install-llvm`）がすでにあります。

## GitHub の文書が言うこと

2026-12-08 に読みました。

- [Publishing actions in GitHub Marketplace](https://docs.github.com/en/actions/how-tos/create-and-publish-actions/publish-in-github-marketplace)：アクションは公開リポジトリになければならず、各リポジトリはルートにアクションのメタデータファイル（`action.yml` か `action.yaml`）を 1 つだけ持たなければなりません。下のフォルダのメタデータファイルは、Marketplace に自動では載りません。公開には 2 要素認証と、所有者による GitHub Marketplace Developer Agreement の受け入れが要ります。
- [Managing custom actions](https://docs.github.com/en/actions/how-tos/create-and-publish-actions/manage-custom-actions)：セマンティックバージョンのタグで公開し、メジャーバージョンのタグ（`v1`）を今のリリースに動かします。利用者は既定のブランチを参照すべきでなく、コミットの完全な SHA が変わらない参照です。

## 提案 1：アクションを置く場所

- **(a) このリポジトリの複合アクション。** 最上位のディレクトリ `setup/` に置き、`kurochan001/kirimasim/setup@v0.7.0` として使います。kirimasim 自身と一緒に版が付き、リリースを名指すタグが、それを入れるアクションも名指します。新しいリポジトリは要らず、このリポジトリの CI が試します。メタデータファイルがルートにないので、Marketplace には載せられません。
- **(b) 専用のリポジトリ。** `kurochan001/setup-kirimasim` などで、ルートに `action.yml` を置き、タグは `v1`、`v1.0.0` などです。Marketplace に載せられます。保守者がリポジトリを作り、同意書を受け入れ、その CI とタグを保ちます。アクションの版は kirimasim の版と別になります。

おすすめ：**今は (a)。** アクションは小さく、読むアーカイブと一緒に置けば両者がずれません。後で Marketplace に載せたくなったら、同じ `action.yml` をそのまま専用のリポジトリに移せます。

## 提案 2：アクションがすること

入力：

| 入力 | 既定値 | 意味 |
| --- | --- | --- |
| `version` | `latest` | `0.6.2` や `v0.6.2` のようなリリース、または最新のリリースを表す `latest` |
| `token` | `${{ github.token }}` | GitHub の API でリリースを読むためだけに使う |

出力：`version`（入れた版、`v` なし）と `path`（展開したアーカイブのディレクトリ）。

手順はシェルの手順だけの複合アクションで、ほかのアクションも新しいツールも使いません。

1. `runner.os` と `runner.arch` からアーカイブを選びます。Linux と X64 なら `linux-x86_64`、macOS と ARM64 なら `macos-arm64` です。ほかの実行機では、対応する 2 つを名指すメッセージで失敗します。
2. `latest` は `gh release view --repo kurochan001/kirimasim --json tagName` で決め、アーカイブとハッシュの一覧を `gh release download` で取ります。GitHub がホストする実行機には `gh` があります。
3. 展開する前にハッシュを確かめます（Linux は `sha256sum -c --ignore-missing`、macOS は `shasum -a 256 -c --ignore-missing`）。合わなければ手順は失敗します。
4. `$RUNNER_TOOL_CACHE/kirimasim/<version>/<platform>` に展開し、その `bin` を `$GITHUB_PATH` に足し、出力を設定します。
5. `kirimasim --version` を動かし、`kirimasim <version> ` を出さなければ失敗します。Linux で glibc 2.38 より古いシステムはここで失敗するので、実行ファイルが起動しないときは、その下限を表示します。

アクションはコンパイラを入れません。`--tier=native` には実行機の C++20 コンパイラが要り、GitHub がホストする実行機にはあります。利用者マニュアルにそう書きます。

## 提案 3：その試験

`release.yml` に、`attach` の後で `ubuntu-24.04` と `macos-26` で動くジョブ `setup-action` を足します。公開するタグのアクション（`uses: ./setup`）をその版で使い、`accept` がダウンロードしたアーカイブで動かすのと同じように、カウンタの例を両方の層で動かします。リリースを公開したときと、`upload` を付けてワークフローを手で動かしたときに動きます。`upload` なしではダウンロードする資産がないので飛ばします。権限は `contents: read` のままです。

実際の配布ファイルを使う最初の実行にはアーカイブ付きのリリースが必要でした。結果は下の実装記録にあります。

## 提案 4：文書とほかのリポジトリ

- 利用者マニュアルに「CI でリリースを使う」という節と 3 行の例を足し、README の「Building」からそこを指します。変更履歴に 1 行足します。
- 使うかもしれないリポジトリ（kirimasim-tests、kirimasim-ams、lsi-verification-handbook）は、それぞれが決めます。このノートは、アクションがすることと使い方を書いた短い文をそれぞれに用意し、何も投稿しません。ほかのプロジェクトへの投稿は保守者を待ちます。

## 提案時点で未確認だったこと

- 入力から `GH_TOKEN` だけを設定した複合アクションで、`gh release download` と `gh release view` が動くこと。ここではまだ動かしていません。
- 実行機のイメージの glibc：`ubuntu-24.04` は glibc 2.39、`ubuntu-22.04` は glibc 2.35 を持つ見込みで、アーカイブは前者で動き、後者では動かないはずです。実行では確かめていません。
- 自前の実行機：`gh`、`sha256sum`、`shasum` がないかもしれません。アクションは要るものを名指して分かりやすく失敗し、それらを入れはしません。
- Marketplace に載せたいかどうか。

## 変えるもの

- 新規：`setup/action.yml`。
- 変更：`release.yml`（ジョブ 1 つ）、両言語の利用者マニュアルと README、変更履歴。
- kirimasim のコード、試験、期待値は変えません。

## 実装

2026-12-12 に提案のとおり実装しました：`setup/action.yml`、`release.yml` のジョブ `setup-action`、ユーザーマニュアルの節「CI でリリースを使う」、README の「ビルド」の一文、変更履歴の 1 行で、どれも両方の言語です。提案に加えて、action は `latest` でもリリースの版でもない `version` を `gh` を呼ぶ前に断り、どの失敗も、足りないもの（実行機の種類、リリースかその添付、合う照合値、起動する実行ファイル、期待する版）を言うエラーの注記で終わります。確かめ方は、action のスクリプトを macOS で、代わりの `gh` と代わりのアーカイブで動かしたことです。版の 3 通りの書き方は入り、対応しない実行機、形の誤った版、無いリリース、合わない照合値、アーカイブの行が無い照合値の一覧、起動しない実行ファイル、別の版を名乗る実行ファイルは、どれも失敗しました。`actionlint` は、ローカルの action を使う `release.yml` を通します。

12 月 17 日（日本時間）に[セットアップの両ジョブ](https://github.com/kurochan001/kirimasim/actions/runs/49833020767)が `ubuntu-24.04` と `macos-26` に公開版 0.6.2 を導入し、VM と native の両方でカウンタを実行しました。タグを明示したので、この実行では `latest` の動作は未確認です。

## このノートが求める承認

1. 提案 1：このリポジトリの `setup/` の複合アクション（おすすめ）。
2. 提案 2：入力、出力、手順（おすすめ）。
3. 提案 3：`release.yml` のジョブ。ワークフローの変更です（おすすめ）。
4. 提案 4：文書と、送らずに置く用意した文（おすすめ）。
