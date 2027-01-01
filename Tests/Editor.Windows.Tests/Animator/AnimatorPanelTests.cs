using System.IO;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Shapes;
using System.Windows.Threading;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Animator;
using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Shell;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Themes;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;
using Path = System.IO.Path;

namespace SDEngine.Editor.Windows.Tests.Animator;

/// <summary>
/// Animator のパネルの画面。画面の外の窓に出し、イベントは RaiseEvent で送る（本物のマウスとキーボードは使わない）。
/// カーソルの位置は、パネルの差し替え口で決める。
/// </summary>
public sealed class AnimatorPanelTests
{
    private const long Idle = 101;
    private const long Walk = 102;

    [Fact]
    public void NodesOutsideTheList_AreShownAndClipped() => StaTest.Run(() =>
    {
        using var host = new Host(new AnimatorControllerData
        {
            States =
            [
                new AnimatorStateData { FileId = Idle, Name = "Far", Position = new GraphPosition(-1000, -300) },
                new AnimatorStateData { FileId = Walk, Name = "Near", Position = new GraphPosition(300, 0) },
            ],
            ExitPosition = new GraphPosition(1200, 600),
        });
        var viewport = host.Model.Viewport;
        Assert.True(viewport.Zoom > AnimatorGraphViewport.MinZoom);

        // 初めの表示では、全部の箱が図の中に入る。
        foreach (var node in host.Model.Nodes)
        {
            Assert.Same(node, host.NodeUnder(host.CenterOf(node)));
        }

        viewport.ZoomAt(0, 0, 2 / viewport.Zoom);
        foreach (var centered in host.Model.Nodes)
        {
            var center = host.CenterOf(centered);
            viewport.Pan((host.Graph.ActualWidth / 2) - center.X, (host.Graph.ActualHeight / 2) - center.Y);
            foreach (var node in host.Model.Nodes)
            {
                var point = host.CenterOf(node);
                var isInside = point.X > 0 && point.X < host.Graph.ActualWidth && point.Y > 0 && point.Y < host.Graph.ActualHeight;
                if (isInside)
                {
                    Assert.Same(node, host.NodeUnder(point));
                }
                else
                {
                    Assert.NotSame(node, host.NodeUnder(point));
                }
            }
            Assert.Same(centered, host.NodeUnder(host.CenterOf(centered)));
        }
    });

    [Fact]
    public void EditsKeepTheFocusInThePanel() => StaTest.Run(() =>
    {
        using var host = new Host();
        var model = host.Model;

        // (a) 移動のあとも同じ箱にフォーカスがあり、消すと一覧へ移る。
        var idle = host.Node(Idle);
        model.SelectedNode = idle;
        var idleItem = host.Item(idle);
        idleItem.Focus();
        model.MoveNode(idle, new GraphPosition(310, 10));
        Assert.Same(idleItem, host.Focused);

        host.PressKey((UIElement)host.Focused!, Key.Delete);
        Assert.Equal([Walk, 103], model.Document!.Data.States.Select(state => state.FileId));
        Assert.Equal(2, model.Parameters.Count);
        Assert.Same(host.NodeList, host.Focused);

        host.PressKey((UIElement)host.Focused!, Key.Delete);
        Assert.Equal(2, model.Document.Data.States.Count);
        Assert.Equal(2, model.Parameters.Count);

        // (b) 名前を変えたあと、その箱にフォーカスが戻る。
        var walk = host.Node(Walk);
        var walkItem = host.Item(walk);
        walkItem.Focus();
        model.SelectedNode = walk;
        host.PressKey((UIElement)host.Focused!, Key.F2);
        host.Pump();
        var nameBox = FindVisual<TextBox>(walkItem, box => Equals(box.Tag, "Rename"));
        Assert.Same(nameBox, host.Focused);
        nameBox.Text = "Run";
        host.PressKey(nameBox, Key.Enter, Keyboard.PreviewKeyDownEvent);
        Assert.Equal("Run", walk.Name);
        Assert.Same(walkItem, host.Focused);

        // (c) 数の欄は、フォーカスが外れたときに確定し、フォーカスは移した先に残る。
        var before = host.Undo.UndoCount;
        var speedBox = host.NumberBox("Speed");
        var countBox = host.NumberBox("Count");
        speedBox.Focus();
        speedBox.Text = "1.5";
        countBox.Focus();
        Assert.Equal(1.5, host.Row("Speed").NumberValue);
        Assert.Equal(before + 1, host.Undo.UndoCount);
        Assert.Same(countBox, host.Focused);

        Assert.Equal(0, host.WindowKeys);
    });

