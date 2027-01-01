using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Animator;

/// <summary>
/// 再生中の Animator の値。停止、切断、対象の変更、隠したときに捨てる。UI スレッドだけで使う。
/// ランタイムへの購読は、パネルが見えていて、再生中（一時停止を含む）で、対象があるときだけ、対象を入れる。ほかは空を送る。
/// </summary>
public sealed class AnimatorLiveState : ObservableObject, IDisposable
{
    private readonly IRuntimeChannel _channel;
    private readonly PlaybackViewModel _playback;
    private EntityId? _target;
    private bool _isVisible;
    private AnimatorStateChanged? _current;
    // 前に送った購読。まだ何も送っていなければ、空を送ったとみなす。
    private string _subscribed = string.Empty;

    public AnimatorLiveState(IRuntimeChannel channel, PlaybackViewModel playback)
    {
        _channel = channel;
        _playback = playback;
        _channel.Connected += OnConnected;
        _channel.Disconnected += OnDisconnected;
        _playback.PropertyChanged += OnPlaybackChanged;
    }

    /// <summary>値を受ける Animator のエンティティ。</summary>
    public EntityId? Target
    {
        get => _target;
        set
        {
            if (SetProperty(ref _target, value))
            {
                Current = null;
                Subscribe();
            }
        }
    }

    /// <summary>パネルが見えている。偽のあいだは、購読を止める。</summary>
    public bool IsVisible
    {
        get => _isVisible;
        set
        {
            if (SetProperty(ref _isVisible, value))
            {
                Current = null;
                Subscribe();
            }
        }
    }

    /// <summary>受けていなければ null。</summary>
    public AnimatorStateChanged? Current
    {
        get => _current;
        private set
        {
            // 受けるたびに知らせる。record の比べ方では、並びの中身が同じでも違うとみなすため、比べない。
            if (_current is not null || value is not null)
            {
                _current = value;
                OnPropertyChanged();
            }
        }
    }

    /// <summary>再生中と一時停止中に真。</summary>
    public bool IsPlaying => _playback.State != PlaybackViewModel.Stopped;

    /// <summary>受け取りを登録する。1 つの種類に受け手は 1 つなので、1 回だけ呼ぶ。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<AnimatorStateChanged>(Receive);
    }

    public void Receive(AnimatorStateChanged message)
    {
        if (IsPlaying && IsVisible && _target is { } target && message.Entity == target.ToString())
        {
            Current = message;
        }
    }

    /// <summary>対象のパラメータを書く。再生中でないか、対象が無いか、切れていれば、何もしない。</summary>
    public void SetParameter(string name, JsonValue value)
    {
        if (IsPlaying && _channel.IsConnected && _target is { } target)
        {
            _channel.Send(Envelope.Create(
                EnvelopeKind.Command,
                SetAnimatorParameter.MessageType,
                new SetAnimatorParameter { Entity = target.ToString(), Name = name, Value = value }));
        }
    }

    public void Dispose()
    {
        _channel.Connected -= OnConnected;
        _channel.Disconnected -= OnDisconnected;
        _playback.PropertyChanged -= OnPlaybackChanged;
    }

    private string Wanted => IsVisible && IsPlaying && _target is { } target ? target.ToString() : string.Empty;

    private void Subscribe(bool always = false)
    {
        var wanted = Wanted;
        if (!_channel.IsConnected || (wanted == _subscribed && !always))
        {
            return;
        }
        _subscribed = wanted;
        _channel.Send(Envelope.Create(
            EnvelopeKind.Command, SubscribeAnimatorState.MessageType, new SubscribeAnimatorState { Entity = wanted }));
    }

    // 起動し直したランタイムは、前の購読を持たない。
    private void OnConnected()
    {
        Subscribe(true);
    }

    private void OnDisconnected()
    {
        _subscribed = string.Empty;
        Current = null;
    }

    private void OnPlaybackChanged(object? sender, System.ComponentModel.PropertyChangedEventArgs e)
    {
        if (e.PropertyName != nameof(PlaybackViewModel.State))
        {
            return;
        }
        if (!IsPlaying)
        {
            Current = null;
        }
        OnPropertyChanged(nameof(IsPlaying));
        Subscribe();
    }
}
