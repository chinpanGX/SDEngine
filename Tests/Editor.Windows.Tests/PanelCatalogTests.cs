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
        Assert.Equal(PanelIds.All.Order(StringComparer.Ordinal), catalog.Panels.Select(panel => panel.Id));
        foreach (var panel in catalog.Panels)
        {
            // Console は中身を作った（FR-CON-01）。ほかは、中身を作るまで入れ物。
            var expected = panel.Id == PanelIds.Console ? typeof(SDEngine.Editor.Console.ConsolePanel) : typeof(PlaceholderPanel);
            Assert.True(expected.IsAssignableFrom(catalog.GetViewType(panel.Id)), panel.Id);
        }
    }

    [Fact]
    public void CreateViewPutsTheViewModelInTheDataContext()
    {
        StaTest.Run(() =>
        {
            var view = Scan().CreateView(PanelIds.Game);
            Assert.IsType<GamePanelViewModel>(view.DataContext);
            Assert.IsType<GamePanelView>(view);
        });
    }
}