    [Fact]
    public void KeysAreHandledOnlyOutsideTextBoxes() => StaTest.Run(() =>
    {
        using var host = new Host();
        var model = host.Model;
        var before = host.Undo.UndoCount;

        // (a) 対象が無くても受ける。
        Assert.True(host.PressKey(host.NodeList, Key.Delete).Handled);
        Assert.True(host.PressKey(host.NodeList, Key.F2).Handled);
        Assert.Equal(before, host.Undo.UndoCount);

        // (b)
        var idle = host.Node(Idle);
        model.SelectedNode = idle;
        Assert.True(host.PressKey(host.NodeList, Key.F2).Handled);
        Assert.True(idle.IsRenaming);

        // (c) 入力欄の中のキーは受けない。
        host.Pump();
        foreach (var box in new[] { FindVisual<TextBox>(host.Item(idle), box => Equals(box.Tag, "Rename")), host.NumberBox("Speed") })
        {
            // TextBox は Delete を自分で処理するので、そのままではパネルの判断が試されない。処理をやめさせて、キーをパネルまで届ける。
            box.InputBindings.Add(new KeyBinding(ApplicationCommands.NotACommand, Key.Delete, ModifierKeys.None));
            Assert.False(host.PressKey(box, Key.Delete).Handled);
            Assert.False(host.PressKey(box, Key.F2).Handled);
            Assert.Equal(before, host.Undo.UndoCount);
            Assert.True(idle.IsRenaming);
        }
        Assert.Equal(3, model.Document!.Data.States.Count);

        // (d) Esc は、遷移を作る途中だけ受ける。
        idle.IsRenaming = false;
        model.SelectedNode = idle;
        model.BeginTransition();
        Assert.True(host.PressKey(host.NodeList, Key.Escape).Handled);
        Assert.False(model.IsMakingTransition);
        Assert.False(host.PressKey(host.NodeList, Key.Escape).Handled);

        Assert.Equal(0, host.WindowKeys);
    });

    [Fact]
    public void DraggingANode_MovesItOnceOnRelease() => StaTest.Run(() =>
    {
        using var host = new Host();
        var model = host.Model;
        model.Viewport.ZoomAt(0, 0, 2 / model.Viewport.Zoom);
        var idle = host.Node(Idle);
        var before = host.Undo.UndoCount;

        // (a) 3 ピクセル未満は、クリック。
        var press = host.CenterOf(idle);
        host.Press(press);
        host.MoveTo(press + new Vector(2, 0));
        host.Release();
        Assert.Equal((300, 0), (idle.X, idle.Y));
        Assert.Equal(new GraphPosition(300, 0), host.StatePosition(Idle));
        Assert.Equal(before, host.Undo.UndoCount);
        Assert.Same(idle, model.SelectedNode);

        // (b) 動かしているあいだは、箱だけが動く。離したときに、文書を 1 回だけ変える。
        host.Press(press);
        host.MoveTo(press + new Vector(30, -20));
        host.MoveTo(press + new Vector(60, -40));
        Assert.Equal((330, -20), (idle.X, idle.Y));
        Assert.Equal(new GraphPosition(300, 0), host.StatePosition(Idle));
        Assert.Equal(before, host.Undo.UndoCount);
        host.Release();
        Assert.Equal(new GraphPosition(330, -20), host.StatePosition(Idle));
        Assert.Equal(before + 1, host.Undo.UndoCount);
        host.Undo.Undo();
        Assert.Equal(new GraphPosition(300, 0), host.StatePosition(Idle));
        Assert.Equal((300, 0), (idle.X, idle.Y));

        // (c) 離す前に捕まえが外れたら、戻す。
        press = host.CenterOf(idle);
        host.Press(press);
        host.MoveTo(press + new Vector(50, 50));
        host.Graph.RaiseEvent(new MouseEventArgs(Mouse.PrimaryDevice, 0) { RoutedEvent = Mouse.LostMouseCaptureEvent });
        Assert.Equal((300, 0), (idle.X, idle.Y));
        Assert.Equal(new GraphPosition(300, 0), host.StatePosition(Idle));
        Assert.Equal(before, host.Undo.UndoCount);
    });

