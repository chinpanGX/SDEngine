namespace SDEngine.Editor.Core.Layout;

/// <summary>パネルの置き場。既定レイアウトの 4 つと、AvalonDock の保存形式に現れるそのほかの状態。</summary>
public enum DockRegion
{
    Left,
    Center,
    Right,
    Bottom,

    /// <summary>フロートのウィンドウ。</summary>
    Floating,

    /// <summary>自動で隠した（AutoHide）パネル。</summary>
    AutoHide,

    /// <summary>閉じて隠したパネル（`Hidden`）。</summary>
    Hidden,

    /// <summary>上のどれにも当てはまらない置き場（中央の上など）。</summary>
    Other,
}

/// <summary>
/// パネル 1 つの置き場と大きさの比。
/// 比は、ウィンドウ全体に対する幅と高さの割合（0〜1）。フロートや隠したパネルのように比が決まらないときは NaN。
/// </summary>
public sealed record PanelPlacement(string ContentId, DockRegion Region, double WidthRatio, double HeightRatio);

/// <summary>
/// レイアウトを比べるための要約。パネルごとの置き場、タブの並び、幅と高さの比だけを持つ。
/// XML の全文は持たない（AvalonDock の版で崩れるため）。
/// </summary>
public sealed class LayoutSummary
{
    private readonly IReadOnlyList<PanelPlacement> _inOrder;

    /// <param name="panelsInOrder">レイアウトに現れた順（タブの並びはこの順）。</param>
    public LayoutSummary(IReadOnlyList<PanelPlacement> panelsInOrder)
    {
        _inOrder = panelsInOrder;
        Panels = panelsInOrder.ToDictionary(p => p.ContentId);
    }

    /// <summary>ContentId から引く。</summary>
    public IReadOnlyDictionary<string, PanelPlacement> Panels { get; }

    /// <summary>置き場にあるパネルの ContentId を、タブの並びで返す。</summary>
    public IReadOnlyList<string> TabsIn(DockRegion region)
    {
        return _inOrder.Where(p => p.Region == region).Select(p => p.ContentId).ToList();
    }
}
