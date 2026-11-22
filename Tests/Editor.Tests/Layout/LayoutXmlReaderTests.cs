using SDEngine.Editor.Core.Layout;
using Xunit;

namespace SDEngine.Editor.Tests.Layout;

// 読み取りそのものを、答えの分かっている小さな XML で確かめる。
public class LayoutXmlReaderTests
{
    [Fact]
    public void ReaderFindsRegionsAndRatiosOfAKnownLayout()
    {
        // 左 1*、右 3* の 2 枚だけのレイアウト（中央のドキュメントは無い）
        const string xml = """
            <LayoutRoot>
              <RootPanel Orientation="Horizontal">
                <LayoutAnchorablePane DockWidth="1*">
                  <LayoutAnchorable Title="A" ContentId="A" />
                </LayoutAnchorablePane>
                <LayoutAnchorablePane DockWidth="3*">
                  <LayoutAnchorable Title="B" ContentId="B" />
                </LayoutAnchorablePane>
              </RootPanel>
            </LayoutRoot>
            """;

        var summary = LayoutXmlReader.Read(xml);

        Assert.Equal(DockRegion.Left, summary.Panels["A"].Region);
        Assert.Equal(0.25, summary.Panels["A"].WidthRatio, precision: 6);
        Assert.Equal(1.0, summary.Panels["A"].HeightRatio, precision: 6);
        Assert.Equal(DockRegion.Right, summary.Panels["B"].Region);
        Assert.Equal(0.75, summary.Panels["B"].WidthRatio, precision: 6);
    }

    [Fact]
    public void RatiosMultiplyAcrossNestedPanels()
    {
        // 左 (1*) と、右の縦 2 段 (3*)。右の上がドキュメント (3*)、下がパネル (1*)
        const string xml = """
            <LayoutRoot>
              <RootPanel Orientation="Horizontal">
                <LayoutAnchorablePane DockWidth="1*">
                  <LayoutAnchorable ContentId="L" />
                </LayoutAnchorablePane>
                <LayoutPanel Orientation="Vertical" DockWidth="3*">
                  <LayoutDocumentPane DockHeight="3*">
                    <LayoutDocument ContentId="D1" />
                    <LayoutDocument ContentId="D2" />
                  </LayoutDocumentPane>
                  <LayoutAnchorablePane DockHeight="1*">
                    <LayoutAnchorable ContentId="B1" />
                    <LayoutAnchorable ContentId="B2" />
                  </LayoutAnchorablePane>
                </LayoutPanel>
              </RootPanel>
            </LayoutRoot>
            """;

        var summary = LayoutXmlReader.Read(xml);

        Assert.Equal(DockRegion.Left, summary.Panels["L"].Region);
        Assert.Equal(DockRegion.Center, summary.Panels["D1"].Region);
        Assert.Equal(0.75, summary.Panels["D1"].WidthRatio, precision: 6);
        Assert.Equal(0.75, summary.Panels["D1"].HeightRatio, precision: 6);
        Assert.Equal(DockRegion.Bottom, summary.Panels["B2"].Region);
        Assert.Equal(0.25, summary.Panels["B2"].HeightRatio, precision: 6);
        Assert.Equal(new[] { "D1", "D2" }, summary.TabsIn(DockRegion.Center));
        Assert.Equal(new[] { "B1", "B2" }, summary.TabsIn(DockRegion.Bottom));
    }

    [Fact]
    public void MissingDockSizeCountsAsOneStar()
    {
        const string xml = """
            <LayoutRoot>
              <RootPanel Orientation="Horizontal">
                <LayoutAnchorablePane><LayoutAnchorable ContentId="L" /></LayoutAnchorablePane>
                <LayoutDocumentPane><LayoutDocument ContentId="D" /></LayoutDocumentPane>
              </RootPanel>
            </LayoutRoot>
            """;

        var summary = LayoutXmlReader.Read(xml);

        Assert.Equal(0.5, summary.Panels["L"].WidthRatio, precision: 6);
    }

