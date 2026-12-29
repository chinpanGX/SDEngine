using System.Numerics;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>アンカーのプリセット 1 つ。</summary>
/// <param name="Key">UI 自動化の ID に使う名前（<c>TopLeft</c> など）。</param>
/// <param name="Name">画面に出す名前（<c>Top Left</c> など）。</param>
public sealed record AnchorPreset(string Key, string Name, Vector2 Min, Vector2 Max)
{
    /// <summary>横の名前（<c>left</c>、<c>center</c>、<c>right</c>、<c>stretch</c>）。一覧の列の見出しと同じ。</summary>
    public string Horizontal { get; init; } = "";

    /// <summary>縦の名前（<c>top</c>、<c>middle</c>、<c>bottom</c>、<c>stretch</c>）。一覧の行の見出しと同じ。</summary>
    public string Vertical { get; init; } = "";
}

/// <summary>アンカーの 16 個のプリセット。値は Unity と同じ。</summary>
public static class AnchorPresets
{
    // 縦は y のアンカー、横は x のアンカー。Stretch だけ、最小と最大が違う。
    private static readonly (string Name, float Min, float Max)[] Vertical =
        [("Top", 1f, 1f), ("Middle", 0.5f, 0.5f), ("Bottom", 0f, 0f), ("Stretch", 0f, 1f)];

    private static readonly (string Name, float Min, float Max)[] Horizontal =
        [("Left", 0f, 0f), ("Center", 0.5f, 0.5f), ("Right", 1f, 1f), ("Stretch", 0f, 1f)];

    /// <summary>並びは、縦が Top、Middle、Bottom、Stretch の順。その中で、横が Left、Center、Right、Stretch の順。</summary>
    public static IReadOnlyList<AnchorPreset> All { get; } =
    [
        .. Vertical.SelectMany(v => Horizontal.Select(h => new AnchorPreset(
            v.Name + h.Name, $"{v.Name} {h.Name}", new Vector2(h.Min, v.Min), new Vector2(h.Max, v.Max))
        {
            Horizontal = h.Name.ToLowerInvariant(),
            Vertical = v.Name.ToLowerInvariant(),
        })),
    ];

    /// <summary>アンカーが同じプリセット。どれとも違えば null。</summary>
    public static AnchorPreset? Find(Vector2 min, Vector2 max)
    {
        return All.FirstOrDefault(preset => preset.Min == min && preset.Max == max);
    }
}
