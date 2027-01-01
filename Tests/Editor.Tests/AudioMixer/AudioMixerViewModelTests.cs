using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.AudioMixer;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.RenderPipeline;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.PrefabFiles;
using System.Text.Json.Nodes;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

/// <summary>Audio Mixer のパネルの ViewModel を、一時フォルダのプロジェクトと本物の文書につないだ形。</summary>
internal sealed class AudioMixerRig : IDisposable
{
    public const string MixerPath = "Assets/Main.mixer";

    private readonly DirtyAssetTracker _tracker = new();

    public DirtyAssetTracker Tracker => _tracker;

    public AudioMixerRig(string? yaml = null)
    {
        Context.Files.Write(MixerPath, yaml ?? AudioMixerSamples.EditorSample());
        Context.Files.Database.Refresh();
        Mixer = Context.Files.Guid(MixerPath);
        Documents = new OpenAssetDocuments(_tracker, Channel, null, null);
        Usage = new AudioMixerGroupUsage(Context.Scene, Context.Stage, Context.Files.Database, Context.Files.Logs);
        Model = new AudioMixerViewModel(Context.AssetSelection, Context.Files.Database, Documents, Context.Undo, Channel, Usage, Prompt);
        Context.AssetSelection.Select(MixerPath);
    }

    public PrefabTestContext Context { get; } = new();

    public FakeRuntimeChannel Channel { get; } = new(connected: true);

    public StubPrompt Prompt { get; } = new();

    public OpenAssetDocuments Documents { get; }

    public AudioMixerGroupUsage Usage { get; }

    public AudioMixerViewModel Model { get; }

    public AssetGuid Mixer { get; }

    public UndoStack Undo => Context.Undo;

    public AudioMixerData Data => Model.Document!.Data;

    public string Text => AudioMixerSerializer.Write(Model.Document!);

    public AudioMixerGroupViewModel Group(long fileId) => Model.Groups.Single(group => group.FileId == fileId);

    /// <summary>Output が、Audio Mixer のグループを指す Audio Source。</summary>
    public static ComponentData Source(AssetGuid mixer, long group)
    {
        var source = ComponentData.CreateDefault(PrefabTestContext.Schema, "AudioSource");
        source.Set("output", new JsonObject { ["guid"] = mixer.ToString(), ["fileID"] = group });
        return source;
    }

    /// <summary>開いているシーンに、Audio Source を足す。</summary>
    public EntityId AddSource(string name, long group, AssetGuid? mixer = null)
    {
        return Context.Add(name, null, Source(mixer ?? Mixer, group));
    }

    /// <summary>閉じているファイルに、同じグループを指す Audio Source を count 個書く。</summary>
    public string WriteClosedFile(string relative, long group, int count)
    {
        var scene = new SceneDocument();
        scene.ReplaceAll(Enumerable.Range(0, count).Select(index => new EntityData(
            EntityId.NewId(), null,
            [SceneFiles.SceneFileFixtures.Info(PrefabTestContext.Schema, $"Closed{index}"), SceneFiles.SceneFileFixtures.Transform(PrefabTestContext.Schema, index + 1), Source(Mixer, group)])));
        Context.Files.Write(relative, SceneYaml.Write(scene, PrefabTestContext.Schema));
        return Context.Files.Full(relative);
    }

    /// <summary>開いているシーンを、ファイルに保存した形にする。</summary>
    public void SaveScene(string relative)
    {
        Context.Files.Write(relative, SceneYaml.Write(Context.Scene, PrefabTestContext.Schema));
        Context.Scene.SetFilePath(Context.Files.Full(relative));
        Context.Scene.MarkSaved();
    }

    /// <summary>開いている文書の Audio Source の Output。空は null。</summary>
    public List<JsonNode?> Outputs()
    {
        return Context.Scene.Entities()
            .Select(entity => entity.FindComponent("AudioSource")).Where(source => source is not null)
            .Select(source => source!.Get("output")).ToList();
    }

    public void Dispose()
    {
        Model.Dispose();
        Context.Dispose();
    }

    public sealed class StubPrompt : IAudioMixerDeletePrompt
    {
        public bool Answer { get; set; } = true;

        public List<(string Name, int Open, int Closed)> Calls { get; } = [];

        public bool Confirm(string groupName, int openCount, int closedCount)
        {
            Calls.Add((groupName, openCount, closedCount));
            return Answer;
        }
    }
}

