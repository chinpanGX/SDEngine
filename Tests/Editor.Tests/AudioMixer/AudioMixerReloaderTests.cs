using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

/// <summary>開いている Audio Mixer を、エディタの外が書き換えたときの読み直し。</summary>
public sealed class AudioMixerReloaderTests : IDisposable, IReloadConflictPrompt
{
    private const long A = AudioMixerSamples.A;
    private const long B = AudioMixerSamples.B;
    private const long Quiet = AudioMixerSamples.Quiet;

    private readonly AudioMixerRig _rig = new();
    private readonly FakeFileChangeSource _source = new();
    private readonly AssetWatcher _watcher;
    private readonly AudioMixerReloader _reloader;
    private ReloadChoice _choice = ReloadChoice.LoadFromFile;
    private int _askCount;

    public AudioMixerReloaderTests()
    {
        _watcher = new AssetWatcher(_rig.Context.Files.Database, _source);
        _reloader = new AudioMixerReloader(_rig.Documents, _rig.Context.Files.Database, _watcher, this, _rig.Undo, _rig.Context.Files.Logs);
    }

    public void Dispose()
    {
        _reloader.Dispose();
        _watcher.Dispose();
        _rig.Dispose();
    }

    public ReloadChoice Ask(string name, string path)
    {
        _askCount++;
        return _choice;
    }

    [Fact]
    public void ExternalChange_WithoutUnsavedEdits_LoadsWithoutAsking_AndUndoesOnce()
    {
        var before = _rig.Text;
        var external = External(data => AudioMixerEdit.RenameGroup(AudioMixerEdit.AddGroup(data, B, AudioMixerSamples.Editor().NewGroup()), B, "Music"));

        WriteExternally(external);

        Assert.Equal(0, _askCount);
        Assert.Equal(external, _rig.Text);
        Assert.Equal("Music", _rig.Group(B).Name);
        Assert.False(_rig.Model.Document!.IsDirty);

        // 読み直したあとの編集を保存しても、外部で足したグループが残る。
        Assert.True(_rig.Model.SetVolume(B, -30));
        _rig.Model.Document.Save();
        Assert.Equal(
            AudioMixerSerializer.Read(external).Data.Groups.Select(group => group.FileId),
            AudioMixerSerializer.Read(_rig.Context.Files.Read(AudioMixerRig.MixerPath)).Data.Groups.Select(group => group.FileId));

        _rig.Undo.Undo();
        _rig.Undo.Undo();
        Assert.Equal(before, _rig.Text);
        Assert.Equal("B", _rig.Group(B).Name);
        Assert.False(_rig.Undo.CanUndo);
    }

    [Theory]
    [InlineData(ReloadChoice.LoadFromFile)]
    [InlineData(ReloadChoice.KeepMine)]
    public void ExternalChange_WithUnsavedEdits_Asks(ReloadChoice choice)
    {
        _choice = choice;
        Assert.True(_rig.Model.RenameGroup(A, "Mine"));
        var mine = _rig.Text;
        var external = External(data => AudioMixerEdit.RenameGroup(data, B, "Music"));

        WriteExternally(external);
        RaiseChanged();

        Assert.Equal(1, _askCount);
        Assert.Equal(choice == ReloadChoice.LoadFromFile ? external : mine, _rig.Text);
        Assert.Equal(choice == ReloadChoice.KeepMine, _rig.Model.Document!.IsDirty);
        if (choice == ReloadChoice.LoadFromFile)
        {
            _rig.Undo.Undo();
            Assert.Equal(mine, _rig.Text);
        }
    }

    [Fact]
    public void OwnSave_IsNotReloaded()
    {
        Assert.True(_rig.Model.AddGroup(A));
        Assert.True(_rig.Model.AddSnapshot());
        _rig.Model.Document!.Save();
        var data = _rig.Data;

        RaiseChanged();

        Assert.Equal(0, _askCount);
        Assert.Same(data, _rig.Data);
        Assert.False(_rig.Model.Document.IsDirty);
    }

