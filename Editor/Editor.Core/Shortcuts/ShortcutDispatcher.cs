using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Shortcuts;

/// <summary>
/// ランタイムの子ウィンドウが受けたショートカット（<c>Shortcut</c>）を、<see cref="ShortcutMap"/> で引いて実行する（FR-EDT-07）。
/// FR-SV-01 の Ctrl+Z と FR-SV-03 の F の直接のつなぎは、この表に載せ替えた（D-PH-17）。
/// 知らない <c>chord</c> は、何もせずログに書く。
/// </summary>
public sealed class ShortcutDispatcher
{
    private readonly ShortcutMap _map;
    private readonly Action<string> _warn;

    /// <param name="map">11 個の表。</param>
    /// <param name="warn">知らない <c>chord</c> を受けたときに、ログに書く関数。</param>
    public ShortcutDispatcher(ShortcutMap map, Action<string> warn)
    {
        ArgumentNullException.ThrowIfNull(map);
        ArgumentNullException.ThrowIfNull(warn);
        _map = map;
        _warn = warn;
    }

    /// <summary><c>Shortcut</c> の受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<Shortcut>(Handle);
    }

    public void Handle(Shortcut message)
    {
        Dispatch(message.Chord);
    }

    /// <summary>つないだ操作を実行したら true。知らない <paramref name="chord"/> は、何もせずログに書いて false。</summary>
    public bool Dispatch(string chord)
    {
        if (KeyChord.TryParse(chord, out var parsed) && _map.TryGet(parsed, out var command))
        {
            // 履歴が空の Undo も実行する。入力中の文字の確定が、先に 1 つのコマンドとして積まれるため（UndoCommands）。
            command.Execute(null);
            return true;
        }
        _warn($"知らないショートカットを無視した: {chord}");
        return false;
    }
}
