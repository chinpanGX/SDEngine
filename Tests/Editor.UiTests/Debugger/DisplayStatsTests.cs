using Xunit;

namespace SDEngine.Editor.UiTests;

// FR-DBG-02 の受け入れ条件 2（L2）。本物の Editor.exe が、本物の Runtime.exe（GPU と Debug Layer を有効にして描く。D-TST-10）を起動してつなぎ、
// Rendering Debugger の「Display Stats」に FPS、CPU、GPU の要素があり、再生中に 1 秒のあいだ FPS の文字が 2 回以上変わることを確かめる。
// GPU や対話のデスクトップが無いときは、理由付きの SKIP になる。
public sealed class DisplayStatsTests
{
    [GpuDesktopFact]
    public void Stats_text_changes_at_least_twice_in_one_second_while_playing()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithGpuRuntime(settings.Path);

        var debugger = app.OpenDebuggerPanel("Display Stats");
        WaitFor(() => debugger.FindValue("FPS") is not null && debugger.FindValue("CPU") is not null && debugger.FindValue("GPU") is not null);
        Assert.NotNull(debugger.FindValue("FPS"));
        Assert.NotNull(debugger.FindValue("CPU"));
        Assert.NotNull(debugger.FindValue("GPU"));

        app.Play();
        var changes = debugger.CountTextChanges("FPS", TimeSpan.FromSeconds(1));
        Assert.True(changes >= 2, $"changes = {changes}");
        app.CloseNormally();
    }

    private static void WaitFor(Func<bool> condition)
    {
        var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(30);
        while (!condition() && DateTime.UtcNow < deadline)
        {
            Thread.Sleep(100);
        }
    }
}
