---
name: security-scan
description: まとまりのブランチの変更を、Claude Security のプラグインのシェル版でスキャンし、見つかったものをタスクにする（D-PH-91）。Tools/Invoke-SecurityScan.ps1 を動かす。「脆弱性をスキャンして」「セキュリティのスキャンをして」と言われたとき、または /security-scan と呼ばれたとき、/run-plan のまとまりの終わりに使う。
argument-hint: "[worktree の絶対パス（省略すると C:\\Work\\SDEngine）]"
---

# security-scan: まとまりの変更の脆弱性をスキャンする

`Tools/Invoke-SecurityScan.ps1` を動かす。処理はスクリプトにある。このスキルは、呼び方と、結果の読み方だけを決める。

引数: `$ARGUMENTS`

## 動かし方

1. スキャンは数分から数十分かかる。そのため、Bash か PowerShell のツールの `run_in_background` で動かす。終わると、知らせが来る。待つあいだに、ほかの作業を進めてよい。

   ```powershell
   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Invoke-SecurityScan.ps1 -WorkTree <worktree>
   ```

2. 知らせが来たら、出力の最後の行 `SECURITY_SCAN <語>` だけを読む。報告の全文は読まない。
   - `SKIP`: 攻撃を受けうる場所に触る変更が無い。何もしない。
   - `DONE findings=<数> tasks=<数> report=<フォルダ>`: 見つかったものは、`work/タスク/未着手/` の「脆弱性を直す: ...」のタスクになっている。直し方は、定期テストの FAIL と同じ（`/run-plan` の §0 の 6）。
   - `FAIL`、`BAD_START`: 理由を報告する。同じ引数で 1 回だけやり直す。

## 決まり

- `--yes` は、スクリプトが付ける。利用者が、`/run-plan` のスキャンの時間とトークンを毎回了承すると決めたため（D-PH-91）。
- Windows では、プラグインのサンドボックスが使えない。スキャンの Claude Code は、利用者の権限と auto モードで動く。スキャンするのは、このリポジトリの worktree だけにする。ほかのリポジトリや、外から取ってきたコードをスキャンしない。
- スキャンの範囲は、攻撃を受けうる場所のうち、変更が触る所だけ（スクリプトの `-Surface`）。範囲を広げるときは、スクリプトの `-Surface` の既定を変える。
- パッチを作るジョブ（Suggest patches）は使わない。直しは、実装者が行う。
