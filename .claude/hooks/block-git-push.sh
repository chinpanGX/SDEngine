#!/usr/bin/env bash
# PreToolUse のフック: Bash と PowerShell のツールから git push を止める（D-PH-75）。
# settings.json の deny は、コマンドの先頭の "git push*" にしか当たらないので、
# "cd x && git push" や "git -c k=v push" の形もここで止める。
# "git commit -m 'push ...'" は、push がサブコマンドでないので止めない。
# pwsh を起こさず bash と grep と sed だけで判定する（呼び出しのたびの起動を軽くするため）。
raw=$(cat)
[ -z "$raw" ] && exit 0
# tool_input.command の値だけを取り出す（jq が無いため sed で読む）。
cmd=$(printf '%s' "$raw" | sed -n 's/.*"command"[[:space:]]*:[[:space:]]*"\(\([^"\\]\|\\.\)*\)".*/\1/p')
[ -z "$cmd" ] && exit 0
# JSON の改行とタブのエスケープを空白にする（改行のあとの git を \b で拾うため）。
cmd=$(printf '%s' "$cmd" | sed 's/\\[nrt]/ /g')
if printf '%s' "$cmd" | grep -Eq '\bgit([[:space:]]+-[Cc][[:space:]]+[^[:space:]]+|[[:space:]]+--?[^[:space:]]+)*[[:space:]]+push\b'; then
  echo 'git push is not allowed from Claude Code in this repository. Ask the user to push.' >&2
  exit 2
fi
exit 0