public sealed class AudioMixerViewModelTests
{
    private const long Master = AudioMixerSamples.Master;
    private const long A = AudioMixerSamples.A;
    private const long A1 = AudioMixerSamples.A1;
    private const long B = AudioMixerSamples.B;
    private const long Snapshot = AudioMixerSamples.Snapshot;
    private const long Quiet = AudioMixerSamples.Quiet;

    public static TheoryData<string, Func<AudioMixerViewModel, bool>> Operations => new()
    {
        { "音量", model => model.SetVolume(B, -30) },
        { "Mute", model => model.SetMute(B, true) },
        { "Solo", model => model.SetSolo(B, true) },
        { "Bypass", model => model.SetBypass(B, false) },
        { "グループの追加", model => model.AddGroup(A) },
        { "グループの削除", model => model.RemoveGroup(A) },
        { "グループの名前", model => model.RenameGroup(A, "Renamed") },
        { "親", model => model.SetParent(A1, B) },
        { "Snapshot の追加", model => model.AddSnapshot() },
        { "Snapshot の削除", model => model.RemoveSnapshot(Snapshot) },
        { "Snapshot の名前", model => model.RenameSnapshot(Quiet, "Loud") },
        { "Snapshot の選択", model => model.SelectSnapshot(Snapshot) },
        { "初めの指定", model => model.SetStartSnapshot(Quiet) },
        { "音量の名前の追加", model => model.ExposeVolume(B) },
        { "音量の名前の変更", model => model.RenameExposedVolume(0, "Music") },
        { "音量の名前を外す", model => model.UnexposeVolume(0) },
    };

    [Theory]
    [MemberData(nameof(Operations))]
    public void EveryOperation_IsUndoneOnce(string name, Func<AudioMixerViewModel, bool> operation)
    {
        using var rig = new AudioMixerRig();
        var before = rig.Text;

        Assert.True(operation(rig.Model), name);
        Assert.Equal(1, rig.Undo.UndoCount);
        var after = rig.Text;
        Assert.NotEqual(before, after);

        rig.Undo.Undo();
        Assert.Equal(before, rig.Text);
        rig.Undo.Redo();
        Assert.Equal(after, rig.Text);
        Assert.Equal(after, rig.Text);
    }

    [Fact]
    public void Drag_IsOneUndo()
    {
        using var rig = new AudioMixerRig();
        var group = rig.Group(B);

        for (var step = 1; step <= 10; step++)
        {
            group.Volume = -step;
        }
        Assert.Equal(0, rig.Undo.UndoCount);
        group.CommitVolume();

        Assert.Equal(1, rig.Undo.UndoCount);
        Assert.Equal(-10, rig.Data.Snapshots[1].Volumes[B]);
    }

    [Theory]
    [InlineData(-80f, -100.0)]
    [InlineData(20f, 50.0)]
    [InlineData(-10f, double.NaN)]
    public void CommitVolume_ThatChangesNothing_ShowsTheAssetValue(float current, double typed)
    {
        using var rig = new AudioMixerRig();
        rig.Model.SetVolume(B, current);
        var group = rig.Group(B);
        var undo = rig.Undo.UndoCount;

        group.Volume = typed;
        group.CommitVolume();

        Assert.Equal(current, group.Volume);
        Assert.Equal(undo, rig.Undo.UndoCount);
    }

    [Fact]
    public void Volume_GoesToTheSelectedSnapshot()
    {
        using var rig = new AudioMixerRig();
        Assert.True(rig.Model.SetMute(B, true));

        Assert.True(rig.Model.SelectSnapshot(Snapshot));
        Assert.Equal(20, rig.Group(B).Volume);
        Assert.True(rig.Model.SetVolume(B, -30));

        Assert.Equal(-30, rig.Data.Snapshots[0].Volumes[B]);
        Assert.False(rig.Data.Snapshots[1].Volumes.ContainsKey(B));
        Assert.True(rig.Group(B).IsMuted);
        Assert.True(rig.Model.SelectSnapshot(Quiet));
        Assert.True(rig.Group(B).IsMuted);
        Assert.Equal(0, rig.Group(B).Volume);
    }

