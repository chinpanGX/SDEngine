namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 開いている Material の置き場。パス（プロジェクトの根からの相対。<c>/</c> 区切り）から <see cref="MaterialDocument"/> を引く。
/// 同じパスは同じ <see cref="MaterialDocument"/> を返す（共有アセット）。引いた Material は未保存の一覧（<see cref="DirtyAssetTracker"/>）に
/// 登録するので、保存の操作で書かれる。<c>Assets/</c> の外（<c>Tests/Data/</c>）のファイルも開ける。
/// </summary>
public sealed class MaterialStore(string projectRoot, DirtyAssetTracker? tracker = null)
{
    private readonly Dictionary<string, MaterialDocument> _documents = new(StringComparer.OrdinalIgnoreCase);

    public string ProjectRoot { get; } = projectRoot;

    /// <summary>Material がファイルに書かれたとき（絶対パス）。ファイル監視が、自分の書き込みを無視するための控えに使う。</summary>
    public event Action<string>? FileWritten;

    /// <summary>開いている Material すべて（全体送りで、未保存の編集を運ぶ用）。</summary>
    public IReadOnlyCollection<MaterialDocument> OpenDocuments => _documents.Values;

    /// <summary>すでに開いている Material。開いていなければ null（ファイルは読まない）。</summary>
    public MaterialDocument? Find(string path)
    {
        return _documents.GetValueOrDefault(Normalize(path));
    }

    /// <summary>開く（開いていればそれを返す）。</summary>
    /// <exception cref="MaterialException">ファイルが読めない。</exception>
    public MaterialDocument Open(string path)
    {
        var key = Normalize(path);
        if (_documents.TryGetValue(key, out var existing))
        {
            return existing;
        }
        var full = Path.IsPathRooted(path) ? path : Path.Combine(ProjectRoot, key);
        // 保存先は、読んだファイルの場所（相対パスで開いても、絶対パスで書く）。
        var located = MaterialSerializer.Load(Path.GetFullPath(full));
        located.Guid = ReadGuid(located.Path!);
        located.Saved += (_, _) => FileWritten?.Invoke(located.Path!);
        _documents[key] = located;
        tracker?.Register(located);
        Opened?.Invoke(located);
        return located;
    }

    /// <summary>Material を新しく開いたとき（<see cref="Open"/> が読み込んだとき。すでに開いていたときは出ない）。</summary>
    public event Action<MaterialDocument>? Opened;

    /// <summary>
    /// パスと同じか、その下の Material を閉じる（アセットの削除）。未保存の一覧からも外すので、保存してもファイルは戻らない。
    /// </summary>
    public void Close(string path)
    {
        var root = FullPath(path);
        foreach (var key in _documents.Keys.Where(key => AssetDatabase.IsSameOrUnder(FullPath(key), root)).ToList())
        {
            _documents.Remove(key, out var document);
            tracker?.Unregister(document!);
            Closed?.Invoke(document!);
        }
    }

    /// <summary>Material を閉じたとき。</summary>
    public event Action<MaterialDocument>? Closed;

    /// <summary>横の <c>.meta</c>（<c>&lt;ファイル&gt;.meta</c>）の GUID。<c>Assets/</c> の外のファイルも読む。無い、読めないときは null。</summary>
    public static string? ReadGuid(string materialPath)
    {
        var metaPath = materialPath + MetaFile.MetaExtension;
        try
        {
            return File.Exists(metaPath) ? MetaFile.Read(File.ReadAllText(metaPath)).Guid.ToString() : null;
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or MetaFileException)
        {
            return null;
        }
    }

    private string FullPath(string path)
    {
        return Path.GetFullPath(Path.Combine(ProjectRoot, Normalize(path)));
    }

    private static string Normalize(string path)
    {
        return path.Replace('\\', '/');
    }
}
