using FlaUI.Core.AutomationElements;

namespace SDEngine.Editor.UiTests.SceneView;

/// <summary>
/// Scene View パネルの要素を読む窓口。入れ物（<c>SceneViewHost</c>）の <c>ItemStatus</c> から、送った
/// <c>ViewAttach</c> と <c>ViewDetach</c> の数（<c>attach=1;detach=0</c>）を読み、入れ物の HWND から、ランタイムの子ウィンドウを探す。
/// </summary>
internal sealed class SceneViewElements
{
    public const string ChildWindowClass = "SDEngine.Window";

    private static readonly TimeSpan s_waitTimeout = TimeSpan.FromSeconds(60);

    private readonly EditorApp _app;
    private IntPtr _container;

    private SceneViewElements(EditorApp app)
    {
        _app = app;
    }

    /// <summary>入れ物が出るまで待つ。物理ピクセルの座標を読むため、このプロセスを Per-Monitor V2 にしてから読む。</summary>
    public static SceneViewElements Open(EditorApp app)
    {
        NativeWindows.EnsureDpiAware();
        var elements = new SceneViewElements(app);
        elements.Host = elements.Wait(() => app.FindElementAnywhere("SceneViewHost"), "Scene View の入れ物");
        return elements;
    }

    public AutomationElement Host { get; private set; } = null!;

    public AutomationElement Panel => _app.FindElementAnywhere("Panel_Scene")
        ?? throw new InvalidOperationException("Scene パネルが見つからない");

    /// <summary>入れ物の <c>ItemStatus</c>（<c>attach=1;detach=0</c>）。読めなければ空。</summary>
    public string Status()
    {
        var host = _app.FindElementAnywhere("SceneViewHost");
        return host?.Properties.ItemStatus.ValueOrDefault ?? string.Empty;
    }

    /// <summary>
    /// ItemStatus のヨーとピッチ（度。<c>attach=1;detach=0;yaw=12.5;pitch=-3.0</c>）。ランタイムからカメラが届く前は null。
    /// </summary>
    public (float Yaw, float Pitch)? CameraAngles()
    {
        var match = System.Text.RegularExpressions.Regex.Match(Status(), @"yaw=(-?\d+\.\d+);pitch=(-?\d+\.\d+)");
        return match.Success
            ? (float.Parse(match.Groups[1].Value, System.Globalization.CultureInfo.InvariantCulture), float.Parse(match.Groups[2].Value, System.Globalization.CultureInfo.InvariantCulture))
            : null;
    }

    /// <summary>ItemStatus が <paramref name="expected"/> になるまで待つ。</summary>
    public void WaitForStatus(string expected, TimeSpan? timeout = null)
    {
        var limit = timeout ?? s_waitTimeout;
        var deadline = DateTime.UtcNow + limit;
        var last = string.Empty;
        while (DateTime.UtcNow < deadline)
        {
            last = Status();
            if (last == expected)
            {
                return;
            }
            Thread.Sleep(50);
        }
        throw new TimeoutException($"{limit.TotalSeconds} 秒以内に ItemStatus が '{expected}' にならなかった。最後に読んだ値: '{last}'");
    }

    /// <summary>
    /// 入れ物のウィンドウ（HwndHost の HWND）。WPF の要素は HWND を持たないので、ランタイムの子ウィンドウの親として探す。
    /// つながっていないあいだは読めない。
    /// </summary>
    public IntPtr ContainerHandle()
    {
        var child = FindChild();
        return child == IntPtr.Zero ? throw new InvalidOperationException("ランタイムの子ウィンドウがまだ無く、入れ物の HWND を読めない") : NativeWindows.GetParentWindow(child);
    }

    /// <summary>ランタイムの子ウィンドウ。出るまで待つ。</summary>
    public IntPtr WaitForChildWindow(TimeSpan? timeout = null)
    {
        var limit = timeout ?? s_waitTimeout;
        var deadline = DateTime.UtcNow + limit;
        while (DateTime.UtcNow < deadline)
        {
            var child = FindChild();
            if (child != IntPtr.Zero)
            {
                return child;
            }
            Thread.Sleep(50);
        }
        throw new TimeoutException($"{limit.TotalSeconds} 秒以内に、エディタの中にランタイムの子ウィンドウが出なかった");
    }

    /// <summary>
    /// 今ある Scene View のランタイムの子ウィンドウ。無ければ 0。Game View の子ウィンドウも同じクラスなので、プロセス全体ではなく、
    /// Scene の入れ物（<c>SceneViewHost</c>）の下から探す。フロートの窓の中は UI 自動化の木に出ないので、ドックしているあいだに読んだ
    /// 入れ物の HWND（子ウィンドウの親）を覚えておき、読めないときはその下から探す。
    /// </summary>
    public IntPtr FindChild()
    {
        var child = _app.FindElementAnywhere("SceneViewHost")?.FindFirstDescendant(cf => cf.ByClassName(ChildWindowClass))?.Properties.NativeWindowHandle.ValueOrDefault ?? IntPtr.Zero;
        if (child != IntPtr.Zero)
        {
            _container = NativeWindows.GetParentWindow(child);
            return child;
        }
        return _container == IntPtr.Zero ? IntPtr.Zero : NativeWindows.FindChild(_container, ChildWindowClass);
    }
    private T Wait<T>(Func<T?> find, string what)
        where T : class
    {
        var deadline = DateTime.UtcNow + s_waitTimeout;
        while (DateTime.UtcNow < deadline)
        {
            var found = find();
            if (found is not null)
            {
                return found;
            }
            Thread.Sleep(50);
        }
        throw new TimeoutException($"{s_waitTimeout.TotalSeconds} 秒以内に {what} が出なかった");
    }
}
