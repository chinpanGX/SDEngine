# 要件 1 件の流れ（実装、動作検証、コミット、レビュー、直し）を Codex CLI で進める（D-PH-61）。
#
#   pwsh -NoProfile -File C:\Work\SDEngine\Tools\Invoke-CodexRequirement.ps1 -WorkTree <worktree> -Id <要件 ID> [-Note <補足>]
#
# 手順は .claude/skills/run-plan/requirement.md と同じ。実装者、検証役、レビュー役は別々の codex exec で起こす。
# コミットと状態の欄の書き換えは、このスクリプトが行う（Codex の sandbox は worktree の外の .git に書けないため）。
# 補足に「直す内容」があれば直しから始める。無ければ、作業ツリーがきれいなら実装から、変更があれば動作検証から始める。
# Codex の返事とログは <worktree>\Build\codex\ に残る。
# 出力の最後の 1 行: <ID> | 検証済み / 実装済み・未検証 / 判断が要る / 止めた | <コミット / なし> | <要約>
param(
    [Parameter(Mandatory = $true)][string]$WorkTree,
    [Parameter(Mandatory = $true)][string]$Id,
    [string]$Note = 'なし'
)
$ErrorActionPreference = 'Stop'
$Skill = 'C:\Work\SDEngine\.claude\skills\run-plan'
$LogDir = Join-Path $WorkTree 'Build\codex'
New-Item -ItemType Directory -Force $LogDir | Out-Null
$Utf8 = [System.Text.UTF8Encoding]::new($false)
# codex の入出力は UTF-8。既定の CP932 で読むとログが文字化けする。
[Console]::OutputEncoding = $Utf8
$OutputEncoding = $Utf8
# Codex の sandbox の中では MSBuild の FileTracker がアクセス拒否で落ちる（MSB4018）。環境変数で MSBuild のプロパティとして渡し、追跡を切る。
$env:TrackFileAccess = 'false'
# 利用者の config.toml は読まない（Fast の段、プラグインと MCP のツールの定義で、枠を余計に使うため）。モデルの名前だけ借りる。
$Model = (Select-String -Path (Join-Path $HOME '.codex\config.toml') -Pattern '^model\s*=\s*"(.+)"' -ErrorAction SilentlyContinue | Select-Object -First 1).Matches.Groups[1].Value
# Windows では elevated の sandbox を指定しないと、workspace-write が read-only に落ちる。
$Base = @('--ignore-user-config', '-c', 'windows.sandbox="elevated"') + $(if ($Model) { @('-m', $Model) } else { @() })
# 実装者のセッション。直しは同じセッションを続きで使い、作業の計画とコードを読み直さない。
$script:ImplSession = $null
$Common = @"
必ず $WorkTree で作業し、C:\Work\SDEngine（main）には書き込まない（読むのと Tools、docs/tools のスクリプトを呼ぶのはよい）。
git の commit、checkout、stash、push はしない。コミットは呼び出し元のスクリプトが行う。
手順に「サブエージェント」「background」「ターンを終えない」とあるのは Claude 向けの決まりなので、自分で前面で行う。
テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制で通さない。返事は日本語。
"@

function Invoke-Codex([string]$Step, [string]$Sandbox, [string]$Effort, [string]$Schema, [string]$Prompt, [string]$Resume) {
    $n = @(Get-ChildItem $LogDir -Filter "$Id-$Step-*.json" -ErrorAction SilentlyContinue).Count + 1
    $out = Join-Path $LogDir "$Id-$Step-$n.json"
    $log = Join-Path $LogDir "$Id-$Step-$n.log"
    Write-Host "codex $Step $n 開始 $(Get-Date -Format HH:mm)$(if ($Resume) { "（続き $Resume）" })"
    $opts = $Base + @('-c', "model_reasoning_effort=$Effort", '--output-schema', (Join-Path $Skill $Schema), '-o', $out)
    if ($Resume) {
        # resume は -C、-s、--add-dir を持たないので、作業場所と sandbox を設定で渡す。
        $a = @('exec', 'resume') + $opts + @('-c', "sandbox_mode=`"$Sandbox`"", '-c', "sandbox_workspace_write.writable_roots=['$env:TEMP']", $Resume, '-')
    } else {
        $dirs = if ($Sandbox -eq 'workspace-write') { @('--add-dir', $env:TEMP) } else { @() }
        $a = @('exec', '-C', $WorkTree, '-s', $Sandbox) + $dirs + $opts + @('-')
    }
    Push-Location $WorkTree
    try { ($Prompt + "`n" + $Common) | codex @a *> $log } finally { Pop-Location }
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $out)) { throw "codex $Step が失敗した（$log）" }
    $json = Get-Content $out -Raw -Encoding utf8 | ConvertFrom-Json
    $session = (Select-String -Path $log -Pattern 'session id: (\S+)' | Select-Object -First 1).Matches.Groups[1].Value
    Write-Host "codex $Step $n 終了 $(Get-Date -Format HH:mm) → $out"
    return @{ Json = $json; Path = $out; Session = $session }
}

