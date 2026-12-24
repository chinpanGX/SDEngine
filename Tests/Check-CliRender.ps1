# Editor.Cli の render を、一時フォルダに作ったプロジェクトで動かし、指定の大きさの PNG ができることを確かめる。
# Debug Layer のメッセージは、Debug の Runtime.exe が 0 以外で終わることで render の失敗になる（golden は使わない）。
param(
    [string]$BinDir = (Join-Path $PSScriptRoot '..\Build\bin\Debug')
)
$ErrorActionPreference = 'Stop'
$EXPECTED_WIDTH = 320
$EXPECTED_HEIGHT = 180

$cli = Join-Path $BinDir 'Editor.Cli.exe'
if (-not (Test-Path $cli) -or -not (Test-Path (Join-Path $BinDir 'Runtime.exe'))) {
    Write-Output "Editor.Cli.exe か Runtime.exe が無い: $BinDir"
    exit 1
}
$project = Join-Path ([IO.Path]::GetTempPath()) "sdengine-cli-render-$PID"
New-Item -ItemType Directory -Force (Join-Path $project 'Assets\Scenes') | Out-Null
try {
    function Invoke-Cli {
        $output = & $cli @args --project $project 2>&1
        if ($LASTEXITCODE -ne 0) { throw "Editor.Cli $($args -join ' ') が終了コード $LASTEXITCODE で終わった: $output" }
        Write-Output $output
    }
    Invoke-Cli asset create scene Assets/Scenes --name main
    Invoke-Cli create Assets/Scenes/main.scene Cube
    # Render Pipeline Asset は、リポジトリのものを .meta ごと <根>/Assets/Settings に写す。
    $settings = Join-Path $project 'Assets\Settings'
    New-Item -ItemType Directory -Force $settings | Out-Null
    Copy-Item (Join-Path $PSScriptRoot '..\Samples\Demo\Assets\Settings\DefaultPipeline.renderpipeline*') $settings
    Invoke-Cli render Assets/Scenes/main.scene --out out/shot.png --resolution "${EXPECTED_WIDTH}x${EXPECTED_HEIGHT}"

    # 選んだ Render Pipeline Asset が読まれていることを、壊すと同じ render が失敗することで確かめる。
    $pipeline = Join-Path $settings 'DefaultPipeline.renderpipeline'
    $valid = [IO.File]::ReadAllBytes($pipeline)
    [IO.File]::WriteAllText($pipeline, 'broken')
    & $cli render Assets/Scenes/main.scene --out out/broken.png --resolution "${EXPECTED_WIDTH}x${EXPECTED_HEIGHT}" --project $project 2>&1 | Out-Null
    if ($LASTEXITCODE -eq 0) { throw "壊した Render Pipeline Asset で render が成功した（<根>/Assets/Settings の Render Pipeline Asset が読まれていない）" }
    [IO.File]::WriteAllBytes($pipeline, $valid)

    # PNG の IHDR（16 バイト目から、幅と高さがビッグエンディアンの 4 バイトずつ）。
    $bytes = [IO.File]::ReadAllBytes((Join-Path $project 'out\shot.png'))
    $width = ([int]$bytes[16] -shl 24) -bor ([int]$bytes[17] -shl 16) -bor ([int]$bytes[18] -shl 8) -bor $bytes[19]
    $height = ([int]$bytes[20] -shl 24) -bor ([int]$bytes[21] -shl 16) -bor ([int]$bytes[22] -shl 8) -bor $bytes[23]
    if ($width -ne $EXPECTED_WIDTH -or $height -ne $EXPECTED_HEIGHT) { throw "PNG が ${width}x${height}（期待は ${EXPECTED_WIDTH}x${EXPECTED_HEIGHT}）" }
    Write-Output "CLI render OK (${width}x${height})"
}
catch {
    Write-Output "CLI render FAIL: $_"
    exit 1
}
finally {
    Remove-Item -Recurse -Force $project -ErrorAction SilentlyContinue
}
