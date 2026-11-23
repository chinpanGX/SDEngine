using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using SDEngine.Editor.Core.SceneView;

namespace SDEngine.Editor.SceneView;

/// <summary>
/// ランタイムの子ウィンドウを入れる、入れ物のウィンドウ（FR-SV-01）。<c>BuildWindowCore</c> で子ウィンドウを user32 の P/Invoke で作り
/// （D-EDT-17 の (2)）、その HWND と大きさ、DPI を <see cref="SceneViewViewModel"/> に渡す。
/// ランタイムは、この入れ物の子ウィンドウを別プロセスで作る（<c>ViewAttach{parentHwnd}</c>）。
/// 大きさの変化は、描画の直前（Render の優先度）に 1 回だけ、最新の大きさで送る（Q-VP-03）。
/// </summary>
public sealed class SceneViewHost : HwndHost
{
    private const int WsChild = 0x40000000;
    private const int WsVisible = 0x10000000;
    private const int WsClipSiblings = 0x04000000;
    private const int WsClipChildren = 0x02000000;

    private IntPtr _handle;
    private bool _flushQueued;

    /// <summary>画面（<see cref="SceneViewPanel"/>）が、DataContext から設定する。入れ物を作る前に設定すること。</summary>
    public SceneViewViewModel? ViewModel { get; set; }

    /// <summary>入れ物のウィンドウ。作る前と壊したあとは <see cref="IntPtr.Zero"/>。</summary>
    public IntPtr ContainerHandle => _handle;

    protected override HandleRef BuildWindowCore(HandleRef hwndParent)
    {
        // 大きさは、あとで HwndHost が配置のときに合わせる。0 のウィンドウは作れないので、1 画素で作る。
        _handle = CreateWindowEx(0, "static", string.Empty, WsChild | WsVisible | WsClipSiblings | WsClipChildren, 0, 0, 1, 1, hwndParent.Handle, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
        if (_handle == IntPtr.Zero)
        {
            throw new InvalidOperationException($"入れ物のウィンドウを作れない（Win32 エラー {Marshal.GetLastWin32Error()}）");
        }
        ViewModel?.OnHostReady(_handle.ToInt64(), ActualWidth, ActualHeight, CurrentDpi());
        return new HandleRef(this, _handle);
    }

    protected override void DestroyWindowCore(HandleRef hwnd)
    {
        ViewModel?.OnHostDestroyed();
        DestroyWindow(hwnd.Handle);
        _handle = IntPtr.Zero;
    }

    protected override void OnRenderSizeChanged(SizeChangedInfo sizeInfo)
    {
        base.OnRenderSizeChanged(sizeInfo);
        ViewModel?.OnSizeChanged(sizeInfo.NewSize.Width, sizeInfo.NewSize.Height);
        QueueFlush();
    }

    protected override void OnDpiChanged(DpiScale oldDpi, DpiScale newDpi)
    {
        base.OnDpiChanged(oldDpi, newDpi);
        ViewModel?.OnDpiChanged((int)Math.Round(newDpi.PixelsPerInchX));
        QueueFlush();
    }

    private int CurrentDpi()
    {
        return (int)Math.Round(VisualTreeHelper.GetDpi(this).PixelsPerInchX);
    }

    private void QueueFlush()
    {
        if (_flushQueued)
        {
            return;
        }
        _flushQueued = true;
        Dispatcher.BeginInvoke(DispatcherPriority.Render, () =>
        {
            _flushQueued = false;
            ViewModel?.FlushPendingResize();
        });
    }

    [DllImport("user32.dll", EntryPoint = "CreateWindowExW", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr CreateWindowEx(
        int exStyle, string className, string windowName, int style, int x, int y, int width, int height, IntPtr parent, IntPtr menu, IntPtr instance, IntPtr parameter);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool DestroyWindow(IntPtr handle);
}
