namespace SDEngine.Editor.Core.Data;

/// <summary>
/// シーンに 1 つ持つ環境の設定（RenderSettings。クラス ID 104。FR-LGT-01）。Sky は Physically Based Sky だけなので持たない。
/// SunFileId は Sun Source にするライトを持つ GameObject の fileID（<see cref="EntityId.LowBits"/>）。0 は空。
/// 参照先が消えても値を残す（同じ GUID のエンティティが戻れば、また解決できる。D-DOC-107）。
/// </summary>
public readonly record struct EnvironmentSettings(long SunFileId, float AmbientIntensity, float ReflectionIntensity)
{
    /// <summary>Unity と同じ範囲（Environment Lighting の Intensity Multiplier は 0〜8）。</summary>
    public const float MaxAmbientIntensity = 8f;

    /// <summary>Environment Reflections の Intensity Multiplier は 0〜1。</summary>
    public const float MaxReflectionIntensity = 1f;

    public static EnvironmentSettings Default { get; } = new(0, 1f, 1f);

    /// <summary>強さを範囲に収めた値。</summary>
    public EnvironmentSettings Clamped()
    {
        return this with
        {
            AmbientIntensity = Math.Clamp(AmbientIntensity, 0f, MaxAmbientIntensity),
            ReflectionIntensity = Math.Clamp(ReflectionIntensity, 0f, MaxReflectionIntensity),
        };
    }
}

/// <summary>環境の設定が変わった（<see cref="SceneDocument.SetEnvironment"/>）。</summary>
public sealed record EnvironmentChanged(EnvironmentSettings Before, EnvironmentSettings After) : SceneChange;
