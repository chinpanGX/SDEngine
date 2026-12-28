using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 書き出すシーンの一覧の編集の Undo のコマンド。1 回の変更が Undo 1 回。
/// <see cref="EditorBuildSettingsDocument"/> のメモリ上の行だけを変える（ファイルへは Save のとき）。行の番号は、オフの行も数えた 0 から。
/// </summary>
public static class EditorBuildSettingsCommands
{
    /// <summary>最後にオンの行を足す。同じシーンがあっても足す（引くときは先の行を使う）。</summary>
    public static IUndoableCommand Add(EditorBuildSettingsDocument document, string path, AssetGuid guid)
    {
        return new SetScenesCommand(document, "Add Scene", [.. document.Scenes, new EditorBuildSettingsScene(true, path, guid)]);
    }

    public static IUndoableCommand Remove(EditorBuildSettingsDocument document, int row)
    {
        return new SetScenesCommand(document, "Remove Scene", [.. document.Scenes.Where((_, index) => index != row)]);
    }

    /// <summary>行を抜き、<paramref name="newRow"/> 番目に入れる。</summary>
    public static IUndoableCommand Move(EditorBuildSettingsDocument document, int row, int newRow)
    {
        var scenes = document.Scenes.ToList();
        var moved = scenes[row];
        scenes.RemoveAt(row);
        scenes.Insert(newRow, moved);
        return new SetScenesCommand(document, "Move Scene", scenes);
    }

    public static IUndoableCommand SetEnabled(EditorBuildSettingsDocument document, int row, bool enabled)
    {
        return new SetScenesCommand(
            document, enabled ? "Enable Scene" : "Disable Scene",
            [.. document.Scenes.Select((scene, index) => index == row ? scene with { Enabled = enabled } : scene)]);
    }

    /// <summary>行を全部入れ替える（外部の変更の取り込み）。</summary>
    internal static IUndoableCommand Replace(EditorBuildSettingsDocument document, IReadOnlyList<EditorBuildSettingsScene> scenes)
    {
        return new SetScenesCommand(document, "Reload Scenes In Build", scenes);
    }

    [EditorCommand("EditorBuildSettings.SetScenes")]
    private sealed class SetScenesCommand(
        EditorBuildSettingsDocument document, string name, IReadOnlyList<EditorBuildSettingsScene> after) : IUndoableCommand
    {
        private readonly IReadOnlyList<EditorBuildSettingsScene> _before = document.Scenes;

        public string Name => name;

        public void Do()
        {
            document.Apply(after, 1);
        }

        public void Undo()
        {
            document.Apply(_before, -1);
        }
    }
}