    [Fact]
    public void DefaultNames_DoNotCollide()
    {
        using var rig = new AudioMixerRig();
        Assert.True(rig.Model.AddSnapshot());
        Assert.True(rig.Model.AddSnapshot());
        Assert.Equal(["Snapshot", "Quiet", "New Snapshot", "New Snapshot 1"], rig.Model.Snapshots.Select(row => row.Name));
        Assert.Equal(2, rig.Undo.UndoCount);

        Assert.True(rig.Model.RenameGroup(A1, "Bgm"));
        Assert.True(rig.Model.RenameGroup(B, "Bgm"));
        Assert.True(rig.Model.ExposeVolume(A1));
        Assert.True(rig.Model.ExposeVolume(B));
        Assert.Equal(["BgmVolume", "BgmVolume 1"], rig.Model.ExposedVolumes.Skip(2).Select(row => row.Name));
        Assert.Equal(6, rig.Undo.UndoCount);
        Assert.False(rig.Group(B).CanExposeVolume);
    }

    [Theory]
    [InlineData(Quiet, Quiet, -12.5f)]
    [InlineData(AudioMixerSamples.MissingSnapshot, Snapshot, -6f)]
    public void MissingTargetSnapshot_UsesTheStartSnapshot(long start, long used, float shown)
    {
        var yaml = AudioMixerSamples.EditorSample()
            .Replace("m_StartSnapshot: {fileID: 24500006}", $"m_StartSnapshot: {{fileID: {start}}}")
            .Replace("m_TargetSnapshot: {fileID: 24500020}", $"m_TargetSnapshot: {{fileID: {AudioMixerSamples.MissingSnapshot}}}");
        using var rig = new AudioMixerRig(yaml);
        var other = used == Quiet ? Snapshot : Quiet;

        // 開いただけでは、書き換えない。
        Assert.False(rig.Model.Document!.IsDirty);
        Assert.Equal(yaml, rig.Text);
        Assert.Equal(shown, rig.Group(A).Volume);
        Assert.True(rig.Model.Snapshots.Single(row => row.IsSelected).FileId == used);

        Assert.True(rig.Model.SetVolume(A, -12));
        var otherVolume = rig.Data.Snapshots.Single(snapshot => snapshot.FileId == other).Volumes[A];
        Assert.Equal(-12, rig.Data.Snapshots.Single(snapshot => snapshot.FileId == used).Volumes[A]);
        Assert.Equal(other == Quiet ? -12.5f : -6f, otherVolume);
        Assert.Equal(AudioMixerSamples.MissingSnapshot, rig.Data.TargetSnapshot);

        rig.Undo.Undo();
        Assert.True(rig.Model.AddSnapshot());
        Assert.Equal(shown, rig.Data.Snapshots[^1].Volumes[A]);
        Assert.Equal(used, rig.Data.Snapshots[^1].CopiedFrom);
    }

    [Fact]
    public void ExposedList_HandlesDuplicatesAndOtherItems()
    {
        const string old = "  - guid: b0000000000000000000000000000002\n    name: MusicVolume\n"
            + "  - guid: b0000000000000000000000000000001\n    name: MasterVolume\n";
        const string replaced = "  - guid: b0000000000000000000000000000002\n    name: Level\n"
            + "  - guid: b0000000000000000000000000000005\n    name: Level\n"
            + "  - guid: c0000000000000000000000000000002\n    name: Pitch\n";
        var yaml = AudioMixerSamples.EditorSample().Replace(old, replaced);
        Assert.Contains(replaced, yaml);
        using var rig = new AudioMixerRig(yaml);
        Assert.Equal([(0, "Level", "A"), (1, "Level", "B")], rig.Model.ExposedVolumes.Select(row => (row.Index, row.Name, row.GroupName)));

        Assert.True(rig.Model.RenameExposedVolume(1, "SeLevel"));
        Assert.Equal(["Level", "SeLevel", "Pitch"], rig.Data.ExposedParameters.Select(parameter => parameter.Name));

        rig.Undo.Undo();
        Assert.True(rig.Model.UnexposeVolume(1));
        Assert.Equal(["Level", "Pitch"], rig.Data.ExposedParameters.Select(parameter => parameter.Name));
        Assert.Contains("  - guid: c0000000000000000000000000000002\n    name: Pitch\n", rig.Text);

        // 音量でない項目の名前とも、重ねない。
        var count = rig.Undo.UndoCount;
        var before = rig.Text;
        Assert.False(rig.Model.RenameExposedVolume(0, "Pitch"));
        Assert.False(rig.Model.RenameExposedVolume(1, "Other"));
        Assert.False(rig.Model.UnexposeVolume(1));
        Assert.Equal(count, rig.Undo.UndoCount);
        Assert.Equal(before, rig.Text);
    }

