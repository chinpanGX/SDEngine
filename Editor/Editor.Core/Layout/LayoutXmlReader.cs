using System.Globalization;
using System.Xml.Linq;

namespace SDEngine.Editor.Core.Layout;

/// <summary>
/// AvalonDock が保存したレイアウトの XML を読み、比べるための要約（<see cref="LayoutSummary"/>）にする。
/// AvalonDock と WPF には依存しない（`Editor.Core` は画面に依存しない）。
/// </summary>
/// <remarks>
/// 置き場は、ドキュメントの置き場（`LayoutDocumentPane`）を中央とし、それより前（横なら左、縦なら上）を Left（縦は Other）、
/// 後ろを Right（縦は Bottom）にする。ドキュメントがまったく無いレイアウトでは、横の先頭を Left、ほかを Right、縦の最後を Bottom にする。
/// 比は、基準の大きさ（引数）から根に近い順に、`DockWidth`（横に並ぶ子）と `DockHeight`（縦に並ぶ子）で子の大きさを決めて求める。
/// ピクセルの子が先に取り、残りを Star の子が分ける。Auto など読めない値が兄弟にあるときは、比を NaN にする。
/// </remarks>
public static class LayoutXmlReader
{
    /// <summary>ピクセルで書かれた大きさを比に直すときの、基準のウィンドウの大きさ（Editor のメインウィンドウの初期の大きさ）。</summary>
    public const double DefaultReferenceWidth = 1280;

    public const double DefaultReferenceHeight = 720;

    private static readonly HashSet<string> ContainerNames =
        ["RootPanel", "LayoutPanel", "LayoutDocumentPaneGroup", "LayoutAnchorablePaneGroup"];

    private static readonly HashSet<string> PaneNames = ["LayoutDocumentPane", "LayoutAnchorablePane"];

    private static readonly HashSet<string> SideNames = ["TopSide", "LeftSide", "RightSide", "BottomSide"];

    /// <exception cref="System.Xml.XmlException">XML として読めない。</exception>
    /// <exception cref="FormatException">AvalonDock のレイアウトの形ではない。</exception>
    public static LayoutSummary Read(string xml, double referenceWidth = DefaultReferenceWidth, double referenceHeight = DefaultReferenceHeight)
    {
        var root = XDocument.Parse(xml).Root;
        if (root is null || root.Name.LocalName != "LayoutRoot")
        {
            throw new FormatException("ルート要素が LayoutRoot ではない");
        }

        var panels = new List<PanelPlacement>();
        foreach (var child in root.Elements())
        {
            var name = child.Name.LocalName;
            if (name == "RootPanel")
            {
                Walk(child, [], panels, referenceWidth, referenceHeight);
            }
            else if (SideNames.Contains(name))
            {
                AddAll(child, DockRegion.AutoHide, panels);
            }
            else if (name == "FloatingWindows")
            {
                AddAll(child, DockRegion.Floating, panels);
            }
            else if (name == "Hidden")
            {
                AddAll(child, DockRegion.Hidden, panels);
            }
        }

        var duplicate = panels.GroupBy(p => p.ContentId).FirstOrDefault(g => g.Count() > 1);
        if (duplicate is not null)
        {
            throw new FormatException($"ContentId {duplicate.Key} が重複している");
        }
        return new LayoutSummary(panels);
    }

    // path: 根から element の親までの（親の要素、親の中での子の番号）。
    private static void Walk(XElement element, List<(XElement Parent, int Index)> path, List<PanelPlacement> panels, double referenceWidth, double referenceHeight)
    {
        var name = element.Name.LocalName;
        if (PaneNames.Contains(name))
        {
            var region = name == "LayoutDocumentPane" ? DockRegion.Center : RegionOf(path);
            var (width, height) = RatiosOf(path, referenceWidth, referenceHeight);
            foreach (var content in element.Elements())
            {
                if (content.Name.LocalName is not ("LayoutDocument" or "LayoutAnchorable"))
                {
                    continue;
                }
                var id = (string?)content.Attribute("ContentId");
                if (!string.IsNullOrEmpty(id))
                {
                    panels.Add(new PanelPlacement(id, region, width, height));
                }
            }
            return;
        }

        if (!ContainerNames.Contains(name))
        {
            return;
        }

        var children = element.Elements().ToList();
        for (var i = 0; i < children.Count; i++)
        {
            path.Add((element, i));
            Walk(children[i], path, panels, referenceWidth, referenceHeight);
            path.RemoveAt(path.Count - 1);
        }
    }

