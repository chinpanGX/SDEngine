namespace SDEngine.Editor.Core.Project;

/// <summary>
/// Project の検索文字を分けたもの（FR-PRJ-07）。空白で区切り、<c>t:</c> で始まる語は種類（<see cref="Types"/>）、
/// ほかは名前の語（<see cref="NameTerms"/>）にする。
/// </summary>
public sealed class AssetSearchQuery
{
    public const string TypePrefix = "t:";

    /// <summary>Unity と同じく <c>t:Texture</c> でも Texture2D に当てるための別名の表。足すだけで増やせる。</summary>
    private static readonly Dictionary<string, string> TypeAliases = new(StringComparer.OrdinalIgnoreCase)
    {
        ["Texture"] = AssetTypeResolver.Texture2D,
    };

    private AssetSearchQuery(IReadOnlyList<string> nameTerms, IReadOnlyList<string> types)
    {
        NameTerms = nameTerms;
        Types = types;
    }

    /// <summary>名前に含む語（すべてを含むものに当たる。大文字小文字は区別しない）。入力のまま持つ。</summary>
    public IReadOnlyList<string> NameTerms { get; }

    /// <summary>種類の名前（どれかに当たる）。既知の種類は正しい綴り、知らない種類名は入力のまま（何にも当たらない）。</summary>
    public IReadOnlyList<string> Types { get; }

    /// <summary>名前の語も種類も無い（絞り込まない）か。</summary>
    public bool IsEmpty => NameTerms.Count == 0 && Types.Count == 0;

    public static AssetSearchQuery Parse(string? text)
    {
        var names = new List<string>();
        var types = new List<string>();
        foreach (var word in (text ?? string.Empty).Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries))
        {
            if (word.StartsWith(TypePrefix, StringComparison.OrdinalIgnoreCase))
            {
                var type = word[TypePrefix.Length..];
                if (type.Length > 0)   // 「t:」だけは、まだ種類を打っている途中なので何も足さない
                {
                    types.Add(Canonical(type));
                }
            }
            else
            {
                names.Add(word);
            }
        }
        return new AssetSearchQuery(names, types);
    }

    private static string Canonical(string type)
    {
        if (TypeAliases.TryGetValue(type, out var alias))
        {
            return alias;
        }
        return AssetTypeResolver.KnownTypes.FirstOrDefault(known => known.Equals(type, StringComparison.OrdinalIgnoreCase)) ?? type;
    }
}
