using SDEngine.Editor.Core.Registration;
using Xunit;

namespace SDEngine.Editor.Tests.Registration;

// ここで使うダミー（public）は、このアセンブリを Scan すると一覧に出る。
[EditorPanel("TestPanelA", "Test Panel A")]
public sealed class TestPanelAViewModel;

[CustomEditor("Transform")]
public sealed class TestTransformEditorViewModel;

[PropertyDrawer("float3")]
public sealed class TestFloat3DrawerViewModel;

// 重なりのダミーは internal にする。Scan は public な型だけを調べるので、アセンブリの Scan には出ない。
[EditorPanel("DupPanel", "Dup")]
internal sealed class DupA;

[EditorPanel("DupPanel", "Dup")]
internal sealed class DupB;

[CustomEditor("DupComponent")]
internal sealed class DupEditorA;

[CustomEditor("DupComponent")]
internal sealed class DupEditorB;

[EditorCommand("DupCommand")]
internal sealed class DupCommandA;

[EditorCommand("DupCommand")]
internal sealed class DupCommandB;

public sealed class EditorRegistryTests
{
    [Fact]
    public void ScanFindsPanelsCustomEditorsAndDrawers()
    {
        var registry = EditorRegistry.Scan([typeof(EditorRegistryTests).Assembly]);
        Assert.Contains(registry.Panels, panel => panel.Id == "TestPanelA" && panel.Title == "Test Panel A");
        Assert.Contains(registry.CustomEditors, editor => editor.ComponentType == "Transform");
        Assert.Contains(registry.PropertyDrawers, drawer => drawer.FieldType == "float3");
    }

    [Fact]
    public void ScanReturnsEntriesInIdOrder()
    {
        var registry = EditorRegistry.Scan([typeof(EditorRegistryTests).Assembly]);
        var ids = registry.Panels.Select(panel => panel.Id).ToList();
        Assert.Equal(ids.Order(StringComparer.Ordinal), ids);
    }

    [Fact]
    public void DuplicatePanelIdsThrowWithBothTypeNames()
    {
        var error = Assert.Throws<InvalidOperationException>(() => EditorRegistry.ScanTypes([typeof(DupA), typeof(DupB)]));
        Assert.Contains("DupPanel", error.Message);
        Assert.Contains(nameof(DupA), error.Message);
        Assert.Contains(nameof(DupB), error.Message);
    }

    [Fact]
    public void DuplicateCustomEditorsThrowWithBothTypeNames()
    {
        var error = Assert.Throws<InvalidOperationException>(
            () => EditorRegistry.ScanTypes([typeof(DupEditorA), typeof(DupEditorB)]));
        Assert.Contains("DupComponent", error.Message);
        Assert.Contains(nameof(DupEditorA), error.Message);
        Assert.Contains(nameof(DupEditorB), error.Message);
    }

    [Fact]
    public void DuplicateCommandIdsThrowWithBothTypeNames()
    {
        var error = Assert.Throws<InvalidOperationException>(
            () => EditorRegistry.ScanTypes([typeof(DupCommandA), typeof(DupCommandB)]));
        Assert.Contains("DupCommand", error.Message);
        Assert.Contains(nameof(DupCommandA), error.Message);
        Assert.Contains(nameof(DupCommandB), error.Message);
    }
}