    [Fact]
    public void PressingWhileMakingATransition() => StaTest.Run(() =>
    {
        using var host = new Host();
        var model = host.Model;
        var idle = host.Node(Idle);
        var transitions = host.TransitionCount;
        var empty = host.ToScreen(new GraphPosition(2000, 1000));

        void Begin()
        {
            model.SelectedNode = idle;
            model.BeginTransition();
            Assert.True(model.IsMakingTransition);
        }

        // (a) 何も無い所を左
        Begin();
        host.Press(empty);
        host.Release();
        Assert.False(model.IsMakingTransition);
        Assert.Null(model.SelectedNode);
        Assert.Null(model.SelectedEdge);

        // (b) 何も無い所を右。メニューから足した状態は、右で押した点に出る。
        Begin();
        host.Press(empty, MouseButton.Right);
        Assert.False(model.IsMakingTransition);
        Assert.Same(idle, model.SelectedNode);
        var create = Assert.Single(host.Graph.ContextMenu!.Items.OfType<MenuItem>());
        var states = model.Document!.Data.States.Count;
        Assert.Single(create.Items.OfType<MenuItem>()).RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
        Assert.Equal(states + 1, model.Document.Data.States.Count);
        Assert.Equal(model.Viewport.ToGraph(empty.X, empty.Y), model.Document.Data.States[^1].Position);

        // (c) 箱を右。行き先にはならない。
        Begin();
        var walk = host.Node(Walk);
        host.Press(host.CenterOf(walk), MouseButton.Right);
        Assert.False(model.IsMakingTransition);
        Assert.Same(walk, model.SelectedNode);

        // (d) 矢印を左
        Begin();
        var edge = model.Edges.Single(edge => edge.FileId == 201);
        host.Press(host.ToScreen(AnimatorGraphGeometry.Arrow(edge).Point));
        host.Release();
        Assert.False(model.IsMakingTransition);
        Assert.Equal(201, model.SelectedEdge?.FileId);

        Assert.Equal(transitions, host.TransitionCount);
    });

    [Fact]
    public void IntegerField_DropsTheDot() => StaTest.Run(() =>
    {
        using var host = new Host();
        foreach (var name in new[] { "Count", "Speed" })
        {
            var box = host.NumberBox(name);
            box.Focus();
            box.SelectAll();
            foreach (var character in "1.5")
            {
                TextCompositionManager.StartComposition(new TextComposition(InputManager.Current, box, character.ToString()));
            }
            host.PressKey(box, Key.Enter, Keyboard.PreviewKeyDownEvent);
        }
        Assert.Equal(15, host.Row("Count").NumberValue);
        Assert.Equal(1.5, host.Row("Speed").NumberValue);

        // 打った文字でなければ、小数も通す。値は切り捨てる。
        var count = host.NumberBox("Count");
        count.Text = "1.5";
        host.PressKey(count, Key.Enter, Keyboard.PreviewKeyDownEvent);
        Assert.Equal(1, host.Row("Count").NumberValue);
    });

