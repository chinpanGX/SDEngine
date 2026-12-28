using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>選択リストに並べる 1 つのアセット（サブアセットは、親のアセットと別の行）。</summary>
/// <param name="Name">行の名前（拡張子を除いたファイル名、サブアセットは <c>.meta</c> の表の名前）。</param>
/// <param name="Path">親のアセットのパス（内蔵のアセットは空）。</param>
public sealed record AssetCandidate(string Name, string Path, AssetDragData Data);

/// <summary>
/// アセット参照の欄が使う、プロジェクトのアセットの窓口。参照の値（<c>{"guid", "fileID"}</c>）から名前を引き、
/// 選択リストに並べる、欄の種類（<c>assetType</c>）に合うアセットを探す。探し方は Project の検索（<see cref="AssetSearch"/>）と同じ。
/// 内蔵のアセット（Cube など。<see cref="BuiltinAssets"/>）も引く。
/// </summary>
public sealed class AssetReferenceCatalog
{
    private static readonly (string Name, string Type, AssetRef Reference)[] Builtins =
    [
        ("Cube", AssetTypeResolver.Mesh, BuiltinAssets.Cube),
        ("Sphere", AssetTypeResolver.Mesh, BuiltinAssets.Sphere),
        ("Plane", AssetTypeResolver.Mesh, BuiltinAssets.Plane),
        ("Default Material", AssetTypeResolver.Material, BuiltinAssets.DefaultMaterial),
        ("Noto Sans JP", AssetTypeResolver.Font, BuiltinAssets.DefaultFont),
        ("Rounded Rect", AssetTypeResolver.Texture2D, BuiltinAssets.RoundedRect),
        ("Default Particle Material", AssetTypeResolver.Material, BuiltinAssets.DefaultParticleMaterial),
        ("Default Particle", AssetTypeResolver.Texture2D, BuiltinAssets.DefaultParticle),
    ];

    private readonly AssetDatabase _database;
    private readonly IAssetFileSystem _fileSystem;
    private readonly string _root;

    public AssetReferenceCatalog(AssetDatabase database, IAssetFileSystem fileSystem, string root = ProjectViewModel.DefaultRoot)
    {
        _database = database;
        _fileSystem = fileSystem;
        _root = root;
    }

    /// <summary>GUID の表（Volume の <c>profile</c> の GUID をパスにするなど）。</summary>
    public AssetDatabase Database => _database;

    /// <summary>
    /// 欄の種類に合うアセットを並べる（内蔵、続いてファイルの名前の順）。<paramref name="searchText"/> の名前の語は、すべてを含むものに当たる
    /// （<c>t:</c> は使わない。種類は欄が決めている）。GUID の表に無いファイルは出さない。
    /// </summary>
    public IReadOnlyList<AssetCandidate> Find(string assetType, string? searchText = null)
    {
        var terms = AssetSearchQuery.Parse(searchText).NameTerms;
        var results = new List<AssetCandidate>();
        foreach (var (name, type, reference) in Builtins)
        {
            if (AssetDragData.IsCompatible(assetType, type) && MatchesName(terms, name)
                && AssetGuid.TryParse(reference.Guid, out var guid))
            {
                results.Add(new AssetCandidate(name, string.Empty, new AssetDragData(guid, reference.FileId, type)));
            }
        }
        foreach (var file in AssetSearch.ListFiles(_fileSystem, _root))
        {
            if (!_database.TryGetGuid(file, out var guid))
            {
                continue;
            }
            var item = new AssetItemViewModel(file, isFolder: false, _ => { });
            if (item.AssetType is { } type && AssetDragData.IsCompatible(assetType, type) && MatchesName(terms, item.Name))
            {
                results.Add(new AssetCandidate(item.Name, file, new AssetDragData(guid, AssetDragData.MainAssetFileId, type)));
            }
            foreach (var sub in _database.GetSubAssets(file))
            {
                if (AssetDragData.IsCompatible(assetType, sub.Type) && MatchesName(terms, sub.Name))
                {
                    results.Add(new AssetCandidate(sub.Name, file, new AssetDragData(guid, sub.FileId, sub.Type)));
                }
            }
        }
        return results;
    }

    /// <summary>
    /// 参照の値の名前。見つかれば名前（サブアセットは表の名前）、参照が <c>null</c>（None）か、GUID が表に無いなど見つからないときは null。
    /// </summary>
    public string? FindName(JsonNode? reference)
    {
        if (reference is not JsonObject json || json["guid"] is not JsonValue guidNode || !guidNode.TryGetValue<string>(out var guidText)
            || json["fileID"] is not JsonValue idNode || !idNode.TryGetValue<long>(out var fileId))
        {
            return null;
        }
        foreach (var (name, _, builtin) in Builtins)
        {
            if (builtin.Guid == guidText && builtin.FileId == fileId)
            {
                return name;
            }
        }
        if (!AssetGuid.TryParse(guidText, out var guid) || !_database.TryGetPath(guid, out var path))
        {
            return null;
        }
        // .mat などは、.meta の mainObjectFileID で参照する（Unity と同じ）。
        if (fileId == AssetDragData.MainAssetFileId || fileId == _database.GetMainObjectFileId(path))
        {
            return Path.GetFileNameWithoutExtension(path);
        }
        // スクリプトのコンポーネントは、型を宣言する .h を、.meta に無い決まった fileID で指す。
        if (fileId == SceneYaml.ScriptFileId && path.EndsWith(".h", StringComparison.OrdinalIgnoreCase))
        {
            return Path.GetFileNameWithoutExtension(path);
        }
        return _database.GetSubAssets(path).FirstOrDefault(sub => sub.FileId == fileId)?.Name;
    }

    /// <summary>
    /// 参照の値が指すアセットのファイルのパス（プロジェクトの根からの相対パス。サブアセットは元のファイル）。
    /// None、組み込みのアセット、GUID が表に無いときは null。
    /// </summary>
    public string? FindPath(JsonNode? reference)
    {
        if (reference is not JsonObject json || json["guid"] is not JsonValue guidNode || !guidNode.TryGetValue<string>(out var guidText)
            || !AssetGuid.TryParse(guidText, out var guid) || !_database.TryGetPath(guid, out var path))
        {
            return null;
        }
        return path;
    }

    /// <summary>
    /// 参照が VRM のマテリアル（サブアセット）を指すときの、VRM のパスとマテリアルの番号（.meta のサブアセットの Material の並び順）。
    /// それ以外は null。
    /// </summary>
    public (string Path, int Index)? FindVrmMaterial(JsonNode? reference)
    {
        if (FindPath(reference) is not { } path || !path.EndsWith(".vrm", StringComparison.OrdinalIgnoreCase)
            || reference is not JsonObject json || json["fileID"] is not JsonValue idNode || !idNode.TryGetValue<long>(out var fileId))
        {
            return null;
        }
        var index = _database.GetSubAssets(path).Where(sub => sub.Type == AssetTypeResolver.Material).ToList().FindIndex(sub => sub.FileId == fileId);
        return index >= 0 ? (path, index) : null;
    }

    private static bool MatchesName(IReadOnlyList<string> terms, string name)
    {
        return terms.All(term => name.Contains(term, StringComparison.OrdinalIgnoreCase));
    }
}
