using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using System.Windows.Input;
using Xunit;

namespace SDEngine.Editor.Tests;

// Volume Profile の保存と読み込み: 保存のコマンドで、未保存の Profile をすべて書く。File メニューの Save につなぐ
public sealed class DirtyAssetTrackerTests : IDisposable
{
    private readonly SchemaDocument _schema = VolumeSamples.LoadSchema();
    private readonly VolumeTempFolder _folder = new();
    private readonly UndoStack _undo = new();
    private readonly DirtyAssetTracker _tracker = new();

    public void Dispose()
    {
        _folder.Dispose();
    }

    private VolumeProfileDocument NewProfile(string name)
    {
        var document = new VolumeProfileDocument(_schema, _folder.File(name + ".volumeprofile"));
        _tracker.Register(document);
        return document;
    }

    private void Edit(VolumeProfileDocument document)
    {
        _undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));
    }

    [Fact]
    public void NothingIsDirtyAtFirstAndTheSaveCommandIsDisabled()
    {
        _ = NewProfile("a");

        Assert.False(_tracker.HasDirty);
        Assert.Empty(_tracker.DirtyAssets);
        Assert.False(_tracker.SaveAllCommand.CanExecute(null));
    }

    [Fact]
    public void EditedAssetsAreListedAndEnableTheSaveCommand()
    {
        var a = NewProfile("a");
        var b = NewProfile("b");
        var changes = 0;
        var canExecuteChanges = 0;
        _tracker.Changed += (_, _) => changes++;
        _tracker.SaveAllCommand.CanExecuteChanged += (_, _) => canExecuteChanges++;

        Edit(b);

        Assert.True(_tracker.HasDirty);
        Assert.Same(b, Assert.Single(_tracker.DirtyAssets));
        Assert.True(_tracker.SaveAllCommand.CanExecute(null));
        Assert.Equal(1, changes);
        Assert.Equal(1, canExecuteChanges);
        Assert.False(a.IsDirty);
    }

    [Fact]
    public void SaveWritesEveryUnsavedAssetAndNothingElse()
    {
        var a = NewProfile("a");
        var b = NewProfile("b");
        var c = NewProfile("c");
        Edit(a);
        Edit(c);

        _tracker.SaveAllCommand.Execute(null);

        Assert.True(File.Exists(a.Path));
        Assert.False(File.Exists(b.Path));
        Assert.True(File.Exists(c.Path));
        Assert.False(_tracker.HasDirty);
        Assert.False(_tracker.SaveAllCommand.CanExecute(null));
        Assert.Equal("a", a.DisplayName);
    }

    [Fact]
    public void AFailingAssetDoesNotStopTheOthersAndStaysUnsaved()
    {
        var good = NewProfile("good");
        // ファイルがあるところをフォルダにしようとして、書けないパス
        var blocker = _folder.File("blocker");
        File.WriteAllText(blocker, "file");
        var bad = new VolumeProfileDocument(_schema, Path.Combine(blocker, "bad.volumeprofile"));
        _tracker.Register(bad);
        Edit(bad);
        Edit(good);

        var exception = Assert.ThrowsAny<AggregateException>(() => _tracker.SaveAll());

        Assert.Single(exception.InnerExceptions);
        Assert.True(File.Exists(good.Path));
        Assert.False(good.IsDirty);
        Assert.True(bad.IsDirty);
        Assert.Same(bad, Assert.Single(_tracker.DirtyAssets));
    }

    [Fact]
    public void UnregisteredAssetsAreNoLongerTracked()
    {
        var a = NewProfile("a");
        _tracker.Unregister(a);

        Edit(a);

        Assert.False(_tracker.HasDirty);
        _tracker.SaveAll();
        Assert.False(File.Exists(a.Path));
    }

    [Fact]
    public void RegisteringTwiceTracksOnce()
    {
        var a = NewProfile("a");
        _tracker.Register(a);

        Edit(a);

        Assert.Single(_tracker.DirtyAssets);
    }

    [Fact]
    public void AnAssetAlreadyUnsavedWhenRegisteredIsListed()
    {
        var a = new VolumeProfileDocument(_schema, _folder.File("a.volumeprofile"));
        Edit(a);

        _tracker.Register(a);

        Assert.Same(a, Assert.Single(_tracker.DirtyAssets));
    }

    [Fact]
    public void TheSaveCommandIsWhatTheFileMenuSaveRuns()
    {
        var a = NewProfile("a");
        Edit(a);
        var commands = new SaveFromTracker(_tracker);

        var save = MainMenuViewModel.Create(commands, FakeShellCommands.SamplePanels).Leaves().Single(leaf => leaf.Header == "Save");

        Assert.Same(_tracker.SaveAllCommand, save.Command);
        Assert.Equal("Ctrl+S", save.InputGestureText);
        Assert.True(save.Command!.CanExecute(null));
        save.Command.Execute(null);
        Assert.True(File.Exists(a.Path));
    }

    private sealed class SaveFromTracker(DirtyAssetTracker tracker) : UnavailableShellCommands
    {
        public override ICommand Save { get; } = tracker.SaveAllCommand;
    }
}
