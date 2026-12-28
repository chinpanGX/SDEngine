using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// ビューポート内オーバーレイ表示（L2。GPU と Debug Layer を有効にした本物の Runtime.exe）。
// ビューポートの Stats の FPS、CPU 時間、GPU 時間は、Display Stats と同じ FrameStats から読む。
// エディタの代わりにテストが Display Stats を DebugSubscribe し、数フレームあとの DebugValues が有限で 0 より大きいことを確かめる。
// GPU が無い環境では、理由付きで SKIP になる。
public sealed class StatsIntegrationTests
{
    private const string PanelName = "Display Stats";

    [GpuDesktopFact]
    public async Task DisplayStats_FpsCpuAndGpu_AreFiniteAndPositiveAfterSomeFrames()
    {
        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", .. RuntimeExe.DataArguments]);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, TimeSpan.FromSeconds(60));
        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach { ParentHwnd = parent.Handle.ToInt64(), Width = 400, Height = 300 });
        await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, TimeSpan.FromSeconds(20));

        client.Send(EnvelopeKind.Command, DebugSubscribe.MessageType, new DebugSubscribe { Panels = [PanelName], Hz = 10 });

        // GPU 時間は、GPU タイマの結果が読めるまで数フレーム遅れるので、3 つがそろって 0 より大きい値が届くまで待つ。
        var values = await client.WaitForEventAsync<DebugValues>(DebugValues.MessageType, message => ReadStats(message) is { } stats && stats.All(value => value > 0), TimeSpan.FromSeconds(30));

        var (fps, cpu, gpu) = (ReadStats(values)![0], ReadStats(values)![1], ReadStats(values)![2]);
        Assert.True(double.IsFinite(fps) && fps > 0, $"FPS = {fps}");
        Assert.True(double.IsFinite(cpu) && cpu > 0, $"CPU = {cpu}");
        Assert.True(double.IsFinite(gpu) && gpu > 0, $"GPU = {gpu}");
    }

    private static double[]? ReadStats(DebugValues message)
    {
        if (message.Values is not JsonObject root || root[PanelName] is not JsonObject panel)
        {
            return null;
        }
        var result = new double[3];
        var names = new[] { "FPS", "CPU", "GPU" };
        for (var i = 0; i < names.Length; i++)
        {
            if (panel[names[i]] is not JsonValue value || !value.TryGetValue<double>(out result[i]))
            {
                return null;
            }
        }
        return result;
    }
}
