namespace SDEngine.Editor.Core.Project;

/// <summary>
/// Project の検索文字を分けたもの。空白で区切り、<c>t:</c> で始まる語は種類（<see cref="Types"/>）、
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
            if (TypeOf(word) is not { } type)
            {
                names.Add(word);
            }
            else if (type.Length > 0)   // 「t:」だけは、まだ種類を打っている途中なので何も足さない
            {
                types.Add(type);
            }
        }
        return new AssetSearchQuery(names, types);
    }

    /// <summary>
    /// 種類の語を足した（もうあれば、すべて外した）検索の文字。<paramref name="type"/> は <see cref="AssetTypeResolver.KnownTypes"/> の名前。
    /// ほかの語、空白、順番は変えない。足してから外すと、元の文字に戻る。
    /// </summary>
    public static string Toggle(string text, string type)
    {
        var result = text;
        var found = false;
        // 後ろから外すので、まだ見ていない前の部分の位置は、text と result で同じ。
        for (var end = text.Length; end > 0;)
        {
            if (char.IsWhiteSpace(text[end - 1]))
            {
                end--;
                continue;
            }
            var start = end;
            while (start > 0 && !char.IsWhiteSpace(text[start - 1]))
            {
                start--;
            }
            if (TypeOf(text[start..end]) == type)
            {
                found = true;
                // 区切りの空白も 1 文字だけ消す。ふつうは語の前、先頭の語では語の後ろ。
                result = start > 0
                    ? result.Remove(start - 1, end - start + 1)
                    : result.Remove(0, Math.Min(end + 1, result.Length));
            }
            end = start;
        }
        if (found)
        {
            return result;
        }
        // 終わりがすでに空白でも 1 つ足す。外すときに 1 つ消すので、元の文字に戻る。
        return text.Length == 0 ? TypePrefix + type : $"{text} {TypePrefix}{type}";
    }

    /// <summary>語が指す種類の名前。名前の語なら null、「t:」だけなら空。</summary>
    private static string? TypeOf(string word) =>
        word.StartsWith(TypePrefix, StringComparison.OrdinalIgnoreCase) ? Canonical(word[TypePrefix.Length..]) : null;

    private static string Canonical(string type)
    {
        if (TypeAliases.TryGetValue(type, out var alias))
        {
            return alias;
        }
        return AssetTypeResolver.KnownTypes.FirstOrDefault(known => known.Equals(type, StringComparison.OrdinalIgnoreCase)) ?? type;
    }
}
