using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Shell;

/// <summary>
/// メニューの行き先のコマンド。まだ作っていないものは <see cref="UnavailableShellCommands"/> の
/// 使えないコマンドにしておき、作る要件で差し替える。
/// </summary>
public interface IShellCommands
{
    /// <summary>名前の無い空のシーンにする（未保存の変更があれば、先に確認する）。</summary>
    ICommand NewScene { get; }

    /// <summary>シーンのファイルを聞いて開く（未保存の変更があれば、先に確認する）。</summary>
    ICommand OpenScene { get; }

    /// <summary>シーンと未保存のアセットをすべて書く。名前の無いシーンは、保存先を聞く。</summary>
    ICommand Save { get; }

    /// <summary>保存先を聞いて、シーンと未保存のアセットをすべて書く。</summary>
    ICommand SaveAs { get; }

    ICommand Exit { get; }

    /// <summary>直前の編集を取り消す。</summary>
    ICommand Undo { get; }

    /// <summary>取り消した編集をやり直す。</summary>
    ICommand Redo { get; }

    /// <summary>選択中のエンティティを複製する。</summary>
    ICommand Duplicate { get; }

    /// <summary>選択中のエンティティを削除する。</summary>
    ICommand Delete { get; }

    /// <summary>選択中のエンティティの名前を変える。</summary>
    ICommand Rename { get; }

    /// <summary>PlayerPrefs の値を、確認のあとですべて消す。</summary>
    ICommand ClearAllPlayerPrefs { get; }

    /// <summary>Rendering Debugger を別ウィンドウで開く。</summary>
    ICommand OpenRenderingDebugger { get; }

    /// <summary>Window メニューの登録したパネルの項目。開いていれば前に出し、閉じていればフロートで出す。</summary>
    ICommand OpenPanel(string panelId);

    /// <summary>Assets > Create の項目。Project の Create と同じく、今開いているフォルダにアセットを作る。</summary>
    ICommand CreateAsset(AssetKind kind);

    ICommand About { get; }
}

/// <summary>全部が使えない（<c>CanExecute</c> が偽の）コマンド。</summary>
public class UnavailableShellCommands : IShellCommands
{
    public virtual ICommand NewScene { get; } = Unavailable();

    public virtual ICommand OpenScene { get; } = Unavailable();

    public virtual ICommand Save { get; } = Unavailable();

    public virtual ICommand SaveAs { get; } = Unavailable();

    public virtual ICommand Exit { get; } = Unavailable();

    public virtual ICommand Undo { get; } = Unavailable();

    public virtual ICommand Redo { get; } = Unavailable();

    public virtual ICommand Duplicate { get; } = Unavailable();

    public virtual ICommand Delete { get; } = Unavailable();

    public virtual ICommand Rename { get; } = Unavailable();

    public virtual ICommand ClearAllPlayerPrefs { get; } = Unavailable();

    public virtual ICommand OpenRenderingDebugger { get; } = Unavailable();

    public virtual ICommand About { get; } = Unavailable();

    public virtual ICommand OpenPanel(string panelId) => Unavailable();

    public virtual ICommand CreateAsset(AssetKind kind) => Unavailable();

    private static RelayCommand Unavailable()
    {
        return new RelayCommand(() => { }, () => false);
    }
}
