using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.SceneFiles;

// FR-EDT-09: 保存の操作、名前の無いシーンの保存、終了時の確認（Save、Don't Save、Cancel）、タイトルの *、File メニューの操作
public sealed class SaveServiceTests : IDisposable
{
    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sdengine-save-" + System.Guid.NewGuid().ToString("N"));
    private readonly Core.Schema.SchemaDocument _schema = SampleScenes.LoadSchema();

    public SaveServiceTests()
    {
        Directory.CreateDirectory(_folder);
    }

    public void Dispose()
    {
        Directory.Delete(_folder, recursive: true);
    }

    private sealed class FakeDialogs : ISceneFileDialogs, IUnsavedChangesPrompt
    {
        public string? SavePath { get; set; }

        public string? OpenPath { get; set; }

        public UnsavedChoice Choice { get; set; } = UnsavedChoice.Cancel;

        public List<string?> SaveRequests { get; } = [];

        public int OpenRequests { get; private set; }

        public List<(string? Scene, string[] Assets)> Confirmations { get; } = [];

        public string? AskSavePath(string? currentPath)
        {
            SaveRequests.Add(currentPath);
            return SavePath;
        }

        public string? AskOpenPath()
        {
            OpenRequests++;
            return OpenPath;
        }

        public UnsavedChoice Ask(string? sceneName, IReadOnlyList<string> unsavedAssetNames)
        {
            Confirmations.Add((sceneName, [.. unsavedAssetNames]));
            return Choice;
        }
    }

    private sealed class FakeAsset(string name, bool failOnSave = false) : ISavableAsset
    {
        private bool _dirty = true;

        public string Name => name;

        public bool IsDirty => _dirty;

        public int SaveCount { get; private set; }

        public event EventHandler? DirtyChanged;

        public void Save()
        {
            if (failOnSave)
            {
                throw new IOException("disk full");
            }
            SaveCount++;
            _dirty = false;
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }

        public void MakeDirty()
        {
            _dirty = true;
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
    }

    private sealed class Fixture
    {
        public Fixture(SaveServiceTests owner)
        {
            Scene = SampleScenes.ThreeLevelHierarchy(owner._schema);
            Serializer = new SceneSerializer(owner._schema);
            Assets = new DirtyAssetTracker();
            Dialogs = new FakeDialogs();
            Save = new SaveService(Scene, Serializer, Assets, Dialogs);
            Guard = new UnsavedChangesGuard(Scene, Assets, Dialogs, Save);
        }

        public SceneDocument Scene { get; }

        public SceneSerializer Serializer { get; }

        public DirtyAssetTracker Assets { get; }

        public FakeDialogs Dialogs { get; }

        public SaveService Save { get; }

        public UnsavedChangesGuard Guard { get; }

        public List<string> Failures { get; } = [];
    }

    // ---- 保存 ----

    [Fact]
    public void Save_OfAnUnnamedScene_AsksWhereToSave_AndWritesTheSceneAndEveryUnsavedAsset()
    {
        var f = new Fixture(this);
        var profile = new FakeAsset("Sky.volumeprofile");
        var material = new FakeAsset("Wall.mat");
        f.Assets.Register(profile);
        f.Assets.Register(material);
        var path = Path.Combine(_folder, "Level.scene");
        f.Dialogs.SavePath = path;
        Assert.Null(f.Scene.FilePath);
        Assert.True(f.Scene.IsDirty);

        var saved = f.Save.Save();

        Assert.True(saved);
        Assert.Equal([null], f.Dialogs.SaveRequests);
        Assert.True(File.Exists(path));
        Assert.Equal(path, f.Scene.FilePath);
        Assert.False(f.Scene.IsDirty);
        Assert.Equal(1, profile.SaveCount);
        Assert.Equal(1, material.SaveCount);
        Assert.False(f.Assets.HasDirty);
    }

    [Fact]
    public void Save_OfANamedScene_DoesNotAsk_AndOverwritesTheFile()
    {
        var f = new Fixture(this);
        var path = Path.Combine(_folder, "Named.scene");
        f.Dialogs.SavePath = path;
        Assert.True(f.Save.Save());
        File.WriteAllText(path, "stale");
        f.Scene.SetFilePath(path);
        f.Scene.SetFields(f.Scene.Roots[0], "Transform", [("localPosition", System.Text.Json.Nodes.JsonNode.Parse("[9,9,9]"))]);

        Assert.True(f.Save.Save());

        Assert.Single(f.Dialogs.SaveRequests);
        Assert.Equal(f.Serializer.Serialize(f.Scene), File.ReadAllText(path));
        Assert.False(f.Scene.IsDirty);
    }

