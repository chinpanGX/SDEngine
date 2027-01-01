using System.IO;
using System.Windows;
using AvalonDock;
using AvalonDock.Layout;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Layout;
using SDEngine.Editor.Registration;
using SDEngine.Editor.Shell;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>本番の <see cref="WindowShellCommands"/> の Assets > Create のつなぎ。</summary>
public sealed class WindowShellCommandsTests
{
    [Fact]
    public void CreateAssetIsUnavailableUntilAttached() => StaTest.Run(() =>
    {
        using var folder = TempFolder.Create();
        var host = new Host(folder.Path);
        var commands = Enum.GetValues<AssetKind>().Select(host.Commands.CreateAsset).ToList();
        Assert.Equal(13, commands.Count);
        Assert.All(commands, command => Assert.False(command.CanExecute(null)));

        host.Commands.AttachCreateAsset(host.Create);

        Assert.All(commands, command => Assert.True(command.CanExecute(null)));
    });

    [Theory]
    [InlineData(AssetKind.Scene, "Assets/Look/New Scene.scene")]
    [InlineData(AssetKind.VolumeProfile, "Assets/Look/New Volume Profile.volumeprofile")]
    [InlineData(AssetKind.Material, "Assets/Look/New Material.mat")]
    [InlineData(AssetKind.ScriptComponent, "Assets/Look/NewComponent.h")]
    [InlineData(AssetKind.ScriptSystem, "Assets/Look/NewSystem.cpp")]
    [InlineData(AssetKind.InputManager, "Assets/Settings/InputManager.asset")]
    [InlineData(AssetKind.PhysicsManager, "Assets/Settings/PhysicsManager.asset")]
    [InlineData(AssetKind.PhysicsMaterial, "Assets/Look/New Physics Material.physicMaterial")]
    [InlineData(AssetKind.AnimatorController, "Assets/Look/New Animator Controller.controller")]
    [InlineData(AssetKind.AudioMixer, "Assets/Look/NewAudioMixer.mixer")]
    [InlineData(AssetKind.AvatarMask, "Assets/Look/New Avatar Mask.mask")]
    [InlineData(AssetKind.EditorBuildSettings, "Assets/Settings/EditorBuildSettings.asset")]
    [InlineData(AssetKind.ProjectSettings, "Assets/Settings/ProjectSettings.asset")]
    public void CreateAssetCreatesItsOwnKind(AssetKind kind, string expectedPath) => StaTest.Run(() =>
    {
        using var folder = TempFolder.Create();
        var host = new Host(folder.Path);
        host.Commands.AttachCreateAsset(host.Create);

        host.Commands.CreateAsset(kind).Execute(null);

        Assert.Equal(expectedPath, host.Create.Last?.Path);
        Assert.True(File.Exists(Path.Combine(folder.Path, expectedPath)));
    });

    // 名前の編集の欄は、パネルが表に出ていないとフォーカスを取れない。
    [Fact]
    public void CreateAssetShowsProjectPanelBeforeCreating() => StaTest.Run(() =>
    {
        using var folder = TempFolder.Create();
        var host = new Host(folder.Path);
        host.Commands.AttachCreateAsset(host.Create);
        Assert.False(host.ProjectPanel.IsSelected);

        host.Commands.CreateAsset(AssetKind.Material).Execute(null);

        Assert.True(host.ProjectPanel.IsSelected);
        Assert.NotEmpty(host.LastWhenDockWasUsed);
        Assert.Null(host.LastWhenDockWasUsed[0]);
        Assert.NotNull(host.Create.Last);
    });

    [Fact]
    public void ClearAllPlayerPrefsReachesTheAttachedCommand() => StaTest.Run(() =>
    {
        using var folder = TempFolder.Create();
        var host = new Host(folder.Path);
        var item = MainMenuViewModel.Create(host.Commands, []).Leaves().Single(leaf => leaf.Header == "Clear All PlayerPrefs");
        Assert.False(item.Command!.CanExecute(null));
        var count = 0;

        host.Commands.AttachPlayerPrefs(new RelayCommand(() => count++));

        Assert.True(item.Command.CanExecute(null));
        item.Command.Execute(null);
        Assert.Equal(1, count);
    });

    // 実行はしない。確認の画面が出て、テストが止まるため。
    [Fact]
    public void MainWindowAttachesClearAllPlayerPrefs() => StaTest.Run(() =>
    {
        using var folder = TempFolder.Create();
        Directory.CreateDirectory(Path.Combine(folder.Path, "Assets"));
        using var host = MainWindowTestHost.Show(projectRoot: folder.Path);
        var menu = ((MainWindowViewModel)host.Window.DataContext).Menu;

        var item = menu.Leaves().Single(leaf => leaf.Header == "Clear All PlayerPrefs");

        Assert.True(item.Command!.CanExecute(null));
    });

    private sealed class Host
    {
        public Host(string root)
        {
            ThemeBrushTests.EnsureApplication();
            Directory.CreateDirectory(Path.Combine(root, "Assets", "Look"));
            var database = new AssetDatabase(root);
            database.Refresh();
            var project = new ProjectViewModel(new PhysicalAssetFileSystem(root), ProjectViewModel.DefaultRoot, database);
            project.NavigateCommand.Execute("Assets/Look");
            var schema = SchemaDocument.Load(Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
            Create = new CreateAssetViewModel(new AssetFactory(database, schema), project, new AssetSelectionService());

            var console = new LayoutAnchorable { ContentId = PanelIds.Console, Title = "Console" };
            var pane = new LayoutAnchorablePane();
            pane.Children.Add(ProjectPanel);
            pane.Children.Add(console);
            var dock = new DockingManager { Layout = new LayoutRoot { RootPanel = new LayoutPanel(pane) } };
            console.IsSelected = true;

            var panels = PanelCatalog.Scan([typeof(PlaceholderPanel).Assembly, typeof(EditorRegistry).Assembly]);
            Commands = new WindowShellCommands(new Window(), panels, () =>
            {
                LastWhenDockWasUsed.Add(Create.Last);
                return dock;
            }, new UndoCommands(new UndoStack(), new FocusedTextCommitter()));
        }

        public WindowShellCommands Commands { get; }

        public CreateAssetViewModel Create { get; }

        public LayoutAnchorable ProjectPanel { get; } = new() { ContentId = PanelIds.Project, Title = "Project" };

        /// <summary>ドッキングの管理が使われるたびの、そのときの <see cref="CreateAssetViewModel.Last"/>。</summary>
        public List<CreatedAsset?> LastWhenDockWasUsed { get; } = [];
    }
}
