# 粒の既定の画像（丸くぼけた絵）を作る。実行: pwsh -NoProfile -File Tools/New-ParticleTexture.ps1
# 作るもの:
#   Runtime/Resources/Particles/DefaultParticle.png   128x128。中心が白でほぼ不透明、縁で透明
# R、G、B にも、アルファと同じ値を書く。Premultiply では、アルファ 0 の所にも色が足されるので、
# 縁の色を 0 にして、四角が見えないようにする。値は sRGB の保存値で、リニアから直さない。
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

$size = 128
$center = ($size - 1) / 2.0
$rgba = [byte[]]::new($size * $size * 4)
for ($y = 0; $y -lt $size; ++$y) {
    for ($x = 0; $x -lt $size; ++$x) {
        # 縁と角は r が 1 になり、値は 0。
        $r = [Math]::Min(1.0, [Math]::Sqrt(($x - $center) * ($x - $center) + ($y - $center) * ($y - $center)) / $center)
        $value = [byte][Math]::Round(255.0 * [Math]::Pow(1.0 - [Math]::Pow($r, 1.5), 2.6))
        $offset = ($y * $size + $x) * 4
        $rgba[$offset] = $value
        $rgba[$offset + 1] = $value
        $rgba[$offset + 2] = $value
        $rgba[$offset + 3] = $value
    }
}

$directory = Join-Path $root 'Runtime/Resources/Particles'
New-Item -ItemType Directory -Force $directory | Out-Null
$path = Join-Path $directory 'DefaultParticle.png'
Write-Png $path $size $size $rgba
Write-Host "wrote $path"
