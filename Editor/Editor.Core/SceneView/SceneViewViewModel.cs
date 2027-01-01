using System.Globalization;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// Scene View のパネル。入れ物（WPF の <c>HwndHost</c>）の HWND と大きさ、DPI を受け、ランタイムの
/// <c>RuntimeReady</c> がそろったら <c>ViewAttach</c> を送り、大きさの変化は最新だけを <c>ViewResize</c> で送る。
/// 大きさは、パネルの大きさ（DIP）と DPI から物理ピクセルを出して送る（四捨五入）。
/// ランタイムをつなぎ直したら、<c>ViewAttach</c> を送り直す。入れ物を作り直したとき（HWND が変わった）も同じ。
/// 送った <c>ViewAttach</c> と <c>ViewDetach</c> の数は <see cref="StatusText"/> に出し、UI 自動化が読む（作業の計画の決めたこと 4）。
/// カメラ: <c>ViewCamera</c> で届いた最後のカメラを <see cref="CameraState"/> に記録し、<c>ViewAttach</c> のあと、
/// 知っていれば <c>SetViewCamera</c> で送り直す（知らなければ送らない）。
/// </summary>
[EditorPanel(PanelIds.Scene, "Scene")]
public sealed class SceneViewViewModel : ObservableObject, IRuntimeViewTarget
{
    /// <summary>Scene View のビュー ID（ランタイムの <c>SCENE_VIEW_ID</c>）。</summary>
    public const int SceneViewId = 0;

    private const double DefaultDpi = 96.0;

    private readonly IRuntimeChannel _channel;
    private long _hostHandle;
    private double _widthDip;
    private double _heightDip;
    private int _dpi = 96;
    private bool _hostReady;
    private bool _runtimeReady;
    private bool _attached;
    private (int Width, int Height)? _pendingResize;
    private (int Width, int Height) _lastSent;
    private int _attachCount;
    private int _detachCount;
    private int _reattachCount;
    private RuntimeStoppedViewModel? _runtimeStopped;

    /// <summary>描き先を失った（ParentLost 以外）あと、<c>ViewReady</c> を受けないまま <c>ViewAttach</c> を送り直す回数の上限。繰り返しを防ぐ。</summary>
    public const int MaxReattachAttempts = 3;

    /// <summary>つながっていない状態で作る（パネルの登録が、引数なしで作れるようにするため。レイアウトの復元が、シーンの前にも作る）。何も送らない。</summary>
    public SceneViewViewModel()
        : this(new SelectionService(), new DisconnectedChannel())
    {
    }

    public SceneViewViewModel(SelectionService selection, IRuntimeChannel channel)
    {
        Selection = selection;
        _channel = channel;
        CameraState = new ViewCameraState();
        Options = new SceneViewOptions(channel);
        Toolbar = new SceneViewToolbarViewModel(Options, CameraState);
        ParticlePreview = new ParticlePreviewViewModel(channel);
        // ヨーとピッチの表示（UI 自動化が読む）を、カメラの記録に合わせて直す。
        CameraState.Changed += viewId =>
        {
            if (viewId == SceneViewId)
            {
                OnPropertyChanged(nameof(StatusText));
            }
        };
        channel.MessageReceived += OnMessageReceived;
        channel.Disconnected += OnDisconnected;
    }

    /// <summary>停止中に選んだ Particle System の、試し再生の小さな窓。</summary>
    public ParticlePreviewViewModel ParticlePreview { get; }

    /// <summary>ランタイムが報告した最後のカメラ。記録はこの 1 つだけ。</summary>
    public ViewCameraState CameraState { get; }

    /// <summary>このビューの表示の設定。<c>SetViewOptions</c> を送るのはこれだけ。</summary>
    public SceneViewOptions Options { get; }

    /// <summary>
    /// ランタイムが止まっている、またはハングしているときの表示。Scene View のパネルの中に置く。
    /// 出ている間は、パネルが入れ物（<c>HwndHost</c>）を隠す（<c>HwndHost</c> の上には WPF を重ねて描けないため）。
    /// </summary>
    public RuntimeStoppedViewModel? RuntimeStopped
    {
        get => _runtimeStopped;
        set => SetProperty(ref _runtimeStopped, value);
    }

    /// <summary>ツールバー（カメラ設定の速度の数値欄）。</summary>
    public SceneViewToolbarViewModel Toolbar { get; }

    private PrefabStage? _prefabStage;

    /// <summary>Prefab Mode。ツールバーの上のパンくずリストが使う。</summary>
    public PrefabStage? PrefabStage
    {
        get => _prefabStage;
        set => SetProperty(ref _prefabStage, value);
    }

    private IPlaybackControls? _playback;

    /// <summary>再生の状態。パネルが枠の色に使う。浮かせたパネルはメインウィンドウの DataContext を引けないため、ここに持つ。</summary>
    public IPlaybackControls? Playback
    {
        get => _playback;
        set => SetProperty(ref _playback, value);
    }

