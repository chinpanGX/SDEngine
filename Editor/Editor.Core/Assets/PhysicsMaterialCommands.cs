using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Physics Material の編集の Undo のコマンド。1 回の変更が Undo 1 回。
/// <see cref="PhysicsMaterialDocument"/> のメモリ上の値だけを変える（ファイルへは Save のとき）。
/// </summary>
public static class PhysicsMaterialCommands
{
    /// <summary>値を変える。<paramref name="change"/> は、今の値から新しい値を作る。</summary>
    public static IUndoableCommand Set(
        PhysicsMaterialDocument document, string name, Func<PhysicsMaterialData, PhysicsMaterialData> change)
    {
        return new SetCommand(document, name, change);
    }

    [EditorCommand("PhysicsMaterial.Set")]
    private sealed class SetCommand(
        PhysicsMaterialDocument document, string name, Func<PhysicsMaterialData, PhysicsMaterialData> change)
        : IUndoableCommand
    {
        private PhysicsMaterialData? _before;
        private PhysicsMaterialData? _after;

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
