using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Project;
using SDEngine.Editor.Themes;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Project;

/// <summary>
/// Project の一覧で、マウスで選んだ行を Inspector へ知らせる時点。
/// 押した時点で知らせると、Inspector が替わり、ドラッグの落とし先の欄が消える。
/// </summary>
public sealed class ProjectClickSelectionTests
{
    private const string Chime = "Assets/chime.wav";
    private const string Bell = "Assets/bell.wav";

    [Fact]
    public void PressingARowWaitsForTheReleaseBeforeItSelectsTheAsset() => StaTest.Run(() =>
    {
        using var host = new Host();

        host.Press(Chime);
        Assert.Null(host.Selection.Path);

        host.Release(Chime);
        Assert.Equal(Chime, host.Selection.Path);
    });

    // エンティティを選ぶと、アセットの選択だけが外れ、一覧の選択は残る。同じ行を押し直しても SelectionChanged は出ない。
    [Fact]
    public void ClickingTheRowThatIsAlreadySelectedSelectsTheAssetAgain() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.Press(Chime);
        host.Release(Chime);
        host.Selection.Clear();

        host.Press(Chime);
        host.Release(Chime);

        Assert.Equal(Chime, host.Selection.Path);
    });

    [Fact]
    public void SelectingWithoutTheMouseSelectsTheAssetAtOnce() => StaTest.Run(() =>
    {
        using var host = new Host();

        host.List.SelectedItem = host.Item(Bell);

        Assert.Equal(Bell, host.Selection.Path);
    });

    [Fact]
    public void AClickOnTheEmptyAreaDoesNotSelectTheAssetAgain() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.List.SelectedItem = host.Item(Bell);
        host.Selection.Clear();

        host.Raise(host.List, Mouse.PreviewMouseDownEvent);
        host.Raise(host.List, Mouse.PreviewMouseUpEvent);

        Assert.Null(host.Selection.Path);
        // 離したあとは、マウスを使わない選択をまた知らせる。
        host.List.SelectedItem = host.Item(Chime);
        Assert.Equal(Chime, host.Selection.Path);
    });

    // 行の無い所を押したときは、ListBox がマウスを捕まえない。一覧の外で離すと、離したことが一覧に届かない。
    [Fact]
    public void APressOnTheEmptyAreaWithoutAReleaseStillSelectsWithoutTheMouse() => StaTest.Run(() =>
    {
        using var host = new Host();

        host.Raise(host.List, Mouse.PreviewMouseDownEvent);
        host.List.SelectedItem = host.Item(Chime);

        Assert.Equal(Chime, host.Selection.Path);
    });

    private sealed class Host : IDisposable
    {
        private readonly TempFolder _folder = TempFolder.Create();

        public Host()
        {
            ThemeBrushTests.EnsureApplication();
            Directory.CreateDirectory(Path.Combine(_folder.Path, "Assets"));
            foreach (var path in new[] { Chime, Bell })
            {
                File.WriteAllText(Path.Combine(_folder.Path, path), "x");
            }
            Project = new ProjectViewModel(new PhysicalAssetFileSystem(_folder.Path)) { AssetSelection = Selection };
            var panel = new ProjectPanel { DataContext = Project };
            Window = new Window
            {
                Content = panel,
                WindowStartupLocation = WindowStartupLocation.Manual,
                Left = -32000,
                Top = -32000,
                Width = 800,
                Height = 400,
                ShowActivated = false,
                ShowInTaskbar = false,
            };
            ThemeResources.Load(Window.Resources);
            Window.Show();
            Window.UpdateLayout();
            List = (ListBox)panel.FindName("ItemList");
        }

        public AssetSelectionService Selection { get; } = new();

        public ProjectViewModel Project { get; }

        public Window Window { get; }

        public ListBox List { get; }

        public AssetItemViewModel Item(string path) => Project.Items.Single(item => item.RelativePath == path);

        /// <summary>行の上で左ボタンを押す。ListBox が押した時点で行を選ぶ動きも、ここで起こす。</summary>
        public void Press(string path)
        {
            Raise(Row(path), Mouse.PreviewMouseDownEvent);
            List.SelectedItem = Item(path);
        }

        public void Release(string path)
        {
            Raise(Row(path), Mouse.PreviewMouseUpEvent);
        }

        // 左ボタンの行き先（PreviewMouseLeftButtonDown など）は、WPF がこのイベントから各要素で作る。
        public void Raise(UIElement target, RoutedEvent routedEvent)
        {
            target.RaiseEvent(new MouseButtonEventArgs(Mouse.PrimaryDevice, 0, MouseButton.Left) { RoutedEvent = routedEvent, Source = target });
        }

        private ListBoxItem Row(string path) => (ListBoxItem)List.ItemContainerGenerator.ContainerFromItem(Item(path));

        public void Dispose()
        {
            Window.Close();
            _folder.Dispose();
        }
    }
}
