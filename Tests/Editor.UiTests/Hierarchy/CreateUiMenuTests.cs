using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Hierarchy の作成メニューの UI の項目。Canvas の無いシーンで Text を作ると、Canvas も Hierarchy に出る。
public sealed class CreateUiMenuTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);

    [DesktopFact]
    public void CreatingTextShowsCanvasAndText()
    {
        using var editor = EditorApp.Launch(testScene: "Tests/Scenes/inspector_basic.scene");
        Assert.Null(Row(editor, "Canvas"));

        Find(editor, "Hierarchy_CreateButton").Patterns.Invoke.Pattern.Invoke();
        Find(editor, "Hierarchy_Create_UI").Patterns.ExpandCollapse.Pattern.Expand();
        Find(editor, "Hierarchy_Create_Text").Patterns.Invoke.Pattern.Invoke();

        var deadline = DateTime.UtcNow + s_wait;
        while (Row(editor, "Text") is null && DateTime.UtcNow < deadline)
        {
            Thread.Yield();
        }
        Assert.NotNull(Row(editor, "Canvas"));
        Assert.NotNull(Row(editor, "Text"));
        editor.CloseNormally();
    }

    private static AutomationElement Find(EditorApp editor, string automationId)
    {
        var found = editor.WaitForElementAnywhere(automationId, s_wait);
        Assert.True(found != null, $"要素が無い: {automationId}");
        return found;
    }

    private static AutomationElement? Row(EditorApp editor, string name)
    {
        return Find(editor, "HierarchyList").FindFirstChild(cf => cf.ByControlType(ControlType.ListItem).And(cf.ByName(name)));
    }
}
