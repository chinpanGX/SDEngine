# Tools/Docs/Sync-PlanFolders.ps1 を、一時フォルダに作った小さな work で動かし、次を確かめる。
#   - 全行が済んだまとまり（ファイルとフォルダ）が 実装計画/完了/ に移り、済んでいないものは 未完了/ に残る
#   - 1次情報/ と 1次情報/草案/ と 実装計画/ の中の、移したものへのリンクが直る（# の見出しも残る）
#   - コミットに、移したものと直したものと生成物だけが入り、利用者のほかの未コミットの変更は残る
# 本物の work/ には触らない。
# 実行: pwsh -NoProfile -File Tests/Check-SyncPlanFolders.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
$utf8 = [System.Text.UTF8Encoding]::new($false)
$sync = Join-Path (Split-Path -Parent $PSScriptRoot) 'Tools/Docs/Sync-PlanFolders.ps1'
$work = Join-Path ([System.IO.Path]::GetTempPath()) ("sync-plan-check-" + [guid]::NewGuid().ToString('N'))
$errors = [System.Collections.Generic.List[string]]::new()

function Write-Doc([string]$Rel, [string]$Text) {
    $path = Join-Path $work $Rel
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path)
    [System.IO.File]::WriteAllText($path, $Text, $utf8)
}
function Read-Doc([string]$Rel) { [System.IO.File]::ReadAllText((Join-Path $work $Rel), $utf8) }
function Assert-True([bool]$Ok, [string]$Message) { if (-not $Ok) { $errors.Add($Message) } }

try {
    $null = New-Item -ItemType Directory -Path $work
    $hooks = Join-Path $work '.nohooks'
    $null = New-Item -ItemType Directory -Path $hooks
    & git -C $work init -q -b main
    & git -C $work config user.name check
    & git -C $work config user.email check@example.invalid
    & git -C $work config core.hooksPath $hooks
    & git -C $work config core.quotepath false
    & git -C $work config core.autocrlf false

    $table = "| 機能名 | 作業の計画 | 補足 | ID | 状態 |`n|---|---|---|---|---|`n"
    Write-Doc '実装計画/未完了/01_済み.md' ($table + "| A | [計画](01_済み/FR-A.md) | | FR-A | 検証済み |`n| B | | | FR-B | 承認済み |`n")
    Write-Doc '実装計画/未完了/01_済み/FR-A.md' "[まとまり](../01_済み.md)`n"
    Write-Doc '実装計画/未完了/02_途中.md' ($table + "| C | | | FR-C | 未着手 |`n")
    Write-Doc '実装計画/未完了/00_全体.md' ($table + "| Z | | | FR-Z | 検証済み |`n")
    Write-Doc '実装計画/README.md' "[済み](未完了/01_済み.md)、[途中](未完了/02_途中.md)`n"
    Write-Doc '1次情報/a.md' "[済み](../実装計画/未完了/01_済み.md)、[計画](../実装計画/未完了/01_済み/FR-A.md#見出し)`n"
    Write-Doc '1次情報/草案/b.md' "[済み](../../実装計画/未完了/01_済み.md)`n"
    Write-Doc '仕様書/基盤/x.md' "| 機能名 | 優先度 | ID |`n|---|---|---|`n| A | 必須 | FR-A |`n"
    & pwsh -NoProfile -File (Join-Path (Split-Path -Parent $sync) 'Update-DocsIndex.ps1') -WorkRoot $work | Out-Null
    & git -C $work add -A
    & git -C $work commit -q -m 初め
    if ($LASTEXITCODE -ne 0) { throw '一時の work の最初のコミットに失敗した' }

    # 利用者のほかの未コミットの変更（コミットに混ざってはいけない）
    Write-Doc '実装計画/未完了/メモ.md' "メモ`n"
    Write-Doc '実装計画/未完了/02_途中.md' ($table + "| C | | 書きかけ | FR-C | 未着手 |`n")
    # まとまりのフォルダの中の、git の外のファイル（まとまりと一緒に移り、コミットされる）
    Write-Doc '実装計画/未完了/01_済み/FR-B.md' "[まとまり](../01_済み.md)`n"

    & pwsh -NoProfile -File $sync -WorkRoot $work | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Sync-PlanFolders.ps1 が失敗した（終了コード $LASTEXITCODE）" }

    Assert-True (Test-Path -LiteralPath (Join-Path $work '実装計画/完了/01_済み.md')) '01_済み.md が 完了/ に無い'
    Assert-True (Test-Path -LiteralPath (Join-Path $work '実装計画/完了/01_済み/FR-A.md')) '01_済み/ が 完了/ に無い'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $work '実装計画/未完了/01_済み.md'))) '01_済み.md が 未完了/ に残った'
    Assert-True (Test-Path -LiteralPath (Join-Path $work '実装計画/未完了/02_途中.md')) '02_途中.md が 未完了/ に無い'
    Assert-True (Test-Path -LiteralPath (Join-Path $work '実装計画/未完了/00_全体.md')) '00_全体.md が 未完了/ に無い'

    $expect = [ordered]@{
        '1次情報/a.md'                 = '[済み](../実装計画/完了/01_済み.md)、[計画](../実装計画/完了/01_済み/FR-A.md#見出し)'
        '1次情報/草案/b.md'            = '[済み](../../実装計画/完了/01_済み.md)'
        '実装計画/README.md'           = '[済み](完了/01_済み.md)、[途中](未完了/02_途中.md)'
        '実装計画/完了/01_済み/FR-A.md' = '[まとまり](../01_済み.md)'
    }
    foreach ($rel in $expect.Keys) {
        $text = Read-Doc $rel
        Assert-True ($text.Contains($expect[$rel])) "リンクが直っていない: $rel → $($text.Trim())"
    }

    $left = @(& git -C $work status --porcelain --untracked-files=all | ForEach-Object { $_.Substring(3) } | Where-Object { $_ -notmatch '^\.nohooks' })
    $want = @('実装計画/未完了/02_途中.md', '実装計画/未完了/メモ.md')
    Assert-True ((($left | Sort-Object) -join ',') -eq ($want -join ',')) "コミットのあとに残った変更が想定と違う: $($left -join ', ')"
    $committed = @(& git -C $work show --name-only --format= HEAD)
    foreach ($c in '1次情報/草案/b.md', '実装計画/完了/01_済み/FR-B.md') {
        Assert-True ($committed -contains $c) "コミットに無い: $c（コミットしたもの: $($committed -join ', ')）"
    }
}
catch {
    $errors.Add("例外: $($_.Exception.Message)")
}
finally {
    if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'OK: Sync-PlanFolders.ps1 がまとまりを移し、1次情報/ と草案のリンクを直し、関係ない変更をコミットしなかった'
exit 0
