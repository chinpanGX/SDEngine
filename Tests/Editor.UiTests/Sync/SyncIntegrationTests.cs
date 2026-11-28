using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using Xunit;

namespace SDEngine.Editor.UiTests.Sync;

// シーン全体送信と差分同期（L2）。Editor.Core の SyncSession を、実際の Runtime.exe --null-render につなぐ。
// 描いた結果は確かめないので、GPU もデスクトップも要らない。
public sealed class SyncIntegrationTests
{
    private const string ProfileGuid = "b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1";
    private const string CubeGuid = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a103";
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);

    private sealed class Harness : IDisposable
    {
        private readonly List<string> _logLines = [];
        private readonly Lock _gate = new();

        public Harness(params string[] runtimeArguments)
        {
            Schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
                BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
            Scene = BuildScene(Schema);
            var profile = new VolumeProfileDocument(Schema, path: null);
            VolumeProfileCommands.AddComponent(profile, "DummyOverrideA").Do();
            Documents = new InMemoryDocuments(
                VolumeProfileSerializer.Write(profile), VolumeProfileDigest.Compute(profile, Schema));

            Manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--null-render", .. runtimeArguments]);
            Session = new SyncSession(
                Manager.Channel, Scene, Schema, Documents, TimeProvider.System,
                new SyncSessionOptions { DigestInterval = TimeSpan.FromMilliseconds(300) });
            Session.SyncApplied += reason =>
            {
                lock (_gate)
                {
                    Reasons.Add(reason);
                }
            };
            Session.MessageReceived += OnMessage;
            Manager.AttachSync(Session);
        }

        public SchemaDocument Schema { get; }

        public SceneDocument Scene { get; }

        public InMemoryDocuments Documents { get; }

        public RuntimeConnectionManager Manager { get; }

        public SyncSession Session { get; }

        public List<SyncReason> Reasons { get; } = [];

        public List<DigestResult> DigestResults { get; } = [];

        public async Task ConnectAsync()
        {
            Manager.Start();
            await Manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        }

        public int CountReasons(SyncReason reason)
        {
            lock (_gate)
            {
                return Reasons.Count(item => item == reason);
            }
        }

        public int CountLoadLines(string guid)
        {
            lock (_gate)
            {
                return _logLines.Count(line => line.Contains($"[AssetCache] 読み込み guid={guid}", StringComparison.Ordinal));
            }
        }

        public int MatchCount()
        {
            lock (_gate)
            {
                return DigestResults.Count(result => result.Match);
            }
        }

        public void Dispose()
        {
            Session.Dispose();
            Manager.Dispose();
        }

        private void OnMessage(Envelope envelope)
        {
            lock (_gate)
            {
                switch (envelope.Type)
                {
                    case LogBatch.MessageType:
                        _logLines.AddRange(envelope.ReadBody<LogBatch>().Entries.Select(entry => entry.Message));
                        break;
                    case DigestResult.MessageType:
                        DigestResults.Add(envelope.ReadBody<DigestResult>());
                        break;
                }
            }
        }

        private static SceneDocument BuildScene(SchemaDocument schema)
        {
            var scene = new SceneDocument();
            scene.CreateEntity(EntityId.Parse(CubeGuid), null, 0, [Info(schema, "Cube"), Transform(schema, [0, 1, 2])]);
            var volume = ComponentData.CreateDefault(schema, "Volume");
            volume.Set("profile", JsonValue.Create(ProfileGuid));
            scene.CreateEntity(
                EntityId.Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a104"), EntityId.Parse(CubeGuid), 0,
                [Info(schema, "Global Volume"), ComponentData.CreateDefault(schema, "Transform"), volume]);
            return scene;
        }

        private static ComponentData Info(SchemaDocument schema, string name)
        {
            var info = ComponentData.CreateDefault(schema, "EntityInfo");
            info.Set("name", JsonValue.Create(name));
            return info;
        }

        private static ComponentData Transform(SchemaDocument schema, double[] position)
        {
            var transform = ComponentData.CreateDefault(schema, "Transform");
            transform.Set("localPosition", new JsonArray(position.Select(value => (JsonNode?)JsonValue.Create(value)).ToArray()));
            return transform;
        }
    }

    internal sealed class InMemoryDocuments(string yaml, ulong digest) : ISyncDocumentSource
    {
        public bool HasKind(string kind) => kind == VolumeProfileDigest.Kind;

        public ulong? GetDigest(string kind, string guid) => guid == ProfileGuid ? digest : null;

        public string? GetYaml(string kind, string guid) => guid == ProfileGuid ? yaml : null;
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
            await Task.Delay(50);
        }
    }

    [Fact]
    public async Task ConnectedMeansTheConnectSyncWasApplied()
    {
        using var harness = new Harness();

        await harness.ConnectAsync();

        Assert.Equal(1, harness.CountReasons(SyncReason.Connect));
        Assert.Equal(SyncState.Synced, harness.Session.State);
    }

    // 知らない GUID への命令は拒否され、全体送りでやり直す。
    [Fact]
    public async Task CommandForUnknownGuid_IsRejected_AndTriggersFullResync()
    {
        using var harness = new Harness();
        await harness.ConnectAsync();

        harness.Session.Send(Envelope.Create(EnvelopeKind.Command, SetFields.MessageType, new SetFields
        {
            Guid = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1ff",
            Component = "Transform",
            Fields = new JsonObject { ["localPosition"] = new JsonArray(1, 2, 3) },
        }));

        await WaitUntilAsync(() => harness.CountReasons(SyncReason.Rejected) == 1, "rejected からの全体送り直し");
        Assert.Equal(2, harness.Session.Epoch);
    }

    // 壊れた値は digest で見つかり、全体送りで直る。
    [Fact]
    public async Task CorruptedValue_IsFoundByDigest_AndFixedByFullResync()
    {
        using var harness = new Harness("--fault", $"corrupt={CubeGuid}:localPosition");
        await harness.ConnectAsync();

        await WaitUntilAsync(() => harness.CountReasons(SyncReason.DigestMismatch) >= 1, "digest のずれの検出と全体送り直し");
        var matches = harness.MatchCount();
        await WaitUntilAsync(() => harness.MatchCount() > matches, "全体送り直しのあとの digest の一致");
        Assert.Equal(SyncState.Synced, harness.Session.State);
    }

    // 全体送りで、同じ資材をもう一度読み込まない。
    [Fact]
    public async Task FullResync_DoesNotLoadTheSameAssetAgain()
    {
        using var harness = new Harness();
        await harness.ConnectAsync();
        await WaitUntilAsync(() => harness.CountLoadLines(ProfileGuid) >= 1, "Profile の読み込みのログ");
        Assert.Equal(1, harness.CountLoadLines(ProfileGuid));

        harness.Session.RequestFullResync(SyncReason.Manual);
        await WaitUntilAsync(() => harness.CountReasons(SyncReason.Manual) == 1, "Manual の SyncApplied");
        // ログは 10 Hz でまとめて届くので、少し待ってから数える。
        await Task.Delay(1000);

        Assert.Equal(1, harness.CountLoadLines(ProfileGuid));
    }
}
