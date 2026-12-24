# セルルック（MToon）のビジュアルテスト用の派生のモデルを作る。
# 項目の variants はシーンのファイルの値しか変えられないので、MToon の値は、同梱の VRM の .meta に
# vrmMaterialOverrides を足した派生のモデルで持たせ、variants のシーン（Samples/Demo/Assets/VisualTests/mtoon/*.scene）が
# メッシュとマテリアルの GUID でそのモデルを指す。
# 派生のモデル（.vrm はハードリンク、できなければコピー）と .meta は Samples/Demo/Assets/VisualTests/Data/Generated/Mtoon/ に書く（Git に入れない）。
# GUID は上書きの中身の MD5 なので、同じ値の variants は同じモデルを使う。下の $items の値を変えたら GUID が変わるので、
# variants のシーンの GUID も合わせて直す。
# Tools/Test-Images.ps1 が、MToon の項目を回す前に呼ぶ。
# 使い方: pwsh -NoProfile -File Tools/Make-VisualMtoonVariants.ps1

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$sourceDir = Join-Path $root 'Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample'
$sourceName = 'VRM1_Constraint_Twist_Sample'
$outFolder = 'Samples/Demo/Assets/VisualTests/Data/Generated/Mtoon'
$outDir = Join-Path $root $outFolder
$utf8 = [Text.UTF8Encoding]::new($false)
New-Item -ItemType Directory -Force $outDir | Out-Null

function Get-MetaGuid([string]$relativePath) {
    $guid = [regex]::Match([IO.File]::ReadAllText((Join-Path $root $relativePath)), '(?m)^guid: ([0-9a-f]{32})').Groups[1].Value
    if (-not $guid) { throw "$relativePath に guid が無い" }
    return $guid
}
function Color($r, $g, $b, $a = 1) { "{r: $r, g: $g, b: $b, a: $a}" }
function Texture([string]$metaPath) { "{fileID: 0, guid: $(Get-MetaGuid $metaPath), type: 3}" }

# MatCap に使うテクスチャ（Color Lookup のテスト用の画像を使い回す）。
$matcapA = Texture 'Samples/Demo/Assets/VisualTests/Data/PostProcess/lut_identity_32.png.meta'
$matcapB = Texture 'Samples/Demo/Assets/VisualTests/Data/PostProcess/lut_warm_32.png.meta'

$white = Color 1 1 1
$black = Color 0 0 0
$blueShade = Color 0.1 0.1 0.7
$darkShade = Color 0.05 0.05 0.1
$outlineBlue = Color 0 0 1
# どの項目にも当てる値。Base を暗くして、光の足し分を見えるようにする。
# 影色は Base と同じにする。
$gray = Color 0.35 0.35 0.35
$common = [ordered]@{ baseColorFactor = $gray; shadeColorFactor = $gray }