function Get-TreeState { ((git -C $WorkTree status --porcelain) -join "`n") + (git -C $WorkTree diff | Out-String) }

function Invoke-Verify([string]$Previous) {
    $before = Get-TreeState
    $extra = ''
    if ($Previous) {
        $files = (git -C $WorkTree diff --name-only HEAD) -join ', '
        $extra = "前の結果: $Previous 。直しが触ったファイル: $files 。FAIL だった条件と、直しが触ったファイルに関係する条件のテストだけを実行し、ほかの PASS は「PASS（前の結果）」と書く（D-PH-51）。"
    }
    $r = Invoke-Codex 'verify' 'workspace-write' 'low' 'verify-schema.json' @"
あなたは動作検証の担当。要件 ID: $Id 、worktree: $WorkTree 。
作業の計画 $WorkTree\docs\実装計画\<番号>_<名前>\$Id.md の「動作検証」の節と、計画が指す仕様書のその要件の受け入れ条件、docs\development-rules.md の §2.1〜§2.2 だけを読む（rg -n で節を探し、全体を読まない）。
全体のテスト（Run-Tests.ps1、RunTests.bat）は回さない。docs\rules\build-and-test.md の「絞り方」で、関係するプロジェクトのビルド（pwsh -NoProfile -File $WorkTree\Tools\sd.ps1 build -Project <名前>）と、受け入れ条件にあるテストだけを Debug で実行する（doctest は -tc/-ts、xUnit と UI 自動化は --filter）。画像テストは回さない。L2 の画像が要る条件は「未検証」でよい。
ファイルは変えない。受け入れ条件ごとに PASS / FAIL / 未検証 と、証拠（テスト名、ログの該当行）を短く返す。$extra
"@
    if ((Get-TreeState) -ne $before) { throw '検証役が作業ツリーを変えた' }
    return $r
}

function Invoke-Implementer([string]$Kind, [string]$Detail) {
    if ($script:ImplSession) {
        # 同じ実装者の続き。手順と作業の計画は読んだあとなので、直す内容だけを渡す。
        $r = Invoke-Codex $Kind 'workspace-write' 'medium' 'impl-schema.json' @"
続き。種類: $Kind
補足: $Detail
前と同じ手順で直し、最後の返事は同じ JSON の形で返す。
"@ $script:ImplSession
    } else {
        $r = Invoke-Codex $Kind 'workspace-write' 'medium' 'impl-schema.json' @"
$Skill\implementer.md を読み、その手順に従う。あなたは実装者。
種類: $Kind
要件 ID: $Id
worktree: $WorkTree
補足: $Detail
下調べ（Build\brief\$Id.md）が無ければ、作業の計画と触るコードを自分で調べる。
最後の返事は、手順の「報告」の中身を渡した JSON の形で返す。summary はコミットの 1 行目にする文（何をしたか。日本語）。
"@
    }
    if ($r.Session) { $script:ImplSession = $r.Session }
    return $r
}

function New-Commit([string[]]$Lines, [switch]$Empty) {
    $msg = Join-Path $LogDir "$Id-commit-msg.txt"
    [System.IO.File]::WriteAllText($msg, ($Lines -join "`n") + "`n", $Utf8)
    git -C $WorkTree add -A
    if ($Empty) { git -C $WorkTree commit -q --allow-empty -F $msg } else { git -C $WorkTree commit -q -F $msg }
    if ($LASTEXITCODE -ne 0) { throw 'git commit が失敗した' }
    return (git -C $WorkTree rev-parse --short HEAD)
}

function Set-Status([string]$Status, [string]$StatusNote) {
    $a = @('-NoProfile', '-File', 'C:\Work\SDEngine\docs\tools\Set-PlanStatus.ps1', '-Root', $WorkTree, '-Id', $Id, '-Status', $Status)
    if ($StatusNote) { $a += @('-Note', $StatusNote) }
    pwsh @a
}

function Format-Verify($v) { ($v.Json.conditions | ForEach-Object { "$($_.condition): $($_.result)" }) -join ' / ' }

function Exit-Line([string]$State, [string]$Commit, [string]$Summary) {
    Write-Output "$Id | $State | $Commit | $Summary"
    exit 0
}

