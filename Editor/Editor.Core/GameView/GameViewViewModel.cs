using System.Numerics;
using System.Text.Json;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Shell;

namespace SDEngine.Editor.Core.GameView;

/// <summary>
/// Game View のパネル。Tag が MainCamera のカメラの出力を、ランタイムが入れ物（WPF の <c>HwndHost</c>）の中に描く。
/// ツールバー: Camera 欄（<c>GameViewState</c> の名前。表示だけで選べない。無いときは「なし」）、Aspect、Res（既定は Panel）、Stats。
/// Aspect と Res の枠は、ここで決める。パネルの大きさ（DIP）と DPI から物理ピクセルの枠を出し、入れ物をその大きさにして
/// パネルの中央に置く（余白は黒）。ランタイムは、入れ物いっぱいに描く。Res が Panel のときは、Aspect の比でパネルに収まる最大
/// （Free Aspect はパネル全体）。Res を固定したときは、その解像度の枠にし、パネルに収まらなければ同じ比で縮める。Aspect は使わない。
/// 選択は、設定のフォルダのファイルに残す。
/// </summary>
[EditorPanel(PanelIds.Game, "Game")]
public sealed class GameViewViewModel : ObservableObject, IRuntimeViewTarget
{
    /// <summary>Game View のビュー ID（ランタイムの <c>GAME_VIEW_ID</c>）。</summary>
    public const int GameViewId = 1;

    /// <summary>メインカメラが無いときの、Camera 欄の表示。</summary>
    public const string NoCameraText = "なし";

    private const string PanelResolution = "Panel";

    private const double DefaultDpi = 96.0;

    // 並びと値は、ランタイムの GAME_VIEW_ASPECTS、GAME_VIEW_RESOLUTIONS（RenderPipeline/GameViewLayout.h）と同じにする。
    // Wire は SetViewOptions.aspect に載せる文字列。
    private static readonly (string Name, string Wire, int Num, int Den)[] Aspects =
    [
        ("Free Aspect", "free", 0, 0),
        ("16:9", "16:9", 16, 9),
        ("16:10", "16:10", 16, 10),
        ("4:3", "4:3", 4, 3),
    ];

    private static readonly (string Name, int Width, int Height)[] Resolutions =
    [
        (PanelResolution, 0, 0),
        ("1920x1080", 1920, 1080),
        ("1280x720", 1280, 720),
    ];

    private readonly IRuntimeChannel? _channel;
    private readonly string? _settingsFile;
    private string _selectedAspect = Aspects[0].Name;
    private string _selectedResolution = PanelResolution;
    private bool _showStats;
    private string _mainCameraName = "";
    private long _hostHandle;
    private double _panelWidthDip;
    private double _panelHeightDip;
    private int _dpi = 96;
    private double _hostWidth;
    private double _hostHeight;
    private bool _hostReady;
    private bool _runtimeReady;
    private bool _attached;
    private (int Width, int Height) _frame;
    private (int Width, int Height)? _pendingResize;
    private (int Width, int Height) _lastSent;
    private int _attachCount;
    private int _detachCount;

    /// <summary>つながっていない状態で作る（パネルの登録が、引数なしで作れるようにするため）。何も送らず、選択も残さない。</summary>
    public GameViewViewModel()
        : this(null)
    {
    }

    /// <param name="channel">ランタイムへの送信の窓口。null なら何も送らない。</param>
    /// <param name="settingsFile">選択を残すファイル。null なら残さない。</param>
    public GameViewViewModel(IRuntimeChannel? channel, string? settingsFile = null)
    {
        _channel = channel;
        _settingsFile = settingsFile;
        AspectChoices = [.. Aspects.Select(aspect => aspect.Name)];
        ResolutionChoices = [.. Resolutions.Select(resolution => resolution.Name)];
        Load();
        if (channel is not null)
        {
            channel.MessageReceived += OnMessageReceived;
            channel.Disconnected += OnDisconnected;
        }
    }