    [Fact]
    public void WheelAndMiddleButton_ChangeTheViewport() => StaTest.Run(() =>
    {
        using var host = new Host();
        var model = host.Model;
        var viewport = model.Viewport;
        viewport.ZoomAt(0, 0, 1 / viewport.Zoom);
        model.SelectedNode = host.Node(Idle);
        var text = AnimatorControllerSerializer.Write(model.Document!);
        var before = host.Undo.UndoCount;
        var point = new Point(200, 100);
        var under = viewport.ToGraph(point.X, point.Y);

        void AssertUnchanged()
        {
            Assert.Equal(text, AnimatorControllerSerializer.Write(model.Document!));
            Assert.Equal(before, host.Undo.UndoCount);
            Assert.Same(host.Node(Idle), model.SelectedNode);
        }

        // (a)
        host.Wheel(point, 120);
        Assert.Equal(1.1, viewport.Zoom, 4);
        host.Wheel(point, -240);
        Assert.Equal(1 / 1.1, viewport.Zoom, 4);
        Assert.Equal(under.X, viewport.ToGraph(point.X, point.Y).X, 0.01);
        Assert.Equal(under.Y, viewport.ToGraph(point.X, point.Y).Y, 0.01);
        AssertUnchanged();

        // (b)
        var (offsetX, offsetY) = (viewport.OffsetX, viewport.OffsetY);
        host.Press(point, MouseButton.Middle);
        host.MoveTo(point + new Vector(30, -20));
        Assert.Equal(offsetX + 30, viewport.OffsetX, 6);
        Assert.Equal(offsetY - 20, viewport.OffsetY, 6);
        host.Release(MouseButton.Middle);
        host.MoveTo(point + new Vector(100, 100));
        Assert.Equal(offsetX + 30, viewport.OffsetX, 6);
        Assert.Equal(offsetY - 20, viewport.OffsetY, 6);
        AssertUnchanged();
    });

    [Fact]
    public void Highlight_IsDrawnBesideTheSelection() => StaTest.Run(() =>
    {
        using var host = new Host();
        var idle = host.Item(host.Node(Idle));
        var walk = host.Item(host.Node(Walk));
        var playing = host.Play();
        host.Model.SelectedNode = host.Node(Idle);
        host.Receive(playing with
        {
            CurrentState = Idle,
            CurrentProgress = 0.25f,
            NextState = Walk,
            NextProgress = 0.5f,
            Transition = 201,
            Weight = 0.5f,
        });

        var highlight = Part<Border>(idle, "Highlight");
        Assert.Equal(Visibility.Visible, highlight.Visibility);
        Assert.Equal(new Thickness(3), highlight.BorderThickness);
        Assert.Same(host.Window.FindResource("AnimatorActiveBrush"), highlight.BorderBrush);
        var box = Part<Border>(idle, "Box");
        Assert.Equal(new Thickness(2), box.BorderThickness);
        Assert.Same(host.Window.FindResource("TextColorBrush"), box.BorderBrush);
        // 強調の枠は、選択の枠の外側に出る。
        Assert.Equal(new Point(-3, -3), highlight.TranslatePoint(new Point(0, 0), box));
        Assert.Equal(new Size(box.ActualWidth + 6, box.ActualHeight + 6), highlight.RenderSize);
        var bar = Part<Rectangle>(idle, "ProgressBar");
        Assert.Equal(Visibility.Visible, bar.Visibility);
        Assert.Equal((50, 4), (bar.ActualWidth, bar.ActualHeight));

        var next = Part<Border>(walk, "Highlight");
        Assert.Equal(Visibility.Visible, next.Visibility);
        Assert.Same(host.Window.FindResource("AnimatorNextBrush"), next.BorderBrush);

        host.Stop();
        foreach (var item in new[] { idle, walk })
        {
            Assert.Equal(Visibility.Collapsed, Part<Border>(item, "Highlight").Visibility);
            Assert.Equal(Visibility.Collapsed, Part<Rectangle>(item, "ProgressBar").Visibility);
        }
    });

