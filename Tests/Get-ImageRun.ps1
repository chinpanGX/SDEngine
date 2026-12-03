# RunTests.bat 用。Tests\Images\manifest.json から、L2 の画像の一覧と、画像ごとのシーンと引数を出す（FR-ANIM-02 の決めたこと 3）。
#   -List        : 画像の名前を 1 行ずつ出す（kind が reference の正解画像は L2 で描き直さないので出さない。FR-DEMO-02）
#   -Name <名前> : "<シーン>|<RT の印>|<空白で区切った引数>" を 1 行で出す（引数が無いときは、最後の | のあとに空白 1 つ）
#                  RT の印は、項目の requires_raytracing が true なら 1、無いか false なら 0（NFR-01。満たさない環境では SKIP にする）
param([string]$Manifest, [switch]$List, [string]$Name)
$ErrorActionPreference = 'Stop'
$images = (Get-Content -Raw -Encoding utf8 $Manifest | ConvertFrom-Json).images
if ($List) { $images.PSObject.Properties | Where-Object { $_.Value.kind -ne 'reference' } | ForEach-Object Name; exit 0 }
$entry = $images.$Name
if ($null -eq $entry) { [Console]::Error.WriteLine("manifest に項目が無い: $Name"); exit 1 }
$scene = if ($entry.scene) { $entry.scene } else { $Name }
# 空白を含む引数は、RunTests.bat が引用符なしで展開しても 1 つの引数で届くように、二重引用符で囲む
$quoted = @($entry.args) | ForEach-Object { if ("$_" -match '\s') { "`"$_`"" } else { "$_" } }
$raytracing = if ($entry.requires_raytracing -eq $true) { 1 } else { 0 }
Write-Output ("$scene|$raytracing| " + (@($quoted) -join " "))
