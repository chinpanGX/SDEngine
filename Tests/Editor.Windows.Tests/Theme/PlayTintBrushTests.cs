using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using AvalonDock;
using AvalonDock.Controls;
using AvalonDock.Layout;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Themes;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Theme;

/// <summary>再生中に重ねる色の層と、再生と一時停止のボタンの塗りが、テーマのブラシに解決される。画素は見ない。</summary>
[Collection(AvalonDockThemeCollection)]
public sealed class PlayTintBrushTests
{
    /// <summary>AvalonDock のテーマを読むテストのクラスに付ける。AvalonDock はテーマの読み込みで static の辞書に書くので、並行して読むと壊れる。</summary>
    internal const string AvalonDockThemeCollection = "AvalonDockTheme";

    private const string TintBrushKey = "PlaymodeTintBrush";
    private const string SelectionBrushKey = "SelectionBackgroundBrush";

    [Fact]
    public void TintLayerMultipliesByCCCCCCWhilePlaying() => StaTest.Run(() =>
    {
        using var host = new TintHost();
        Assert.Equal(Visibility.Collapsed, host.Layer.Visibility);

        host.Playback.OnPlayStateChanged("playing");
        Assert.Equal(Visibility.Visible, host.Layer.Visibility);
        // 層は入力を通す（ボタン、ドラッグ＆ドロップを止めない）。
        Assert.False(host.Layer.IsHitTestVisible);
        var brush = Assert.IsType<SolidColorBrush>(host.Theme[TintBrushKey]);
        Assert.Same(brush, host.Layer.Background);
        Assert.Equal(host.Theme["PlaymodeTint"], brush.Color);
        foreach (var under in new[] { Colors.White, Color.FromRgb(0x38, 0x38, 0x38), Color.FromRgb(0x2C, 0x5D, 0x87) })
        {
            AssertMultiplyByCC(under, brush.Color);
        }

        host.Playback.OnPlayStateChanged("paused");
        Assert.Equal(Visibility.Visible, host.Layer.Visibility);
        host.Playback.OnPlayStateChanged("stopped");
        Assert.Equal(Visibility.Collapsed, host.Layer.Visibility);
    });

    [Fact]
    public void FloatingPanelsGetTheSameLayer() => StaTest.Run(() =>
    {
        using var host = new TintHost();
        // 層をつなぐ前から浮いているパネルと、つないだあとに浮かせたパネルの両方。
        host.FloatNewPanel("before");
        host.Layer.AttachToDocking(host.Manager);
        host.FloatNewPanel("after");
        var windows = host.Manager.FloatingWindows.ToList();
        Assert.Equal(2, windows.Count);
        var tints = windows.Select(FindFloatingTint).ToList();
        // タイトルバーと枠には、ウィンドウのテンプレートの側の層が 1 つずつ重なる。
        var chromes = windows.Select(window => Assert.Single(Descendants(window).OfType<PlayTintLayer>())).ToList();
        Assert.All(tints, tint => Assert.Equal(Visibility.Collapsed, tint.Visibility));
        Assert.All(chromes, chrome => Assert.Equal(Visibility.Collapsed, chrome.Visibility));

        host.Playback.OnPlayStateChanged("playing");
        Assert.All(tints, tint =>
        {
            Assert.Equal(Visibility.Visible, tint.Visibility);
            Assert.False(tint.IsHitTestVisible);
            Assert.Same(host.Theme[TintBrushKey], tint.Background);
        });
        Assert.All(chromes, chrome => AssertFollowerShown(host, chrome));

        host.Playback.OnPlayStateChanged("stopped");
        Assert.All(tints, tint => Assert.Equal(Visibility.Collapsed, tint.Visibility));
        Assert.All(chromes, chrome => Assert.Equal(Visibility.Collapsed, chrome.Visibility));
    });

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void AutoHiddenPanelGetsTheSameLayerWhenOpened(bool attachBeforeShow) => StaTest.Run(() =>
    {
        // メインウィンドウは、DockingManager のテンプレートが当たる前に層をつなぐ。あとからつないでも同じ。
        using var host = new TintHost(attachBeforeShow);
        if (!attachBeforeShow)
        {
            host.Layer.AttachToDocking(host.Manager);
        }

        var first = host.AutoHideNewPanel("first");
        var second = host.AutoHideNewPanel("second");
        host.Playback.OnPlayStateChanged("playing");

        // 開くたびに中身が作り直されるので、開き直しても、別のパネルを開いても、層は 1 つ重なる。
        foreach (var panel in new[] { first, second, first })
        {
            host.OpenAutoHidden(panel);
            Assert.Same(panel, host.Manager.AutoHideWindow.Model);
            AssertFollowerShown(host, FindAutoHideTint(host.Manager));
        }

        host.Playback.OnPlayStateChanged("stopped");
        Assert.Equal(Visibility.Collapsed, FindAutoHideTint(host.Manager).Visibility);
    });

