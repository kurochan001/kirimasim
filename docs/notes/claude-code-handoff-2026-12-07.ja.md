# Claude Code へのハンドオフ（2026-12-07）：配布物とシリーズ

[English](claude-code-handoff-2026-12-07.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

2026-12-07 にメンテナーの依頼で、コミット `511d3692` の時点で、ビルドをしていないクラウド作業環境の Claude Opus 5.5 のセッションが書きました。kirimasim シリーズの公開リポジトリのレビューを受けたものです。メンテナーは下の各項目でおすすめの方針を選び（「おすすめで」）、実装を Claude Code に引き継ぐよう依頼しました。このノートは [HANDOFF.md](../../HANDOFF.ja.md) の作業指示を変えません。[CLAUDE.md](../../CLAUDE.ja.md) と [AI_POLICY](../spec/AI_POLICY.md) のルールがこのノートより優先します。

## 2026-12-07 にレビューのセッションがしたこと

- [COMPATIBILITY.md](../COMPATIBILITY.ja.md) を追加しました。シリーズの各リポジトリが最後に一緒に動かした版と、このページを最新に保つ方法です。
- シリーズのほかのリポジトリでは、各 README に「kirimasim シリーズ」の表を足し、無かったところに行動規範とセキュリティポリシーを置き、そこに残る作業についてこのノートと同じようなハンドオフを置きました。kirimasim-regress では lsi-verification-handbook の新しい名前に直しました。
- このセッションはリポジトリの設定を変えられなかったので、次のことはしていません。新しいセキュリティポリシーが求める非公開の脆弱性報告を kirimasim-tests、kirimasim-uvm-tests、kirimasim-regress、lsi-verification-handbook で有効にすることと、kirimasim-regress と kirimasim-fmi に topics を付けることです。保守者が各リポジトリの設定で行います。

## すべての項目に共通するルール

- 各項目は提案から始めます。`docs/notes/<name>-proposal.md` とその日本語版に、選択肢、おすすめの案、未確認のこと、何が変わるかを書きます。提案を書いたら止まり、メンテナーを待ちます。
- 新しい依存、インストールするツール、CI の方針やワークフローの権限の変更、ほかのプロジェクトへの投稿は、CLAUDE.md のとおりメンテナーを待ちます。
- 報告には、実行したことと出力、実行しなかったこと、未確認のことを書きます。

## D1：リリースへのバイナリの添付

v0.1.0 から v0.6.0 までの 12 のリリースには添付ファイルがありません。利用者も兄弟リポジトリも kirimasim をソースからビルドしており、C++23 のコンパイラと固定した依存が要ります。

- 目標：新しいリリースごとに、Linux x86-64 と macOS arm64 のアーカイブと SHA-256 の一覧を付けます。タグをプッシュしたとき、GitHub の標準ランナーのワークフローで作ります。
- 提案で決めること：アーカイブの中身（ドライバ、ネイティブモードがコンパイルに使うカーネルのヘッダとライブラリ、THIRD_PARTY_NOTICES）、slang・Z3・libfst・libffi のリンクの仕方、動く最も古い glibc と macOS、macOS のアーカイブに署名や公証が要るか（未確認）。
- ネイティブモードは実行時に生成した C++ をコンパイルするので、`--tier=native` にはアーカイブがあっても利用者の環境に C++ コンパイラが要ります。どのコンパイラか、コンパイラが無いときに既定の 4 値 VM に何が要るかを提案に書きます。
- 過去のリリースには、メンテナーが求めない限り添付しません。
- 受け入れ：まっさらなランナーでアーカイブをダウンロードし、チェックサムを確かめ、`kirimasim --version` と[ユーザーマニュアル](../USER_MANUAL.ja.md)のカウンタの例を動かします。

## D2：コンテナイメージ

- 目標：Linux x86-64 の `ghcr.io/kurochan001/kirimasim:<version>`。D1 のリリースのワークフローで、CI と同じ Ubuntu の版を元に作り、ネイティブモードが動くように C++ コンパイラを入れます。
- GitHub Container Registry への公開には、そのワークフローに `packages: write` が要ります。権限の変更なので、メンテナーを待ちます。

## D3：setup アクション

- 目標：D1 のリリースをランナーに入れるアクション（ランナーに合うアーカイブを選び、チェックサムを確かめ、`PATH` に足し、版を表示する）。ほかのリポジトリの CI が、ビルドせずにリリースを試せるようにします。
- 提案の選択肢：このリポジトリの中の composite アクションにして `kurochan001/kirimasim/<directory>@<tag>` として使うか、`setup-kirimasim` のような専用のリポジトリにするか。GitHub Marketplace に載せるには専用のリポジトリが要ります（未確認。GitHub のアクション公開のドキュメントで確かめる）。新しいリポジトリはメンテナーが作ります。
- kirimasim-tests、kirimasim-ams、lsi-verification-handbook がこれを使うかは、それぞれが決めます。提案はしても、ここからそれらのワークフローは変えません。
- D3 は D1 の後です。

## D4：sv-tests 用の kirimasim ランナー

kirimasim は [sv-tests のダッシュボード](https://chipsalliance.github.io/sv-tests-results/)に載っていません。chipsalliance/sv-tests の 2026-12-05 のコミット `d8906a6` には kirimasim のランナーがありませんでした。

- 目標：sv-tests 自身の CI が kirimasim を動かし、ダッシュボードに結果が出るようにするランナー。
- sv-tests は寛容なライセンス（その `LICENSE`）なので、ランナーは読んでかまいません。`tools/runners/Icarus.py` と、動かすツールをどうビルドしているかを読みます。結果の対応付けは kirimasim の `tools/svtests.py` にすでにあります。
- 提案には、ランナー、sv-tests が kirimasim をどうビルドまたはインストールするか（D1 があれば簡単になりうる）、プルリクエストの文面を入れます。
- slang と同じく、プルリクエストはメンテナーが読んでから、メンテナーの名前で、AI を使ったことを明記して出します。Claude Code は準備だけをし、送りません。

## D5：COMPATIBILITY.md の検査

- 目標：[COMPATIBILITY.md](../COMPATIBILITY.ja.md) の最初の表を、`cmake/Dependencies.cmake`、`tests/gates/p1_population.txt`、`nightly.yml` と比べる小さなスクリプトを作り、lint のジョブで動かします。ほかのリポジトリを読むにはネットワークが要るので、その部分を作るなら Nightly に置きます。

## D6：図への kirimasim-bench の追加

kirimasim-bench は、このノートを書いた後、同じ 2026-12-07 に作りました。README の関連リポジトリの表と COMPATIBILITY.md には行がありますが、図 `docs/diagrams/related-repositories.svg` とその日本語版、代替テキストにはまだありません。kirimasim をほかのシミュレータと比べるために動かすリポジトリとして、そこに加えます。

## 順序

D1、D3、D2 の順です。D4 と D5 はいつ始めてもかまいません。メンテナーは別の順序を選べます。
