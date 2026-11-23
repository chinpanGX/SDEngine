using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Assets;

// FR-PRJ-03 の補助の受け入れ条件: 未保存の編集があるとき、2 つの選択肢（ファイルの内容を読み込む、自分の編集を残す）のそれぞれで結果が正しい。
public sealed class DocumentReloaderTests : IDisposable
{
    private const string ProfilePath = "Assets/Profiles/Sky.volumeprofile";

    private readonly AssetProject _project = new();
    private readonly SchemaDocument _schema = VolumeSamples.LoadSchema();
    private readonly FakeFileChangeSource _source = new();
    private readonly AssetWatcher _watcher;
    private readonly VolumeProfileStore _store;
    private readonly UndoStack _undo = new();
    private readonly ScriptedPrompt _prompt = new();
    private readonly List<VolumeProfileDocument> _reloaded = [];
    private readonly DocumentReloader _reloader;
    private readonly VolumeProfileDocument _open;

    private sealed class ScriptedPrompt : IReloadConflictPrompt
    {
        public ReloadChoice Choice { get; set; } = ReloadChoice.LoadFromFile;

        public int AskCount { get; private set; }

        public ReloadChoice Ask(string name, string path)
        {
            AskCount++;
            return Choice;
        }
    }

    public DocumentReloaderTests()
    {
        _project.MakeFolder("Assets/Profiles");
        var first = new VolumeProfileDocument(_schema, _project.Full(ProfilePath));
        VolumeProfileCommands.AddComponent(first, VolumeSamples.All).Do();
        first.Save();
        _project.Database.Refresh();

        _store = new VolumeProfileStore(_schema, _project.Root, null, _project.Database);
        _watcher = new AssetWatcher(_project.Database, _source);
        _store.FileWritten += _watcher.Ledger.Record;
        _reloader = new DocumentReloader(_store, _watcher, _prompt, _reloaded.Add, _undo, _project.Logs);
        _open = _store.Find(ProfilePath)!;
    }

    public void Dispose()
    {
        _reloader.Dispose();
        _watcher.Dispose();
        _project.Dispose();
    }

    // 外から、Second を足した内容に書き換えて、変更の通知を届ける。
    private void WriteExternally()
    {
        var other = new VolumeProfileDocument(_schema, _project.Full(ProfilePath));
        VolumeProfileCommands.AddComponent(other, VolumeSamples.All).Do();
        VolumeProfileCommands.AddComponent(other, VolumeSamples.Second).Do();
        _project.Write(ProfilePath, VolumeProfileSerializer.Write(other));
        _source.Raise(new FileChange(_project.Full(ProfilePath), FileChangeKind.Changed));
    }

    private static string[] Names(VolumeProfileDocument document)
    {
        return [.. document.Components.Select(component => component.TypeName)];
    }

    [Fact]
    public void ExternalChange_WithNoUnsavedEdit_IsTakenInAsAnEditAndTheRuntimeIsToldToResync()
    {
        WriteExternally();

        Assert.Equal([VolumeSamples.All, VolumeSamples.Second], Names(_open));
        Assert.False(_open.IsDirty);
        Assert.Equal(0, _prompt.AskCount);
        Assert.Equal([_open], _reloaded);
        Assert.Equal(1, _undo.UndoCount);
    }

    [Fact]
    public void UndoOfTheTakenInChange_BringsBackTheEarlierContent()
    {
        WriteExternally();

        _undo.Undo();

        Assert.Equal([VolumeSamples.All], Names(_open));
        // ファイルとは違う内容になったので、未保存。
        Assert.True(_open.IsDirty);
    }