    private IPlaybackControls? _playback;
    private bool _muteAudio;

    /// <summary>再生の状態。パネルが枠の色に使う。浮かせたパネルはメインウィンドウの DataContext を引けないため、ここに持つ。</summary>
    public IPlaybackControls? Playback
    {
        get => _playback;
        set => SetProperty(ref _playback, value);
    }

    public IReadOnlyList<string> AspectChoices { get; }

    public IReadOnlyList<string> ResolutionChoices { get; }

    /// <summary>Camera 欄は表示だけ。描くカメラは、Tag が MainCamera のカメラに決まっている。</summary>
    public bool IsCameraSelectable => false;

    /// <summary>ランタイムから大きさを受け取る前に使う、UI を置く画面の大きさ（px）。</summary>
    public static Vector2 DefaultUiScreenSize { get; } = new(1920, 1080);

    /// <summary>
    /// UI を置く画面の大きさ（px）。ランタイムが Game View の描く大きさを決めて送る。
    /// 切断中は、最後に受け取った値を保つ（切断中の編集が、直前と同じ結果になるため）。
    /// </summary>
    public Vector2 UiScreenSize { get; private set; } = DefaultUiScreenSize;

    /// <summary>Camera 欄の表示。メインカメラの名前。無いときは「なし」。</summary>
    public string CameraText => _mainCameraName.Length > 0 ? _mainCameraName : NoCameraText;

    /// <summary>Res を固定したときは、Aspect は使わないので選べない。</summary>
    public bool IsAspectEnabled => _selectedResolution == PanelResolution;

    public string SelectedAspect
    {
        get => _selectedAspect;
        set
        {
            // ComboBox は、結び直すときに null を入れる。選択肢に無い値は無視する。
            if (value == _selectedAspect || !AspectChoices.Contains(value))
            {
                return;
            }
            _selectedAspect = value;
            OnPropertyChanged();
            OnSelectionChanged();
        }
    }

    public string SelectedResolution
    {
        get => _selectedResolution;
        set
        {
            if (value == _selectedResolution || !ResolutionChoices.Contains(value))
            {
                return;
            }
            _selectedResolution = value;
            OnPropertyChanged();
            OnPropertyChanged(nameof(IsAspectEnabled));
            OnSelectionChanged();
        }
    }

    public bool ShowStats
    {
        get => _showStats;
        set
        {
            if (SetProperty(ref _showStats, value))
            {
                OnSelectionChanged();
            }
        }
    }

    /// <summary>
    /// シーンの音を消すか。ランタイムに 1 つ命令を送り、設定のファイルに残す。再生を止めても変わらない。
    /// 試し聞きには効かない。
    /// </summary>
    public bool MuteAudio
    {
        get => _muteAudio;
        set
        {
            if (SetProperty(ref _muteAudio, value))
            {
                if (_runtimeReady)
                {
                    SendMuteAudio();
                }
                Save();
            }
        }
    }

    /// <summary>入れ物の幅（DIP）。パネルが、入れ物をこの大きさにして中央に置く。</summary>
    public double HostWidth
    {
        get => _hostWidth;
        private set => SetProperty(ref _hostWidth, value);
    }

    /// <summary>入れ物の高さ（DIP）。</summary>
    public double HostHeight
    {
        get => _hostHeight;
        private set => SetProperty(ref _hostHeight, value);
    }

    /// <summary><c>ViewAttach</c> を送っていて、まだ切り離されていない。</summary>
    public bool IsAttached => _attached;

    /// <summary>入れ物の <c>AutomationProperties.ItemStatus</c> に結ぶ。<c>attach=1;detach=0</c> の形（Scene View と同じ）。</summary>
    public string StatusText => $"attach={_attachCount};detach={_detachCount}";

    /// <summary>パネルの中の、Game View を置く領域の大きさ（DIP）が変わった。枠を決め直す。</summary>
    public void OnPanelSizeChanged(double widthDip, double heightDip)
    {
        _panelWidthDip = widthDip;
        _panelHeightDip = heightDip;
        UpdateFrame();
        TryAttach();
    }

