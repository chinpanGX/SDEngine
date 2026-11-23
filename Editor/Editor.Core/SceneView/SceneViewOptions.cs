using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// 1 つのビューの表示の設定の持ち主（FR-SV-03）。<c>SetViewOptions</c> を送るのは、このクラスだけ。
/// どの値が変わっても、つないだときも、今の値をすべて載せた <c>SetViewOptions</c> を送る（最新が勝つ制御のコマンド。部分送りにしない）。
/// つながっていないあいだは送らない。値はエディタを閉じると忘れる。
/// いまは <c>viewId</c>、<c>cameraSpeed</c>、スナップの刻み <c>snap</c>（FR-PLC-04）を持つ。Gizmos の表示（FR-SV-06）、描画モード（FR-SV-08）は、
/// それぞれの要件がここに足す。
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
    /// グリッドスナップの刻み（移動はメートル、回転は度、拡大は倍率）。既定は Q-PLC-02 の値で、次の起動には引き継がない。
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
            new SetViewOptions { ViewId = ViewId, CameraSpeed = _cameraSpeed, Snap = _snap }));
    }
}
