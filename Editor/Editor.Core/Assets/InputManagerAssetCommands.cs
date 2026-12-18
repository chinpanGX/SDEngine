using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 入力の設定の編集の Undo のコマンド。1 回の変更（軸の値、追加、削除）が Undo 1 回。
/// <see cref="InputManagerAssetDocument"/> のメモリ上の軸だけを変える（ファイルへは Save のとき）。
/// </summary>
public static class InputManagerAssetCommands
{
    /// <summary>軸の並びを変える。<paramref name="change"/> は、今の並びから新しい並びを作る。</summary>
    public static IUndoableCommand Set(
        InputManagerAssetDocument document, string name, Func<IReadOnlyList<InputAxis>, IReadOnlyList<InputAxis>> change)
    {
        return new SetAxesCommand(document, name, change);
    }

    /// <summary><paramref name="index"/> 番の軸の値を変える。</summary>
    public static IUndoableCommand SetAxis(InputManagerAssetDocument document, int index, string name, Func<InputAxis, InputAxis> change)
    {
        return Set(document, name, axes => [.. axes.Select((axis, i) => i == index ? change(axis) : axis)]);
    }

    /// <summary>末尾に軸を足す。Unity と同じく、末尾の軸を写したものを足す（無ければ既定の値の軸）。</summary>
    public static IUndoableCommand Add(InputManagerAssetDocument document)
    {
        return Set(document, "Add Axis", axes => [.. axes, axes.Count > 0 ? axes[^1] : new InputAxis()]);
    }

    public static IUndoableCommand Remove(InputManagerAssetDocument document, int index)
    {
        return Set(document, "Remove Axis", axes => [.. axes.Where((_, i) => i != index)]);
    }

    [EditorCommand("InputManagerAsset.SetAxes")]
    private sealed class SetAxesCommand(
        InputManagerAssetDocument document, string name, Func<IReadOnlyList<InputAxis>, IReadOnlyList<InputAxis>> change)
        : IUndoableCommand
    {
        private IReadOnlyList<InputAxis>? _before;
        private IReadOnlyList<InputAxis>? _after;

        public string Name => name;

        public void Do()
        {
            _before ??= document.Axes;
            _after ??= change(_before);
            document.Apply(_after, 1);
        }

        public void Undo()
        {
            document.Apply(_before!, -1);
        }
    }
}
