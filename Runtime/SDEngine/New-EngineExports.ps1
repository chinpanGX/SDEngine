# SDEngine.dll が export する関数の一覧（.def）を、層の静的ライブラリの公開シンボルから作る。
# Runtime.Tests.exe がエンジンの内部の型まで使うので、関数ごとに SDENGINE_API を付ける形にはしない。
# SDEngine.vcxproj が、リンクの前に呼ぶ。dumpbin.exe が PATH にあること（msbuild の中と、vcvars を呼んだシェル）。
#
# 出すもの: 名前空間 SDEngine（とその下）の、テンプレートでない関数。
# 出さないもの:
#   - テンプレートの実体化とラムダ。使う側が自分で実体化するので要らない。入れると、export の上限（65535 件）を超える。
#   - 変数。import する側の宣言に __declspec(dllimport) が要るので、SDENGINE_API を付けたものだけが出る。
#   - 外部ライブラリ。テストが直に呼ぶものだけを、下の externalPatterns で足す。
# 実行: pwsh -NoProfile -File New-EngineExports.ps1 -Libraries "<a.lib;b.lib>" -Output <SDEngine.def>
param(
    [Parameter(Mandatory)][string]$Libraries,
    [Parameter(Mandatory)][string]$Output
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
if ($names.Count -gt $maxExports) { throw "too many exports: $($names.Count) (limit $maxExports)" }

$text = "EXPORTS`n" + (($names | ForEach-Object { "    $_" }) -join "`n") + "`n"
# 中身が同じなら書かない。書くと、リンクがやり直しになる。
if (-not (Test-Path -LiteralPath $Output) -or ([System.IO.File]::ReadAllText($Output) -cne $text)) {
    [System.IO.File]::WriteAllText($Output, $text, [System.Text.UTF8Encoding]::new($false))
}
Write-Output "SDEngine exports: $($names.Count)"
