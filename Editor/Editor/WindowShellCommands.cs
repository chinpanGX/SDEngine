using System.Windows;
using System.Windows.Input;
using AvalonDock;
using AvalonDock.Layout;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor;

/// <summary>
/// メニューの行き先のうち、画面だけで済むもの（Exit、About、Window のパネル）と、Undo / Redo（FR-EDT-08）、
/// 未保存のアセットの保存（Save。FR-VOL-02。シーンの保存は FR-EDT-09 で足す）、Hierarchy の Duplicate、Delete、Rename（FR-HIE-04。AttachHierarchy でつなぐ）。ほかは、作る要件で差し替えるまで使えない。
/// </summary>
public sealed class WindowShellCommands : UnavailableShellCommands
{
    private readonly PanelCatalog _panels;
    private readonly Func<DockingManager> _dock;
    private readonly ForwardingCommand _duplicate;
    private readonly ForwardingCommand _delete;
    private readonly ForwardingCommand _rename;

    /// <param name="dock">ドッキングの管理。窓の画面ができてから返す（コマンドは、それより前に作られる）。</param>
    public WindowShellCommands(Window owner, PanelCatalog panels, Func<DockingManager> dock, UndoCommands undo, DirtyAssetTracker dirtyAssets)
    {
        _duplicate = new ForwardingCommand();
        _delete = new ForwardingCommand();
        _rename = new ForwardingCommand();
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

    public override ICommand Duplicate => _duplicate;

    public override ICommand Delete => _delete;

    public override ICommand Rename => _rename;

    /// <summary>Edit メニューの Duplicate、Delete、Rename を、Hierarchy のコマンド（FR-HIE-04）につなぐ。Hierarchy は窓の部品より後に作るので、あとから呼ぶ。</summary>
    public void AttachHierarchy(HierarchyCommands commands)
    {
        _duplicate.SetTarget(commands.Duplicate);
        _delete.SetTarget(commands.Delete);
        _rename.SetTarget(commands.Rename);
    }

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
