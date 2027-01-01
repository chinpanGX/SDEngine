using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Playback;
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
    private readonly ProjectViewModel _project;
    private readonly CreateAssetViewModel _create;
    private int _askCount;

    public AnimatorControllerMoveTests()
    {
        _documents = new OpenAssetDocuments(new DirtyAssetTracker(), new FakeRuntimeChannel(connected: true), null, null);
        _watcher = new AssetWatcher(_files.Database, _source);
        _documents.FileWritten += _watcher.Ledger.Record;
        _reloader = new AnimatorControllerReloader(_documents, _files.Database, _watcher, this, _undo, _files.Logs);
        AssetMove.Connect(_files.Database, _documents, _selection);
        _files.Database.Refresh();
        _project = new ProjectViewModel(new PhysicalAssetFileSystem(_files.Root), ProjectViewModel.DefaultRoot, _files.Database, _files.Logs);
        _create = new CreateAssetViewModel(new AssetFactory(_files.Database, SampleScenes.LoadSchema()), _project, _selection);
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

    // Project の Create で作る。作ったものは選ばれ、名前の編集が始まる。
    private void Create()
    {
        Assert.Equal("Assets/New Animator Controller.controller", _create.Execute(AssetKind.AnimatorController)!.Value.Path);
        Assert.Equal("Assets/New Animator Controller.controller", _selection.Path);
    }

    // 編集中の名前を入れて、Enter で決める。
    private void RenameTo(string name)
    {
        _project.RenamingItem!.EditName = name;
        _project.CommitRename();
    }

    [Fact]
    public void RenamedController_KeepsTheEditsAndSavesToTheNewName()
    {
        var model = new AnimatorWindowViewModel(_documents, _undo, _selection, _files.Full, new SelectionService(), null, _ => { },
            new SceneDocument(), null, new AnimatorLiveState(new FakeRuntimeChannel(), new PlaybackViewModel(new FakeRuntimeChannel())));
        Create();
        var document = model.Document!;
        var count = document.Data.States.Count;
        model.AddState();

        RenameTo("Hero");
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
        Assert.Equal(count + 1, AnimatorControllerSerializer.Read(_files.Read("Assets/Hero.controller")).Data.States.Count);
        _undo.Undo();
        Assert.Equal(count, document.Data.States.Count);
    }

    [Fact]
    public void CreatingTwice_ShowsTheSecondController()
    {
        var model = new AnimatorWindowViewModel(_documents, _undo, _selection, _files.Full, new SelectionService(), null, _ => { },
            new SceneDocument(), null, new AnimatorLiveState(new FakeRuntimeChannel(), new PlaybackViewModel(new FakeRuntimeChannel())));
        Create();
        var first = model.Document!;
        RenameTo("Hero");
        Assert.Equal("Assets/Hero.controller", _selection.Path);

        // 2 つ目の仮の名前は、1 つ目と同じになる。
        Create();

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
