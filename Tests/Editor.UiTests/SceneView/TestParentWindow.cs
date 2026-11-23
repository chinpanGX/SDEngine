using System.Runtime.InteropServices;

namespace SDEngine.Editor.UiTests.SceneView;

/// <summary>
/// エディタの代わりの親ウィンドウ。専用のスレッドでメッセージを回し続ける（エディタの UI スレッドと同じ。別プロセスの子ウィンドウは、
/// 親のスレッドがメッセージを処理しないと作れない）。統合テスト（GPU）が、ランタイムの <c>ViewAttach{parentHwnd}</c> に渡す。
/// </summary>
internal sealed class TestParentWindow : IDisposable
{
    private const int WsPopup = unchecked((int)0x80000000);
    private const int WsVisible = 0x10000000;
    private const int WsExTopmost = 0x00000008;

    private readonly Thread _thread;
    private readonly ManualResetEventSlim _ready = new();
    private volatile bool _stop;
    private IntPtr _handle;

    private TestParentWindow()
    {
        _thread = new Thread(Run) { IsBackground = true, Name = "TestParentWindow" };
        _thread.Start();
        _ready.Wait(TimeSpan.FromSeconds(10));
        if (_handle == IntPtr.Zero)
        {
            throw new InvalidOperationException("親のウィンドウを作れない");
        }
    }

    public IntPtr Handle => _handle;

    public static TestParentWindow Create() => new();

    public void Dispose()
    {
        _stop = true;
        _thread.Join(TimeSpan.FromSeconds(10));
        _ready.Dispose();
    }

    private void Run()
    {
        // "static" は OS が持つ窓のクラス。親としては、これで足りる。最前面にするのは、ほかのテストの窓が重なっていても、マウスのクリックが子ウィンドウに届くため。
        _handle = CreateWindowEx(WsExTopmost, "static", "SDEngine test parent", WsPopup | WsVisible, 100, 100, 1024, 768, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
        _ready.Set();
        if (_handle == IntPtr.Zero)
        {
            return;
        }
        while (!_stop)
        {
            while (PeekMessage(out var message, IntPtr.Zero, 0, 0, 1))
            {
                TranslateMessage(ref message);
                DispatchMessage(ref message);
            }
            MsgWaitForMultipleObjects(0, IntPtr.Zero, false, 10, 0x04FF);
        }
        DestroyWindow(_handle);
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Message
    {
        public IntPtr Hwnd;
        public uint Value;
        public UIntPtr WParam;
        public IntPtr LParam;
        public uint Time;
        public int X;
        public int Y;
    }

    [DllImport("user32.dll", EntryPoint = "CreateWindowExW", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr CreateWindowEx(
        int exStyle, string className, string windowName, int style, int x, int y, int width, int height, IntPtr parent, IntPtr menu, IntPtr instance, IntPtr parameter);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool DestroyWindow(IntPtr handle);

    [DllImport("user32.dll", EntryPoint = "PeekMessageW")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool PeekMessage(out Message message, IntPtr handle, uint min, uint max, uint remove);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool TranslateMessage(ref Message message);

    [DllImport("user32.dll", EntryPoint = "DispatchMessageW")]
    private static extern IntPtr DispatchMessage(ref Message message);

    [DllImport("user32.dll")]
    private static extern uint MsgWaitForMultipleObjects(uint count, IntPtr handles, [MarshalAs(UnmanagedType.Bool)] bool waitAll, uint milliseconds, uint wakeMask);
}
