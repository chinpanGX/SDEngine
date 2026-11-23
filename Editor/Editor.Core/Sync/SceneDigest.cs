using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Sync;

/// <summary>エンティティ数と、エンティティのハッシュの合計（C++ の SDEngine::Scene::SceneDigest と同じ）。</summary>
public readonly record struct SceneDigestValue(uint EntityCount, ulong Value)
{
    /// <summary>メッセージの <c>int64</c> に載せる値（uint64 のビット列。仮 ID D-ENG-70）。</summary>
    public long ValueAsInt64 => unchecked((long)Value);
}

/// <summary>参照しているドキュメント（VolumeProfile、Material）の digest を返す口。持っていないものは null。</summary>
public interface IDocumentDigestSource
{
    /// <summary>この種類のドキュメントを digest に入れるか。入れない種類の参照は、GUID だけを digest に入れる。</summary>
    bool HasKind(string kind);

    /// <summary><see cref="DigestBytes.HashDocument"/> で作った値。</summary>
    ulong? GetDigest(string kind, string guid);
}

/// <summary>
/// エンティティごとのハッシュの控え（N-21-03。C++ の SceneDigestCache と同じ考え方）。
/// 同じ <see cref="SceneDocument"/> に対して使い回すと、コンポーネントの世代番号（<see cref="ComponentData.Revision"/>）、
/// 親、兄弟の位置が変わったエンティティだけ計算し直し、合計から古い値を引いて新しい値を足す。
/// 別のシーンや型情報、ドキュメントの有無が変わると、控えを捨てて作り直す。
/// 変更の検出は <see cref="EntityEntry.HasChanged"/> だけにある。検出の仕方を変えるときはここを直す。
/// </summary>
public sealed class SceneDigestCache
{
    private readonly Dictionary<EntityId, EntityEntry> _entries = [];
    private object? _scene;
    private object? _schema;
    private bool _withDocuments;
    private ulong _sum;
    private long _pass;

    /// <summary>直近の計算で、計算し直したエンティティの数（測定とテスト用）。</summary>
    public int RecomputedCount { get; private set; }

    /// <summary>控えを捨てる。次の計算は全エンティティを計算し直す。</summary>
    public void Clear()
    {
        _entries.Clear();
        _scene = null;
        _schema = null;
        _sum = 0;
        RecomputedCount = 0;
    }

    internal ulong Sum => _sum;

    internal IEnumerable<EntityEntry> Entries => _entries.Values;

    internal void Begin(SceneDocument scene, SchemaDocument schema, bool withDocuments)
    {
        if (!ReferenceEquals(_scene, scene) || !ReferenceEquals(_schema, schema) || _withDocuments != withDocuments)
        {
            Clear();
            _scene = scene;
            _schema = schema;
            _withDocuments = withDocuments;
        }
        _pass++;
        RecomputedCount = 0;
    }

    /// <summary>この計算での、エンティティの値。変わっていれば <paramref name="compute"/> で計算し直す。</summary>
    internal void Visit(
        EntityData entity, EntityId? parent, uint siblingIndex,
        Func<List<(string Kind, string Guid)>, ulong> compute)
    {
        var isNew = !_entries.TryGetValue(entity.Id, out var entry);
        if (isNew || entry!.HasChanged(entity, parent, siblingIndex))
        {
            entry ??= new EntityEntry();
            _sum -= entry.Mixed;
            entry.References.Clear();
            entry.Mixed = Hash64.Mix64(compute(entry.References));
            entry.Remember(entity, parent, siblingIndex);
            _sum += entry.Mixed;
            _entries[entity.Id] = entry;
            RecomputedCount++;
        }
        entry!.Pass = _pass;
    }

    /// <summary>消えたエンティティの値を、合計から引く。</summary>
    internal void Sweep()
    {
        List<EntityId>? gone = null;
        foreach (var (id, entry) in _entries)
        {
            if (entry.Pass != _pass)
            {
                (gone ??= []).Add(id);
                _sum -= entry.Mixed;
            }
        }
        if (gone is not null)
        {
            foreach (var id in gone)
            {
                _entries.Remove(id);
            }
        }
    }

    internal sealed class EntityEntry
    {
        private ComponentData[] _components = [];
        private long[] _revisions = [];
        private EntityId? _parent;
        private uint _siblingIndex;

        /// <summary>mix64 を掛けたあとの、合計に足した値。</summary>
        public ulong Mixed { get; set; }

        /// <summary>参照の候補（登録された種類かどうかは、集めるときに見る）。</summary>
        public List<(string Kind, string Guid)> References { get; } = [];

        /// <summary>最後に見た計算の番号。これが古いままのエンティティは、消えている。</summary>
        public long Pass { get; set; }

        public bool HasChanged(EntityData entity, EntityId? parent, uint siblingIndex)
        {
            if (_parent != parent || _siblingIndex != siblingIndex || _components.Length != entity.Components.Count)
            {
                return true;
            }
            for (var index = 0; index < _components.Length; index++)
            {
                var component = entity.Components[index];
                if (!ReferenceEquals(_components[index], component) || _revisions[index] != component.Revision)
                {
                    return true;
                }
            }
            return false;
        }

        public void Remember(EntityData entity, EntityId? parent, uint siblingIndex)
        {
            _parent = parent;
            _siblingIndex = siblingIndex;
            _components = [.. entity.Components];
            _revisions = [.. entity.Components.Select(component => component.Revision)];
        }
    }
}

