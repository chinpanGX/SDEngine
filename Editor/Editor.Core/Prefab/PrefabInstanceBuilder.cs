using VYaml;
using System.Buffers.Binary;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>
/// 元の Prefab と、インスタンスの上書きから、Hierarchy と Inspector に出すエンティティを作る。
/// 作ったエンティティは <see cref="EntityData.PrefabLink"/> を持ち、シーンを書くときに PrefabInstance のドキュメントに戻る。
/// </summary>
public static class PrefabInstanceBuilder
{
    /// <summary>
    /// 展開したエンティティの ID。インスタンスの fileID と、元の Prefab の中の GameObject の fileID だけで決まるので、
    /// 読むたびに同じになる。2 つの fileID をリトルエンディアンの 8 バイトずつ並べた 16 バイトの hash64 が下位 64 bit、
    /// その値をもう一度かき混ぜたものが上位 64 bit。
    /// </summary>
    public static EntityId EntityIdFor(long instanceFileId, long sourceFileId)
    {
        Span<byte> bytes = stackalloc byte[16];
        BinaryPrimitives.WriteInt64LittleEndian(bytes, instanceFileId);
        BinaryPrimitives.WriteInt64LittleEndian(bytes[8..], sourceFileId);
        var low = Hash64.Compute(bytes);
        return EntityId.Parse(Hash64.Mix64(low).ToString("x16") + low.ToString("x16"));
    }

    /// <summary>
    /// 根から深さ優先の順のエンティティを返す。根の親は null（置く場所は、呼ぶ側が決める）。
    /// 消したエンティティとその子孫、消したコンポーネントは出さない。足したコンポーネントと足した子は、呼ぶ側が付ける。
    /// 対象が無い、道筋が型情報に無い、値が読めない上書きは、当てずに一覧に残す（書くときに失わない）。
    /// エンティティの参照と、並びの要素の上書きは、当てない。
    /// </summary>
    public static IReadOnlyList<EntityData> Build(PrefabAsset prefab, PrefabInstanceData instance, SchemaDocument schema)
    {
        instance.Schema = schema;
        var ids = prefab.Entities.ToDictionary(entity => entity.Id, entity => EntityIdFor(instance.FileId, entity.Id.LowBits()));
        var dropped = new HashSet<EntityId>();
        var targets = new Dictionary<long, ComponentData>();
        var result = new List<EntityData>();
        foreach (var source in prefab.Entities)
        {
            // 根は消せない（消すなら、インスタンスごと消す）。
            if (source.Parent is { } sourceParent
                && (dropped.Contains(sourceParent) || instance.RemovedGameObjects.Contains(source.Id.LowBits())))
            {
                dropped.Add(source.Id);
                continue;
            }
            var components = new List<ComponentData>();
            foreach (var component in source.Components)
            {
                // 上書きの対象は、EntityInfo なら GameObject、ほかはコンポーネントのドキュメント。
                var required = component.TypeName is EntityInfoView.TypeName or "Transform";
                var fileId = component.TypeName == EntityInfoView.TypeName
                    ? source.Id.LowBits()
                    : SceneYaml.ComponentFileId(source.Id, component.TypeName);
                if (!required && instance.RemovedComponents.Contains(fileId))
                {
                    continue;
                }
                var copy = component.Clone();
                // Prefab の中のエンティティを指す参照を、展開したエンティティに付け替える。
                foreach (var (node, id) in EntityReferences(copy))
                {
                    if (ids.TryGetValue(id, out var mapped))
                    {
                        node["entity"] = mapped.ToString();
                    }
                }
                targets[fileId] = copy;
                components.Add(copy);
            }
            result.Add(new EntityData(ids[source.Id], source.Parent is { } parent ? ids[parent] : null, components)
            {
                PrefabLink = new PrefabLink(instance, source.Id),
            });
        }

        foreach (var modification in instance.Modifications)
        {
            if (targets.TryGetValue(modification.Target, out var data))
            {
                Apply(data, modification, schema);
            }
        }
        return result;
    }

