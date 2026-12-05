using System.Threading;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;
using SDEngine.Editor.Layout;
using SDEngine.Editor.Themes;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Theme;

/// <summary>主要な部品の背景が、テーマのキーのブラシに解決される。画素は見ない。</summary>
public sealed class ThemeBrushTests
{
    [Fact]
    public void MainPartsResolveToThemeBrushes() => StaTest.Run(() =>
    {
        EnsureApplication();
        var resources = new ResourceDictionary();
        ThemeResources.Load(resources);
        var window = new TestWindow(resources);

        AssertBrush(window.Menu.Background, resources, "MenuBackgroundBrush");
        AssertBrush(window.PanelRoot.Background, resources, "PanelBackgroundBrush");
        AssertBrush(window.SearchBox.Background, resources, "InputBackgroundBrush");
        AssertBrush(window.SelectedListItem.Background, resources, "SelectionBackgroundBrush");
        AssertBrush(window.SelectedTreeItem.Background, resources, "SelectionBackgroundBrush");
    });

    [Fact]
    public void LoadingTwiceDoesNotDuplicateTheDictionaries() => StaTest.Run(() =>
    {
        EnsureApplication();
        var resources = new ResourceDictionary();
        ThemeResources.Load(resources);
        var count = resources.MergedDictionaries.Count;
        ThemeResources.Load(resources);
        Assert.Equal(count, resources.MergedDictionaries.Count);
    });

    [Fact]
    public void ThemeKeysAreSolidColorBrushes() => StaTest.Run(() =>
    {
        EnsureApplication();
        var resources = new ResourceDictionary();
        ThemeResources.Load(resources);
        foreach (var key in new[]
        {
            "MenuBackground", "TabStripBackground", "PanelBackground", "ComponentHeaderBackground", "InputBackground",
            "BorderColor", "TextColor", "SubTextColor", "SelectionBackground", "HoverBackground",
        })
        {
            Assert.IsType<SolidColorBrush>(resources[key + "Brush"]);
            Assert.IsType<Color>(resources[key]);
        }
    });

    private static readonly object ApplicationLock = new();

    /// <summary>
    /// pack の URI（テーマの XAML）を読むには、プロセスに Application が要る。1 つだけ作り、以降のテストで使う。
    /// メッセージを回し続ける専用のスレッドで作る。AvalonDock は、ウィンドウの中の DockingManager を読み込むときに、
    /// Application の Dispatcher に処理を頼んで終わるまで待つので、テストのスレッドで作ると、そのスレッドが終わったあとに止まる。
    /// </summary>
    internal static void EnsureApplication()
    {
        lock (ApplicationLock)
        {
            if (Application.Current is not null)
            {
                return;
            }

            using var created = new ManualResetEventSlim();
            var thread = new Thread(() =>
            {
                _ = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
                created.Set();
                Dispatcher.Run();
            })
            {
                IsBackground = true,
            };
            thread.SetApartmentState(ApartmentState.STA);
            thread.Start();
            created.Wait();
        }
    }

    private static void AssertBrush(Brush? actual, ResourceDictionary resources, string key)
    {
        var expected = Assert.IsType<SolidColorBrush>(resources[key]);
        var solid = Assert.IsType<SolidColorBrush>(actual);
        Assert.Equal(expected.Color, solid.Color);
    }

    /// <summary>テーマを当てた窓に、主要な部品を置き、レイアウトを済ませる。</summary>
    private sealed class TestWindow
    {
        public TestWindow(ResourceDictionary theme)
        {
            Menu = new Menu();
            Menu.Items.Add(new MenuItem { Header = "File" });
            SearchBox = new TextBox();
            var listBox = new ListBox();
            listBox.Items.Add("a");
            listBox.Items.Add("b");
            listBox.SelectedIndex = 1;
            var treeView = new TreeView();
            treeView.Items.Add(new TreeViewItem { Header = "root", IsSelected = true });
            var panel = new PlaceholderPanel("Test");

            var stack = new StackPanel();
            stack.Children.Add(Menu);
            stack.Children.Add(panel);
            stack.Children.Add(SearchBox);
            stack.Children.Add(listBox);
            stack.Children.Add(treeView);
            var window = new Window { Content = stack, Width = 400, Height = 600, ShowActivated = false };
            window.Resources.MergedDictionaries.Add(theme);
            window.Show();
            try
            {
                window.UpdateLayout();
                PanelRoot = FindByName<Border>(panel, "PanelRoot");
                SelectedListItem = (ListBoxItem)listBox.ItemContainerGenerator.ContainerFromIndex(1);
                SelectedTreeItem = (TreeViewItem)treeView.ItemContainerGenerator.ContainerFromIndex(0);
            }
            finally
            {
                // 背景のブラシは、取り出した部品が持っているので、窓は閉じてよい
                window.Close();
            }
        }

        public Menu Menu { get; }

        public Border PanelRoot { get; private set; } = null!;

        public TextBox SearchBox { get; }

        public ListBoxItem SelectedListItem { get; private set; } = null!;

        public TreeViewItem SelectedTreeItem { get; private set; } = null!;

        private static T FindByName<T>(DependencyObject root, string name) where T : FrameworkElement
        {
            return FindByNameOrNull<T>(root, name) ?? throw new InvalidOperationException($"{name} が見つからない");
        }
        private static T? FindByNameOrNull<T>(DependencyObject root, string name) where T : FrameworkElement
        {
            for (var i = 0; i < VisualTreeHelper.GetChildrenCount(root); i++)
            {
                var child = VisualTreeHelper.GetChild(root, i);
                if (child is T match && match.Name == name)
                {
                    return match;
                }
                var found = FindByNameOrNull<T>(child, name);
                if (found is not null)
                {
                    return found;
                }
            }
            return null;
        }
    }
}
