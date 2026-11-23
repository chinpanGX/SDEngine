using System.Windows.Input;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Shell;

namespace SDEngine.Editor.SceneView;

/// <summary>
/// <see cref="IEditorFocus"/> の WPF の実装（FR-SV-01）。Scene View の子ウィンドウは別プロセスの Win32 ウィンドウなので、
/// クリックされると、エディタの窓はキーボードフォーカスを失うが、入力中の欄の論理フォーカスは残り、入力は確定されない。
/// 入力中の文字を確定してから、論理フォーカスとキーボードフォーカスを外す。
/// </summary>
public sealed class WpfEditorFocus : IEditorFocus
{
    private readonly IPendingInputCommitter _committer;

    public WpfEditorFocus(IPendingInputCommitter committer)
    {
        _committer = committer;
    }

    public void ReleaseFocus()
    {
        _committer.Commit();
        FocusedTextCommitter.ClearLogicalFocus();
        Keyboard.ClearFocus();
    }
}
