using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Undo;

/// <summary>複製と削除が、選んだエンティティを整える（重なりを除き、Hierarchy の上からの並び順にする）。</summary>
internal static class HierarchyOrder
{
    /// <summary>
    /// 存在しない ID と重なりを捨て、別の選んだものの子孫は、親と一緒に扱うので除いて、シーンの並び（親が先、兄弟は並びの順）にしたもの。
    /// </summary>
    public static List<EntityId> TopLevel(SceneDocument document, IReadOnlyList<EntityId> ids)
    {
        var existing = ids.Where(document.Contains).ToHashSet();
        if (existing.Count == 0)
        {
            return [];
        }
        var result = new List<EntityId>();
        foreach (var entity in document.Entities())
        {
            if (existing.Contains(entity.Id) && !HasAncestorIn(document, entity, existing))
            {
                result.Add(entity.Id);
            }
        }
        return result;
    }

    private static bool HasAncestorIn(SceneDocument document, EntityData entity, HashSet<EntityId> set)
    {
        for (var ancestor = entity.Parent; ancestor is { } current; ancestor = document.Find(current)!.Parent)
        {
            if (set.Contains(current))
            {
                return true;
            }
        }
        return false;
    }
}
