using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Assets;

// 書き出すシーンの一覧の読み書き、パスの書き直し、外部の変更の読み直し。
// C++ の BuildSceneListFileTests と同じ見本（Tests/Data/EditorBuildSettings/known.asset）を使う。
public sealed class EditorBuildSettingsTests : IDisposable
{
    private const string ListPath = EditorBuildSettingsSerializer.AssetPath;

    private static readonly EditorBuildSettingsScene[] KnownScenes =
    [
        new(true, "Assets/Scenes/title.scene", AssetGuid.Parse("a1000000000000000000000000000001")),
        new(false, "Assets/Old/Stage1.scene", AssetGuid.Parse("a1000000000000000000000000000002")),
        new(true, "Assets/Scenes/Stage1.scene", AssetGuid.Parse("a1000000000000000000000000000003")),
        new(true, "Assets/Extra/stage1.scene", AssetGuid.Parse("a1000000000000000000000000000004")),
        new(true, "Assets/Scenes/last scene.scene", AssetGuid.Parse("a1000000000000000000000000000005")),
    ];

    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();
    private readonly FakeFileChangeSource _source = new();
    private readonly List<string> _failed = [];

    public EditorBuildSettingsTests()
    {
        _files.Write("Assets/Scenes/A.scene");
        _files.Write("Assets/Scenes/B.scene");
        _files.Database.Refresh();
    }

    public void Dispose()
    {
        if (_files.Exists(ListPath))
        {
            File.SetAttributes(_files.Full(ListPath), FileAttributes.Normal);
        }
        _files.Dispose();
    }

    private static string KnownText() => RepoFile.Read(Path.Combine("Tests", "Data", "EditorBuildSettings", "known.asset"));

    private static string Text(params EditorBuildSettingsScene[] scenes) =>
        EditorBuildSettingsSerializer.Write(new EditorBuildSettingsDocument(null, scenes));

    private EditorBuildSettingsScene Row(string path, bool enabled = true) => new(enabled, path, _files.Guid(path));

    private void WriteList(params EditorBuildSettingsScene[] scenes) => _files.Write(ListPath, Text(scenes));

    private IReadOnlyList<EditorBuildSettingsScene> ReadList() => EditorBuildSettingsSerializer.ReadFile(_files.Full(ListPath)).Scenes;

    private OpenAssetDocuments Documents() => new(new DirtyAssetTracker(), new FakeRuntimeChannel(connected: true), null, _files.Database);

    private void RaiseListChanged() => _source.Raise(new FileChange(_files.Full(ListPath), FileChangeKind.Changed));

    [Fact]
    public void Written_text_matches_the_shared_sample()
    {
        var document = new EditorBuildSettingsDocument(null, KnownScenes);

        // 見本の最後の行は、エディタが知らずに残す鍵。文書からは作れないので、足して比べる。
        Assert.Equal(KnownText(), EditorBuildSettingsSerializer.Write(document) + "  m_configObjects: {}\n");
    }

    [Fact]
    public void Save_and_load_round_trip_is_exact()
    {
        _files.Write(ListPath, KnownText());
        var document = EditorBuildSettingsSerializer.ReadFile(_files.Full(ListPath));
        Assert.Equal(KnownScenes, document.Scenes);

        document.Save();

        Assert.Equal(KnownScenes, ReadList());
        Assert.Equal(KnownText(), _files.Read(ListPath));
    }

    [Fact]
    public void New_asset_is_empty_and_at_the_fixed_place()
    {
        var factory = new AssetFactory(_files.Database, SampleScenes.LoadSchema());

        var created = factory.Create(AssetKind.EditorBuildSettings, "Assets/Profiles");
        Assert.Equal("Assets/Settings/EditorBuildSettings.asset", created.Path);
        Assert.Contains("  m_Scenes: []\n", _files.Read(created.Path), StringComparison.Ordinal);
        Assert.Empty(ReadList());

        WriteList(Row("Assets/Scenes/A.scene"));
        Assert.Equal(created, factory.Create(AssetKind.EditorBuildSettings, "Assets/Profiles"));
        Assert.Equal([Row("Assets/Scenes/A.scene")], ReadList());
    }

