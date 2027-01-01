using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 開いている Animator Controller（<c>.controller</c>）の外部の変更を読み直し、1 つの編集として取り込む。
/// 読み直さないと、次の保存で外部の変更が消える。決まりは <see cref="DocumentReloader"/> と同じ。
/// Runtime はファイルの変更を自分で監視して読み直すので、ここからは送らない。UI スレッドだけで使う。
/// </summary>
public sealed class AnimatorControllerReloader : IDisposable
{
    private const string ControllerExtension = ".controller";

    private readonly OpenAssetDocuments _documents;
    private readonly AssetDatabase _database;
    private readonly AssetWatcher _watcher;
    private readonly IReloadConflictPrompt _prompt;
    private readonly UndoStack _undo;
    private readonly LogStore? _logs;
    // 「自分の編集を残す」を選んだときのファイルの内容。同じ内容では聞き直さない。
    private readonly Dictionary<string, string> _keptFileText = new(StringComparer.OrdinalIgnoreCase);
    private readonly Queue<string> _deferred = new();
    private bool _prompting;
    private bool _reloading;

    public AnimatorControllerReloader(
        OpenAssetDocuments documents, AssetDatabase database, AssetWatcher watcher, IReloadConflictPrompt prompt, UndoStack undo, LogStore? logs = null)
    {
        _documents = documents;
        _database = database;
        _watcher = watcher;
        _prompt = prompt;
        _undo = undo;
        _logs = logs;
        _watcher.FileChanged += OnFileChanged;
        _undo.Changed += OnUndoChanged;
    }

    public void Dispose()
    {
        _watcher.FileChanged -= OnFileChanged;
        _undo.Changed -= OnUndoChanged;
    }

    private void OnFileChanged(AssetFileChange change)
    {
        if (change.Kind == FileChangeKind.Deleted || !change.Path.EndsWith(ControllerExtension, StringComparison.OrdinalIgnoreCase))
        {
            return;
        }
        // 確認を出している間と、ドラッグの途中（履歴に積めない）に届いた変更は、終わってから読む。
        _deferred.Enqueue(change.Path);
        ReloadDeferred();
    }

    private void OnUndoChanged(object? sender, EventArgs e)
    {
        ReloadDeferred();
    }

    private void ReloadDeferred()
    {
        // 取り込みが履歴に積むと、ここへ戻ってくる。外側のループが残りを読む。
        if (_reloading)
        {
            return;
        }
        _reloading = true;
        try
        {
            while (!_prompting && !_undo.IsTransactionOpen && _deferred.TryDequeue(out var path))
            {
                Reload(path);
            }
        }
        finally
        {
            _reloading = false;
        }
    }

    private void Reload(string path)
    {
        if (_documents.FindAnimatorController(_database.FullPath(path)) is not { } open)
        {
            return;
        }
        AnimatorControllerDocument loaded;
        string fileText;
        try
        {
            fileText = File.ReadAllText(open.Path!);
            loaded = AnimatorControllerSerializer.Read(fileText, open.Path);
        }
        catch (Exception exception) when (exception is AnimatorControllerException or IOException or UnauthorizedAccessException)
        {
            _logs?.AddEditorEntry(LogLevel.Warning, $"{path} を読めない: {exception.Message}（外部の変更を取り込めませんでした）");
            return;
        }
        // 自分の保存と、書式だけの違いは取り込まない。
        var openText = AnimatorControllerSerializer.Write(open);
        if (fileText == openText || AnimatorControllerSerializer.Write(loaded) == openText)
        {
            return;
        }
        if (open.IsDirty && ((_keptFileText.TryGetValue(path, out var kept) && kept == fileText) || Ask(open, path) == ReloadChoice.KeepMine))
        {
            _keptFileText[path] = fileText;
            return;
        }
        _undo.Execute(AnimatorControllerCommands.Replace(open, loaded));
        // ファイルと同じ内容になったので、保存済みにする。
        open.MarkSaved();
        _keptFileText.Remove(path);
        _logs?.AddEditorEntry(LogLevel.Info, $"{path} が外部で書き換えられたので、読み直しました");
    }

    private ReloadChoice Ask(AnimatorControllerDocument open, string path)
    {
        _prompting = true;
        try
        {
            return _prompt.Ask(open.Name, path);
        }
        finally
        {
            _prompting = false;
        }
    }
}
