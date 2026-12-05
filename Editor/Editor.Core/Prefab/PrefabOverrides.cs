using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>
/// Prefab のインスタンスの上書きの記録。インスタンスの中のエンティティを編集するコマンドが、データを書く前に呼ぶ。
/// 値の上書きは <see cref="PrefabInstanceData.Modifications"/>（Unity と同じ道筋。ベクトルと色は要素ごと）、
/// コンポーネントの追加と削除は <see cref="PrefabInstanceData.AddedComponents"/> と <see cref="PrefabInstanceData.RemovedComponents"/> に入れる。
/// 元の Prefab と同じ値に戻しても、上書きは消さない。下に足した子は、書くときにエンティティの親子から求めるので、ここでは記録しない。
/// </summary>
public static class PrefabOverrides
{
    /// <summary>
    /// フィールドが上書きされているか（ベクトルと色は、要素のどれかが上書きなら真）。インスタンスの中のエンティティでなければ偽。
    /// </summary>
    /// <param name="fieldName">型情報のフィールド名（<c>localPosition</c>）。</param>
    public static bool IsOverridden(EntityData entity, string typeName, string fieldName)
    {
        if (entity.PrefabLink is not { } link)
        {
            return false;
        }
        var target = Target(link, typeName);
        var name = SceneYaml.YamlName(fieldName);
        return link.Instance.Modifications.Any(modification => modification.Target == target
            && (modification.PropertyPath == name || modification.PropertyPath.StartsWith(name + ".", StringComparison.Ordinal)));
    }

    /// <summary>インスタンスに足したコンポーネントか（元の Prefab には無い）。</summary>
    public static bool IsAddedComponent(EntityData entity, string typeName)
    {
        return entity.PrefabLink is { } link && link.Instance.AddedComponents.Contains(new AddedComponent(link.SourceFileId, typeName));
    }

    /// <summary>下に足した子か（親はインスタンスの中のエンティティで、自分はそのインスタンスに属さない）。</summary>
    public static bool IsAddedChild(EntityData entity, EntityData? parent)
    {
        return parent?.PrefabLink is { } link && !ReferenceEquals(entity.PrefabLink?.Instance, link.Instance);
    }

    /// <summary>ベクトルと色の要素の名前（道筋の終わり。<c>m_LocalPosition.x</c> の x）。ほかの型は空。</summary>
    internal static string[] VectorKeys(string fieldType)
    {
        return fieldType switch
        {
            "vec2" => ["x", "y"],
            "vec3" => ["x", "y", "z"],
            "vec4" or "quat" => ["x", "y", "z", "w"],
            "color" => ["r", "g", "b", "a"],
            _ => [],
        };
    }

    /// <summary>
    /// 値の変更 1 つを上書きに入れる（同じ対象の同じ道筋があれば、値を入れ替える）。インスタンスの中のエンティティでない、
    /// インスタンスに足したコンポーネント（中身ごと書く）、型情報に無いフィールドは、何もしない。
    /// ベクトルと色をまとめて変えたときは、値が変わった要素だけを入れる。
    /// 並びとその要素、エンティティの参照は、読むときに当てられないので入れない。
    /// </summary>
    /// <param name="path"><c>SceneDocument.SetFields</c> と同じ道（<c>localPosition</c>、<c>localPosition.0</c>）。</param>
    /// <param name="before">変える前の値。分からなければ null（すべての要素を入れる）。</param>
    internal static void Record(EntityData entity, string typeName, string path, JsonNode? before, JsonNode? after)
    {
        if (entity.PrefabLink is not { } link || link.Instance.Schema is not { } schema || IsAddedComponent(entity, typeName))
        {
            return;
        }
        var segments = path.Split(['.', '[', ']'], StringSplitOptions.RemoveEmptyEntries);
        var field = segments.Length == 0
            ? null
            : schema.FindComponent(typeName)?.Fields.FirstOrDefault(candidate => candidate.Name == segments[0]);
        if (field is null)
        {
            return;
        }
        var instance = link.Instance;
        var target = Target(link, typeName);
        var name = SceneYaml.YamlName(field.Name);
        var keys = VectorKeys(field.FieldType);
        if (keys.Length > 0)
        {
            if (segments.Length == 1)
            {
                for (var index = 0; index < keys.Length; index++)
                {
                    if (TryElement(after, index, out var value) && !(TryElement(before, index, out var old) && old == value))
                    {
                        Set(instance, new PropertyModification(target, $"{name}.{keys[index]}", FloatText.Shortest((float)value)));
                    }
                }
            }
            else if (segments.Length == 2 && int.TryParse(segments[1], out var index) && index >= 0 && index < keys.Length
                && SchemaValueCheck.TryGetNumber(after, out var value))
            {
                Set(instance, new PropertyModification(target, $"{name}.{keys[index]}", FloatText.Shortest((float)value)));
            }
            return;
        }
        if (segments.Length != 1)
        {
            return;
        }
        switch (field.FieldType)
        {
            case "list":
                return;
            case "ref":
                if (Reference(field, after) is { } reference)
                {
                    Set(instance, new PropertyModification(target, name, string.Empty, reference));
                }
                return;
            case "string":
                // 引用符は、書くときに付ける。
                if (after is JsonValue text && text.TryGetValue<string>(out var content))
                {
                    Set(instance, new PropertyModification(target, name, content));
                }
                return;
            default:
                try
                {
                    Set(instance, new PropertyModification(target, name, SceneYaml.FormatValue(schema, typeName, field, after)));
                }
                catch (SceneYamlException)
                {
                    // ファイルに書けない値（型情報に無い enum の名前など）は、シーンの保存も断る。上書きには入れない。
                }
                return;
        }
    }

