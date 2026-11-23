using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>未保存の編集があるときの、外部の変更の取り込み方の選択（26_Project、21_通信と同期「ホットリロードの分担」）。</summary>
public enum ReloadChoice
{
    /// <summary>ファイルの内容を読み込む（自分の編集は、Undo で戻せる）。</summary>
    LoadFromFile,

    /// <summary>自分の編集を残す（ファイルは、次に保存するまで書き換えない）。</summary>
    KeepMine,
}

/// <summary>競合の確認を出す窓口。画面（WPF）の実装と、テストの偽物がある。</summary>
public interface IReloadConflictPrompt
{
    /// <summary>
    /// 未保存の編集がある Profile が、外部で書き換えられたとき。「ファイルの内容を読み込む」と「自分の編集を残す」の 2 つで聞く。
    /// </summary>
    /// <param name="name">Profile の名前。</param>
    /// <param name="path">プロジェクトの根からの相対パス。</param>
    ReloadChoice Ask(string name, string path);
}

/// <summary>
/// Profile などのドキュメントの外部の変更を読み直し、編集として取り込んでランタイムへ送る（FR-PRJ-03）。
/// <see cref="AssetWatcher.FileChanged"/> の <c>.volumeprofile</c> が、すでに開いている Profile（<see cref="VolumeProfileStore"/>）のときだけ動く
/// （開いていない Profile は、開くときに読むので、反映することが無い）。
/// ファイルの内容が、開いている中身と同じ（自分の保存、書式だけの違い）なら何もしない。未保存の編集があれば、競合の確認を出す。
/// 取り込みは Undo の 1 つの編集（<see cref="VolumeProfileCommands.ReplaceContent"/>）で、取り込んだあとはファイルと同じ内容なので保存済みにする。
/// UI スレッドだけで使う。
/// </summary>
public sealed class DocumentReloader : IDisposable
{
    private const string ProfileExtension = ".volumeprofile";

    private readonly VolumeProfileStore _store;
    private readonly AssetWatcher _watcher;
    private readonly IReloadConflictPrompt _prompt;
    private readonly Action<VolumeProfileDocument>? _reloaded;
    private readonly UndoStack? _undo;
    private readonly LogStore? _logs;
    // 「自分の編集を残す」を選んだときのファイルの内容。同じ内容では聞き直さない。
    private readonly Dictionary<string, string> _keptFileText = new(StringComparer.OrdinalIgnoreCase);
    private readonly Queue<string> _deferred = new();
    private bool _prompting;

    /// <param name="store">開いている Profile の置き場。</param>
    /// <param name="watcher">外部の変更の元。</param>
    /// <param name="prompt">競合の確認。</param>
    /// <param name="reloaded">取り込んだあとに呼ぶ（ランタイムへ全体を送り直す）。</param>
    /// <param name="undo">取り込みを 1 つの編集として積む Undo の履歴。無いときは積まない。</param>
    /// <param name="logs">読めなかったときの警告と、取り込んだ記録の出し先。</param>
    public DocumentReloader(
        VolumeProfileStore store, AssetWatcher watcher, IReloadConflictPrompt prompt,
        Action<VolumeProfileDocument>? reloaded = null, UndoStack? undo = null, LogStore? logs = null)
    {
        _store = store;
        _watcher = watcher;
        _prompt = prompt;
        _reloaded = reloaded;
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
        if (change.Kind == FileChangeKind.Deleted || !change.Path.EndsWith(ProfileExtension, StringComparison.OrdinalIgnoreCase))
        {
            return;
        }
        if (_prompting)
        {
            // 確認を出している間に届いた変更は、確認が終わってから読む。
            _deferred.Enqueue(change.Path);
            return;
        }
        Reload(change.Path);
    }

    private void Reload(string path)
    {
        var open = _store.FindOpen(path);
        if (open is null)
        {
            return;
        }
        var loaded = _store.ReadFromDisk(path, out var error);
        if (loaded is null)
        {
            _logs?.AddEditorEntry(LogLevel.Warning, $"{error}（外部の変更を取り込めませんでした）");
            return;
        }
        if (VolumeProfileSerializer.Write(loaded) == VolumeProfileSerializer.Write(open))
        {
            return;
        }

        var fileText = VolumeProfileSerializer.Write(loaded);
        if (open.IsDirty)
        {
            if (_keptFileText.TryGetValue(path, out var kept) && kept == fileText)
            {
                return;
            }
            ReloadChoice choice;
            _prompting = true;
            try
            {
                choice = _prompt.Ask(open.Name, path);
            }
            finally
            {
                _prompting = false;
            }
            if (choice == ReloadChoice.KeepMine)
            {
                _keptFileText[path] = fileText;
            }
            else
            {
                Apply(open, loaded, path);
            }
            DrainDeferred();
            return;
        }
        Apply(open, loaded, path);
    }

    private void Apply(VolumeProfileDocument open, VolumeProfileDocument loaded, string path)
    {
        var command = VolumeProfileCommands.ReplaceContent(open, loaded);
        if (_undo is not null)
        {
            _undo.Execute(command);
        }
        else
        {
            command.Do();
        }
        // ファイルと同じ内容になったので、保存済みにする。
        open.MarkSaved();
        _keptFileText.Remove(path);
        _logs?.AddEditorEntry(LogLevel.Info, $"{path} が外部で書き換えられたので、読み直しました");
        _reloaded?.Invoke(open);
    }

    private void DrainDeferred()
    {
        while (!_prompting && _deferred.TryDequeue(out var path))
        {
            Reload(path);
        }
    }
}
