namespace SDEngine.Editor.Core.Assets;

/// <summary>Avatar Mask の値。不変。部位の番号は、Runtime（C++ の <c>AvatarMaskPart</c>）と同じ。</summary>
public sealed record AvatarMaskData
{
    public const int PartCount = 13;

    /// <summary>添字が部位の番号。数は、いつも <see cref="PartCount"/>。真なら動かす。</summary>
    public IReadOnlyList<bool> Parts { get; init; } = Enumerable.Repeat(true, PartCount).ToList();

    /// <summary>並びは Unity の AvatarMaskBodyPart と同じ。</summary>
    public static IReadOnlyList<string> PartNames { get; } =
    [
        "Root", "Body", "Head", "Left Leg", "Right Leg", "Left Arm", "Right Arm", "Left Fingers", "Right Fingers",
        "Left Foot IK", "Right Foot IK", "Left Hand IK", "Right Hand IK",
    ];

    public static AvatarMaskData Default { get; } = new();

    public AvatarMaskData WithPart(int part, bool value)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(part);
        ArgumentOutOfRangeException.ThrowIfGreaterThanOrEqual(part, PartCount);
        var parts = Parts.ToList();
        parts[part] = value;
        return this with { Parts = parts };
    }
}

/// <summary>メモリ上の Avatar Mask（<c>.mask</c>）。</summary>
public sealed class AvatarMaskDocument(string? path = null, AvatarMaskData? data = null)
    : SettingsAssetDocument<AvatarMaskData>(path, data ?? AvatarMaskData.Default)
{
    public AvatarMaskData Data => Value;

    /// <summary>読んだファイルの <c>m_Mask</c> の文字列。新しい文書と、値が無いファイルでは null。</summary>
    internal string? SourceMask { get; init; }

    private protected override string Label => "Avatar Mask";

    private protected override string Write()
    {
        return AvatarMaskSerializer.Write(this);
    }
}
