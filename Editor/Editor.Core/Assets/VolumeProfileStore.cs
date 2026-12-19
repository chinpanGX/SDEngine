using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 開いている Volume Profile の置き場。Volume は Profile をファイルのパス（プロジェクトの根からの
/// 相対。<c>/</c> 区切り）で指すので、パスから <see cref="VolumeProfileDocument"/> を引く。
/// 同じパスは同じ <see cref="VolumeProfileDocument"/> を返す（共有アセット。ある Volume の編集は、同じ Profile を指す別の Volume にも見える）。
/// 引いた Profile は未保存のアセットの一覧（<see cref="DirtyAssetTracker"/>）に登録するので、保存の操作で書かれる。
/// </summary>
public sealed class VolumeProfileStore
{
    private readonly Dictionary<string, VolumeProfileDocument> _documents = new(StringComparer.OrdinalIgnoreCase);
    private readonly HashSet<string> _deletedPaths = new(StringComparer.OrdinalIgnoreCase);
    private readonly DirtyAssetTracker? _tracker;
    private readonly AssetDatabase? _database;

    /// <param name="schema">Profile を型情報（<c>volumeOverrides</c>）で検証して読むための型情報。</param>
    /// <param name="projectRoot">相対パスの基準（プロジェクトの根）。<paramref name="database"/> があるときは、表の根を使い、この引数は使わない（GUID から引いたパスと、ファイルの場所の基準を同じにするため）。</param>
    /// <param name="tracker">未保存の一覧。無いときは、登録しない。</param>
    /// <param name="database">GUID の表。あれば、Volume の <c>profile</c> が GUID の文字列でも引ける。</param>
    public VolumeProfileStore(SchemaDocument schema, string projectRoot, DirtyAssetTracker? tracker = null, AssetDatabase? database = null)
    {
        Schema = schema;
        ProjectRoot = database?.Root ?? projectRoot;
        _tracker = tracker;
        _database = database;
    }

    // Volume の profile は、GUID の文字列か、パスで保存した古い値。GUID は表でパスにする（表に無い GUID は引けない）。
    private string? ResolveValue(string? value)
    {
        if (value is null || _database is null)
        {
            return value;
        }
        return _database.ResolvePath(value);
    }

    /// <summary>Volume の <c>profile</c> の値（GUID の文字列か、パス）を、パスにする。GUID が表に無いときと、値が空のときは null。</summary>
    public string? ResolvePath(string? value)
    {
        return string.IsNullOrWhiteSpace(value) ? null : ResolveValue(value);
    }

    /// <summary>
    /// Volume の <c>profile</c> に書く値。表に GUID があれば GUID の文字列、無ければパス。
    /// 作ったばかりの Profile はファイルがまだ無く（<c>.meta</c> も無く）、GUID が無い。そのパスは、保存して表を作り直したあとの読み込みで
    /// GUID に直す（<see cref="PathReferenceMigration"/>）。
    /// </summary>
    public string ReferenceFor(string path)
    {
        var normalized = Normalize(path);
        return _database is not null && _database.TryGetGuid(normalized, out var guid) ? guid.ToString() : normalized;
    }

    /// <summary>
    /// プロジェクトの根を探す。シーンのファイルから上へたどり、<c>Assets</c> フォルダを持つ最初のフォルダ。見つからない、
    /// またはシーンのファイルが無いときは、現在のフォルダ。プロジェクトを開く操作ができるまでの、仮の決め方。
    /// </summary>
    public static string FindProjectRoot(string? scenePath)
    {
        if (!string.IsNullOrWhiteSpace(scenePath))
        {
            for (var directory = new DirectoryInfo(Path.GetDirectoryName(Path.GetFullPath(scenePath))!); directory is not null; directory = directory.Parent)
            {
                if (Directory.Exists(Path.Combine(directory.FullName, "Assets")))
                {
                    return directory.FullName;
                }
            }
        }
        return Directory.GetCurrentDirectory();
    }

    public SchemaDocument Schema { get; }

    /// <summary>開いた Profile がファイルに書かれたとき（絶対パス）。ファイル監視が、自分の書き込みを無視するための控えに使う。</summary>
    public event Action<string>? FileWritten;

    /// <summary>すでに開いている Profile。開いていなければ null（ファイルは読まない）。</summary>
    public VolumeProfileDocument? FindOpen(string path)
    {
        return _documents.GetValueOrDefault(Normalize(path));
    }

    /// <summary>
    /// ファイルから Profile を読み直した、新しい入れ物（置き場には足さない。外部の変更の取り込み用）。
    /// パスで保存した参照は、<see cref="Find(string?, out string?)"/> と同じく GUID に直す。読めないときは null（<paramref name="error"/> に理由）。
    /// </summary>
    internal VolumeProfileDocument? ReadFromDisk(string path, out string? error)
    {
        error = null;
        var key = Normalize(path);
        try
        {
            var loaded = VolumeProfileSerializer.Load(FullPath(key), Schema);
            if (_database is not null)
            {
                PathReferenceMigration.MigrateProfileReferences(loaded, _database);
            }
            return loaded;
        }
        catch (Exception exception) when (exception is VolumeProfileException or IOException or UnauthorizedAccessException)
        {
            error = $"読み込めない: {key}（{exception.Message}）";
            return null;
        }
    }

    public string ProjectRoot { get; }