# 項目の表。Mtoon は全マテリアルに当てる vrmMaterialOverrides の値（無ければ共通の値だけ）。
$items = @(
    @{ Name = 'shade_toony'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ shadeColorFactor = $gray } },
            @{ Name = 'on'; Mtoon = [ordered]@{ shadeColorFactor = $blueShade } },
            @{ Name = 'adjust_0'; Mtoon = [ordered]@{ shadeColorFactor = $blueShade; shadingToonyFactor = 0 } },
            @{ Name = 'adjust_1'; Mtoon = [ordered]@{ shadeColorFactor = $blueShade; shadingToonyFactor = 1 } })
    },
    @{ Name = 'shading_shift'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ shadeColorFactor = $darkShade; shadingToonyFactor = 0.9; shadingShiftFactor = 0 } },
            @{ Name = 'on'; Mtoon = [ordered]@{ shadeColorFactor = $darkShade; shadingToonyFactor = 0.9; shadingShiftFactor = 0.5 } },
            @{ Name = 'adjust'; Mtoon = [ordered]@{ shadeColorFactor = $darkShade; shadingToonyFactor = 0.9; shadingShiftFactor = -0.5 } })
    },
    # 受ける影は、ライトの影の有無で切り替える（MToon は Directional の影を受ける。調整は無い）。
    @{ Name = 'receive_shadow'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ shadeColorFactor = $darkShade } },
            @{ Name = 'on'; Mtoon = [ordered]@{ shadeColorFactor = $darkShade } })
    },
    # 環境光（空の SH9）を、向きで変えるか（0）、上と下の平均でならすか（1）。影色を黒にして、逆光の面に環境光だけを残す。
    @{ Name = 'gi_equalization'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ shadeColorFactor = $black; giEqualizationFactor = 0 } },
            @{ Name = 'on'; Mtoon = [ordered]@{ shadeColorFactor = $black; giEqualizationFactor = 1 } },
            @{ Name = 'adjust'; Mtoon = [ordered]@{ shadeColorFactor = $black; giEqualizationFactor = 0.5 } })
    },
    @{ Name = 'rim'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ parametricRimColorFactor = $black; parametricRimFresnelPowerFactor = 5; parametricRimLiftFactor = 0; rimLightingMixFactor = 0 } },
            @{ Name = 'on'; Mtoon = [ordered]@{ parametricRimColorFactor = $white; parametricRimFresnelPowerFactor = 5; parametricRimLiftFactor = 0; rimLightingMixFactor = 0 } },
            @{ Name = 'adjust'; Mtoon = [ordered]@{ parametricRimColorFactor = $white; parametricRimFresnelPowerFactor = 1; parametricRimLiftFactor = 0; rimLightingMixFactor = 0 } })
    },
    @{ Name = 'rim_lighting_mix'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ parametricRimColorFactor = $white; parametricRimFresnelPowerFactor = 2; parametricRimLiftFactor = 0; rimLightingMixFactor = 0 } },
            @{ Name = 'on'; Mtoon = [ordered]@{ parametricRimColorFactor = $white; parametricRimFresnelPowerFactor = 2; parametricRimLiftFactor = 0; rimLightingMixFactor = 1 } },
            @{ Name = 'adjust'; Mtoon = [ordered]@{ parametricRimColorFactor = $white; parametricRimFresnelPowerFactor = 2; parametricRimLiftFactor = 0; rimLightingMixFactor = 0.5 } })
    },
    @{ Name = 'matcap'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ matcapFactor = $black } },
            @{ Name = 'on'; Mtoon = [ordered]@{ matcapFactor = $white; matcapTexture = $matcapA } },
            @{ Name = 'adjust'; Mtoon = [ordered]@{ matcapFactor = $white; matcapTexture = $matcapB } })
    },
    @{ Name = 'emission'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ emissiveFactor = $black } },
            @{ Name = 'on'; Mtoon = [ordered]@{ emissiveFactor = (Color 0.4 0.4 0.4) } },
            @{ Name = 'adjust'; Mtoon = [ordered]@{ emissiveFactor = (Color 0.2 0.2 0.2) } })
    },
    @{ Name = 'outline'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ outlineWidthMode = 0 } },
            @{ Name = 'on'; Mtoon = [ordered]@{ outlineWidthMode = 1; outlineWidthFactor = 0.004; outlineColorFactor = $outlineBlue; outlineLightingMixFactor = 0 } },
            @{ Name = 'adjust'; Mtoon = [ordered]@{ outlineWidthMode = 2; outlineWidthFactor = 0.0025; outlineColorFactor = $outlineBlue; outlineLightingMixFactor = 0 } },
            @{ Name = 'on_far'; Mtoon = [ordered]@{ outlineWidthMode = 1; outlineWidthFactor = 0.004; outlineColorFactor = $outlineBlue; outlineLightingMixFactor = 0 } },
            @{ Name = 'adjust_far'; Mtoon = [ordered]@{ outlineWidthMode = 2; outlineWidthFactor = 0.0025; outlineColorFactor = $outlineBlue; outlineLightingMixFactor = 0 } })
    },
    @{ Name = 'alpha'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ baseColorFactor = (Color 1 1 1 0.5); alphaCutoff = 0.6; alphaMode = 0 } },
            @{ Name = 'on'; Mtoon = [ordered]@{ baseColorFactor = (Color 1 1 1 0.5); alphaCutoff = 0.6; alphaMode = 1 } },
            @{ Name = 'adjust'; Mtoon = [ordered]@{ baseColorFactor = (Color 1 1 1 0.5); alphaCutoff = 0.6; alphaMode = 2 } })
    },
    @{ Name = 'light'; Variants = @(
            @{ Name = 'off';  },
            @{ Name = 'on';  },
            @{ Name = 'adjust' })
    }
)

$meta = [IO.File]::ReadAllText((Join-Path $sourceDir "$sourceName.vrm.meta"))
$sourceGuid = Get-MetaGuid "Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample/$sourceName.vrm.meta"
if ($meta.Contains('vrmMaterialOverrides')) { throw '元の .vrm.meta に vrmMaterialOverrides がある' }
$materialCount = [regex]::Matches($meta, '(?m)^\s*- type: Material').Count
if ($materialCount -eq 0) { throw '元の .vrm.meta にマテリアルが無い' }
$sourceVrm = Join-Path $sourceDir "$sourceName.vrm"

# 上書きの値から派生のモデルを書き、その GUID を返す。
function Write-Variant($values) {
    $lines = @($values.GetEnumerator() | ForEach-Object { "      $($_.Key): $($_.Value)" })
    $hash = [Security.Cryptography.MD5]::HashData($utf8.GetBytes('mtoon:' + ($lines -join "`n")))
    $guid = [Convert]::ToHexString($hash).ToLowerInvariant()
    $vrm = Join-Path $outDir "${sourceName}_$guid.vrm"
    if (-not (Test-Path -LiteralPath $vrm)) {
        try { New-Item -ItemType HardLink -Path $vrm -Target $sourceVrm | Out-Null }
        catch { Copy-Item -LiteralPath $sourceVrm -Destination $vrm }
    }
    $text = $meta.Replace($sourceGuid, $guid).TrimEnd() + "`n  vrmMaterialOverrides:`n"
    foreach ($index in 0..($materialCount - 1)) {
        $text += "  - materialIndex: $index`n    values:`n" + ($lines -join "`n") + "`n"
    }
    [IO.File]::WriteAllText("$vrm.meta", $text, $utf8)
    return $guid
}

foreach ($item in $items) {
    foreach ($variant in $item.Variants) {
        # どの variant も、共通の値に項目の値を重ねた派生のモデルを使う。
        $values = [ordered]@{}
        foreach ($set in @($common, $variant.Mtoon | Where-Object { $_ })) {
            foreach ($entry in @($set.GetEnumerator())) { $values[$entry.Key] = $entry.Value }
        }
        Write-Variant $values | Out-Null
    }
}
Write-Host "派生のモデルを書いた: $outDir"
