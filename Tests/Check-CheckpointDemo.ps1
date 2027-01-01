# 続きから始める見本（Checkpoint.scene）が、Editor.Cli の validate に通り、Runtime.exe を起動し直すと、
# 前に保存した位置と数から始まることを確かめる。セーブが壊れていれば、エラーを出さずに初めから始まることも見る。
# スクリプトの DLL は、先に Tools/Build-Scripts.ps1 で作る。
param(
    [string]$BinDir = (Join-Path $PSScriptRoot '..\Build\bin\Debug')
)
$ErrorActionPreference = 'Stop'
# 無いと、コードページ 932 の環境で、ログの日本語が化けて一致しない。
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new()
$START_LOG = 'Checkpoint: 初めから始める$'
$CONTINUE_LOG = 'Checkpoint: 続きから始める 位置 \((\S+), (\S+), (\S+)\) 数 (\d+)$'

$cli = Join-Path $BinDir 'Editor.Cli.exe'
$runtime = Join-Path $BinDir 'Runtime.exe'
$project = (Resolve-Path (Join-Path $PSScriptRoot '..\Samples\Demo')).Path
$work = Join-Path ([System.IO.Path]::GetTempPath()) "sdengine-checkpoint-$PID"
# Runtime.exe は、プロジェクトの外のシーンを開けない。Library/ は Git にもアセットの走査にも入らない。
$scene = Join-Path $project "Library\Checkpoint-$PID.scene"
$dataDir = Join-Path $work 'data'
$save = Join-Path $dataDir 'Saves\Checkpoint.json'

function Invoke-Demo([string]$Name, [int]$Frames) {
    # 警告とエラーのログは標準エラーに出るので、標準出力と合わせて読む。
    $lines = @(& $runtime --scene $scene --project-dir $project --play --frames $Frames --fixed-delta 0.0166667 `
            --persistent-data-dir $dataDir --debug-layer 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    if ($code -ne 0) { throw "${Name}: Runtime.exe が終了コード $code で終わった:`n$(($lines | Select-Object -Last 10) -join "`n")" }
    return $lines
}

function Assert-LineCount([string]$Name, [string[]]$Lines, [string]$Pattern, [int]$Expected) {
    $found = @($Lines | Where-Object { $_ -match $Pattern })
    if ($found.Count -ne $Expected) {
        throw "${Name}: 「$Pattern」の行が $($found.Count) 行（期待は $Expected 行）:`n$(($Lines | Select-Object -Last 20) -join "`n")"
    }
}

function Read-Save([string]$Name, [int]$ExpectedCount) {
    $data = (Get-Content -LiteralPath $save -Raw -Encoding utf8 | ConvertFrom-Json).data
    if (@($data.collected).Count -ne $ExpectedCount) {
        throw "${Name}: セーブの collected が $(@($data.collected).Count) 個（期待は $ExpectedCount 個）"
    }
    return $data
}

try {
    foreach ($file in $cli, $runtime, (Join-Path $project 'Library\ScriptAssemblies\Assembly-Cpp.dll')) {
        if (-not (Test-Path $file)) { throw "ファイルが無い: $file" }
    }
    $json = & $cli validate Assets/Scenes/Checkpoint.scene --project $project
    $code = $LASTEXITCODE
    $result = "$json" | ConvertFrom-Json
    if ($code -ne 0 -or $result.ok -ne $true) {
        throw "validate が通らない（終了コード $code）: $($result.issues | ConvertTo-Json -Compress -Depth 5)"
    }

    New-Item -ItemType Directory -Path $work | Out-Null
    # キーの無い実行で、まっすぐ歩かせる。
    $text = Get-Content -LiteralPath (Join-Path $project 'Assets\Scenes\Checkpoint.scene') -Raw -Encoding utf8
    $pattern = '(?m)^  m_TurnSeconds: 0$'
    $count = [regex]::Matches($text, $pattern).Count
    if ($count -ne 1) { throw "m_TurnSeconds: 0 の行が $count 行ある（期待は 1 行）" }
    Set-Content -LiteralPath $scene -Value ($text -replace $pattern, '  m_TurnSeconds: 1000') -NoNewline -Encoding utf8NoBOM

    $lines = Invoke-Demo '1 回目' 135
    Assert-LineCount '1 回目' $lines '^\[(WARN|ERROR)\]' 0
    Assert-LineCount '1 回目' $lines $START_LOG 1
    $first = Read-Save '1 回目' 2
    if ($first.position.z -lt 0 -or $first.position.z -gt 1) { throw "1 回目: 保存した z が 0 から 1 の外: $($first.position.z)" }

    # 3 つ目は、初めの位置から歩くと、この長さでは届かない。体の位置も戻ったときだけ集まる。
    $lines = Invoke-Demo '2 回目' 90
    Assert-LineCount '2 回目' $lines '^\[(WARN|ERROR)\]' 0
    Assert-LineCount '2 回目' $lines $CONTINUE_LOG 1
    $log = [regex]::Match(($lines -match $CONTINUE_LOG)[0], $CONTINUE_LOG).Groups
    $expected = $first.position.x, $first.position.y, $first.position.z
    for ($i = 0; $i -lt 3; $i++) {
        $actual = [double]::Parse($log[$i + 1].Value, [cultureinfo]::InvariantCulture)
        if ([Math]::Abs($actual - $expected[$i]) -gt 0.001) {
            throw "2 回目: 始まりの位置が、1 回目のセーブと違う: $($log[0].Value)（期待は $($expected -join ', ')）"
        }
    }
    if ($log[4].Value -ne '2') { throw "2 回目: 始まりの数が $($log[4].Value)（期待は 2）" }
    $second = Read-Save '2 回目' 3
    for ($i = 0; $i -lt 2; $i++) {
        if ($second.collected[$i].entity -cne $first.collected[$i].entity) { throw "2 回目: collected の $i 番目が、1 回目と違う" }
    }

    foreach ($path in $save, "$save.bak") {
        $bytes = [System.IO.File]::ReadAllBytes($path)
        [System.IO.File]::WriteAllBytes($path, $bytes[0..([Math]::Floor($bytes.Length / 2) - 1)])
    }
    $lines = Invoke-Demo '3 回目' 60
    Assert-LineCount '3 回目' $lines '^\[ERROR\]' 0
    Assert-LineCount '3 回目' $lines '^\[WARN\]' 1
    Assert-LineCount '3 回目' $lines '^\[WARN\].*セーブ' 1
    Assert-LineCount '3 回目' $lines $START_LOG 1
    Read-Save '3 回目' 1 | Out-Null
    Write-Output 'Checkpoint demo OK'
}
catch {
    Write-Output "Checkpoint demo FAIL: $_"
    exit 1
}
finally {
    Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
    Remove-Item -Force $scene -ErrorAction SilentlyContinue
}