    /// <summary>選択。Scene View のアウトラインとクリック選択が使う。</summary>
    public SelectionService Selection { get; }

    /// <summary><c>ViewAttach</c> を送っていて、まだ切り離されていない。</summary>
    public bool IsAttached => _attached;

    public int AttachCount => _attachCount;

    public int DetachCount => _detachCount;

    /// <summary>
    /// 入れ物の <c>AutomationProperties.ItemStatus</c> に結ぶ。<c>attach=1;detach=0</c> の形。
    /// ランタイムからカメラ（<c>ViewCamera</c>）が届いたあとは、ヨーとピッチ（度）も足す（<c>attach=1;detach=0;yaw=12.5;pitch=-3.0</c>。
    /// UI 自動化が、カメラの向きの符号を読む）。
    /// </summary>
    public string StatusText => CameraState.LastCamera(SceneViewId) is { } camera
        ? string.Create(CultureInfo.InvariantCulture, $"attach={_attachCount};detach={_detachCount};yaw={camera.YawDegrees:F1};pitch={camera.PitchDegrees:F1}")
        : $"attach={_attachCount};detach={_detachCount}";

    /// <summary>
    /// ランタイムからのイベントの受け手を足す。<c>ViewFocus</c>（フォーカスを受けたら <paramref name="focus"/> で入力を確定する）と
    /// <c>ViewLost</c>。<c>Shortcut</c> の受け手は <see cref="Shortcuts.ShortcutDispatcher"/>。
    /// </summary>
    public void Attach(RuntimeEventRouter router, IEditorFocus focus)
    {
        CameraState.Attach(router);
        ParticlePreview.Attach(router);
        router.Register<RenderModeChanged>(message =>
        {
            // Rendering Debugger で変わった描画モードとデバッグ表示。ツールバーの選択を直し、送り返さない。
            if (message.ViewId == Options.ViewId)
            {
                Options.SetRenderModeFromRuntime(message.RenderMode);
            }
        });
        router.Register<ViewFocus>(message =>
        {
            if (message.ViewId == SceneViewId && message.Focused)
            {
                // この直後に届く Shortcut を、入力の確定のあとで処理するため。届いた順に処理する（受信は UI スレッドの 1 本の並び）。
                focus.ReleaseFocus();
            }
        });
        router.Register<ViewReady>(message =>
        {
            if (message.ViewId == SceneViewId)
            {
                _reattachCount = 0;
            }
        });
        router.Register<ViewLost>(message =>
        {
            if (message.ViewId != SceneViewId)
            {
                return;
            }
            // 描き先が無くなった。
            _attached = false;
            OnPropertyChanged(nameof(IsAttached));
            // 親が先に消えた（ParentLost）ときは、入れ物の HWND が届くまで待つ（OnHostReady）。Present や ResizeBuffers が失敗したときは、
            // 入れ物が生きていれば、ViewAttach を送り直す（ランタイムが、エディタが送り直すと決めている）。ViewReady が来ないまま続くときは、上限で止める。
            if (message.Reason != "ParentLost" && _hostReady && _hostHandle != 0 && _reattachCount < MaxReattachAttempts)
            {
                _reattachCount++;
                TryAttach();
            }
        });
    }

    /// <summary>入れ物のウィンドウができた（または作り直した）。大きさがまだ 0 のときは、大きさが届くまで待つ。</summary>
    public void OnHostReady(long hwnd, double widthDip, double heightDip, int dpi)
    {
        if (_attached && hwnd != _hostHandle)
        {
            // 入れ物を作り直したら、ランタイムの子ウィンドウは親ごと消えている。新しい親で、つなぎ直す。
            _attached = false;
        }
        _hostHandle = hwnd;
        _widthDip = widthDip;
        _heightDip = heightDip;
        _dpi = dpi > 0 ? dpi : 96;
        _hostReady = true;
        TryAttach();
    }

    /// <summary>入れ物を壊す。つながっていれば <c>ViewDetach</c> を送る。</summary>
    public void OnHostDestroyed()
    {
        _hostReady = false;
        _hostHandle = 0;
        if (!_attached)
        {
            return;
        }
        _attached = false;
        OnPropertyChanged(nameof(IsAttached));
        if (_channel.IsConnected)
        {
            _channel.Send(Envelope.Create(EnvelopeKind.Command, ViewDetach.MessageType, new ViewDetach { ViewId = SceneViewId }));
            _detachCount++;
            OnPropertyChanged(nameof(StatusText));
        }
    }

    /// <summary>ランタイムの初期化が終わった（<c>RuntimeReady</c>）。新しいランタイムなので、<c>ViewAttach</c> を送り直す。</summary>
    public void OnRuntimeReady()
    {
        _runtimeReady = true;
        _attached = false;
        _reattachCount = 0;
        TryAttach();
    }