    /// <summary>入れ物ができた。大きさは使わない（枠はパネルの大きさからここで決め、入れ物がそれに従う）。</summary>
    public void OnHostReady(long hwnd, double widthDip, double heightDip, int dpi)
    {
        _hostHandle = hwnd;
        _dpi = dpi > 0 ? dpi : 96;
        _hostReady = true;
        // 入れ物を作り直した（HWND が変わった）ときは、送り直す。
        _attached = false;
        UpdateFrame();
        TryAttach();
    }

    /// <summary>入れ物が無くなった。つながっていれば <c>ViewDetach</c> を送る。</summary>
    public void OnHostDestroyed()
    {
        _hostReady = false;
        if (_attached && _channel is { IsConnected: true })
        {
            _channel.Send(Envelope.Create(
                EnvelopeKind.Command, ViewDetach.MessageType, new ViewDetach { ViewId = GameViewId }));
            _detachCount++;
        }
        _attached = false;
        _pendingResize = null;
        OnPropertyChanged(nameof(StatusText));
        OnPropertyChanged(nameof(IsAttached));
    }

    /// <summary>入れ物の大きさの変化は使わない（入れ物の大きさは、ここで決めた枠に従っているだけ）。</summary>
    public void OnSizeChanged(double widthDip, double heightDip)
    {
    }

    /// <summary>DPI が変わった。物理ピクセルの枠が変わる。</summary>
    public void OnDpiChanged(int dpi)
    {
        _dpi = dpi > 0 ? dpi : 96;
        UpdateFrame();
        TryAttach();
    }

    /// <summary>残してある最新の枠の大きさを、<c>ViewResize</c> で送る。途中の大きさは送らない（Scene View と同じ）。</summary>
    /// <returns>送ったら true。</returns>
    public bool FlushPendingResize()
    {
        if (_pendingResize is not { } size || !_attached || _channel is not { IsConnected: true })
        {
            return false;
        }
        _pendingResize = null;
        _lastSent = size;
        var message = new ViewResize { ViewId = GameViewId, Width = size.Width, Height = size.Height, Dpi = _dpi };
        _channel.Send(Envelope.Create(EnvelopeKind.Command, ViewResize.MessageType, message));
        return true;
    }

    private void OnSelectionChanged()
    {
        UpdateFrame();
        Save();
        SendOptions();
    }

    // 入れ物はパネル全体（物理ピクセル）。その中で描く大きさ、絵を出す範囲、余白は、Aspect と Res から
    // ランタイムの ComputeGameViewLayout だけが決める（SetViewOptions で送る）。
    private void UpdateFrame()
    {
        _frame = (
            Math.Max(0, SceneViewViewModel.ToPhysicalPixels(_panelWidthDip, _dpi)),
            Math.Max(0, SceneViewViewModel.ToPhysicalPixels(_panelHeightDip, _dpi)));
        HostWidth = _frame.Width * DefaultDpi / _dpi;
        HostHeight = _frame.Height * DefaultDpi / _dpi;
        if (_attached && _frame.Width > 0 && _frame.Height > 0)
        {
            // 送った大きさに戻ったら、送らずに済む。
            _pendingResize = _frame == _lastSent ? null : _frame;
        }
    }

    private void TryAttach()
    {
        if (_attached || !_hostReady || !_runtimeReady || _channel is not { IsConnected: true })
        {
            return;
        }
        if (_frame.Width <= 0 || _frame.Height <= 0)
        {
            return;
        }
        var message = new ViewAttach
        {
            ViewId = GameViewId,
            ParentHwnd = _hostHandle,
            Width = _frame.Width,
            Height = _frame.Height,
            Dpi = _dpi,
            Kind = "game",
        };
        _channel.Send(Envelope.Create(EnvelopeKind.Command, ViewAttach.MessageType, message));
        _attached = true;
        _lastSent = _frame;
        _pendingResize = null;
        _attachCount++;
        OnPropertyChanged(nameof(StatusText));
        OnPropertyChanged(nameof(IsAttached));
        // ランタイムを起動し直しても、選択が既定に戻らないため。
        SendOptions();
    }

