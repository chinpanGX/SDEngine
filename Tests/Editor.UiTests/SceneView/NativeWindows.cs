using System.Runtime.InteropServices;

namespace SDEngine.Editor.UiTests.SceneView;

/// <summary>
/// Scene View のテストが使う Win32 の窓口（P/Invoke）。座標は物理ピクセルにそろえるため、最初にこのプロセスを Per-Monitor V2 にする
/// （そうしないと、拡大率が 100% でない画面で、UI 自動化と GetWindowRect の値が仮想化される）。
/// </summary>
internal static class NativeWindows
{
    private static readonly Lock s_gate = new();
    private static bool s_dpiAware;

    public readonly record struct Rect(int Left, int Top, int Right, int Bottom)
    {
        public int Width => Right - Left;

        public int Height => Bottom - Top;
    }

    /// <summary>このプロセスを Per-Monitor V2 にする（すでに設定済みなら何もしない）。UI 自動化の要素を読む前に呼ぶ。</summary>
    public static void EnsureDpiAware()
    {
        lock (s_gate)
        {
            if (s_dpiAware)
            {
                return;
            }
            // すでにマニフェストなどで設定されているときは失敗する。それでよい。
            SetProcessDpiAwarenessContext(new IntPtr(-4));
            s_dpiAware = true;
        }
    }

    public static IntPtr FindChild(IntPtr parent, string className)
    {
        return FindWindowEx(parent, IntPtr.Zero, className, null);
    }

