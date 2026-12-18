using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Scripts;

/// <summary>
/// スクリプトのコンポーネントの型の名前と、その型を宣言する <c>.h</c>（<c>&lt;型の名前&gt;.h</c>）の GUID を、相互に引く表。
/// 作った時点の写しなので、ファイルを足したり動かしたりしたあとは、作り直す。
/// </summary>
public sealed class ScriptTypeMap
{
    public const string HeaderExtension = ".h";

    // 値が null の名前は、同じ名前の .h が 2 つ以上ある。
    private readonly Dictionary<string, AssetGuid?> _guidByName = new(StringComparer.Ordinal);
    private readonly Dictionary<AssetGuid, string> _nameByGuid = [];

    /// <param name="headers"><c>.h</c> のパスと GUID の組。</param>
    public ScriptTypeMap(IEnumerable<KeyValuePair<string, AssetGuid>> headers)
    {
        foreach (var (path, guid) in headers)
        {
            var name = Path.GetFileNameWithoutExtension(path);
            _nameByGuid[guid] = name;
            // 同じ名前の .h が 2 つあると、どちらが型の宣言か決まらないので、名前からは引けなくする。
            _guidByName[name] = _guidByName.ContainsKey(name) ? null : guid;
        }
    }

    /// <summary>GUID の表にある <c>.h</c> から作る。表が無ければ null（スクリプトのコンポーネントを、型の名前のまま読み書きする）。</summary>
    public static ScriptTypeMap? From(AssetDatabase? database)
    {
        if (database is null)
        {
            return null;
        }
        var headers = new List<KeyValuePair<string, AssetGuid>>();
        foreach (var path in database.Paths.Where(IsHeader))
        {
            if (database.TryGetGuid(path, out var guid))
            {
                headers.Add(new(path, guid));
            }
        }
        return new ScriptTypeMap(headers);
    }

    /// <summary>型を宣言する <c>.h</c> の GUID。<c>.h</c> が無いときと、同じ名前の <c>.h</c> が 2 つ以上あるときは null。</summary>
    public AssetGuid? FindGuid(string typeName)
    {
        return _guidByName.GetValueOrDefault(typeName);
    }

    /// <summary>この GUID の <c>.h</c> が宣言する型の名前（拡張子を除いたファイルの名前）。<c>.h</c> の GUID でなければ null。</summary>
    public string? FindTypeName(AssetGuid guid)
    {
        return _nameByGuid.GetValueOrDefault(guid);
    }

    /// <summary>
    /// スクリプトのコンポーネントの型ごとに、型の名前と同じ名前の <c>.h</c> がちょうど 1 つあるかを確かめる。
    /// コンポーネントの型でない名前の <c>.h</c>（補助のヘッダ）は、重なっていてもよい。
    /// </summary>
    /// <param name="typeNames">スクリプトのコンポーネントの型の名前。</param>
    /// <param name="headerPaths">プロジェクトのファイルのパス（<c>.h</c> でないものは見ない）。</param>
    public static IReadOnlyList<ScriptBuildError> Check(IEnumerable<string> typeNames, IEnumerable<string> headerPaths)
    {
        var byName = headerPaths.Where(IsHeader).ToLookup(path => Path.GetFileNameWithoutExtension(path), StringComparer.Ordinal);
        var errors = new List<ScriptBuildError>();
        foreach (var typeName in typeNames.Distinct(StringComparer.Ordinal).Order(StringComparer.Ordinal))
        {
            var files = byName[typeName].Order(StringComparer.Ordinal).ToList();
            if (files.Count == 0)
            {
                errors.Add(new ScriptBuildError(string.Empty, 0,
                    $"コンポーネント {typeName} を宣言する {typeName}{HeaderExtension} がありません。"
                    + "スクリプトのコンポーネントは、型の名前と同じ名前の .h で宣言してください。"));
            }
            else if (files.Count > 1)
            {
                errors.Add(new ScriptBuildError(files[1], 0,
                    $"{typeName}{HeaderExtension} が {files.Count} つあります（{string.Join("、", files)}）。"
                    + $"コンポーネント {typeName} を宣言する .h は、1 つだけにしてください。"));
            }
        }
        return errors;
    }

    private static bool IsHeader(string path)
    {
        return string.Equals(Path.GetExtension(path), HeaderExtension, StringComparison.OrdinalIgnoreCase);
    }
}
