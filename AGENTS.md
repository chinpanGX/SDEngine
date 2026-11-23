# SDEngine（AGENTS.md）

**Codex は使わない（D-PH-40）。** このファイルは、D-PH-40 より前に始めた `/run-plan` の頼む文面（`Tools/codex/`）が読むために残している。それらが終わったら、`Tools/codex.ps1`、`Tools/codex/`、`Tools/Watch-Codex.ps1` と一緒に消す。

元は Codex が読む入口。中身は [CLAUDE.md](CLAUDE.md) と [docs/rules/](docs/rules/) が正で、ここには Codex の役割と、ルールを読む場所だけを書く（二重に書かない）。役割の分け方は [docs/development-rules.md](docs/development-rules.md) §3。

## 最初に読む

1. [CLAUDE.md](CLAUDE.md)（読む順と、ルールの一覧）
2. 常に読む: [build-and-test.md](docs/rules/build-and-test.md)、[files-and-git.md](docs/rules/files-and-git.md)、[documents.md](docs/rules/documents.md)
3. 触るパスに応じて読む（Claude Code はパスで自動で読むが、Codex は自分で開く）:

| 触るパス | 読むファイル |
|---|---|
| `Runtime/**` | [coding-style.md](docs/rules/coding-style.md)、[cpp-runtime.md](docs/rules/cpp-runtime.md) |
| `Editor/**` | [csharp-editor.md](docs/rules/csharp-editor.md) |
| `External/**`、`*.props`、`*.vcxproj`、`*.csproj`、`packages.config` | [libraries.md](docs/rules/libraries.md) |
| `*.bat` | [batch-files.md](docs/rules/batch-files.md) |
| `docs/仕様書/**`、`docs/未確定事項/**` | [spec-writing.md](docs/rules/spec-writing.md)、[wiki.md](docs/rules/wiki.md) |
| `docs/` のほかの場所 | [wiki.md](docs/rules/wiki.md) |

## Codex の役割（D-PH-21）

Codex は、Claude Code から `codex exec` で頼まれた作業だけを行う。実装は、割り当てられた実装専用の worktree とまとまりのブランチ（development-rules §5）の上で行う（D-ENV-12）。ブランチを切り替えない。頼まれるのは次の 3 つ。

- **実装:** 指定された要件（ID）を、実装計画のそのまとまりのファイルの作業の計画どおりに作る。L1 の対象はテストを先に書く（development-rules §4）。実装中のビルドとテストの範囲は build-and-test.md に従う。
- **docs の機械的な更新:** 決まった内容を、指定されたファイルに当てはめる。決定の中身を変えたり足したりしない。
- **コードレビュー:** 指定された差分を読んで、指摘を返す。ファイルは変えない。

## してはいけないこと

- **コミットもマージもしない。** Claude Code が要件の動作検証後にコミットし、まとまりのレビューと全体検証後にマージする。
- **決めない。** 確定していない決定、docs の食い違い、作業の計画に無い設計の選択に当たったら、そこで止めて報告する。`docs/1次情報/`（決定記録を含む）と `docs/未確定事項/` は書き換えない。
- 頼まれた要件より先に進まない。実装計画の状態の欄を書き換えない。
- 検証の失敗を、テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制で通さない（development-rules §2.2）。
- 文字コードは UTF-8（BOM なし）、改行は LF、コメントとメッセージは日本語。

## 終わったときの報告

頼まれるときの文面（`Tools/codex/` の型）に、報告の形が書いてある。その形だけで返す。レビューは `Tools/codex/review-schema.json` の JSON で返す。