    [Fact]
    public void Save_CancelledInTheDialog_WritesNothing_AndKeepsTheSceneUnsaved()
    {
        var f = new Fixture(this);
        var asset = new FakeAsset("Sky.volumeprofile");
        f.Assets.Register(asset);
        f.Dialogs.SavePath = null;

        Assert.False(f.Save.Save());

        Assert.Empty(Directory.GetFiles(_folder));
        Assert.True(f.Scene.IsDirty);
        Assert.Null(f.Scene.FilePath);
        Assert.Equal(0, asset.SaveCount);
    }

    [Fact]
    public void SaveAs_AsksEvenForANamedScene_AndSwitchesTheFilePath()
    {
        var f = new Fixture(this);
        var first = Path.Combine(_folder, "A.scene");
        var second = Path.Combine(_folder, "B.scene");
        f.Dialogs.SavePath = first;
        f.Save.Save();
        f.Dialogs.SavePath = second;

        Assert.True(f.Save.SaveAs());

        Assert.Equal([null, first], f.Dialogs.SaveRequests);
        Assert.Equal(second, f.Scene.FilePath);
        Assert.True(File.Exists(first));
        Assert.True(File.Exists(second));
    }

    [Fact]
    public void Save_AddsTheSceneExtension_WhenTheNameHasNone()
    {
        var f = new Fixture(this);
        f.Dialogs.SavePath = Path.Combine(_folder, "NoExtension");

        Assert.True(f.Save.Save());

        Assert.Equal(Path.Combine(_folder, "NoExtension.scene"), f.Scene.FilePath);
        Assert.True(File.Exists(Path.Combine(_folder, "NoExtension.scene")));
    }

    [Fact]
    public void Save_WhenAnAssetFails_StillWritesTheRest_ReportsIt_AndReturnsFalse()
    {
        var f = new Fixture(this);
        var good = new FakeAsset("Good.mat");
        var bad = new FakeAsset("Bad.volumeprofile", failOnSave: true);
        f.Assets.Register(bad);
        f.Assets.Register(good);
        f.Dialogs.SavePath = Path.Combine(_folder, "S.scene");
        f.Save.Failed += f.Failures.Add;

        Assert.False(f.Save.Save());

        Assert.True(File.Exists(Path.Combine(_folder, "S.scene")));
        Assert.Equal(1, good.SaveCount);
        Assert.Contains(f.Failures, message => message.Contains("Bad.volumeprofile"));
        Assert.True(bad.IsDirty);
    }

    [Fact]
    public void Save_WhenTheSceneCannotBeWritten_ReportsIt_AndKeepsItUnsaved()
    {
        var f = new Fixture(this);
        // フォルダと同じ名前のファイルは書けない。
        var blocked = Path.Combine(_folder, "Blocked.scene");
        Directory.CreateDirectory(blocked);
        f.Dialogs.SavePath = blocked;
        f.Save.Failed += f.Failures.Add;

        Assert.False(f.Save.Save());

        Assert.Single(f.Failures);
        Assert.True(f.Scene.IsDirty);
        Assert.Null(f.Scene.FilePath);
    }

    [Fact]
    public void Save_RaisesFileWritten_WithTheFullPath_ForTheWatcherLedger()
    {
        var f = new Fixture(this);
        var written = new List<string>();
        f.Save.FileWritten += written.Add;
        f.Dialogs.SavePath = Path.Combine(_folder, "W.scene");

        f.Save.Save();

        Assert.Equal([Path.Combine(_folder, "W.scene")], written);
    }

    // ---- 終了時の確認 ----

    [Fact]
    public void Guard_WithNothingUnsaved_DoesNotAsk()
    {
        var f = new Fixture(this);
        f.Scene.MarkSaved();

        Assert.False(f.Guard.HasUnsavedChanges);
        Assert.True(f.Guard.ConfirmCanDiscard());
        Assert.Empty(f.Dialogs.Confirmations);
    }

