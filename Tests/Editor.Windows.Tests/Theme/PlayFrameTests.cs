using System.Windows;
using System.Windows.Media;
using System.Windows.Threading;
using AvalonDock;
using AvalonDock.Layout;
using SDEngine.Editor.Core.GameView;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.GameView;
using SDEngine.Editor.SceneView;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Themes;
using SDEngine.Editor.Windows.Tests.Shell;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Theme;

/// <summary>Scene View と Game View の枠が、再生中と一時停止中だけ選択の青になる。画素は見ない。</summary>
[Collection(PlayTintBrushTests.AvalonDockThemeCollection)]
public sealed class PlayFrameTests
{
    private static readonly Color SelectionBlue = Color.FromRgb(0x2C, 0x5D, 0x87);
    private static readonly Color Border = Color.FromRgb(0x1A, 0x1A, 0x1A); // BorderColorBrush の色

    // 停止中も枠の場所を空けておくので、再生の状態が変わっても映像の大きさは変わらない
    [Theory]
    [InlineData(PanelIds.Scene)]
    [InlineData(PanelIds.Game)]
    public void FrameFollowsPlayStateWithoutResizingTheView(string id) => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var channel = new FakeRuntimeChannel(connected: true);
        var playback = new PlaybackViewModel(channel);
        var panel = CreatePanel(id, channel, playback);
        var window = ShowOffScreen(panel);
        try
        {
            channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));
            Pump();
            Assert.Single(channel.Sent<ViewAttach>()); // これが無いと、ViewResize はいつも 0 件になる
            channel.Clear();
            var host = (RuntimeViewHost)panel.FindName("Host");
            var size = (host.ActualWidth, host.ActualHeight);
            Assert.True(size.ActualWidth > 0 && size.ActualHeight > 0);
            AssertFrame(panel, Border);

            foreach (var (state, color) in new[]
                { ("playing", SelectionBlue), ("paused", SelectionBlue), ("stopped", Border) })
            {
                playback.OnPlayStateChanged(state);
                Pump(); // ViewResize は Render の優先度で遅れて送られる
                AssertFrame(panel, color);
                Assert.Equal(size, (host.ActualWidth, host.ActualHeight));
                Assert.Empty(channel.Sent<ViewResize>());
            }

            // 同じ準備で、大きさが変われば ViewResize が数えられることを確かめる
            window.Width += 60;
            Pump();
            Assert.NotEmpty(channel.Sent<ViewResize>());
        }
        finally
        {
            window.Close();
        }
    });

    [Theory]
    [InlineData(PanelIds.Scene)]
    [InlineData(PanelIds.Game)]
    public void FloatingPanelFrameFollowsPlayState(string id) => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var channel = new FakeRuntimeChannel(connected: true);
        var playback = new PlaybackViewModel(channel);
        var manager = new DockingManager { Layout = new LayoutRoot() };
        ThemeResources.ApplyTo(manager);
        var window = ShowOffScreen(manager);
        try
        {
            var panel = CreatePanel(id, channel, playback);
            var anchorable = new LayoutAnchorable { ContentId = id, Title = id, Content = panel };
            anchorable.AddToLayout(manager, AnchorableShowStrategy.Right);
            anchorable.Float();
            Pump();
            // 中身が別の HWND に移っている。枠は、パネルの FindName で探す（窓の木を辿らない）
            Assert.Single(manager.FloatingWindows);
            var source = PresentationSource.FromVisual(panel);
            Assert.NotNull(source);
            Assert.NotSame(PresentationSource.FromVisual(window), source);

            AssertFrame(panel, Border);
            playback.OnPlayStateChanged("playing");
            Pump();
            AssertFrame(panel, SelectionBlue);
            playback.OnPlayStateChanged("stopped");
            Pump();
            AssertFrame(panel, Border);
        }
        finally
        {
            window.Close();
        }
    });

    [Theory]
    [InlineData(PanelIds.Scene, "playing")]
    [InlineData(PanelIds.Scene, "paused")]
    [InlineData(PanelIds.Game, "playing")]
    [InlineData(PanelIds.Game, "paused")]
    public void DisconnectRestoresTheStoppedFrame(string id, string state) => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var channel = new FakeRuntimeChannel(connected: true);
        // IRuntimeChannel を受けるコンストラクタだけが、Disconnected を購読する
        var playback = new PlaybackViewModel(channel);
        var panel = CreatePanel(id, channel, playback);
        var window = ShowOffScreen(panel);
        try
        {
            playback.OnPlayStateChanged(state);
            Pump();
            AssertFrame(panel, SelectionBlue);
            channel.RaiseDisconnected();
            Pump();
            AssertFrame(panel, Border);
        }
        finally
        {
            window.Close();
        }
    });

    // MainWindow が、2 つの ViewModel に playback を渡している
    [Theory]
    [InlineData(PanelIds.Scene)]
    [InlineData(PanelIds.Game)]
    public void MainWindowConnectsPlaybackToBothViews(string id) => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        var manager = host.FindByAutomationId<DockingManager>("DockManager");
        var content = manager.Layout.Descendents().OfType<LayoutContent>().Single(item => item.ContentId == id);
        content.IsActive = true; // 選ばれていないタブの中身は、画面の木に入らない
        Pump();
        var panel = Assert.IsAssignableFrom<FrameworkElement>(content.Content);
        var toolbar = Assert.IsType<MainWindowViewModel>(host.Window.DataContext).Toolbar;
        var playback = Assert.IsType<PlaybackViewModel>(toolbar.Playback);

        AssertFrame(panel, Border);
        playback.OnPlayStateChanged("playing");
        Pump();
        AssertFrame(panel, SelectionBlue);
    });

    private static void AssertFrame(FrameworkElement panel, Color expected)
    {
        var frame = Assert.IsType<System.Windows.Controls.Border>(panel.FindName("PlayFrame"));
        Assert.Equal(expected, Assert.IsType<SolidColorBrush>(frame.BorderBrush).Color);
        Assert.Equal(new Thickness(3), frame.BorderThickness);
    }

    private static FrameworkElement CreatePanel(string id, FakeRuntimeChannel channel, PlaybackViewModel playback) =>
        id == PanelIds.Scene
            ? new SceneViewPanel { DataContext = new SceneViewViewModel(new SelectionService(), channel) { Playback = playback } }
            : new GameViewPanel { DataContext = new GameViewViewModel(channel) { Playback = playback } };

    private static Window ShowOffScreen(UIElement content)
    {
        var window = new Window
        {
            Content = content,
            Width = 600,
            Height = 400,
            WindowStartupLocation = WindowStartupLocation.Manual,
            Left = -32000,
            Top = -32000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        window.Show();
        window.UpdateLayout();
        return window;
    }

    private static void Pump() => Dispatcher.CurrentDispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
}
