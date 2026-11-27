using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Layout;
using SDEngine.Editor.Registration;
using Xunit;

namespace SDEngine.Editor.Windows.Tests;

// FR-EDT-11: 今あるパネル（FR-EDT-04 の 7 つ）が属性で登録され、ViewModel に対応する画面がある
public class PanelCatalogTests
{
    private static PanelCatalog Scan()
    {
        return PanelCatalog.Scan([typeof(PlaceholderPanel).Assembly, typeof(EditorRegistry).Assembly]);
    }

    [Fact]
    public void TheSevenPanelsAreRegisteredWithAView()
    {
        var catalog = Scan();
        // Lighting（FR-LGT-01）は既定レイアウトに入れず Window メニューから開くので、PanelIds.All の外で登録される。
        Assert.Equal(PanelIds.All.Append(PanelIds.Lighting).Order(StringComparer.Ordinal), catalog.Panels.Select(panel => panel.Id));
        foreach (var panel in catalog.Panels)
        {
            // Hierarchy（FR-HIE-01）、Console（FR-CON-01）、Inspector（FR-INS-01）、Project（FR-PRJ-01）、Rendering Debugger（FR-DBG-01）、Scene（FR-SV-01）、Game（FR-GV-01）は中身を作った。ほかは、中身を作るまで入れ物。
            var expected = panel.Id switch
            {
                PanelIds.Hierarchy => typeof(SDEngine.Editor.Hierarchy.HierarchyPanel),
                PanelIds.Console => typeof(SDEngine.Editor.Console.ConsolePanel),
                PanelIds.Inspector => typeof(SDEngine.Editor.Inspector.InspectorPanel),
                PanelIds.Project => typeof(SDEngine.Editor.Project.ProjectPanel),
                PanelIds.RenderingDebugger => typeof(SDEngine.Editor.Debugger.RenderingDebuggerPanel),
                PanelIds.Scene => typeof(SDEngine.Editor.SceneView.SceneViewPanel),
                PanelIds.Lighting => typeof(SDEngine.Editor.Lighting.LightingPanel),
                PanelIds.Game => typeof(SDEngine.Editor.GameView.GameViewPanel),
                _ => typeof(PlaceholderPanel),
            };
            Assert.True(expected.IsAssignableFrom(catalog.GetViewType(panel.Id)), panel.Id);
        }
    }

    [Fact]
    public void CreateViewPutsTheViewModelInTheDataContext()
    {
        StaTest.Run(() =>
        {
            var view = Scan().CreateView(PanelIds.Game);
            Assert.IsType<global::SDEngine.Editor.Core.GameView.GameViewViewModel>(view.DataContext);
            Assert.IsType<global::SDEngine.Editor.GameView.GameViewPanel>(view);
        });
    }

    // FR-DBG-01: Rendering Debugger の画面は、XAML のリソース（Inspector と同じ部品の DataTemplate を含む）を読み込んで作れる。
    [Fact]
    public void CreateViewBuildsTheRenderingDebuggerPanel()
    {
        StaTest.Run(() =>
        {
            var view = Scan().CreateView(PanelIds.RenderingDebugger);
            Assert.IsType<SDEngine.Editor.Core.Debugger.RenderingDebuggerViewModel>(view.DataContext);
            Assert.IsType<SDEngine.Editor.Debugger.RenderingDebuggerPanel>(view);
        });
    }

    // FR-HIE-01: Hierarchy の画面は、テーマを読んでいなくても作れ、ViewModel をつなげば行が出る。
    [Fact]
    public void CreateViewBuildsTheHierarchyPanelAndShowsTheRows()
    {
        StaTest.Run(() =>
        {
            var view = Scan().CreateView(PanelIds.Hierarchy);
            Assert.IsType<SDEngine.Editor.Core.Hierarchy.HierarchyPanelViewModel>(view.DataContext);
            Assert.IsType<SDEngine.Editor.Hierarchy.HierarchyPanel>(view);

            var document = new SDEngine.Editor.Core.Data.SceneDocument();
            var hierarchy = new SDEngine.Editor.Core.Hierarchy.HierarchyViewModel(document, new SDEngine.Editor.Core.Selection.SelectionService());
            view.DataContext = new SDEngine.Editor.Core.Hierarchy.HierarchyPanelViewModel(hierarchy);
            Assert.Single(hierarchy.VisibleRows);   // シーンの行だけ
        });
    }

    // FR-LGT-01: Lighting の画面は、XAML を読み込んで作れる（スライダーの範囲の設定を含む）。
    [Fact]
    public void CreateViewBuildsTheLightingPanel()
    {
        StaTest.Run(() =>
        {
            var view = Scan().CreateView(PanelIds.Lighting);
            Assert.NotNull(view);
        });
    }
}
