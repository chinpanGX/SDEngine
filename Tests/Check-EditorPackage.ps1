# Tools/New-EditorPackage.ps1 を、一時フォルダに作った小さなリポジトリと、偽の Build/bin/Release、Build/lib/Release で動かし、次を確かめる。
#   - SDEngine-Editor-<コミットの短いハッシュ>/ と、同じ名前の zip ができる
#   - ProtocolGen、.exp、bin の .lib は入らず、サブフォルダのファイルは入る
#   - Editor.Cli.exe、Editor.Mcp.exe と、その 2 つが読む ModelContextProtocol の dll は入る
#   - Hub.exe は入る。無ければ、終了コード 1 で、一式を作らない
#   - 外部のライブラリのライセンス文（エディタ用の ThirdPartyNotices.Editor.txt と、ゲーム用の ThirdPartyNotices.txt）が入る
#   - Build/lib/Release の SDEngine.lib と、Runtime の下の .h（include/ の下に構成のまま）が入る。.cpp は入らない
#   - ARM64 でないネイティブの dll があれば、終了コード 1 で、一式を作らない（.NET の dll は CPU を問わないので通す）
#   - -Platform x64 なら、偽の Build/x64/bin/Release から名前の終わりが -x64 の一式を作り、ARM64 の dll があれば終了コード 1 で作らない
# 本物の Build/ には触らない。
# 実行: pwsh -NoProfile -File Tests/Check-EditorPackage.ps1
# 終了コード: 0 = 通った、1 = 食い違いがあった
$ErrorActionPreference = 'Stop'
$script = Join-Path (Split-Path -Parent $PSScriptRoot) 'Tools/New-EditorPackage.ps1'
$repo = Join-Path ([System.IO.Path]::GetTempPath()) ("editor-package-check-" + [guid]::NewGuid().ToString('N'))
$bin = Join-Path $repo 'Build/bin/Release'
# インポート ライブラリは、本物のビルドでは bin でなく lib/<構成> に出る。bin から見た場所は、x64 でも同じ
$sdEngineLib = '../../lib/Release/SDEngine.lib'
$errors = [System.Collections.Generic.List[string]]::new()

function Assert-True([bool]$Ok, [string]$Message) { if (-not $Ok) { $errors.Add($Message) } }

# 見出しだけの PE を書く。Machine に CPU、Managed で CLR の見出しの場所を 0 以外にする
function Write-Pe([string]$Rel, [uint16]$Machine, [switch]$Managed) {
    $b = [byte[]]::new(0x200)
    $b[0] = 0x4D; $b[1] = 0x5A
    [BitConverter]::GetBytes([int32]0x40).CopyTo($b, 0x3C)
    $b[0x40] = 0x50; $b[0x41] = 0x45
    [BitConverter]::GetBytes($Machine).CopyTo($b, 0x44)
    [BitConverter]::GetBytes([uint16]0x20b).CopyTo($b, 0x58)
    if ($Managed) { [BitConverter]::GetBytes([uint32]0x2000).CopyTo($b, 0x58 + 112 + 14 * 8) }
    $path = Join-Path $bin $Rel
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path)
    [System.IO.File]::WriteAllBytes($path, $b)
}
# 外部のライブラリのまとめは、出力の *.deps.json から C# のパッケージを取る。配る dll を持つパッケージを 1 つ書く
function Write-Deps([string]$Rel) {
    $path = Join-Path $bin $Rel
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path)
    [System.IO.File]::WriteAllText($path, '{"targets":{"net":{"Fake.Package/1.2.3":{"runtime":{"lib/Fake.Package.dll":{}}}}},"libraries":{"Fake.Package/1.2.3":{"type":"package"}}}')
}
function Write-RepoText([string]$Rel, [string]$Text) {
    $path = Join-Path $repo $Rel
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path)
    [System.IO.File]::WriteAllText($path, $Text)
}
function Write-Text([string]$Rel) {
    $path = Join-Path $bin $Rel
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path)
    [System.IO.File]::WriteAllText($path, 'x')
}

