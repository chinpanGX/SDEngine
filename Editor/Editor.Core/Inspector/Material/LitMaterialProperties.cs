using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Inspector.Material;

/// <summary>
/// S-09 の行と、URP の Lit のプロパティ名の対応表、範囲、既定値（25_Inspector S-09。D-RND-03）。
/// 既定値は C++ の <c>LitMaterialDesc</c>（Runtime/Asset/LitMaterialDesc.h）と同じ（Unity の Lit.shader で確かめられていない値は、そちらに合わせた）。
/// </summary>
public static class LitMaterialProperties
{
    public const string BaseMap = "_BaseMap";
    public const string BaseColor = "_BaseColor";
    public const string MetallicGlossMap = "_MetallicGlossMap";
    public const string Metallic = "_Metallic";
    public const string Smoothness = "_Smoothness";
    public const string BumpMap = "_BumpMap";
    public const string BumpScale = "_BumpScale";
    public const string OcclusionMap = "_OcclusionMap";
    public const string OcclusionStrength = "_OcclusionStrength";
    public const string EmissionMap = "_EmissionMap";
    public const string EmissionColor = "_EmissionColor";
    public const string Surface = "_Surface";
    public const string AlphaClip = "_AlphaClip";
    public const string Cutoff = "_Cutoff";
    public const string Cull = "_Cull";

    /// <summary>URP の <c>_Cull</c>。0 が Off（両面）、2 が Back。</summary>
    public const float CullOff = 0f;

    public const float CullBack = 2f;

    /// <summary>Texture2D の assetType。</summary>
    public const string TextureAssetType = "Texture2D";

    public static IReadOnlyList<string> TextureNames { get; } = [BaseMap, MetallicGlossMap, BumpMap, OcclusionMap, EmissionMap];

    public static IReadOnlyDictionary<string, float> FloatDefaults { get; } = new Dictionary<string, float>
    {
        [Metallic] = 0f,
        [Smoothness] = 0.5f,
        [BumpScale] = 1f,
        [OcclusionStrength] = 1f,
        [Surface] = 0f,
        [AlphaClip] = 0f,
        [Cutoff] = 0.5f,
        [Cull] = CullBack,
    };

    public static IReadOnlyDictionary<string, MaterialColor> ColorDefaults { get; } = new Dictionary<string, MaterialColor>
    {
        [BaseColor] = new MaterialColor(1, 1, 1, 1),
        [EmissionColor] = new MaterialColor(0, 0, 0, 1),
    };

    /// <summary>Surface Type の選択肢（<c>_Surface</c> の 0、1）。</summary>
    public static IReadOnlyList<string> SurfaceTypes { get; } = ["Opaque", "Transparent"];
}
