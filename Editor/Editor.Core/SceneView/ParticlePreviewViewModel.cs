using System.Globalization;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// 試し再生の小さな窓。速さのほかの値は、ランタイムの知らせだけから決める。
/// シーンのデータは持たず、変えない。Undo にも積まない。
/// </summary>
public sealed class ParticlePreviewViewModel : ObservableObject
{
    /// <summary>ランタイムの <c>ParticlePreview::MAX_SPEED</c> と同じ。</summary>
    public const float MaxSpeed = 100f;

    private readonly IRuntimeChannel _channel;
    private bool _isVisible;
    private string _playState = "stopped";
    private float _time;
    private float _speed = 1f;

    public ParticlePreviewViewModel(IRuntimeChannel channel)
    {
        _channel = channel;
        PlayCommand = new RelayCommand(() => SendControl("play"));
        PauseCommand = new RelayCommand(() => SendControl("pause"));
        RestartCommand = new RelayCommand(() => SendControl("restart"));
        StopCommand = new RelayCommand(() => SendControl("stop"));
    }

    /// <summary>ランタイムが、選んだ Particle System を試し再生しているあいだだけ真。</summary>
    public bool IsVisible => _isVisible;

    /// <summary><c>stopped</c>、<c>playing</c>、<c>paused</c>。</summary>
    public string PlayState => _playState;

    /// <summary>組を始めてから進めた秒数。小数 2 桁。</summary>
    public string TimeText => _time.ToString("0.00", CultureInfo.InvariantCulture);

    /// <summary>
    /// 試し再生の速さ。0〜<see cref="MaxSpeed"/> に収める。有限でない値は捨てる。
    /// 値が変わらないときも、変更の通知を出す。ランタイムから知らせが来ず、欄に入れた数が残るため。
    /// </summary>
    public float Speed
    {
        get => _speed;
        set
        {
            if (float.IsFinite(value))
            {
                var clamped = Math.Clamp(value, 0f, MaxSpeed);
                if (clamped != _speed)
                {
                    _speed = clamped;
                    Send(SetParticlePreviewSpeed.MessageType, new SetParticlePreviewSpeed { Speed = clamped });
                }
            }
            OnPropertyChanged();
        }
    }

    public IRelayCommand PlayCommand { get; }

    public IRelayCommand PauseCommand { get; }

    public IRelayCommand RestartCommand { get; }

    public IRelayCommand StopCommand { get; }

    /// <summary><c>ParticlePreviewState</c> の受け手を足す。届いた速さは、表示だけを直し、送り返さない。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<ParticlePreviewState>(message => Apply(message.IsActive, message.PlayState, message.Time, message.Speed));
    }

    /// <summary>ランタイムが切れたときに、窓を消す。速さは、次のランタイムの既定と同じ 1 に戻す。</summary>
    public void Reset()
    {
        Apply(false, "stopped", 0f, 1f);
    }

    // 変わった項目だけを通知する。再生中は時刻の知らせが続けて届く。
    // そのたびに Speed の通知を出すと、速さの欄に入力している途中の文字が、元の値に戻る。
    private void Apply(bool isVisible, string playState, float time, float speed)
    {
        SetProperty(ref _isVisible, isVisible, nameof(IsVisible));
        SetProperty(ref _playState, playState, nameof(PlayState));
        SetProperty(ref _time, time, nameof(TimeText));
        SetProperty(ref _speed, speed, nameof(Speed));
    }

    private void SendControl(string action)
    {
        Send(ControlParticlePreview.MessageType, new ControlParticlePreview { Action = action });
    }

    private void Send<T>(string type, T body)
        where T : notnull
    {
        if (_channel.IsConnected)
        {
            _channel.Send(Envelope.Create(EnvelopeKind.Command, type, body));
        }
    }
}
