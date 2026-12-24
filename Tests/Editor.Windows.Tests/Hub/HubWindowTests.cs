using System.ComponentModel;
using System.IO;
using System.Reflection;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;
using SDEngine.Editor.Core.Hub;
using SDEngine.Editor.Tests.Hub;
using SDEngine.Editor.Themes;
using SDEngine.Editor.Windows.Tests.Theme;
using SDEngine.Hub;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Hub;

/// <summary>Hub の窓と New の窓。画面の外に出し、Editor.exe の起動とフォルダの選択は偽物にする。</summary>
public sealed class HubWindowTests
{
    private static readonly DateTimeOffset s_opened = new(2026, 12, 19, 9, 0, 0, TimeSpan.Zero);

    [Fact]
    public void List_ShowsThreeColumnsAndGreysOutMissingRows() => StaTest.Run(() =>
    {
        using var host = new Host();

        Assert.Equal(["Name", "Path", "Last opened"], host.HeaderTexts.Select(text => text.Text));
        foreach (var item in host.Hub.Projects)
        {
            var texts = Texts(host.Row(item));
            Assert.Equal([item.Name, item.PathText, item.LastOpenedText], texts.Select(text => text.Text));
            var color = host.ThemeColor(item == host.Old ? "SubTextColorBrush" : "TextColorBrush");
            Assert.All(texts, text => Assert.Equal(color, ColorOf(text.Foreground)));
        }
        Assert.EndsWith("(missing)", host.Old.PathText);
        Assert.False(host.A.IsMissing);
    });

    [Fact]
    public void DoubleClickAndEnter_OpenTheRow() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.DoubleClick(Texts(host.Row(host.Old))[0]);
        host.PressEnter(host.Old);
        Assert.Empty(host.Fixture.Launcher.Calls);

        host.List.SelectedItem = host.A;
        host.DoubleClick(host.List);
        host.DoubleClick(Texts(host.Row(host.A))[0], MouseButton.Right);
        Assert.Empty(host.Fixture.Launcher.Calls);

        host.DoubleClick(Texts(host.Row(host.A))[0]);
        Assert.Single(host.Fixture.Launcher.Calls);
        // 開くと一覧を作り直すので、行も作り直される。
        host.Window.UpdateLayout();
        host.PressEnter(host.A);