    /// <summary>コンポーネントを足したことを入れる。インスタンスの中のエンティティでなければ、何もしない。</summary>
    internal static void RecordComponentAdded(EntityData entity, string typeName)
    {
        if (entity.PrefabLink is { } link && !IsAddedComponent(entity, typeName))
        {
            link.Instance.AddedComponents.Add(new AddedComponent(link.SourceFileId, typeName));
        }
    }

    /// <summary>
    /// コンポーネントを外したことを入れる。インスタンスに足したものなら、足した記録を消す。元の Prefab のものなら、消した一覧に入れる。
    /// </summary>
    internal static void RecordComponentRemoved(EntityData entity, string typeName)
    {
        if (entity.PrefabLink is not { } link || link.Instance.AddedComponents.Remove(new AddedComponent(link.SourceFileId, typeName)))
        {
            return;
        }
        var target = Target(link, typeName);
        if (!link.Instance.RemovedComponents.Contains(target))
        {
            link.Instance.RemovedComponents.Add(target);
        }
    }

    /// <summary>
    /// 上書きを入れてから、データを変える（データの変更の通知を受ける側が、新しい上書きを読める）。データの変更が失敗したら、上書きを元に戻す。
    /// </summary>
    /// <returns>変える前の上書き（Undo で <see cref="Snapshot.Restore"/>）。インスタンスの中のエンティティでなければ null。</returns>
    internal static Snapshot? Track(EntityData? entity, Action<EntityData> record, Action change)
    {
        var snapshot = entity?.PrefabLink is { } link ? new Snapshot(link.Instance) : null;
        if (snapshot is null)
        {
            change();
            return null;
        }
        record(entity!);
        try
        {
            change();
        }
        catch
        {
            snapshot.Restore();
            throw;
        }
        return snapshot;
    }

    /// <summary>上書きの対象の fileID。EntityInfo は GameObject、ほかはコンポーネントのドキュメント（展開するときの決め方と同じ）。</summary>
    internal static long Target(PrefabLink link, string typeName)
    {
        return typeName == EntityInfoView.TypeName ? link.SourceFileId : SceneYaml.ComponentFileId(link.Source, typeName);
    }

    internal static void Set(PrefabInstanceData instance, PropertyModification modification)
    {
        var index = instance.Modifications.FindIndex(
            existing => existing.Target == modification.Target && existing.PropertyPath == modification.PropertyPath);
        if (index >= 0)
        {
            instance.Modifications[index] = modification;
        }
        else
        {
            instance.Modifications.Add(modification);
        }
    }

    private static bool TryElement(JsonNode? vector, int index, out double value)
    {
        value = 0;
        return vector is JsonArray array && index < array.Count && SchemaValueCheck.TryGetNumber(array[index], out value);
    }

    // アセットの参照だけ（null は「参照なし」）。エンティティの参照と、形の違う値は null を返す（入れない）。
    private static PrefabObjectReference? Reference(FieldSchema field, JsonNode? value)
    {
        if (field.Reference is not { } info || info.Kind == ReferenceKind.Entity)
        {
            return null;
        }
        if (value is null)
        {
            return default(PrefabObjectReference);
        }
        return value is JsonObject reference && reference["guid"] is JsonValue guid && guid.TryGetValue<string>(out var text)
            && SchemaValueCheck.TryGetNumber(reference["fileID"], out var fileId)
            ? new PrefabObjectReference((long)fileId, text, SceneYaml.YamlAssetTypes.Contains(info.AssetType) ? 2 : 3)
            : null;
    }

    /// <summary>ある時点のインスタンスの上書き（値、足したコンポーネント、消したコンポーネント）の写し。</summary>
    internal sealed class Snapshot
    {
        private readonly PrefabInstanceData _instance;
        private readonly PropertyModification[] _modifications;
        private readonly AddedComponent[] _addedComponents;
        private readonly long[] _removedComponents;
        private readonly long[] _removedGameObjects;

        public Snapshot(PrefabInstanceData instance)
        {
            _instance = instance;
            _modifications = [.. instance.Modifications];
            _addedComponents = [.. instance.AddedComponents];
            _removedComponents = [.. instance.RemovedComponents];
            _removedGameObjects = [.. instance.RemovedGameObjects];
        }

        /// <summary>インスタンスの上書きを、写しを取ったときの中身に戻す。</summary>
        public void Restore()
        {
            _instance.Modifications.Clear();
            _instance.Modifications.AddRange(_modifications);
            _instance.AddedComponents.Clear();
            _instance.AddedComponents.AddRange(_addedComponents);
            _instance.RemovedComponents.Clear();
            _instance.RemovedComponents.AddRange(_removedComponents);
            _instance.RemovedGameObjects.Clear();
            _instance.RemovedGameObjects.AddRange(_removedGameObjects);
        }
    }
}