    [Fact]
    public void ModalDialogHasNoLayer() => StaTest.Run(() =>
    {
        using var host = new TintHost();
        host.Layer.AttachToDocking(host.Manager);
        host.Playback.OnPlayStateChanged("playing");
        // エディタのモーダルのダイアログと同じ形（メインウィンドウを Owner にした Window を ShowDialog で出す）。
        var dialog = new Window
        {
            Owner = host.Window,
            Content = new TextBlock { Text = "dialog" },
            Width = 240,
            Height = 120,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        var tints = -1;
        dialog.Dispatcher.BeginInvoke(
            () =>
            {
                tints = Descendants(dialog).Count(visual => visual is PlayTintLayer or PlayTintAdorner);
                dialog.Close();
            },
            DispatcherPriority.ApplicationIdle);
        dialog.ShowDialog();
        Assert.Equal(0, tints);
        // 同じ探し方で、メインウィンドウの層は見つかる。
        Assert.Single(Descendants(host.Window).OfType<PlayTintLayer>());
    });

    [Fact]
    public void HighlightedToolButtonResolvesToTheSelectionBlue() => StaTest.Run(() =>
    {
        using var host = new TintHost();
        var blue = Assert.IsType<SolidColorBrush>(host.Theme[SelectionBrushKey]);
        Assert.Equal(Color.FromRgb(0x2C, 0x5D, 0x87), blue.Color);
        AssertHighlight(host.PlayButton, blue, expected: false);
        AssertHighlight(host.PauseButton, blue, expected: false);

        host.Playback.OnPlayStateChanged("playing");
        AssertHighlight(host.PlayButton, blue, expected: true);
        AssertHighlight(host.PauseButton, blue, expected: false);

        host.Playback.OnPlayStateChanged("paused");
        AssertHighlight(host.PlayButton, blue, expected: false);
        AssertHighlight(host.PauseButton, blue, expected: true);

        host.Playback.OnPlayStateChanged("stopped");
        AssertHighlight(host.PlayButton, blue, expected: false);
        AssertHighlight(host.PauseButton, blue, expected: false);
    });

    private static void AssertHighlight(Button button, Brush blue, bool expected)
    {
        if (expected)
        {
            Assert.Same(blue, button.Background);
            Assert.Equal(ToolHighlight.StatusText, AutomationProperties.GetItemStatus(button));
        }
        else
        {
            Assert.NotSame(blue, button.Background);
            Assert.Equal(string.Empty, AutomationProperties.GetItemStatus(button));
        }
    }

    // 層を重ねた色（通常のアルファ合成）が、#CCCCCC の乗算（各色の 204/255 倍）と 1/255 以内で合う。
    private static void AssertMultiplyByCC(Color under, Color tint)
    {
        foreach (var (below, above) in new[] { (under.R, tint.R), (under.G, tint.G), (under.B, tint.B) })
        {
            var blended = ((above * tint.A) + (below * (255 - tint.A))) / 255.0;
            Assert.InRange(blended - (below * 0xCC / 255.0), -1.0, 1.0);
        }
    }

    private static void AssertFollowerShown(TintHost host, PlayTintLayer follower)
    {
        Assert.Equal(Visibility.Visible, follower.Visibility);
        Assert.False(follower.IsHitTestVisible);
        Assert.Same(host.Theme[TintBrushKey], follower.Background);
    }

    // 自動で隠れるパネルを開いた窓も、別の HWND。その中の木から層を探す。
    private static PlayTintLayer FindAutoHideTint(DockingManager manager)
    {
        var source = HwndSource.FromHwnd(manager.AutoHideWindow.Handle);
        Assert.NotNull(source);
        return Assert.Single(Descendants(source.RootVisual).OfType<PlayTintLayer>());
    }

    // 浮いたウィンドウの中身は、別の HWND（HwndHost）の中にある。その HWND の中の木から層を探す。
    private static PlayTintAdorner FindFloatingTint(LayoutFloatingWindowControl window)
    {
        var content = Assert.IsAssignableFrom<HwndHost>(window.Content);
        var source = HwndSource.FromHwnd(content.Handle);
        Assert.NotNull(source);
        return Assert.Single(Descendants(source.RootVisual).OfType<PlayTintAdorner>());
    }

    private static IEnumerable<DependencyObject> Descendants(DependencyObject root)
    {
        for (var i = 0; i < VisualTreeHelper.GetChildrenCount(root); i++)
        {
            var child = VisualTreeHelper.GetChild(root, i);
            yield return child;
            foreach (var below in Descendants(child))
            {
                yield return below;
            }
        }
    }

    /// <summary>テーマを当てた窓に、メインウィンドウと同じ重ね方（中身の上に層）で、ドッキングと再生のボタンを置く。</summary>
    private sealed class TintHost : IDisposable
    {
        public TintHost(bool attachBeforeShow = false)
        {
            ThemeBrushTests.EnsureApplication();
            ThemeResources.Load(Theme);
            ThemeResources.ApplyTo(Manager);
            Manager.Layout = new LayoutRoot();
            Layer.SetBinding(PlayTintLayer.IsActiveProperty, new Binding(nameof(PlaybackViewModel.IsPlayTintVisible)) { Source = Playback });
            PlayButton = MakeToolButton(nameof(PlaybackViewModel.IsPlayHighlighted));
            PauseButton = MakeToolButton(nameof(PlaybackViewModel.IsPauseHighlighted));

            var content = new DockPanel();
            foreach (var button in new[] { PlayButton, PauseButton })
            {
                DockPanel.SetDock(button, Dock.Top);
                content.Children.Add(button);
            }
            content.Children.Add(Manager);
            var root = new Grid();
            root.Children.Add(content);
            root.Children.Add(Layer);
            Window = new Window { Content = root, Width = 600, Height = 400, ShowActivated = false, ShowInTaskbar = false };
            Window.Resources.MergedDictionaries.Add(Theme);
            if (attachBeforeShow)
            {
                Layer.AttachToDocking(Manager);
            }
            Window.Show();
            Window.UpdateLayout();
        }

        public ResourceDictionary Theme { get; } = [];

        public PlaybackViewModel Playback { get; } = new(_ => { });

        public PlayTintLayer Layer { get; } = new();

        public DockingManager Manager { get; } = new();

        public Button PlayButton { get; }

        public Button PauseButton { get; }

        public Window Window { get; }

        /// <summary>パネルを足して浮かせ、浮いたウィンドウが出るまでメッセージを回す。</summary>
        public void FloatNewPanel(string id)
        {
            var panel = new LayoutAnchorable { ContentId = id, Title = id, Content = new TextBlock { Text = id } };
            panel.AddToLayout(Manager, AnchorableShowStrategy.Right);
            panel.Float();
            Window.Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
        }

        /// <summary>パネルを足して、自動で隠れる状態（端のタブ）にする。</summary>
        public LayoutAnchorable AutoHideNewPanel(string id)
        {
            var panel = new LayoutAnchorable { ContentId = id, Title = id, Content = new TextBlock { Text = id } };
            panel.AddToLayout(Manager, AnchorableShowStrategy.Left);
            Pump();
            panel.ToggleAutoHide();
            Pump();
            return panel;
        }

        /// <summary>自動で隠れるパネルを開く（端のタブを選んだときと同じ）。</summary>
        public void OpenAutoHidden(LayoutAnchorable panel)
        {
            panel.IsActive = true;
            Pump();
        }

        public void Dispose() => Window.Close();

        private void Pump() => Window.Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);

        private Button MakeToolButton(string highlightProperty)
        {
            var button = new Button { Style = (Style)Theme[ToolBar.ButtonStyleKey] };
            button.SetBinding(ToolHighlight.IsOnProperty, new Binding(highlightProperty) { Source = Playback });
            return button;
        }
    }
}
