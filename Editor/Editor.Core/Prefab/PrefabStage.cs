using System.Text;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>
/// Prefab Mode。Prefab を開いている間は、シーンの中身、Undo の履歴、選択を退避し、同じドキュメントに Prefab の中身を入れる
/// （ドキュメントを見ている Hierarchy、Inspector、Scene View が、そのまま Prefab を編集できる）。戻ると、退避したものを戻す。
/// Prefab を書いたあとに戻るときは、シーンのインスタンスを今の Prefab から作り直す（そのとき、シーンの Undo の履歴は捨てる）。
/// 変更のたびに Prefab のファイルを書く（保存していない変更は残らない）。書けなかった変更が残っているときは、閉じない。
/// </summary>
public sealed class PrefabStage : ObservableObject
{
    private static readonly UTF8Encoding s_utf8 = new(encoderShouldEmitUTF8Identifier: false);

    private readonly SceneDocument _document;
    private readonly UndoStack _undo;
    private readonly SelectionService _selection;
    private readonly AssetDatabase _database;
    private readonly SchemaDocument _schema;
    private readonly Action<string>? _warn;
    private readonly List<Frame> _frames = [];
    private readonly RelayCommand _backCommand;
    private IReadOnlyList<PrefabBreadcrumb> _breadcrumbs = [];
    private bool _swapping;
    private int _writeCount;
    private SceneDocument? _stashed;
    private bool _discardSceneHistory;

    public PrefabStage(
        SceneDocument document, UndoStack undo, SelectionService selection, AssetDatabase database, SchemaDocument schema,
        Action<string>? warn = null)
    {
        _document = document;
        _undo = undo;
        _selection = selection;
        _database = database;
        _schema = schema;
        _warn = warn;
        _backCommand = new RelayCommand(() => Close(), () => IsOpen);
        CloseToCommand = new RelayCommand<PrefabBreadcrumb>(crumb =>
        {
            if (crumb is not null)
            {
                CloseTo(crumb.Depth);
            }
        });
        _document.Changed += (_, _) => AutoSaveIfNeeded();
        _undo.Changed += (_, _) => AutoSaveIfNeeded();
    }

    /// <summary>
    /// Prefab を開いているあいだの、退避しているシーン。変えると、閉じたときのシーンに入る。開いていなければ null。
    /// 初めに読まれたときに作り、シーンに戻るまで同じものを返す。
    /// </summary>
    public SceneDocument? StashedScene
    {
        get
        {
            if (!IsOpen)
            {
                return null;
            }
            if (_stashed is null)
            {
                // 退避した中身と同じエンティティを持たせる。ここでの編集が、そのまま閉じたときのシーンに入る。
                _stashed = new SceneDocument();
                _stashed.ReplaceAll(_frames[0].Entities, _frames[0].Environment);
                _stashed.MarkSaved();
            }
            return _stashed;
        }
    }

    /// <summary>開いたあとと、閉じたあとに出す（ランタイムへ全体を送り直す合図）。</summary>
    public event Action? Changed;

    /// <summary>Prefab のファイルを書いたあとに出す。引数は絶対パス。</summary>
    public event Action<string>? FileWritten;

    public bool IsOpen => _frames.Count > 0;

    /// <summary>開いている Prefab の名前（拡張子なし）。開いていなければ null。</summary>
    public string? CurrentName => IsOpen ? _document.DisplayName : null;

    /// <summary>シーンのファイル（絶対パス）。Prefab を開いている間は、退避したシーンのもの。保存していないシーンは null。</summary>
    public string? ScenePath => IsOpen ? _frames[0].FilePath : _document.FilePath;

    /// <summary>開いている Prefab のファイル（絶対パス。外側の段から順）。シーンは入れない。開いていなければ空。</summary>
    public IReadOnlyList<string> OpenPaths =>
        IsOpen ? [.. _frames.Skip(1).Select(frame => frame.FilePath).Append(_document.FilePath).OfType<string>()] : [];

    /// <summary>パンくずリスト。シーン、開いた Prefab の順（入れ子を開いたら足す）。開いていなければ空。</summary>
    public IReadOnlyList<PrefabBreadcrumb> Breadcrumbs => _breadcrumbs;

