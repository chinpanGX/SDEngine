using System.IO;
using System.Reflection;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Project;
using SDEngine.Editor.Shell;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Themes;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Project;

/// <summary>
/// Project の Delete キーと右クリックの Delete。窓の Delete（本番では Hierarchy の削除）には届かない。
/// 一時フォルダの Assets/ と、偽のごみ箱を使う。
/// </summary>
public sealed class ProjectDeleteKeyTests
{
    [Fact]
    public void DeleteInListDeletesOnlyAssets() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.List.SelectedItems.Add(host.Item("Assets/A.png"));
        host.List.SelectedItems.Add(host.Item("Assets/B.png"));

        host.PressDelete(host.Row("Assets/A.png"));

        Assert.Equal(["Assets/A.png", "Assets/B.png"], host.SentAssets());
        Assert.Equal(0, host.WindowDeletes);
    });

    [Fact]
    public void DeleteWithNoSelectionDoesNothing() => StaTest.Run(() =>
    {
        using var host = new Host();

        host.PressDelete(host.List);

        Assert.Empty(host.Bin.Sent);
        Assert.Equal(0, host.WindowDeletes);
    });

    [Fact]
    public void DeleteInRenameBoxIsLeftAlone() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.List.SelectedItem = host.Item("Assets/A.png");
        host.Project.BeginRename(host.Item("Assets/A.png"));
        host.Window.UpdateLayout();
        var box = FindVisual<TextBox>(host.Row("Assets/A.png"), _ => true);
        // TextBox は Delete を自分で処理するので、そのままではパネルの判断が試されない。処理をやめさせて、キーを一覧まで届ける。
        box.InputBindings.Add(new KeyBinding(ApplicationCommands.NotACommand, Key.Delete, ModifierKeys.None));

        var e = host.PressDelete(box);

        Assert.False(e.Handled);
        Assert.Empty(host.Bin.Sent);
        Assert.Equal(0, host.WindowDeletes);
        Assert.True(File.Exists(Path.Combine(host.Root, "Assets", "A.png")));
    });

    [Fact]
    public void DeleteInTreeDeletesSelectedFolder() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.Project.NavigateCommand.Execute("Assets/F");
        host.Window.UpdateLayout();

        host.PressDelete(host.Tree);

        Assert.Equal(["Assets/F"], host.SentAssets());
        Assert.Equal(0, host.WindowDeletes);
    });

    [Fact]
    public void TreeContextMenuTargetsClickedFolder() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.Project.NavigateCommand.Execute("Assets/F");
        host.Window.UpdateLayout();

        Assert.False(OpenContextMenu(host.TreeRow("Assets/G")).Handled);
        Assert.Equal("Assets/G", host.Project.SelectedFolder?.RelativePath);
        MenuItemOf(host.Tree, "Project_Tree_Delete").RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));

        Assert.Equal(["Assets/G"], host.SentAssets());
        Assert.True(OpenContextMenu(host.Tree).Handled);
    });

    [Fact]
    public void ListContextMenuOnEmptyAreaDisablesDelete() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.List.SelectedItem = host.Item("Assets/A.png");
        var delete = MenuItemOf(host.List, "Project_Delete");

        OpenContextMenu(host.List);
        Assert.False(delete.IsEnabled);

        OpenContextMenu(host.Row("Assets/A.png"));
        Assert.True(delete.IsEnabled);
    });

    [Fact]
    public void ListContextMenuDeletesSelectedRows() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.List.SelectedItem = host.Item("Assets/A.png");

        MenuItemOf(host.List, "Project_Delete").RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));

        Assert.Equal(["Assets/A.png"], host.SentAssets());
    });

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void FocusMovesToListAfterDelete(bool fromTree) => StaTest.Run(() =>
    {
        using var host = new Host();
        UIElement row;
        if (fromTree)
        {
            host.Project.NavigateCommand.Execute("Assets/F");
            host.Window.UpdateLayout();
            row = host.TreeRow("Assets/F");
        }
        else
        {
            host.List.SelectedItem = host.Item("Assets/A.png");
            row = host.Row("Assets/A.png");
        }
        row.Focus();
        Assert.Same(row, host.Focused);

        host.PressDelete(row);
        host.Window.UpdateLayout();
        Assert.Same(host.List, host.Focused);
        host.PressDelete((UIElement)host.Focused!);

        Assert.Single(host.Bin.Sent);
        Assert.Equal(0, host.WindowDeletes);
    });

    [Fact]
    public void CancelKeepsFocus() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.Prompt.Answer = false;
        host.List.SelectedItem = host.Item("Assets/A.png");
        var row = host.Row("Assets/A.png");
        row.Focus();

        host.PressDelete(row);

        Assert.Empty(host.Bin.Sent);
        Assert.Same(row, host.Focused);
    });

    private static MenuItem MenuItemOf(FrameworkElement owner, string automationId)
    {
        return owner.ContextMenu!.Items.OfType<MenuItem>().Single(item => AutomationProperties.GetAutomationId(item) == automationId);
    }

    // ContextMenuEventArgs には公開のコンストラクタが無い。マウスで開いた形（位置が負でない）で作る。
    private static ContextMenuEventArgs OpenContextMenu(UIElement source)
    {
        var e = (ContextMenuEventArgs)Activator.CreateInstance(
            typeof(ContextMenuEventArgs), BindingFlags.Instance | BindingFlags.NonPublic, null, [source, true, 1.0, 1.0], null)!;
        source.RaiseEvent(e);
        return e;
    }

    private static T FindVisual<T>(DependencyObject root, Func<T, bool> match)
        where T : DependencyObject
    {
        var pending = new Stack<DependencyObject>([root]);
        while (pending.TryPop(out var node))
        {
            if (node is T found && match(found))
            {
                return found;
            }
            for (var index = VisualTreeHelper.GetChildrenCount(node) - 1; index >= 0; --index)
            {
                pending.Push(VisualTreeHelper.GetChild(node, index));
            }
        }
        throw new InvalidOperationException($"{typeof(T).Name} が見つからない");
    }

    /// <summary>ProjectPanel だけの窓。本番と同じ Delete の割り当てを窓に足し、届いた数を数える。</summary>
    private sealed class Host : IDisposable
    {
        private readonly TempFolder _folder = TempFolder.Create();

        public Host()
        {
            ThemeBrushTests.EnsureApplication();
            foreach (var path in new[] { "A.png", "B.png", "F/f.png", "G/g.png" })
            {
                var full = Path.Combine(Root, "Assets", path);
                Directory.CreateDirectory(Path.GetDirectoryName(full)!);
                File.WriteAllText(full, "x");
            }
            var database = new AssetDatabase(Root);
            database.Refresh();
            var schema = SchemaDocument.Load(Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
            Project = new ProjectViewModel(new PhysicalAssetFileSystem(Root), ProjectViewModel.DefaultRoot, database)
            {
                Deleter = new AssetDeleter(
                    database, Bin, Prompt, new SceneDocument(), null, new MaterialStore(Root),
                    new VolumeProfileStore(schema, Root, null, database), new AssetSelectionService(), new LogStore()),
            };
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
            Window.InputBindings.Add(new InputBinding(new RelayCommand(() => ++WindowDeletes), new PlainKeyGesture(Key.Delete)));
            ThemeResources.Load(Window.Resources);
            Window.Show();
            Window.UpdateLayout();
            List = (ListBox)panel.FindName("ItemList");
            Tree = FindVisual<TreeView>(panel, _ => true);
        }

        public string Root => _folder.Path;

        public FolderRecycleBin Bin { get; } = new();

        public StubPrompt Prompt { get; } = new();

        public ProjectViewModel Project { get; }

        public Window Window { get; }

        public ListBox List { get; }

        public TreeView Tree { get; }

        public int WindowDeletes { get; private set; }

        public IInputElement? Focused => FocusManager.GetFocusedElement(Window);

        public AssetItemViewModel Item(string path) => Project.Items.Single(item => item.RelativePath == path);

        public ListBoxItem Row(string path) => (ListBoxItem)List.ItemContainerGenerator.ContainerFromItem(Item(path));

        public TreeViewItem TreeRow(string path) =>
            FindVisual<TreeViewItem>(Tree, row => row.DataContext is FolderNodeViewModel node && node.RelativePath == path);

        /// <summary>1 回だけ送られたものの、.meta を除いたパス。</summary>
        public IEnumerable<string> SentAssets()
        {
            return Assert.Single(Bin.Sent).Where(path => !path.EndsWith(".meta", StringComparison.Ordinal))
                .Select(path => Path.GetRelativePath(Root, path).Replace('\\', '/'));
        }

        public KeyEventArgs PressDelete(UIElement target)
        {
            var e = new KeyEventArgs(Keyboard.PrimaryDevice, PresentationSource.FromVisual(Window)!, 0, Key.Delete) { RoutedEvent = Keyboard.KeyDownEvent };
            target.RaiseEvent(e);
            return e;
        }

        public void Dispose()
        {
            Window.Close();
            Bin.Dispose();
            _folder.Dispose();
        }
    }

    private sealed class StubPrompt : IAssetDeletePrompt
    {
        public bool Answer { get; set; } = true;

        public bool Confirm(IReadOnlyList<string> paths) => Answer;
    }
}
