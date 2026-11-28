using SDEngine.Editor.Core.Layout;
using Xunit;

namespace SDEngine.Editor.Tests.Layout;

// 既定レイアウトが Unity と同じ配置。
public class DefaultLayoutTests
{
    [Fact]
    public void DefaultLayoutMatchesTheUnityLayout()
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
        Assert.Equal(new[] { PanelIds.Project, PanelIds.Console, PanelIds.RenderingDebugger }, actual.TabsIn(DockRegion.Bottom));
    }

    [Fact]
    public void DefaultLayoutHasExactlyTheSevenPanels()
    {
        var actual = LayoutXmlReader.Read(File.ReadAllText(TestPaths.DefaultLayoutXml));

        Assert.Equal(PanelIds.All.Order(), actual.Panels.Keys.Order());
    }
}
