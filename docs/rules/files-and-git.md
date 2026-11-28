# ファイルと git

- 実装は割り当てられた worktree のまとまり別ブランチで行う。同じまとまりを並行して作る場合の枝名、最大 4 つの worktree に配る条件、取り込み順は `docs/development-rules.md` §5 に従う（D-ENV-12、D-PH-34、D-PH-35）。docs は `main` で編集する。
- コミットメッセージとコメントは日本語。コメントの決まりは、C++、C#、HLSL、PowerShell のどれも [coding-style.md](coding-style.md) の「コメント」に従う（D-ENG-76）。
- 文字コードは UTF-8（BOM なし）、改行は LF。`.editorconfig` と `.gitattributes` に従う。
- 出力（`Build/`）と個人用の設定は Git に入れない（`.gitignore`）。
- `docs/` は wiki として扱う。決定を変えるときは、先に docs を書き換える。
