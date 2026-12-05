using System.ComponentModel;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Documents;
using System.Windows.Interop;
using System.Windows.Media;
using AvalonDock;
using AvalonDock.Controls;

namespace SDEngine.Editor.Themes;

/// <summary>
/// 再生中に、ウィンドウの中身の上に重ねる色の層。テーマの Playmode tint で塗り、入力は通す。
/// メインウィンドウの中身の一番上に置く。浮いたパネルと、自動で隠れるパネルには <see cref="AttachToDocking"/> で同じ色を重ねる。
/// </summary>
public sealed class PlayTintLayer : Border
{
    public static readonly DependencyProperty IsActiveProperty = DependencyProperty.Register(
        nameof(IsActive),
        typeof(bool),
        typeof(PlayTintLayer),
        new PropertyMetadata(false, (layer, e) => ((PlayTintLayer)layer).Visibility = (bool)e.NewValue ? Visibility.Visible : Visibility.Collapsed));

    public PlayTintLayer()
    {
        IsHitTestVisible = false;
        Visibility = Visibility.Collapsed;
        SetResourceReference(BackgroundProperty, "PlaymodeTintBrush");
    }

    /// <summary>色を重ねるかどうか（再生中と一時停止中に true）。</summary>
    public bool IsActive
    {
        get => (bool)GetValue(IsActiveProperty);
        set => SetValue(IsActiveProperty, value);
    }

    /// <summary>浮いたパネル（今あるものと、これから浮くもの）と、自動で隠れるパネルを開いた中身に、この層と同じ色を重ねる。</summary>
    public void AttachToDocking(DockingManager manager)
    {
        manager.LayoutFloatingWindowControlCreated += (_, e) => Cover(e.LayoutFloatingWindowControl);
        foreach (var window in manager.FloatingWindows)
        {
            Cover(window);
        }

        // 自動で隠れるパネルの窓は、DockingManager のテンプレートを当てるたびに作り直される。
        Watch(DockingManager.AutoHideWindowProperty, manager, () => CoverAutoHide(manager.AutoHideWindow));
        CoverAutoHide(manager.AutoHideWindow);
    }

    private static void Watch(DependencyProperty property, DependencyObject owner, Action changed) =>
        DependencyPropertyDescriptor.FromProperty(property, owner.GetType()).AddValueChanged(owner, (_, _) => changed());

    private void Cover(LayoutFloatingWindowControl window)
    {
        if (window.IsLoaded)
        {
            CoverFloating(window);
        }
        else
        {
            window.Loaded += (_, _) => CoverFloating(window);
        }
    }

    // 浮いたウィンドウの中身は、別の HWND（HwndHost）の中に描かれる。ウィンドウのテンプレートに置いた層は、
    // その HWND の下に隠れてタイトルバーと枠にだけ見えるので、中身には HWND の中の装飾の層（AdornerLayer）で重ねる。
    private void CoverFloating(LayoutFloatingWindowControl window)
    {
        if (VisualTreeHelper.GetChildrenCount(window) > 0)
        {
            AddFollower(VisualTreeHelper.GetChild(window, 0) as Panel);
        }

        if (window.Content is not HwndHost host || host.Handle == IntPtr.Zero)
        {
            return;
        }

        if (HwndSource.FromHwnd(host.Handle)?.RootVisual is not Decorator { Child: AdornerDecorator { Child: { } content } decorator })
        {
            return;
        }

        if (decorator.AdornerLayer.GetAdorners(content)?.OfType<PlayTintAdorner>().Any() == true)
        {
            return;
        }

        decorator.AdornerLayer.Add(new PlayTintAdorner(content, this));
    }

    // 自動で隠れるパネルの窓も別の HWND で、メインウィンドウの層の上に出る。中身は、開くたびに作り直される Grid。
    // 装飾の層が無いので、開いたときに、その Grid の一番上に層を足す。
    private void CoverAutoHide(LayoutAutoHideWindowControl? window)
    {
        if (window is null || LogicalTreeHelper.GetChildren(window).OfType<ContentPresenter>().FirstOrDefault() is not { } presenter)
        {
            return;
        }

        Watch(ContentPresenter.ContentProperty, presenter, () => AddFollower(presenter.Content as Panel));
        AddFollower(presenter.Content as Panel);
    }

    // この層の表示と色に合わせる層を、パネルの子の最後（一番上）に、全体に広げて足す。
    private void AddFollower(Panel? panel)
    {
        if (panel is null || panel.Children.OfType<PlayTintLayer>().Any())
        {
            return;
        }

        var follower = new PlayTintLayer();
        follower.SetBinding(IsActiveProperty, new Binding(nameof(IsActive)) { Source = this });
        follower.SetBinding(BackgroundProperty, new Binding(nameof(Background)) { Source = this });
        Grid.SetRowSpan(follower, int.MaxValue);
        Grid.SetColumnSpan(follower, int.MaxValue);
        panel.Children.Add(follower);
    }
}

/// <summary>浮いたパネルの中身に重ねる色。表示と色は、メインウィンドウの <see cref="PlayTintLayer"/> に合わせる。入力は通す。</summary>
public sealed class PlayTintAdorner : Adorner
{
    public static readonly DependencyProperty BackgroundProperty = Panel.BackgroundProperty.AddOwner(
        typeof(PlayTintAdorner),
        new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public PlayTintAdorner(UIElement adorned, PlayTintLayer layer)
        : base(adorned)
    {
        IsHitTestVisible = false;
        SetBinding(VisibilityProperty, new Binding(nameof(Visibility)) { Source = layer });
        SetBinding(BackgroundProperty, new Binding(nameof(Background)) { Source = layer });
    }

    public Brush? Background => (Brush?)GetValue(BackgroundProperty);

    protected override void OnRender(DrawingContext drawingContext) =>
        drawingContext.DrawRectangle(Background, null, new Rect(RenderSize));
}
