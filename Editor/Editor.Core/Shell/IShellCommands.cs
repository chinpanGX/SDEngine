using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;

namespace SDEngine.Editor.Core.Shell;

/// <summary>
/// メニューの行き先のコマンド。まだ作っていないものは <see cref="UnavailableShellCommands"/> の
/// 使えないコマンドにしておき、作る要件で差し替える。
/// </summary>
public interface IShellCommands
{
    /// <summary>FR-EDT-09。</summary>
    ICommand Save { get; }

    ICommand Exit { get; }

    /// <summary>FR-EDT-08。</summary>
    ICommand Undo { get; }

    /// <summary>FR-EDT-08。</summary>
    ICommand Redo { get; }

    /// <summary>FR-HIE-04。</summary>
    ICommand Duplicate { get; }

    /// <summary>FR-HIE-04。</summary>
    ICommand Delete { get; }

    /// <summary>FR-HIE-04。</summary>
    ICommand Rename { get; }

    /// <summary>Rendering Debugger を別ウィンドウで開く（Q-DBG-06。FR-DBG-01）。</summary>
    ICommand OpenRenderingDebugger { get; }

    /// <summary>Window メニューの登録したパネルの項目（FR-EDT-11）。開いていれば前に出し、閉じていればフロートで出す。</summary>
    ICommand OpenPanel(string panelId);

    ICommand About { get; }
}

/// <summary>全部が使えない（<c>CanExecute</c> が偽の）コマンド。</summary>
public class UnavailableShellCommands : IShellCommands
{
    public virtual ICommand Save { get; } = Unavailable();

    public virtual ICommand Exit { get; } = Unavailable();

    public virtual ICommand Undo { get; } = Unavailable();

    public virtual ICommand Redo { get; } = Unavailable();

    public virtual ICommand Duplicate { get; } = Unavailable();

    public virtual ICommand Delete { get; } = Unavailable();

    public virtual ICommand Rename { get; } = Unavailable();

    public virtual ICommand OpenRenderingDebugger { get; } = Unavailable();

    public virtual ICommand About { get; } = Unavailable();

    public virtual ICommand OpenPanel(string panelId) => Unavailable();

    private static RelayCommand Unavailable()
    {
        return new RelayCommand(() => { }, () => false);
    }
}
