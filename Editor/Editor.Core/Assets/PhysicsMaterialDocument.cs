namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Physics Material の値。不変。既定の値と混ぜ方の番号は、Runtime（C++ の <c>PhysicsMaterialData</c>）と同じ。
/// </summary>
public sealed record PhysicsMaterialData
{
    public float DynamicFriction { get; init; } = 0.6f;

    public float StaticFriction { get; init; } = 0.6f;

    public float Bounciness { get; init; }

    /// <summary><see cref="PhysicsMaterialOptions.Combines"/> の添字。</summary>
    public int FrictionCombine { get; init; }

    /// <summary><see cref="PhysicsMaterialOptions.Combines"/> の添字。</summary>
    public int BounceCombine { get; init; }

    public static PhysicsMaterialData Default { get; } = new();

    /// <summary>摩擦を 0 以上、Bounciness を 0〜1 に収めた写し。読み込みと Inspector が、同じ決まりで収める。</summary>
    public PhysicsMaterialData Clamp()
    {
        return this with
        {
            DynamicFriction = Math.Max(DynamicFriction, 0f),
            StaticFriction = Math.Max(StaticFriction, 0f),
            Bounciness = Math.Clamp(Bounciness, 0f, 1f),
        };
    }
}

public static class PhysicsMaterialOptions
{
    /// <summary>添字が混ぜ方の番号（Unity の PhysicsMaterialCombine と同じ）。優先の順ではない。</summary>
    public static IReadOnlyList<string> Combines { get; } = ["Average", "Multiply", "Minimum", "Maximum"];
}

/// <summary>
/// メモリ上の Physics Material（<c>.physicMaterial</c>）。
/// 編集は <see cref="PhysicsMaterialCommands"/> の Undo のコマンドで行う。
/// </summary>
public sealed class PhysicsMaterialDocument(string? path = null, PhysicsMaterialData? data = null)
    : SettingsAssetDocument<PhysicsMaterialData>(path, data ?? PhysicsMaterialData.Default)
{
    public PhysicsMaterialData Data => Value;

    private protected override string Label => "Physics Material";

    private protected override string Write()
    {
        return PhysicsMaterialSerializer.Write(this);
    }
}
