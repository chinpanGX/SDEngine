# ファイルと git

- 作業するブランチは `main` に固定する。要件ごとのブランチと worktree は作らない（D-ENV-11）。
- コミットメッセージとコメントは日本語。
- 文字コードは UTF-8（BOM なし）、改行は LF。`.editorconfig` と `.gitattributes` に従う。
- 出力（`Build/`）と個人用の設定は Git に入れない（`.gitignore`）。
- `docs/` は wiki として扱う。決定を変えるときは、先に docs を書き換える。
