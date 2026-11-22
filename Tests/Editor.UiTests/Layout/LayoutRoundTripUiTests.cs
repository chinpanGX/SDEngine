using System.Text;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Tests.Layout;
using Xunit;

namespace SDEngine.Editor.UiTests.Layout;

// 受け入れ条件 1（FR-EDT-04）: 配置の保存と復元の往復。本物の Editor.exe を `--settings-dir` 付きで起動する（L2）。
public class LayoutRoundTripUiTests
{
    private const double Tolerance = 0.05;

    [DesktopFact]
    public void SavedLayoutIsRestoredOnTheNextLaunch()
    {
        using var settings = TempFolder.Create();
        var layoutFile = Path.Combine(settings.Path, "Layout.xml");
        File.WriteAllText(layoutFile, TestLayouts.InspectorOnTheLeft, new UTF8Encoding(false));  // 既定でない配置

        var expected = LayoutXmlReader.Read(TestLayouts.InspectorOnTheLeft);
        var saved = LaunchAndReadNewLayout(settings, round: 1);
        Assert.Empty(LayoutComparer.Compare(expected, saved, Tolerance));
        // 既定の配置に戻っていない（取り違えて既定で通らないことの確認）
        Assert.Equal(DockRegion.Left, saved.Panels[PanelIds.Inspector].Region);
    }

    [DesktopFact]
    public void LayoutSavedAtExitIsRestoredAgainOnTheSecondLaunch()
    {
        using var settings = TempFolder.Create();
        var layoutFile = Path.Combine(settings.Path, "Layout.xml");
        File.WriteAllText(layoutFile, TestLayouts.InspectorOnTheLeft, new UTF8Encoding(false));

        var expected = LayoutXmlReader.Read(TestLayouts.InspectorOnTheLeft);
        for (var round = 1; round <= 2; round++)
        {
            var saved = LaunchAndReadNewLayout(settings, round);
            Assert.Empty(LayoutComparer.Compare(expected, saved, Tolerance));
        }
    }

    [DesktopFact]
    public void WithoutASavedLayoutTheDefaultLayoutIsUsed()
    {
        using var settings = TempFolder.Create();

        var saved = LaunchAndReadNewLayout(settings, round: 1);
        Assert.Empty(LayoutComparer.Compare(S01Layout.Expected, saved, Tolerance));
    }

    [DesktopFact]
    public void BrokenLayoutFallsBackToTheDefault()
    {
        using var settings = TempFolder.Create();
        var layoutFile = Path.Combine(settings.Path, "Layout.xml");
        File.WriteAllText(layoutFile, "<LayoutRoot><RootPanel Orientation=\"Horizontal\"><Broken", new UTF8Encoding(false));

        var saved = LaunchAndReadNewLayout(settings, round: 1);
        Assert.Empty(LayoutComparer.Compare(S01Layout.Expected, saved, Tolerance));
    }

    [DesktopFact]
    public void LayoutWithAnUnknownPanelFallsBackToTheDefault()
    {
        using var settings = TempFolder.Create();
        var layoutFile = Path.Combine(settings.Path, "Layout.xml");
        File.WriteAllText(layoutFile, TestLayouts.WithAnUnknownPanel, new UTF8Encoding(false));

        var saved = LaunchAndReadNewLayout(settings, round: 1);
        Assert.Empty(LayoutComparer.Compare(S01Layout.Expected, saved, Tolerance));
    }

    [DesktopFact]
    public void AutoHideAndFloatingPanelsAreRestoredOnBothLaunches()
    {
        using var settings = TempFolder.Create();
        var xml = TestLayouts.WithAutoHideAndFloatingPanels();
        File.WriteAllText(Path.Combine(settings.Path, "Layout.xml"), xml);
        var expected = LayoutXmlReader.Read(xml);

        for (var round = 1; round <= 2; round++)
        {
            var saved = LaunchAndReadNewLayout(settings, round);
            Assert.Equal(DockRegion.AutoHide, saved.Panels[PanelIds.Console].Region);
            Assert.Equal(DockRegion.Floating, saved.Panels[PanelIds.RenderingDebugger].Region);
            Assert.Empty(LayoutComparer.Compare(expected, saved, Tolerance));
        }
    }

    private static LayoutSummary LaunchAndReadNewLayout(TempFolder settings, int round)
    {
        var layoutFile = Path.Combine(settings.Path, "Layout.xml");
        using var app = EditorApp.Launch(settings.Path);
        if (File.Exists(layoutFile))
        {
            // 起動時に読んだファイルを退避し、終了時に新しく保存されたファイルを検査する。
            File.Move(layoutFile, Path.Combine(settings.Path, $"Layout.input.{round}.xml"));
        }
        app.CloseNormally();
        return LayoutXmlReader.Read(File.ReadAllText(layoutFile));
    }
}