    [Fact]
    public void RefusedOperations_ChangeNothing()
    {
        using var rig = new AudioMixerRig();
        Assert.True(rig.Model.RemoveSnapshot(Snapshot));
        var before = rig.Text;

        Assert.False(rig.Model.RemoveGroup(Master));
        Assert.False(rig.Model.SetParent(Master, B));
        Assert.False(rig.Model.SetParent(A, A1));
        Assert.False(rig.Model.SetParent(A, A));
        Assert.False(rig.Model.RemoveSnapshot(Quiet));
        Assert.False(rig.Model.RenameGroup(A, string.Empty));
        Assert.False(rig.Model.RenameSnapshot(Quiet, string.Empty));
        Assert.False(rig.Model.RenameExposedVolume(0, string.Empty));
        Assert.False(rig.Model.RenameExposedVolume(0, "MasterVolume"));
        Assert.False(rig.Model.RenameGroup(A, "A"));

        Assert.Equal(before, rig.Text);
        Assert.Equal(1, rig.Undo.UndoCount);
        Assert.False(rig.Group(Master).CanRemove);
        Assert.False(rig.Model.CanSetParent(A, A1));
        Assert.False(rig.Model.CanSetParent(Master, B));
        Assert.True(rig.Model.CanSetParent(A1, B));
        Assert.False(rig.Model.CanRemoveSnapshot);

        rig.Undo.Undo();
        Assert.False(rig.Model.RenameSnapshot(Quiet, "Snapshot"));
        Assert.True(rig.Model.CanRemoveSnapshot);
    }

    private static List<string> Subscriptions(AudioMixerRig rig)
    {
        return rig.Channel.SentEnvelopes.Where(envelope => envelope.Type == SubscribeAudioMeters.MessageType)
            .Select(envelope => envelope.ReadBody<SubscribeAudioMeters>().Guid).ToList();
    }

    [Fact]
    public void Meters_FollowTheVisiblePanel()
    {
        using var rig = new AudioMixerRig();
        rig.Context.Files.Write("Assets/Other.mixer", AudioMixerSamples.EditorSample());
        rig.Context.Files.Database.Refresh();
        var main = rig.Mixer.ToString();
        var other = rig.Context.Files.Guid("Assets/Other.mixer").ToString();
        // 見えていないあいだは、何も送らない。
        Assert.Empty(Subscriptions(rig));

        rig.Model.IsVisible = true;
        rig.Model.IsVisible = false;
        rig.Context.AssetSelection.Select("Assets/Other.mixer");
        rig.Context.AssetSelection.Select(AudioMixerRig.MixerPath);
        Assert.Equal([main, string.Empty], Subscriptions(rig));

        rig.Model.IsVisible = true;
        rig.Context.AssetSelection.Select("Assets/Other.mixer");
        rig.Channel.RaiseConnected();
        // エンティティを選んだとき（アセットの選択が空）は、替えない。
        rig.Context.AssetSelection.Clear();

        Assert.Equal([main, string.Empty, main, other, other], Subscriptions(rig));
    }

    [Fact]
    public void Meters_ShowDecibels_AndReset()
    {
        using var rig = new AudioMixerRig();
        rig.Model.IsVisible = true;
        var guid = rig.Mixer.ToString();
        void Receive(string mixer, long[] fileIds, float[] peaks)
        {
            rig.Channel.RaiseMessage(Envelope.Create(
                EnvelopeKind.Event, AudioMeters.MessageType, new AudioMeters { Guid = mixer, FileIds = fileIds, Peaks = peaks }));
        }

        Receive(guid, [Master, A, B], [1, 0.5f, 0]);
        Assert.Equal(0, rig.Group(Master).Meter);
        Assert.Equal(-6.02, rig.Group(A).Meter, 0.01);
        Assert.Equal(-80, rig.Group(B).Meter);
        // 届かなかったグループは、いちばん下。
        Assert.Equal(-80, rig.Group(A1).Meter);

        // ほかの Audio Mixer の値は、出さない。
        Receive(new string('f', 32), [Master], [0.25f]);
        Assert.Equal(0, rig.Group(Master).Meter);

        Receive(guid, [], []);
        Assert.All(rig.Model.Groups, group => Assert.Equal(-80, group.Meter));

        Receive(guid, [Master], [4]);
        Assert.Equal(12.04, rig.Group(Master).Meter, 0.01);
        rig.Channel.RaiseDisconnected();
        Assert.All(rig.Model.Groups, group => Assert.Equal(-80, group.Meter));
    }
}
