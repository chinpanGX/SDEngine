using Xunit;

namespace SDEngine.Editor.UiTests;

// 終了時の窓の探し方（FR-EDT-04）。デスクトップは要らない。
public sealed class CloseWhenFoundTests
{
    [Fact]
    public void WindowAppearsLater_RetriesUntilFoundAndClosesOnlyThatWindow()
    {
        var calls = 0;
        var closed = new List<string>();

        EditorApp.CloseWhenFound<string>(
            () => ++calls < 3 ? null : "MainWindow",
            closed.Add,
            TimeSpan.FromSeconds(5),
            TimeSpan.FromMilliseconds(5));

        Assert.Equal(3, calls);
        Assert.Equal(["MainWindow"], closed);
    }

    [Fact]
    public void WindowNeverFound_ThrowsTimeoutWithoutClosingAnything()
    {
        var closed = new List<string>();

        var ex = Assert.Throws<TimeoutException>(() => EditorApp.CloseWhenFound<string>(
            () => null,
            closed.Add,
            TimeSpan.FromMilliseconds(100),
            TimeSpan.FromMilliseconds(5)));

        Assert.Contains("MainWindow", ex.Message);
        Assert.Empty(closed);
    }

    [Fact]
    public void IsMainWindow_TreatsUnreadableAutomationIdAsNotMainWindow()
    {
        Assert.True(EditorApp.IsMainWindow(() => "MainWindow"));
        Assert.False(EditorApp.IsMainWindow(() => "Other"));
        Assert.False(EditorApp.IsMainWindow(() => throw new FlaUI.Core.Exceptions.PropertyNotSupportedException(new FlaUI.Core.Identifiers.PropertyId(30011, "AutomationId"))));
    }
}
