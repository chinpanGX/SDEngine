using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Project;
using SDEngine.Editor.Themes;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Project;

/// <summary>Project のタイルの名前は、アイコンの表示では 2 行まで折り返し、一覧の表示では 1 行になる。画素は見ない。</summary>
public sealed class ProjectTileNameTests
{
    private const string LongName = "VeryLongAssetNameThatNeverFitsOnASingleTileLine_WithMoreWords.png";

    [Fact]
    public void LongNameWrapsToTwoLinesAtIconSize64() => StaTest.Run(() =>
    {
        ShowPanel(64, name =>
        {
            Assert.Equal(TextWrapping.Wrap, name.TextWrapping);
            Assert.Equal(TextTrimming.CharacterEllipsis, name.TextTrimming);
            Assert.True(name.LineHeight > 0, "行の高さが決まっていない");
            // 1 行より高く（折り返している）、2 行の高さ以下に収まる
            Assert.True(name.ActualHeight > name.LineHeight + 0.5, $"折り返していない: {name.ActualHeight}");
            Assert.True(name.ActualHeight <= name.LineHeight * 2 + 0.5, $"2 行を超える: {name.ActualHeight}");
            Assert.Equal(((AssetItemViewModel)name.DataContext).Name, name.ToolTip);
        });
    });

    [Fact]
    public void ListModeNameIsSingleLine() => StaTest.Run(() =>
    {
        ShowPanel(ProjectViewModel.MinIconSize, name =>
        {
            Assert.Equal(TextWrapping.NoWrap, name.TextWrapping);
            Assert.True(name.ActualHeight <= name.LineHeight + 0.5, $"1 行を超える: {name.ActualHeight}");
            Assert.Equal(((AssetItemViewModel)name.DataContext).Name, name.ToolTip);
        });
    });

    private static void ShowPanel(double iconSize, Action<TextBlock> check)
    {
        ThemeBrushTests.EnsureApplication();
        var project = new ProjectViewModel(new SingleFileSystem("Assets/" + LongName)) { IconSize = iconSize };
        var panel = new ProjectPanel { DataContext = project };
        var window = new Window { Content = panel, Width = 600, Height = 400, ShowActivated = false, ShowInTaskbar = false };
        ThemeResources.Load(window.Resources);
        window.Show();
        try
        {
            window.UpdateLayout();
            var list = (ListBox)panel.FindName("ItemList");
            var container = (ListBoxItem)list.ItemContainerGenerator.ContainerFromIndex(0);
            Assert.NotNull(container);
            var presenter = FindChild<ContentPresenter>(container);
            Assert.NotNull(presenter);
            var name = (TextBlock)presenter.ContentTemplate.FindName("ItemName", presenter);
            check(name);
        }
        finally
        {
            window.Close();
        }
    }

    private static T? FindChild<T>(DependencyObject parent) where T : DependencyObject
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(parent); ++index)
        {
            var child = VisualTreeHelper.GetChild(parent, index);
            if (child is T found)
            {
                return found;
            }
            if (FindChild<T>(child) is { } nested)
            {
                return nested;
            }
        }
        return null;
    }

    /// <summary>Assets の直下にファイルが 1 つだけある置き場。</summary>
    private sealed class SingleFileSystem(string file) : IAssetFileSystem
    {
        public bool FolderExists(string folder) => folder == ProjectViewModel.DefaultRoot;

        public IReadOnlyList<string> GetSubfolders(string folder) => [];

        public IReadOnlyList<string> GetFiles(string folder) => folder == ProjectViewModel.DefaultRoot ? [file] : [];
    }
}
