using System.Windows;
using System.Windows.Input;
using AvalonDock;
using AvalonDock.Layout;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor;

/// <summary>
/// メニューの行き先のうち、画面だけで済むもの（Exit、About、Window のパネル）と、Undo / Redo（FR-EDT-08）、
/// 未保存のアセットの保存（Save。FR-VOL-02。シーンの保存は FR-EDT-09 で足す）。ほかは、作る要件で差し替えるまで使えない。
/// </summary>
public sealed class WindowShellCommands : UnavailableShellCommands
{
    private readonly PanelCatalog _panels;
    private readonly Func<DockingManager> _dock;

    /// <param name="dock">ドッキングの管理。窓の画面ができてから返す（コマンドは、それより前に作られる）。</param>
    public WindowShellCommands(Window owner, PanelCatalog panels, Func<DockingManager> dock, UndoCommands undo, DirtyAssetTracker dirtyAssets)
    {
        _panels = panels;
        _dock = dock;
        Exit = new RelayCommand(owner.Close);
        About = new RelayCommand(() => MessageBox.Show(owner, "SDEngine Editor", "About", MessageBoxButton.OK));
        Undo = undo.UndoCommand;
        Redo = undo.RedoCommand;
        Save = dirtyAssets.SaveAllCommand;
    }

    public override ICommand Save { get; }

    public override ICommand Exit { get; }

    public override ICommand About { get; }

    public override ICommand Undo { get; }

    public override ICommand Redo { get; }

    public override ICommand OpenPanel(string panelId)
    {
        return new RelayCommand(() => ShowPanel(panelId));
    }

    // 開いていれば前に出し、レイアウトに無い（既定レイアウトに無く、まだ開いていない）ときはフロートで出す（FR-EDT-11）。
    private void ShowPanel(string panelId)
    {
        var manager = _dock();
        var existing = manager.Layout.Descendents().OfType<LayoutContent>().FirstOrDefault(content => content.ContentId == panelId);
        switch (existing)
        {
            case LayoutAnchorable anchorable:
                anchorable.Show();
                anchorable.IsActive = true;
                return;
            case not null:
                existing.IsActive = true;
                return;
        }

        var registration = _panels.Get(panelId);
        var created = new LayoutAnchorable
        {
            ContentId = panelId,
            Title = registration.Title,
            Content = _panels.CreateView(panelId),
        };
        created.AddToLayout(manager, AnchorableShowStrategy.Most);
        created.Float();
        created.IsActive = true;
    }
}