    [Fact]
    public void ExternalChange_WithUnsavedEdit_LoadFromFile_ReplacesTheEditAndCanBeUndone()
    {
        VolumeProfileCommands.SetActive(_open, VolumeSamples.All, false).Do();
        Assert.True(_open.IsDirty);
        _prompt.Choice = ReloadChoice.LoadFromFile;

        WriteExternally();

        Assert.Equal(1, _prompt.AskCount);
        Assert.Equal([VolumeSamples.All, VolumeSamples.Second], Names(_open));
        Assert.True(_open.Find(VolumeSamples.All)!.Active);
        Assert.False(_open.IsDirty);
        Assert.Single(_reloaded);

        _undo.Undo();
        Assert.False(_open.Find(VolumeSamples.All)!.Active);
    }

    [Fact]
    public void ExternalChange_WithUnsavedEdit_KeepMine_LeavesTheEditAndDoesNotAskAgainForTheSameFile()
    {
        VolumeProfileCommands.SetActive(_open, VolumeSamples.All, false).Do();
        _prompt.Choice = ReloadChoice.KeepMine;

        WriteExternally();
        Assert.Equal(1, _prompt.AskCount);
        Assert.Equal([VolumeSamples.All], Names(_open));
        Assert.False(_open.Find(VolumeSamples.All)!.Active);
        Assert.True(_open.IsDirty);
        Assert.Empty(_reloaded);

        // 同じ内容の通知（保存の通知が重ねて届くなど）では、聞き直さない。
        _source.Raise(new FileChange(_project.Full(ProfilePath), FileChangeKind.Changed));
        Assert.Equal(1, _prompt.AskCount);
    }

    [Fact]
    public void KeepMine_AsksAgainWhenTheFileChangesToADifferentContent()
    {
        VolumeProfileCommands.SetActive(_open, VolumeSamples.All, false).Do();
        _prompt.Choice = ReloadChoice.KeepMine;
        WriteExternally();

        var third = new VolumeProfileDocument(_schema, _project.Full(ProfilePath));
        VolumeProfileCommands.AddComponent(third, VolumeSamples.Second).Do();
        _project.Write(ProfilePath, VolumeProfileSerializer.Write(third));
        _source.Raise(new FileChange(_project.Full(ProfilePath), FileChangeKind.Changed));

        Assert.Equal(2, _prompt.AskCount);
    }

    [Fact]
    public void TheEditorsOwnSave_IsNotTakenInAgain()
    {
        VolumeProfileCommands.SetActive(_open, VolumeSamples.All, false).Do();
        _open.Save();

        _source.Raise(new FileChange(_project.Full(ProfilePath), FileChangeKind.Changed));

        Assert.Equal(0, _prompt.AskCount);
        Assert.Empty(_reloaded);
        Assert.Equal(0, _undo.UndoCount);
    }

    [Fact]
    public void AFileWithTheSameContent_IsIgnored_EvenWhenOnlyTheTimestampChanged()
    {
        _project.Write(ProfilePath, VolumeProfileSerializer.Write(_open));

        _source.Raise(new FileChange(_project.Full(ProfilePath), FileChangeKind.Changed));

        Assert.Empty(_reloaded);
        Assert.Equal(0, _undo.UndoCount);
    }

    [Fact]
    public void AProfileThatIsNotOpen_IsNotLoaded()
    {
        const string otherPath = "Assets/Profiles/Other.volumeprofile";
        var other = new VolumeProfileDocument(_schema, _project.Full(otherPath));
        VolumeProfileCommands.AddComponent(other, VolumeSamples.Second).Do();
        other.Save();
        _project.Database.Refresh();

        _source.Raise(new FileChange(_project.Full(otherPath), FileChangeKind.Changed));

        Assert.Empty(_reloaded);
        Assert.Null(_store.FindOpen(otherPath));
    }

    [Fact]
    public void AnUnreadableFile_IsReportedAsAWarning_AndTheOpenProfileIsKept()
    {
        _project.Write(ProfilePath, "this is not a profile");

        _source.Raise(new FileChange(_project.Full(ProfilePath), FileChangeKind.Changed));

        Assert.Equal([VolumeSamples.All], Names(_open));
        Assert.Contains(_project.Warnings, entry => entry.Message.Contains("読み込めない", StringComparison.Ordinal));
        Assert.Empty(_reloaded);
    }
}