    [Fact]
    public void TypingWhilePlaying_SendsTheTypedValue() => StaTest.Run(() =>
    {
        using var host = new Host();
        var addButton = FindVisual<Button>(host.Window, button => button.Name == "AddParameterButton");
        Assert.True(addButton.IsEnabled);
        var playing = host.Play();

        void ReceiveSpeed(JsonNode? value)
        {
            host.Receive(playing with
            {
                CurrentState = Idle,
                Parameters = [new AnimatorParameterEntry { Name = "Speed", Value = value }],
            });
        }

        void Type(TextBox target, string text)
        {
            target.SelectAll();
            TextCompositionManager.StartComposition(new TextComposition(InputManager.Current, target, text));
        }

        ReceiveSpeed(JsonValue.Create(1.0));
        Assert.False(addButton.IsEnabled);
        var box = host.NumberBox("Speed");
        Assert.Equal("1", box.Text);
        // 受けた値に無い行は、書けない。
        Assert.False(host.NumberBox("Count").IsEnabled);

        box.Focus();
        Type(box, "5");
        ReceiveSpeed(JsonValue.Create(2.0));
        Assert.Equal("5", box.Text);

        host.PressKey(box, Key.Enter, Keyboard.PreviewKeyDownEvent);
        host.Pump();
        var sent = Assert.Single(host.Channel.Sent<SetAnimatorParameter>());
        Assert.Equal(("Speed", "5"), (sent.Name, sent.Value!.ToJsonString()));
        Assert.Same(host.ParameterList.ItemContainerGenerator.ContainerFromItem(host.Row("Speed")), host.Focused);

        ReceiveSpeed(null);
        Assert.Equal("—", box.Text);

        box.Focus();
        Type(box, "7");
        Assert.Equal("7", box.Text);
        host.Stop();
        host.ParameterList.Focus();
        host.Pump();
        Assert.Equal(0.5, host.Row("Speed").NumberValue);
        Assert.Equal("0.5", box.Text);
        Assert.Equal(0, host.Undo.UndoCount);
        Assert.Single(host.Channel.Sent<SetAnimatorParameter>());
        Assert.True(addButton.IsEnabled);
    });

    private static T Part<T>(Control item, string name)
        where T : FrameworkElement
    {
        return Assert.IsType<T>(item.Template.FindName(name, item));
    }

    private static AnimatorControllerData Sample()
    {
        return new AnimatorControllerData
        {
            Parameters =
            [
                new AnimatorParameterData { Name = "Speed", Type = AnimatorParameterType.Float, DefaultFloat = 0.5f },
                new AnimatorParameterData { Name = "Count", Type = AnimatorParameterType.Int, DefaultInt = 2 },
            ],
            States =
            [
                new AnimatorStateData
                {
                    FileId = Idle,
                    Name = "Idle",
                    Position = new GraphPosition(300, 0),
                    Transitions = [new AnimatorTransitionData { FileId = 201, Destination = Walk }],
                },
                new AnimatorStateData { FileId = Walk, Name = "Walk Fast", Position = new GraphPosition(300, 100) },
                new AnimatorStateData { FileId = 103, Name = "Empty", Position = new GraphPosition(300, 200) },
            ],
            DefaultState = Walk,
            AnyStatePosition = new GraphPosition(10, 20),
            EntryPosition = new GraphPosition(30, 40),
            ExitPosition = new GraphPosition(500, 60),
        };
    }

    private static T FindVisual<T>(DependencyObject root, Func<T, bool> predicate)
        where T : DependencyObject
    {
        var pending = new Stack<DependencyObject>();
        pending.Push(root);
        while (pending.Count > 0)
        {
            var node = pending.Pop();
            if (node is T match && predicate(match))
            {
                return match;
            }
            for (var index = VisualTreeHelper.GetChildrenCount(node) - 1; index >= 0; --index)
            {
                pending.Push(VisualTreeHelper.GetChild(node, index));
            }
        }
        throw new InvalidOperationException($"{typeof(T).Name} が見つからない");
    }

