# セルルック（MToon）のビジュアルテスト用の派生のモデルを作る。
# 項目の variants はシーンのファイルの値しか変えられないので、MToon の値は、同梱の VRM の .meta に
# vrmMaterialOverrides を足した派生のモデルで持たせ、シーンのメッシュとマテリアルの GUID を variants で差し替える。
# 派生のモデル（.vrm はハードリンク、できなければコピー）と .meta は Tests/Data/Generated/Mtoon/ に書く（Git に入れない）。
# --visual-item の経路は --asset-root を Tests/Data の下だけ受けるので、Build/ には置けない。
# GUID は上書きの中身の MD5 なので、同じ値の variants は同じモデルを使う。
# -WriteItems を付けると、シーン Tests/Scenes/visual/mtoon/mtoon.scene と、項目の JSON も書き直す。
# 値と応答の期待は、下の $items の表だけに持つ。測る領域は mtoon.regions.json に手で書く。
# 使い方: pwsh -NoProfile -File Tools/Make-VisualMtoonVariants.ps1 [-WriteItems]
param([switch]$WriteItems)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$sourceDir = Join-Path $root 'Assets/Characters/VRM1_Constraint_Twist_Sample'
$sourceName = 'VRM1_Constraint_Twist_Sample'
$outFolder = 'Tests/Data/Generated/Mtoon'
$outDir = Join-Path $root $outFolder
$itemFolder = 'Tests/Scenes/visual/mtoon'
$utf8 = [Text.UTF8Encoding]::new($false)
New-Item -ItemType Directory -Force $outDir | Out-Null

function Get-MetaGuid([string]$relativePath) {
    $guid = [regex]::Match([IO.File]::ReadAllText((Join-Path $root $relativePath)), '(?m)^guid: ([0-9a-f]{32})').Groups[1].Value
    if (-not $guid) { throw "$relativePath に guid が無い" }
    return $guid
}
function Color($r, $g, $b, $a = 1) { "{r: $r, g: $g, b: $b, a: $a}" }
function Texture([string]$metaPath) { "{fileID: 0, guid: $(Get-MetaGuid $metaPath), type: 3}" }
function Light([string]$key, $value) { @{ file_id = 22; key = $key; value = $value } }

# MatCap に使うテクスチャ（Tests/Data の既存の画像。--asset-root は Tests/Data からの相対で走査に足す）。
$matcapFolders = @('PostProcess')
$matcapA = Texture 'Tests/Data/PostProcess/lut_identity_32.png.meta'
$matcapB = Texture 'Tests/Data/PostProcess/lut_warm_32.png.meta'

# シーンのライトは 300 lux（Toon の光は強さに露出を掛けた値で、この強さで直接光が環境光と同じくらいになる）。
# 暗くするときは 30、消すときは 0。遠いカメラは距離を 3 倍にする。
$dimLight = Light 'm_Intensity' 30
$noLight = Light 'm_Intensity' 0
$farCamera = @{ file_id = 11; key = 'm_LocalPosition'; value = '{x: 0, y: 1.3, z: -3.9}' }
$caster = @{ file_id = 60; key = 'm_IsActive'; value = 1 }
$white = Color 1 1 1
$black = Color 0 0 0
$blueShade = Color 0.1 0.1 0.7
$darkShade = Color 0.05 0.05 0.1
$outlineBlue = Color 0 0 1
# どの項目にも当てる値。環境光は一様な白（Lit の色がそのまま出る）なので、Base を暗くして光の足し分を見えるようにする。
# 影色は Base と同じにする。
$gray = Color 0.35 0.35 0.35
$common = [ordered]@{ baseColorFactor = $gray; shadeColorFactor = $gray }

