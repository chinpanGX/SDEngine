using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>
/// Prefab の中身。根のエンティティ 1 つと、その子孫。エンティティとコンポーネントは渡された物の写しで、
/// 元（シーンのエンティティなど）をあとで変えても、Prefab は変わらない。
/// 中に置いたほかの Prefab のインスタンス（入れ子）のエンティティは、インスタンスとの結び付きと上書きごと写す。
/// GUID は持たない（<c>.meta</c> にあり、アセットのデータベースが引く）。
/// </summary>
public sealed class PrefabAsset
{
    /// <param name="entities">根は <see cref="EntityData.Parent"/> が null のもの。並びが兄弟の順になる。</param>
    /// <exception cref="ArgumentException">根が 1 つでない、ID の重複、無い親、親子の輪。</exception>
    public PrefabAsset(IEnumerable<EntityData> entities)
    {
        // 同じインスタンスのエンティティは、同じ写しを指す（上書きの入れ物は、インスタンスごとに 1 つ）。
        var instances = new Dictionary<PrefabInstanceData, PrefabInstanceData>();
        Document.ReplaceAll(entities.Select(entity =>
        {
            var copy = new EntityData(entity.Id, entity.Parent, entity.Components.Select(component => component.Clone()));
            if (entity.PrefabLink is { } link)
            {
                if (!instances.TryGetValue(link.Instance, out var instance))
                {
                    instances.Add(link.Instance, instance = link.Instance.Clone());
                }
                copy.PrefabLink = link with { Instance = instance };
            }
            return copy;
        }));
        if (Document.Roots.Count != 1)
        {
            throw new ArgumentException($"Prefab の根のエンティティは 1 つ。{Document.Roots.Count} つある", nameof(entities));
        }
        Entities = [.. Document.Entities()];
    }

    /// <summary>根から深さ優先（親が先、兄弟は並びの順）。先頭が根。</summary>
    public IReadOnlyList<EntityData> Entities { get; }

    public EntityData Root => Entities[0];

    /// <summary>同じエンティティを持つシーンの形。シーンの書き方に、そのまま渡すために持つ。</summary>
    internal SceneDocument Document { get; } = new();
}