    /// <summary>AnimatorPanel だけの窓。本番と同じ Delete と F2 の割り当てを窓に足し、届いた数を数える。</summary>
    internal sealed class Host : IDisposable
    {
        private const string Hero = "Assets/Hero.controller";
        private const string HeroGuid = "11111111111111111111111111111111";

        private readonly TempFolder _folder = TempFolder.Create();
        private readonly AnimatorPanel _panel;
        private readonly SceneDocument _scene = new();
        private readonly SelectionService _entities = new();
        private readonly PlaybackViewModel _playback;
        private readonly AnimatorLiveState _live;
        private Point _pointer;

        public Host(AnimatorControllerData? data = null)
        {
            ThemeBrushTests.EnsureApplication();
            var path = Path.Combine(_folder.Path, Hero);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllText(path, AnimatorControllerSerializer.Write(new AnimatorControllerDocument(path, data ?? Sample())));
            var selection = new AssetSelectionService();
            var documents = new OpenAssetDocuments(new DirtyAssetTracker(), new FakeRuntimeChannel(connected: true), null, null);
            _playback = new PlaybackViewModel(Channel);
            _live = new AnimatorLiveState(Channel, _playback);
            Model = new AnimatorWindowViewModel(
                documents, Undo, selection, relative => Path.Combine(_folder.Path, relative), _entities, null, _ => { },
                _scene, guid => guid == HeroGuid ? Hero : null, _live);
            selection.Select(Hero);
            _panel = new AnimatorPanel { DataContext = Model, PointerPosition = (_, _) => _pointer };
            Window = new Window
            {
                Content = _panel,
                WindowStartupLocation = WindowStartupLocation.Manual,
                Left = -32000,
                Top = -32000,
                Width = 940,
                Height = 400,
                ShowActivated = false,
                ShowInTaskbar = false,
            };
            foreach (var key in new[] { Key.Delete, Key.F2 })
            {
                Window.InputBindings.Add(new InputBinding(new RelayCommand(() => ++WindowKeys), new PlainKeyGesture(key)));
            }
            ThemeResources.Load(Window.Resources);
            Window.Show();
            Pump();
            Graph = (Border)_panel.FindName("GraphHost");
            NodeList = (ListBox)_panel.FindName("NodeList");
            ParameterList = (ListBox)_panel.FindName("ParameterList");
        }

        public AnimatorWindowViewModel Model { get; }

        public UndoStack Undo { get; } = new();

        /// <summary>再生の状態と値の窓口。<see cref="Play"/> までは、つながっていない。</summary>
        public FakeRuntimeChannel Channel { get; } = new();

        public Window Window { get; }

        public Border Graph { get; }

        public ListBox NodeList { get; }

        public ListBox ParameterList { get; }

        public int WindowKeys { get; private set; }

        public IInputElement? Focused => FocusManager.GetFocusedElement(Window);

        public int TransitionCount
        {
            get
            {
                var data = Model.Document!.Data;
                return data.States.Sum(state => state.Transitions.Count) + data.AnyStateTransitions.Count + data.EntryTransitions.Count;
            }
        }

        /// <summary>Hero を指す Animator のエンティティを選び、再生中にする。返すのは、そのエンティティの値の元。</summary>
        public AnimatorStateChanged Play()
        {
            var animator = new ComponentData("Animator");
            animator.Set("controller", new JsonObject { ["guid"] = HeroGuid });
            var entity = _scene.CreateEntity(EntityId.NewId(), null, 0, [animator]);
            _entities.Set([entity.Id], entity.Id);
            Channel.RaiseConnected();
            _playback.OnPlayStateChanged(PlaybackViewModel.Playing);
            Pump();
            return new AnimatorStateChanged { Entity = entity.Id.ToString(), Controller = HeroGuid };
        }

