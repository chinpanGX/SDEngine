using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using SDEngine.Editor.Animator;
using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Animator;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector.Animator;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Themes;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Animator;

/// <summary>Animator のパネルの中の、木の図の画面。窓の作り方とイベントの送り方は <see cref="AnimatorPanelTests"/> と同じ。</summary>
public sealed class BlendTreeGraphViewTests
{
    private const long Idle = 101;
    private const long Move = 102;
    private const long Tree = 501;

    private static AnimatorControllerData Sample()
    {
        return new AnimatorControllerData
        {
            Parameters =
            [
                new AnimatorParameterData { Name = "Speed" },
                new AnimatorParameterData { Name = "Count", Type = AnimatorParameterType.Int },
            ],
            States =
            [
                new AnimatorStateData { FileId = Idle, Name = "Idle", Motion = new AnimatorMotionReference(0, new string('1', 32), 3) },
                new AnimatorStateData
                {
                    FileId = Move, Name = "Move", Motion = new AnimatorMotionReference(Tree, string.Empty, 0), Position = new GraphPosition(300, 100),
                },
            ],
            DefaultState = Idle,
            BlendTrees =
            [
                new BlendTreeData
                {
                    FileId = Tree,
                    Name = "Tree",
                    ParameterX = "Speed",
                    ParameterY = "Speed",
                    Children = [new BlendTreeChildData(), new BlendTreeChildData { Threshold = 0.5f }, new BlendTreeChildData { Threshold = 1 }],
                },
            ],
        };
    }

    private static BlendTreeGraphView View(AnimatorPanelTests.Host host)
    {
        return (BlendTreeGraphView)((AnimatorPanel)host.Window.Content).FindName("BlendTreeView");
    }

    private static ListBox Boxes(AnimatorPanelTests.Host host) => (ListBox)View(host).FindName("NodeList");

    private static int ChildCount(AnimatorPanelTests.Host host) => host.Model.Document!.Data.BlendTrees[0].Children.Count;

    [Fact]
    public void Keys_GoToTheTree() => StaTest.Run(() =>
    {
        using var host = new AnimatorPanelTests.Host(Sample());
        var view = View(host);
        Assert.Equal((Visibility.Collapsed, Visibility.Visible), (view.Visibility, host.Graph.Visibility));
        host.Item(host.Node(Move)).Focus();
        host.Model.OpenBlendTree(Move);
        host.Pump();
        Assert.Equal((Visibility.Visible, Visibility.Hidden), (view.Visibility, host.Graph.Visibility));
        Assert.Same(Boxes(host), host.Focused);

        var box = (ListBoxItem)Boxes(host).ItemContainerGenerator.ContainerFromIndex(2);
        box.IsSelected = true;
        box.Focus();
        Assert.Equal(1, host.Model.BlendTree.SelectedNode?.Child);
        Assert.True(host.PressKey(box, Key.Delete).Handled);
        host.Pump();
        Assert.Equal(2, ChildCount(host));
        Assert.Equal(2, host.Model.Document!.Data.States.Count);
        Assert.Same(Boxes(host), host.Focused);
        Assert.Same(host.Model.BlendTree.SelectedNode, Boxes(host).SelectedItem);

        // 続けて押しても、選んでいない子は消えない。
        Assert.True(host.PressKey((UIElement)host.Focused!, Key.Delete).Handled);
        Assert.Equal(2, ChildCount(host));
        Assert.True(host.PressKey((UIElement)host.Focused!, Key.F2).Handled);
        Assert.True(host.PressKey((UIElement)host.Focused!, Key.Escape).Handled);
        Assert.Equal((Visibility.Collapsed, Visibility.Visible), (view.Visibility, host.Graph.Visibility));
        Assert.Same(host.NodeList, host.Focused);
        Assert.Same(host.Node(Move), host.NodeList.SelectedItem);
        Assert.Equal(0, host.WindowKeys);
    });

    [Fact]
    public void Keys_StayWithTheSelectedParameter() => StaTest.Run(() =>
    {
        using var host = new AnimatorPanelTests.Host(Sample());
        host.Model.OpenBlendTree(Move);
        host.Pump();
        ((ListBoxItem)Boxes(host).ItemContainerGenerator.ContainerFromIndex(1)).IsSelected = true;

        var count = host.Row("Count");
        host.ParameterList.SelectedItem = count;
        Assert.Null(Boxes(host).SelectedItem);
        var row = (ListBoxItem)host.ParameterList.ItemContainerGenerator.ContainerFromItem(count);
        row.Focus();
        Assert.True(host.PressKey(row, Key.F2).Handled);
        host.Pump();
        Assert.True(count.IsRenaming);
        host.PressKey((UIElement)host.Focused!, Key.Escape, Keyboard.PreviewKeyDownEvent);
        Assert.False(count.IsRenaming);
        Assert.True(host.Model.BlendTree.IsOpen);

        Assert.True(host.PressKey((UIElement)host.Focused!, Key.Delete).Handled);
        Assert.Equal(["Speed"], host.Model.Document!.Data.Parameters.Select(parameter => parameter.Name));
        Assert.Equal(3, ChildCount(host));
        Assert.True(host.Model.BlendTree.IsOpen);
        Assert.Equal(0, host.WindowKeys);
    });

