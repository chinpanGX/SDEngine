using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Sync;

// FR-EDT-14 の SyncSession。偽のチャネルと偽の時計で、送り直しのきっかけと「同期できません」を確かめる（受け入れ条件 2、3、4 の ViewModel 側）。
public sealed class SyncSessionTests : IDisposable
{
    private readonly SchemaDocument _schema = SampleScenes.LoadSchema();
    private readonly SceneDocument _scene;
    private readonly FakeRuntimeChannel _channel = new(connected: true);
    private readonly TestTimeProvider _time = new();
    private readonly SyncSession _session;
    private readonly List<string> _warnings = [];

    public SyncSessionTests()
    {
        _scene = SampleScenes.InspectorBasic(_schema);
        _session = new SyncSession(_channel, _scene, _schema, null, _time, new SyncSessionOptions { ChunkBytes = 200 });
        _session.WarningRaised += _warnings.Add;
    }

    public void Dispose() => _session.Dispose();

    private void Receive<T>(string type, T body) where T : notnull =>
        _channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, type, body));

    private void Applied(int epoch) => Receive(SyncApplied.MessageType, new SyncApplied { Epoch = epoch });

    private static Envelope EditCommand() =>
        Envelope.Create(EnvelopeKind.Command, SetFields.MessageType, new SetFields { Guid = SampleScenes.CubeId.ToString(), Component = "Transform" });

    private SyncSession StartSynced()
    {
        _session.StartConnectSync();
        Applied(1);
        Assert.Equal(SyncState.Synced, _session.State);
        return _session;
    }

    [Fact]
    public void StartConnectSync_SendsBeginChunksAndEndInOrder_ThenDigestCheckAfterApplied()
    {
        var applied = new List<SyncReason>();
        var connectApplied = 0;
        _session.SyncApplied += applied.Add;
        _session.ConnectSyncApplied += () => connectApplied++;

        _session.StartConnectSync();

        var types = _channel.SentEnvelopes.Select(envelope => envelope.Type).ToList();
        Assert.Equal(SyncBegin.MessageType, types[0]);
        Assert.Equal(SyncEnd.MessageType, types[^1]);
        Assert.True(types.Count(type => type == SyncChunk.MessageType) >= 2, "YAML は切れ目で分ける");
        Assert.Equal(SyncState.Syncing, _session.State);
        var end = _channel.LastSent<SyncEnd>();
        var digest = SceneDigest.Compute(_scene, _schema);
        Assert.Equal(digest.ValueAsInt64, end.Digest);
        Assert.Equal((int)digest.EntityCount, end.EntityCount);
        Assert.Equal(SyncReason.Connect, _channel.LastSent<SyncBegin>().Reason);

        // 受け手が連結して作るシーンと、送ったシーンの YAML は同じ。
        var yaml = string.Concat(_channel.Sent<SyncChunk>().OrderBy(chunk => chunk.Index).Select(chunk => chunk.Yaml));
        Assert.Equal(SceneYaml.Write(_scene, _schema), yaml);

        Applied(1);
        Assert.Equal(SyncState.Synced, _session.State);
        Assert.Equal([SyncReason.Connect], applied);
        Assert.Equal(1, connectApplied);
        var check = _channel.LastSent<DigestCheck>();
        Assert.Equal(1, check.Epoch);
        Assert.Equal(0, check.Seq);
    }

    [Fact]
    public void Edits_DuringSync_AreHeld_AndSentWithSeqFromOneAfterApplied()
    {
        _session.StartConnectSync();
        Assert.Equal(SendResult.Sent, _session.Send(EditCommand()));
        Assert.Equal(SendResult.Sent, _session.Send(EditCommand()));
        Assert.DoesNotContain(_channel.SentEnvelopes, envelope => envelope.Type == SetFields.MessageType);

        Applied(1);

        var edits = _channel.SentEnvelopes.Where(envelope => envelope.Type == SetFields.MessageType).ToList();
        Assert.Equal([1L, 2L], edits.Select(envelope => envelope.Seq!.Value));
        Assert.All(edits, envelope => Assert.Equal(1L, envelope.Epoch));
        Assert.Equal(2, _channel.LastSent<DigestCheck>().Seq);
    }

    [Fact]
    public void Edits_BeforeTheFirstSync_AreNotSent_BecauseTheSnapshotHasThem()
    {
        _session.Send(EditCommand());
        _session.StartConnectSync();
        Applied(1);
        Assert.DoesNotContain(_channel.SentEnvelopes, envelope => envelope.Type == SetFields.MessageType);
    }

    [Fact]
    public void Ack_RemovesTheConfirmedCommands()
    {
        StartSynced();
        _session.Send(EditCommand());
        _session.Send(EditCommand());
        Assert.Equal(2, _session.UnacknowledgedCount);

        Receive(Ack.MessageType, new Ack { Epoch = 1, Applied = 1 });
        Assert.Equal(1, _session.UnacknowledgedCount);
        Receive(Ack.MessageType, new Ack { Epoch = 1, Applied = 2 });
        Assert.Equal(0, _session.UnacknowledgedCount);
    }

    // 受け入れ条件 3（ViewModel 側）
    [Fact]
    public void Rejected_EpochStale_SchedulesFullResyncWithReasonRejected()
    {
        StartSynced();
        _session.Send(EditCommand());

        Receive(Ack.MessageType, new Ack
        {
            Epoch = 1,
            Applied = 0,
            Rejected = [new RejectedCommand { Seq = 1, Code = RejectCode.EpochStale }],
        });

        Assert.Equal(2, _session.Epoch);
        Assert.Equal(SyncReason.Rejected, _channel.LastSent<SyncBegin>().Reason);
        Assert.Contains(_warnings, warning => warning.Contains("EpochStale"));
    }

    [Fact]
    public void Rejected_SchedulesFullResyncWithReasonRejected()
    {
        StartSynced();
        _session.Send(EditCommand());

        Receive(Ack.MessageType, new Ack
        {
            Epoch = 1,
            Applied = 1,
            Rejected = [new RejectedCommand { Seq = 1, Code = RejectCode.UnknownEntity }],
        });

        Assert.Equal(2, _session.Epoch);
        Assert.Equal(SyncState.Syncing, _session.State);
        Assert.Equal(SyncReason.Rejected, _channel.LastSent<SyncBegin>().Reason);
        Assert.Equal(2, _channel.LastSent<SyncBegin>().Epoch);
        Assert.NotEmpty(_warnings);
    }

    [Fact]
    public void NeedResync_StartsAFullResync()
    {
        StartSynced();
        Receive(NeedResync.MessageType, new NeedResync { Epoch = 1, Reason = ResyncReason.SeqGap });
        Assert.Equal(SyncReason.SeqGap, _channel.LastSent<SyncBegin>().Reason);
    }

    [Fact]
    public void NeedResync_EpochStale_IsRecordedAsASeqGapResyncAndWarns()
    {
        StartSynced();
        Receive(NeedResync.MessageType, new NeedResync { Epoch = 1, Reason = ResyncReason.EpochStale });
        Assert.Equal(SyncReason.SeqGap, _channel.LastSent<SyncBegin>().Reason);
        Assert.Contains(_warnings, warning => warning.Contains("EpochStale"));
    }

    // 受け入れ条件 4（ViewModel 側）
    [Fact]
    public void DigestMismatch_WarnsAndResyncs_AndMatchResetsTheCount()
    {
        StartSynced();
        Receive(DigestResult.MessageType, new DigestResult { Epoch = 1, Seq = 0, Match = false });
        Assert.Equal(SyncReason.DigestMismatch, _channel.LastSent<SyncBegin>().Reason);
        Assert.Contains(_warnings, warning => warning.Contains("ずれ"));

        Applied(2);
        Receive(DigestResult.MessageType, new DigestResult { Epoch = 2, Seq = 0, Match = true });
        Receive(DigestResult.MessageType, new DigestResult { Epoch = 2, Seq = 0, Match = false });
        // 一致で数え直したので、まだあきらめない。
        Assert.Equal(SyncState.Syncing, _session.State);
        Assert.Equal(3, _session.Epoch);
    }

    [Fact]
    public void DigestCheck_IsSentEveryFiveSecondsOnlyWhileStoppedAndNotDragging()
    {
        StartSynced();
        Receive(DigestResult.MessageType, new DigestResult { Epoch = 1, Seq = 0, Match = true });
        var before = _channel.Sent<DigestCheck>().Count;

        _time.Advance(TimeSpan.FromSeconds(4));
        Assert.Equal(before, _channel.Sent<DigestCheck>().Count);
        _time.Advance(TimeSpan.FromSeconds(1.5));
        Assert.Equal(before + 1, _channel.Sent<DigestCheck>().Count);

        // 前の応答が未着のあいだは、次を送らない。
        _time.Advance(TimeSpan.FromSeconds(10));
        Assert.Equal(before + 1, _channel.Sent<DigestCheck>().Count);

        Receive(DigestResult.MessageType, new DigestResult { Epoch = 1, Seq = 0, Match = true });
        _session.IsPlaying = true;
        _time.Advance(TimeSpan.FromSeconds(10));
        Assert.Equal(before + 1, _channel.Sent<DigestCheck>().Count);
        _session.IsPlaying = false;
        _session.IsDragging = true;
        _time.Advance(TimeSpan.FromSeconds(10));
        Assert.Equal(before + 1, _channel.Sent<DigestCheck>().Count);
        _session.IsDragging = false;
        _time.Advance(TimeSpan.FromSeconds(1));
        Assert.Equal(before + 2, _channel.Sent<DigestCheck>().Count);
    }

    [Fact]
    public void AckStall_WithAdvancingHeartbeat_ResyncsAfterFiveSeconds()
    {
        StartSynced();
        Receive(Heartbeat.MessageType, new Heartbeat { FrameIndex = 100 });
        _session.Send(EditCommand());
        Receive(Heartbeat.MessageType, new Heartbeat { FrameIndex = 400 });

        _time.Advance(TimeSpan.FromSeconds(4));
        Assert.Equal(1, _session.Epoch);
        _time.Advance(TimeSpan.FromSeconds(2));
        Assert.Equal(2, _session.Epoch);
        Assert.Equal(SyncReason.AckStall, _channel.LastSent<SyncBegin>().Reason);
    }

    [Fact]
    public void AckStall_WithoutHeartbeatProgress_DoesNotResync()
    {
        StartSynced();
        _session.Send(EditCommand());
        _time.Advance(TimeSpan.FromSeconds(20));
        Assert.Equal(1, _session.Epoch);
    }

    [Fact]
    public void ThreeFailuresInARow_StopAutomaticResync_AndShowCannotSync()
    {
        var connectFailures = new List<string>();
        _session.ConnectSyncFailed += connectFailures.Add;
        _session.StartConnectSync();
        Receive(SyncFailed.MessageType, new SyncFailed { Epoch = 1, Code = SyncFailCode.DigestMismatch });
        Assert.Equal(2, _session.Epoch);
        Receive(SyncFailed.MessageType, new SyncFailed { Epoch = 2, Code = SyncFailCode.DigestMismatch });
        Assert.Equal(3, _session.Epoch);
        Receive(SyncFailed.MessageType, new SyncFailed { Epoch = 3, Code = SyncFailCode.DigestMismatch });

        Assert.Equal(SyncState.CannotSync, _session.State);
        Assert.Equal(3, _session.Epoch);
        Assert.Single(connectFailures);
        Assert.Contains("同期できません", connectFailures[0]);

        // 自動の送り直しは止まるが、手動で再開できる。
        _session.RequestFullResync(SyncReason.DigestMismatch);
        Assert.Equal(3, _session.Epoch);
        _session.RequestFullResync(SyncReason.Manual);
        Assert.Equal(4, _session.Epoch);
        Assert.Equal(SyncState.Syncing, _session.State);
    }

    [Fact]
    public void Disconnect_ResetsTheSession()
    {
        StartSynced();
        _channel.RaiseDisconnected();
        Assert.Equal(SyncState.NotSynced, _session.State);
        Assert.Equal(0, _session.Epoch);
    }

    [Fact]
    public void SplitIntoChunks_KeepsTheTextAndSplitsOnlyAtDocumentBoundaries()
    {
        var yaml = SceneYaml.Write(_scene, _schema);
        var chunks = SyncSession.SplitIntoChunks(yaml, 300).ToList();

        Assert.Equal(yaml, string.Concat(chunks));
        Assert.True(chunks.Count > 1);
        Assert.All(chunks.Skip(1), chunk => Assert.StartsWith("--- !u!", chunk));
    }

    // FR-EDT-13 の「決めたこと」の 1: Connected にする時点を、接続のときの全体送りの SyncApplied に移す。
    [Fact]
    public void Manager_BecomesConnected_OnlyWhenTheConnectSyncIsApplied()
    {
        var runtime = new FakeRuntime();
        using var manager = new RuntimeConnectionManager(runtime.Launcher, runtime.Endpoint, _time);
        var sync = new FakeConnectSync();
        manager.AttachSync(sync);

        manager.Start();
        runtime.SendHello(matchingHashes: true);
        runtime.SendRuntimeReady();

        Assert.Equal(1, sync.Started);
        Assert.Equal(ConnectionState.Connecting, manager.State);
        sync.RaiseApplied();
        Assert.Equal(ConnectionState.Connected, manager.State);
    }

    [Fact]
    public void Manager_Stops_WhenTheConnectSyncFails()
    {
        var runtime = new FakeRuntime();
        using var manager = new RuntimeConnectionManager(runtime.Launcher, runtime.Endpoint, _time);
        var sync = new FakeConnectSync();
        manager.AttachSync(sync);
        manager.Start();
        runtime.SendHello(matchingHashes: true);
        runtime.SendRuntimeReady();

        sync.RaiseFailed("同期できません");

        Assert.Equal(ConnectionState.Stopped, manager.State);
        Assert.Equal("同期できません", manager.StopReason);
    }

    private sealed class FakeConnectSync : IConnectSync
    {
        public int Started { get; private set; }

        public event Action? ConnectSyncApplied;

        public event Action<string>? ConnectSyncFailed;

        public void StartConnectSync() => Started++;

        public void RaiseApplied() => ConnectSyncApplied?.Invoke();

        public void RaiseFailed(string reason) => ConnectSyncFailed?.Invoke(reason);
    }
}