    /// <summary>プロセスの最上位の窓の子孫のうち、クラス名が一致する窓をすべて返す（Scene View と Game View の子ウィンドウを分けるため）。</summary>
    public static List<IntPtr> FindAllDescendantsInProcess(int processId, string className)
    {
        var found = new List<IntPtr>();
        EnumWindows((top, _) =>
        {
            GetWindowThreadProcessId(top, out var owner);
            if (owner == (uint)processId)
            {
                EnumChildWindows(top, (handle, _) =>
                {
                    var name = new System.Text.StringBuilder(256);
                    if (GetClassName(handle, name, name.Capacity) > 0 && name.ToString() == className)
                    {
                        found.Add(handle);
                    }
                    return true;
                }, IntPtr.Zero);
            }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    /// <summary>窓が見えているか（親が隠れていれば false）。</summary>
    public static bool IsVisible(IntPtr handle) => IsWindowVisible(handle);

    /// <summary>窓が入力を受け付けるか（モーダルの画面が出ている間の親の窓は false）。</summary>
    public static bool IsEnabled(IntPtr handle) => IsWindowEnabled(handle);

    /// <summary>窓が属する最上位の窓（メインの窓か、フロートの窓）。</summary>
    public static IntPtr GetRootWindow(IntPtr handle) => GetAncestor(handle, 2);

    /// <summary>プロセスの最上位の窓のうち、見えていて大きさがあり、<paramref name="except"/> でないもの（フロートの窓）。無ければ 0。</summary>
    public static IntPtr FindVisibleTopLevelInProcess(int processId, IntPtr except)
    {
        var found = IntPtr.Zero;
        EnumWindows((top, _) =>
        {
            GetWindowThreadProcessId(top, out var owner);
            if (owner == (uint)processId && top != except && IsWindowVisible(top) && GetWindowRect(top, out var rect) && rect.Right - rect.Left > 50 && rect.Bottom - rect.Top > 50)
            {
                found = top;
                return false;
            }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    /// <summary>
    /// 窓のクライアント座標 (<paramref name="x"/>, <paramref name="y"/>) へ、マウスのメッセージを直接送る。実際のカーソルとフォーカスは動かさない
    /// （利用者の入力を奪わないため。FlaUI のマウス入力は使わない）。
    /// </summary>
    public static void PostMouse(IntPtr handle, uint message, int x, int y, uint keys = 0)
    {
        PostMessage(handle, message, new IntPtr(keys), new IntPtr(((y & 0xFFFF) << 16) | (x & 0xFFFF)));
    }

    /// <summary>窓の中心を、左ボタンで押して離す（WM_LBUTTONDOWN と WM_LBUTTONUP を直接送る。実際のカーソルとフォーカスは動かさない）。</summary>
    public static void PostLeftClickAtCenter(IntPtr handle)
    {
        var rect = GetScreenRect(handle);
        var (x, y) = (rect.Width / 2, rect.Height / 2);
        PostMouse(handle, 0x0201, x, y, 0x0001);
        PostMouse(handle, 0x0202, x, y);
    }

    /// <summary>
    /// 窓の中心を、右ボタンで押して離す（WM_RBUTTONDOWN と WM_RBUTTONUP を直接送る。実際のカーソルとフォーカスは動かさない）。
    /// 子ウィンドウにフォーカスを渡すが、左クリックと違い、選択の置き換えもギズモのドラッグも始めない。
    /// </summary>
    public static void PostRightClickAtCenter(IntPtr handle)
    {
        var rect = GetScreenRect(handle);
        var (x, y) = (rect.Width / 2, rect.Height / 2);
        PostMouse(handle, 0x0204, x, y, 0x0002);
        PostMouse(handle, 0x0205, x, y);
    }

    /// <summary>窓へ WM_CLOSE を直接送る。窓を前面に出さず、フォーカスも動かさない。送れなければ例外を投げる。</summary>
    public static void PostClose(IntPtr handle)
    {
        if (!PostMessage(handle, 0x0010, IntPtr.Zero, IntPtr.Zero))
        {
            throw new InvalidOperationException("窓へ WM_CLOSE を送れない");
        }
    }

    /// <summary>窓へ WM_KEYDOWN を直接送る（実際のキーボードは使わない。修飾キーの状態は、受け手のテスト用の入口で別に決める）。</summary>
    public static void PostKeyDown(IntPtr handle, int virtualKey)
    {
        PostMessage(handle, 0x0100, new IntPtr(virtualKey), IntPtr.Zero);
    }

    /// <summary>窓へ WM_CHAR を直接送る（実際のキーボードは使わない）。codeUnit は UTF-16 の 1 単位。サロゲート ペアは、2 回に分けて送る。</summary>
    public static void PostChar(IntPtr handle, int codeUnit)
    {
        PostMessageW(handle, 0x0102, new IntPtr(codeUnit), IntPtr.Zero);
    }

    /// <summary>窓へ WM_KEYUP を直接送る（実際のキーボードは使わない）。</summary>
    public static void PostKeyUp(IntPtr handle, int virtualKey)
    {
        PostMessage(handle, 0x0101, new IntPtr(virtualKey), IntPtr.Zero);
    }

    /// <summary>
    /// 別プロセスの窓へ、WM_COPYDATA で文字列を送る（ランタイムのテスト用の入口。<c>SDENGINE_TEST_INPUT_HOOK</c> を付けて起動したときだけ受ける）。
    /// 受け手が処理し終えるまで待つ。受け取られれば true。
    /// </summary>
    public static bool SendCopyData(IntPtr handle, uint id, string text)
    {
        var bytes = System.Text.Encoding.UTF8.GetBytes(text);
        var buffer = Marshal.AllocHGlobal(bytes.Length);
        try
        {
            Marshal.Copy(bytes, 0, buffer, bytes.Length);
            var data = new CopyDataStruct { Id = new IntPtr(id), Size = bytes.Length, Data = buffer };
            return SendMessage(handle, 0x004A, IntPtr.Zero, ref data) != IntPtr.Zero;
        }
        finally
        {
            Marshal.FreeHGlobal(buffer);
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct CopyDataStruct
    {
        public IntPtr Id;
        public int Size;
        public IntPtr Data;
    }

    [DllImport("user32.dll")]
    private static extern IntPtr SendMessage(IntPtr handle, uint message, IntPtr wParam, ref CopyDataStruct lParam);

    /// <summary>画面の座標を、窓のクライアント座標にする。</summary>
    public static (int X, int Y) ScreenToClientPoint(IntPtr handle, int x, int y)
    {
        var point = new Point { X = x, Y = y };
        return ScreenToClient(handle, ref point) ? (point.X, point.Y) : throw new InvalidOperationException("ScreenToClient が失敗した");
    }

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool ScreenToClient(IntPtr handle, ref Point point);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool PostMessage(IntPtr handle, uint message, IntPtr wParam, IntPtr lParam);

    // 文字は、W 版で送る。A 版で送ると、WM_CHAR の文字が ANSI として扱われ、下位の 1 バイトだけが届く。
    [DllImport("user32.dll", ExactSpelling = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool PostMessageW(IntPtr handle, uint message, IntPtr wParam, IntPtr lParam);

    [DllImport("user32.dll")]
    private static extern bool IsWindowVisible(IntPtr h);

    [DllImport("user32.dll")]
    private static extern bool IsWindowEnabled(IntPtr h);

    public static IntPtr GetParentWindow(IntPtr handle) => GetParent(handle);

    public static bool IsWindowAlive(IntPtr handle) => IsWindow(handle);

    /// <summary>窓に OLE のドロップ先が登録されているか（RegisterDragDrop は、窓にこの名前のプロパティを付ける）。</summary>
    public static bool HasOleDropTarget(IntPtr handle) => GetProp(handle, "OleDropTargetInterface") != IntPtr.Zero;

    /// <summary>窓がある画面の DPI（WPF の単位を物理画素にするために使う）。</summary>
    public static uint GetDpi(IntPtr handle) => GetDpiForWindow(handle);

    [DllImport("user32.dll")]
    private static extern uint GetDpiForWindow(IntPtr handle);

    public static Rect GetScreenRect(IntPtr handle)
    {
        return GetWindowRect(handle, out var rect) ? new Rect(rect.Left, rect.Top, rect.Right, rect.Bottom) : throw new InvalidOperationException("GetWindowRect が失敗した");
    }

    /// <summary>窓の中の位置（画素）を、画面の座標にする。</summary>
    public static (int X, int Y) ClientToScreenPoint(IntPtr handle, int x, int y)
    {
        var point = new Point { X = x, Y = y };
        return ClientToScreen(handle, ref point) ? (point.X, point.Y) : throw new InvalidOperationException("ClientToScreen が失敗した");
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct RectNative
    {
        public int Left;
        public int Top;
        public int Right;
        public int Bottom;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Point
    {
        public int X;
        public int Y;
    }

    [DllImport("user32.dll")]
    private static extern IntPtr GetAncestor(IntPtr handle, uint flags);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool SetProcessDpiAwarenessContext(IntPtr value);

    [DllImport("user32.dll", EntryPoint = "FindWindowExW", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string? className, string? windowName);

    private delegate bool EnumChildProc(IntPtr handle, IntPtr parameter);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool EnumWindows(EnumChildProc callback, IntPtr parameter);

    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr handle, out uint processId);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool EnumChildWindows(IntPtr parent, EnumChildProc callback, IntPtr parameter);

    [DllImport("user32.dll", EntryPoint = "GetClassNameW", CharSet = CharSet.Unicode)]
    private static extern int GetClassName(IntPtr handle, System.Text.StringBuilder name, int capacity);

    [DllImport("user32.dll")]
    private static extern IntPtr GetParent(IntPtr handle);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool IsWindow(IntPtr handle);

    [DllImport("user32.dll", EntryPoint = "GetPropW", CharSet = CharSet.Unicode)]
    private static extern IntPtr GetProp(IntPtr handle, string name);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetWindowRect(IntPtr handle, out RectNative rect);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool ClientToScreen(IntPtr handle, ref Point point);
}
