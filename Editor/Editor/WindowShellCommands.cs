using System.Windows;
using System.Windows.Input;
using AvalonDock;
using AvalonDock.Layout;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor;

/// <summary>
/// メニューの行き先のうち、画面だけで済むもの（Exit、About、Window のパネル）と、Undo / Redo（FR-EDT-08）、
/// シーンの保存と読み込み（New Scene、Open Scene、Save、Save As。FR-EDT-09。AttachSceneFiles でつなぐ）、Hierarchy の Duplicate、Delete、Rename（FR-HIE-04。AttachHierarchy でつなぐ）。ほかは、作る要件で差し替えるまで使えない。
/// </summary>
public sealed class WindowShellCommands : UnavailableShellCommands
{
    private readonly PanelCatalog _panels;
    private readonly Func<DockingManager> _dock;
    private readonly ForwardingCommand _duplicate;
    private readonly ForwardingCommand _delete;
    private readonly ForwardingCommand _rename;
    private readonly ForwardingCommand _newScene = new();
    private readonly ForwardingCommand _openScene = new();
    private readonly ForwardingCommand _save = new();
    private readonly ForwardingCommand _saveAs = new();

    /// <param name="dock">ドッキングの管理。窓の画面ができてから返す（コマンドは、それより前に作られる）。</param>
    public WindowShellCommands(Window owner, PanelCatalog panels, Func<DockingManager> dock, UndoCommands undo)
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
    }

    public override ICommand NewScene => _newScene;

    public override ICommand OpenScene => _openScene;

    public override ICommand Save => _save;

    public override ICommand SaveAs => _saveAs;

    public override ICommand Exit { get; }

    public override ICommand About { get; }

    public override ICommand Undo { get; }

    public override ICommand Redo { get; }

    public override ICommand Duplicate => _duplicate;

    public override ICommand Delete => _delete;

    public override ICommand Rename => _rename;

    /// <summary>File メニューの New Scene、Open Scene、Save、Save As を、シーンの保存と読み込み（FR-EDT-09）につなぐ。保存と読み込みは GUID の表などが要るので、窓の部品より後に作り、あとから呼ぶ。</summary>
    public void AttachSceneFiles(SceneFileCommands commands)
    {
        _newScene.SetTarget(commands.NewSceneCommand);
        _openScene.SetTarget(commands.OpenSceneCommand);
        _save.SetTarget(commands.SaveCommand);
        _saveAs.SetTarget(commands.SaveAsCommand);
    }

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

    // 開いていれば前に出し、閉じていれば再表示し、レイアウトに無い（既定レイアウトに無く、まだ開いていない）ときは Inspector のペインへタブで足す。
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
        // 既定レイアウトに無いパネルは、ほかのパネルと同じく、右側の Inspector と同じペインにタブで足す（移動、切り離し、保存は共通）。
        var host = manager.Layout.Descendents().OfType<LayoutAnchorablePane>()
            .FirstOrDefault(pane => pane.Children.Any(child => child.ContentId == PanelIds.Inspector));
        if (host is null)
        {
            created.AddToLayout(manager, AnchorableShowStrategy.Right);
        }
        else
        {
            host.Children.Add(created);
        }
        created.IsActive = true;
    }
}
