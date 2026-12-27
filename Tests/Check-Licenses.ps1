# 台帳 Samples/Demo/Assets/LICENSES.json の検査（NFR-08、D-AST-12。RunTests.bat の L1 から回す）。
#   - Samples/Demo/Assets/、Editor/Editor/Fonts/、Tests/Data/、Runtime/Resources/ の Git に入れたファイル（台帳そのものを除く）が、どれかの項目に入ること
#   - 項目に path、source、license、checkedOn、checkedBy があり、path、source、license が空でないこと
#   - licenseFile が書いてあれば、そのファイルがあること
#   - checkedBy が空の項目は FAIL にせず、数を [INFO] で出す
# 実行: pwsh -NoProfile -File Tests/Check-Licenses.ps1 [-Root <リポジトリの直下>]
# 終了コード: 0 = 通った、1 = 台帳の不備、2 = 台帳が読めない
param(
    [string]$Root = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = 'Stop'
$ledgerRel = 'Samples/Demo/Assets/LICENSES.json'
$targetDirs = @('Samples/Demo/Assets/', 'Editor/Editor/Fonts/', 'Tests/Data/', 'Runtime/Resources/')
$errors = New-Object System.Collections.Generic.List[string]

$ledgerPath = Join-Path $Root $ledgerRel
if (-not (Test-Path -LiteralPath $ledgerPath)) {
    Write-Output "[ERROR] $ledgerRel is missing"
    exit 2
}
try {
    $ledger = [System.IO.File]::ReadAllText($ledgerPath, (New-Object System.Text.UTF8Encoding($false))) | ConvertFrom-Json
} catch {
    Write-Output "[ERROR] $ledgerRel is not valid JSON: $($_.Exception.Message)"
    exit 2
}

if ($null -eq $ledger.PSObject.Properties['version'] -or $ledger.version -ne 1) {
    $errors.Add("version must be 1")
}
$entries = @()
if ($null -eq $ledger.PSObject.Properties['entries']) {
    $errors.Add("entries is missing")
} else {
    $entries = @($ledger.entries)
}

# 項目の欄を確かめる
$required = @('path', 'source', 'license', 'checkedOn', 'checkedBy')
$nonEmpty = @('path', 'source', 'license')
$paths = New-Object System.Collections.Generic.List[string]
$unchecked = 0
$index = 0
foreach ($entry in $entries) {
    $index++
    $label = "entries[$($index - 1)]"
    foreach ($name in $required) {
        if ($null -eq $entry.PSObject.Properties[$name]) {
            $errors.Add("$label ($($entry.path)): '$name' is missing")
        }
    }
    foreach ($name in $nonEmpty) {
        $prop = $entry.PSObject.Properties[$name]
        if ($null -ne $prop -and [string]::IsNullOrWhiteSpace([string]$prop.Value)) {
            $errors.Add("$label ($($entry.path)): '$name' is empty")
        }
    }
    if ($null -ne $entry.PSObject.Properties['path'] -and -not [string]::IsNullOrWhiteSpace($entry.path)) {
        if ($entry.path.Contains('\')) { $errors.Add("$label ($($entry.path)): path must use '/'") }
        $paths.Add([string]$entry.path)
    }
    if ($null -ne $entry.PSObject.Properties['licenseFile']) {
        $lf = [string]$entry.licenseFile
        if ([string]::IsNullOrWhiteSpace($lf)) {
            $errors.Add("$label ($($entry.path)): licenseFile is empty (omit it for self-made data)")
        } elseif (-not (Test-Path -LiteralPath (Join-Path $Root $lf) -PathType Leaf)) {
            $errors.Add("$label ($($entry.path)): licenseFile not found: $lf")
        }
    }
    if ($null -ne $entry.PSObject.Properties['checkedBy'] -and [string]::IsNullOrWhiteSpace([string]$entry.checkedBy)) {
        $unchecked++
    }
}

# Git に入れた（または入れ忘れた）ファイルを取る。.gitignore のものは見ない
Push-Location $Root
try {
    $listed = & git -c core.quotepath=off ls-files --cached --others --exclude-standard -- Samples/Demo/Assets Editor/Editor/Fonts Tests/Data Runtime/Resources
    if ($LASTEXITCODE -ne 0) { throw "git ls-files failed" }
} finally {
    Pop-Location
}
$files = @($listed | Where-Object { $_ -and $_ -ne $ledgerRel } | Sort-Object -Unique)

$used = New-Object 'System.Collections.Generic.HashSet[string]'
$uncovered = New-Object System.Collections.Generic.List[string]
foreach ($file in $files) {
    $best = $null
    foreach ($p in $paths) {
        $hit = if ($p.EndsWith('/')) { $file.StartsWith($p, [System.StringComparison]::Ordinal) } else { $file -ceq $p }
        if ($hit -and ($null -eq $best -or $p.Length -gt $best.Length)) { $best = $p }
    }
    if ($null -eq $best) { $uncovered.Add($file) } else { [void]$used.Add($best) }
}
foreach ($file in $uncovered) { $errors.Add("not in the ledger: $file") }

$stale = @($paths | Where-Object { -not $used.Contains($_) })

Write-Output "[INFO] license ledger: $($entries.Count) entries, $($files.Count) files, $unchecked entries with empty checkedBy (waiting for the user check in 99)"
foreach ($s in $stale) { Write-Output "[INFO] ledger entry matches no file: $s" }
if ($errors.Count -gt 0) {
    foreach ($e in $errors) { Write-Output "[ERROR] $e" }
    Write-Output "[ERROR] license ledger check failed: $($errors.Count) problems"
    exit 1
}
Write-Output "license ledger check passed"
exit 0
