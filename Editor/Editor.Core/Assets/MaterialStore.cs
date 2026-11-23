namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 開いている Material の置き場（FR-INS-08）。パス（プロジェクトの根からの相対。<c>/</c> 区切り）から <see cref="MaterialDocument"/> を引く。
/// 同じパスは同じ <see cref="MaterialDocument"/> を返す（共有アセット）。引いた Material は未保存の一覧（<see cref="DirtyAssetTracker"/>）に
/// 登録するので、保存の操作で書かれる。<c>Assets/</c> の外（<c>Tests/Data/</c>）のファイルも開ける。
/// </summary>
public sealed class MaterialStore(string projectRoot, DirtyAssetTracker? tracker = null)
{
    private readonly Dictionary<string, MaterialDocument> _documents = new(StringComparer.OrdinalIgnoreCase);

    public string ProjectRoot { get; } = projectRoot;

    /// <summary>Material がファイルに書かれたとき（絶対パス）。ファイル監視が、自分の書き込みを無視するための控えに使う（FR-PRJ-03）。</summary>
    public event Action<string>? FileWritten;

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
        located.Saved += (_, _) => FileWritten?.Invoke(located.Path!);
        _documents[key] = located;
        tracker?.Register(located);
        return located;
    }

    private static string Normalize(string path)
    {
        return path.Replace('\\', '/');
    }
}