    /// <summary>パネルの大きさ（DIP）が変わった。つながっているときは、最新の大きさを残す（<see cref="FlushPendingResize"/> で送る）。</summary>
    public void OnSizeChanged(double widthDip, double heightDip)
    {
        _widthDip = widthDip;
        _heightDip = heightDip;
        QueueResize();
        TryAttach();
    }

    /// <summary>DPI が変わった（別の画面へ動かした、拡大率を変えた）。物理ピクセルの大きさが変わるので、<see cref="OnSizeChanged"/> と同じに扱う。</summary>
    public void OnDpiChanged(int dpi)
    {
        _dpi = dpi > 0 ? dpi : 96;
        QueueResize();
        TryAttach();
    }

    /// <summary>
    /// 残してある最新の大きさを、<c>ViewResize</c> で送る。途中の大きさは送らない（ドラッグ中の連続の変更で、ランタイムが
    /// ResizeBuffers を繰り返さないため）。呼ぶ側が、描画の前などの短い間隔で呼ぶ。
    /// </summary>
    /// <returns>送ったら true。</returns>
    public bool FlushPendingResize()
    {
        if (_pendingResize is not { } size || !_attached || !_channel.IsConnected)
        {
            return false;
        }
        _pendingResize = null;
        _lastSent = size;
        var message = new ViewResize { ViewId = SceneViewId, Width = size.Width, Height = size.Height, Dpi = _dpi };
        _channel.Send(Envelope.Create(EnvelopeKind.Command, ViewResize.MessageType, message));
        return true;
    }

    /// <summary>DIP の大きさを、DPI 倍率で物理ピクセルにする。端数は四捨五入（0.5 は切り上げ）。</summary>
    public static int ToPhysicalPixels(double dip, int dpi)
    {
        return (int)Math.Round(dip * dpi / DefaultDpi, MidpointRounding.AwayFromZero);
    }

    private (int Width, int Height) CurrentPhysicalSize()
    {
        return (ToPhysicalPixels(_widthDip, _dpi), ToPhysicalPixels(_heightDip, _dpi));
    }

    private void QueueResize()
    {
        if (!_attached)
        {
            return;
        }
        var size = CurrentPhysicalSize();
        if (size.Width <= 0 || size.Height <= 0)
        {
            return;
        }
        // 送った大きさに戻ったら、送らずに済む。
        _pendingResize = size == _lastSent ? null : size;
    }

    private void TryAttach()
    {
        if (_attached || !_hostReady || !_runtimeReady || !_channel.IsConnected)
        {
            return;
        }
        var size = CurrentPhysicalSize();
        if (size.Width <= 0 || size.Height <= 0)
        {
            return;
        }
        var message = new ViewAttach
        {
            ViewId = SceneViewId,
            ParentHwnd = _hostHandle,
            Width = size.Width,
            Height = size.Height,
            Dpi = _dpi,
        };
        _channel.Send(Envelope.Create(EnvelopeKind.Command, ViewAttach.MessageType, message));
        _attached = true;
        _lastSent = size;
        _pendingResize = null;
        _attachCount++;
        OnPropertyChanged(nameof(StatusText));
        OnPropertyChanged(nameof(IsAttached));
        SendLastKnownCamera();
    }

    /// <summary>
    /// <c>ViewAttach</c> のあと、最後に知ったカメラを <c>SetViewCamera</c> で送り直す。ランタイムを起動し直しても、カメラが
    /// 既定に戻らないため。知らなければ送らない。
    /// </summary>
    private void SendLastKnownCamera()
    {
        if (CameraState.LastCamera(SceneViewId) is not { } camera)
        {
            return;
        }
        var message = new SetViewCamera
        {
            ViewId = SceneViewId,
            Position = ViewCameraState.WriteVector3(camera.Position),
            Rotation = ViewCameraState.WriteQuaternion(camera.Rotation),
            // 止まっているあいだにツールバーで変えた速度を、記録の古い速度で上書きしない。
            Speed = Options.CameraSpeed,
            Distance = camera.Distance,
        };
        _channel.Send(Envelope.Create(EnvelopeKind.Command, SetViewCamera.MessageType, message));
    }

    private void OnMessageReceived(Envelope envelope)
    {
        if (envelope.Kind == EnvelopeKind.Event && envelope.Type == RuntimeReady.MessageType)
        {
            OnRuntimeReady();
        }
    }

    private void OnDisconnected()
    {
        // ランタイムが終わった。次の RuntimeReady で、また Attach する。
        _runtimeReady = false;
        _attached = false;
        _pendingResize = null;
        ParticlePreview.Reset();
        OnPropertyChanged(nameof(IsAttached));
    }

    private sealed class DisconnectedChannel : IRuntimeChannel
    {
        public bool IsConnected => false;

        public event Action? Connected
        {
            add { }
            remove { }
        }

        public event Action? Disconnected
        {
            add { }
            remove { }
        }

        public event Action<Envelope>? MessageReceived
        {
            add { }
            remove { }
        }

        public SendResult Send(Envelope envelope) => SendResult.NotConnected;
    }
}
