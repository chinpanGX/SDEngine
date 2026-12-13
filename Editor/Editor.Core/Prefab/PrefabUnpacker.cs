using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>
/// インスタンスを普通のエンティティに戻す（Unpack）。元の Prefab とのつながりだけを外し、エンティティの ID、コンポーネント、値は変えない
/// （展開した値と上書きの値が、そのままエンティティに残る）。1 回の呼び出しが 1 つの Undo の操作で、Undo は同じインスタンス（上書きの記録ごと）に戻す。
/// </summary>
public sealed class PrefabUnpacker(SceneDocument document, UndoStack undo)
{
    /// <summary>エンティティが属するインスタンスだけを外す。その下にある別のインスタンス（入れ子の Prefab）は残す。インスタンスでなければ false。</summary>
    public bool Unpack(EntityData entity)
    {
        ArgumentNullException.ThrowIfNull(entity);
        return Unpack([entity.Id]);
    }

    /// <summary>複数のエンティティの <see cref="Unpack(EntityData)"/> を、1 つの Undo の操作で行う。</summary>
    public bool Unpack(IReadOnlyList<EntityId> entities)
    {
        return Run("Unpack Prefab", entities, completely: false);
    }

    /// <summary>エンティティが属するインスタンスと、その下にあるインスタンスをすべて外す。インスタンスでなければ false。</summary>
    public bool UnpackCompletely(EntityData entity)
    {
        ArgumentNullException.ThrowIfNull(entity);
        return UnpackCompletely([entity.Id]);
    }

    /// <summary>複数のエンティティの <see cref="UnpackCompletely(EntityData)"/> を、1 つの Undo の操作で行う。</summary>
    public bool UnpackCompletely(IReadOnlyList<EntityId> entities)
    {
        return Run("Unpack Prefab Completely", entities, completely: true);
    }

    private bool Run(string name, IReadOnlyList<EntityId> entities, bool completely)
    {
        ArgumentNullException.ThrowIfNull(entities);
        var links = new Dictionary<EntityId, PrefabLink>();
        foreach (var id in entities)
        {
            if (document.Find(id) is not { PrefabLink: { } link } entity)
            {
                continue;
            }
            // 中のエンティティを選んでいても、インスタンスの全体を外す。根（親が同じインスタンスでない所）まで上がって、そこから集める。
            var root = entity;
            while (root.Parent is { } parent && document.Find(parent) is { } above && ReferenceEquals(above.PrefabLink?.Instance, link.Instance))
            {
                root = above;
            }
            Collect(root, link.Instance, completely, links);
        }
        if (links.Count == 0)
        {
            return false;
        }
        undo.Execute(new UnlinkCommand(document, name, links));
        return true;
    }

    private void Collect(EntityData entity, PrefabInstanceData instance, bool completely, Dictionary<EntityId, PrefabLink> links)
    {
        if (entity.PrefabLink is { } link && (completely || ReferenceEquals(link.Instance, instance)))
        {
            links[entity.Id] = link;
        }
        foreach (var child in entity.Children)
        {
            if (document.Find(child) is { } found)
            {
                Collect(found, instance, completely, links);
            }
        }
    }

    [EditorCommand("Prefab.Unlink")]
    private sealed class UnlinkCommand(SceneDocument document, string name, Dictionary<EntityId, PrefabLink> links) : IUndoableCommand
    {
        public string Name => name;

        public void Do()
        {
            Set(linked: false);
        }

        public void Undo()
        {
            Set(linked: true);
        }

        private void Set(bool linked)
        {
            using var group = document.BeginChangeGroup();
            foreach (var (id, link) in links)
            {
                document.SetPrefabLink(id, linked ? link : null);
            }
        }
    }
}