    [Fact]
    public void PixelSizesAreTakenFirstAndStarsShareTheRest()
    {
        // 左 300px、残りを 1* の縦 2 段（下段は 144px）。基準は 1200 x 720
        const string xml = """
            <LayoutRoot>
              <RootPanel Orientation="Horizontal">
                <LayoutAnchorablePane DockWidth="300">
                  <LayoutAnchorable ContentId="L" />
                </LayoutAnchorablePane>
                <LayoutPanel Orientation="Vertical" DockWidth="1*">
                  <LayoutDocumentPane DockHeight="1*">
                    <LayoutDocument ContentId="D" />
                  </LayoutDocumentPane>
                  <LayoutAnchorablePane DockHeight="144">
                    <LayoutAnchorable ContentId="B" />
                  </LayoutAnchorablePane>
                </LayoutPanel>
              </RootPanel>
            </LayoutRoot>
            """;

        var summary = LayoutXmlReader.Read(xml, referenceWidth: 1200, referenceHeight: 720);

        Assert.Equal(0.25, summary.Panels["L"].WidthRatio, precision: 6);
        Assert.Equal(0.75, summary.Panels["D"].WidthRatio, precision: 6);
        Assert.Equal(0.8, summary.Panels["D"].HeightRatio, precision: 6);
        Assert.Equal(0.2, summary.Panels["B"].HeightRatio, precision: 6);
        Assert.Equal(0.75, summary.Panels["B"].WidthRatio, precision: 6);
    }

    [Fact]
    public void AutoSizeMakesTheRatioUnknown()
    {
        const string xml = """
            <LayoutRoot>
              <RootPanel Orientation="Horizontal">
                <LayoutAnchorablePane DockWidth="Auto"><LayoutAnchorable ContentId="L" /></LayoutAnchorablePane>
                <LayoutDocumentPane><LayoutDocument ContentId="D" /></LayoutDocumentPane>
              </RootPanel>
            </LayoutRoot>
            """;

        Assert.True(double.IsNaN(LayoutXmlReader.Read(xml).Panels["L"].WidthRatio));
    }
    [Fact]
    public void FloatingAutoHideAndHiddenPanelsAreReportedByTheirState()
    {
        const string xml = """
            <LayoutRoot>
              <RootPanel Orientation="Horizontal">
                <LayoutDocumentPane><LayoutDocument ContentId="D" /></LayoutDocumentPane>
              </RootPanel>
              <LeftSide>
                <LayoutAnchorGroup>
                  <LayoutAnchorable ContentId="Hid" />
                </LayoutAnchorGroup>
              </LeftSide>
              <FloatingWindows>
                <LayoutAnchorableFloatingWindow>
                  <LayoutAnchorablePane>
                    <LayoutAnchorable ContentId="Flo" />
                  </LayoutAnchorablePane>
                </LayoutAnchorableFloatingWindow>
              </FloatingWindows>
              <Hidden>
                <LayoutAnchorable ContentId="Closed" />
              </Hidden>
            </LayoutRoot>
            """;

        var summary = LayoutXmlReader.Read(xml);

        Assert.Equal(DockRegion.AutoHide, summary.Panels["Hid"].Region);
        Assert.Equal(DockRegion.Floating, summary.Panels["Flo"].Region);
        Assert.Equal(DockRegion.Hidden, summary.Panels["Closed"].Region);
        Assert.True(double.IsNaN(summary.Panels["Flo"].WidthRatio));
    }

    [Fact]
    public void BrokenXmlIsReportedAsAnException()
    {
        Assert.ThrowsAny<Exception>(() => LayoutXmlReader.Read("<LayoutRoot><RootPanel>"));
        Assert.ThrowsAny<Exception>(() => LayoutXmlReader.Read("not xml"));
        Assert.ThrowsAny<Exception>(() => LayoutXmlReader.Read("<Other />"));
    }
}
