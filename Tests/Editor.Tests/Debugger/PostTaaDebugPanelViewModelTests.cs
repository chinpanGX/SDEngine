using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Inspector.Rows;
using Xunit;

namespace SDEngine.Editor.Tests.Debugger;

/// <summary>「Post / TAA」パネルの定義（ランタイムのテストと同じデータ）から、エディタの行が作られること。</summary>
public sealed class PostTaaDebugPanelViewModelTests
{
    [Fact]
    public void ThePanelShowsTheViewTheTwoSwitchesAndTheReadOnlyEv100()
    {
        var fixture = DebuggerFixture.CreateWithDefinitions(DebuggerFixture.ReadTestData("debug_panel_post_taa.json"));

        var widgets = fixture.Debugger.Panels.Single(t => t.Name == "Post / TAA").Widgets;

        Assert.Equal(4, widgets.Count);
        Assert.Equal(3, widgets.OfType<FieldRowViewModel>().Count());
        Assert.Single(widgets.OfType<ReadOnlyValueWidgetViewModel>());
    }
}
