# 定期テストのスクリプトを、一時フォルダに作ったリポジトリと origin（ローカルの bare リポジトリ）で -DryRun で動かし、
# スクリプトのテストが Debug と Release の RunTests のあいだに出ることと、
# 画像の候補を main に入れる段が、push、PR の作成、PR のマージの順に出ることを確かめる。
# -DryRun は候補の有無を知らないので、候補があるときの段を出す。
# 写したスクリプトだけを動かす。PATH の先頭に偽の gh を置き、-DryRun が gh も push も呼ばないことも確かめる。
# -Register が、ワークフローに移ったことを出して終了コード 2 で終わり、タスク スケジューラに触らないことも確かめる。
# Tools/ScriptTestReport.ps1 が、偽の結果の JSON と偽の Editor.Cli から作る FAIL の行と結果の行も確かめる。
# -DryRun の行は本番と別のループが出すので、中のスクリプトを偽物にした -DryRun なしの回も 1 回動かす。
# 本物の SDEngine-scheduled にも、GitHub にも触らない。
# 実行: pwsh -NoProfile -File Tests/Check-ScheduledTests.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
$name = 'Run-ScheduledTests.ps1'
$script = Join-Path (Split-Path -Parent $PSScriptRoot) "Tools/$name"
$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("scheduled-tests-check-" + [guid]::NewGuid().ToString('N'))
$errors = [System.Collections.Generic.List[string]]::new()

function Invoke-Checked([string]$Dir, [string[]]$GitArgs) {
    $out = & git -C $Dir @GitArgs 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0) { throw "git $($GitArgs -join ' ') が失敗した: $($out -join ' ')" }
    return $out
}

function Compare-Lines([string]$Label, [string[]]$Expected, [string[]]$Actual) {
    if ($Expected.Count -eq $Actual.Count -and ($Expected -join "`n") -ceq ($Actual -join "`n")) { return }
    $errors.Add("$Label が違う: 期待 [$($Expected -join ' / ')] / 実際 [$($Actual -join ' / ')]")
}

# Fails は、どの場合も Lines の FAIL の行から前置きを除いたものになる。
function Compare-Report([string]$Label, [string[]]$Expected, $Report) {
    Compare-Lines "$Label の Lines" $Expected @($Report.Lines | ForEach-Object { "$_".Trim() })
    $fails = @($Expected | Where-Object { $_.StartsWith('[FAIL] ') } | ForEach-Object { $_.Substring('[FAIL] '.Length) })
    Compare-Lines "$Label の Fails" $fails @($Report.Fails)
}

