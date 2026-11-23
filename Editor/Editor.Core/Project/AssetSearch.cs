using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Project;

/// <summary>
/// アセットの検索（FR-PRJ-07）。エディタのデータだけで作る（ランタイムに問い合わせない。D-SCOPE-12）。
/// 名前の語はすべてを含む（and）、<c>t:</c> はどれかに当たる（or）、名前の語と <c>t:</c> は and。名前は大文字小文字を区別しない。
/// </summary>
public static class AssetSearch
{
    /// <summary>フォルダの下のファイルを、フォルダをまたいで全部並べる（<c>.meta</c> は <see cref="IAssetFileSystem"/> が外す）。</summary>
    public static IReadOnlyList<string> ListFiles(IAssetFileSystem fileSystem, string root)
    {
        ArgumentNullException.ThrowIfNull(fileSystem);
        var files = new List<string>();
        var pending = new Stack<string>();
        pending.Push(root);
        while (pending.Count > 0)
        {
            var folder = pending.Pop();
            files.AddRange(fileSystem.GetFiles(folder));
            foreach (var child in fileSystem.GetSubfolders(folder))
            {
                pending.Push(child);
            }
        }
        files.Sort(StringComparer.OrdinalIgnoreCase);
        return files;
    }

    public static IReadOnlyList<AssetItemViewModel> Find(
        AssetSearchQuery query, IAssetFileSystem fileSystem, AssetDatabase? database, string root, Action<AssetItemViewModel> open)
    {
        return Find(query, ListFiles(fileSystem, root), database, open);
    }

    /// <param name="files">調べるファイル（<see cref="ListFiles"/> の結果。覚えておいて使い回せる）。</param>
    /// <param name="database"><c>t:Mesh</c> のサブアセットの表を読む窓口。無いときは、サブアセットは出さない。</param>
    /// <param name="open">結果の行のダブルクリックの動作。</param>
    public static IReadOnlyList<AssetItemViewModel> Find(
        AssetSearchQuery query, IReadOnlyList<string> files, AssetDatabase? database, Action<AssetItemViewModel> open)
    {
        ArgumentNullException.ThrowIfNull(query);
        ArgumentNullException.ThrowIfNull(files);
        var results = new List<AssetItemViewModel>();
        if (query.IsEmpty)
        {
            return results;
        }
        // 種類を絞っていないときは、サブアセットは出さない（ファイルの名前の検索に、モデルの中の名前を混ぜない）。
        var wantsSubAssets = query.Types.Contains(AssetTypeResolver.Mesh, StringComparer.Ordinal);
        foreach (var file in files)
        {
            var item = new AssetItemViewModel(file, isFolder: false, open);
            if (MatchesName(query, item.Name) && MatchesType(query, item.AssetType))
            {
                results.Add(item);
            }
            if (wantsSubAssets && database is not null)
            {
                AddSubAssets(results, query, file, database, open);
            }
        }
        return results;
    }

    private static void AddSubAssets(List<AssetItemViewModel> results, AssetSearchQuery query, string file, AssetDatabase database, Action<AssetItemViewModel> open)
    {
        foreach (var sub in database.GetSubAssets(file))
        {
            if (sub.Type == AssetTypeResolver.Mesh && MatchesName(query, sub.Name))
            {
                results.Add(new AssetItemViewModel(new SubAssetReference(file, sub.FileId), sub.Name, sub.Type, open));
            }
        }
    }

    private static bool MatchesName(AssetSearchQuery query, string name)
    {
        return query.NameTerms.All(term => name.Contains(term, StringComparison.OrdinalIgnoreCase));
    }

    private static bool MatchesType(AssetSearchQuery query, string? type)
    {
        return query.Types.Count == 0 || (type is not null && query.Types.Contains(type, StringComparer.Ordinal));
    }
}
