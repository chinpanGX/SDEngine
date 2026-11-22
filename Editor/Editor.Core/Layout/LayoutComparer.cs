namespace SDEngine.Editor.Core.Layout;

/// <summary>
/// 2 つのレイアウトの要約を比べる。置き場とタブの並びは完全一致、比は許容の範囲で比べる。
/// 食い違いは文章の一覧で返す（テストの失敗の理由に出す）。
/// </summary>
public static class LayoutComparer
{
    private const double Epsilon = 1e-9;

    /// <param name="expected">期待する配置。比が NaN のパネルは、比を比べない。</param>
    /// <param name="actual">調べる配置。</param>
    /// <param name="ratioTolerance">比の許容（絶対値。0.05 は ±5%）。</param>
    /// <returns>食い違いの一覧。空なら一致。</returns>
    public static IReadOnlyList<string> Compare(LayoutSummary expected, LayoutSummary actual, double ratioTolerance)
    {
        var differences = new List<string>();

        foreach (var (id, want) in expected.Panels)
        {
            if (!actual.Panels.TryGetValue(id, out var got))
            {
                differences.Add($"パネル {id} が無い（期待: {want.Region}）");
                continue;
            }
            if (want.Region != got.Region)
            {
                differences.Add($"パネル {id} の置き場が違う（期待: {want.Region}、実際: {got.Region}）");
                continue;
            }
            CompareRatio(differences, id, "幅", want.WidthRatio, got.WidthRatio, ratioTolerance);
            CompareRatio(differences, id, "高さ", want.HeightRatio, got.HeightRatio, ratioTolerance);
        }

        foreach (var (id, extra) in actual.Panels)
        {
            if (!expected.Panels.ContainsKey(id))
            {
                differences.Add($"パネル {id} が余分にある（置き場: {extra.Region}）");
            }
        }

        foreach (var region in Enum.GetValues<DockRegion>())
        {
            // 置き場が同じパネルだけでタブの並びを比べる（無い、余分、置き場の違いは上で報告済み）
            var wantTabs = expected.TabsIn(region)
                .Where(id => actual.Panels.TryGetValue(id, out var p) && p.Region == region).ToList();
            var gotTabs = actual.TabsIn(region)
                .Where(id => expected.Panels.TryGetValue(id, out var p) && p.Region == region).ToList();
            if (!wantTabs.SequenceEqual(gotTabs))
            {
                differences.Add($"{region} のタブの並びが違う（期待: {string.Join(", ", wantTabs)}、実際: {string.Join(", ", gotTabs)}）");
            }
        }

        return differences;
    }

    private static void CompareRatio(List<string> differences, string id, string label, double want, double got, double tolerance)
    {
        if (double.IsNaN(want))
        {
            return;
        }
        if (double.IsNaN(got))
        {
            differences.Add($"パネル {id} の{label}の比が読めない（期待: {want:0.###}）");
            return;
        }
        if (Math.Abs(want - got) > tolerance + Epsilon)
        {
            differences.Add($"パネル {id} の{label}の比が許容を超える（期待: {want:0.###}、実際: {got:0.###}、許容: ±{tolerance:0.###}）");
        }
    }
}
