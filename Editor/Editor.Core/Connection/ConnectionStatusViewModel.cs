using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Shell;

namespace SDEngine.Editor.Core.Connection;

/// <summary>
/// ステータスバーの中央に出す接続状態（<c>Runtime: Connecting</c> など。S-15）。<see cref="RuntimeConnectionManager"/> の状態が変わるたびに更新し、
/// <see cref="ConnectTo"/> で渡した <see cref="StatusBarViewModel"/> にも文字を渡す（FR-EDT-05 の <c>SetConnectionText</c>）。
/// </summary>
public sealed partial class ConnectionStatusViewModel : ObservableObject
{
    private readonly RuntimeConnectionManager _manager;
    private StatusBarViewModel? _statusBar;

    [ObservableProperty]
    private ConnectionState _state;

    [ObservableProperty]
    private string _text = TextOf(ConnectionState.Stopped);

    /// <summary>止まった理由（S-15 の場所に出す）。止まっていないときは null。</summary>
    [ObservableProperty]
    private string? _stopReason;

    public ConnectionStatusViewModel(RuntimeConnectionManager manager)
    {
        _manager = manager;
        _manager.StateChanged += HandleManagerStateChanged;
        Refresh();
    }

    /// <summary>状態の文字をステータスバーに渡す。今の文字もすぐ渡す。</summary>
    public void ConnectTo(StatusBarViewModel statusBar)
    {
        _statusBar = statusBar;
        statusBar.SetConnectionText(Text);
    }

    /// <summary>ステータスバーの文字。</summary>
    public static string TextOf(ConnectionState state)
    {
        return state switch
        {
            ConnectionState.Connecting => "Runtime: Connecting",
            ConnectionState.Connected => "Runtime: Connected",
            _ => "Runtime: Stopped",
        };
    }

    private void HandleManagerStateChanged(ConnectionState state)
    {
        Refresh();
    }

    private void Refresh()
    {
        State = _manager.State;
        StopReason = _manager.StopReason;
        Text = TextOf(State);
        _statusBar?.SetConnectionText(Text);
    }
}
