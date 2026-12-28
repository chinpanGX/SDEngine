using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.SceneFiles;

// 保存の入口（Save、Save As、終了時の保存確認）は、入力中の値を確定してから、未保存かを調べて書く
public sealed class SaveCommitsPendingInputTests : IDisposable
{
    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sdengine-commit-" + System.Guid.NewGuid().ToString("N"));
    private readonly SceneDocument _scene;
    private readonly Dialogs _dialogs = new();
    private readonly SceneFileCommands _commands;
    private readonly List<string> _order = [];

    public SaveCommitsPendingInputTests()
    {
        Directory.CreateDirectory(_folder);
        var schema = SampleScenes.LoadSchema();
        _scene = SampleScenes.ThreeLevelHierarchy(schema);
        _scene.SetFilePath(Path.Combine(_folder, "Level.scene"));
        _scene.MarkSaved();
        var serializer = new SceneSerializer(schema);
        var assets = new DirtyAssetTracker();
        var save = new SaveService(_scene, serializer, assets, _dialogs);
        save.FileWritten += path => _order.Add($"write {Path.GetFileName(path)} dirty={_scene.IsDirty}");
        // 確定は、入力欄の値をシーンに入れる。ここでは、シーンを変えることで代える。
        var committer = new FakeCommitter(() =>
        {
            _order.Add("commit");
            _scene.DestroyEntity(SampleScenes.RootId);
        });
        _commands = new SceneFileCommands(
            _scene, serializer, save, new UnsavedChangesGuard(_scene, assets, _dialogs, save), _dialogs, committer: committer);
    }

    public void Dispose()
    {
        Directory.Delete(_folder, recursive: true);
    }

    private sealed class Dialogs : ISceneFileDialogs, IUnsavedChangesPrompt
    {
        public string? SavePath { get; set; }

        public int Confirmations { get; private set; }

        public string? AskSavePath(string? currentPath) => SavePath;

        public string? AskOpenPath() => null;

        public UnsavedChoice Ask(string? sceneName, IReadOnlyList<string> unsavedAssetNames)
        {
            Confirmations++;
            return UnsavedChoice.Save;
        }
    }

    [Fact]
    public void Save_CommitsThePendingInput_BeforeWriting()
    {
        _commands.SaveCommand.Execute(null);

        Assert.Equal(["commit", "write Level.scene dirty=False"], _order);
        Assert.False(_scene.IsDirty);
    }

    [Fact]
    public void SaveAs_CommitsThePendingInput_BeforeWriting()
    {
        _dialogs.SavePath = Path.Combine(_folder, "Copy.scene");

        _commands.SaveAsCommand.Execute(null);

        Assert.Equal(["commit", "write Copy.scene dirty=False"], _order);
    }

    [Fact]
    public void ConfirmExit_CommitsThePendingInput_BeforeCheckingForUnsavedChanges()
    {
        Assert.True(_commands.ConfirmExit());

        // 確定で初めて未保存になるので、確定が先でないと、聞かずに終わって入力が消える。
        Assert.Equal(1, _dialogs.Confirmations);
        Assert.Equal(["commit", "write Level.scene dirty=False"], _order);
    }

    [Fact]
    public void NewScene_CommitsThePendingInput_BeforeCheckingForUnsavedChanges()
    {
        Assert.True(_commands.NewScene());

        Assert.Equal(1, _dialogs.Confirmations);
        Assert.Equal(["commit", "write Level.scene dirty=False"], _order);
    }

    [Fact]
    public void OpenScene_CommitsThePendingInput_BeforeCheckingForUnsavedChanges()
    {
        // 開くファイルは選ばない。確認と保存までを見る。
        Assert.False(_commands.OpenScene());

        Assert.Equal(1, _dialogs.Confirmations);
        Assert.Equal(["commit", "write Level.scene dirty=False"], _order);
    }
}
