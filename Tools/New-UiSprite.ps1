# ゲーム内 UI の既定の画像（角の丸い四角）を作る。実行: pwsh -NoProfile -File Tools/New-UiSprite.ps1
# 作るもの:
#   Runtime/Resources/UI/RoundedRect.png   32x32、角の半径 10、白。角の外はアルファ 0
# 縁のアルファは、1 画素を 8x8 に分けて、角丸の中に入る点の割合にする。
# 同じ内容から同じバイト列ができる（圧縮の設定を固定している）。
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

# PNG の書き出しは、テスト用の画像を作るスクリプトの関数を使う。そのスクリプトは読み込むと画像を
# 作り直すので、関数の定義だけを取り出す。
$source = Join-Path $root 'Tests/Data/Textures/Make-TestTextures.ps1'
$ast = [System.Management.Automation.Language.Parser]::ParseFile($source, [ref]$null, [ref]$null)
$functions = $ast.FindAll({ $args[0] -is [System.Management.Automation.Language.FunctionDefinitionAst] }, $false)
foreach ($function in $functions) {
    . ([scriptblock]::Create($function.Extent.Text))
}
if (-not (Get-Command Write-Png -ErrorAction SilentlyContinue)) {
    throw "Write-Png が $source に無い"
}

$size = 32
$radius = 10.0
$samples = 8
$rgba = [byte[]]::new($size * $size * 4)
for ($y = 0; $y -lt $size; ++$y) {
    for ($x = 0; $x -lt $size; ++$x) {
        $inside = 0
        for ($j = 0; $j -lt $samples; ++$j) {
            for ($i = 0; $i -lt $samples; ++$i) {
                $px = $x + ($i + 0.5) / $samples
                $py = $y + ($j + 0.5) / $samples
                # 角の円の中心がある四角にいちばん近い点からの距離が、半径以下なら中。
                $dx = $px - [Math]::Clamp($px, $radius, $size - $radius)
                $dy = $py - [Math]::Clamp($py, $radius, $size - $radius)
                if (($dx * $dx + $dy * $dy) -le ($radius * $radius)) { ++$inside }
            }
        }
        $offset = ($y * $size + $x) * 4
        $rgba[$offset] = 255
        $rgba[$offset + 1] = 255
        $rgba[$offset + 2] = 255
        $rgba[$offset + 3] = [byte][Math]::Round(255.0 * $inside / ($samples * $samples))
    }
}

$directory = Join-Path $root 'Runtime/Resources/UI'
New-Item -ItemType Directory -Force $directory | Out-Null
$path = Join-Path $directory 'RoundedRect.png'
Write-Png $path $size $size $rgba
Write-Host "wrote $path"
