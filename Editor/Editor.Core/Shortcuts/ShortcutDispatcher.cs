using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Shortcuts;

/// <summary>
/// ランタイムの子ウィンドウが受けたショートカット（<c>Shortcut</c>）を、エディタの操作につなぐ（FR-SV-01 の最小の形。D-PH-17）。
/// いまは <c>Ctrl+Z</c> を Undo に、<c>F</c> を <c>FocusSelection</c> の送信につなぐ（D-EDT-17 の (3)）。ほかのキーと 11 個の表（<c>ShortcutMap</c>、
/// <c>FocusSelectionCommand</c>）は FR-EDT-07 が足し、その上に載せ替える。
/// Undo は入力中の文字を確定してから戻す（<see cref="UndoCommands"/>）。
/// </summary>
public sealed class ShortcutDispatcher
{
    private readonly UndoCommands _undo;
    private readonly Action<string> _warn;
    private readonly SelectionService? _selection;
    private readonly IRuntimeChannel? _channel;

    /// <param name="undo">Undo の操作。</param>
    /// <param name="warn">知らない <c>chord</c> を受けたときに、ログに書く関数。</param>
    /// <param name="selection"><c>F</c> で、選択物にフォーカスするための選択。null なら <c>F</c> は何もしない。</param>
    /// <param name="channel"><c>FocusSelection</c> を送る窓口。null なら <c>F</c> は何もしない。</param>
    public ShortcutDispatcher(UndoCommands undo, Action<string> warn, SelectionService? selection = null, IRuntimeChannel? channel = null)
    {
        _undo = undo;
        _warn = warn;
        _selection = selection;
        _channel = channel;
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
        if (string.Equals(chord, "F", StringComparison.OrdinalIgnoreCase))
        {
            // 今の選択があれば、ランタイムに選択物の AABB の中心へ注視点を動かさせる。
            if (_selection is { Selected.Count: > 0 } && _channel is not null)
            {
                _channel.Send(Envelope.Create(EnvelopeKind.Command, FocusSelection.MessageType, new FocusSelection { ViewId = SceneViewViewModel.SceneViewId }));
            }
            return true;
        }
        _warn($"知らないショートカットを無視した: {chord}");
        return false;
    }
}