# 実装と、検証が通るまでの直し。同じ失敗が 3 回続いたら作りかけにする（requirement.md 手順 4）。
function Complete-Work([string]$Kind, [string]$Detail, [ref]$Summary, [ref]$SelfResolved) {
    $failCount = 0
    $previous = $null
    while ($true) {
        if ($Kind) {
            $impl = Invoke-Implementer $Kind $Detail
            if ($impl.Json.stops.Count -gt 0) { Exit-Line '判断が要る' 'なし' ($impl.Json.stops -join ' / ') }
            if ($impl.Json.result -eq '途中で止めた') { Exit-Line '止めた' 'なし' "実装者が途中で止めた（$($impl.Path)）" }
            if (-not $Summary.Value) { $Summary.Value = $impl.Json.summary }
            $SelfResolved.Value += @($impl.Json.self_resolved)
        }
        $v = Invoke-Verify $previous
        if ($v.Json.result -ne 'FAIL') { return $v }
        $failCount++
        if ($failCount -ge 3) {
            Set-Status '実装済み・未検証' "直せなかった: 動作検証の FAIL が 3 回続いた（$(Format-Verify $v)）。"
            $c = New-Commit @("作りかけ: $Id", '', "要件: $Id", "検証: $(Format-Verify $v)", "レビュー待ち: $Id")
            Exit-Line '実装済み・未検証' $c '直せなかった: 動作検証の FAIL が 3 回続いた'
        }
        $Kind = 'fix'
        $Detail = "動作検証の FAIL を直す。結果の JSON: $($v.Path)"
        $previous = $v.Path
    }
}

$summary = $null
$selfResolved = @()
$dirty = [bool](git -C $WorkTree status --porcelain)
# まとまりの終わりのテストの直しは、作業ツリーがきれいなまま始まるので、「直す内容」を先に見る。
if ($Note -match '直す内容') { $kind = 'fix'; $detail = $Note }
elseif (-not $dirty) { $kind = 'impl'; $detail = $Note }
else { $kind = $null; $detail = $Note; $summary = "$Id を作った（続き）" }

$v = Complete-Work $kind $detail ([ref]$summary) ([ref]$selfResolved)
$state = if ($v.Json.result -eq 'PASS') { '検証済み' } else { '実装済み・未検証' }
Set-Status $state "検証: $(Format-Verify $v)"
$body = @('', "要件: $Id", "検証: $(Format-Verify $v)") + @($selfResolved | Where-Object { $_ } | ForEach-Object { "自己解決: $_" }) + @("レビュー待ち: $Id")
$commit = New-Commit (@($summary) + $body)

# レビュー。重大・要修正があれば直して再レビュー。往復は 2 回まで（requirement.md 手順 6）。
$review = Invoke-Codex 'review' 'read-only' 'medium' 'review-schema.json' @"
$Skill\reviewer.md を読み、その手順に従う。あなたはレビュー役。
要件 ID: $Id
worktree: $WorkTree
範囲: Base=$commit~1 Head=$commit
動作検証の結果: $(Format-Verify $v)
"@
for ($round = 1; $true; $round++) {
    $must = @($review.Json.findings | Where-Object { $_.severity -in @('重大', '要修正') })
    $minor = @($review.Json.findings | Where-Object { $_.severity -eq '軽微' } | ForEach-Object { "残した指摘: $($_.file):$($_.line) $($_.summary)" })
    if ($must.Count -eq 0) {
        if ($round -eq 1) { $c = New-Commit (@("レビューした: $Id", '', "レビュー済み: $Id") + $minor) -Empty }
        else { $c = New-Commit (@("レビューの指摘を直した: $Id", '', "レビュー済み: $Id", "検証: $(Format-Verify $v)") + $minor) }
        Exit-Line $state $c $summary
    }
    if ($round -gt 2) {
        Set-Status '実装済み・未検証' 'レビューの指摘が残った。'
        $left = $must | ForEach-Object { "残した指摘: $($_.severity) $($_.file):$($_.line) $($_.summary)" }
        $c = New-Commit (@("レビューの指摘を直した: $Id", '', "レビュー済み: $Id", "検証: $(Format-Verify $v)") + $left)
        Exit-Line '実装済み・未検証' $c "レビューの指摘が残った（$($review.Path)）"
    }
    $since = git -C $WorkTree rev-parse HEAD
    $v = Complete-Work 'fix' "レビューの指摘を直す。重大と要修正を直す（軽微は直さなくてよい）。指摘の JSON: $($review.Path)" ([ref]$summary) ([ref]$selfResolved)
    $prev = ($must | ForEach-Object { "$($_.severity) $($_.file):$($_.line) $($_.summary)" }) -join ' / '
    $review = Invoke-Codex 'review' 'read-only' 'medium' 'review-schema.json' @"
$Skill\reviewer.md を読み、その手順に従う。あなたはレビュー役。これは再レビュー。
要件 ID: $Id
worktree: $WorkTree
範囲: Since=$since
動作検証の結果: $(Format-Verify $v)
前のレビューの重大・要修正: $prev
"@
}