    [Fact]
    public void Guard_WithOnlyAnUnsavedAsset_StillAsks_AndListsTheAsset()
    {
        var f = new Fixture(this);
        f.Scene.MarkSaved();
        f.Assets.Register(new FakeAsset("Sky.volumeprofile"));
        f.Dialogs.Choice = UnsavedChoice.DontSave;

        Assert.True(f.Guard.ConfirmCanDiscard());

        var (scene, assets) = Assert.Single(f.Dialogs.Confirmations);
        Assert.Null(scene);
        Assert.Equal(["Sky.volumeprofile"], assets);
    }

    [Fact]
    public void Guard_Save_WritesTheSceneAndTheAssets_ThenAllowsToContinue()
    {
        var f = new Fixture(this);
        var asset = new FakeAsset("Sky.volumeprofile");
        f.Assets.Register(asset);
        f.Dialogs.Choice = UnsavedChoice.Save;
        f.Dialogs.SavePath = Path.Combine(_folder, "Exit.scene");

        Assert.True(f.Guard.ConfirmCanDiscard());

        Assert.True(File.Exists(Path.Combine(_folder, "Exit.scene")));
        Assert.Equal(1, asset.SaveCount);
        Assert.Equal("Untitled", f.Dialogs.Confirmations.Single().Scene);
    }

    [Fact]
    public void Guard_Save_ThatIsCancelledInTheSaveDialog_DoesNotAllowToContinue()
    {
        var f = new Fixture(this);
        f.Dialogs.Choice = UnsavedChoice.Save;
        f.Dialogs.SavePath = null;

        Assert.False(f.Guard.ConfirmCanDiscard());
    }

    [Fact]
    public void Guard_DontSave_AllowsToContinue_WithoutWriting()
    {
        var f = new Fixture(this);
        f.Dialogs.Choice = UnsavedChoice.DontSave;

        Assert.True(f.Guard.ConfirmCanDiscard());

        Assert.Empty(Directory.GetFiles(_folder));
    }

    [Fact]
    public void Guard_Cancel_DoesNotAllowToContinue()
    {
        var f = new Fixture(this);
        f.Dialogs.Choice = UnsavedChoice.Cancel;

        Assert.False(f.Guard.ConfirmCanDiscard());
    }

    [Fact]
    public void ThePromptOffersExactlyThreeChoices()
    {
        Assert.Equal(["Save", "DontSave", "Cancel"], Enum.GetNames<UnsavedChoice>());
    }

    // ---- タイトルの * ----

    [Fact]
    public void Title_ShowsTheSceneNameAndAStarWhileThereAreUnsavedChanges()
    {
        var scene = new SceneDocument();
        var assets = new DirtyAssetTracker();
        var title = new WindowTitleViewModel(scene, assets);
        var changes = new List<string?>();
        title.PropertyChanged += (_, e) => changes.Add(e.PropertyName);

        Assert.Equal("Untitled - SDEngine Editor", title.Title);

        scene.CreateEntity(SampleScenes.RootId, null, 0, [SceneFileFixtures.Info(_schema, "A")]);
        Assert.Equal("Untitled* - SDEngine Editor", title.Title);

        scene.SetFilePath(Path.Combine(_folder, "Level.scene"));
        scene.MarkSaved();
        Assert.Equal("Level - SDEngine Editor", title.Title);

        var asset = new FakeAsset("Sky.volumeprofile");
        assets.Register(asset);
        Assert.Equal("Level* - SDEngine Editor", title.Title);
        asset.Save();
        Assert.Equal("Level - SDEngine Editor", title.Title);
        Assert.Contains(nameof(WindowTitleViewModel.Title), changes);
    }

    // ---- File メニューの操作 ----

    private sealed class MenuFixture
    {
        public MenuFixture(SaveServiceTests owner)
        {
            Base = new Fixture(owner);
            Undo = new UndoStack();
            Selection = new SelectionService();
            Commands = new SceneFileCommands(Base.Scene, Base.Serializer, Base.Save, Base.Guard, Base.Dialogs, Undo, Selection);
        }

        public Fixture Base { get; }

        public UndoStack Undo { get; }

        public SelectionService Selection { get; }

        public SceneFileCommands Commands { get; }
    }

