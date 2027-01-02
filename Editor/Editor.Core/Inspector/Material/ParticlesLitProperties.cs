using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Commands;

namespace SDEngine.Editor.Core.Inspector.Material;

/// <summary>
/// 粒用の光を受ける材質（URP の Particles/Lit）のシェーダの参照と既定値。GUID と名前は URP と同じ（Unity で作った .mat をそのまま読むため）。
/// 既定値は C++ の <c>ParticleMaterialDesc</c>（Runtime/Asset/ParticleMaterialDesc.h）と同じ。
/// 粒用の材質に共通の項目（重ね方、Soft Particles）の名前は <see cref="ParticlesUnlitProperties"/>、ほかの項目の名前は <see cref="LitMaterialProperties"/> にある。
/// </summary>
public static class ParticlesLitProperties
{
    public const string ShaderName = "Particles/Lit";
    public const string ShaderGuid = "b7839dad95683814aa64166edc107ae2";

    public static IReadOnlyList<string> TextureNames { get; } = [LitMaterialProperties.BaseMap, LitMaterialProperties.BumpMap];

    public static IReadOnlyDictionary<string, float> FloatDefaults { get; } = new Dictionary<string, float>
    {
        [ParticlesUnlitProperties.Blend] = 0f,
        [LitMaterialProperties.Metallic] = 0f,
        [LitMaterialProperties.Smoothness] = 0.5f,
        [LitMaterialProperties.BumpScale] = 1f,
    };

    /// <summary>このシェーダへ切り替える変更。今ある色と画像は引き継ぎ、<c>_Surface</c> だけはいつも半透明にする。</summary>
    public static ShaderChange Change { get; } = new(
        ShaderGuid, ParticlesUnlitProperties.ShaderFileId, ParticlesUnlitProperties.ShaderType, TextureNames, FloatDefaults,
        ParticlesUnlitProperties.ColorDefaults,
        new Dictionary<string, float> { [ParticlesUnlitProperties.Surface] = ParticlesUnlitProperties.SurfaceTransparent });
}