# 項目の表。Mtoon は全マテリアルに当てる vrmMaterialOverrides の値、Scene はシーンの値の上書き。
$items = @(
    @{ Name = 'shade_toony'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ shadeColorFactor = $gray } },
            @{ Name = 'on'; Mtoon = [ordered]@{ shadeColorFactor = $blueShade } },
            @{ Name = 'adjust_0'; Mtoon = [ordered]@{ shadeColorFactor = $blueShade; shadingToonyFactor = 0 } },
            @{ Name = 'adjust_1'; Mtoon = [ordered]@{ shadeColorFactor = $blueShade; shadingToonyFactor = 1 } });
        Responses = @(
            @{ region = 'shade'; metric = 'red_mean'; order = @('on', 'off') },
            @{ region = 'shade'; metric = 'blue_mean'; order = @('off', 'on') },
            @{ region = 'boundary'; metric = 'luminance_variance'; order = @('adjust_0', 'adjust_1') })
    },
    @{ Name = 'shading_shift'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ shadeColorFactor = $darkShade; shadingToonyFactor = 0.9; shadingShiftFactor = 0 } },
            @{ Name = 'on'; Mtoon = [ordered]@{ shadeColorFactor = $darkShade; shadingToonyFactor = 0.9; shadingShiftFactor = 0.5 } },
            @{ Name = 'adjust'; Mtoon = [ordered]@{ shadeColorFactor = $darkShade; shadingToonyFactor = 0.9; shadingShiftFactor = -0.5 } });
        Responses = @(@{ region = 'body'; metric = 'luminance_mean'; order = @('adjust', 'off', 'on') })
    },
    # 受ける影は、ライトの影の有無で切り替える（MToon は Directional の影を受ける。調整は無い）。
    @{ Name = 'receive_shadow'; Variants = @(
            @{ Name = 'off'; Scene = @($caster, (Light 'm_ShadowType' 0)); Mtoon = [ordered]@{ shadeColorFactor = $darkShade } },
            @{ Name = 'on'; Scene = @($caster, (Light 'm_ShadowType' 1)); Mtoon = [ordered]@{ shadeColorFactor = $darkShade } });
        Responses = @(@{ region = 'shadow'; metric = 'luminance_mean'; order = @('on', 'off') })
    },
    @{ Name = 'rim'; Variants = @(
            @{ Name = 'off'; Scene = @($noLight); Mtoon = [ordered]@{ parametricRimColorFactor = $black; parametricRimFresnelPowerFactor = 5; parametricRimLiftFactor = 0; rimLightingMixFactor = 0 } },
            @{ Name = 'on'; Scene = @($noLight); Mtoon = [ordered]@{ parametricRimColorFactor = $white; parametricRimFresnelPowerFactor = 5; parametricRimLiftFactor = 0; rimLightingMixFactor = 0 } },
            @{ Name = 'adjust'; Scene = @($noLight); Mtoon = [ordered]@{ parametricRimColorFactor = $white; parametricRimFresnelPowerFactor = 1; parametricRimLiftFactor = 0; rimLightingMixFactor = 0 } });
        Responses = @(
            @{ region = 'rim'; metric = 'luminance_mean'; order = @('off', 'on') },
            @{ region = 'rim'; metric = 'luminance_mean'; order = @('on', 'adjust') })
    },
    @{ Name = 'rim_lighting_mix'; Variants = @(
            @{ Name = 'off'; Scene = @($dimLight); Mtoon = [ordered]@{ parametricRimColorFactor = $white; parametricRimFresnelPowerFactor = 2; parametricRimLiftFactor = 0; rimLightingMixFactor = 0 } },
            @{ Name = 'on'; Scene = @($dimLight); Mtoon = [ordered]@{ parametricRimColorFactor = $white; parametricRimFresnelPowerFactor = 2; parametricRimLiftFactor = 0; rimLightingMixFactor = 1 } },
            @{ Name = 'adjust'; Scene = @($dimLight); Mtoon = [ordered]@{ parametricRimColorFactor = $white; parametricRimFresnelPowerFactor = 2; parametricRimLiftFactor = 0; rimLightingMixFactor = 0.5 } });
        Responses = @(@{ region = 'rim'; metric = 'luminance_mean'; order = @('on', 'adjust', 'off') })
    },
    @{ Name = 'matcap'; Args = @($matcapFolders | ForEach-Object { '--asset-root'; $_ }); Variants = @(
            @{ Name = 'off'; Scene = @($noLight); Mtoon = [ordered]@{ matcapFactor = $black } },
            @{ Name = 'on'; Scene = @($noLight); Mtoon = [ordered]@{ matcapFactor = $white; matcapTexture = $matcapA } },
            @{ Name = 'adjust'; Scene = @($noLight); Mtoon = [ordered]@{ matcapFactor = $white; matcapTexture = $matcapB } });
        Responses = @(
            @{ region = 'shade'; metric = 'luminance_mean'; order = @('off', 'on') },
            @{ region = 'shade'; metric = 'luminance_mean'; order = @('off', 'adjust') },
            @{ region = 'shade'; metric = 'red_mean'; order = @('off', 'adjust') })
    },
    @{ Name = 'emission'; Variants = @(
            @{ Name = 'off'; Scene = @($noLight); Mtoon = [ordered]@{ emissiveFactor = $black } },
            @{ Name = 'on'; Scene = @($noLight); Mtoon = [ordered]@{ emissiveFactor = (Color 0.4 0.4 0.4) } },
            @{ Name = 'adjust'; Scene = @($noLight); Mtoon = [ordered]@{ emissiveFactor = (Color 0.2 0.2 0.2) } });
        Responses = @(@{ region = 'body'; metric = 'luminance_mean'; order = @('off', 'adjust', 'on') })
    },
    @{ Name = 'outline'; Variants = @(
            @{ Name = 'off'; Scene = @($noLight); Mtoon = [ordered]@{ outlineWidthMode = 0 } },
            @{ Name = 'on'; Scene = @($noLight); Mtoon = [ordered]@{ outlineWidthMode = 1; outlineWidthFactor = 0.004; outlineColorFactor = $outlineBlue; outlineLightingMixFactor = 0 } },
            @{ Name = 'adjust'; Scene = @($noLight); Mtoon = [ordered]@{ outlineWidthMode = 2; outlineWidthFactor = 0.0025; outlineColorFactor = $outlineBlue; outlineLightingMixFactor = 0 } },
            @{ Name = 'on_far'; Scene = @($noLight, $farCamera); Mtoon = [ordered]@{ outlineWidthMode = 1; outlineWidthFactor = 0.004; outlineColorFactor = $outlineBlue; outlineLightingMixFactor = 0 } },
            @{ Name = 'adjust_far'; Scene = @($noLight, $farCamera); Mtoon = [ordered]@{ outlineWidthMode = 2; outlineWidthFactor = 0.0025; outlineColorFactor = $outlineBlue; outlineLightingMixFactor = 0 } });
        Responses = @(
            @{ region = 'arm'; metric = 'blue_mean'; order = @('off', 'on') },
            @{ region = 'arm'; metric = 'blue_mean'; order = @('off', 'adjust') },
            @{ region = 'arm'; metric = 'blue_mean'; order = @('adjust', 'on') },
            @{ region = 'arm_far'; metric = 'blue_mean'; order = @('on_far', 'adjust_far') })
    },
    @{ Name = 'alpha'; Variants = @(
            @{ Name = 'off'; Mtoon = [ordered]@{ baseColorFactor = (Color 1 1 1 0.5); alphaCutoff = 0.6; alphaMode = 0 } },
            @{ Name = 'on'; Mtoon = [ordered]@{ baseColorFactor = (Color 1 1 1 0.5); alphaCutoff = 0.6; alphaMode = 1 } },
            @{ Name = 'adjust'; Mtoon = [ordered]@{ baseColorFactor = (Color 1 1 1 0.5); alphaCutoff = 0.6; alphaMode = 2 } });
        Responses = @(@{ region = 'body'; metric = 'luminance_mean'; order = @('on', 'adjust', 'off') })
    },
    @{ Name = 'light'; Variants = @(
            @{ Name = 'off'; Scene = @($noLight) },
            @{ Name = 'on'; Scene = @((Light 'm_Intensity' 50)) },
            @{ Name = 'adjust'; Scene = @((Light 'm_Intensity' 100), (Light 'm_Color' (Color 1 0.8 0.8))) });
        Responses = @(
            @{ region = 'lit'; metric = 'luminance_mean'; order = @('off', 'on', 'adjust') },
            @{ region = 'lit'; metric = 'red_mean'; order = @('off', 'on', 'adjust') },
            # 強さと色を変えても、セルの段の形（明暗の境目）は動かない。
            @{ region = 'boundary'; metric = 'edge_pixel_count'; order = @('on', 'adjust'); expect = 'unchanged' })
    }
)

