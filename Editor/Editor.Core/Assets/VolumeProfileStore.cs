using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 開いている Volume Profile の置き場（13_Volume §3.2、25_Inspector 3.4 節）。Volume は Profile をファイルのパス（プロジェクトの根からの
/// 相対。<c>/</c> 区切り。D-VOL-11）で指すので、パスから <see cref="VolumeProfileDocument"/> を引く。
/// 同じパスは同じ <see cref="VolumeProfileDocument"/> を返す（共有アセット。ある Volume の編集は、同じ Profile を指す別の Volume にも見える）。
/// 引いた Profile は未保存のアセットの一覧（<see cref="DirtyAssetTracker"/>）に登録するので、保存の操作で書かれる。
/// </summary>
public sealed class VolumeProfileStore
{
    private readonly Dictionary<string, VolumeProfileDocument> _documents = new(StringComparer.OrdinalIgnoreCase);
    private readonly DirtyAssetTracker? _tracker;

    /// <param name="schema">Profile を型情報（<c>volumeOverrides</c>）で検証して読むための型情報。</param>
    /// <param name="projectRoot">相対パスの基準（プロジェクトの根）。</param>
    /// <param name="tracker">未保存の一覧。無いときは、登録しない。</param>
    public VolumeProfileStore(SchemaDocument schema, string projectRoot, DirtyAssetTracker? tracker = null)
    {
        Schema = schema;
        ProjectRoot = projectRoot;
        _tracker = tracker;
    }

    /// <summary>
    /// プロジェクトの根を探す。シーンのファイルから上へたどり、<c>Assets</c> フォルダを持つ最初のフォルダ。見つからない、
    /// またはシーンのファイルが無いときは、現在のフォルダ。プロジェクトを開く操作（FR-PRJ）ができるまでの、仮の決め方。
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
        return _documents.ContainsKey(Normalize(path)) || File.Exists(FullPath(path));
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
        var key = Normalize(path);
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
        }
        _documents[key] = document;
        _tracker?.Register(document);
    }

    /// <summary>開いた Profile から外す（New / Clone の Undo。未保存の一覧からも外す）。</summary>
    internal void Remove(string path, VolumeProfileDocument document)
    {
        var key = Normalize(path);
        if (_documents.TryGetValue(key, out var current) && ReferenceEquals(current, document))
        {
            _documents.Remove(key);
        }
        _tracker?.Unregister(document);
    }
}
