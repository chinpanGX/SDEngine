using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Assets;

//外部で追加・削除・変更したファイルが一覧と .meta に反映され、自分で書いたファイルは無視される。
public sealed class AssetWatcherTests : IDisposable
{
    private readonly AssetProject _project = new();
    private readonly FakeFileChangeSource _source = new();
    private readonly AssetWatcher _watcher;
    private readonly List<AssetFileChange> _changes = [];
    private int _assetsChanged;

    public AssetWatcherTests()
    {
        _project.Database.Refresh();
        _watcher = new AssetWatcher(_project.Database, _source);
        _watcher.FileChanged += _changes.Add;
        _watcher.AssetsChanged += (_, _) => _assetsChanged++;
    }

    public void Dispose()
    {
        _watcher.Dispose();
        _project.Dispose();
    }

    [Fact]
    public void ExternallyAddedAsset_GetsAMetaAndEntersTheTable_AndTheListIsToldToRefresh()
    {
        _project.Write("Assets/Textures/Brick.png");

        _source.Raise(new FileChange(_project.Full("Assets/Textures/Brick.png"), FileChangeKind.Created));

        Assert.True(_project.Database.TryGetGuid("Assets/Textures/Brick.png", out _));
        Assert.True(_project.Exists("Assets/Textures/Brick.png.meta"));
        Assert.Equal([new AssetFileChange("Assets/Textures/Brick.png", FileChangeKind.Created)], _changes);
        Assert.Equal(1, _assetsChanged);
    }

    [Fact]
    public void TheMetaThatTheDatabaseWrote_IsIgnoredWhenItsNotificationArrives()
    {
        _project.Write("Assets/A.png");
        _source.Raise(new FileChange(_project.Full("Assets/A.png"), FileChangeKind.Created));
        _changes.Clear();
        var refreshes = _watcher.RefreshCount;

        _source.Raise(
            new FileChange(_project.Full("Assets/A.png.meta"), FileChangeKind.Created),
            new FileChange(_project.Full("Assets/A.png.meta"), FileChangeKind.Changed));

        Assert.Empty(_changes);
        Assert.Equal(refreshes, _watcher.RefreshCount);
    }

    [Fact]
    public void AFileTheEditorWroteItself_IsIgnored_ButADifferentContentWrittenLaterIsNot()
    {
        _project.Write("Assets/Sky.volumeprofile", "own");
        _watcher.Ledger.Record(_project.Full("Assets/Sky.volumeprofile"));

        _source.Raise(new FileChange(_project.Full("Assets/Sky.volumeprofile"), FileChangeKind.Changed));
        Assert.Empty(_changes);

        _project.Write("Assets/Sky.volumeprofile", "external");
        _source.Raise(new FileChange(_project.Full("Assets/Sky.volumeprofile"), FileChangeKind.Changed));
        Assert.Equal([new AssetFileChange("Assets/Sky.volumeprofile", FileChangeKind.Changed)], _changes);
    }

    [Fact]
    public void ExternallyDeletedAsset_LeavesTheTable()
    {
        _project.Write("Assets/Gone.png");
        _project.Database.Refresh();
        Assert.True(_project.Database.TryGetGuid("Assets/Gone.png", out _));

        File.Delete(_project.Full("Assets/Gone.png"));
        File.Delete(_project.Full("Assets/Gone.png.meta"));
        _source.Raise(
            new FileChange(_project.Full("Assets/Gone.png"), FileChangeKind.Deleted),
            new FileChange(_project.Full("Assets/Gone.png.meta"), FileChangeKind.Deleted));

        Assert.False(_project.Database.TryGetGuid("Assets/Gone.png", out _));
        Assert.Equal(1, _assetsChanged);
    }

    [Fact]
    public void ExternalMoveWithTheMeta_KeepsTheGuid()
    {
        _project.Write("Assets/A.png");
        _project.Database.Refresh();
        var guid = _project.Guid("Assets/A.png");

        _project.MakeFolder("Assets/Moved");
        _project.ExternalMoveWithMeta("Assets/A.png", "Assets/Moved/A.png");
        _source.Raise(
            new FileChange(_project.Full("Assets/A.png"), FileChangeKind.Deleted),
            new FileChange(_project.Full("Assets/A.png.meta"), FileChangeKind.Deleted),
            new FileChange(_project.Full("Assets/Moved/A.png"), FileChangeKind.Created),
            new FileChange(_project.Full("Assets/Moved/A.png.meta"), FileChangeKind.Created));

        Assert.Equal(guid, _project.Guid("Assets/Moved/A.png"));
        Assert.False(_project.Database.TryGetGuid("Assets/A.png", out _));
    }

    [Fact]
    public void AContentChangeOfANonAssetFile_DoesNotRebuildTheTableOrRefreshTheList()
    {
        _project.Write("Assets/Notes.txt");
        var refreshes = _watcher.RefreshCount;

        _source.Raise(new FileChange(_project.Full("Assets/Notes.txt"), FileChangeKind.Changed));

        Assert.Equal(refreshes, _watcher.RefreshCount);
        Assert.Equal(0, _assetsChanged);
        Assert.Single(_changes);
    }

    [Fact]
    public void TemporaryFilesAndFilesOutsideTheProject_AreIgnored()
    {
        _source.Raise(
            new FileChange(_project.Full("Assets/Sky.volumeprofile.tmp"), FileChangeKind.Created),
            new FileChange(Path.Combine(Path.GetTempPath(), "elsewhere.png"), FileChangeKind.Created));

        Assert.Empty(_changes);
    }

    [Fact]
    public void ANewFolder_RefreshesTheList()
    {
        _project.MakeFolder("Assets/NewFolder");

        _source.Raise(new FileChange(_project.Full("Assets/NewFolder"), FileChangeKind.Created));

        Assert.Equal(1, _assetsChanged);
    }

    // エディタがサブフォルダにファイルを作ると、そのフォルダの更新時刻の通知も来る。一覧を読み直すと、始めたばかりの名前の編集が消える。
    [Fact]
    public void ATimestampChangeOfASubfolder_IsIgnored()
    {
        _project.MakeFolder("Assets/Look");
        var refreshes = _watcher.RefreshCount;

        _source.Raise(new FileChange(_project.Full("Assets/Look"), FileChangeKind.Changed));

        Assert.Empty(_changes);
        Assert.Equal(refreshes, _watcher.RefreshCount);
        Assert.Equal(0, _assetsChanged);
    }

    // 監視があふれたときは、根のフォルダの変更として届く。
    [Fact]
    public void AChangeOfTheAssetsFolderItself_RefreshesTheList()
    {
        _source.Raise(new FileChange(_project.Full("Assets"), FileChangeKind.Changed));

        Assert.Equal(1, _assetsChanged);
    }
}
