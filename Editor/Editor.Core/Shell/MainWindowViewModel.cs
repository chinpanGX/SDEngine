using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Shell;

/// <summary>メニュー、ツールバー、ステータスバーをまとめ、<c>MainWindow</c> の <c>DataContext</c> にする。</summary>
public sealed class MainWindowViewModel
{
    public MainWindowViewModel(IRuntimeChannel channel, IShellCommands commands, IPlaybackControls playback)
    {
        Tools = new ToolState(channel);
        Menu = MainMenuViewModel.Create(commands);
        Toolbar = new ToolbarViewModel(Tools, playback);
        StatusBar = new StatusBarViewModel();
    }

    public ToolState Tools { get; }

    public MainMenuViewModel Menu { get; }

    public ToolbarViewModel Toolbar { get; }

    public StatusBarViewModel StatusBar { get; }
}
