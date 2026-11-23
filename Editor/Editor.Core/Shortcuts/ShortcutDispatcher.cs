using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Shortcuts;

/// <summary>
/// ランタイムの子ウィンドウが受けたショートカット（<c>Shortcut</c>）を、エディタの操作につなぐ（FR-SV-01 の最小の形。D-PH-17）。
/// いまは <c>Ctrl+Z</c> だけを Undo につなぐ。ほかのキーと 11 個の表（<c>ShortcutMap</c>）は FR-EDT-07 が足し、その上に載せ替える。
/// Undo は入力中の文字を確定してから戻す（<see cref="UndoCommands"/>）。
/// </summary>
public sealed class ShortcutDispatcher
{
    private readonly UndoCommands _undo;
    private readonly Action<string> _warn;

    /// <param name="undo">Undo の操作。</param>
    /// <param name="warn">知らない <c>chord</c> を受けたときに、ログに書く関数。</param>
    public ShortcutDispatcher(UndoCommands undo, Action<string> warn)
    {
        _undo = undo;
        _warn = warn;
    }

    /// <summary><c>Shortcut</c> の受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<Shortcut>(message => Dispatch(message.Chord));
    }

    /// <summary>つないだ操作を実行したら true。知らない <paramref name="chord"/> は、何もせずログに書いて false。</summary>
    public bool Dispatch(string chord)
    {
        if (string.Equals(chord, "Ctrl+Z", StringComparison.OrdinalIgnoreCase))
        {
            // 履歴が空でも実行する。入力中の文字の確定が、先に 1 つのコマンドになって積まれるため（UndoCommands）。
            _undo.UndoCommand.Execute(null);
            return true;
        }
        _warn($"知らないショートカットを無視した: {chord}");
        return false;
    }
}
