using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Project;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Project;

/// <summary>
/// Project の型のフィルタのメニューの印と、上の行の部品の並び。画素は見ない。
/// 窓が前面でないとメニューが閉じることがあるので、開いてから調べ終わるまで Dispatcher を回さない。
/// </summary>
public sealed class ProjectTypeFilterMenuTests
{
    // 30 文字の名前を 4 階層。パンくずが、どの幅でも入りきらない長さにする。
    private static readonly string s_deepFolder =
        ProjectViewModel.DefaultRoot + string.Concat(Enumerable.Range(1, 4).Select(level => "/" + $"Level{level}_".PadRight(30, 'x')));

    [Fact]
    public void CheckMarkFollowsTheSearchText() => StaTest.Run(() => ShowPanel((project, panel, _) =>
    {
        project.SearchText = "t:material";
        var items = Items(OpenMenu(panel, "TypeFilterButton"));
        Assert.Equal(12, items.Count);
        Assert.All(items, item => Assert.Equal(
            item.DataContext is AssetTypeFilterItem { Type: "Material" } ? Visibility.Visible : Visibility.Hidden, Check(item).Visibility));
        var before = items.Select(HeaderLeft).ToList();

        project.SearchText = "";
        foreach (var item in items)
        {
            item.UpdateLayout();
        }
        Assert.All(items, item => Assert.Equal(Visibility.Hidden, Check(item).Visibility));
        Assert.Equal(before, items.Select(HeaderLeft));
    }));

    [Fact]
    public void TogglingAnItemWritesTheSearchText() => StaTest.Run(() => ShowPanel((project, panel, _) =>
    {
        var script = Items(OpenMenu(panel, "TypeFilterButton")).Single(item => item.DataContext is AssetTypeFilterItem { Type: "Script" });
        Assert.True(script.StaysOpenOnClick);
        var toggle = (IToggleProvider)new MenuItemAutomationPeer(script).GetPattern(PatternInterface.Toggle);

        toggle.Toggle();
        Assert.Equal("t:Script", project.SearchText);
        Assert.Equal(Visibility.Visible, Check(script).Visibility);

        toggle.Toggle();
        Assert.Equal("", project.SearchText);
        Assert.Equal(Visibility.Hidden, Check(script).Visibility);
    }));

    [Fact]
    public void PlainMenuItemsHaveNoCheckSpace() => StaTest.Run(() => ShowPanel((_, panel, _) =>
    {
        var scene = Items(OpenMenu(panel, "CreateButton")).Single(item => item.Header is "Scene");
        Assert.Equal(Visibility.Collapsed, Check(scene).Visibility);
    }));

    [Fact]
    public void HeaderRowDoesNotOverlap() => StaTest.Run(() => ShowPanel((project, panel, window) =>
    {
        project.NavigateCommand.Execute(s_deepFolder);
        var parts = new[]
        {
            ThemeInputPartsTests.FindFirst<ItemsControl>(panel, control => ReferenceEquals(control.ItemsSource, project.Breadcrumbs)),
            Part(panel, "SearchBox"),
            Part(panel, "TypeFilterButton"),
            Part(panel, "CreateButton"),
        };
        foreach (var width in new[] { 940.0, 460.0 })
        {
            window.Width = width;
            window.UpdateLayout();
            var bounds = parts.Select(part => part.TransformToAncestor(panel).TransformBounds(new Rect(part.RenderSize))).ToList();
            for (var index = 1; index < bounds.Count; index++)
            {
                Assert.True(bounds[index - 1].Right <= bounds[index].Left + 0.01, $"幅 {width}: {index} 番目が前の部品に重なる（{string.Join(" / ", bounds)}）");
            }
            Assert.True(bounds[^1].Right <= panel.ActualWidth + 0.01, $"幅 {width}: + Create がパネルからはみ出す（{bounds[^1]}）");
            if (width == 940.0)
            {
                Assert.Equal(180, bounds[1].Width, 0.01);
            }
        }
    }));

    private static void ShowPanel(Action<ProjectViewModel, ProjectPanel, Window> check)
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var project = new ProjectViewModel(new FolderChainFileSystem(s_deepFolder));
        var panel = new ProjectPanel { DataContext = project };
        ThemeInputPartsTests.Host(panel, window => check(project, panel, window));
    }

    private static FrameworkElement Part(ProjectPanel panel, string name) =>
        panel.FindName(name) as FrameworkElement ?? throw new InvalidOperationException($"{name} が無い");

    private static ContextMenu OpenMenu(ProjectPanel panel, string buttonName)
    {
        var button = Part(panel, buttonName);
        button.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
        var menu = button.ContextMenu;
        Assert.True(menu.IsOpen, "ボタンを押してもメニューが開かない");
        menu.UpdateLayout();
        return menu;
    }

    private static List<MenuItem> Items(ContextMenu menu) =>
        [.. Enumerable.Range(0, menu.Items.Count).Select(index => (MenuItem)menu.ItemContainerGenerator.ContainerFromIndex(index))];

    private static UIElement Check(MenuItem item) => ThemeInputPartsTests.TemplatePart<UIElement>(item, "Check");

    private static double HeaderLeft(MenuItem item) =>
        ThemeInputPartsTests.TemplatePart<UIElement>(item, "HeaderHost").TransformToAncestor(item).Transform(default).X;

    /// <summary>1 本につながったフォルダだけがある置き場。</summary>
    private sealed class FolderChainFileSystem(string deepest) : IAssetFileSystem
    {
        public bool FolderExists(string folder) => deepest == folder || deepest.StartsWith(folder + "/", StringComparison.Ordinal);

        public IReadOnlyList<string> GetSubfolders(string folder)
        {
            if (folder == deepest || !FolderExists(folder))
            {
                return [];
            }
            var end = deepest.IndexOf('/', folder.Length + 1);
            return [end < 0 ? deepest : deepest[..end]];
        }

        public IReadOnlyList<string> GetFiles(string folder) => [];
    }
}