    [Fact]
    public void DoubleClick_OpensTheTree() => StaTest.Run(() =>
    {
        using (var host = new AnimatorPanelTests.Host(Sample()))
        {
            DoubleClick(host, Move, () => Assert.False(host.Model.BlendTree.IsOpen));
            Assert.Equal((true, Move), (host.Model.BlendTree.IsOpen, host.Model.BlendTree.State));
        }
        using (var host = new AnimatorPanelTests.Host(Sample()))
        {
            DoubleClick(host, Idle, () => { });
            Assert.False(host.Model.BlendTree.IsOpen);
        }

        static void DoubleClick(AnimatorPanelTests.Host host, long state, Action afterFirst)
        {
            var center = host.CenterOf(host.Node(state));
            ((AnimatorPanel)host.Window.Content).PointerPosition = (_, _) => center;
            Raise(host, Mouse.PreviewMouseDownEvent, 1);
            afterFirst();
            Raise(host, Mouse.PreviewMouseUpEvent, 1);
            Raise(host, Mouse.PreviewMouseDownEvent, 2);
        }

        static void Raise(AnimatorPanelTests.Host host, RoutedEvent routedEvent, int clicks)
        {
            var e = new MouseButtonEventArgs(Mouse.PrimaryDevice, 0, MouseButton.Left) { RoutedEvent = routedEvent };
            // ClickCount の set は公開されていない。
            typeof(MouseButtonEventArgs).GetProperty(nameof(MouseButtonEventArgs.ClickCount))!.SetValue(e, clicks);
            Assert.Equal(clicks, e.ClickCount);
            host.Graph.RaiseEvent(e);
        }
    });

    [Fact]
    public void PlayingValues_DoNotBreakTheOpenTree() => StaTest.Run(() =>
    {
        using var host = new AnimatorPanelTests.Host(Sample());
        var live = host.Play();
        host.Model.OpenBlendTree(Move);
        host.Receive(live with { CurrentState = Idle, NextState = Move });
        host.Receive(live with { CurrentState = Move });
        host.Model.BlendTree.AddMotion();
        host.Pump();
        Assert.Equal(5, Boxes(host).Items.Count);
        host.Stop();
        host.Model.CloseBlendTree();
        host.Pump();
        Assert.Same(host.Node(Move), host.NodeList.SelectedItem);
    });

    [Fact]
    public void Inspector_ShowsAndEditsTheTree() => StaTest.Run(() =>
    {
        ThemeBrushTests.EnsureApplication();
        var document = new AnimatorControllerDocument("Hero.controller", Sample());
        using var model = new BlendTreeInspectorViewModel(document, new UndoStack(), Tree, null);
        var content = new ContentControl { Content = model };
        var window = new Window { Content = content, Left = -32000, Top = -32000, Width = 400, Height = 600, ShowActivated = false, ShowInTaskbar = false };
        ThemeResources.Load(window.Resources);
        window.Resources.MergedDictionaries.Add(new BlendTreeInspectorView());
        window.Show();
        try
        {
            window.UpdateLayout();
            var diagram = Find<BlendTreeDiagramElement>(content).Single();
            Assert.Equal((60, -1, 3), (diagram.ActualHeight, diagram.SelectedIndex, diagram.Triangles.Count));
            var list = Find<ListBox>(content).Single();
            list.SelectedIndex = 2;
            Assert.Equal(2, model.SelectedChild?.Index);
            Assert.Equal(2, diagram.SelectedIndex);
            Assert.False(Box(content, "Threshold").IsEnabled);

            model.AutomaticThresholds = false;
            var threshold = Box(content, "Threshold");
            Assert.True(threshold.IsEnabled);
            threshold.Text = "5";
            threshold.GetBindingExpression(TextBox.TextProperty)!.UpdateSource();
            Assert.Equal([0.5f, 1, 5], model.Children.Select(row => row.Threshold));
            Assert.Equal("0.5", threshold.Text);

            model.TypeIndex = 1;
            window.UpdateLayout();
            Assert.Equal((180, 3), (diagram.ActualHeight, diagram.Points.Count));
            Assert.False(Box(content, "Threshold").IsVisible);
            Assert.True(Box(content, "X").IsVisible);
            Assert.All(Find<ComboBox>(content), combo => Assert.NotEqual(-1, combo.SelectedIndex));
        }
        finally
        {
            window.Close();
        }

        static TextBox Box(DependencyObject root, string name)
        {
            return Find<TextBox>(root).First(box => System.Windows.Automation.AutomationProperties.GetName(box) == name);
        }
    });

    private static IEnumerable<T> Find<T>(DependencyObject root)
        where T : DependencyObject
    {
        for (var i = 0; i < VisualTreeHelper.GetChildrenCount(root); i++)
        {
            var child = VisualTreeHelper.GetChild(root, i);
            if (child is T match)
            {
                yield return match;
            }
            foreach (var inner in Find<T>(child))
            {
                yield return inner;
            }
        }
    }
}