    [Fact]
    public void NewScene_ReplacesTheSceneWithAnEmptyUnnamedSavedOne_AndClearsSelectionAndUndo()
    {
        var m = new MenuFixture(this);
        m.Base.Dialogs.Choice = UnsavedChoice.DontSave;
        m.Selection.Set([SampleScenes.RootId], SampleScenes.RootId);
        m.Undo.Execute(new Undo.RecordingCommand([], "edit"));
        var replaced = 0;
        m.Commands.SceneReplaced += (_, _) => replaced++;

        m.Commands.NewSceneCommand.Execute(null);

        Assert.Equal(0, m.Base.Scene.EntityCount);
        Assert.Null(m.Base.Scene.FilePath);
        Assert.False(m.Base.Scene.IsDirty);
        Assert.Empty(m.Selection.Selected);
        Assert.False(m.Undo.CanUndo);
        Assert.Equal(1, replaced);
    }

    [Fact]
    public void NewScene_CancelledInTheConfirmation_ChangesNothing()
    {
        var m = new MenuFixture(this);
        m.Base.Dialogs.Choice = UnsavedChoice.Cancel;

        m.Commands.NewSceneCommand.Execute(null);

        Assert.Equal(3, m.Base.Scene.EntityCount);
        Assert.True(m.Base.Scene.IsDirty);
    }

    [Fact]
    public void OpenScene_LoadsTheChosenFile_AndTheTitleBecomesItsName()
    {
        var m = new MenuFixture(this);
        var path = Path.Combine(_folder, "Opened.scene");
        m.Base.Serializer.Save(SampleScenes.ThreeLevelHierarchy(_schema), path);
        m.Base.Scene.MarkSaved();
        m.Base.Dialogs.OpenPath = path;
        var replaced = 0;
        m.Commands.SceneReplaced += (_, _) => replaced++;

        m.Commands.OpenSceneCommand.Execute(null);

        Assert.Equal(1, m.Base.Dialogs.OpenRequests);
        Assert.Equal(path, m.Base.Scene.FilePath);
        Assert.Equal("Opened", m.Base.Scene.DisplayName);
        Assert.False(m.Base.Scene.IsDirty);
        Assert.Equal(1, replaced);
    }

    [Fact]
    public void OpenScene_WithUnsavedChanges_AsksFirst_AndCancelDoesNotEvenShowTheFileDialog()
    {
        var m = new MenuFixture(this);
        m.Base.Dialogs.Choice = UnsavedChoice.Cancel;

        m.Commands.OpenSceneCommand.Execute(null);

        Assert.Single(m.Base.Dialogs.Confirmations);
        Assert.Equal(0, m.Base.Dialogs.OpenRequests);
    }

    [Fact]
    public void OpenScene_OfABrokenFile_ReportsIt_AndKeepsTheOpenScene()
    {
        var m = new MenuFixture(this);
        m.Base.Scene.MarkSaved();
        var path = Path.Combine(_folder, "Broken.scene");
        File.WriteAllText(path, "not a scene\n");
        m.Base.Dialogs.OpenPath = path;
        var failures = new List<string>();
        m.Commands.Failed += failures.Add;

        m.Commands.OpenSceneCommand.Execute(null);

        Assert.Single(failures);
        Assert.Contains("Broken.scene", failures[0]);
        Assert.Equal(3, m.Base.Scene.EntityCount);
    }

    [Fact]
    public void SaveAndSaveAsCommands_CallTheSaveService()
    {
        var m = new MenuFixture(this);
        m.Base.Dialogs.SavePath = Path.Combine(_folder, "C.scene");

        m.Commands.SaveCommand.Execute(null);
        m.Commands.SaveAsCommand.Execute(null);

        Assert.Equal([null, Path.Combine(_folder, "C.scene")], m.Base.Dialogs.SaveRequests);
    }

    [Fact]
    public void ConfirmExit_UsesTheSameConfirmationAsTheGuard()
    {
        var m = new MenuFixture(this);
        m.Base.Dialogs.Choice = UnsavedChoice.Cancel;
        Assert.False(m.Commands.ConfirmExit());

        m.Base.Dialogs.Choice = UnsavedChoice.DontSave;
        Assert.True(m.Commands.ConfirmExit());
    }
}
