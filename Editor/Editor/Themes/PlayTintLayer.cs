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
/// メインウィンドウの中身の一番上に置く。浮いたパネルには <see cref="AttachToFloatingWindows"/> で同じ色を重ねる。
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

    /// <summary>今ある浮いたパネルと、これから浮くパネルの中身に、この層と同じ色を重ねる。</summary>
    public void AttachToFloatingWindows(DockingManager manager)
    {
        manager.LayoutFloatingWindowControlCreated += (_, e) => Cover(e.LayoutFloatingWindowControl);
        foreach (var window in manager.FloatingWindows)
        {
            Cover(window);
        }
    }

    private void Cover(LayoutFloatingWindowControl window)
    {
        if (window.IsLoaded)
        {
            AddAdorner(window);
        }
        else
        {
            window.Loaded += (_, _) => AddAdorner(window);
        }
    }

    // 浮いたウィンドウの中身は、別の HWND（HwndHost）の中に描かれる。ウィンドウのテンプレートに層を置くと、
    // その HWND の下に隠れるので、HWND の中の装飾の層（AdornerLayer）に重ねる。
    private void AddAdorner(LayoutFloatingWindowControl window)
    {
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
