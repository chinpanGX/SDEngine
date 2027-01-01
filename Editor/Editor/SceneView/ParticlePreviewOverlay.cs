using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Input;
using System.Windows.Interop;

namespace SDEngine.Editor.SceneView;

/// <summary>
/// 試し再生の小さな窓を、ランタイムの絵の手前に出す子ウィンドウ。
/// ランタイムの絵は別プロセスの子ウィンドウで、同じ窓の WPF の絵はその上に出ない。そのため、中身を別の子ウィンドウに描く。
/// Popup は使わない。ほかのアプリの手前に残り、パネルの移動に付いてこないため。
/// </summary>
public sealed class ParticlePreviewOverlay : HwndHost
{
    private const int WsChild = 0x40000000;
    private const int WsVisible = 0x10000000;
    private const int WsClipSiblings = 0x04000000;
    private const int WsClipChildren = 0x02000000;
    private const uint SwpNoSize = 0x0001;
    private const uint SwpNoMove = 0x0002;
    private const uint SwpNoActivate = 0x0010;
    private const int WmGetObject = 0x003D;

    private readonly ParticlePreviewView _view = new();
    private HwndSource? _source;

    public ParticlePreviewOverlay()
    {
        IsVisibleChanged += (_, _) => BringToFront();
    }

    /// <summary>
    /// 中身の DataContext。中身は別のウィンドウの根なので、論理ツリーが切れていて、パネルの DataContext を継がない。
    /// </summary>
    public object? ViewDataContext
    {
        get => _view.DataContext;
        set => _view.DataContext = value;
    }

    protected override HandleRef BuildWindowCore(HandleRef hwndParent)
    {
        // 大きさは、あとで HwndHost が配置のときに合わせる。
        var parameters = new HwndSourceParameters("ParticlePreview")
        {
            ParentWindow = hwndParent.Handle,
            WindowStyle = WsChild | WsVisible | WsClipSiblings | WsClipChildren,
            Width = 1,
            Height = 1,
        };
        _source = new HwndSource(parameters) { RootVisual = _view };
        return new HandleRef(this, _source.Handle);
    }

    protected override void DestroyWindowCore(HandleRef hwnd)
    {
        _source?.Dispose();
        _source = null;
    }

    // HwndHost は、中身のウィンドウへの UI Automation の問い合わせに、自分で答える。そのままだと、中の WPF の部品が木に出ない。
    // 問い合わせを素通しして、中身の HwndSource に答えさせる。隠しているあいだは素通ししない。隠した部品を、木に出さないため。
    protected override IntPtr WndProc(IntPtr hwnd, int msg, IntPtr wParam, IntPtr lParam, ref bool handled)
    {
        return msg == WmGetObject && IsVisible ? IntPtr.Zero : base.WndProc(hwnd, msg, wParam, lParam, ref handled);
    }

    protected override void OnRenderSizeChanged(SizeChangedInfo sizeInfo)
    {
        base.OnRenderSizeChanged(sizeInfo);
        BringToFront();
    }

    // キーボードは、外側のウィンドウにだけ届く。中身のウィンドウへ渡さないと、Tab と速さの欄の入力が効かない。
    protected override bool HasFocusWithinCore() => Sink?.HasFocusWithin() ?? false;

    protected override bool TabIntoCore(TraversalRequest request) => Sink?.TabInto(request) ?? false;

    protected override bool TranslateAcceleratorCore(ref MSG msg, ModifierKeys modifiers) => Sink?.TranslateAccelerator(ref msg, modifiers) ?? false;

    protected override bool TranslateCharCore(ref MSG msg, ModifierKeys modifiers) => Sink?.TranslateChar(ref msg, modifiers) ?? false;

    private IKeyboardInputSink? Sink => _source;

    // ランタイムの絵の入れ物は兄弟のウィンドウ。重なった所は、手前のウィンドウだけが描く。
    private void BringToFront()
    {
        if (_source is not null && IsVisible)
        {
            SetWindowPos(_source.Handle, IntPtr.Zero, 0, 0, 0, 0, SwpNoMove | SwpNoSize | SwpNoActivate);
        }
    }

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool SetWindowPos(IntPtr handle, IntPtr insertAfter, int x, int y, int width, int height, uint flags);
}
