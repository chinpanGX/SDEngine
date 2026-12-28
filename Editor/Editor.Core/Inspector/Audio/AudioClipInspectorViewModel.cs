using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Inspector.Audio;

/// <summary>
/// 音のアセットの Inspector。長さ、周波数、チャンネル数、波形の点を出し、試し聞きを始めて止める。
/// エディタは音を読まない。値は、ランタイムに問い合わせる。このため、ランタイムがつながっているときだけ使える。
/// 表示の状態は、問い合わせの結果だけで決まる。試し聞きの失敗では変わらないので、もう一度押せる。
/// </summary>
public sealed class AudioClipInspectorViewModel : AssetInfoInspectorViewModel
{
    private const string DisconnectedText = "ランタイムを起動すると表示する";
    private const string NoResponseText = "応答が無い";
    private static readonly TimeSpan QueryTimeout = TimeSpan.FromSeconds(30);

    // クラスで 1 つの数え。別の音を選んだあとに、前の音の知らせが同じ番号で届かないようにする。
    private static int s_nextPreviewId;

    private readonly string _guid;
    private readonly IRuntimeChannel _channel;
    private readonly RuntimeQueryService _queries;
    private readonly RelayCommand _togglePreviewCommand;
    // 問い合わせを始めるたびに増やす。前の問い合わせの答えを捨てるために使う。
    private int _queryGeneration;
    private int _previewId;
    private bool _canPreview;
    private bool _disposed;
    private string _lengthText = string.Empty;
    private string _frequencyText = string.Empty;
    private string _channelText = string.Empty;
    private string _errorText = string.Empty;
    private IReadOnlyList<float> _peaks = [];
    private bool _isPreviewing;

    /// <param name="guid">音のアセットの GUID（32 桁）。</param>
    /// <param name="queries">問い合わせの窓口。エディタで 1 つを共有する（応答は corr だけで結び付くため）。</param>
    public AudioClipInspectorViewModel(string path, string guid, IRuntimeChannel channel, RuntimeQueryService queries)
        : base(path)
    {
        _guid = guid;
        _channel = channel;
        _queries = queries;
        _togglePreviewCommand = new RelayCommand(TogglePreview, () => _canPreview);
        _channel.MessageReceived += OnMessageReceived;
        _channel.Disconnected += OnDisconnected;
        if (_channel.IsConnected)
        {
            _ = QueryAsync();
        }
        else
        {
            ErrorText = DisconnectedText;
        }
    }

    public override string KindName => "Audio Clip";

    /// <summary>長さ（分:秒.ミリ秒）。答えが無いときは空。</summary>
    public string LengthText
    {
        get => _lengthText;
        private set => SetProperty(ref _lengthText, value);
    }

    public string FrequencyText
    {
        get => _frequencyText;
        private set => SetProperty(ref _frequencyText, value);
    }

    /// <summary>Mono か Stereo。</summary>
    public string ChannelText
    {
        get => _channelText;
        private set => SetProperty(ref _channelText, value);
    }

    /// <summary>波形の点（0〜1 が 256 個）。答えが無いときは空。</summary>
    public IReadOnlyList<float> Peaks
    {
        get => _peaks;
        private set => SetProperty(ref _peaks, value);
    }

    /// <summary>問い合わせの失敗か、試し聞きの失敗の文。無ければ空。</summary>
    public string ErrorText
    {
        get => _errorText;
        private set => SetProperty(ref _errorText, value);
    }

    public bool IsPreviewing
    {
        get => _isPreviewing;
        private set
        {
            if (SetProperty(ref _isPreviewing, value))
            {
                OnPropertyChanged(nameof(PreviewText));
            }
        }
    }

    public string PreviewText => IsPreviewing ? "Stop" : "Play";

    /// <summary>試し聞きの開始と停止。値が出ているときだけ押せる。</summary>
    public IRelayCommand TogglePreviewCommand => _togglePreviewCommand;

    public override void Dispose()
    {
        if (_disposed)
        {
            return;
        }
        _disposed = true;
        _queryGeneration++;
        _channel.MessageReceived -= OnMessageReceived;
        _channel.Disconnected -= OnDisconnected;
        if (IsPreviewing)
        {
            _channel.Send(Envelope.Create(EnvelopeKind.Command, StopAudioPreview.MessageType, new StopAudioPreview()));
        }
    }

    private static string FormatLength(float seconds)
    {
        var milliseconds = (long)Math.Round(seconds * 1000.0);
        return $"{milliseconds / 60000}:{milliseconds / 1000 % 60:00}.{milliseconds % 1000:000}";
    }

    private async Task QueryAsync()
    {
        var generation = ++_queryGeneration;
        ClearValues(string.Empty);
        try
        {
            var result = await _queries.AskAsync<QueryAudioClip, QueryAudioClipResult>(
                QueryAudioClip.MessageType, new QueryAudioClip { Guid = _guid }, QueryTimeout).ConfigureAwait(true);
            if (generation != _queryGeneration)
            {
                return;
            }
            if (!result.Found)
            {
                ErrorText = result.Error;
                return;
            }
            LengthText = FormatLength(result.LengthSeconds);
            FrequencyText = $"{result.Frequency} Hz";
            ChannelText = result.ChannelCount == 1 ? "Mono" : "Stereo";
            Peaks = result.Peaks;
            SetCanPreview(true);
        }
        catch (TimeoutException)
        {
            if (generation == _queryGeneration)
            {
                ErrorText = NoResponseText;
            }
        }
        catch (InvalidOperationException e)
        {
            // 切断は OnDisconnected が番号を進めるので、ここには、つながっているのに送れなかったときだけ来る。
            if (generation == _queryGeneration)
            {
                ErrorText = e.Message;
            }
        }
    }

    // 値を消し、ボタンを押せなくする。鳴らしていた試し聞きは、命令を送らずに、表示だけを戻す。
    private void ClearValues(string error)
    {
        LengthText = string.Empty;
        FrequencyText = string.Empty;
        ChannelText = string.Empty;
        Peaks = [];
        ErrorText = error;
        IsPreviewing = false;
        SetCanPreview(false);
    }

    private void SetCanPreview(bool value)
    {
        _canPreview = value;
        _togglePreviewCommand.NotifyCanExecuteChanged();
    }

    private void TogglePreview()
    {
        if (IsPreviewing)
        {
            _channel.Send(Envelope.Create(EnvelopeKind.Command, StopAudioPreview.MessageType, new StopAudioPreview()));
            IsPreviewing = false;
            return;
        }
        ErrorText = string.Empty;
        _previewId = Interlocked.Increment(ref s_nextPreviewId);
        var message = new PlayAudioPreview { Guid = _guid, PreviewId = _previewId };
        if (_channel.Send(Envelope.Create(EnvelopeKind.Command, PlayAudioPreview.MessageType, message)) == SendResult.Sent)
        {
            IsPreviewing = true;
        }
    }

    private void OnMessageReceived(Envelope envelope)
    {
        if (envelope.Kind != EnvelopeKind.Event)
        {
            return;
        }
        if (envelope.Type == RuntimeReady.MessageType)
        {
            _ = QueryAsync();
        }
        else if (envelope.Type == AudioPreviewEnded.MessageType && IsPreviewing)
        {
            var ended = envelope.ReadBody<AudioPreviewEnded>();
            if (ended.PreviewId != _previewId)
            {
                return;
            }
            IsPreviewing = false;
            if (ended.Error.Length > 0)
            {
                ErrorText = ended.Error;
            }
        }
    }

    private void OnDisconnected()
    {
        _queryGeneration++;
        ClearValues(DisconnectedText);
    }
}