    [Theory]
    [InlineData("m_Scenes:\n  - {enabled: 1, path: A, guid: xyz}")]
    [InlineData("m_Scenes:\n  - {enabled: a, path: A, guid: a1000000000000000000000000000001}")]
    [InlineData("m_Scenes: abc")]
    [InlineData("m_Scenes: {}")]
    [InlineData("m_Scenes:\n  - abc")]
    [InlineData("m_Scenes:\n  - {enabled: [1], path: A, guid: a1000000000000000000000000000001}")]
    [InlineData("m_Scenes:\n  - {enabled: 1, path: {a: 1}, guid: a1000000000000000000000000000001}")]
    [InlineData("m_Scenes:\n  - {enabled: 1, path: A, guid: [a]}")]
    public void Broken_files_are_rejected(string scenes)
    {
        _files.Write(ListPath, $"%YAML 1.1\n--- !u!1045 &1\nEditorBuildSettings:\n  {scenes}\n");

        Assert.Throws<EditorBuildSettingsException>(() => EditorBuildSettingsSerializer.TryReadFile(_files.Full(ListPath)));
        Assert.Null(Documents().OpenEditorBuildSettings(_files.Full(ListPath)));
    }

    [Fact]
    public void Broken_files_are_rejected_but_other_kinds_are_null()
    {
        _files.Write(ListPath, "%YAML 1.1\n--- !u!13 &1\nInputManager:\n  m_Axes: []\n");

        Assert.Null(EditorBuildSettingsSerializer.TryReadFile(_files.Full(ListPath)));
    }

    [Theory]
    [InlineData("")]
    [InlineData("  m_Scenes: \n")]
    [InlineData("  m_Scenes: []\n")]
    public void A_missing_list_has_no_rows(string scenes)
    {
        Assert.Empty(EditorBuildSettingsSerializer.Read($"%YAML 1.1\n--- !u!1045 &1\nEditorBuildSettings:\n  serializedVersion: 2\n{scenes}").Scenes);
    }

    [Fact]
    public void Renaming_a_scene_rewrites_the_path_and_keeps_the_guid()
    {
        var first = Row("Assets/Scenes/A.scene");
        var second = Row("Assets/Scenes/B.scene", enabled: false);
        WriteList(first, second);
        using var watcher = new AssetWatcher(_files.Database, _source);
        EditorBuildSettingsPaths.Attach(_files.Database, watcher.Ledger, _failed.Add);
        var project = new ProjectViewModel(new PhysicalAssetFileSystem(_files.Root), ProjectViewModel.DefaultRoot, _files.Database, _files.Logs);
        project.NavigateCommand.Execute("Assets/Scenes");

        var item = project.Items.Single(row => row.RelativePath == "Assets/Scenes/B.scene");
        project.BeginRename(item);
        item.EditName = "Boss";
        project.CommitRename();

        Assert.Equal([first, second with { Path = "Assets/Scenes/Boss.scene" }], ReadList());
        Assert.True(watcher.Ledger.IsOwnWrite(_files.Full(ListPath)));
        Assert.Empty(_failed);
    }

