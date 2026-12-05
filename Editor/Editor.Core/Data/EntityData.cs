using SDEngine.Editor.Core.Prefab;

namespace SDEngine.Editor.Core.Data;

/// <summary>
/// エンティティ（ID、親、兄弟の順、コンポーネントの並び）。編集用の正のデータ。
/// 親子とコンポーネントの変更は SceneDocument の API だけで行う（変更の通知を出すため）。
/// </summary>
public sealed class EntityData
{
    private readonly List<EntityId> _children = [];
    private readonly List<ComponentData> _components;

    /// <param name="parent">ReplaceAll で渡すときの親。SceneDocument が親子をつなぎ直す。</param>
    public EntityData(EntityId id, EntityId? parent, IEnumerable<ComponentData> components)
    {
        Id = id;
        Parent = parent;
        _components = [.. components];
    }

    public EntityId Id { get; }

    public EntityId? Parent { get; internal set; }

    /// <summary>Prefab のインスタンスの中のエンティティなら、そのインスタンスと、元の Prefab の中のエンティティ。普通のエンティティは null。</summary>
    public PrefabLink? PrefabLink { get; internal set; }

    public IReadOnlyList<EntityId> Children => _children;

    public IReadOnlyList<ComponentData> Components => _components;

    public ComponentData? FindComponent(string typeName)
    {
        return _components.Find(component => component.TypeName == typeName);
    }

    /// <summary>コンポーネントの並びの中の位置。持っていなければ -1。</summary>
    public int ComponentIndexOf(string typeName)
    {
        return _components.FindIndex(component => component.TypeName == typeName);
    }

    internal List<EntityId> ChildList => _children;

    internal List<ComponentData> ComponentList => _components;
}
