using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 開いている書き出すシーンの一覧の外部の変更を読み直し、1 つの編集として取り込む。
/// 読み直さないと、次の保存で外部の変更が消える。決まりは <see cref="DocumentReloader"/> と同じ。UI スレッドだけで使う。
/// </summary>
public sealed class EditorBuildSettingsReloader : IDisposable
{
    private readonly OpenAssetDocuments _documents;
    private readonly AssetDatabase _database;
    private readonly AssetWatcher _watcher;
    private readonly IReloadConflictPrompt _prompt;
    private readonly UndoStack _undo;
    private readonly LogStore? _logs;
    // 「自分の編集を残す」を選んだときのファイルの行。同じ中身では聞き直さない。
    private IReadOnlyList<EditorBuildSettingsScene>? _kept;
    private bool _prompting;
    private bool _changedWhilePrompting;

    public EditorBuildSettingsReloader(
        OpenAssetDocuments documents, AssetDatabase database, AssetWatcher watcher, IReloadConflictPrompt prompt, UndoStack undo, LogStore? logs = null)
    {
        _documents = documents;
        _database = database;
        _watcher = watcher;
        _prompt = prompt;
        _undo = undo;
        _logs = logs;
        _watcher.FileChanged += OnFileChanged;
    }

    public void Dispose()
    {
        _watcher.FileChanged -= OnFileChanged;
    }

    private void OnFileChanged(AssetFileChange change)
    {
        if (change.Kind == FileChangeKind.Deleted
            || !change.Path.Equals(EditorBuildSettingsSerializer.AssetPath, StringComparison.OrdinalIgnoreCase))
        {
            return;
        }
        if (_prompting)
        {
            // 確認を出している間に届いた変更は、確認が終わってから読む。
            _changedWhilePrompting = true;
            return;
        }
        do
        {
            _changedWhilePrompting = false;
            Reload();
        }
        while (_changedWhilePrompting);
    }

    private void Reload()
    {
        var file = _database.FullPath(EditorBuildSettingsSerializer.AssetPath);
        if (_documents.FindEditorBuildSettings(file) is not { } open)
        {
            return;
        }
        IReadOnlyList<EditorBuildSettingsScene> loaded;
        try
        {
            loaded = EditorBuildSettingsSerializer.ReadFile(file, _database).Scenes;
        }
        catch (Exception exception) when (exception is EditorBuildSettingsException or IOException or UnauthorizedAccessException)
        {
            _logs?.AddEditorEntry(
                LogLevel.Warning, $"{EditorBuildSettingsSerializer.AssetPath} を読めない: {exception.Message}（外部の変更を取り込めませんでした）");
            return;
        }
        if (loaded.SequenceEqual(open.Scenes))
        {
            return;
        }
        if (open.IsDirty && ((_kept is not null && _kept.SequenceEqual(loaded)) || Ask(open) == ReloadChoice.KeepMine))
        {
            _kept = loaded;
            return;
        }
        _undo.Execute(EditorBuildSettingsCommands.Replace(open, loaded));
        // ファイルと同じ内容になったので、保存済みにする。
        open.MarkSaved();
        _kept = null;
        _logs?.AddEditorEntry(LogLevel.Info, $"{EditorBuildSettingsSerializer.AssetPath} が外部で書き換えられたので、読み直しました");
    }

    private ReloadChoice Ask(EditorBuildSettingsDocument open)
    {
        _prompting = true;
        try
        {
            return _prompt.Ask(open.Name, EditorBuildSettingsSerializer.AssetPath);
        }
        finally
        {
            _prompting = false;
        }
    }
}
