using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// Hierarchy の検索ボックスの文字（FR-HIE-06。D-SCOPE-12）。空白で語に分け、名前の語と種類の語（<c>t:</c> で始まる語）にする。
/// <see cref="Matches"/> は、すべての語を満たすときに真（名前の語は名前に含む。種類の語は、その型の名前のコンポーネントを持つ。
/// どちらも大文字と小文字を区別しない。種類は完全一致で、前方一致にはしない）。
/// エディタのデータだけで判定する（ランタイムが止まっていても使える）。
/// </summary>
public readonly struct HierarchySearchQuery
{
    private const string TypePrefix = "t:";

    private readonly string[] _nameTerms;
    private readonly string[] _typeTerms;

    public HierarchySearchQuery(string text)
    {
        Text = text ?? "";
        var names = new List<string>();
        var types = new List<string>();
        foreach (var term in Text.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries))
        {
            if (term.StartsWith(TypePrefix, StringComparison.OrdinalIgnoreCase))
            {
                types.Add(term[TypePrefix.Length..]);
            }
            else
            {
                names.Add(term);
            }
        }
        _nameTerms = [.. names];
        _typeTerms = [.. types];
    }

    /// <summary>検索ボックスの文字そのまま。</summary>
    public string Text { get; }

    /// <summary>語が 1 つも無い（空か空白だけ）。検索をしていない（ツリーを出す）。</summary>
    public bool IsEmpty => (_nameTerms?.Length ?? 0) + (_typeTerms?.Length ?? 0) == 0;

    /// <summary>エンティティが、すべての語を満たすか。種類の語が <c>t:</c> だけ（型の名前が空）のときは、その語では絞らない。</summary>
    public bool Matches(EntityData entity)
    {
        ArgumentNullException.ThrowIfNull(entity);
        if (IsEmpty)
        {
            return true;
        }

        if (_nameTerms.Length > 0)
        {
            var name = entity.FindComponent(EntityInfoView.TypeName) is { } info ? new EntityInfoView(info).Name : string.Empty;
            foreach (var term in _nameTerms)
            {
                if (!name.Contains(term, StringComparison.OrdinalIgnoreCase))
                {
                    return false;
                }
            }
        }

        foreach (var term in _typeTerms)
        {
            if (term.Length > 0 && !HasComponent(entity, term))
            {
                return false;
            }
        }
        return true;
    }

    private static bool HasComponent(EntityData entity, string typeName)
    {
        foreach (var component in entity.Components)
        {
            if (string.Equals(component.TypeName, typeName, StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
        }
        return false;
    }
}
