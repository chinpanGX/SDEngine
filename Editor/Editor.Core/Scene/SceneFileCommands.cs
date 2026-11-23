using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Scene;

/// <summary>
/// File メニューの New Scene、Open Scene、Save、Save As（FR-EDT-09）。Unity と同じく、未保存の変更があれば、
/// 別のシーンに替える前に確認する（<see cref="UnsavedChangesGuard"/>）。
/// </summary>
public sealed class SceneFileCommands
{
    private readonly SceneDocument _scene;
    private readonly SceneSerializer _serializer;
    private readonly SaveService _save;
    private readonly UnsavedChangesGuard _guard;
    private readonly ISceneFileDialogs _dialogs;
    private readonly UndoStack? _undo;
    private readonly SelectionService? _selection;
    private readonly AssetDatabase? _database;

    public SceneFileCommands(
        SceneDocument scene, SceneSerializer serializer, SaveService save, UnsavedChangesGuard guard, ISceneFileDialogs dialogs,
        UndoStack? undo = null, SelectionService? selection = null, AssetDatabase? database = null)
    {
        _scene = scene;
        _serializer = serializer;
        _save = save;
        _guard = guard;
        _dialogs = dialogs;
        _undo = undo;
        _selection = selection;
        _database = database;
        NewSceneCommand = new RelayCommand(() => NewScene());
        OpenSceneCommand = new RelayCommand(() => OpenScene());
        SaveCommand = new RelayCommand(() => _save.Save());
        SaveAsCommand = new RelayCommand(() => _save.SaveAs());
    }

    public ICommand NewSceneCommand { get; }

    public ICommand OpenSceneCommand { get; }

    public ICommand SaveCommand { get; }

    public ICommand SaveAsCommand { get; }

    /// <summary>読めなかったとき、人が読む理由。画面とログが受ける（保存の失敗は <see cref="SaveService.Failed"/>）。</summary>
    public event Action<string>? Failed;

    /// <summary>開いているシーンを別のものに入れ替えたとき（New Scene、Open Scene）。ランタイムへの全体送りの合図に使う。</summary>
    public event EventHandler? SceneReplaced;

    /// <summary>終了してよいか（終了時の保存確認）。</summary>
    public bool ConfirmExit()
    {
        return _guard.ConfirmCanDiscard();
    }

    /// <summary>名前の無い空のシーンにする。確認で Cancel したとき（と、保存に失敗したとき）は、何もしない。</summary>
    public bool NewScene()
    {
        if (!_guard.ConfirmCanDiscard())
        {
            return false;
        }
        _scene.ReplaceAll([]);
        _scene.SetFilePath(null);
        _scene.MarkSaved();
        AfterReplaced();
        return true;
    }

    /// <summary>ファイルを聞いて開く。取り消したとき、確認で Cancel したとき、読めなかったときは、何もしない（false）。</summary>
    public bool OpenScene()
    {
        if (!_guard.ConfirmCanDiscard())
        {
            return false;
        }
        var path = _dialogs.AskOpenPath();
        return !string.IsNullOrWhiteSpace(path) && OpenPath(path);
    }

    /// <summary>確認なしで、このファイルを開く。読めなかったときは <see cref="Failed"/> で知らせ、開いているシーンはそのまま。</summary>
    public bool OpenPath(string path)
    {
        try
        {
            _serializer.Load(path, _scene, _database);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or SceneYamlException or SceneMigrationException)
        {
            Failed?.Invoke($"シーンを開けない: {path}（{exception.Message}）");
            return false;
        }
        AfterReplaced();
        return true;
    }

    // 別のシーンの選択と履歴は持ち越さない。
    private void AfterReplaced()
    {
        _selection?.Set([], null);
        _undo?.Clear();
        SceneReplaced?.Invoke(this, EventArgs.Empty);
    }
}
