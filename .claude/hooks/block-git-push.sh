#!/usr/bin/env bash
# PreToolUse のフック: Bash と PowerShell のツールから、main への push と危ない push を止める。
# main 以外のブランチへの、押し先を書いた push だけを許す。
# 止めるもの: main、HEAD:main、refs/heads/main への push。押し先を書かない push（引数なし、リモートだけ）。
#   --force、-f、--force-with-lease、+ の付いた push。--all、--mirror の push。
#   押し先が HEAD（今のブランチが main かを知れない）、ブランチを消す push、タグの push、
#   $ や * を含む引数（中身をここで知れない）、許す一覧に無いオプション。
#   引用符の中の "git ... push"（bash -c や、コミットのメッセージ）。中で実行されるかを知れないので、形を問わず止める。
# settings.json の deny は、コマンドの先頭からの形にしか当たらないので、
# "cd x && git push" や "git -c k=v push" の形もここで判定する。
# pwsh を起こさず bash と grep と sed だけで判定する（呼び出しのたびの起動を軽くするため）。
export LC_ALL=C
set -f
raw=$(cat)
[ -z "$raw" ] && exit 0
# tool_input.command の値だけを取り出す（jq が無いため sed で読む）。値は JSON のエスケープのまま。
cmd=$(printf '%s' "$raw" | sed -n 's/.*"command"[[:space:]]*:[[:space:]]*"\(\([^"\\]\|\\.\)*\)".*/\1/p')
[ -z "$cmd" ] && exit 0
# 下の 1 文字ずつの読みは長いコマンドで秒の単位になるので、git と push が同じ行に無いコマンドはすぐ通す。
# 行の継ぎ（bash の \ と PowerShell の ` の直後の改行）は、先に 1 行につなぐ。
case "$cmd" in *push*) ;; *) exit 0 ;; esac
printf '%s' "$cmd" | sed -e 's/\\\\\\n/ /g' -e 's/`\\n/ /g' -e 's/\\[nr]/\n/g' | grep -q 'git.*push' || exit 0

block() {
  echo "git push to main (or without an explicit non-main branch) is not allowed from Claude Code. Ask the user to push. ($1)" >&2
  exit 2
}

# push の引数を判定する。オプションは許す一覧のものだけを通す。
check_push() {
  local a remote='' refs=0 opts=1 skip=0 src dst
  for a in "$@"; do
    if ((skip)); then skip=0; continue; fi
    if ((opts)); then
      case "$a" in
        --) opts=0; continue ;;
        -u|--set-upstream|-v|--verbose|-q|--quiet|--progress|--no-progress|--porcelain|-n|--dry-run) continue ;;
        -*) block "option $a" ;;
      esac
    fi
    # リダイレクト（> out.txt、2>）は押し先ではない。
    if [[ $a =~ ^[0-9]*[\<\>] ]]; then
      [[ $a =~ ^[0-9]*[\<\>]+$ ]] && skip=1
      continue
    fi
    case "$a" in *'$'*|*'*'*|+*) block "refspec $a" ;; esac
    if [[ -z $remote ]]; then remote=$a; continue; fi
    refs=1
    if [[ $a == *:* ]]; then
      src=${a%%:*}
      dst=${a#*:}
      [[ -z $src ]] && block "delete $a"
    else
      dst=$a
    fi
    case "$dst" in
      main|refs/heads/main|HEAD|@|refs/heads/HEAD|tag|refs/tags/*|tags/*|*:*) block "destination $dst" ;;
    esac
  done
  ((refs)) || block "no destination"
}

# 1 つの区切りの中の git を探し、サブコマンドが push なら引数を判定する。
check_segment() {
  local -a t
  local n i j
  read -ra t <<< "$1"
  n=${#t[@]}
  for ((i = 0; i < n; i++)); do
    case "${t[i]}" in git|git.exe|*/git|*/git.exe|*\\git|*\\git.exe) ;; *) continue ;; esac
    j=$((i + 1))
    while ((j < n)); do
      case "${t[j]}" in
        -C|-c|--git-dir|--work-tree|--namespace|--config-env) j=$((j + 2)) ;;
        -*) j=$((j + 1)) ;;
        *) break ;;
      esac
    done
    ((j < n)) || continue
    [[ ${t[j]} == push ]] || continue
    check_push "${t[@]:j+1}"
  done
}

# JSON のエスケープを戻しながら、引用符の外を ; && || | & 改行 ( ) { } ` で区切る。
# 引用符の中の空白は _ にして、1 つの引数のままにする。引用符の中の文字は quoted にも集める。
segs=()
seg=''
quoted=''
q=''
esc=0
n=${#cmd}
i=0
while ((i < n)); do
  c=${cmd:i:1}
  i=$((i + 1))
  if [[ $c == '\' ]]; then
    e=${cmd:i:1}
    i=$((i + 1))
    case "$e" in
      n|r) c=$'\n' ;;
      t) c=' ' ;;
      u)
        h=${cmd:i:4}
        i=$((i + 4))
        if [[ $h =~ ^00[0-7][0-9A-Fa-f]$ ]]; then printf -v c "\\x${h:2:2}"; else c='?'; fi
        ;;
      *) c=$e ;;
    esac
  fi
  if ((esc)); then
    esc=0
    if [[ -n $q ]]; then
      quoted+=$c
      [[ $c == [[:space:]] ]] && c='_'
      seg+=$c
    elif [[ $c == $'\n' ]]; then
      seg+=' '
    else
      seg+="\\$c"
    fi
    continue
  fi
  if [[ $q == "'" ]]; then
    if [[ $c == "'" ]]; then q=''; quoted+=$'\n'; continue; fi
    quoted+=$c
    [[ $c == [[:space:]] ]] && c='_'
    seg+=$c
    continue
  fi
  if [[ $q == '"' ]]; then
    if [[ $c == '"' ]]; then q=''; quoted+=$'\n'; continue; fi
    if [[ $c == '\' ]]; then esc=1; continue; fi
    quoted+=$c
    [[ $c == [[:space:]] ]] && c='_'
    seg+=$c
    continue
  fi
  case "$c" in
    "'"|'"') q=$c ;;
    '\') esc=1 ;;
    ';'|'&'|'|'|$'\n'|'('|')'|'{'|'}'|'`') segs+=("$seg"); seg='' ;;
    *) seg+=$c ;;
  esac
done
segs+=("$seg")

if printf '%s' "$quoted" | grep -Eq '\bgit([[:space:]]+-[Cc][[:space:]]+[^[:space:]]+|[[:space:]]+--?[^[:space:]]+)*[[:space:]]+push\b'; then
  block "git push inside quotes"
fi
for s in "${segs[@]}"; do
  check_segment "$s"
done
exit 0
