using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Animator Controller の編集の Undo のコマンド。1 回の変更が Undo 1 回。
/// <see cref="AnimatorControllerDocument"/> のメモリ上の値だけを変える（ファイルへは Save のとき）。
/// </summary>
public static class AnimatorControllerCommands
{
    /// <summary>値を変える。<paramref name="change"/> は、今の値から新しい値を作る（<see cref="AnimatorControllerEdit"/> を使う）。</summary>
    public static IUndoableCommand Set(
        AnimatorControllerDocument document, string name, Func<AnimatorControllerData, AnimatorControllerData> change)
    {
        return new SetCommand(document, name, change);
    }

    [EditorCommand("AnimatorController.Set")]
    private sealed class SetCommand(
        AnimatorControllerDocument document, string name, Func<AnimatorControllerData, AnimatorControllerData> change)
        : IUndoableCommand
    {
        private AnimatorControllerData? _before;
        private AnimatorControllerData? _after;

        public string Name => name;

        public void Do()
        {
            _before ??= document.Data;
            _after ??= change(_before);
            document.Apply(_after, 1);
        }

        public void Undo()
        {
            document.Apply(_before!, -1);
        }
    }
}
