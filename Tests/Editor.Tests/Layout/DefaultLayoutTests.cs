using SDEngine.Editor.Core.Layout;
using Xunit;

namespace SDEngine.Editor.Tests.Layout;

// 受け入れ条件 2（FR-EDT-04）。既定レイアウトが S-01 と同じ配置。
public class DefaultLayoutTests
{
    [Fact]
    public void DefaultLayoutMatchesS01()
    {
        var xml = File.ReadAllText(TestPaths.DefaultLayoutXml);
        var actual = LayoutXmlReader.Read(xml);

        var differences = LayoutComparer.Compare(S01Layout.Expected, actual, ratioTolerance: 0.05);

        Assert.Empty(differences);
    }

    [Fact]
    public void CenterAndBottomTabsAreInS01Order()
    {
        var actual = LayoutXmlReader.Read(File.ReadAllText(TestPaths.DefaultLayoutXml));

        Assert.Equal(new[] { PanelIds.Scene, PanelIds.Game }, actual.TabsIn(DockRegion.Center));
        Assert.Equal(new[] { PanelIds.Project, PanelIds.Console, PanelIds.RenderingDebugger, PanelIds.Lighting }, actual.TabsIn(DockRegion.Bottom));
    }

    [Fact]
    public void DefaultLayoutHasExactlyTheEightPanels()
    {
        var actual = LayoutXmlReader.Read(File.ReadAllText(TestPaths.DefaultLayoutXml));

        Assert.Equal(PanelIds.All.Order(), actual.Panels.Keys.Order());
    }
}
