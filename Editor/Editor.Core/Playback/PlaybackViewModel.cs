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
/// Time Scale は FR-TIME-03 でランタイムにつなぐ。それまでは値を持つだけ。
/// </summary>
public sealed class PlaybackViewModel : ObservableObject, IPlaybackControls
{
    public const string Stopped = "stopped";
    public const string Playing = "playing";
    public const string Paused = "paused";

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
    }

    public ICommand PlayCommand => _play;

    public ICommand PauseCommand => _pause;

    /// <summary>Paused のときだけ使える。</summary>
    public ICommand StepCommand => _step;

    /// <summary>ランタイムが確認した再生の状態（<c>stopped</c> / <c>playing</c> / <c>paused</c>）。</summary>
    public string State => _state;

    public double TimeScale
    {
        get => _timeScale;
        set => SetProperty(ref _timeScale, value);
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

    private void Send(string state, bool stepFrame)
    {
        var message = new SetPlayState { State = state, StepFrame = stepFrame };
        _send(Envelope.Create(EnvelopeKind.Command, SetPlayState.MessageType, message));
    }
}