    [Fact]
    public void RemovedGroupAndSelectedSnapshot_LeaveThePanel()
    {
        _rig.Model.SelectSnapshot(Quiet);
        _rig.Model.Document!.Save();
        Assert.Equal(Quiet, Assert.Single(_rig.Model.Snapshots, row => row.IsSelected).FileId);

        WriteExternally(External(data => AudioMixerEdit.RemoveSnapshot(AudioMixerEdit.RemoveGroup(data, A), Quiet)));

        Assert.Equal(0, _askCount);
        Assert.Equal(_rig.Data.Groups.Select(group => group.FileId), _rig.Model.Groups.Select(group => group.FileId));
        Assert.DoesNotContain(_rig.Model.Groups, group => group.FileId is A or AudioMixerSamples.A1 or AudioMixerSamples.A2);
        Assert.DoesNotContain(_rig.Model.Snapshots, row => row.FileId == Quiet);
        Assert.Single(_rig.Model.Snapshots, row => row.IsSelected);
    }

    [Fact]
    public void BrokenExternalChange_KeepsTheDocument()
    {
        var data = _rig.Data;

        WriteExternally("[broken");

        Assert.Same(data, _rig.Data);
        Assert.Contains(AudioMixerRig.MixerPath, Assert.Single(_rig.Context.Files.Warnings).Message, StringComparison.Ordinal);
    }

    [Fact]
    public void ExternalChange_DuringAnUndoTransaction_LoadsOnceAfterItCloses()
    {
        var external = External(data => AudioMixerEdit.RenameGroup(data, B, "Music"));
        var undoCount = _rig.Undo.UndoCount;

        using (var drag = _rig.Undo.BeginTransaction("Drag"))
        {
            WriteExternally(external);
            RaiseChanged();
            Assert.Equal("B", _rig.Group(B).Name);
            drag.Commit();
        }

        Assert.Equal(external, _rig.Text);
        Assert.Equal(undoCount + 1, _rig.Undo.UndoCount);
        Assert.False(_rig.Model.Document!.IsDirty);
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void UndoAfterReloadInPrefabMode_SavesAConsistentFile(bool externalAdds)
    {
        var context = _rig.Context;
        context.Add("Box");
        var prefab = context.PathOfGuid(context.Creator.CreateFromEntity(context.Entity("Box"), "Assets")!.Value.Guid.ToString())!;
        var before = _rig.Text;
        Assert.True(_rig.Model.RenameGroup(B, "Mine"));
        _rig.Model.Document!.Save();
        Assert.True(context.Stage.Open(prefab));
        var external = External(data => externalAdds
            ? AudioMixerEdit.AddGroup(data, B, AudioMixerSamples.Editor().NewGroup())
            : AudioMixerEdit.RemoveGroup(data, A));

        // 読み直しは Prefab の側の履歴に積まれ、閉じると履歴ごと捨てられる。
        WriteExternally(external);
        Assert.Equal(external, _rig.Text);
        Assert.True(context.Stage.Close());
        _rig.Undo.Undo();
        _rig.Model.Document.Save();

        Assert.Equal(before, _rig.Text);
        var saved = AudioMixerSerializer.Read(context.Files.Read(AudioMixerRig.MixerPath)).Data;
        var ids = saved.Groups.Select(group => group.FileId).ToList();
        Assert.Equal(AudioMixerSamples.Editor().Data.Groups.Select(group => group.FileId), ids);
        Assert.All(saved.Groups, group => Assert.True(group.Parent is not { } parent || ids.Contains(parent)));
        Assert.Equal(before, context.Files.Read(AudioMixerRig.MixerPath));
    }

    // 見本を別に読んで変えた、外部のツールが書く文字列。
    private static string External(Func<AudioMixerData, AudioMixerData> change)
    {
        var document = AudioMixerSamples.Editor();
        AudioMixerCommands.Set(document, "External", change).Do();
        return AudioMixerSerializer.Write(document);
    }

    private void WriteExternally(string text)
    {
        _rig.Context.Files.Write(AudioMixerRig.MixerPath, text);
        RaiseChanged();
    }

    private void RaiseChanged()
    {
        _source.Raise(new FileChange(_rig.Context.Files.Full(AudioMixerRig.MixerPath), FileChangeKind.Changed));
    }
}
