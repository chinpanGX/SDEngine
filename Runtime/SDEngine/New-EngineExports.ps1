# SDEngine.dll が export する関数の一覧（.def）を、層の静的ライブラリの公開シンボルから作る。
# Runtime.Tests.exe がエンジンの内部の型まで使うので、関数ごとに SDENGINE_API を付ける形にはしない。
# SDEngine.vcxproj が、リンクの前に呼ぶ。dumpbin.exe が PATH にあること（msbuild の中と、vcvars を呼んだシェル）。
#
# 出すもの: 名前空間 SDEngine（とその下）の、テンプレートでない関数。
# 出さないもの:
#   - テンプレートの実体化とラムダ。使う側が自分で実体化するので要らない。入れると、export の上限（65535 件）を超える。
#   - 変数。import する側の宣言に __declspec(dllimport) が要るので、SDENGINE_API を付けたものだけが出る。
#   - 外部ライブラリ。テストが直に呼ぶものだけを、下の externalPatterns で足す。
#
# 版の印も作る。スクリプトの DLL は、エンジンのヘッダの中身（型の並び、インラインの関数）を自分の中に持つ。
# ヘッダが変わったあとに古い DLL を読むと、DLL の初期化の中で落ちる。読む前に見分けられるよう、
# ヘッダ（エンジンと、エンジンのヘッダが読む外部ライブラリ）と export の一覧と構成から作った印を名前に持つ関数（SDEngineAbi_<印>）を export する。
# スクリプトの DLL は、この名前を import する。エンジンを作り直しても、この 3 つが同じなら、印は変わらない。
# -AbiResponseFile には、この名前を import させる link.exe の引数を書く。msbuild で作る DLL が使う。
# 実行: pwsh -NoProfile -File New-EngineExports.ps1 -Libraries "<a.lib;b.lib>" -Output <SDEngine.def>
#       [-Configuration <Debug|Release>] [-AbiResponseFile <SDEngine.abi.rsp>] [-HeaderRoots "<フォルダ;フォルダ>"]
param(
    [Parameter(Mandatory)][string]$Libraries,
    [Parameter(Mandatory)][string]$Output,
    # スクリプトのビルドで include に渡すフォルダ。順番も印に入るので、変えない。
    [string]$HeaderRoots = (@('..', '..\..\External\entt\src', '..\..\External\json\single_include' |
            ForEach-Object { Join-Path $PSScriptRoot $_ }) -join ';'),
    [string]$Configuration = '',
    [string]$AbiResponseFile = ''
)

$ErrorActionPreference = 'Stop'

# DLL の export の序数は 16 ビット。
$maxExports = 65535

# 外部ライブラリのうち、DLL の外から呼ぶ関数。Runtime.Tests.exe が、ImGui のフレームと D3D12MA の予算を直に扱う。
# ImGui は今のコンテキストをグローバル変数で持つ。そのため、exe に別の写しをリンクせず、DLL の関数を呼ぶ。
$externalPatterns = @(
    [regex]'^\?\w+@ImGui@@\S*Z$',
    [regex]'^\?\w+@Im\w+@@\S*Z$',
    [regex]'^\?\w+@\w+@D3D12MA@@\S*Z$'
)
$names = [System.Collections.Generic.SortedSet[string]]::new([System.StringComparer]::Ordinal)

foreach ($library in $Libraries.Split(';', [System.StringSplitOptions]::RemoveEmptyEntries)) {
    $lines = & dumpbin.exe /nologo /linkermember:1 $library
    if ($LASTEXITCODE -ne 0) { throw "dumpbin failed: $library" }
    foreach ($line in $lines) {
        # 公開シンボルの行は「  <オフセット> <名前>」。
        if ($line.Length -lt 3 -or $line[0] -ne ' ') { continue }
        $name = $line.Substring($line.LastIndexOf(' ') + 1)

        $matched = $false
        foreach ($pattern in $externalPatterns) {
            if ($pattern.IsMatch($name)) { $matched = $true; break }
        }
        if (-not $matched) {
            # MSVC の名前の装飾では、関数の名前は Z で終わる。変数は Z で終わらない。
            if (-not ($name.StartsWith('?') -and $name.EndsWith('Z'))) { continue }
            # ??_ は、コンパイラが作る関数（削除つきのデストラクタなど）。使う側も自分で作る。
            if ($name.StartsWith('??_') -or $name.Contains('<lambda')) { continue }
            # 最初の @@ までが、名前と、内側から外側へ並んだ所属。?$ はテンプレート、@? は関数の中の名前。
            $end = $name.IndexOf('@@')
            if ($end -lt 0) { continue }
            $scope = $name.Substring(0, $end)
            # 所属の区切りは @。前に出た名前をくり返すときは、名前の代わりに 1 桁の数字が入り、@ が付かない。
            if ($scope -cnotmatch '[@0-9]SDEngine$' -or $scope.Contains('?$') -or $scope.Contains('@?')) { continue }
        }
        [void]$names.Add($name)
    }
}

if ($names.Count -eq 0) { throw 'no symbol to export' }
# 版の印の 1 件を足す。
if ($names.Count + 1 -gt $maxExports) { throw "too many exports: $($names.Count) (limit $maxExports)" }

$sha = [System.Security.Cryptography.SHA256]::Create()
$headers = [System.Collections.Generic.List[string]]::new()
$rootIndex = 0
foreach ($headerRoot in $HeaderRoots.Split(';', [System.StringSplitOptions]::RemoveEmptyEntries)) {
    $headerRootPath = (Resolve-Path -LiteralPath $headerRoot).Path
    foreach ($header in Get-ChildItem -LiteralPath $headerRootPath -Recurse -File | Where-Object { $_.Extension -in '.h', '.hpp' }) {
        # フォルダの場所は PC ごとに違うので、何番目のフォルダかと、その中の相対パスで表す。
        $relative = "$rootIndex/" + [System.IO.Path]::GetRelativePath($headerRootPath, $header.FullName).Replace('\', '/')
        $headers.Add($relative + ' ' + [Convert]::ToHexString($sha.ComputeHash([System.IO.File]::ReadAllBytes($header.FullName))))
    }
    $rootIndex++
}
# 列挙の順は決まっていないので、どの PC でも同じ印になるよう、並べ替える。
$headers.Sort([System.StringComparer]::Ordinal)
$abiSource = $Configuration + "`n" + ($headers -join "`n") + "`n" + ($names -join "`n")
$abiDigits = 16
$abiName = 'SDEngineAbi_' + [Convert]::ToHexString($sha.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($abiSource))).Substring(0, $abiDigits).ToLowerInvariant()

# 中身が同じなら書かない。書くと、リンクがやり直しになる。
function Write-IfChanged([string]$path, [string]$content) {
    if (-not (Test-Path -LiteralPath $path) -or ([System.IO.File]::ReadAllText($path) -cne $content)) {
        [System.IO.File]::WriteAllText($path, $content, [System.Text.UTF8Encoding]::new($false))
    }
}
$text = "EXPORTS`n" + (($names | ForEach-Object { "    $_" }) -join "`n") + "`n    $abiName=SDEngineAbiStampAnchor`n"
Write-IfChanged $Output $text
if ($AbiResponseFile) {
    # 関数の本体は呼ばないので、import の表の 1 件だけを作らせる。
    Write-IfChanged $AbiResponseFile "/INCLUDE:__imp_$abiName`n"
}
Write-Output "SDEngine exports: $($names.Count) ($abiName)"