$meta = [IO.File]::ReadAllText((Join-Path $sourceDir "$sourceName.vrm.meta"))
$sourceGuid = Get-MetaGuid "Assets/Characters/VRM1_Constraint_Twist_Sample/$sourceName.vrm.meta"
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

$scenePath = Join-Path $root "$itemFolder/mtoon.scene"
if ($WriteItems) {
    # 手本のシーンから、Point Light を除き（Directional Light 1 つにする）、ライトを左上の手前から当て、
    # マテリアルの一覧を 1 行にする（variants の 1 行の上書きで GUID を差し替えられるようにする）。
    $scene = [IO.File]::ReadAllText((Join-Path $root 'Tests/Scenes/test_toon_upper_body.scene'))
    $documents = [regex]::Split($scene, '(?m)^(?=--- !u!)') | Where-Object { $_ -notmatch '\A--- !u!\d+ &(7|71|72)\n' }
    $scene = -join $documents
    $scene = [regex]::Replace($scene, '(?m)^  m_Materials:\n((?:  - \{[^\n]*\}\n)+)', {
            param($match)
            '  m_Materials: [' + (([regex]::Matches($match.Groups[1].Value, '\{[^\n]*\}') | ForEach-Object Value) -join ', ') + "]`n"
        })
    $scene = [regex]::new('(?s)(--- !u!4 &21\n.*?m_LocalRotation: )\{[^\n]*\}').Replace(
        $scene, '${1}{x: 0.2604, y: 0.4769, z: -0.1504, w: 0.8259}', 1)
    $scene = [regex]::new('(?s)(--- !u!108 &22\n.*?m_Intensity: )[^\n]*').Replace($scene, '${1}300', 1)
    # 受ける影の項目で影を落とす立方体（ふだんは無効）。MToon のメッシュは影を落とさないので、
    # Lit の立方体を、胸からライトの方へ 1.5 m（画面の外）に置く。
    $scene = $scene.TrimEnd() + "`n" + @'
--- !u!1 &60
GameObject:
  serializedVersion: 1
  m_EntityGuid: c1000000000000000000000000000260
  m_Name: "Shadow Caster"
  m_IsActive: 0
  m_TagString: "Untagged"
  m_Layer: 0
  m_StaticEditorFlags: 0
  m_Component:
  - component: {fileID: 61}
  - component: {fileID: 62}
  - component: {fileID: 63}
--- !u!4 &61
Transform:
  serializedVersion: 1
  m_GameObject: {fileID: 60}
  m_LocalPosition: {x: -1.06, y: 2.21, z: -0.62}
  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}
  m_LocalScale: {x: 0.4, y: 0.4, z: 0.4}
  m_Children: []
  m_Father: {fileID: 0}
