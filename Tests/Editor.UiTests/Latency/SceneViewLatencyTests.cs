using System.Globalization;
using System.Text.Json;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Latency;

// NFR-10（L2。プロセスをまたぐ統合テスト。D-TST-09）。値を変えてから Scene View に出るまでの遅れ。
// GPU と Debug Layer を有効にした本物の Runtime.exe を --measure-latency 付きで起動する（--null-render では絵が出ない。D-TST-10）。
// エディタの代わりに、テストが親のウィンドウを持ち（ViewAttach）、全体送りと SetFields を送る。本物のマウスとキーは使わない。
// GPU が無い環境では、理由付きで SKIP になる。
public sealed class SceneViewLatencyTests : IDisposable
{
    private const string CubeGuid = "a6000000000000000000000000000003";
    private const int SampleCount = 100;
    private const double MaxMedianFrames = 2;
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(60);

    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sdengine-latency-" + System.Guid.NewGuid().ToString("N"));

    public SceneViewLatencyTests()
    {
        Directory.CreateDirectory(_folder);
    }

    public void Dispose()
    {
        try
        {
            Directory.Delete(_folder, recursive: true);
        }
        catch (IOException)
        {
        }
        catch (UnauthorizedAccessException)
        {
        }
    }

    // 受け入れ条件 1〜3: SetFields を受けたフレーム N0 と、変更を出した絵を Present したフレーム N1（読み戻した画素の変化で決める）を
    // ランタイムが記録する。100 回測って、N1 - N0 の中央値が 2 以下。
    [GpuDesktopFact]
    public async Task Median_delay_from_set_fields_to_present_is_at_most_two_frames()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        new SceneSerializer(schema).Load(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "latency_cube.scene"), scene);
        var cube = EntityId.Parse(CubeGuid);
        var output = Path.Combine(_folder, "latency.json");

        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(
            RuntimeExe.Path, "--debug-layer", "--measure-latency", output);
        using var session = new SyncSession(manager.Channel, scene, schema, null, TimeProvider.System);
        manager.AttachSync(session);
        // エディタと同じ道（SceneDocument の変更 → EditCommandBuilder → SyncSession が epoch と seq を付けて送る）。
        using var edits = new EditCommandBuilder(scene, session);
        using var client = new RuntimeQueryClient(session);
        manager.Start();
        // Connected は、全体送り（SyncApplied）のあと。
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach
        {
            ParentHwnd = parent.Handle.ToInt64(),
            Width = 800,
            Height = 600,
            Dpi = 96,
        });
        await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, TimeSpan.FromSeconds(20));
        // モデルを GPU に載せて、Cube が出るまで待つ（最初の変更の前の絵を、安定させる）。
        await Task.Delay(TimeSpan.FromSeconds(3));

        // 中央の画素が Cube と背景のあいだで変わる 2 つの位置。シーンの最初は A。最初の変更から B にして、毎回変わるようにする。
        double[] positionA = [0, 0, 0];
        double[] positionB = [3, 0, 0];
        for (var i = 0; i < SampleCount; i++)
        {
            var position = i % 2 == 0 ? positionB : positionA;
            scene.SetFields(cube, "Transform", [("localPosition", new System.Text.Json.Nodes.JsonArray(
                position.Select(value => (System.Text.Json.Nodes.JsonNode?)System.Text.Json.Nodes.JsonValue.Create(value)).ToArray()))]);
            await WaitUntilAppliedAsync(session);
            // 前の変更の絵が出て、ランタイムが組を決めるまで待ってから、次を送る（組が決まらないうちの変更は数えない）。
            await Task.Delay(150);
        }

        try
        {
            await WaitUntilAsync(() => File.Exists(output), "遅れの測定の出力（100 組そろったとき、ランタイムが書く）");
        }
        catch (TimeoutException)
        {
            // 100 組そろわなかった。ランタイムのログ（遅れの測定、Debug Layer）を添える。
            var lines = client.Events<LogBatch>(LogBatch.MessageType).SelectMany(batch => batch.Entries)
                .Select(entry => $"[{entry.Level}] {entry.Category}: {entry.Message}").TakeLast(60);
            throw new Xunit.Sdk.XunitException($"100 組そろわなかった。同期の状態 {session.State}、epoch {session.Epoch}、最後の seq {session.LastSeq}、Ack 待ち {session.UnacknowledgedCount}。ランタイムのログの終わり:" + Environment.NewLine + string.Join(Environment.NewLine, lines));
        }
        var measured = JsonDocument.Parse(File.ReadAllText(output)).RootElement;
        var samples = measured.GetProperty("samples").EnumerateArray()
            .Select(sample => (Seq: sample.GetProperty("seq").GetInt32(), N0: sample.GetProperty("n0").GetInt32(), N1: sample.GetProperty("n1").GetInt32()))
            .ToList();
        var dropped = measured.GetProperty("dropped").GetInt32();
        var delays = samples.Select(sample => sample.N1 - sample.N0).ToList();

        // 100 個の値をすべて記録する（U-03-2）。
        TestLog.Write(string.Create(CultureInfo.InvariantCulture,
            $"[MEASURE] NFR-10 delay frames (N1 - N0) x{delays.Count}: {string.Join(' ', delays)}"));
        var median = Median(delays);
        TestLog.Write(string.Create(CultureInfo.InvariantCulture,
            $"[MEASURE] NFR-10 median {median}, min {delays.DefaultIfEmpty().Min()}, max {delays.DefaultIfEmpty().Max()}, dropped {dropped}"));

        Assert.Equal(SampleCount, samples.Count);
        Assert.True(median <= MaxMedianFrames, $"遅れの中央値 {median} フレームが {MaxMedianFrames} を超えた（100 個の値: {string.Join(' ', delays)}）");

        // 測るときも、Debug Layer のエラーと警告が 0（NFR-02）。
        var final = await client.WaitForEventAsync<Stats>(Stats.MessageType, stats => stats.DebugLayerEnabled, TimeSpan.FromSeconds(10));
        Assert.True(final.DebugLayerEnabled);
        Assert.All(client.Events<Stats>(Stats.MessageType), stats => Assert.Equal(0, stats.DebugLayerErrorCount));
        // Stats はエラーだけ数える。警告は、ランタイムが書く「D3D12 Debug Layer WARNING」行（Device.cpp）が無いことで確かめる。
        var debugLayerLines = client.Events<LogBatch>(LogBatch.MessageType).SelectMany(batch => batch.Entries)
            .Select(entry => entry.Message).Where(message => message.Contains("D3D12 Debug Layer", StringComparison.Ordinal)).ToList();
        Assert.True(debugLayerLines.Count == 0, "測定中に Debug Layer の警告かエラーが出た:" + Environment.NewLine + string.Join(Environment.NewLine, debugLayerLines));
    }

    private static double Median(List<int> values)
    {
        if (values.Count == 0)
        {
            return double.PositiveInfinity;
        }
        var sorted = values.Order().ToList();
        var middle = sorted.Count / 2;
        return sorted.Count % 2 == 1 ? sorted[middle] : (sorted[middle - 1] + sorted[middle]) / 2.0;
    }

    // 前の変更が反映されたのを待つ（ランタイムの Ack が返るまで）。
    private static async Task WaitUntilAppliedAsync(SyncSession session)
    {
        await WaitUntilAsync(() => session.UnacknowledgedCount == 0, "SetFields の Ack");
    }

    private static async Task WaitUntilAsync(Func<bool> condition, string what)
    {
        var deadline = DateTime.UtcNow + s_wait;
        while (!condition())
        {
            if (DateTime.UtcNow > deadline)
            {
                throw new TimeoutException($"{s_wait.TotalSeconds} 秒以内に起きなかった: {what}");
            }
            await Task.Delay(5);
        }
    }
}
