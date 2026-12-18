#!/usr/bin/env bash
# PreToolUse のフック: Bash と PowerShell のツールから、main への push と危ない push を止める。
# main 以外のブランチへの、押し先を書いた push だけを許す。
# 止めるもの: main、HEAD:main、main で終わる ref（refs/heads/main、heads/main）への push。
#   git が短い名前を remote の ref と照らして補うので、完全一致では足りない。
#   押し先を書かない push（引数なし、リモートだけ）。引用符の外の \ と ` を含む引数（シェルが外したあとの形を知れない）。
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
# シェルは pu\sh、pu`sh、pu"sh" を push にするので、\ と ` と引用符を除いた形で探す。
# JSON の \\（\ そのもの）は先に印に置き換える。C:\repo の \r を改行と取り違えると、git と push が別の行に分かれるため。
flat=${cmd//'\\'/$'\x01'}
flat=${flat//'\r'/}
flat=${flat//$'\x01\\n'/}
flat=${flat//'`\n'/}
flat=${flat//'\n'/$'\n'}
strip=$'[\x01\\\\`"\']'
flat=${flat//$strip/}
# $ を含む語（pu$@sh、$(echo push)）は、展開のあとで push になりうるので、下の読みに回す。
same_line="git[^"$'\n'"]*(push|[$])"
[[ $flat =~ $same_line ]] || exit 0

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
    # \ と ` はシェルのエスケープで、ma\in も ma`in もシェルが main にする。戻した形をここで知れないので止める。
    case "$a" in *'$'*|*'*'*|*'\'*|*'`'*|+*) block "refspec $a" ;; esac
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
      main|*/main|HEAD|@|refs/heads/HEAD|tag|refs/tags/*|tags/*|*:*) block "destination $dst" ;;
    esac
  done
  ((refs)) || block "no destination"
}

# 1 つの区切りの中の git を探し、サブコマンドが push なら引数を判定する。
check_segment() {
  local -a t
  local n i j w g o sub
  read -ra t <<< "$1"
  n=${#t[@]}
  for ((i = 0; i < n; i++)); do
    # git、オプション、サブコマンドの語は、シェルが外す \ と ` を除いた形でも比べる（g\it、-\C、pu\sh、pu`sh）。
    # パスの \ は残して比べる（C:\tools\git.exe）。
    w=${t[i]//\`/}
    g=${w//\\/}
    case "$w" in
      git|git.exe|*/git|*/git.exe|*\\git|*\\git.exe) ;;
      *) case "$g" in git|git.exe|*/git|*/git.exe) ;; *) continue ;; esac ;;
    esac
    j=$((i + 1))
    while ((j < n)); do
      o=${t[j]//[\\\`]/}
      case "$o" in
        -C|-c|--git-dir|--work-tree|--namespace|--config-env) j=$((j + 2)) ;;
        -*) j=$((j + 1)) ;;
        *) break ;;
      esac
    done
    if ((j >= n)); then
      # オプションの途中で ` に切られたときは、続きが push かを知れない（PowerShell の git -C `x push）。
      ((j > i + 1)) && [[ ${t[n - 1]} == *\` ]] && block "git options cut by backtick"
      continue
    fi
    sub=${t[j]//[\\\`]/}
    # サブコマンドの語が ` で切れて push の頭と同じなら、PowerShell では push になりうる（pu`sh、`push）。
    [[ ${t[j]} == *\` && push == "$sub"* ]] && block "subcommand ${t[j]}"
    [[ $sub == push ]] || continue
    check_push "${t[@]:j+1}"
  done
}

# 引用符と ` を印（\x02）に置き換えた区切りで、git の語とサブコマンドの語を読む。
# シェルは ` ' " $ を外して語を作るので（g`it、$'push'、pu$@sh）、外した形が git と push に当たるのに、
# 語にその文字が残っている区切りは止める。形を 1 つずつ見分けず、読めないものは止める側に倒す。
check_marked() {
  local -a t
  local n i j w g o sub m=$'\x02'
  read -ra t <<< "$1"
  n=${#t[@]}
  for ((i = 0; i < n; i++)); do
    w=${t[i]//[$m\$]/}
    g=${w//\\/}
    case "$w" in
      git|git.exe|*/git|*/git.exe|*\\git|*\\git.exe) ;;
      *) case "$g" in git|git.exe|*/git|*/git.exe) ;; *) continue ;; esac ;;
    esac
    j=$((i + 1))
    while ((j < n)); do
      o=${t[j]//[$m\$\\]/}
      case "$o" in
        -C|-c|--git-dir|--work-tree|--namespace|--config-env) j=$((j + 2)) ;;
        -*) j=$((j + 1)) ;;
        *) break ;;
      esac
    done
    ((j >= n)) && continue
    # サブコマンドの語の $ は、展開のあとの形を知れない（$cmd、pu$@sh、$(echo push)）。
    [[ ${t[j]} == *\$* ]] && block "subcommand with \$"
    sub=${t[j]//[$m\\]/}
    [[ $sub == push ]] || continue
    [[ ${t[i]} == *[$m\$]* || ${t[j]} == *$m* ]] && block "quoted or escaped git push"
  done
}

# JSON のエスケープを戻しながら、引用符の外を ; && || | & 改行 ( ) { } ` で区切る。
# 引用符の中の空白は _ にして、1 つの引数のままにする。引用符の中の文字は quoted にも集める。
segs=()
seg=''
msegs=()
mseg=''
mark=$'\x02'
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
      mseg+=$c
    elif [[ $c == $'\n' ]]; then
      # 語の途中の行の継ぎ（pu\<改行>sh）は、bash では 1 語になる。\ を残して、下の語の判定に渡す。
      if [[ -n $seg && ${seg: -1} != ' ' && -n ${cmd:i:1} && ${cmd:i:1} != ' ' ]]; then seg+='\'; mseg+='\'; else seg+=' '; mseg+=' '; fi
    else
      seg+="\\$c"
      mseg+="\\$c"
    fi
    continue
  fi
  if [[ $q == "'" ]]; then
    if [[ $c == "'" ]]; then q=''; quoted+=$'\n'; mseg+=$mark; continue; fi
    quoted+=$c
    [[ $c == [[:space:]] ]] && c='_'
    seg+=$c
    mseg+=$c
    continue
  fi
  if [[ $q == '"' ]]; then
    if [[ $c == '"' ]]; then q=''; quoted+=$'\n'; mseg+=$mark; continue; fi
    if [[ $c == '\' ]]; then esc=1; continue; fi
    quoted+=$c
    [[ $c == [[:space:]] ]] && c='_'
    seg+=$c
    mseg+=$c
    continue
  fi
  case "$c" in
    "'"|'"') q=$c; mseg+=$mark ;;
    '\') esc=1 ;;
    ';'|'&'|'|'|$'\n'|'('|')'|'{'|'}') segs+=("$seg"); seg=''; msegs+=("$mseg"); mseg='' ;;
    # ` は bash では区切り、PowerShell ではエスケープ。区切ったうえで、前後の語に ` を付けたまま残す。
    # 語から離すと、pu`sh が pu と sh に分かれて、push と分からなくなるため。
    '`') segs+=("$seg\`"); seg='`'; mseg+=$mark ;;
    *) seg+=$c; mseg+=$c ;;
  esac
done
segs+=("$seg")
msegs+=("$mseg")

if printf '%s' "$quoted" | grep -Eq '\bgit([[:space:]]+-[Cc][[:space:]]+[^[:space:]]+|[[:space:]]+--?[^[:space:]]+)*[[:space:]]+push\b'; then
  block "git push inside quotes"
fi
for s in "${msegs[@]}"; do
  check_marked "$s"
done
for s in "${segs[@]}"; do
  check_segment "$s"
done
exit 0