    /// <summary>1 段戻る。</summary>
    public IRelayCommand BackCommand => _backCommand;

    /// <summary>パンくずリストの段まで戻る（今の段なら何もしない）。</summary>
    public IRelayCommand<PrefabBreadcrumb> CloseToCommand { get; }

    /// <summary>
    /// Prefab を開く（Project のダブルクリック、Open Prefab）。引数はプロジェクトのパス。ほかの Prefab を開いていたら、先にシーンまで閉じる
    /// （書けなかった変更が残っていて閉じられなければ false）。読めなかったときは、警告を出して false。
    /// </summary>
    public bool Open(string path)
    {
        return Open(path, nested: false);
    }

    /// <summary>
    /// 今のドキュメントにあるインスタンスの、元の Prefab（GUID）を開く。Prefab を開いている間なら、入れ子として段を積む。
    /// プロジェクトに無ければ false。
    /// </summary>
    public bool OpenGuid(string guid)
    {
        return AssetGuid.TryParse(guid, out var id) && _database.TryGetPath(id, out var path) && Open(path, nested: true);
    }

    private bool Open(string path, bool nested)
    {
        if (_undo.IsTransactionOpen)
        {
            return false;
        }
        var fullPath = _database.FullPath(path);
        if (IsOpen && string.Equals(fullPath, _document.FilePath, StringComparison.OrdinalIgnoreCase))
        {
            return true;
        }

        // 同じ Prefab を 2 段に入れない（外側の段に退避した古い中身が、内側で書いた分を書きつぶすため）。開いている段があれば、そこまで戻る。
        var depth = _frames.FindIndex(frame => string.Equals(fullPath, frame.FilePath, StringComparison.OrdinalIgnoreCase));
        if (depth >= 0)
        {
            return CloseTo(depth);
        }
        PrefabAsset prefab;
        try
        {
            prefab = PrefabSerializer.Read(File.ReadAllText(fullPath, s_utf8), _schema, PrefabSerializer.Loader(_database, _schema), _database);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or SceneYamlException)
        {
            _warn?.Invoke($"Prefab を開けなかった: {path}: {ex.Message}");
            return false;
        }

        // 段を積むのは、入れ子のインスタンスから開いたときだけ。閉じるときに書くのは開いていた Prefab だけなので、上で読んだ中身は古くならない。
        if (!nested && !CloseAll())
        {
            return false;
        }

        // 先に段を積む（Hierarchy は、中身が替わった通知で、開いているかを見る）。
        _frames.Add(new Frame(
            _document.DisplayName, _document.FilePath, _document.IsDirty, [.. _document.Entities()], _document.Environment,
            _undo.Detach(), [.. _selection.Selected], _selection.Primary, _writeCount));
        _swapping = true;
        try
        {
            _selection.Clear();
            _document.SetFilePath(fullPath);
            _document.ReplaceAll(prefab.Entities, _document.Environment);
            _document.MarkSaved();
        }
        finally
        {
            _swapping = false;
        }
        RaiseStageChanged();
        return true;
    }

    /// <summary>
    /// 閉じたときに、退避しているシーンの Undo の履歴を捨てる。開いていなければ何もしない。
    /// 退避しているシーンを、シーンの履歴に無い編集で変えたあとに呼ぶ（前の履歴の Undo で、編集の前の値が戻るのを防ぐ）。
    /// </summary>
    public void DiscardSceneHistory()
    {
        _discardSceneHistory = IsOpen;
    }

    /// <summary>1 段戻る。開いていない、保存できなかったときは false。</summary>
    public bool Close()
    {
        return IsOpen && CloseTo(_frames.Count - 1);
    }

    /// <summary>シーンまで戻る。開いていなければ何もせず true。保存できなかったときは false。</summary>
    public bool CloseAll()
    {
        return CloseTo(0);
    }

    /// <summary>開いている Prefab を書く。開いていない、根が 1 つでない、書けなかったときは false（変更は残る）。</summary>
    public bool Save()
    {
        if (!IsOpen || _document.FilePath is not { } fullPath)
        {
            return false;
        }
        try
        {
            File.WriteAllText(fullPath, PrefabSerializer.Write(new PrefabAsset(_document.Entities()), _schema, _database), s_utf8);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException or SceneYamlException)
        {
            _warn?.Invoke($"Prefab を保存できなかった: {fullPath}: {ex.Message}");
            return false;
        }
        ++_writeCount;
        _document.MarkSaved();
        FileWritten?.Invoke(fullPath);
        return true;
    }

