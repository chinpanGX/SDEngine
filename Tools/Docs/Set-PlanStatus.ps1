# 実装計画（work/実装計画/）の、1 つの要件の状態の欄を書き換え、補足に 1 文を足す。まとまりのファイルを読まずに済ませるため。
# 実行: pwsh -NoProfile -File Tools/Docs/Set-PlanStatus.ps1 -Id <要件 ID> -Status <状態> [-Note <補足に足す文>] [-Root <リポジトリのフォルダ>]
#   -Status: 未着手 / 実装済み・未検証 / 検証済み / 承認済み（README の「状態の欄」）
#   -Note: 補足の欄の終わりに足す（今の補足とリンクは残す）。表が崩れないよう「|」は「｜」にする
#   -Root: 前の呼び方のために受け取るが使わない（状態の欄は main の work/ の 1 か所だけ）
# 書き換えたファイルは work リポジトリにすぐコミットする。書き換えた行の要件 ID と、前と後の状態だけを出す。要件が 1 行に決まらなければ、何も書かずにエラーで終わる。
param(
    [Parameter(Mandatory = $true)][string]$Id,
    [Parameter(Mandatory = $true)][ValidateSet('未着手', '実装済み・未検証', '検証済み', '承認済み')][string]$Status,
    [string]$Note = '',
    [string]$Root = ''
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'DocsLib.ps1')

# 状態の欄は work/ の 1 か所だけにある。-Root は前の呼び方のために受け取るが使わない。
$planDir = Join-Path (Get-WorkRoot) '実装計画'
if (-not (Test-Path -LiteralPath $planDir)) { throw "実装計画のフォルダが無い: $planDir" }

# 並列のエージェントが同じファイルを読み書きし合わないよう、読んでからコミットするまでを PC 全体のロックで囲む
$mutex = [System.Threading.Mutex]::new($false, 'Global\SDEngine-SetPlanStatus')
try { $null = $mutex.WaitOne() } catch [System.Threading.AbandonedMutexException] { }  # 前の持ち主が落ちても取れている
try {
    $states = @('未着手', '実装済み・未検証', '検証済み', '承認済み')
    $rowRe = '^(?<head>\|\s*[^|]*?\s*\|\s*' + [regex]::Escape($Id) + '\s*\|[^|]*\|)\s*(?<note>[^|]*?)\s*\|\s*(?<state>' + ($states -join '|') + ')\s*\|\s*$'

    $hits = @()
    foreach ($f in (Get-PlanGroupFiles $planDir)) {
        $lines = Read-DocLines $f.FullName
        for ($i = 0; $i -lt $lines.Count; $i++) {
            if ($lines[$i] -match $rowRe) { $hits += [pscustomobject]@{ File = $f; Index = $i } }
        }
    }
    if ($hits.Count -ne 1) { throw "要件 $Id の行が $($hits.Count) 個ある（1 個のはず）。" }

    $file = $hits[0].File.FullName
    $text = [System.IO.File]::ReadAllText($file, $script:Utf8)
    if (-not $text) { throw "読めなかった: $file" }
    $lines = $text -split "`n"
    $line = $lines[$hits[0].Index]
    $null = $line -match $rowRe
    $old = $Matches.state
    $newNote = $Matches.note
    if ($Note) {
        $add = ($Note -replace '\|', '｜' -replace '\r?\n', ' ').Trim()
        $newNote = if ($newNote) { "$newNote $add" } else { $add }
    }
    $lines[$hits[0].Index] = "$($Matches.head) $newNote | $Status |"
    $out = $lines -join "`n"
    if (-not $out) { throw '書き込む中身が空。' }
    if ($out -eq $text) { Write-Output "$Id`: 変わらない（$Status）"; return }
    [System.IO.File]::WriteAllText($file, $out, $script:Utf8)

    # work/ は別リポジトリなので、worktree のコミットには入らない。書き換えたファイルだけを、すぐ work にコミットする（ほかの未コミットの変更は巻き込まない）。
    $work = Get-WorkRoot
    $rel = Get-RelPath $work $file
    $msg = "状態: $Id を $Status にした" + $(if ($Note) { "`n`n$Note" } else { '' })
    for ($try = 1; ; $try++) {
        & git -C $work commit -q -m $msg -- $rel
        if ($LASTEXITCODE -eq 0) { break }
        # ほかのコミット（利用者の手のコミットなど）と重なると index.lock で落ちるので、そのときだけ少し待ってやり直す
        if ($try -ge 5 -or -not (Test-Path -LiteralPath (Join-Path $work '.git/index.lock'))) { throw "work へのコミットに失敗した: $rel" }
        Start-Sleep -Seconds 2
    }

    Write-Output "$Id`: $old → $Status（work/$rel）"

    # まとまりの全要件が済んだら 完了/ に、済んでいない要件が戻ったら 未完了/ に移す
    & (Join-Path $PSScriptRoot 'Sync-PlanFolders.ps1')
}
finally { $mutex.ReleaseMutex() }