    /// <summary>今の選択を載せた <c>SetViewOptions</c> を送る。<c>ViewAttach</c> の前は送らない（<c>ViewAttach</c> のあとに送る）。</summary>
    private void SendOptions()
    {
        if (!_attached || _channel is not { IsConnected: true })
        {
            return;
        }
        var aspect = Array.Find(Aspects, item => item.Name == _selectedAspect);
        var resolution = Array.Find(Resolutions, item => item.Name == _selectedResolution);
        var message = new SetViewOptions
        {
            ViewId = GameViewId,
            ShowStats = _showStats,
            Aspect = aspect.Wire,
            Resolution = new ViewResolution { Width = resolution.Width, Height = resolution.Height },
        };
        _channel.Send(Envelope.Create(EnvelopeKind.Command, SetViewOptions.MessageType, message));
    }

    private void OnMessageReceived(Envelope envelope)
    {
        if (envelope.Kind != EnvelopeKind.Event)
        {
            return;
        }
        if (envelope.Type == RuntimeReady.MessageType)
        {
            _runtimeReady = true;
            _attached = false;
            TryAttach();
            // ランタイムの既定はオフなので、オンのときだけ送る。
            if (_muteAudio)
            {
                SendMuteAudio();
            }
        }
        else if (envelope.Type == GameViewState.MessageType)
        {
            var state = envelope.ReadBody<GameViewState>();
            _mainCameraName = state.MainCameraName;
            // 大きさが 0 以下の値は、Game View がまだ描いていないときの値なので、前の値を保つ。
            if (state.ScreenWidth > 0 && state.ScreenHeight > 0)
            {
                UiScreenSize = new Vector2(state.ScreenWidth, state.ScreenHeight);
            }
            OnPropertyChanged(nameof(CameraText));
        }
    }

    private void SendMuteAudio()
    {
        if (_channel is { IsConnected: true })
        {
            _channel.Send(Envelope.Create(EnvelopeKind.Command, SetAudioMute.MessageType, new SetAudioMute { Muted = _muteAudio }));
        }
    }

    private void OnDisconnected()
    {
        // ランタイムが終わった。次の RuntimeReady で、また Attach する。
        _runtimeReady = false;
        _attached = false;
        _pendingResize = null;
        OnPropertyChanged(nameof(IsAttached));
    }

    private void Load()
    {
        if (_settingsFile is null || !File.Exists(_settingsFile))
        {
            return;
        }
        try
        {
            var saved = JsonSerializer.Deserialize<SavedSelection>(File.ReadAllText(_settingsFile));
            if (saved is null)
            {
                return;
            }
            if (AspectChoices.Contains(saved.Aspect))
            {
                _selectedAspect = saved.Aspect;
            }
            if (ResolutionChoices.Contains(saved.Resolution))
            {
                _selectedResolution = saved.Resolution;
            }
            _showStats = saved.ShowStats;
            _muteAudio = saved.MuteAudio;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException)
        {
            // 読めない設定は捨てて、既定で始める。
        }
    }

    private void Save()
    {
        if (_settingsFile is null)
        {
            return;
        }
        try
        {
            if (Path.GetDirectoryName(_settingsFile) is { Length: > 0 } directory)
            {
                Directory.CreateDirectory(directory);
            }
            File.WriteAllText(
                _settingsFile, JsonSerializer.Serialize(new SavedSelection(_selectedAspect, _selectedResolution, _showStats, _muteAudio)));
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            // 残せなくても、表示は続ける（次の起動で既定に戻るだけ）。
        }
    }

    private sealed record SavedSelection(string Aspect, string Resolution, bool ShowStats, bool MuteAudio = false);
}
