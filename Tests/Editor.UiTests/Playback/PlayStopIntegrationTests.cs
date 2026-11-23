using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using Xunit;

namespace SDEngine.Editor.UiTests.Playback;

// FR-TIME-02（L2-i。D-TST-09）。Editor.Core の PlaybackViewModel と SyncSession を、実際の Runtime.exe --null-render につなぐ。
// 描いた結果は確かめないので、GPU もデスクトップも要らない（D-TST-10）。
public sealed class PlayStopIntegrationTests
{
    private const string CubeGuid = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a103";
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);

    private static async Task WaitUntilAsync(Func<bool> condition, string what)
    {
        var deadline = DateTime.UtcNow + s_wait;
        while (!condition())
        {
            if (DateTime.UtcNow > deadline)
            {
                throw new TimeoutException($"{s_wait.TotalSeconds} 秒以内に起きなかった: {what}");
            }
            await Task.Delay(50);
        }
    }

    // 再生中のシステムの結果の代わりに、故障の注入でランタイムの値を変える。停止の全体送りで、エディタのデータに戻る。
    [Fact]
    public async Task Stop_ResyncsTheRuntime_AndTheNextDigestMatches()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        var info = ComponentData.CreateDefault(schema, "EntityInfo");
        info.Set("name", JsonValue.Create("Cube"));
        var transform = ComponentData.CreateDefault(schema, "Transform");
        transform.Set("localPosition", new JsonArray(0.0, 1.0, 2.0));
        scene.CreateEntity(EntityId.Parse(CubeGuid), null, 0, [info, transform]);

        using var manager = RuntimeConnectionManager.CreateForRealRuntime(
            RuntimeExe.Path, ["--null-render", "--fault", $"corrupt={CubeGuid}:localPosition"]);
        using var session = new SyncSession(
            manager.Channel, scene, schema, null, TimeProvider.System,
            new SyncSessionOptions { DigestInterval = TimeSpan.FromMilliseconds(300) });
        manager.AttachSync(session);

        var applied = new List<SyncReason>();
        var results = new List<DigestResult>();
        var gate = new Lock();
        session.SyncApplied += reason =>
        {
            lock (gate)
            {
                applied.Add(reason);
            }
        };
        session.MessageReceived += envelope =>
        {
            if (envelope.Type == DigestResult.MessageType)
            {
                lock (gate)
                {
                    results.Add(envelope.ReadBody<DigestResult>());
                }
            }
        };
        using var router = new RuntimeEventRouter(session);
        var playback = new PlaybackViewModel(session);
        playback.Attach(router);
        playback.AttachSync(session);

        // 再生中は digest を送らないので、注入した値のずれは、停止まで見つからない（WriterPolicy）。つなぐ前に再生の状態にしておく。
        session.PlayState = PlaybackViewModel.Playing;
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);

        playback.PlayCommand.Execute(null);
        await WaitUntilAsync(() => playback.State == PlaybackViewModel.Playing, "再生の確認（PlayStateChanged）");
        // 注入した値の変更が入る時間と、再生中に digest が送られない（ずれが見つからない）ことを待つ。
        await Task.Delay(1000);
        lock (gate)
        {
            Assert.DoesNotContain(SyncReason.DigestMismatch, applied);
            Assert.Empty(results);
        }

        // 再生中に押す再生のコマンドは、停止になる。
        playback.PlayCommand.Execute(null);

        await WaitUntilAsync(() => { lock (gate) { return applied.Contains(SyncReason.PlayStop); } }, "停止の全体送り（PlayStop）");
        Assert.Equal(PlaybackViewModel.Stopped, playback.State);
        await WaitUntilAsync(() => { lock (gate) { return results.Any(result => result.Match); } }, "停止の直後の digest の一致");
        lock (gate)
        {
            Assert.DoesNotContain(results, result => !result.Match);
            Assert.DoesNotContain(SyncReason.DigestMismatch, applied);
        }
        Assert.Equal(SyncState.Synced, session.State);
    }
}
