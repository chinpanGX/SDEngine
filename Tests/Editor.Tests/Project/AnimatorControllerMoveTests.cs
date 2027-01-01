using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

/// <summary>Project で名前を変えるか動かした Animator Controller は、同じ文書のまま、パスだけを移す。</summary>
public sealed class AnimatorControllerMoveTests : IDisposable, IReloadConflictPrompt
{
    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();
    private readonly AssetSelectionService _selection = new();
    private readonly FakeFileChangeSource _source = new();
    private readonly OpenAssetDocuments _documents;
    private readonly AssetWatcher _watcher;
    private readonly AnimatorControllerReloader _reloader;
    private int _askCount;

    public AnimatorControllerMoveTests()
    {
        _documents = new OpenAssetDocuments(new DirtyAssetTracker(), new FakeRuntimeChannel(connected: true), null, null);
        _watcher = new AssetWatcher(_files.Database, _source);
        _documents.FileWritten += _watcher.Ledger.Record;
        _reloader = new AnimatorControllerReloader(_documents, _files.Database, _watcher, this, _undo, _files.Logs);
        AssetMove.Connect(_files.Database, _documents, _selection);
    }

    public void Dispose()
    {
        _reloader.Dispose();
        _watcher.Dispose();
        _files.Dispose();
    }

    public ReloadChoice Ask(string name, string path)
    {
        _askCount++;
        return ReloadChoice.LoadFromFile;
    }

    private void WriteSample(string path)
    {
        _files.Write(path, AnimatorControllerSerializer.Write(AnimatorControllerSamples.Full()));
        _files.Database.Refresh();
    }

    [Fact]
    public void RenamedController_KeepsTheEditsAndSavesToTheNewName()
    {
        WriteSample("Assets/New Animator Controller.controller");
        var model = new AnimatorWindowViewModel(_documents, _undo, _selection, _files.Full);
        _selection.Select("Assets/New Animator Controller.controller");
        var document = model.Document!;
        model.AddState();

        Assert.True(_files.Database.Rename("Assets/New Animator Controller.controller", "Hero").Succeeded);
        _source.Raise(
            new FileChange(_files.Full("Assets/New Animator Controller.controller"), FileChangeKind.Deleted),
            new FileChange(_files.Full("Assets/Hero.controller"), FileChangeKind.Created));

        Assert.Same(document, model.Document);
        Assert.Equal("Hero.controller", model.Title);
        Assert.True(document.IsDirty);
        Assert.Equal(0, _askCount);
        Assert.Equal("Assets/Hero.controller", _selection.Path);

        document.Save();
        Assert.False(_files.Exists("Assets/New Animator Controller.controller"));
        Assert.Equal(4, AnimatorControllerSerializer.Read(_files.Read("Assets/Hero.controller")).Data.States.Count);
        _undo.Undo();
        Assert.Equal(3, document.Data.States.Count);
    }

    [Fact]
    public void CreatingTwice_ShowsTheSecondController()
    {
        WriteSample("Assets/New Animator Controller.controller");
        var model = new AnimatorWindowViewModel(_documents, _undo, _selection, _files.Full);
        _selection.Select("Assets/New Animator Controller.controller");
        var first = model.Document!;
        Assert.True(_files.Database.Rename("Assets/New Animator Controller.controller", "Hero").Succeeded);

        // 2 つ目の仮の名前は、1 つ目と同じになる。
        WriteSample("Assets/New Animator Controller.controller");
        _selection.Select("Assets/New Animator Controller.controller");

        Assert.NotSame(first, model.Document);
        Assert.Equal("New Animator Controller.controller", model.Title);
        Assert.Same(first, _documents.FindAnimatorController(_files.Full("Assets/Hero.controller")));
    }

    [Fact]
    public void MovedFolder_MovesItsControllers()
    {
        _files.MakeFolder("Assets/B");
        WriteSample("Assets/A/Hero.controller");
        WriteSample("Assets/Other.controller");
        var hero = _documents.OpenAnimatorController(_files.Full("Assets/A/Hero.controller"))!;
        var other = _documents.OpenAnimatorController(_files.Full("Assets/Other.controller"))!;
        List<AnimatorControllerDocument> closed = [];
        _documents.AnimatorControllerClosed += closed.Add;
        _selection.Select("Assets/A/Hero.controller");

        Assert.True(_files.Database.Move("Assets/A", "Assets/B").Succeeded);

        Assert.Equal(_files.Full("Assets/B/A/Hero.controller"), hero.Path);
        Assert.Same(hero, _documents.OpenAnimatorController(_files.Full("Assets/B/A/Hero.controller")));
        Assert.Null(_documents.FindAnimatorController(_files.Full("Assets/A/Hero.controller")));
        Assert.Equal("Assets/B/A/Hero.controller", _selection.Path);

        // 大文字と小文字だけの変更でも、同じ文書のまま。
        Assert.True(_files.Database.Rename("Assets/B/A/Hero.controller", "hero").Succeeded);

        Assert.Equal(_files.Full("Assets/B/A/hero.controller"), hero.Path);
        Assert.Same(hero, _documents.OpenAnimatorController(_files.Full("Assets/B/A/hero.controller")));
        Assert.Equal(_files.Full("Assets/Other.controller"), other.Path);
        Assert.Same(other, _documents.FindAnimatorController(_files.Full("Assets/Other.controller")));
        Assert.Empty(closed);
    }
}
