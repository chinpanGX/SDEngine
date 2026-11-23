using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace SDEngine.Editor.Core.Connection;

/// <summary>
/// Scene View のパネルに出す、ランタイムが止まっているときの表示（S-15。FR-EDT-15）。止まったら <c>Runtime stopped</c>、終了コード、
/// <c>[ Restart Runtime ]</c> を出す。接続を断られた（<c>HandshakeRejected</c>）ときは、同じ場所に理由
/// （<c>Runtime version mismatch. Rebuild Runtime.</c>）を出す。つながっているのにハングしたとき（<see cref="HangDetector"/>）は、
/// [待つ] と [強制終了して再起動] を出す。どれも、自動では押さない（X-15、X-16）。
/// </summary>
public sealed partial class RuntimeStoppedViewModel : ObservableObject, IDisposable
{
    private readonly RuntimeConnectionManager _manager;
    private readonly HangDetector? _hang;
    private readonly SynchronizationContext? _context;
    private readonly RelayCommand _wait;
    private readonly RelayCommand _forceRestart;

    [ObservableProperty]
    private bool _isStopped;

    [ObservableProperty]
    private bool _isHung;

    [ObservableProperty]
    private string _title = "";

    [ObservableProperty]
    private string _detail = "";

    [ObservableProperty]
    private string _exitCodeText = "";

    /// <param name="manager">接続の管理。</param>
    /// <param name="hang">ハングの検知。無ければ、ハングは出さない。</param>
    /// <param name="context">ハングの通知を戻す先（UI スレッド）。null のときは、そのまま受ける。</param>
    public RuntimeStoppedViewModel(RuntimeConnectionManager manager, HangDetector? hang = null, SynchronizationContext? context = null)
    {
        _manager = manager;
        _hang = hang;
        _context = context;
        _wait = new RelayCommand(() => _hang?.Wait(), () => IsHung);
        _forceRestart = new RelayCommand(_manager.ForceRestart, () => IsHung);
        _manager.StateChanged += OnManagerStateChanged;
        _manager.StopInfoChanged += Refresh;
        if (_hang is not null)
        {
            _hang.StateChanged += OnHangStateChanged;
        }
        Refresh();
    }

    /// <summary>S-15 の表示を出す（止まっている、またはハングしている）。</summary>
    public bool IsVisible => IsStopped || IsHung;

    /// <summary>[ Restart Runtime ]。止まっている間だけ使える。</summary>
    public ICommand RestartCommand => _manager.RestartCommand;

    /// <summary>[待つ]（ハングの間だけ）。</summary>
    public ICommand WaitCommand => _wait;

    /// <summary>[強制終了して再起動]（ハングの間だけ）。</summary>
    public ICommand ForceRestartCommand => _forceRestart;

    public void Dispose()
    {
        _manager.StateChanged -= OnManagerStateChanged;
        _manager.StopInfoChanged -= Refresh;
        if (_hang is not null)
        {
            _hang.StateChanged -= OnHangStateChanged;
        }
    }

    partial void OnIsStoppedChanged(bool value) => OnPropertyChanged(nameof(IsVisible));

    partial void OnIsHungChanged(bool value)
    {
        OnPropertyChanged(nameof(IsVisible));
        _wait.NotifyCanExecuteChanged();
        _forceRestart.NotifyCanExecuteChanged();
    }

    private void OnManagerStateChanged(ConnectionState state)
    {
        if (state == ConnectionState.Connected)
        {
            // 新しい接続。ハングの数え直しから始める。
            _hang?.Reset();
        }
        Refresh();
    }

    private void OnHangStateChanged(HangState state)
    {
        if (_context is null)
        {
            Refresh();
        }
        else
        {
            _context.Post(_ => Refresh(), null);
        }
    }

    private void Refresh()
    {
        var state = _manager.State;
        var hang = state == ConnectionState.Connected && _hang is not null ? _hang.State : HangState.Responsive;
        IsStopped = state == ConnectionState.Stopped;
        IsHung = hang != HangState.Responsive;
        if (IsStopped)
        {
            Title = "Runtime stopped";
            Detail = _manager.StopReason ?? "";
            ExitCodeText = _manager.ExitCode is { } code ? $"Exit code: {code}" : "";
        }
        else if (IsHung)
        {
            Title = hang switch
            {
                HangState.NotResponding => "Runtime not responding",
                HangState.MainLoopStalled => "Runtime main loop stalled",
                _ => "Runtime stopped in debugger",
            };
            Detail = hang == HangState.StoppedInDebugger
                ? "A debugger is attached to Runtime. Data editing and saving still work."
                : "Wait for it, or force quit and restart. Data editing and saving still work.";
            ExitCodeText = "";
        }
        else
        {
            Title = "";
            Detail = "";
            ExitCodeText = "";
        }
    }
}