    /// <summary>パスの書き方をそろえる（前後の空白を取り、<c>\</c> を <c>/</c> にする）。</summary>
    public static string Normalize(string path)
    {
        return path.Trim().Replace('\\', '/');
    }

    /// <summary>ファイルの場所（絶対パス）。</summary>
    public string FullPath(string path)
    {
        var normalized = Normalize(path);
        return Path.GetFullPath(Path.IsPathRooted(normalized) ? normalized : Path.Combine(ProjectRoot, normalized));
    }

    /// <summary>そのパスの Profile を、すでに開いているか、ファイルがある。</summary>
    public bool Exists(string path)
    {
        return ResolveValue(path) is { } resolved && (_documents.ContainsKey(Normalize(resolved)) || File.Exists(FullPath(resolved)));
    }

    /// <summary>
    /// パスの Profile。開いていればそれを、無ければファイルから読んで開く。パスが空、ファイルが無い、読めないときは null
    /// （<paramref name="error"/> に理由。パスが空のときは null）。読めなかったものは、次に引くときにもう一度読む。
    /// </summary>
    public VolumeProfileDocument? Find(string? path, out string? error)
    {
        error = null;
        if (string.IsNullOrWhiteSpace(path))
        {
            return null;
        }
        if (ResolveValue(path) is not { } resolved)
        {
            error = $"GUID に対応するファイルが無い: {path}";
            return null;
        }
        var key = Normalize(resolved);
        if (_documents.TryGetValue(key, out var open))
        {
            return open;
        }
        var full = FullPath(key);
        if (!File.Exists(full))
        {
            error = $"ファイルが無い: {key}";
            return null;
        }
        try
        {
            var loaded = VolumeProfileSerializer.Load(full, Schema);
            // パスで保存した Texture の参照は、読んだときに GUID に直す。読み込みの置き換えなので、未保存の印は付けない。
            if (_database is not null)
            {
                PathReferenceMigration.MigrateProfileReferences(loaded, _database);
            }
            Add(key, loaded);
            return loaded;
        }
        catch (Exception exception) when (exception is VolumeProfileException or IOException or UnauthorizedAccessException)
        {
            error = $"読み込めない: {key}（{exception.Message}）";
            return null;
        }
    }

    public VolumeProfileDocument? Find(string? path)
    {
        return Find(path, out _);
    }

    /// <summary>ファイルがまだ無い、空の Profile を作る（未保存の印付き。置き場には足さない。<see cref="Add"/>）。</summary>
    internal VolumeProfileDocument CreateEmpty(string path)
    {
        var document = new VolumeProfileDocument(Schema, FullPath(path));
        document.MarkUnsaved();
        return document;
    }

    /// <summary>元の Profile の中身を複製した、別のパスの Profile を作る（置き場には足さない）。</summary>
    internal VolumeProfileDocument CreateClone(VolumeProfileDocument source, string path)
    {
        return source.CloneTo(FullPath(path));
    }

    /// <summary>開いた Profile として足す（未保存の一覧にも登録する）。同じパスのものがあれば置き換える。</summary>
    internal void Add(string path, VolumeProfileDocument document)
    {
        var key = Normalize(path);
        if (_documents.TryGetValue(key, out var old) && !ReferenceEquals(old, document))
        {
            _tracker?.Unregister(old);
            old.Saved -= OnSaved;
        }
        _documents[key] = document;
        document.Saved -= OnSaved;
        document.Saved += OnSaved;
        _tracker?.Register(document);
    }

    private void OnSaved(object? sender, EventArgs e)
    {
        if (sender is VolumeProfileDocument { Path: { } path })
        {
            FileWritten?.Invoke(System.IO.Path.GetFullPath(path));
        }
    }

    /// <summary>開いた Profile から外す（New / Clone の Undo。未保存の一覧からも外す）。</summary>
    internal void Remove(string path, VolumeProfileDocument document)
    {
        var key = Normalize(path);
        if (_documents.TryGetValue(key, out var current) && ReferenceEquals(current, document))
        {
            _documents.Remove(key);
        }
        document.Saved -= OnSaved;
        _tracker?.Unregister(document);
    }

    /// <summary>
    /// パスと同じか、その下の Profile を閉じる（アセットの削除。まだ保存していないものも閉じる。残すと、保存でフォルダが戻るため）。
    /// 開いていなくても、<see cref="WasDeleted"/> のためにパスを控える。
    /// </summary>
    public void Close(string path)
    {
        var root = FullPath(path);
        _deletedPaths.Add(root);
        foreach (var (key, document) in _documents.Where(entry => AssetDatabase.IsSameOrUnder(FullPath(entry.Key), root)).ToList())
        {
            Remove(key, document);
            // New の Redo でこの文書が戻ったときに、保存済みに見えてファイルが無い状態にしない。
            document.MarkUnsaved();
        }
    }

    /// <summary>
    /// Volume の <c>profile</c> の値が、<see cref="Close"/> で閉じたパスか、その下を指し、今もファイルが無いか。
    /// 値が GUID のときは偽（GUID は表に無いことで、消えたと分かる）。
    /// </summary>
    public bool WasDeleted(string? value)
    {
        if (string.IsNullOrWhiteSpace(value) || AssetGuid.TryParse(value.Trim(), out _) || Exists(value))
        {
            return false;
        }
        var full = FullPath(value);
        return _deletedPaths.Any(deleted => AssetDatabase.IsSameOrUnder(full, deleted));
    }
}