    private bool CloseTo(int depth)
    {
        while (_frames.Count > depth)
        {
            if (!CloseOne())
            {
                return false;
            }
        }
        return true;
    }

    private bool CloseOne()
    {
        if (_undo.IsTransactionOpen)
        {
            return false;
        }
        // 書けなかった変更が残っていれば書き直す。それでも書けなければ、閉じると変更が消えるので閉じない。
        if (_document.IsDirty && !Save())
        {
            _warn?.Invoke($"Prefab を保存できなかったので閉じない: {_document.DisplayName}");
            return false;
        }

        // 先に段を外す（Hierarchy は、中身が替わった通知で、開いているかを見る）。
        var frame = _frames[^1];
        _frames.RemoveAt(_frames.Count - 1);
        var written = frame.WriteCount != _writeCount;
        var toScene = _frames.Count == 0;
        var stashChanged = toScene && _stashed is { IsDirty: true };
        var discardHistory = toScene && _discardSceneHistory;
        if (toScene)
        {
            _stashed = null;
            _discardSceneHistory = false;
        }
        var entities = written ? Reinstantiate(frame) : frame.Entities;
        _swapping = true;
        try
        {
            _selection.Clear();
            _document.SetFilePath(frame.FilePath);
            _document.ReplaceAll(entities, frame.Environment);
            if (!frame.WasDirty && !stashChanged)
            {
                _document.MarkSaved();
            }
            // インスタンスを作り直したときは、履歴のコマンドが持つエンティティが無くなるので、履歴を捨てる。
            _undo.Restore(written || discardHistory ? new UndoHistory([], []) : frame.History);
            var selected = frame.Selected.Where(_document.Contains).ToList();
            _selection.Set(selected, frame.Primary is { } primary && _document.Contains(primary) ? primary : null);
        }
        finally
        {
            _swapping = false;
        }
        RaiseStageChanged();
        return true;
    }

    // 退避した中身を YAML に書いて読み直し、インスタンスを今の Prefab のファイルから作り直す。
    private IReadOnlyList<EntityData> Reinstantiate(Frame frame)
    {
        try
        {
            var temp = new SceneDocument();
            temp.ReplaceAll(frame.Entities, frame.Environment);
            return SceneYaml.Read(SceneYaml.Write(temp, _schema), _schema, PrefabSerializer.Loader(_database, _schema));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException or SceneYamlException)
        {
            _warn?.Invoke($"Prefab の変更をインスタンスに反映できなかった: {ex.Message}");
            return frame.Entities;
        }
    }

    // ドラッグの間（Undo のトランザクションの間）は書かず、終わったときに書く。
    private void AutoSaveIfNeeded()
    {
        if (IsOpen && !_swapping && !_undo.IsTransactionOpen && _document.IsDirty)
        {
            Save();
        }
    }

    private void RaiseStageChanged()
    {
        var crumbs = new List<PrefabBreadcrumb>();
        if (IsOpen)
        {
            crumbs.AddRange(_frames.Select((frame, depth) => new PrefabBreadcrumb(frame.Name, depth)));
            crumbs.Add(new PrefabBreadcrumb(_document.DisplayName, _frames.Count));
        }
        _breadcrumbs = crumbs;
        OnPropertyChanged(nameof(IsOpen));
        OnPropertyChanged(nameof(CurrentName));
        OnPropertyChanged(nameof(Breadcrumbs));
        _backCommand.NotifyCanExecuteChanged();
        Changed?.Invoke();
    }

    // 退避した 1 段（シーン、または外側の Prefab）。
    private sealed record Frame(
        string Name, string? FilePath, bool WasDirty, IReadOnlyList<EntityData> Entities, EnvironmentSettings Environment,
        UndoHistory History, IReadOnlyList<EntityId> Selected, EntityId? Primary, int WriteCount);
}

/// <summary>パンくずリストの 1 段。<paramref name="Depth"/> は 0 がシーン。</summary>
public sealed record PrefabBreadcrumb(string Name, int Depth);