--- !u!33 &62
MeshFilter:
  serializedVersion: 1
  m_GameObject: {fileID: 60}
  m_Mesh: {fileID: 10202, guid: 5d3e0000000000000000000000000001, type: 0}
--- !u!23 &63
MeshRenderer:
  serializedVersion: 1
  m_GameObject: {fileID: 60}
  m_Enabled: 1
  m_Materials:
  - {fileID: 10303, guid: 5d3e0000000000000000000000000001, type: 0}

'@
    New-Item -ItemType Directory -Force (Split-Path -Parent $scenePath) | Out-Null
    [IO.File]::WriteAllText($scenePath, $scene, $utf8)
}

# シーンの SkinnedMeshRenderer の、メッシュとマテリアルの行（GUID を差し替える元）。
$sceneText = [IO.File]::ReadAllText($scenePath)
$modelLines = @()
foreach ($match in [regex]::Matches($sceneText, '(?s)--- !u!137 &(\d+)\n(.*?)(?=\n--- |\z)')) {
    foreach ($key in 'm_Mesh', 'm_Materials') {
        $line = [regex]::Match($match.Groups[2].Value, "(?m)^  ${key}: (.*)$")
        if (-not $line.Success -or -not $line.Groups[1].Value.Contains($sourceGuid)) { throw "$scenePath の $key が読めない" }
        $modelLines += @{ file_id = [long]$match.Groups[1].Value; key = $key; value = $line.Groups[1].Value }
    }
}
if ($modelLines.Count -eq 0) { throw "$scenePath に SkinnedMeshRenderer が無い" }

foreach ($item in $items) {
    $variants = @()
    foreach ($variant in $item.Variants) {
        # どの variant も、共通の値に項目の値を重ねた派生のモデルに差し替える。
        $values = [ordered]@{}
        foreach ($set in @($common, $variant.Mtoon | Where-Object { $_ })) {
            foreach ($entry in @($set.GetEnumerator())) { $values[$entry.Key] = $entry.Value }
        }
        $guid = Write-Variant $values
        $overrides = @($modelLines | ForEach-Object {
                [ordered]@{ file_id = $_.file_id; key = $_.key; value = $_.value.Replace($sourceGuid, $guid) }
            })
        foreach ($change in @($variant.Scene | Where-Object { $_ })) {
            $overrides += [ordered]@{ file_id = $change.file_id; key = $change.key; value = $change.value }
        }
        $variants += [ordered]@{ name = $variant.Name; overrides = @($overrides) }
    }
    if ($WriteItems) {
        $json = [ordered]@{
            scene     = "$itemFolder/mtoon.scene"
            args      = @('--asset-root', ($outFolder -replace '^Tests/Data/', '')) + @($item.Args | Where-Object { $_ })
            variants  = @($variants)
            responses = @($item.Responses | ForEach-Object {
                    $response = [ordered]@{ region = $_.region; metric = $_.metric; order = @($_.order) }
                    if ($_.expect) { $response.expect = $_.expect }
                    $response
                })
        }
        $jsonText = ($json | ConvertTo-Json -Depth 8).Replace("`r`n", "`n") + "`n"
        [IO.File]::WriteAllText((Join-Path $root "$itemFolder/$($item.Name).json"), $jsonText, $utf8)
    }
}
Write-Host "派生のモデルを書いた: $outDir"
