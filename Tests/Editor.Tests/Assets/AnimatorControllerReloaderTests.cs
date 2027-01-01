using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>開いている Animator Controller を、エディタの外が書き換えたときの読み直し。</summary>
public sealed class AnimatorControllerReloaderTests : IDisposable, IReloadConflictPrompt
{
    private const string ControllerPath = "Assets/Hero.controller";
    private const string UnknownItem = "  m_CustomThing: 7\n";

    private static readonly string s_sample = AnimatorControllerSerializer.Write(AnimatorControllerSamples.Full());

    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();
    private readonly FakeFileChangeSource _source = new();
    private readonly OpenAssetDocuments _documents;
    private readonly AssetWatcher _watcher;
    private readonly AnimatorControllerReloader _reloader;
    private readonly AnimatorControllerDocument _document;
    private ReloadChoice _choice = ReloadChoice.LoadFromFile;
    private int _askCount;

    public AnimatorControllerReloaderTests()
    {
        _files.Write(ControllerPath, s_sample);
        _files.Database.Refresh();
        _documents = new OpenAssetDocuments(new DirtyAssetTracker(), new FakeRuntimeChannel(connected: true), null, null);
        _watcher = new AssetWatcher(_files.Database, _source);
        _documents.FileWritten += _watcher.Ledger.Record;
        _reloader = new AnimatorControllerReloader(_documents, _files.Database, _watcher, this, _undo, _files.Logs);
        _document = _documents.OpenAnimatorController(_files.Full(ControllerPath))!;
    }

    private string Text => AnimatorControllerSerializer.Write(_document);

    public void Dispose()
    {
        _reloader.Dispose();
        _watcher.Dispose();
        _files.Dispose();
    }

    public ReloadChoice Ask(string name, string path)
    {
        _askCount++;
        return _choice;
    }

    [Fact]
    public void ExternalChange_IsLoadedAndUndoneOnce()
    {
        var before = Text;
        var run = new AnimatorStateData { FileId = 901, Name = "Run", Position = new GraphPosition(1, 2) };
        var external = External(data => AnimatorControllerEdit.AddState(data, run))
            .Replace("AnimatorController:\n", "AnimatorController:\n" + UnknownItem, StringComparison.Ordinal);
        Assert.Contains(UnknownItem, external, StringComparison.Ordinal);

        WriteExternally(external);

        Assert.Equal(0, _askCount);
        Assert.Equal(4, _document.Data.States.Count);
        Assert.False(_document.IsDirty);
        Assert.Equal(1, _undo.UndoCount);

        _undo.Undo();
        Assert.Equal(before, Text);
        _undo.Redo();

        // 読み直したあとの編集を保存しても、外で足した状態と、知らない項目が残る。
        _undo.Execute(AnimatorControllerCommands.Set(
            _document, "Rename", data => AnimatorControllerEdit.SetState(data, 901, state => state with { Name = "Sprint" })));
        _document.Save();
        var saved = _files.Read(ControllerPath);
        Assert.Contains(UnknownItem, saved, StringComparison.Ordinal);
        Assert.Contains(AnimatorControllerSerializer.Read(saved).Data.States, state => state.Name == "Sprint");
    }

    [Theory]
    [InlineData(ReloadChoice.LoadFromFile)]
    [InlineData(ReloadChoice.KeepMine)]
    public void ExternalChange_WithUnsavedEdits_Asks(ReloadChoice choice)
    {
        _choice = choice;
        Rename(101, "Mine");
        var mine = Text;
        var external = External(data => AnimatorControllerEdit.SetState(data, 102, state => state with { Name = "Theirs" }));

        WriteExternally(external);
        RaiseChanged();

        Assert.Equal(1, _askCount);
        Assert.Equal(choice == ReloadChoice.LoadFromFile ? external : mine, Text);
        Assert.Equal(choice == ReloadChoice.KeepMine, _document.IsDirty);
        if (choice == ReloadChoice.LoadFromFile)
        {
            _undo.Undo();
            Assert.Equal(mine, Text);
        }
    }

    [Fact]
    public void OwnSave_IsNotReloaded()
    {
        Rename(101, "Saved");
        _document.Save();
        Rename(102, "Unsaved");
        var data = _document.Data;

        RaiseChanged();

        Assert.Equal(0, _askCount);
        Assert.Same(data, _document.Data);
        Assert.True(_document.IsDirty);
    }

    [Fact]
    public void BrokenExternalChange_KeepsTheDocument()
    {
        var data = _document.Data;

        WriteExternally(AnimatorControllerSamples.Broken());

        Assert.Same(data, _document.Data);
        Assert.Equal(0, _undo.UndoCount);
        Assert.Single(_files.Warnings);
    }

    [Fact]
    public void ClosedController_IsNotRead()
    {
        _documents.Close(_files.Full(ControllerPath));

        WriteExternally(External(data => AnimatorControllerEdit.RemoveState(data, 103)));

        Assert.Equal(3, _document.Data.States.Count);
        Assert.Equal(0, _undo.UndoCount);
    }

    private void Rename(long state, string name)
    {
        _undo.Execute(AnimatorControllerCommands.Set(
            _document, "Rename", data => AnimatorControllerEdit.SetState(data, state, value => value with { Name = name })));
    }

    // 見本を別に読んで変えた、外部のツールが書く文字列。
    private static string External(Func<AnimatorControllerData, AnimatorControllerData> change)
    {
        var document = AnimatorControllerSerializer.Read(s_sample, ControllerPath);
        AnimatorControllerCommands.Set(document, "External", change).Do();
        return AnimatorControllerSerializer.Write(document);
    }

    private void WriteExternally(string text)
    {
        _files.Write(ControllerPath, text);
        RaiseChanged();
    }

    private void RaiseChanged()
    {
        _source.Raise(new FileChange(_files.Full(ControllerPath), FileChangeKind.Changed));
    }
}
