using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Debugger;

/// <summary>
/// Rendering Debugger パネルの上の行（S-07）の ViewModel。今は Capture (PIX) のボタンだけを置く（FR-DBG-08）。
/// ボタンを押すと「キャプチャを要求」の状態（<see cref="IsCaptureRequested"/>）にして、ランタイムへ <c>CapturePix</c> を送る。
/// ランタイムが PIX を使えるか（<c>PixStatus</c>）を返すまで、つながっていないとき、要求のあとの返事（<c>PixCaptured</c>）が来るまでは、
/// ボタンを無効にする。
/// </summary>
public sealed partial class RenderingDebuggerToolbarViewModel : ObservableObject
{
    private readonly IRuntimeChannel? _channel;
    private readonly RelayCommand _capturePixCommand;

    [ObservableProperty]
    private bool _isPixAvailable;

    [ObservableProperty]
    private bool _isCaptureRequested;

    [ObservableProperty]
    private string _lastCapturePath = "";

    [ObservableProperty]
    private string _lastCaptureError = "";

    /// <summary>つながっていない状態で作る（パネルの登録が、引数なしで作れるようにするため）。何も送らない。</summary>
    public RenderingDebuggerToolbarViewModel()
    {
        _capturePixCommand = new RelayCommand(RequestCapture, CanCapturePix);
    }

    public RenderingDebuggerToolbarViewModel(IRuntimeChannel channel)
        : this()
    {
        _channel = channel;
        channel.Disconnected += OnDisconnected;
    }

    /// <summary>Capture (PIX) のボタン。PIX が使えて、つながっていて、前の要求の返事を待っていないときだけ実行できる。</summary>
    public ICommand CapturePixCommand => _capturePixCommand;

    /// <summary><c>PixStatus</c> と <c>PixCaptured</c> の受け手を足す。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<PixStatus>(OnPixStatus);
        router.Register<PixCaptured>(OnPixCaptured);
    }

    internal void OnPixStatus(PixStatus message)
    {
        IsPixAvailable = message.Available;
    }

    internal void OnPixCaptured(PixCaptured message)
    {
        IsCaptureRequested = false;
        LastCapturePath = message.Ok ? message.Path : "";
        LastCaptureError = message.Ok ? "" : message.Error;
    }

    partial void OnIsPixAvailableChanged(bool value)
    {
        _capturePixCommand.NotifyCanExecuteChanged();
    }

    partial void OnIsCaptureRequestedChanged(bool value)
    {
        _capturePixCommand.NotifyCanExecuteChanged();
    }

    private bool CanCapturePix()
    {
        return IsPixAvailable && !IsCaptureRequested && _channel?.IsConnected == true;
    }

    private void RequestCapture()
    {
        // RelayCommand.Execute は CanExecute を見ないので、ここでも確かめる。
        if (_channel is null || !CanCapturePix())
        {
            return;
        }
        LastCaptureError = "";
        var sent = _channel.Send(Envelope.Create(EnvelopeKind.Command, CapturePix.MessageType, new CapturePix()));
        IsCaptureRequested = sent == SendResult.Sent;
    }

    // 切れたら、PIX が使えるかは分からなくなる（つなぎ直したら、ランタイムがまた PixStatus を送る）。
    private void OnDisconnected()
    {
        IsPixAvailable = false;
        IsCaptureRequested = false;
        _capturePixCommand.NotifyCanExecuteChanged();
    }
}