    private static void AddAll(XElement container, DockRegion region, List<PanelPlacement> panels)
    {
        foreach (var content in container.Descendants().Where(e => e.Name.LocalName is "LayoutAnchorable" or "LayoutDocument"))
        {
            var id = (string?)content.Attribute("ContentId");
            if (!string.IsNullOrEmpty(id))
            {
                panels.Add(new PanelPlacement(id, region, double.NaN, double.NaN));
            }
        }
    }

    private static DockRegion RegionOf(List<(XElement Parent, int Index)> path)
    {
        foreach (var (parent, index) in path)
        {
            var children = parent.Elements().ToList();
            var horizontal = IsHorizontal(parent);
            var center = children.FindIndex(ContainsDocumentPane);
            if (center >= 0)
            {
                if (index == center)
                {
                    continue;
                }
                var before = index < center;
                return horizontal
                    ? (before ? DockRegion.Left : DockRegion.Right)
                    : (before ? DockRegion.Other : DockRegion.Bottom);
            }

            // ドキュメントがまったく無いときの決め方
            if (children.Count == 1)
            {
                continue;
            }
            return horizontal
                ? (index == 0 ? DockRegion.Left : DockRegion.Right)
                : (index == children.Count - 1 ? DockRegion.Bottom : DockRegion.Other);
        }
        return DockRegion.Other;
    }

    private static bool ContainsDocumentPane(XElement element)
    {
        return element.Name.LocalName == "LayoutDocumentPane"
            || element.Descendants().Any(e => e.Name.LocalName == "LayoutDocumentPane");
    }

    // 根から順に、各階層で子に割り当てる大きさ（基準の大きさに対するピクセル）を求める。ピクセルの子が先に取り、残りを Star で分ける。
    private static (double Width, double Height) RatiosOf(List<(XElement Parent, int Index)> path, double referenceWidth, double referenceHeight)
    {
        double width = referenceWidth, height = referenceHeight;
        foreach (var (parent, index) in path)
        {
            var horizontal = IsHorizontal(parent);
            var attribute = horizontal ? "DockWidth" : "DockHeight";
            var lengths = parent.Elements().Select(e => ParseLength((string?)e.Attribute(attribute))).ToList();
            var available = horizontal ? width : height;
            var allotted = Allot(lengths, available)[index];
            if (horizontal)
            {
                width = allotted;
            }
            else
            {
                height = allotted;
            }
        }
        return (width / referenceWidth, height / referenceHeight);
    }

    private static double[] Allot(List<(double Value, bool IsStar)> lengths, double available)
    {
        if (lengths.Any(l => double.IsNaN(l.Value)))
        {
            return lengths.Select(_ => double.NaN).ToArray();
        }
        var pixels = lengths.Where(l => !l.IsStar).Sum(l => l.Value);
        var stars = lengths.Where(l => l.IsStar).Sum(l => l.Value);
        var rest = Math.Max(0, available - pixels);
        return lengths.Select(l => l.IsStar ? rest * l.Value / stars : l.Value).ToArray();
    }
    private static bool IsHorizontal(XElement container)
    {
        return (string?)container.Attribute("Orientation") != "Vertical";
    }

    // GridLength の文字列。省略と "*" は 1*、"N*" は N の Star、数値はピクセル。Auto などは読めないので NaN。
    // AvalonDock は、パネル（Anchorable）の大きさをピクセルで保存する（Star で書いても読み込みで固定の幅になる）ので、ピクセルも読む。
    private static (double Value, bool IsStar) ParseLength(string? text)
    {
        if (string.IsNullOrWhiteSpace(text))
        {
            return (1.0, true);
        }
        text = text.Trim();
        if (text == "*")
        {
            return (1.0, true);
        }
        if (text.EndsWith('*'))
        {
            return double.TryParse(text.AsSpan(0, text.Length - 1), NumberStyles.Float, CultureInfo.InvariantCulture, out var star) && star > 0
                ? (star, true)
                : (double.NaN, true);
        }
        return double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var pixels) && pixels >= 0
            ? (pixels, false)
            : (double.NaN, false);
    }
}