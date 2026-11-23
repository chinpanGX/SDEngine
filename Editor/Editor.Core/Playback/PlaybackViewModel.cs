using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Playback;

/// <summary>
/// 再生、一時停止、コマ送りのコマンド（FR-TIME-01）。押したら <c>SetPlayState</c>（制御のコマンド。seq 無し）を送る。
/// 表示の状態（<see cref="State"/>）は、送った値ではなく、ランタイムが返す <c>PlayStateChanged</c> で更新する
/// （ランタイムが確認した状態だけを見せる）。接続が切れたら <c>stopped</c> に戻す（notes C §3）。
/// Time Scale（FR-TIME-03）は 0〜4 に丸め、変わったら <c>SetTimeScale</c> を送る。シーンにもエディタの設定にも保存せず、
/// エディタを開いている間だけの値にする。ランタイムは既定 1 で始まるので、つなぎ直したときに 1 でなければ送り直す。
/// </summary>
public sealed class PlaybackViewModel : ObservableObject, IPlaybackControls
{
    public const string Stopped = "stopped";
    public const string Playing = "playing";
    public const string Paused = "paused";

    /// <summary>Time Scale の範囲（N-17-06）。丸めはエディタが行い、ランタイムは受け取った値をそのまま使う。</summary>
    public const double MinTimeScale = 0.0;

    public const double MaxTimeScale = 4.0;

    private readonly Action<Envelope> _send;
    private readonly RelayCommand _play;
    private readonly RelayCommand _pause;
    private readonly RelayCommand _step;
    private string _state = Stopped;
    private double _timeScale = 1.0;

    /// <param name="send">メッセージを送る関数。つながっていないときに送るかどうかは、呼ぶ側が決める。</param>
    public PlaybackViewModel(Action<Envelope> send)
    {
        _send = send;
        _play = new RelayCommand(() => Send(Playing, false), () => _state != Playing);
        _pause = new RelayCommand(() => Send(Paused, false), () => _state == Playing);
        _step = new RelayCommand(() => Send(Paused, true), () => _state == Paused);
    }

    /// <summary>窓口がつながっているときだけ送り、切れたら状態を <c>stopped</c> に戻す。</summary>
    public PlaybackViewModel(IRuntimeChannel channel)
        : this(envelope =>
        {
            if (channel.IsConnected)
            {
                channel.Send(envelope);
            }
        })
    {
        channel.Disconnected += () => OnPlayStateChanged(Stopped);
        // 起動し直したランタイムは Time Scale 1 で始まる。今の値が 1 でなければ、つないだときに 1 回送る。
        channel.Connected += () =>
        {
            if (_timeScale != 1.0)
            {
                SendTimeScale();
            }
        };
    }

    public ICommand PlayCommand => _play;

    public ICommand PauseCommand => _pause;

    /// <summary>Paused のときだけ使える。</summary>
    public ICommand StepCommand => _step;

    /// <summary>ランタイムが確認した再生の状態（<c>stopped</c> / <c>playing</c> / <c>paused</c>）。</summary>
    public string State => _state;

    /// <summary>Time Scale（0〜4、既定 1）。範囲の外は丸める。数でない値は無視する。変わったら <c>SetTimeScale</c> を送る。</summary>
    public double TimeScale
    {
        get => _timeScale;
        set
        {
            if (double.IsNaN(value))
            {
                return;
            }
            var clamped = Math.Clamp(value, MinTimeScale, MaxTimeScale);
            if (SetProperty(ref _timeScale, clamped))
            {
                SendTimeScale();
            }
            else if (clamped != value)
            {
                // 欄に入れた値と丸めた値が違うとき、欄を丸めた値に戻す。
                OnPropertyChanged();
            }
        }
    }

    /// <summary><c>PlayStateChanged</c> の受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<PlayStateChanged>(message => OnPlayStateChanged(message.State));
    }

    /// <summary>ランタイムが返した状態を反映する。知らない文字列は無視する。</summary>
    public void OnPlayStateChanged(string state)
    {
        if (state is not (Stopped or Playing or Paused))
        {
            return;
        }
        if (SetProperty(ref _state, state, nameof(State)))
        {
            _play.NotifyCanExecuteChanged();
            _pause.NotifyCanExecuteChanged();
            _step.NotifyCanExecuteChanged();
        }
    }

    private void SendTimeScale()
    {
        var message = new SetTimeScale { TimeScale = (float)_timeScale };
        _send(Envelope.Create(EnvelopeKind.Command, SetTimeScale.MessageType, message));
    }

    private void Send(string state, bool stepFrame)
    {
        var message = new SetPlayState { State = state, StepFrame = stepFrame };
        _send(Envelope.Create(EnvelopeKind.Command, SetPlayState.MessageType, message));
    }
}
