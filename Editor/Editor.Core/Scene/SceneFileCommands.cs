using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Scene;

/// <summary>
/// File メニューの New Scene、Open Scene、Save、Save As。Unity と同じく、未保存の変更があれば、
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
    private readonly IPendingInputCommitter? _committer;

    /// <param name="committer">
    /// 入力欄に打っている途中の値を確定するもの。あれば、保存と、未保存の確認の前に呼ぶ。
    /// </param>
    public SceneFileCommands(
        SceneDocument scene, SceneSerializer serializer, SaveService save, UnsavedChangesGuard guard, ISceneFileDialogs dialogs,
        UndoStack? undo = null, SelectionService? selection = null, AssetDatabase? database = null,
        IPendingInputCommitter? committer = null)
    {
        _committer = committer;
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
        SaveCommand = new RelayCommand(Save);
        SaveAsCommand = new RelayCommand(SaveAs);
    }

    public ICommand NewSceneCommand { get; }

    public ICommand OpenSceneCommand { get; }

    public ICommand SaveCommand { get; }

    public ICommand SaveAsCommand { get; }

    /// <summary>読めなかったとき、人が読む理由。画面とログが受ける（保存の失敗は <see cref="SaveService.Failed"/>）。</summary>
    public event Action<string>? Failed;

    /// <summary>開いているシーンを別のものに入れ替えたとき（New Scene、Open Scene）。ランタイムへの全体送りの合図に使う。</summary>
    public event EventHandler? SceneReplaced;

    /// <summary>
    /// Prefab Mode。開いている間、Save は開いている Prefab を書き、Save As は何もしない。
    /// シーンを替える前と終了の前に、Prefab Mode を全部閉じる（保存していない変更があれば聞く）。
    /// </summary>
    public PrefabStage? PrefabStage { get; set; }

    /// <summary>終了してよいか（終了時の保存確認）。</summary>
    public bool ConfirmExit()
    {
        CommitPendingInput();
        return LeavePrefabMode() && _guard.ConfirmCanDiscard();
    }

    /// <summary>名前の無い空のシーンにする。確認で Cancel したとき（と、保存に失敗したとき）は、何もしない。</summary>
    public bool NewScene()
    {
        CommitPendingInput();
        if (!LeavePrefabMode() || !_guard.ConfirmCanDiscard())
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
        CommitPendingInput();
        if (!LeavePrefabMode() || !_guard.ConfirmCanDiscard())
        {
            return false;
        }
        var path = _dialogs.AskOpenPath();
        return !string.IsNullOrWhiteSpace(path) && OpenPath(path);
    }

    /// <summary>保存の確認のあとに、このファイルを開く。確認で Cancel したとき、読めなかったときは、何もしない（false）。</summary>
    public bool OpenSceneAt(string path)
    {
        CommitPendingInput();
        return LeavePrefabMode() && _guard.ConfirmCanDiscard() && OpenPath(path);
    }

    /// <summary>確認なしで、このファイルを開く。読めなかったときは <see cref="Failed"/> で知らせ、開いているシーンはそのまま。</summary>
    public bool OpenPath(string path)
    {
        if (!LeavePrefabMode())
        {
            return false;
        }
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

    private void Save()
    {
        CommitPendingInput();
        if (PrefabStage is { IsOpen: true } stage)
        {
            stage.Save();
        }
        else
        {
            _save.Save();
        }
    }

    private void SaveAs()
    {
        CommitPendingInput();
        if (PrefabStage?.IsOpen != true)
        {
            _save.SaveAs();
        }
    }

    // 入力欄に打っている途中の値は、まだシーンに入っていない。未保存かを調べる前と、書く前に入れないと、
    // 打った値がファイルに入らず、終了時の確認も出ない。
    private void CommitPendingInput()
    {
        _committer?.Commit();
    }

    // Prefab Mode を全部閉じる。取り消したときは false。
    private bool LeavePrefabMode()
    {
        return PrefabStage?.CloseAll() != false;
    }

    // 別のシーンの選択と履歴は持ち越さない。
    private void AfterReplaced()
    {
        _selection?.Set([], null);
        _undo?.Clear();
        SceneReplaced?.Invoke(this, EventArgs.Empty);
    }
}
