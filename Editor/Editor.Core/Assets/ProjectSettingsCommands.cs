using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 会社名、製品名、版の編集の Undo のコマンド。1 回の変更が Undo 1 回。
/// <see cref="ProjectSettingsDocument"/> のメモリ上の値だけを変える（ファイルへは Save のとき）。
/// </summary>
public static class ProjectSettingsCommands
{
    /// <summary>設定を変える。<paramref name="change"/> は、今の設定から新しい設定を作る。</summary>
    public static IUndoableCommand Set(
        ProjectSettingsDocument document, string name, Func<ProjectSettings, ProjectSettings> change)
    {
        return new SetCommand(document, name, change);
    }

    [EditorCommand("ProjectSettings.Set")]
    private sealed class SetCommand(
        ProjectSettingsDocument document, string name, Func<ProjectSettings, ProjectSettings> change) : IUndoableCommand
    {
        private ProjectSettings? _before;
        private ProjectSettings? _after;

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