$savedPath = $env:PATH
try {
    $null = New-Item -ItemType Directory -Path $tmp
    $hooks = Join-Path $tmp '.nohooks'
    $null = New-Item -ItemType Directory -Path $hooks
    $origin = Join-Path $tmp 'origin.git'
    $repo = Join-Path $tmp 'repo'
    # スクリプトは、repo の隣の SDEngine-scheduled を worktree にする。
    $wt = Join-Path $tmp 'SDEngine-scheduled'
    $bin = Join-Path $tmp 'bin'
    $ghMark = Join-Path $tmp 'gh-called.txt'
    $null = New-Item -ItemType Directory -Path $bin
    # 呼ばれたら印を残して失敗する偽の gh。本物の gh が先に見つからないように PATH の先頭に置く。
    Set-Content -LiteralPath (Join-Path $bin 'gh.cmd') -Value "@echo %* >> `"$ghMark`"`r`n@exit /b 1`r`n" -NoNewline

    & git init -q --bare -b main $origin
    if ($LASTEXITCODE -ne 0) { throw 'bare リポジトリを作れなかった' }
    & git clone -q $origin $repo 2>$null
    Invoke-Checked $repo @('config', 'user.name', 'check') | Out-Null
    Invoke-Checked $repo @('config', 'user.email', 'check@example.invalid') | Out-Null
    Invoke-Checked $repo @('config', 'core.hooksPath', $hooks) | Out-Null
    Invoke-Checked $repo @('config', 'core.autocrlf', 'false') | Out-Null
    Invoke-Checked $repo @('config', 'commit.gpgsign', 'false') | Out-Null
    Invoke-Checked $repo @('switch', '-q', '-c', 'main') | Out-Null
    $null = New-Item -ItemType Directory -Path (Join-Path $repo 'Tools')
    Copy-Item -LiteralPath $script -Destination (Join-Path $repo "Tools/$name")
    Invoke-Checked $repo @('add', '-A') | Out-Null
    Invoke-Checked $repo @('commit', '-q', '-m', 'base') | Out-Null
    Invoke-Checked $repo @('push', '-q', 'origin', 'main') | Out-Null

    $env:PATH = "$bin;$savedPath"
    $out = @(& pwsh -NoProfile -File (Join-Path $repo "Tools/$name") -DryRun -Force 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $env:PATH = $savedPath
    $text = $out -join "`n"

    if ($code -ne 0) { $errors.Add("終了コードが $code（0 のはず）: $text") }
    if ($text -notmatch 'SCHEDULED DRYRUN') { $errors.Add("SCHEDULED DRYRUN が出ていない: $text") }
    $steps = @(
        @{ Label = 'Debug の RunTests'; Pattern = 'RunTests\.bat Debug' },
        @{ Label = 'test edit'; Pattern = 'Editor\.Cli\.exe test edit --project .*SDEngine-scheduled\\Samples\\Demo' },
        @{ Label = 'test play'; Pattern = 'Editor\.Cli\.exe test play --project .*SDEngine-scheduled\\Samples\\Demo' },
        @{ Label = 'Release の RunTests'; Pattern = 'RunTests\.bat Release' },
        @{ Label = 'push'; Pattern = 'push origin scheduled-tests' },
        @{ Label = 'PR の作成'; Pattern = 'gh pr create --base main --head scheduled-tests' },
        @{ Label = 'マージ'; Pattern = 'gh pr merge \S+ --merge' })
    $prev = -1
    foreach ($s in $steps) {
        $m = [regex]::Match($text, $s.Pattern)
        if (-not $m.Success) { $errors.Add("$($s.Label) の段（$($s.Pattern)）が出ていない: $text"); continue }
        if ($m.Index -le $prev) { $errors.Add("$($s.Label) の段が前の段より先に出た: $text") }
        $prev = $m.Index
    }
    if (Test-Path -LiteralPath $ghMark) { $errors.Add("-DryRun なのに gh が呼ばれた: $(Get-Content -LiteralPath $ghMark -Raw)") }
    if (@(git -C $origin branch --list 'scheduled-tests').Count -gt 0) { $errors.Add('-DryRun なのに origin に scheduled-tests が push された') }
    if (Test-Path -LiteralPath (Join-Path $wt '.git')) { $errors.Add('-DryRun なのに worktree が作られた') }

    # -Register はワークフローに移ったことを出して終わり、タスク スケジューラに触らないこと。
    # 本物のタスクの有無と中身を前後で比べる。登録すると、写したスクリプトのパスに書き換わる。
    $taskName = 'SDEngine scheduled tests'
    function Get-TaskState {
        $task = Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue
        if (-not $task) { return '(none)' }
        return (@($task.Actions | ForEach-Object { "$($_.Execute) $($_.Arguments) $($_.WorkingDirectory)" }) -join '|')
    }
    $before = Get-TaskState
    $env:PATH = "$bin;$savedPath"
    $regOut = @(& pwsh -NoProfile -File (Join-Path $repo "Tools/$name") -Register 2>&1 | ForEach-Object { "$_" })
    $regCode = $LASTEXITCODE
    $env:PATH = $savedPath
    $regText = $regOut -join "`n"
    if ($regCode -ne 2) { $errors.Add("-Register の終了コードが $regCode（2 のはず）: $regText") }
    if ($regText -notmatch 'scheduled-tests\.yml') { $errors.Add("-Register がワークフロー（scheduled-tests.yml）を案内していない: $regText") }
    $after = Get-TaskState
    if ($after -ne $before) { $errors.Add("-Register でタスク スケジューラのタスクが変わった: 前 $before / 後 $after") }
    if (Test-Path -LiteralPath $ghMark) { $errors.Add("-Register で gh が呼ばれた: $(Get-Content -LiteralPath $ghMark -Raw)") }

    # 結果の JSON と終了コードから作る行。
    . (Join-Path (Split-Path -Parent $PSScriptRoot) 'Tools/ScriptTestReport.ps1')
    $mixed = '{"ok":false,"build":{"ok":true,"dlls":[],"errors":[]},"tests":[{"assembly":"DemoTests","name":"Bar","passed":true,"failures":[]},{"assembly":"DemoTests","name":"Foo","passed":false,"failures":[{"file":"a.cpp","line":3,"message":"x"}]}]}'
    $buildError = '{"ok":false,"build":{"ok":false,"dlls":[],"errors":[{"file":"a.cpp","line":1,"message":"x"}]},"tests":[]}'
    $allPass = '{"ok":true,"build":{"ok":true,"dlls":[],"errors":[]},"tests":[{"assembly":"DemoTests","name":"Bar","passed":true,"failures":[]}]}'
    $noTests = '{"ok":true,"build":{"ok":true,"dlls":[],"errors":[]},"tests":[]}'
    $noFailed = '{"ok":false,"build":{"ok":true,"dlls":[],"errors":[]},"tests":[]}'
    $cases = @(
        @{ Label = '合格と失敗'; Mode = 'edit'; Exit = 0; Json = $mixed; Lines = @('[FAIL] script-tests: edit DemoTests.Foo', 'RESULT: script-tests edit PASS 1, FAIL 1') },
        @{ Label = 'ビルドエラー'; Mode = 'play'; Exit = 0; Json = $buildError; Lines = @('[FAIL] script-tests: play build', 'RESULT: script-tests play FAIL') },
        @{ Label = '0 でない終了コード'; Mode = 'edit'; Exit = 1; Json = ''; Lines = @('[FAIL] script-tests: edit exit 1', 'RESULT: script-tests edit FAIL') },
        @{ Label = '読めない JSON'; Mode = 'edit'; Exit = 0; Json = 'not json'; Lines = @('[FAIL] script-tests: edit no result JSON', 'RESULT: script-tests edit FAIL') },
        @{ Label = '空の結果'; Mode = 'edit'; Exit = 0; Json = ''; Lines = @('[FAIL] script-tests: edit no result JSON', 'RESULT: script-tests edit FAIL') },
        @{ Label = 'ok が無い'; Mode = 'edit'; Exit = 0; Json = '{}'; Lines = @('[FAIL] script-tests: edit no result JSON', 'RESULT: script-tests edit FAIL') },
        @{ Label = 'ok が偽で失敗 0 件'; Mode = 'play'; Exit = 0; Json = $noFailed; Lines = @('[FAIL] script-tests: play no result JSON', 'RESULT: script-tests play FAIL') },
        @{ Label = '合格だけ'; Mode = 'edit'; Exit = 0; Json = $allPass; Lines = @('RESULT: script-tests edit PASS 1, FAIL 0') },
        @{ Label = 'テスト 0 件'; Mode = 'play'; Exit = 0; Json = $noTests; Lines = @('RESULT: script-tests play PASS 0, FAIL 0') })
    foreach ($c in $cases) {
        Compare-Report $c.Label $c.Lines (Get-ScriptTestReport -Mode $c.Mode -ExitCode $c.Exit -Json $c.Json)
    }

    # 偽の Editor.Cli で、渡す引数と、標準エラーの扱いを確かめる。
    $cliDir = Join-Path $tmp 'cli'
    $null = New-Item -ItemType Directory -Path $cliDir
    $cli = Join-Path $cliDir 'cli.cmd'
    Set-Content -LiteralPath (Join-Path $cliDir 'result.json') -Value $allPass -Encoding utf8NoBOM
    Set-Content -LiteralPath $cli -Value "@echo off`r`n>`"%~dp0args.txt`" echo %*`r`necho warning 1>&2`r`ntype `"%~dp0result.json`"`r`nexit /b 0`r`n" -NoNewline
    Compare-Report '偽の cli の合格' @('RESULT: script-tests edit PASS 1, FAIL 0') (Invoke-ScriptTest -Cli $cli -Project $cliDir -Mode edit)
    $argsFile = Join-Path $cliDir 'args.txt'
    $cliArgs = if (Test-Path -LiteralPath $argsFile) { "$(Get-Content -LiteralPath $argsFile -Raw)".Trim() } else { '(呼ばれていない)' }
    Compare-Lines 'cli の引数' @("test edit --project $cliDir") @($cliArgs)
    $badCli = Join-Path $cliDir 'bad.cmd'
    Set-Content -LiteralPath $badCli -Value "@echo off`r`necho boom 1>&2`r`nexit /b 1`r`n" -NoNewline
    Compare-Report '偽の cli の失敗' @('boom', '[FAIL] script-tests: play exit 1', 'RESULT: script-tests play FAIL') (Invoke-ScriptTest -Cli $badCli -Project $cliDir -Mode play)
    $noCli = Join-Path $cliDir 'none.exe'
    Compare-Report '無い cli' @("skipped: $noCli not found (the Debug build failed)") (Invoke-ScriptTest -Cli $noCli -Project $cliDir -Mode edit)

    # -DryRun なしの回。重い中身は偽物にして、本番のループが呼ぶ順、引数、FAIL の受け渡しを確かめる。
    $tasksFile = Join-Path $tmp 'tasks.txt'
    $fakeReport = @'
function Invoke-ScriptTest {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$Cli, [Parameter(Mandatory)][string]$Project, [Parameter(Mandatory)][string]$Mode)
    [pscustomobject]@{ Lines = @("fake $Mode $Cli $Project"); Fails = @("script-tests: $Mode Fake.Foo") }
}
'@
    $fakes = @{
        'Tests/RunTests.bat' = "@echo off`r`nif not exist Build mkdir Build`r`n>Build\test-results.txt echo RESULT: PASS`r`n>Build\test-log.txt echo log %1`r`nexit /b 0`r`n"
        'Tools/ScriptTestReport.ps1' = $fakeReport
        'Tools/New-EditorPackage.ps1' = 'exit 0'
        'Tools/Test-Images.ps1' = 'exit 0'
        'Tools/Test-HeapAllocations.ps1' = 'exit 0'
        'Tools/Docs/New-Task.ps1' = "param(`$Title, `$Source, `$Note)`nAdd-Content -LiteralPath '$tasksFile' -Value `$Title -Encoding utf8"
        'Tests/Images/.gitkeep' = ''
    }
    foreach ($f in $fakes.GetEnumerator()) {
        $path = Join-Path $repo $f.Key
        $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path)
        Set-Content -LiteralPath $path -Value $f.Value -Encoding utf8NoBOM -NoNewline
    }
    Invoke-Checked $repo @('add', '-A') | Out-Null
    Invoke-Checked $repo @('commit', '-q', '-m', 'fakes') | Out-Null
    Invoke-Checked $repo @('push', '-q', 'origin', 'main') | Out-Null

    $env:PATH = "$bin;$savedPath"
    $runOut = @(& pwsh -NoProfile -File (Join-Path $repo "Tools/$name") -Force -NoMerge 2>&1 | ForEach-Object { "$_" })
    $runCode = $LASTEXITCODE
    $env:PATH = $savedPath
    if ($runCode -ne 1) { $errors.Add("-DryRun なしの回の終了コードが $runCode（1 のはず）: $($runOut -join "`n")") }
    $resultPath = Join-Path $repo 'Build/scheduled-results.txt'
    $results = @(if (Test-Path -LiteralPath $resultPath) { Get-Content -LiteralPath $resultPath -Encoding utf8 })
    $debugLine = '== 2. RunTests.bat Debug "" noimages ARM64'
    $start = [array]::IndexOf($results, $debugLine)
    $actual = @(if ($start -ge 0) { $results | Select-Object -Skip $start -First 8 })
    $fakeCli = Join-Path $wt 'Build\bin\Debug\Editor.Cli.exe'
    $demoProject = Join-Path $wt 'Samples\Demo'
    Compare-Lines '-DryRun なしの回の段' @(
        $debugLine,
        'RESULT: PASS',
        "== 2. Editor.Cli.exe test edit --project $demoProject",
        "fake edit $fakeCli $demoProject",
        "== 2. Editor.Cli.exe test play --project $demoProject",
        "fake play $fakeCli $demoProject",
        '== 2. RunTests.bat Release "" noimages ARM64',
        'RESULT: PASS') $actual
    Compare-Lines '-DryRun なしの回の最後の行' @('SCHEDULED TEST_FAIL') @($results | Select-Object -Last 1)
    # Release の回が test-log.txt を上書きするので、構成ごとの写しが残ることを確かめる。
    foreach ($config in 'Debug', 'Release') {
        $logPath = Join-Path $wt "Build\test-log-$config.txt"
        $log = @(if (Test-Path -LiteralPath $logPath) { Get-Content -LiteralPath $logPath } else { '(無い)' })
        Compare-Lines "$config のログの写し" @("log $config") $log
    }
    $tasks = @(if (Test-Path -LiteralPath $tasksFile) { Get-Content -LiteralPath $tasksFile -Encoding utf8 })
    Compare-Lines 'タスクの名前' @('定期テストの FAIL を直す: script-tests: edit Fake.Foo', '定期テストの FAIL を直す: script-tests: play Fake.Foo') $tasks
    if (Test-Path -LiteralPath $ghMark) { $errors.Add("-NoMerge なのに gh が呼ばれた: $(Get-Content -LiteralPath $ghMark -Raw)") }
    if (@(git -C $origin branch --list 'scheduled-tests').Count -gt 0) { $errors.Add('-NoMerge なのに origin に scheduled-tests が push された') }
} catch {
    $errors.Add("実行できなかった: $_")
} finally {
    $env:PATH = $savedPath
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'PASS: 定期テストの -DryRun が、スクリプトのテスト、候補の push、PR の作成、PR のマージの順に段を出す。-Register は終了コード 2 で、タスクに触らない。スクリプトのテストの FAIL は、結果の行とタスクになる。RunTests のログは、構成ごとに残る'
exit 0
