using Xunit;

namespace SDEngine.Editor.UiTests;

// FR-DBG-04 の受け入れ条件 3 と FR-RG-06 の受け入れ条件 3（L2）。本物の Editor.exe が、本物の Runtime.exe（GPU と Debug Layer を有効にして描く。
// D-TST-10）を起動してつなぎ、Rendering Debugger の「Render Graph」パネルに出た行数とパス名が、ランタイムが送ったグラフの情報のパス名の
// 並び（ランタイムのログの 1 行）と一致することを確かめる。部品の有無、名前、並びだけを見て、画素は比べない。
// GPU や対話のデスクトップが無いときは、理由付きの SKIP になる。
public sealed class RenderGraphViewerTests
{
    [GpuDesktopFact]
    public void Viewer_shows_as_many_rows_and_the_same_pass_names_as_the_runtime_graph()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithGpuRuntime(settings.Path);

        // ランタイムは、グラフの構成が変わったときにスナップショットを送り、パス名の並びをログに 1 行書く。
        var runtimePasses = app.ReadLoggedRenderGraphPassNames();
        var viewer = app.OpenRenderingDebugger("Render Graph");

        var shown = viewer.WaitForPassNames(runtimePasses.Count);
        Assert.NotEmpty(runtimePasses);
        Assert.Equal(runtimePasses.Count, shown.Count);
        Assert.Equal(runtimePasses, shown);
        app.CloseNormally();
    }
}
