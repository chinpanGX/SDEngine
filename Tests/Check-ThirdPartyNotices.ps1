# 外部のライブラリの一覧（Tools/ThirdPartyNotices.json）に、漏れと古い行が無いことを確かめる。
# 一覧に無いライブラリは、配布物のライセンスのまとめ（ThirdPartyNotices.txt）に載らず、表示の無いまま配ることになるため。
# 見るのは External/、packages.config、Directory.Packages.props だけ。ソースに写した他人のコード（シェーダなど）と素材は
# 見つけられないので、写したときに手で一覧（assets）に足す。
#   - External/ のフォルダと submodule、packages.config、Directory.Packages.props のどれも、一覧にある。一覧だけにあるものは無い
#   - submodule のコミットが、一覧のコミットと同じ（版を上げたら、一覧の版と、ライセンスのファイルを見直させる）
#   - 配らないもの（in が none）には、理由がある
#   - 一覧から、ゲーム用のまとめを作れる（ライセンスのファイルと、ソースの中の目印がある）。出力のフォルダに *.deps.json があれば、エディタ用も作れる
#   - 原文が空の項目が無い。理由（noTextReason）を一覧に書いたものだけを許す
#   - 公開元から取った原文（repoFiles）は、ファイルがあり、取った URL が書いてある
# 実行: pwsh -NoProfile -File Tests/Check-ThirdPartyNotices.ps1 [-Root <リポジトリ>] [-BinDir <出力のフォルダ>]
# 終了コード: 0 = 通った、1 = 食い違いがあった
param([string]$Root = (Split-Path -Parent $PSScriptRoot), [string]$BinDir)
$ErrorActionPreference = 'Stop'
$errors = [System.Collections.Generic.List[string]]::new()
$list = Get-Content -LiteralPath (Join-Path $Root 'Tools/ThirdPartyNotices.json') -Raw | ConvertFrom-Json

function Compare-Names([string]$What, [string[]]$Actual, [string[]]$Listed) {
    foreach ($d in Compare-Object @($Actual | Sort-Object -Unique) @($Listed | Sort-Object -Unique)) {
        $errors.Add($d.SideIndicator -eq '<=' ? "$What の $($d.InputObject) が、一覧（Tools/ThirdPartyNotices.json）に無い" : "一覧の $($d.InputObject) が、$What に無い")
    }
}

# コミットしていない submodule も見つけるため、フォルダと index の両方を見る
$commits = @{}
foreach ($line in & git -C $Root ls-files -s -- External) {
    if ($line -match '^160000 ([0-9a-f]+) \d+\t(External/[^/]+)$') { $commits[$Matches[2]] = $Matches[1] }
}
$folders = @(Get-ChildItem -LiteralPath (Join-Path $Root 'External') -Directory | ForEach-Object { "External/$($_.Name)" }) + @($commits.Keys)
Compare-Names 'External/' $folders @($list.submodules.folder)
foreach ($e in $list.submodules | Where-Object { $_.in -ne 'none' -and $commits.ContainsKey($_.folder) }) {
    if ($commits[$e.folder] -ne $e.commit) { $errors.Add("$($e.folder) のコミット（$($commits[$e.folder])）が、一覧（$($e.commit)）と違う。版と、ライセンスのファイルを見直す") }
}

$cppIds = foreach ($file in 'Runtime/Runtime/packages.config', 'Tests/Runtime.Tests/packages.config') {
    ([xml](Get-Content -LiteralPath (Join-Path $Root $file) -Raw)).packages.package.id
}
Compare-Names 'packages.config' $cppIds @($list.cppPackages.id)
$csIds = ([xml](Get-Content -LiteralPath (Join-Path $Root 'Directory.Packages.props') -Raw)).Project.ItemGroup.PackageVersion.Include
Compare-Names 'Directory.Packages.props' $csIds @($list.csPackages.id)

foreach ($e in @($list.submodules) + @($list.cppPackages) + @($list.csPackages) + @($list.assets)) {
    $label = "$($e.folder)$($e.id)$($e.name)"
    if ($e.in -notin 'game', 'editor', 'none') { $errors.Add("$label の in が game、editor、none のどれでもない") }
    if ($e.in -eq 'none' -and -not $e.reason) { $errors.Add("$label は配らない（none）のに、理由（reason）が無い") }
}

foreach ($item in @($list.submodules) + @($list.submodules.parts) + @($list.cppPackages) + @($list.assets) + @($list.csLicenses) | Where-Object { $_ }) {
    foreach ($file in @($item.repoFiles | Where-Object { $_ })) {
        $path = Join-Path $Root $file.path
        if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or (Get-Item -LiteralPath $path).Length -eq 0) { $errors.Add("公開元から取った原文が無いか、空: $($file.path)") }
        if ($file.source -notmatch '^https://') { $errors.Add("$($file.path) に、取った URL（source）が無い") }
    }
}

if ($errors.Count -eq 0) {
    if (-not $BinDir) { $BinDir = Join-Path $Root 'Build/bin/Debug' }
    # C# の分は出力の *.deps.json から取るので、ビルドの前は確かめられない
    $targets = @('Game')
    if (Test-Path -LiteralPath (Join-Path $BinDir 'Editor.deps.json')) { $targets += 'Editor' }
    else { Write-Output "[INFO] third party notices: $BinDir に Editor.deps.json が無いので、エディタ用のまとめは確かめない" }
    foreach ($target in $targets) {
        $out = Join-Path ([System.IO.Path]::GetTempPath()) ('third-party-notices-' + [guid]::NewGuid().ToString('N') + '.txt')
        try {
            # 原文が空で、理由も無い項目があれば、まとめを作るスクリプトが失敗する
            $log = & pwsh -NoProfile -File (Join-Path $Root 'Tools/New-ThirdPartyNotices.ps1') -Root $Root -Target $target -Bin $BinDir -Out $out 2>&1 | ForEach-Object { "$_" }
            if ($LASTEXITCODE -ne 0) { $errors.Add("$target のまとめを作れない: $($log -join ' / ')") }
            elseif (-not (Get-Content -LiteralPath $out -Raw).Contains('Dear ImGui')) { $errors.Add("$target のまとめに Dear ImGui が無い") }
            $log | Where-Object { $_ -match '^原文なし' } | ForEach-Object { Write-Output "[INFO] ${target}: $_" }
        }
        finally { Remove-Item -LiteralPath $out -Force -ErrorAction SilentlyContinue }
    }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output "OK: 外部のライブラリの一覧に漏れが無い（submodule $(@($list.submodules).Count)、C++ の NuGet $(@($list.cppPackages).Count)、C# の NuGet $(@($list.csPackages).Count)、素材 $(@($list.assets).Count)）"
exit 0
