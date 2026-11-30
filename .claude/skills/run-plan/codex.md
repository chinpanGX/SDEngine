# Codex で要件を進める（D-PH-61）

Claude の週の利用枠の上限が近いあいだは、§2 の「要件の担当を起こす」の代わりに、進める役がこのスクリプトを裏で動かす。要件 1 件の流れ（実装、動作検証、コミット、レビュー、直し）は、[requirement.md](requirement.md) と同じ。実装者、検証役、レビュー役は別々の `codex exec` で起こす（検証とレビューは実装と別のエージェント、の決まりは変えない）。

## 動かし方

Bash ツールの `run_in_background: true` で、worktree ごとに 1 つ動かす。終わったら知らせが来る。出力の最後の 1 行を §2 の 2 と同じに判定する。

```
pwsh -NoProfile -File C:/Work/SDEngine/Tools/Invoke-CodexRequirement.ps1 -WorkTree <worktree> -Id <要件 ID> -Note "<補足。無ければ省く>"
```

- 補足に「直す内容」があれば直しから始める（作業ツリーがきれいでも。まとまりの終わりのテストの直しのため）。無ければ、作業ツリーがきれいなら実装から、変更があれば続きとみなして動作検証から始める。
- 補足には、requirement.md と同じに、関係する 00 の要件 ID、docs で決まった答え、続きの指示を書く。
- コミット（本文の `自己解決:`、`レビュー待ち:`、`レビュー済み:` の行）と、状態の欄の書き換え（`Set-PlanStatus.ps1`）は、スクリプトが行う。Codex の sandbox は worktree の外の `.git` に書けないため。
- Codex の返事（JSON）とログは `<worktree>\Build\codex\` に残る。返事の形は `impl-schema.json`、`verify-schema.json`、`review-schema.json`。
- エフォートは、実装、直し、レビューが medium、検証が low。
- 利用者の `~/.codex/config.toml` は読まない（`--ignore-user-config`。Fast の段、プラグインと MCP のツールの定義で枠を余計に使うため）。モデルの名前だけを config から借りる。
- 同じスクリプトの中の直し（検証の FAIL、レビューの指摘）は、実装者のセッションを `codex exec resume` で続けて使い、作業の計画とコードを読み直さない。検証役とレビュー役は、別のエージェントの決まりのため、毎回新しく起こす。
- Codex の sandbox の中では MSBuild の FileTracker がアクセス拒否（MSB4018）で落ちるため、スクリプトが環境変数 `TrackFileAccess=false` を設定する（プロジェクトのファイルは変えない）。差分ビルドが効きにくくなる。
- Codex の利用上限に当たると、ログに `usage limit` と再開の時刻が出て、スクリプトは例外で止まる。変更は作業ツリーに残るので、時刻を過ぎてから補足に「直す内容」を書いて動かし直す。
- 返事が「判断が要る」なら、変更は作業ツリーに残っている。§2 の 2 と同じに docs で答えを探し、決まれば `-Note "続き: 直す内容: ..."` で同じ要件をもう一度動かす。
- スクリプトが例外で止まったら（codex の失敗、検証役が作業ツリーを変えた、など）、出力の最後の行とログのパスを見て、同じ要件で動かし直す（2 回まで）。

## まとまりの終わり

まとまりの終わりのテスト（`Run-Tests.ps1`）、マージ、画像の承認の依頼（D-TST-26）は、SKILL.md の §3 のまま進める役が行う。テストが落ちたら、関係する要件を `-Note "続き: 直す内容: <落ちた項目と証拠>"` で動かす。

## ローカルの LLM に任せる軽い作業

コメントの直し（D-ENG-77 の形）と、テストのログの失敗の行の要約は、ローカルの LLM（Ollama の `nemotron-3-nano`）に任せる。Ollama が `localhost:11434` で動いていること。

- ログの要約（読むだけ）:
  ```
  rg -n -C 3 -m 20 "error|FAIL|failed|Exception" <worktree>/Build/test-log.txt | codex exec --oss --local-provider ollama -m nemotron-3-nano -s read-only --skip-git-repo-check "次のテストのログの抜き出しから、失敗したテストの名前と原因の行を、日本語の箇条書きで 10 行以内にまとめる。"
  ```
- コメントの直し: `codex exec --oss --local-provider ollama -m nemotron-3-nano -C <worktree> -s workspace-write -` に、直すファイルと直し方を標準入力で渡す。直したあとのビルドと単体テストは、進める役が絞って回す（D-PH-60 と同じ）。コードの動きを変える作業は任せない。
