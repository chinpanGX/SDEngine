using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Playback;

/// <summary>
/// 再生、一時停止、コマ送りのコマンド。押したら <c>SetPlayState</c>（制御のコマンド。seq 無し）を送る。
/// 表示の状態（<see cref="State"/>）は、送った値ではなく、ランタイムが返す <c>PlayStateChanged</c> で更新する
/// （ランタイムが確認した状態だけを見せる）。接続が切れたら <c>stopped</c> に戻す。
/// 停止は、<c>SetPlayState(stopped)</c> を送り、続けて <see cref="SyncSession"/> に全体送り（きっかけ <c>PlayStop</c>）を頼む。
/// 再生中に再生のコマンドを押したときも、停止になる（停止のボタンは無い）。確認した状態は <see cref="SyncSession.PlayState"/> にも写す。
/// Time Scale は 0〜4 に丸め、変わったら <c>SetTimeScale</c> を送る。シーンにもエディタの設定にも保存せず、
/// エディタを開いている間だけの値にする。ランタイムは既定 1 で始まるので、つなぎ直したときに 1 でなければ送り直す。
/// </summary>
public sealed class PlaybackViewModel : ObservableObject, IPlaybackControls
{
    public const string Stopped = "stopped";
    public const string Playing = "playing";

    /// <summary>スクリプトのビルドが失敗している間に再生を押したときの Error。</summary>
    public const string PlayBlockedByBuildErrorMessage = "スクリプトのビルドエラーを直すまで、再生を始められません";
    public const string Paused = "paused";

    /// <summary>Time Scale の範囲。丸めはエディタが行い、ランタイムは受け取った値をそのまま使う。</summary>
    public const double MinTimeScale = 0.0;

    public const double MaxTimeScale = 4.0;

    private readonly Action<Envelope> _send;
    private readonly RelayCommand _play;
    private readonly RelayCommand _pause;
    private readonly RelayCommand _step;
    private readonly RelayCommand _stop;
    private SyncSession? _sync;
    private string _state = Stopped;
    private double _timeScale = 1.0;
    private Func<bool>? _isPlayBlocked;
    private Action<string>? _reportError;
    private Func<string>? _playScenePath;

    /// <param name="send">メッセージを送る関数。つながっていないときに送るかどうかは、呼ぶ側が決める。</param>
    public PlaybackViewModel(Action<Envelope> send)
    {
        _send = send;
        _play = new RelayCommand(OnPlayPressed);
        _stop = new RelayCommand(Stop);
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

    /// <summary>
    /// 再生を始めない条件と、そのときの Error の出し先を結ぶ。条件を持つもの（スクリプトのビルド）は、
    /// この ViewModel より後に作られることがあるので、コンストラクタではなく後から結ぶ。
    /// 再生のボタンは無効にせず、押されたときに Error を出す（押しても反応しない理由を見せるため）。
    /// </summary>
    public void BlockPlayWhile(Func<bool> isBlocked, Action<string> reportError)
    {
        _isPlayBlocked = isBlocked;
        _reportError = reportError;
    }

    /// <summary>
    /// 編集中のシーンのパスを返す関数を結ぶ。結んだときだけ、停止から再生にする前に <c>SetPlayScene</c> を送る。
    /// 一時停止からの再開では送らない（再生を始めたときのシーンは変わらないため）。
    /// パスを持つもの（プロジェクト）は、この ViewModel より後に作られることがあるので、後から結ぶ。
    /// </summary>
    public void SendPlaySceneFrom(Func<string> scenePath)
    {
        _playScenePath = scenePath;
    }

    /// <summary>再生する。再生中に押すと停止（<see cref="StopCommand"/>）になる。</summary>
    public ICommand PlayCommand => _play;

    public ICommand PauseCommand => _pause;

    /// <summary>停止: <c>SetPlayState(stopped)</c> を送り、全体送り（<c>PlayStop</c>）を頼む。エディタのデータは再生の影響を受けないので、そのまま送る（再生中の編集は残す）。</summary>
    public ICommand StopCommand => _stop;

    /// <summary>Paused のときだけ使える。</summary>
    public ICommand StepCommand => _step;

    /// <summary>ランタイムが確認した再生の状態（<c>stopped</c> / <c>playing</c> / <c>paused</c>）。</summary>
    public string State => _state;

    /// <summary>再生中と一時停止中に真。エディタに再生中の色を重ねる。</summary>
    public bool IsPlayTintVisible => _state != Stopped;

    /// <summary>再生中に真。再生ボタンを塗る。</summary>
    public bool IsPlayHighlighted => _state == Playing;

    /// <summary>一時停止中に真。一時停止ボタンを塗る。</summary>
    public bool IsPauseHighlighted => _state == Paused;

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

    /// <summary>停止のあとの全体送りと、再生状態ごとの digest の判定（<see cref="WriterPolicy"/>）に使う同期を結ぶ。</summary>
    public void AttachSync(SyncSession session)
    {
        _sync = session;
        session.PlayState = _state;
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
            OnPropertyChanged(nameof(IsPlayTintVisible));
            OnPropertyChanged(nameof(IsPlayHighlighted));
            OnPropertyChanged(nameof(IsPauseHighlighted));
            if (_sync is not null)
            {
                _sync.PlayState = state;
            }
            _play.NotifyCanExecuteChanged();
            _pause.NotifyCanExecuteChanged();
            _step.NotifyCanExecuteChanged();
        }
    }

    // 再生中は停止、ほかは再生。
    private void OnPlayPressed()
    {
        if (_state == Playing)
        {
            Stop();
        }
        else if (_isPlayBlocked?.Invoke() == true)
        {
            _reportError?.Invoke(PlayBlockedByBuildErrorMessage);
        }
        else
        {
            if (_state == Stopped && _playScenePath is not null)
            {
                var message = new SetPlayScene { Path = _playScenePath() };
                _send(Envelope.Create(EnvelopeKind.Command, SetPlayScene.MessageType, message));
            }
            Send(Playing, false);
        }
    }

    private void Stop()
    {
        Send(Stopped, false);
        _sync?.RequestFullResync(SyncReason.PlayStop);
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
