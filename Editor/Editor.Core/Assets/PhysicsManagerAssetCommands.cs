using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 物理の設定の編集の Undo のコマンド。1 回の変更が Undo 1 回。
/// <see cref="PhysicsManagerAssetDocument"/> のメモリ上の値だけを変える（ファイルへは Save のとき）。
/// </summary>
public static class PhysicsManagerAssetCommands
{
    /// <summary>設定を変える。<paramref name="change"/> は、今の設定から新しい設定を作る。</summary>
    public static IUndoableCommand Set(
        PhysicsManagerAssetDocument document, string name, Func<PhysicsManagerSettings, PhysicsManagerSettings> change)
    {
        return new SetCommand(document, name, change);
    }

    [EditorCommand("PhysicsManagerAsset.Set")]
    private sealed class SetCommand(
        PhysicsManagerAssetDocument document, string name, Func<PhysicsManagerSettings, PhysicsManagerSettings> change)
        : IUndoableCommand
    {
        private PhysicsManagerSettings? _before;
        private PhysicsManagerSettings? _after;

        public string Name => name;

        public void Do()
        {
            _before ??= document.Settings;
            _after ??= change(_before);
            document.Apply(_after, 1);
        }

        public void Undo()
        {
            document.Apply(_before!, -1);
        }
    }
}
