namespace SDEngine.Editor.Core.Inspector.Material;

/// <summary>MToon の行の種類。</summary>
public enum MToonRowKind
{
    Choice,
    Toggle,
    Slider,
    Color,
    Texture,
}

/// <summary>MToon の Inspector の行 1 つの定義（画面の名前、UI 自動化の行名、VRMC_materials_mtoon のキー、範囲）。</summary>
public sealed record MToonRowSpec(MToonRowKind Kind, string Label, string Id, string Key, float Minimum = 0f, float Maximum = 1f, IReadOnlyList<string>? Choices = null);

/// <summary>MToon の節と行の表（S-11）。行を足すのはここに 1 行足すだけ。</summary>
public static class MToonMaterialProperties
{
    public static readonly IReadOnlyList<string> AlphaModes = ["Opaque", "Mask", "Blend"];

    public static readonly IReadOnlyList<string> OutlineWidthModes = ["None", "World Coordinates", "Screen Coordinates"];

    /// <summary>節の名前、UI 自動化の節の名前、行。</summary>
    public static readonly IReadOnlyList<(string Title, string Id, IReadOnlyList<MToonRowSpec> Rows)> Sections =
    [
        ("Rendering", "Rendering",
        [
            new(MToonRowKind.Choice, "Alpha Mode", "AlphaMode", "alphaMode", Choices: AlphaModes),
            new(MToonRowKind.Slider, "Cutoff", "Cutoff", "alphaCutoff"),
            new(MToonRowKind.Toggle, "Double Sided", "DoubleSided", "doubleSided"),
            new(MToonRowKind.Toggle, "Transparent ZWrite", "TransparentZWrite", "transparentWithZWrite"),
            new(MToonRowKind.Slider, "Render Queue Offset", "RenderQueueOffset", "renderQueueOffsetNumber", -9f, 9f),
        ]),
        ("Lighting", "Lighting",
        [
            new(MToonRowKind.Color, "Lit Color", "LitColor", "baseColorFactor"),
            new(MToonRowKind.Color, "Shade Color", "ShadeColor", "shadeColorFactor"),
            new(MToonRowKind.Slider, "Shading Shift", "ShadingShift", "shadingShiftFactor", -1f, 1f),
            new(MToonRowKind.Slider, "Shading Toony", "ShadingToony", "shadingToonyFactor"),
        ]),
        ("GI", "GI",
        [
            new(MToonRowKind.Slider, "GI Equalization", "GIEqualization", "giEqualizationFactor"),
        ]),
        ("Emission", "Emission",
        [
            new(MToonRowKind.Color, "Emission", "Emission", "emissiveFactor"),
        ]),
        ("Rim", "Rim",
        [
            new(MToonRowKind.Color, "MatCap", "MatCap", "matcapFactor"),
            new(MToonRowKind.Color, "Parametric Rim Color", "ParametricRimColor", "parametricRimColorFactor"),
            new(MToonRowKind.Slider, "Rim Fresnel Power", "RimFresnelPower", "parametricRimFresnelPowerFactor", 0f, 100f),
            new(MToonRowKind.Slider, "Rim Lift", "RimLift", "parametricRimLiftFactor"),
            new(MToonRowKind.Slider, "Rim Lighting Mix", "RimLightingMix", "rimLightingMixFactor"),
        ]),
        ("Outline", "Outline",
        [
            new(MToonRowKind.Choice, "Outline Width Mode", "OutlineWidthMode", "outlineWidthMode", Choices: OutlineWidthModes),
            new(MToonRowKind.Slider, "Outline Width", "OutlineWidth", "outlineWidthFactor"),
            new(MToonRowKind.Color, "Outline Color", "OutlineColor", "outlineColorFactor"),
            new(MToonRowKind.Slider, "Outline Lighting Mix", "OutlineLightingMix", "outlineLightingMixFactor"),
        ]),
        ("Textures", "Textures",
        [
            new(MToonRowKind.Texture, "Base Map", "BaseMap", "baseColorTexture"),
            new(MToonRowKind.Texture, "Shade Multiply", "ShadeMultiply", "shadeMultiplyTexture"),
            new(MToonRowKind.Texture, "Shading Shift Map", "ShadingShiftMap", "shadingShiftTexture"),
            new(MToonRowKind.Texture, "Normal Map", "NormalMap", "normalTexture"),
            new(MToonRowKind.Texture, "Emission Map", "EmissionMap", "emissiveTexture"),
            new(MToonRowKind.Texture, "MatCap Map", "MatCapMap", "matcapTexture"),
            new(MToonRowKind.Texture, "Rim Multiply Texture", "RimMultiplyTexture", "rimMultiplyTexture"),
            new(MToonRowKind.Texture, "Outline Width Multiply", "OutlineWidthMultiply", "outlineWidthMultiplyTexture"),
        ]),
    ];
}
