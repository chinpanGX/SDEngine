using System.Diagnostics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Debugger;

// ゲーム画面のオーバーレイに出す要素が、エディタの Rendering Debugger と同じ登録の一覧から作られていること。
public sealed class DebugOverlayParityTests
{
    [Fact]
    public void OverlayElementsMatchRenderingDebuggerViewModel()
    {
        var dump = DumpDebugOverlay();
        var definitions = (JsonArray)dump["definitions"]!;
        var overlayElements = (JsonArray)dump["overlayElements"]!;

        var debugger = DebuggerFixture.WithDefinitions(definitions.ToJsonString());

        Assert.NotEmpty(debugger.Panels);
        var overlayPanels = overlayElements.Select(element => (string)element!["panel"]!).Distinct().Order().ToList();
        Assert.Equal(debugger.Panels.Select(panel => panel.Name).Order(), overlayPanels);
        foreach (var panel in debugger.Panels)
        {
            var panelElements = overlayElements.Where(element => (string)element!["panel"]! == panel.Name).ToList();
            var viewModelNames = panel.Widgets.Select(WidgetName).ToList();
            // 名前を持たない RenderGraphViewerViewModel の位置は、オーバーレイ側も renderGraphMatrix であることで突き合わせる。
            var overlayNames = panelElements
                .Select(element => (string)element!["kind"]! == "renderGraphMatrix" ? null : (string)element!["name"]!)
                .ToList();
            Assert.True(viewModelNames.SequenceEqual(overlayNames),
                $"{panel.Name}: ViewModel [{string.Join(", ", viewModelNames)}] とオーバーレイ [{string.Join(", ", overlayNames)}] が違う");
        }
    }

    // ウィジェットの ViewModel は型が分かれている。RenderGraphViewerViewModel のほかは、どれも Name を持つ。
    private static string? WidgetName(object widget)
    {
        if (widget is RenderGraphViewerViewModel)
        {
            return null;
        }
        return (string)widget.GetType().GetProperty("Name")!.GetValue(widget)!;
    }

    private static JsonObject DumpDebugOverlay()
    {
        // テストと同じ対象と構成の Runtime.exe を使う（テストの dll は tests/<構成>/、Runtime.exe は隣の bin/<構成>/）。
        var testDirectory = new DirectoryInfo(AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar));
        var exe = Path.Combine(testDirectory.Parent!.Parent!.FullName, "bin", testDirectory.Name, "Runtime.exe");
        Assert.True(File.Exists(exe), $"Runtime.exe が無い（先に C++ をビルドする）: {exe}");
        var output = Path.Combine(Path.GetTempPath(), $"sdengine-debug-overlay-{Guid.NewGuid():N}.json");
        try
        {
            var startInfo = new ProcessStartInfo(exe) { UseShellExecute = false, CreateNoWindow = true };
            startInfo.ArgumentList.Add("--dump-debug-overlay");
            startInfo.ArgumentList.Add(output);
            using var process = Process.Start(startInfo)!;
            Assert.True(process.WaitForExit(TimeSpan.FromSeconds(60)), "Runtime.exe --dump-debug-overlay が終わらない");
            Assert.Equal(0, process.ExitCode);
            return (JsonObject)JsonNode.Parse(File.ReadAllText(output))!;
        }
        finally
        {
            File.Delete(output);
        }
    }
}
