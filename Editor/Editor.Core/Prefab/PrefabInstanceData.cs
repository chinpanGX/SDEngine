using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>上書きの <c>objectReference</c>。<see cref="Guid"/> が null なら、同じファイルの中（または参照なし）。</summary>
public readonly record struct PrefabObjectReference(long FileId, string? Guid = null, int Type = 0);

/// <summary>値の上書き 1 つ。ファイルの <c>m_Modifications</c> の要素と同じ形。</summary>
/// <param name="Target">元の Prefab の中の fileID（GameObject か、コンポーネント）。</param>
/// <param name="PropertyPath">YAML の項目の名前の道筋（<c>m_Name</c>、<c>m_LocalPosition.x</c>）。</param>
/// <param name="Value">ファイルに書く文字のままの値。参照の上書きでは空。</param>
public sealed record PropertyModification(
    long Target, string PropertyPath, string Value, PrefabObjectReference ObjectReference = default);

/// <summary>インスタンスに足したコンポーネント。中身は、足した先のエンティティが持つ。</summary>
/// <param name="Target">足した先の、元の Prefab の中の GameObject の fileID。</param>
public sealed record AddedComponent(long Target, string TypeName);

/// <summary>
/// シーンの中の Prefab のインスタンス 1 つ（クラス ID 1001 のドキュメント）。同じインスタンスのエンティティは、同じ物を指す。
/// 親（<c>m_TransformParent</c>）と下に足したエンティティ（<c>m_AddedGameObjects</c>）は持たない。
/// 書くときに、エンティティの親子から求める（親子を変えたときに、ここが古くならないため）。
/// </summary>
public sealed class PrefabInstanceData
{
    /// <param name="fileId">PrefabInstance のドキュメントの fileID。展開したエンティティの ID の種になる。</param>
    /// <param name="sourcePrefab">元の Prefab の GUID（32 桁）。</param>
    public PrefabInstanceData(long fileId, string sourcePrefab)
    {
        FileId = fileId;
        SourcePrefab = sourcePrefab;
    }

    public long FileId { get; }

    public string SourcePrefab { get; }

    public List<PropertyModification> Modifications { get; } = [];

    /// <summary>消したコンポーネントの、元の Prefab の中の fileID。</summary>
    public List<long> RemovedComponents { get; } = [];

    /// <summary>消したエンティティの、元の Prefab の中の GameObject の fileID。子孫も出さない。</summary>
    public List<long> RemovedGameObjects { get; } = [];

    public List<AddedComponent> AddedComponents { get; } = [];

    /// <summary>
    /// 展開に使った型情報。編集を上書きの文字にするのに使う（<see cref="PrefabOverrides.Record"/>）。展開するまでは null。
    /// </summary>
    internal SchemaDocument? Schema { get; set; }

    /// <summary>上書きの写し。元をあとで変えても、写しは変わらない。</summary>
    internal PrefabInstanceData Clone()
    {
        var copy = new PrefabInstanceData(FileId, SourcePrefab) { Schema = Schema };
        copy.Modifications.AddRange(Modifications);
        copy.RemovedComponents.AddRange(RemovedComponents);
        copy.RemovedGameObjects.AddRange(RemovedGameObjects);
        copy.AddedComponents.AddRange(AddedComponents);
        return copy;
    }
}

/// <summary>インスタンスの中のエンティティが持つ、インスタンスと、元の Prefab の中のエンティティの組。</summary>
/// <param name="Source">元の Prefab の中のエンティティの ID。</param>
public sealed record PrefabLink(PrefabInstanceData Instance, EntityId Source)
{
    /// <summary>元の Prefab の中の GameObject の fileID。</summary>
    public long SourceFileId => Source.LowBits();
}
