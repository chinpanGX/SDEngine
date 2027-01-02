using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Commands;

namespace SDEngine.Editor.Core.Inspector.Material;

/// <summary>
/// 粒用の光を受けない材質（URP の Particles/Unlit）のシェーダの参照、プロパティ名、既定値。
/// GUID、名前、重ね方の番号は URP と同じにしてある（Unity で作った .mat をそのまま読むため）。
/// 既定値は C++ の <c>ParticleMaterialDesc</c>（Runtime/Asset/ParticleMaterialDesc.h）と同じ。
/// </summary>
public static class ParticlesUnlitProperties
{
    public const string ShaderName = "Particles/Unlit";
    public const string ShaderGuid = "0406db5a14f94604a8c57ccfbc9f3b46";
    public const long ShaderFileId = 4800000;

    /// <summary><c>m_Shader</c> の type。パッケージのシェーダは 3。</summary>
    public const int ShaderType = 3;

    public const string BaseMap = "_BaseMap";
    public const string BaseColor = "_BaseColor";
    public const string EmissionColor = "_EmissionColor";
    public const string Surface = "_Surface";
    public const string Blend = "_Blend";
    public const string SoftParticlesEnabled = "_SoftParticlesEnabled";
    public const string SoftNearFade = "_SoftParticlesNearFadeDistance";
    public const string SoftFarFade = "_SoftParticlesFarFadeDistance";

    /// <summary><c>_Surface</c> の半透明。粒はいつも半透明で書く。</summary>
    public const float SurfaceTransparent = 1f;

    public static IReadOnlyList<string> TextureNames { get; } = [BaseMap];

    public static IReadOnlyDictionary<string, float> FloatDefaults { get; } = new Dictionary<string, float> { [Blend] = 0f };

    /// <summary>
    /// Soft Particles の既定値。<see cref="FloatDefaults"/> に入れると、シェーダを切り替えただけで .mat に書かれるので、分ける。
    /// </summary>
    public static IReadOnlyDictionary<string, float> SoftParticlesDefaults { get; } = new Dictionary<string, float>
    {
        [SoftParticlesEnabled] = 0f,
        [SoftNearFade] = 0f,
        [SoftFarFade] = 1f,
    };

    public static IReadOnlyDictionary<string, MaterialColor> ColorDefaults { get; } = new Dictionary<string, MaterialColor>
    {
        [BaseColor] = new MaterialColor(1, 1, 1, 1),
        [EmissionColor] = new MaterialColor(0, 0, 0, 1),
    };

    /// <summary>Blending Mode の選択肢（<c>_Blend</c> の 0〜3）。</summary>
    public static IReadOnlyList<string> BlendModes { get; } = ["Alpha", "Premultiply", "Additive", "Multiply"];

    /// <summary>このシェーダへ切り替える変更。今ある色と画像は引き継ぎ、<c>_Surface</c> だけはいつも半透明にする。</summary>
    public static ShaderChange Change { get; } = new(
        ShaderGuid, ShaderFileId, ShaderType, TextureNames, FloatDefaults, ColorDefaults,
        new Dictionary<string, float> { [Surface] = SurfaceTransparent });
}
