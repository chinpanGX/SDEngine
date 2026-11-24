using SDEngine.Editor.Core.Layout;

namespace SDEngine.Editor.Tests.Layout;

/// <summary>
/// S-01（22_エディタ共通 4 章）の図の文字数から作った期待値。
/// 横は左 19 文字、中央 45 文字、右 20 文字を 84 で割って 0.23 / 0.54 / 0.24。
/// 縦は Hierarchy と Scene の段が 11 行、下段が 3 行で 0.79 / 0.21。
/// </summary>
internal static class S01Layout
{
    public const double Left = 0.23;
    public const double Center = 0.54;
    public const double Right = 0.24;
    public const double Top = 0.79;
    public const double Bottom = 0.21;

    public static LayoutSummary Expected { get; } = new(
    [
        new PanelPlacement(PanelIds.Hierarchy, DockRegion.Left, Left, Top),
        new PanelPlacement(PanelIds.Scene, DockRegion.Center, Center, Top),
        new PanelPlacement(PanelIds.Game, DockRegion.Center, Center, Top),
        new PanelPlacement(PanelIds.Inspector, DockRegion.Right, Right, 1.0),
        // 下段は Hierarchy と Scene の下なので、幅は左と中央を足した比
        new PanelPlacement(PanelIds.Project, DockRegion.Bottom, Left + Center, Bottom),
        new PanelPlacement(PanelIds.Console, DockRegion.Bottom, Left + Center, Bottom),
        new PanelPlacement(PanelIds.RenderingDebugger, DockRegion.Bottom, Left + Center, Bottom),
        new PanelPlacement(PanelIds.Lighting, DockRegion.Bottom, Left + Center, Bottom),
    ]);
}
