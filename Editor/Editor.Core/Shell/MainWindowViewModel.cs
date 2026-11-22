using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Shell;

/// <summary>メニュー、ツールバー、ステータスバーをまとめ、<c>MainWindow</c> の <c>DataContext</c> にする。</summary>
public sealed class MainWindowViewModel
{
    /// <param name="panels">登録したパネル。Window メニューに並べる（FR-EDT-11）。</param>
    public MainWindowViewModel(
        IRuntimeChannel channel, IShellCommands commands, IPlaybackControls playback, IReadOnlyList<PanelRegistration> panels)
    {
        Tools = new ToolState(channel);
        Menu = MainMenuViewModel.Create(commands, panels);
        Toolbar = new ToolbarViewModel(Tools, playback);
        StatusBar = new StatusBarViewModel();
    }

    public ToolState Tools { get; }

    public MainMenuViewModel Menu { get; }

    public ToolbarViewModel Toolbar { get; }

    public StatusBarViewModel StatusBar { get; }
}