        public void Receive(AnimatorStateChanged message)
        {
            _live.Receive(message);
            Pump();
        }

        public void Stop()
        {
            _playback.OnPlayStateChanged(PlaybackViewModel.Stopped);
            Pump();
        }

        public void Pump()
        {
            Window.UpdateLayout();
            Window.Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
            Window.UpdateLayout();
        }

        public AnimatorNodeViewModel Node(long fileId) => Model.Nodes.Single(node => node.Kind == AnimatorNodeKind.State && node.FileId == fileId);

        public AnimatorParameterRowViewModel Row(string name) => Model.Parameters.Single(row => row.Name == name);

        public ListBoxItem Item(AnimatorNodeViewModel node) => (ListBoxItem)NodeList.ItemContainerGenerator.ContainerFromItem(node);

        public TextBox NumberBox(string name)
        {
            var item = (ListBoxItem)ParameterList.ItemContainerGenerator.ContainerFromItem(Row(name));
            return FindVisual<TextBox>(item, box => Equals(box.Tag, "Number"));
        }

        public GraphPosition StatePosition(long fileId) => Model.Document!.Data.States.Single(state => state.FileId == fileId).Position;

        /// <summary>図の点を、図の外の枠の点に直す。</summary>
        public Point ToScreen(GraphPosition point)
        {
            var viewport = Model.Viewport;
            return new Point((point.X * viewport.Zoom) + viewport.OffsetX, (point.Y * viewport.Zoom) + viewport.OffsetY);
        }

        public Point CenterOf(AnimatorNodeViewModel node)
        {
            return ToScreen(new GraphPosition((float)(node.X + (node.Width / 2)), (float)(node.Y + (node.Height / 2))));
        }

        /// <summary>図の外の枠の点にある箱。箱が無いか、図の外で切られていれば null。</summary>
        public AnimatorNodeViewModel? NodeUnder(Point point)
        {
            var hit = _panel.InputHitTest(Graph.TranslatePoint(point, _panel)) as DependencyObject;
            while (hit is not null and not ListBoxItem)
            {
                hit = VisualTreeHelper.GetParent(hit);
            }
            return (hit as ListBoxItem)?.DataContext as AnimatorNodeViewModel;
        }

        public KeyEventArgs PressKey(UIElement target, Key key, RoutedEvent? routedEvent = null)
        {
            var e = new KeyEventArgs(Keyboard.PrimaryDevice, PresentationSource.FromVisual(Window)!, 0, key)
            {
                RoutedEvent = routedEvent ?? Keyboard.KeyDownEvent,
            };
            target.RaiseEvent(e);
            return e;
        }

        public void Press(Point point, MouseButton button = MouseButton.Left)
        {
            _pointer = point;
            Graph.RaiseEvent(new MouseButtonEventArgs(Mouse.PrimaryDevice, 0, button) { RoutedEvent = Mouse.PreviewMouseDownEvent });
        }

        public void MoveTo(Point point)
        {
            _pointer = point;
            Graph.RaiseEvent(new MouseEventArgs(Mouse.PrimaryDevice, 0) { RoutedEvent = Mouse.PreviewMouseMoveEvent });
        }

        public void Release(MouseButton button = MouseButton.Left)
        {
            Graph.RaiseEvent(new MouseButtonEventArgs(Mouse.PrimaryDevice, 0, button) { RoutedEvent = Mouse.PreviewMouseUpEvent });
        }

        public void Wheel(Point point, int delta)
        {
            _pointer = point;
            Graph.RaiseEvent(new MouseWheelEventArgs(Mouse.PrimaryDevice, 0, delta) { RoutedEvent = Mouse.PreviewMouseWheelEvent });
        }

        public void Dispose()
        {
            Window.Close();
            Model.Dispose();
            _live.Dispose();
            _folder.Dispose();
        }
    }
}
