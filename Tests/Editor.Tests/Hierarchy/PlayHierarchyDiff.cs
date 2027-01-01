using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Tests;

/// <summary>
/// 2 つの木の差分を、ランタイムと同じ決まりで <c>PlayHierarchy</c> にする、テスト用の補助。
/// 見出しは 1 つ（番号 0）で、分割はしない。兄弟の順は、最長の増加部分列に入らないものだけを送る。
/// </summary>
internal static class PlayHierarchyDiff
{
    public static readonly PlaySceneItem Scene = new() { Handle = 0, Name = "A", IsActive = true };

    /// <summary>木の写し。差分の「前」に使う。</summary>
    public static SceneDocument Clone(SceneDocument source)
    {
        var copy = new SceneDocument();
        copy.ReplaceAll(source.Entities().Select(entity =>
            new EntityData(entity.Id, entity.Parent, entity.Components.Select(component => component.Clone()))));
        return copy;
    }

    /// <summary>全部を送り直すメッセージ。</summary>
    public static PlayHierarchy Full(SceneDocument tree)
    {
        return new PlayHierarchy { Reset = true, Scenes = [Scene], Entities = [.. tree.Entities().Select(entity => ItemOf(tree, entity))] };
    }

    public static PlayHierarchy Between(SceneDocument before, SceneDocument after)
    {
        var removed = before.Entities()
            .Where(entity => !after.Contains(entity.Id) && (entity.Parent is not { } parent || after.Contains(parent)))
            .Select(entity => entity.Id.ToString())
            .ToList();

        var sent = new HashSet<EntityId>();
        var siblingsByParent = new Dictionary<EntityId, List<EntityData>>();
        var rootSiblings = new List<EntityData>();
        foreach (var entity in after.Entities())
        {
            if (before.Find(entity.Id) is not { } old || old.Parent != entity.Parent || Describe(old) != Describe(entity))
            {
                sent.Add(entity.Id);
                continue;
            }
            if (entity.Parent is { } parent)
            {
                if (!siblingsByParent.TryGetValue(parent, out var list))
                {
                    siblingsByParent[parent] = list = [];
                }
                list.Add(entity);
            }
            else
            {
                rootSiblings.Add(entity);
            }
        }
        foreach (var siblings in siblingsByParent.Values.Append(rootSiblings))
        {
            var oldIndices = siblings.Select(entity => IndexOf(before, entity.Id)).ToList();
            var kept = LongestIncreasing(oldIndices);
            for (var i = 0; i < siblings.Count; i++)
            {
                if (!kept[i])
                {
                    sent.Add(siblings[i].Id);
                }
            }
        }
        return new PlayHierarchy
        {
            Scenes = [Scene],
            Removed = removed,
            Entities = [.. after.Entities().Where(entity => sent.Contains(entity.Id)).Select(entity => ItemOf(after, entity))],
        };
    }

    public static PlayEntityItem ItemOf(SceneDocument tree, EntityData entity)
    {
        var info = new EntityInfoView(entity.FindComponent(EntityInfoView.TypeName)!);
        return new PlayEntityItem
        {
            Id = entity.Id.ToString(),
            Parent = entity.Parent?.ToString() ?? "",
            Index = IndexOf(tree, entity.Id),
            Scene = 0,
            Name = info.Name,
            IsActive = info.IsActive,
            Components = [.. entity.Components.Select(component => component.TypeName).Where(type => type != EntityInfoView.TypeName)],
        };
    }

    private static string Describe(EntityData entity)
    {
        var info = new EntityInfoView(entity.FindComponent(EntityInfoView.TypeName)!);
        return $"{info.Name}|{info.IsActive}|{string.Join(",", entity.Components.Select(component => component.TypeName))}";
    }

    private static int IndexOf(SceneDocument tree, EntityId id)
    {
        var siblings = tree.Find(id)!.Parent is { } parent ? tree.Find(parent)!.Children : tree.Roots;
        for (var i = 0; i < siblings.Count; i++)
        {
            if (siblings[i] == id)
            {
                return i;
            }
        }
        throw new InvalidOperationException("兄弟の中に無い");
    }

    private static bool[] LongestIncreasing(List<int> values)
    {
        var tails = new List<int>();
        var previous = new int[values.Count];
        for (var i = 0; i < values.Count; i++)
        {
            var low = 0;
            var high = tails.Count;
            while (low < high)
            {
                var middle = (low + high) / 2;
                if (values[tails[middle]] < values[i])
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            previous[i] = low == 0 ? -1 : tails[low - 1];
            if (low == tails.Count)
            {
                tails.Add(i);
            }
            else
            {
                tails[low] = i;
            }
        }
        var kept = new bool[values.Count];
        for (var i = tails.Count == 0 ? -1 : tails[^1]; i >= 0; i = previous[i])
        {
            kept[i] = true;
        }
        return kept;
    }
}
