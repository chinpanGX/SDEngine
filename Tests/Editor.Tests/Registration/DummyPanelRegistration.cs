using SDEngine.Editor.Core.Registration;
using Xunit;

namespace SDEngine.Editor.Tests.Registration;

// パネルを足すのに、このファイル 1 つだけで足りる（ほかのファイルは、このダミーを知らない）。
[EditorPanel("DummyPanel", "Dummy")]
public sealed class DummyPanelViewModel;

public sealed class DummyPanelRegistrationTests
{
    [Fact]
    public void PanelAddedInOneNewFileAppearsInTheRegistry()
    {
        var registry = EditorRegistry.Scan([typeof(DummyPanelViewModel).Assembly]);
        Assert.Contains(registry.Panels, panel => panel.Id == "DummyPanel");
    }
}
