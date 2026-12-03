using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// 1 つのビューの表示の設定の持ち主。<c>SetViewOptions</c> を送るのは、このクラスだけ。
/// どの値が変わっても、つないだときも、今の値をすべて載せた <c>SetViewOptions</c> を送る（最新が勝つ制御のコマンド。部分送りにしない）。
/// つながっていないあいだは送らない。値はエディタを閉じると忘れる。
/// <c>viewId</c>、<c>cameraSpeed</c>、スナップの刻み <c>snap</c>、Gizmos の表示（Grid、Icons、Volume。既定はすべてオン）、描画モードとデバッグ表示（Shaded と None）を持つ。
/// </summary>
public sealed class SceneViewOptions
{
    /// <summary>カメラ速度（メートル毎秒）の範囲。ランタイムの <c>SceneCameraSettings</c> と同じ。</summary>
    public const float MinCameraSpeed = 0.1f;

    public const float MaxCameraSpeed = 500f;

    public const float DefaultCameraSpeed = 5f;

    private readonly IRuntimeChannel _channel;
    private float _cameraSpeed = DefaultCameraSpeed;
    private ViewSnap _snap = new();
    private bool _showGrid = true;
    private bool _showIcons = true;
    private bool _showVolume = true;
    private bool _showStats;
    private DrawMode _drawMode = DrawMode.Shaded;
    private DebugViewMode _debugViewMode = DebugViewMode.None;

    public SceneViewOptions(IRuntimeChannel channel, int viewId = SceneViewViewModel.SceneViewId)
    {
        _channel = channel;
        ViewId = viewId;
        // ランタイムを起動し直したとき（つなぎ直したとき）も、今の値をすべて送る。
        channel.Connected += Send;
    }

    public int ViewId { get; }

    /// <summary>カメラ速度。範囲の外は範囲に丸める。変えたら、今の値をすべて送る。</summary>
    public float CameraSpeed
    {
        get => _cameraSpeed;
        set
        {
            var clamped = Math.Clamp(value, MinCameraSpeed, MaxCameraSpeed);
            if (clamped == _cameraSpeed)
            {
                return;
            }
            _cameraSpeed = clamped;
            Changed?.Invoke();
            Send();
        }
    }

    /// <summary>
    /// グリッドスナップの刻み（移動はメートル、回転は度、拡大は倍率）。既定は 0.25 m、15°、0.1 倍で、次の起動には引き継がない。
    /// 変えたら、今の値をすべて送る。
    /// </summary>
    public ViewSnap Snap
    {
        get => _snap;
        set
        {
            ArgumentNullException.ThrowIfNull(value);
            if (value == _snap)
            {
                return;
            }
            _snap = value;
            Changed?.Invoke();
            Send();
        }
    }

    /// <summary>Gizmos メニューの Grid。変えたら、今の値をすべて送る。</summary>
    public bool ShowGrid
    {
        get => _showGrid;
        set => SetGizmo(ref _showGrid, value);
    }

    /// <summary>Gizmos メニューの Icons。変えたら、今の値をすべて送る。</summary>
    public bool ShowIcons
    {
        get => _showIcons;
        set => SetGizmo(ref _showIcons, value);
    }

    /// <summary>Gizmos メニューの Volume。変えたら、今の値をすべて送る。</summary>
    public bool ShowVolume
    {
        get => _showVolume;
        set => SetGizmo(ref _showVolume, value);
    }

    /// <summary>ツールバーの Stats。既定はオフ。変えたら、今の値をすべて送る。</summary>
    public bool ShowStats
    {
        get => _showStats;
        set => SetGizmo(ref _showStats, value);
    }

    /// <summary>描画モード（Shaded、Wireframe、Shaded Wireframe）。変えたら、今の値をすべて送る。</summary>
    public DrawMode DrawMode
    {
        get => _drawMode;
        set
        {
            if (value == _drawMode)
            {
                return;
            }
            _drawMode = value;
            Changed?.Invoke();
            Send();
        }
    }

    /// <summary>デバッグ表示（None が Lit）。変えたら、今の値をすべて送る。</summary>
    public DebugViewMode DebugViewMode
    {
        get => _debugViewMode;
        set
        {
            if (value == _debugViewMode)
            {
                return;
            }
            _debugViewMode = value;
            Changed?.Invoke();
            Send();
        }
    }

    /// <summary>設定が変わったとき（エディタの操作でも、ランタイムの報告でも）。</summary>
    public event Action? Changed;

    /// <summary>
    /// 右ドラッグ中のホイールでランタイムが変えた速度（<c>ViewCamera.speed</c>）を取り込む。ランタイムはすでにその値なので、送らない
    /// （送らないと、あとで別の設定を送るときに、古い速度に戻さないで済む）。
    /// </summary>
    public void SetCameraSpeedFromRuntime(float speed)
    {
        var clamped = Math.Clamp(speed, MinCameraSpeed, MaxCameraSpeed);
        if (clamped == _cameraSpeed)
        {
            return;
        }
        _cameraSpeed = clamped;
        Changed?.Invoke();
    }

    /// <summary>
    /// ランタイムから届いた描画モードとデバッグ表示（<c>RenderModeChanged</c>。Rendering Debugger から変えたとき）を取り込む。
    /// ランタイムはすでにその値なので、送り返さない。
    /// </summary>
    public void SetRenderModeFromRuntime(RenderMode renderMode)
    {
        ArgumentNullException.ThrowIfNull(renderMode);
        if (renderMode.DrawMode == _drawMode && renderMode.DebugViewMode == _debugViewMode)
        {
            return;
        }
        _drawMode = renderMode.DrawMode;
        _debugViewMode = renderMode.DebugViewMode;
        Changed?.Invoke();
    }

    private void SetGizmo(ref bool field, bool value)
    {
        if (field == value)
        {
            return;
        }
        field = value;
        Changed?.Invoke();
        Send();
    }

    /// <summary>今の値をすべて載せた <c>SetViewOptions</c> を送る。つながっていなければ何もしない。</summary>
    public void Send()
    {
        if (!_channel.IsConnected)
        {
            return;
        }
        _channel.Send(Envelope.Create(
            EnvelopeKind.Command,
            SetViewOptions.MessageType,
            new SetViewOptions
            {
                ViewId = ViewId,
                CameraSpeed = _cameraSpeed,
                Snap = _snap,
                Gizmos = new ViewGizmos { Grid = _showGrid, Icons = _showIcons, Volume = _showVolume },
                RenderMode = new RenderMode { DrawMode = _drawMode, DebugViewMode = _debugViewMode },
                ShowStats = _showStats,
            }));
    }
}
