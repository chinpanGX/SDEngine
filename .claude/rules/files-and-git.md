# ファイルと git

- 実装は割り当てられた worktree のまとまり別ブランチで行う。次のものは、`.claude/rules/development-rules.md` §5 に従う（D-ENV-12、D-PH-34、D-PH-35）。同じまとまりを並行して作る場合の枝名、最大 4 つの worktree に配る条件、取り込み順。作業用の文書は、`C:\Work\SDEngine\work`（入れ子の別リポジトリ）で編集する。作業用の文書は、そのリポジトリにコミットする。
- コミットメッセージとコメントは日本語。コメントの決まりは、[coding-style.md](coding-style.md) の「コメント」に従う。C++、C#、HLSL、PowerShell のどれも同じ（D-ENG-76）。
- 文字コードは UTF-8（BOM なし）、改行は LF。`.editorconfig` と `.gitattributes` に従う。
- 出力（`Build/`）と個人用の設定は Git に入れない（`.gitignore`）。
- `work/` は wiki として扱う。決定を変えるときは、先に `work/` を書き換える。
- PR をマージしたら、そのブランチを origin とローカルから消す（D-PH-95）。`main` への PR は、`fix/<名前>` も `pwsh -NoProfile -File Tools/Finish-Group.ps1 -WorkTree <worktree>` でマージする。このスクリプトがブランチを消す。`gh pr merge` を直接使わない。`scheduled-tests` は定期テストが使い続けるので、消さない。
- 利用者が変更を頼んだら、コミット、PR の作成、`main` へのマージ、ブランチを消すことまで、聞かずに進める（D-PH-96）。マージの前に、関係するテストと検査を通す。通らなければ、マージせずに報告する。利用者が途中で止める指示をしたときは、そこで止める。