        Assert.Equal(2, host.Fixture.Launcher.Calls.Count);
        Assert.All(host.Fixture.Launcher.Calls, call => Assert.Equal(["--project", host.A.Root], call.Take(2)));
    });

    [Fact]
    public void ContextMenu_HasOpenAndRemove() => StaTest.Run(() =>
    {
        using var host = new Host();
        host.List.SelectedItem = host.A;
        var menu = host.List.ContextMenu!;
        menu.PlacementTarget = host.List;
        menu.IsOpen = true;
        RunPendingBindings();
        var items = menu.Items.OfType<MenuItem>().ToList();

        Assert.Equal(["Open", "Remove from List"], items.Select(item => item.Header));
        Assert.Equal([host.Hub.OpenCommand, host.Hub.RemoveCommand], items.Select(item => item.Command));
        Assert.All(items, item => Assert.Same(host.A, item.CommandParameter));
        Assert.All(items, item => Assert.True(item.IsEnabled));
        menu.IsOpen = false;

        host.List.SelectedItem = host.Old;
        menu.IsOpen = true;
        RunPendingBindings();
        Assert.Equal([false, true], items.Select(item => item.IsEnabled));
        menu.IsOpen = false;

        host.List.SelectedItem = host.A;
        Assert.False(OpenContextMenu(host.Row(host.A), 1.0));
        Assert.True(OpenContextMenu(host.List, 1.0));
        Assert.False(OpenContextMenu(host.List, -1.0));
    });

    [Fact]
    public void NewDialog_CreatesOnlyAfterCreate() => StaTest.Run(() =>
    {
        using var host = new Host();
        var location = Directory.CreateDirectory(host.Fixture.PathOf("projects")).FullName;
        host.Fixture.Picker.Folder = location;
        var dialog = host.ShowDialog();

        Invoke(dialog, "NewProject.Browse");
        Assert.Equal(location, Find<TextBox>(dialog, "NewProject.Location").Text);
        Find<TextBox>(dialog, "NewProject.Name").Text = "CON";
        Invoke(dialog, "NewProject.Create");

        Assert.True(dialog.IsVisible);
        var message = Find<TextBlock>(dialog, "NewProject.Message");
        Assert.Equal("「CON」はプロジェクトの名前に使えません", message.Text);
        Assert.Equal(Visibility.Visible, message.Visibility);
        Assert.Empty(Directory.EnumerateFileSystemEntries(location));

        Find<TextBox>(dialog, "NewProject.Name").Text = "Game";
        Invoke(dialog, "NewProject.Create");

        Assert.True(Directory.Exists(Path.Combine(location, "Game", "Assets")));
        Assert.False(dialog.IsVisible);
        Assert.Single(host.Fixture.Launcher.Calls);
    });

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void NewDialog_ClearsTheMessageOnOpenAndCancel(bool usesCancel) => StaTest.Run(() =>
    {
        using var host = new Host();
        host.Fixture.Launcher.Error = new Win32Exception(2);
        host.Hub.OpenCommand.Execute(host.A);
        Assert.NotNull(host.Hub.Message);

        var dialog = host.ShowDialog();
        Assert.Null(host.Hub.Message);
        Find<TextBox>(dialog, "NewProject.Name").Text = "CON";
        Find<TextBox>(dialog, "NewProject.Location").Text = host.Fixture.Root;
        Invoke(dialog, "NewProject.Create");
        Assert.Equal("「CON」はプロジェクトの名前に使えません", host.Hub.Message);

        if (usesCancel)
        {
            Invoke(dialog, "NewProject.Cancel");
        }
        else
        {
            dialog.Close();
        }

        Assert.False(dialog.IsVisible);
        Assert.Null(host.Hub.Message);
    });

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void NewDialog_KeepsTheMessageAfterCreate(bool failsToSave) => StaTest.Run(() =>
    {
        using var host = new Host();
        if (failsToSave)
        {
            Directory.CreateDirectory(host.Fixture.ProjectsFile + ".tmp");
        }
        else
        {
            host.Fixture.Launcher.Error = new Win32Exception(2);
        }
        var dialog = host.ShowDialog();
        Find<TextBox>(dialog, "NewProject.Name").Text = "Game";
        Find<TextBox>(dialog, "NewProject.Location").Text = host.Fixture.Root;

        Invoke(dialog, "NewProject.Create");

        Assert.False(dialog.IsVisible);
        Assert.StartsWith(
            failsToSave
                ? "プロジェクトの一覧を保存できません: "
                : $"{host.Fixture.PathOf("Game")} を作りましたが、Editor.exe を起動できません: ",
            host.Hub.Message);
    });

    [Fact]
    public void Windows_UseTheDarkTheme() => StaTest.Run(() =>
    {
        using var host = new Host();
        var dialog = host.ShowDialog();

        foreach (var window in new Window[] { host.Window, dialog })
        {
            Assert.Equal(host.ThemeColor("PanelBackgroundBrush"), ColorOf(window.Background));
            Assert.Equal(host.ThemeColor("TextColorBrush"), ColorOf(window.Foreground));
            Assert.Equal(host.Theme["UiFontFamily"], window.FontFamily);
            Assert.Equal(host.Theme["BodyFontSize"], window.FontSize);
        }
        Assert.All(
            [.. host.HeaderTexts, Find<TextBlock>(host.Window, "Hub.Message"), Find<TextBlock>(dialog, "NewProject.Message")],
            text => Assert.Equal(host.ThemeColor("TextColorBrush"), ColorOf(text.Foreground)));
    });

    [Theory]
    [InlineData(1)]
    [InlineData(40)]
    public void Columns_StayAlignedWithTheHeader(int count) => StaTest.Run(() =>
    {
        var paths = Enumerable.Range(0, count)
            .Select(index => index == 0 ? "C:\\" + string.Concat(Enumerable.Repeat("long folder name\\", 14)) + "Game" : $"C:\\NoSuchFolder\\{index}");
        using var host = new Host(paths);
        var first = Texts(host.Row(host.Hub.Projects[0]));

        for (var column = 0; column < 3; ++column)
        {
            Assert.InRange(Math.Abs(LeftOf(first[column], host.Window) - LeftOf(host.HeaderTexts[column], host.Window)), 0, 1);
        }
        var pathColumn = ((Grid)first[1].Parent).ColumnDefinitions[1];
        Assert.InRange(first[1].ActualWidth, 1, pathColumn.ActualWidth);
        var scroll = Visuals<ScrollViewer>(host.List).First();
        Assert.True(scroll.ExtentWidth <= scroll.ViewportWidth);
        Assert.Equal(count > 1 ? Visibility.Visible : Visibility.Collapsed, scroll.ComputedVerticalScrollBarVisibility);
    });

    private static Color ColorOf(Brush? brush) => Assert.IsType<SolidColorBrush>(brush).Color;

    private static double LeftOf(UIElement element, Visual ancestor) => element.TransformToAncestor(ancestor).Transform(default).X;

    private static List<TextBlock> Texts(DependencyObject root) => [.. Visuals<TextBlock>(root)];

    private static T Find<T>(DependencyObject root, string automationId)
        where T : DependencyObject
    {
        return Visuals<T>(root).Single(element => AutomationProperties.GetAutomationId(element) == automationId);
    }

    private static IEnumerable<T> Visuals<T>(DependencyObject root)
        where T : DependencyObject
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(root); ++index)
        {
            var child = VisualTreeHelper.GetChild(root, index);
            if (child is T match)
            {
                yield return match;
            }
            foreach (var found in Visuals<T>(child))
            {
                yield return found;
            }
        }
    }

    private static void Invoke(Window window, string automationId)
    {
        var peer = new ButtonAutomationPeer(Find<Button>(window, automationId));
        ((IInvokeProvider)peer.GetPattern(PatternInterface.Invoke)).Invoke();
        // Invoke は、Click をあとの処理に回す。
        RunPendingBindings();
    }

    private static void RunPendingBindings() => Dispatcher.CurrentDispatcher.Invoke(() => { }, DispatcherPriority.ContextIdle);

    // ContextMenuEventArgs には公開のコンストラクタが無い。位置が負なら、キーボードで開いた形になる。
    private static bool OpenContextMenu(UIElement source, double position)
    {
        var e = (ContextMenuEventArgs)Activator.CreateInstance(
            typeof(ContextMenuEventArgs), BindingFlags.Instance | BindingFlags.NonPublic, null, [source, true, position, position], null)!;
        source.RaiseEvent(e);
        return e.Handled;
    }

    /// <summary>HubWindow を画面の外に出す。既定の一覧は、フォルダのある A と、無い Old。</summary>
    private sealed class Host : IDisposable
    {
        private readonly List<Window> _dialogs = [];

        public Host(IEnumerable<string>? paths = null)
        {
            ThemeBrushTests.EnsureApplication();
            paths ??= [Fixture.AddProject("A"), Fixture.PathOf("Old")];
            Fixture.WriteList([.. paths.Select(path => (path, s_opened))]);
            Hub = Fixture.CreateHub();
            Window = Show(new HubWindow(Hub));
            List = Find<ListBox>(Window, "Hub.List");
        }

        public HubFixture Fixture { get; } = new();

        public HubViewModel Hub { get; }

        public HubWindow Window { get; }

        public ListBox List { get; }

        public ResourceDictionary Theme => Window.Resources;

        public HubProjectItem A => Hub.Projects.Single(item => item.Name == "A");

        public HubProjectItem Old => Hub.Projects.Single(item => item.Name == "Old");

        public List<TextBlock> HeaderTexts => Texts((Grid)Window.FindName("HeaderRow"));

        public Color ThemeColor(string key) => ColorOf((Brush)Theme[key]);

        public ListBoxItem Row(HubProjectItem item) => (ListBoxItem)List.ItemContainerGenerator.ContainerFromItem(item);

        public NewProjectDialog ShowDialog()
        {
            var dialog = Show(new NewProjectDialog(Hub));
            _dialogs.Add(dialog);
            return dialog;
        }

        // MouseDoubleClick は親に伝わらないので、一覧で直に起こす。
        public void DoubleClick(object source, MouseButton button = MouseButton.Left)
        {
            List.RaiseEvent(new MouseButtonEventArgs(Mouse.PrimaryDevice, 0, button) { RoutedEvent = Control.MouseDoubleClickEvent, Source = source });
        }

        public void PressEnter(HubProjectItem item)
        {
            List.SelectedItem = item;
            RunPendingBindings();
            Row(item).RaiseEvent(new KeyEventArgs(Keyboard.PrimaryDevice, PresentationSource.FromVisual(Window)!, 0, Key.Enter)
            {
                RoutedEvent = Keyboard.KeyDownEvent,
            });
        }

        public void Dispose()
        {
            foreach (var dialog in _dialogs)
            {
                dialog.Close();
            }
            Window.Close();
            Fixture.Dispose();
        }

        private static T Show<T>(T window)
            where T : Window
        {
            window.WindowStartupLocation = WindowStartupLocation.Manual;
            window.Left = -32000;
            window.Top = -32000;
            window.ShowActivated = false;
            window.ShowInTaskbar = false;
            ThemeResources.Load(window.Resources);
            window.Show();
            window.UpdateLayout();
            RunPendingBindings();
            return window;
        }
    }
}
