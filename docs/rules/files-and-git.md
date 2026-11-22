# ファイルと git

- 実装は、実装専用の worktree（`C:\Work\SDEngine-impl`）で、実装計画のまとまりごとのブランチ `impl/<ファイルの番号>` を切って行い、まとまりが終わったら `main` にマージする。docs の作業は `main` で直接行う（D-ENV-12。手順は `docs/development-rules.md` §5）。先のまとまりを並行して進めるときは、2 つ目の worktree（`C:\Work\SDEngine-impl2`）を使う（D-ENV-15）。
- コミットメッセージとコメントは日本語。
- 文字コードは UTF-8（BOM なし）、改行は LF。`.editorconfig` と `.gitattributes` に従う。
- 出力（`Build/`）と個人用の設定は Git に入れない（`.gitignore`）。
- `docs/` は wiki として扱う。決定を変えるときは、先に docs を書き換える。