/// <summary>
/// エディタとランタイムのワールドが同じかを確かめる値（21_通信と同期 3.4 節の digest、N-21-03）。
/// C++ の ComputeSceneDigest（Scene/SceneDigest.h）と同じ手順で、共有のテスト用データで一致を確かめる（X-17）。
/// エンティティごとに hash64(自分の GUID、親の GUID（無ければ 16B のゼロ）、兄弟の位置 u32、型名の順（序数）の各コンポーネント
/// （型名 + 0x00 + 型情報の順の各フィールドの bytes(値)））を求め、mix64 を掛けて 64 bit の wrapping 加算で合計する。
/// EntityInfo と Transform は、持っていなければ既定値。型情報に無い型と、型情報に無い値は含めない。
/// </summary>
public static class SceneDigest
{
    private const string EntityInfoType = "EntityInfo";
    private const string TransformType = "Transform";
    private const byte BadFieldMark = 0xFF;

    /// <summary>string のフィールドが、GUID でドキュメントを指すもの（C++ の DocumentDigestRegistry の既定と同じ）。</summary>
    private static readonly (string Component, string Field, string Kind)[] DocumentFields =
        [("Volume", "profile", "VolumeProfile")];

    /// <param name="docs">null のときは、ドキュメントを含めない。</param>
    /// <param name="referencedDocuments">あれば、ドキュメントとして数えた参照（種類と GUID）を入れる（全体送りで SyncDoc を送るため）。</param>
    /// <param name="cache">あれば、変わったエンティティだけ計算し直す（結果は無いときと同じ）。</param>
    public static SceneDigestValue Compute(
        SceneDocument scene, SchemaDocument schema, IDocumentDigestSource? docs = null,
        ICollection<(string Kind, string Guid)>? referencedDocuments = null, SceneDigestCache? cache = null)
    {
        var bytes = new DigestBytes();
        var state = cache ?? new SceneDigestCache();
        state.Begin(scene, schema, docs is not null);
        var count = 0u;

        var pending = new Stack<(EntityId Id, EntityId? Parent, uint Index)>();
        for (var index = scene.Roots.Count - 1; index >= 0; index--)
        {
            pending.Push((scene.Roots[index], null, (uint)index));
        }
        while (pending.Count > 0)
        {
            var (id, parent, siblingIndex) = pending.Pop();
            var entity = scene.Find(id)!;
            state.Visit(entity, parent, siblingIndex,
                found => HashEntity(bytes, schema, docs, entity, parent, siblingIndex, found));
            count++;
            for (var index = entity.Children.Count - 1; index >= 0; index--)
            {
                pending.Push((entity.Children[index], id, (uint)index));
            }
        }

        state.Sweep();
        var sum = state.Sum;
        if (docs is not null)
        {
            var references = new SortedSet<(string Kind, string Guid)>();
            foreach (var entry in state.Entries)
            {
                foreach (var reference in entry.References)
                {
                    if (docs.HasKind(reference.Kind))
                    {
                        references.Add(reference);
                    }
                }
            }
            foreach (var (kind, guid) in references)
            {
                referencedDocuments?.Add((kind, guid));
                if (docs.GetDigest(kind, guid) is { } digest)
                {
                    unchecked
                    {
                        sum += Hash64.Mix64(digest);
                    }
                }
            }
        }
        return new SceneDigestValue(count, sum);
    }

    private static ulong HashEntity(
        DigestBytes bytes, SchemaDocument schema, IDocumentDigestSource? docs, EntityData entity, EntityId? parent,
        uint siblingIndex, List<(string Kind, string Guid)> references)
    {
        bytes.Clear();
        bytes.AppendGuid(entity.Id);
        if (parent is { } parentId)
        {
            bytes.AppendGuid(parentId);
        }
        else
        {
            bytes.AppendZeroGuid();
        }
        bytes.AppendU32(siblingIndex);

        var components = new List<ComponentData>();
        foreach (var component in entity.Components)
        {
            if (schema.FindComponent(component.TypeName) is not null)
            {
                components.Add(component);
            }
        }
        foreach (var required in (ReadOnlySpan<string>)[EntityInfoType, TransformType])
        {
            if (components.TrueForAll(component => component.TypeName != required))
            {
                components.Add(ComponentData.CreateDefault(schema, required));
            }
        }
        components.Sort((left, right) => string.CompareOrdinal(left.TypeName, right.TypeName));

        foreach (var component in components)
        {
            var componentSchema = schema.FindComponent(component.TypeName)!;
            bytes.AppendRaw(component.TypeName);
            bytes.AppendU8(0);
            foreach (var field in componentSchema.Fields)
            {
                var value = component.Get(field.Name);
                if (!component.Values.ContainsKey(field.Name) || !bytes.AppendField(schema, field, value))
                {
                    bytes.AppendU8(BadFieldMark);
                    continue;
                }
                if (docs is not null)
                {
                    CollectDocumentReference(componentSchema, field, value, references);
                }
            }
        }
        return bytes.Hash();
    }

    private static void CollectDocumentReference(
        ComponentSchema component, FieldSchema field, JsonNode? value,
        List<(string Kind, string Guid)> references)
    {
        foreach (var (componentName, fieldName, kind) in DocumentFields)
        {
            if (component.TypeName == componentName && field.Name == fieldName
                && value is JsonValue text && text.TryGetValue<string>(out var guid))
            {
                references.Add((kind, guid));
            }
        }
        if (field is { FieldType: "ref", Reference: { Kind: ReferenceKind.Asset } reference }
            && value is JsonObject asset
            && asset["guid"] is JsonValue guidNode && guidNode.TryGetValue<string>(out var assetGuid))
        {
            references.Add((reference.AssetType, assetGuid));
        }
    }
}
