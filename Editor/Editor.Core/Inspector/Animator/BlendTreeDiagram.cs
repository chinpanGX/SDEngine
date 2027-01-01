using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Inspector.Animator;

/// <summary>Blend Tree の図の点の計算。どれも、幅と高さを 1 とした座標で返す。左上が (0, 0)。有限でない値は 0 として扱う。</summary>
internal static class BlendTreeDiagram
{
    // 点が図の縁で切れないように、中央から縁までの 0.5 より小さくする。
    private const double PointRadius = 0.45;

    /// <summary>1D の、子ごとの重みの三角。上が重み 1。並びは子の順。</summary>
    public static IReadOnlyList<IReadOnlyList<GraphPosition>> Triangles(IReadOnlyList<float> thresholds)
    {
        var order = Enumerable.Range(0, thresholds.Count).OrderBy(i => Finite(thresholds[i])).ToList();
        var min = order.Count == 0 ? 0 : Finite(thresholds[order[0]]);
        var width = order.Count == 0 ? 0 : Finite(thresholds[order[^1]]) - min;
        var x = order.Select(i => width == 0 ? 0.5f : (float)((Finite(thresholds[i]) - min) / width)).ToList();
        var triangles = new IReadOnlyList<GraphPosition>[order.Count];
        for (var i = 0; i < order.Count; i++)
        {
            triangles[order[i]] =
            [
                i == 0 ? new GraphPosition(0, 0) : new GraphPosition(x[i - 1], 1),
                new GraphPosition(x[i], 0),
                i == order.Count - 1 ? new GraphPosition(1, 0) : new GraphPosition(x[i + 1], 1),
            ];
        }
        return triangles;
    }

    /// <summary>2D の子の点。縦と横の比を保ち、y は上を正にする。</summary>
    public static IReadOnlyList<GraphPosition> Points(IReadOnlyList<GraphPosition> positions)
    {
        var radius = positions.Select(position => Math.Max(Math.Abs(Finite(position.X)), Math.Abs(Finite(position.Y)))).DefaultIfEmpty().Max();
        var scale = radius == 0 ? 0 : PointRadius / radius;
        return
        [
            .. positions.Select(position =>
                new GraphPosition((float)(0.5 + (Finite(position.X) * scale)), (float)(0.5 - (Finite(position.Y) * scale)))),
        ];
    }

    private static double Finite(float value)
    {
        return float.IsFinite(value) ? value : 0;
    }
}