    /// <summary>コンポーネントの値の中の、エンティティの参照（<c>{"entity": "..."}</c>）と、その先。</summary>
    internal static IEnumerable<(JsonObject Node, EntityId Id)> EntityReferences(ComponentData component)
    {
        return component.Values.Values.SelectMany(Walk);
    }

    private static IEnumerable<(JsonObject Node, EntityId Id)> Walk(JsonNode? node)
    {
        if (node is JsonObject reference)
        {
            if (reference["entity"] is JsonValue value && value.TryGetValue<string>(out var text) && EntityId.TryParse(text, out var id))
            {
                yield return (reference, id);
                yield break;
            }
            foreach (var found in reference.Select(pair => pair.Value).SelectMany(Walk))
            {
                yield return found;
            }
        }
        else if (node is JsonArray array)
        {
            foreach (var found in array.SelectMany(Walk))
            {
                yield return found;
            }
        }
    }

    /// <summary>上書きを 1 つ、コンポーネントの値に当てる。当てたら真（当てられない上書きは、呼ぶ側が残す）。</summary>
    internal static bool Apply(ComponentData data, PropertyModification modification, SchemaDocument schema)
    {
        var parts = modification.PropertyPath.Split('.', 2);
        var field = schema.FindComponent(data.TypeName)?.Fields.FirstOrDefault(candidate => SceneYaml.YamlName(candidate.Name) == parts[0]);
        if (field is null)
        {
            return false;
        }
        try
        {
            if (parts.Length == 2)
            {
                // ベクトルや色の 1 要素（m_LocalPosition.x）。ほかの要素は、元の Prefab の値のまま。
                var keys = PrefabOverrides.VectorKeys(field.FieldType);
                var index = Array.IndexOf(keys, parts[1]);
                if (index >= 0)
                {
                    var values = JsonVectors.Read(data.Get(field.Name), keys.Length, new float[keys.Length]);
                    values[index] = SceneYaml.ParseFloat(modification.Value);
                    data.Set(field.Name, JsonVectors.Write(values));
                    return true;
                }
            }
            else if (field.FieldType != "ref")
            {
                // 曲線、色の変化、構造体は、値の全体を 1 行の {...} で持つ。ほかの型は、文字列のまま 1 つの値として読む。
                var node = field.FieldType is "curve" or "gradient" or "struct"
                    ? ParseWholeValue(modification.Value)
                    : YamlNode.Scalar(modification.Value);
                data.Set(field.Name, SceneYaml.ParseValue(schema, field, node, []));
                return true;
            }
            else if (field.Reference?.Kind != ReferenceKind.Entity)
            {
                var reference = modification.ObjectReference;
                if (reference.Guid is not null)
                {
                    data.Set(field.Name, new JsonObject { ["guid"] = reference.Guid, ["fileID"] = reference.FileId });
                    return true;
                }
                else if (reference.FileId == 0)
                {
                    data.Set(field.Name, null);
                    return true;
                }
            }
        }
        catch (Exception exception) when (exception is FormatException or OverflowException or InvalidDataException or YamlException)
        {
            // 読めない値は当てない。上書きは一覧に残っているので、書くときに失わない。
            // 字句の誤りと構文の誤りは別の例外なので、共通の基底で捕まえる。逃すと、上書き 1 つでシーン全体が読めなくなる。
        }

        return false;
    }

    /// <summary>曲線、色の変化、構造体の上書きの値を読む。</summary>
    /// <exception cref="InvalidDataException">値が、1 行の 1 つの <c>{...}</c> ではないとき。</exception>
    private static YamlNode ParseWholeValue(string value)
    {
        // ランタイムは、改行のある値と、1 つの {...} ではない値を当てない。同じ値だけを当てて、エディタとランタイムの値をそろえる。
        if (!value.StartsWith('{') || value.Contains('\n'))
        {
            throw new InvalidDataException("上書きの値が、1 行の {...} ではない");
        }
        return YamlTree.Parse(value, rejectRemainder: true);
    }
}