    // 置き換えの保存を、本物の監視が知らせる並びで送る（一時ファイルを書き、一覧を消して作り直す）。
    private void RaiseListReplaced()
    {
        var list = _files.Full(ListPath);
        var temporary = list + ".tmp";
        _source.Raise(
            new FileChange(temporary, FileChangeKind.Created),
            new FileChange(temporary, FileChangeKind.Changed),
            new FileChange(temporary, FileChangeKind.Deleted),
            new FileChange(list, FileChangeKind.Deleted),
            new FileChange(list, FileChangeKind.Created));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void Rewritten_list_does_not_reload_the_project(bool replaced)
    {
        WriteList(Row("Assets/Scenes/A.scene"));
        using var watcher = new AssetWatcher(_files.Database, _source);
        var assetsChanged = 0;
        watcher.AssetsChanged += (_, _) => assetsChanged++;
        EditorBuildSettingsPaths.Attach(_files.Database, watcher.Ledger, _failed.Add);

        Assert.True(_files.Database.Rename("Assets/Scenes/A.scene", "Boss").Succeeded);
        if (replaced)
        {
            RaiseListReplaced();
        }
        else
        {
            _source.Raise(new FileChange(_files.Full(ListPath), FileChangeKind.Created), new FileChange(_files.Full(ListPath), FileChangeKind.Changed));
        }

        Assert.Equal("Assets/Scenes/Boss.scene", Assert.Single(ReadList()).Path);
        Assert.Equal(0, assetsChanged);
        Assert.Equal(0, watcher.RefreshCount);
    }

    [Fact]
    public void Rewritten_list_does_not_ask_about_unsaved_edits()
    {
        using var rig = new ReloadRig(this, ReloadChoice.LoadFromFile);
        _undo.Execute(EditorBuildSettingsCommands.SetEnabled(rig.Document, 0, false));
        EditorBuildSettingsPaths.Attach(_files.Database, rig.Ledger, _failed.Add);

        Assert.True(_files.Database.Rename("Assets/Scenes/A.scene", "Boss").Succeeded);
        RaiseListReplaced();

        Assert.Equal(0, rig.AskCount);
        Assert.Equal("Assets/Scenes/Boss.scene", Assert.Single(ReadList()).Path);
        Assert.False(rig.Document.Scenes[0].Enabled);
        Assert.True(rig.Document.IsDirty);
    }

    [Fact]
    public void Rename_keeps_unsaved_edits_unsaved()
    {
        WriteList(Row("Assets/Scenes/A.scene"), Row("Assets/Scenes/B.scene"));
        var document = Documents().OpenEditorBuildSettings(_files.Full(ListPath))!;
        _undo.Execute(EditorBuildSettingsCommands.SetEnabled(document, 0, false));
        EditorBuildSettingsPaths.Attach(_files.Database, new OwnWriteLedger(), _failed.Add);

        Assert.True(_files.Database.Rename("Assets/Scenes/B.scene", "Boss").Succeeded);

        Assert.Equal([Row("Assets/Scenes/A.scene"), Row("Assets/Scenes/Boss.scene")], ReadList());
        Assert.False(document.Scenes[0].Enabled);
        Assert.True(document.IsDirty);
        _undo.Undo();
        Assert.True(document.Scenes[0].Enabled);
        Assert.False(document.IsDirty);
    }

    [Fact]
    public void Undo_after_a_rename_keeps_the_new_path()
    {
        WriteList(Row("Assets/Scenes/A.scene"));
        var document = Documents().OpenEditorBuildSettings(_files.Full(ListPath))!;
        _undo.Execute(EditorBuildSettingsCommands.SetEnabled(document, 0, false));
        Assert.True(_files.Database.Rename("Assets/Scenes/A.scene", "Boss").Succeeded);

        _undo.Undo();

        Assert.Equal([Row("Assets/Scenes/Boss.scene")], document.Scenes);
        Assert.False(document.IsDirty);
    }

    [Fact]
    public void Unchanged_paths_are_not_written()
    {
        var guid = _files.Guid("Assets/Scenes/A.scene");
        var text = $"%YAML 1.1\n--- !u!1045 &1\nEditorBuildSettings:\n  m_Scenes:\n  - enabled: 1\n    path: \"Assets/Scenes/A.scene\"\n    guid: {guid}\n";
        _files.Write(ListPath, text);

        Assert.False(EditorBuildSettingsPaths.Update(_files.Database, _failed.Add));

        Assert.Empty(_failed);
        Assert.Equal(text, _files.Read(ListPath));
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void Failed_rewrite_is_reported(bool broken)
    {
        var stale = Row("Assets/Scenes/A.scene") with { Path = "Assets/Old/A.scene" };
        _files.Write(ListPath, broken ? "[broken" : Text(stale));
        File.SetAttributes(_files.Full(ListPath), broken ? FileAttributes.Normal : FileAttributes.ReadOnly);
        var before = _files.Read(ListPath);
        EditorBuildSettingsPaths.Attach(_files.Database, new OwnWriteLedger(), _failed.Add);

        Assert.True(_files.Database.Rename("Assets/Scenes/A.scene", "Boss").Succeeded);

        Assert.Equal(2, _failed.Count);
        Assert.All(_failed, message => Assert.Contains(ListPath, message, StringComparison.Ordinal));
        Assert.Equal(before, _files.Read(ListPath));
    }

    [Fact]
    public void Failed_rewrite_is_reported_only_when_the_list_exists()
    {
        EditorBuildSettingsPaths.Attach(_files.Database, new OwnWriteLedger(), _failed.Add);

        Assert.True(_files.Database.Rename("Assets/Scenes/A.scene", "Boss").Succeeded);

        Assert.Empty(_failed);
        Assert.False(_files.Exists(ListPath));
    }

    [Fact]
    public void Moving_a_folder_rewrites_the_path()
    {
        WriteList(Row("Assets/Scenes/A.scene"), Row("Assets/Scenes/B.scene"));
        _files.MakeFolder("Assets/Game");
        EditorBuildSettingsPaths.Attach(_files.Database, new OwnWriteLedger(), _failed.Add);

        Assert.True(_files.Database.Move("Assets/Scenes", "Assets/Game").Succeeded);

        Assert.Equal(["Assets/Game/Scenes/A.scene", "Assets/Game/Scenes/B.scene"], ReadList().Select(scene => scene.Path));
    }

    [Fact]
    public void External_change_is_loaded_and_undone_once()
    {
        using var rig = new ReloadRig(this, ReloadChoice.LoadFromFile);

        WriteList(Row("Assets/Scenes/A.scene"), Row("Assets/Scenes/B.scene"));
        RaiseListChanged();

        Assert.Equal(0, rig.AskCount);
        Assert.Equal([Row("Assets/Scenes/A.scene"), Row("Assets/Scenes/B.scene")], rig.Document.Scenes);
        Assert.False(rig.Document.IsDirty);
        _undo.Undo();
        Assert.Equal([Row("Assets/Scenes/A.scene")], rig.Document.Scenes);
        Assert.False(_undo.CanUndo);
    }

    [Theory]
    [InlineData(ReloadChoice.LoadFromFile)]
    [InlineData(ReloadChoice.KeepMine)]
    public void External_change_with_unsaved_edits_asks(ReloadChoice choice)
    {
        using var rig = new ReloadRig(this, choice);
        _undo.Execute(EditorBuildSettingsCommands.SetEnabled(rig.Document, 0, false));

        WriteList(Row("Assets/Scenes/A.scene"), Row("Assets/Scenes/B.scene"));
        RaiseListChanged();
        RaiseListChanged();

        Assert.Equal(1, rig.AskCount);
        var expected = choice == ReloadChoice.LoadFromFile
            ? new[] { Row("Assets/Scenes/A.scene"), Row("Assets/Scenes/B.scene") }
            : [Row("Assets/Scenes/A.scene", enabled: false)];
        Assert.Equal(expected, rig.Document.Scenes);
        Assert.Equal(choice == ReloadChoice.KeepMine, rig.Document.IsDirty);
    }

    [Fact]
    public void Broken_external_change_keeps_the_document()
    {
        using var rig = new ReloadRig(this, ReloadChoice.LoadFromFile);

        _files.Write(ListPath, "[broken");
        RaiseListChanged();

        Assert.Equal([Row("Assets/Scenes/A.scene")], rig.Document.Scenes);
        Assert.Contains(ListPath, Assert.Single(_files.Warnings).Message, StringComparison.Ordinal);
    }

    // A だけの一覧を開き、外部の変更の読み直しにつないだもの。
    private sealed class ReloadRig : IReloadConflictPrompt, IDisposable
    {
        private readonly ReloadChoice _choice;
        private readonly AssetWatcher _watcher;
        private readonly EditorBuildSettingsReloader _reloader;

        public ReloadRig(EditorBuildSettingsTests test, ReloadChoice choice)
        {
            _choice = choice;
            test.WriteList(test.Row("Assets/Scenes/A.scene"));
            var documents = test.Documents();
            Document = documents.OpenEditorBuildSettings(test._files.Full(ListPath))!;
            _watcher = new AssetWatcher(test._files.Database, test._source);
            _reloader = new EditorBuildSettingsReloader(documents, test._files.Database, _watcher, this, test._undo, test._files.Logs);
        }

        public EditorBuildSettingsDocument Document { get; }

        public OwnWriteLedger Ledger => _watcher.Ledger;

        public int AskCount { get; private set; }

        public ReloadChoice Ask(string name, string path)
        {
            AskCount++;
            return _choice;
        }

        public void Dispose()
        {
            _reloader.Dispose();
            _watcher.Dispose();
        }
    }
}
