#!/usr/bin/env bash
# PreToolUse のフック: Bash と PowerShell のツールから定期テストを起動させない。
# 定期テストは、タスク スケジューラが平日 11:00 に起動する回だけにする（利用者の決定）。
# タスク スケジューラの回は Claude Code を通らないので、このフックでは止まらない。
# スクリプトの実行と、スケジューラのタスクの手での起動だけを止める。
# ファイルを読む、探す、git で扱うコマンド（grep、git log など）は止めない。
# pwsh を起こさず bash と grep と sed だけで判定する（呼び出しのたびの起動を軽くするため）。
raw=$(cat)
[ -z "$raw" ] && exit 0
# tool_input.command の値だけを取り出す（jq が無いため sed で読む）。
cmd=$(printf '%s' "$raw" | sed -n 's/.*"command"[[:space:]]*:[[:space:]]*"\(\([^"\\]\|\\.\)*\)".*/\1/p')
[ -z "$cmd" ] && exit 0
cmd=$(printf '%s' "$cmd" | sed 's/\\[nrt]/ /g')
# コマンドの名前とスクリプトのあいだは、ASCII の語だけを許す。
# コミットのメッセージなどの日本語の文で、スクリプトの名前を書いただけの形を止めないため。
args='([[:space:]]+[-A-Za-z0-9_./\\:"'"'"'=]+)*[[:space:]]+[\\"'"'"']*'
# pwsh -File ...、Start-Process pwsh ...、& ...、コマンドの先頭での直の呼び出し。
run_script="(\\b(pwsh|powershell|PowerShell)(\\.exe)?${args}[^[:space:];&|]*|(^|[;&|][[:space:]]*)(&[[:space:]]*)?[^[:space:];&|]*)Run-ScheduledTests\\.ps1"
# schtasks /run と Start-ScheduledTask で、スケジューラのタスクを手で起動する形。
run_task="(\\bschtasks(\\.exe)?([[:space:]]+[^[:space:]]+)*[[:space:]]+/[Rr][Uu][Nn]${args}|\\bStart-ScheduledTask${args})SDEngine scheduled tests"
if printf '%s' "$cmd" | grep -Eq "$run_script|$run_task"; then
  echo 'Scheduled tests run only from Task Scheduler (weekdays 11:00). Do not start Run-ScheduledTests.ps1 or the scheduled task from Claude Code. Wait for the next run, or ask the user.' >&2
  exit 2
fi
exit 0