try {
    $null = New-Item -ItemType Directory -Path $repo
    & git -C $repo init -q -b main
    & git -C $repo config user.name check
    & git -C $repo config user.email check@example.invalid
    & git -C $repo config core.hooksPath (Join-Path $repo '.nohooks')
    [System.IO.File]::WriteAllText((Join-Path $repo 'a.txt'), 'a')
    & git -C $repo add a.txt
    & git -C $repo commit -q -m 初め
    if ($LASTEXITCODE -ne 0) { throw '一時のリポジトリの最初のコミットに失敗した' }
    $hash = (& git -C $repo rev-parse --short HEAD).Trim()
    foreach ($rel in 'Runtime/Core/Foo.h', 'Runtime/Core/Foo.cpp') {
        $path = Join-Path $repo $rel
        $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path)
        [System.IO.File]::WriteAllText($path, 'x')
    }

    # 外部のライブラリの一覧と原文。本物の External/ と NuGet の置き場には頼らない
    Write-RepoText 'Tools/ThirdPartyNotices.json' '{"submodules":[{"folder":"External/imgui","in":"game","name":"Dear ImGui","version":"v1","commit":"0123456789","url":"https://example.invalid/imgui","files":["LICENSE.txt"]}],"cppPackages":[],"csPackages":[{"id":"Fake.Package","in":"editor"}],"assets":[],"csLicenses":[]}'
    Write-RepoText 'External/imgui/LICENSE.txt' 'Permission is hereby granted (imgui)'
    Write-RepoText 'Runtime/Runtime/packages.config' '<packages />'
    $env:NUGET_PACKAGES = Join-Path $repo 'nuget'
    Write-RepoText 'nuget/fake.package/1.2.3/fake.package.nuspec' '<package><metadata><projectUrl>https://example.invalid/fake</projectUrl></metadata></package>'
    Write-RepoText 'nuget/fake.package/1.2.3/LICENSE' 'Fake.Package license text'

    Write-Pe 'Runtime.exe' 0xAA64
    Write-Pe 'D3D12/D3D12Core.dll' 0xAA64
    Write-Pe 'Editor.exe' 0xAA64
    Write-Pe 'Editor.dll' 0x014C -Managed
    Write-Pe 'Hub.exe' 0xAA64
    Write-Pe 'Hub.dll' 0x014C -Managed
    Write-Pe 'ProtocolGen.exe' 0x8664
    Write-Text 'Runtime.pdb'
    Write-Text 'Runtime.lib'
    Write-Text 'Runtime.exp'
    Write-Text $sdEngineLib
    Write-Text 'SDEngine.exp'
    Write-Text 'ProtocolGen.dll'
    Write-Pe 'Editor.Cli.exe' 0xAA64
    Write-Pe 'Editor.Cli.dll' 0x014C -Managed
    Write-Deps 'Editor.Cli.deps.json'
    Write-Text 'Editor.Cli.runtimeconfig.json'
    Write-Pe 'Editor.Mcp.exe' 0xAA64
    Write-Pe 'Editor.Mcp.dll' 0x014C -Managed
    Write-Pe 'ModelContextProtocol.dll' 0x014C -Managed
    Write-Text 'Layout/Default.xml'
    Write-Text 'Resources/UI/RoundedRect.png'

    $out = & pwsh -NoProfile -File $script -WorkTree $repo -NoBuild -NoSmoke 2>&1
    Assert-True ($LASTEXITCODE -eq 0) "ARM64 だけの一式で失敗した（終了コード $LASTEXITCODE）: $($out -join ' / ')"
    $dest = Join-Path $repo "Build/dist/SDEngine-Editor-$hash"
    $zip = "$dest.zip"
    Assert-True (Test-Path -LiteralPath $dest) "フォルダが無い: $dest"
    Assert-True (Test-Path -LiteralPath $zip) "zip が無い: $zip"
    if (Test-Path -LiteralPath $zip) {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $z = [System.IO.Compression.ZipFile]::OpenRead($zip)
        try { $entries = @($z.Entries | ForEach-Object { $_.FullName -replace '\\', '/' } | Sort-Object) } finally { $z.Dispose() }
        $want = @('D3D12/D3D12Core.dll', 'Editor.Cli.deps.json', 'Editor.Cli.dll', 'Editor.Cli.exe', 'Editor.Cli.runtimeconfig.json', 'Editor.dll', 'Editor.exe', 'Editor.Mcp.dll', 'Editor.Mcp.exe', 'Hub.dll', 'Hub.exe', 'ModelContextProtocol.dll', 'include/Core/Foo.h', 'Layout/Default.xml', 'Resources/UI/RoundedRect.png', 'Runtime.exe', 'Runtime.pdb', 'SDEngine.lib', 'ThirdPartyNotices.Editor.txt', 'ThirdPartyNotices.txt') | Sort-Object
        Assert-True (($entries -join ',') -eq ($want -join ',')) "zip の中身が想定と違う: $($entries -join ', ')"
    }
    # 表示の無い一式を配ると、外部のライブラリのライセンスに反する。ゲーム用は、build player が写す元になる
    foreach ($notice in 'ThirdPartyNotices.Editor.txt', 'ThirdPartyNotices.txt') {
        $path = Join-Path $dest $notice
        $text = (Test-Path -LiteralPath $path) ? [System.IO.File]::ReadAllText($path) : ''
        Assert-True ($text.Contains('Dear ImGui') -and $text.Contains('Permission is hereby granted')) "$notice が無いか、Dear ImGui のライセンス文が無い"
        # C# のパッケージはエディタだけが使うので、ゲーム用には載せない
        Assert-True ($text.Contains('Fake.Package license text') -eq ($notice -eq 'ThirdPartyNotices.Editor.txt')) "$notice の C# のパッケージの分が違う（エディタ用にだけ入る）"
    }

    # x64 の dll が混ざったら、失敗して、古い一式も新しく作らない
    Remove-Item -LiteralPath $dest, $zip -Recurse -Force
    Write-Pe 'Bad.dll' 0x8664
    $out = & pwsh -NoProfile -File $script -WorkTree $repo -NoBuild -NoSmoke 2>&1
    Assert-True ($LASTEXITCODE -eq 1) "x64 の dll で終了コードが 1 でない（$LASTEXITCODE）"
    Assert-True ((($out | ForEach-Object { "$_" }) -join "`n") -match 'Bad\.dll \(8664\)') "x64 の dll の名前が出ていない: $($out -join ' / ')"
    Assert-True (-not (Test-Path -LiteralPath $dest) -and -not (Test-Path -LiteralPath $zip)) 'x64 の dll があるのに一式を作った'

    # Hub.exe が無ければ、プロジェクトを開けない一式なので作らない
    Remove-Item -LiteralPath (Join-Path $bin 'Bad.dll'), (Join-Path $bin 'Hub.exe') -Force
    $out = & pwsh -NoProfile -File $script -WorkTree $repo -NoBuild -NoSmoke 2>&1
    Assert-True ($LASTEXITCODE -eq 1) "Hub.exe が無いのに終了コードが 1 でない（$LASTEXITCODE）"
    Assert-True ((($out | ForEach-Object { "$_" }) -join "`n") -match 'FAIL: Hub\.exe が無い') "無いファイルの名前（Hub.exe）が出ていない: $($out -join ' / ')"
    Assert-True (-not (Test-Path -LiteralPath $dest) -and -not (Test-Path -LiteralPath $zip)) 'Hub.exe が無いのに一式を作った'
    Write-Pe 'Hub.exe' 0xAA64

    # C# の分が抜けたまとめを配らない: *.deps.json が読めなければ、一式を作らない
    Write-Text 'Editor.Cli.deps.json'
    $out = & pwsh -NoProfile -File $script -WorkTree $repo -NoBuild -NoSmoke 2>&1
    Assert-True ($LASTEXITCODE -eq 1) "読めない deps.json で終了コードが 1 でない（$LASTEXITCODE）"
    Assert-True ((($out | ForEach-Object { "$_" }) -join "`n") -match 'JSON として読めない') "読めない deps.json の知らせが出ていない: $($out -join ' / ')"
    Assert-True (-not (Test-Path -LiteralPath $dest) -and -not (Test-Path -LiteralPath $zip)) '読めない deps.json があるのに一式を作った'
    Write-Deps 'Editor.Cli.deps.json'

    # SDEngine.lib が無ければ、スクリプトをリンクできない一式なので作らない
    Remove-Item -LiteralPath (Join-Path $bin $sdEngineLib) -Force
    $out = & pwsh -NoProfile -File $script -WorkTree $repo -NoBuild -NoSmoke 2>&1
    Assert-True ($LASTEXITCODE -eq 1) "SDEngine.lib が無いのに終了コードが 1 でない（$LASTEXITCODE）"
    Assert-True (-not (Test-Path -LiteralPath $dest)) 'SDEngine.lib が無いのに一式を作った'

    # x64 の一式: 出力先と名前が分かれ、ARM64 の dll が混ざったら失敗する
    # ARM64 の出力の Hub.exe を残すと、Hub.exe を x64 の出力から探さない誤りを見つけられない
    Remove-Item -LiteralPath (Join-Path $bin 'Hub.exe') -Force
    $bin = Join-Path $repo 'Build/x64/bin/Release'
    Write-Pe 'Hub.exe' 0x8664
    Write-Pe 'Hub.dll' 0x014C -Managed
    Write-Pe 'Editor.exe' 0x8664
    Write-Pe 'Runtime.exe' 0x8664
    Write-Pe 'Editor.dll' 0xAA64 -Managed
    Write-Deps 'Editor.deps.json'
    Write-Text $sdEngineLib
    $x64Dest = Join-Path $repo "Build/dist/SDEngine-Editor-$hash-x64"
    $out = & pwsh -NoProfile -File $script -WorkTree $repo -Platform x64 -NoBuild -NoSmoke 2>&1
    Assert-True ($LASTEXITCODE -eq 0) "x64 の一式が終了コード 0 で終わらない: $LASTEXITCODE $out"
    Assert-True ((Test-Path -LiteralPath (Join-Path $x64Dest 'Runtime.exe')) -and (Test-Path -LiteralPath "$x64Dest.zip")) 'x64 の一式のフォルダか zip（名前の終わりが -x64）が無い'
    Assert-True ((Test-Path -LiteralPath (Join-Path $x64Dest 'SDEngine.lib')) -and (Test-Path -LiteralPath (Join-Path $x64Dest 'include/Core/Foo.h'))) 'x64 の一式に SDEngine.lib かヘッダが無い'
    Assert-True (Test-Path -LiteralPath (Join-Path $x64Dest 'Hub.exe')) 'x64 の一式に Hub.exe が無い'
    Remove-Item -LiteralPath $x64Dest, "$x64Dest.zip" -Recurse -Force -ErrorAction SilentlyContinue
    Write-Pe 'Bad.dll' 0xAA64
    $out = & pwsh -NoProfile -File $script -WorkTree $repo -Platform x64 -NoBuild -NoSmoke 2>&1
    Assert-True ($LASTEXITCODE -eq 1) "x64 の一式に ARM64 の dll があるのに終了コードが 1 でない: $LASTEXITCODE"
    Assert-True ((($out | ForEach-Object { "$_" }) -join "`n") -match 'Bad\.dll \(AA64\)') "x64 の一式の ARM64 の dll の名前が出ない: $out"
    Assert-True (-not (Test-Path -LiteralPath $x64Dest) -and -not (Test-Path -LiteralPath "$x64Dest.zip")) 'x64 の一式に ARM64 の dll があるのに一式ができた'
}
catch {
    $errors.Add("例外: $($_.Exception.Message)")
}
finally {
    $env:NUGET_PACKAGES = $null
    if (Test-Path -LiteralPath $repo) { Remove-Item -LiteralPath $repo -Recurse -Force }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output 'OK: New-EditorPackage.ps1 がハッシュの名前で一式と zip を作り、除くファイルを除き、ARM64 でない dll で失敗した'
exit 0
