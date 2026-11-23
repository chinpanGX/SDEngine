using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Shell;

/// <summary>メニュー、ツールバー、ステータスバーをまとめ、<c>MainWindow</c> の <c>DataContext</c> にする。</summary>
public sealed class MainWindowViewModel
{
    /// <param name="panels">登録したパネル。Window メニューに並べる（FR-EDT-11）。</param>
    /// <param name="gameObjectItems">GameObject メニューの項目（作成メニュー。FR-HIE-03）。</param>
    public MainWindowViewModel(
        IRuntimeChannel channel, IShellCommands commands, IPlaybackControls playback, IReadOnlyList<PanelRegistration> panels,
        IReadOnlyList<MenuItemViewModel>? gameObjectItems = null)
    {
        Tools = new ToolState(channel);
        Menu = MainMenuViewModel.Create(commands, panels, gameObjectItems);
        Toolbar = new ToolbarViewModel(Tools, playback);
        StatusBar = new StatusBarViewModel();
    }

    public ToolState Tools { get; }

    public MainMenuViewModel Menu { get; }

    public ToolbarViewModel Toolbar { get; }

    public StatusBarViewModel StatusBar { get; }
}
