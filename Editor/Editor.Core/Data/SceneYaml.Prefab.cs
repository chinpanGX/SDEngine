using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Data;

// シーンの中の Prefab のインスタンス（クラス ID 1001 の PrefabInstance と、stripped のドキュメント）の読み書き。
public static partial class SceneYaml
{
    private const int PrefabInstanceClassId = 1001;

    // .prefab の本体を指す参照の、決まった fileID（Unity と同じ値）。
    private const long PrefabAssetFileId = 100100000;

    // ---- 書く ----

    /// <summary>書かれるコンポーネント（普通のエンティティのものと、インスタンスに足したもの）が指すエンティティ。</summary>
    private static HashSet<EntityId> ReferencedEntities(SceneDocument scene)
    {
        var result = new HashSet<EntityId>();
        foreach (var entity in scene.Entities())
        {
            var written = entity.PrefabLink is { } link
                ? entity.Components.Where(component => link.Instance.AddedComponents.Contains(new(link.SourceFileId, component.TypeName)))
                : entity.Components;
            result.UnionWith(written.SelectMany(PrefabInstanceBuilder.EntityReferences).Select(reference => reference.Id));
        }
        return result;
    }

    /// <summary>
    /// インスタンスのエンティティを、PrefabInstance のドキュメント 1 つに戻す。中のエンティティの GameObject は書かない。
    /// stripped のドキュメントは、外から指されるものだけを書く: 足したコンポーネントを持つか参照の先になる GameObject と、
    /// 親を持つ根か、下に子を足した Transform。fileID は、展開したエンティティの ID から、普通のエンティティと同じ決め方で作る
    /// （外のエンティティの m_Father、m_Children、参照が、そのまま合う）。
    /// </summary>
    /// <param name="members">同じインスタンスのエンティティ。深さ優先の順で、先頭が根。</param>
    private static void WritePrefabInstance(
        StringBuilder builder, IReadOnlyList<EntityData> members, HashSet<EntityId> referenced, SchemaDocument schema,
        Scripts.ScriptTypeMap? scripts)
    {
        var root = members[0];
        var instance = root.PrefabLink!.Instance;
        var memberIds = members.Select(member => member.Id).ToHashSet();

        // Prefab を指す参照の type は、Unity と同じ 3（読むときは type を見ないので、2 で書かれた前のファイルも読める）。
        string Source(long fileId)
        {
            return string.Create(CultureInfo.InvariantCulture, $"{{fileID: {fileId}, guid: {instance.SourcePrefab}, type: 3}}");
        }

        // 下に足した子（同じインスタンスに属さない子）と、外から指される Transform。
        var addedObjects = new List<string>();
        var strippedTransforms = new HashSet<EntityId>();
        if (root.Parent is not null)
        {
            strippedTransforms.Add(root.Id);
        }
        foreach (var member in members)
        {
            for (var index = 0; index < member.Children.Count; index++)
            {
                var child = member.Children[index];
                if (memberIds.Contains(child))
                {
                    continue;
                }
                var target = Source(ComponentFileId(member.PrefabLink!.Source, TransformType));
                addedObjects.Add(string.Create(
                    CultureInfo.InvariantCulture,
                    $"targetCorrespondingSourceObject: {target}\n      insertIndex: {index}\n      addedObject: {{fileID: {ComponentFileId(child, TransformType)}}}"));
                strippedTransforms.Add(member.Id);
            }
        }

        // 足したコンポーネント。足した先か、コンポーネントが無くなっていれば、書かない。
        var addedComponents = new List<string>();
        var addedDocuments = new List<(EntityData Owner, ComponentData Component)>();
        foreach (var added in instance.AddedComponents)
        {
            var owner = members.FirstOrDefault(member => member.PrefabLink!.SourceFileId == added.Target);
            if (owner?.FindComponent(added.TypeName) is not { } component)
            {
                continue;
            }
            addedComponents.Add(string.Create(
                CultureInfo.InvariantCulture,
                $"targetCorrespondingSourceObject: {Source(added.Target)}\n      insertIndex: -1\n      addedObject: {{fileID: {ComponentFileId(owner.Id, added.TypeName)}}}"));
            addedDocuments.Add((owner, component));
        }

        var father = root.Parent is { } parent ? ComponentFileId(parent, TransformType) : 0;
        builder.Append(CultureInfo.InvariantCulture, $"--- !u!{PrefabInstanceClassId} &{instance.FileId}\n");
        builder.Append("PrefabInstance:\n  serializedVersion: 2\n  m_Modification:\n    serializedVersion: 3\n");
        builder.Append(CultureInfo.InvariantCulture, $"    m_TransformParent: {{fileID: {father}}}\n");
        AppendItems(builder, "m_Modifications", instance.Modifications.Select(modification =>
            $"target: {Source(modification.Target)}\n      propertyPath: {modification.PropertyPath}\n"
            + $"      value: {YamlTree.Quote(modification.Value)}\n      objectReference: {FormatObjectReference(modification.ObjectReference)}"));
        AppendItems(builder, "m_RemovedComponents", instance.RemovedComponents.Select(Source));
        AppendItems(builder, "m_RemovedGameObjects", instance.RemovedGameObjects.Select(Source));
        AppendItems(builder, "m_AddedGameObjects", addedObjects);
        AppendItems(builder, "m_AddedComponents", addedComponents);
        builder.Append("  m_SourcePrefab: ").Append(Source(PrefabAssetFileId)).Append('\n');

        void AppendStripped(int classId, long fileId, string topKey, long sourceFileId)
        {
            builder.Append(CultureInfo.InvariantCulture, $"--- !u!{classId} &{fileId} stripped\n");
            builder.Append(topKey).Append(":\n  m_CorrespondingSourceObject: ").Append(Source(sourceFileId)).Append('\n');
            builder.Append(CultureInfo.InvariantCulture, $"  m_PrefabInstance: {{fileID: {instance.FileId}}}\n  m_PrefabAsset: {{fileID: 0}}\n");
        }

        foreach (var member in members)
        {
            var link = member.PrefabLink!;
            if (referenced.Contains(member.Id) || addedDocuments.Any(added => added.Owner == member))
            {
                AppendStripped(GameObjectClassId, member.Id.LowBits(), "GameObject", link.SourceFileId);
            }
            if (strippedTransforms.Contains(member.Id))
            {
                AppendStripped(
                    TransformClassId, ComponentFileId(member.Id, TransformType), "Transform", ComponentFileId(link.Source, TransformType));
            }
        }
        foreach (var (owner, component) in addedDocuments)
        {
            WriteComponent(builder, owner, component, schema, scripts);
        }
    }

    private static void AppendItems(StringBuilder builder, string key, IEnumerable<string> items)
    {
        var start = builder.Length;
        foreach (var item in items)
        {
            builder.Append("    - ").Append(item).Append('\n');
        }
        builder.Insert(start, builder.Length == start ? $"    {key}: []\n" : $"    {key}:\n");
    }

    private static string FormatObjectReference(PrefabObjectReference reference)
    {
        return reference.Guid is null
            ? string.Create(CultureInfo.InvariantCulture, $"{{fileID: {reference.FileId}}}")
            : string.Create(CultureInfo.InvariantCulture, $"{{fileID: {reference.FileId}, guid: {reference.Guid}, type: {reference.Type}}}");
    }

    // ---- 読む ----

    /// <summary>
    /// PrefabInstance のドキュメントを、元の Prefab の中身と上書きから、エンティティに展開する。
    /// stripped の GameObject と Transform の fileID は、展開したエンティティの別名として表に足す
    /// （外のエンティティの m_GameObject、m_Father、m_Children、参照を、普通のエンティティと同じ道で読める）。
    /// </summary>
    /// <exception cref="SceneYamlException">元の Prefab が引けない、形が違う、stripped が指す中身が無い。</exception>
    private static Dictionary<Document, List<ReadEntity>> ExpandInstances(
        List<Document> documents, SchemaDocument schema, Func<string, PrefabAsset?>? prefabs,
        Dictionary<long, EntityId> guids, Dictionary<long, EntityId> transformOwner)
    {
        var result = new Dictionary<Document, List<ReadEntity>>();
        // インスタンスの fileID ごとの、元の Prefab の中の fileID（GameObject と Transform）から、展開したエンティティを引く表。
        var bySource = new Dictionary<long, Dictionary<long, ReadEntity>>();
        foreach (var document in documents.Where(document => document.ClassId == PrefabInstanceClassId))
        {
            var modification = document.Body.Get("m_Modification")
                ?? throw new SceneYamlException("PrefabInstance の m_Modification が無い", document.Line);
            var guid = document.Body.Get("m_SourcePrefab")?.GetText("guid")
                ?? throw new SceneYamlException("PrefabInstance の m_SourcePrefab に guid が無い", document.Line);
            // 元の Prefab が無いと、中身を作れず、stripped が指す先も決まらない。上書きを失わないよう、読むのをやめる。
            var prefab = prefabs?.Invoke(guid)
                ?? throw new SceneYamlException($"PrefabInstance の元の Prefab が見つからない: {guid}", document.Line);

            var instance = new PrefabInstanceData(document.FileId, guid);
            foreach (var item in Items(modification, "m_Modifications"))
            {
                var reference = item.Get("objectReference");
                instance.Modifications.Add(new PropertyModification(
                    FileIdOf(item, "target", document),
                    item.GetText("propertyPath") ?? throw new SceneYamlException("上書きの propertyPath が無い", document.Line),
                    item.GetText("value") ?? string.Empty,
                    reference is not null && TryFileId(reference, out var referenceFileId)
                        ? new PrefabObjectReference(
                            referenceFileId, reference.GetText("guid"),
                            int.TryParse(reference.GetText("type"), NumberStyles.None, CultureInfo.InvariantCulture, out var type) ? type : 0)
                        : default));
            }
            instance.RemovedComponents.AddRange(Items(modification, "m_RemovedComponents").Select(item => FileIdOf(item, document)));
            instance.RemovedGameObjects.AddRange(Items(modification, "m_RemovedGameObjects").Select(item => FileIdOf(item, document)));

            var built = PrefabInstanceBuilder.Build(prefab, instance, schema);
            var children = built.ToLookup(entity => entity.Parent);
            var members = new List<ReadEntity>();
            var sources = new Dictionary<long, ReadEntity>();
            foreach (var entity in built)
            {
                var link = entity.PrefabLink!;
                var member = new ReadEntity(entity.Id, entity.FindComponent(EntityInfoType) ?? ComponentData.CreateDefault(schema, EntityInfoType))
                {
                    Link = link,
                    TransformFileId = ComponentFileId(entity.Id, TransformType),
                    Father = entity.Parent is { } parent ? ComponentFileId(parent, TransformType) : FileIdOf(modification, "m_TransformParent", document),
                    Children = [.. children[entity.Id].Select(child => ComponentFileId(child.Id, TransformType))],
                };
                foreach (var component in entity.Components.Where(component => component.TypeName != EntityInfoType))
                {
                    member.ByFileId[ComponentFileId(entity.Id, component.TypeName)] = component;
                }
                transformOwner[member.TransformFileId] = entity.Id;
                sources[link.SourceFileId] = member;
                sources[ComponentFileId(link.Source, TransformType)] = member;
                members.Add(member);
            }

            // 下に足した子を、足した位置に入れる。書くときに前から順に並べているので、順に入れると元の並びになる。
            foreach (var item in Items(modification, "m_AddedGameObjects"))
            {
                if (!sources.TryGetValue(FileIdOf(item, "targetCorrespondingSourceObject", document), out var target))
                {
                    throw new SceneYamlException("m_AddedGameObjects の足した先が、元の Prefab に無い", document.Line);
                }
                var list = target.Children.ToList();
                var at = int.TryParse(item.GetText("insertIndex"), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var index)
                    && index >= 0 && index < list.Count ? index : list.Count;
                list.Insert(at, FileIdOf(item, "addedObject", document));
                target.Children = [.. list];
            }

            if (!bySource.TryAdd(document.FileId, sources))
            {
                throw new SceneYamlException($"fileID が重なっている: {document.FileId}", document.Line);
            }
            result[document] = members;
        }

        foreach (var document in documents.Where(document => document.Stripped && document.ClassId is GameObjectClassId or TransformClassId))
        {
            if (!bySource.TryGetValue(FileIdOf(document.Body, "m_PrefabInstance", document), out var sources)
                || !sources.TryGetValue(FileIdOf(document.Body, "m_CorrespondingSourceObject", document), out var member))
            {
                throw new SceneYamlException("stripped のドキュメントが指す、インスタンスの中身が無い", document.Line);
            }
            (document.ClassId == GameObjectClassId ? guids : transformOwner)[document.FileId] = member.Id;
        }
        return result;
    }

    private static IEnumerable<YamlNode> Items(YamlNode map, string key)
    {
        return map.Get(key) is { Kind: YamlNodeKind.Seq } list ? list.Items : [];
    }

    private static long FileIdOf(YamlNode map, string key, Document document)
    {
        return map.Get(key) is { } node
            ? FileIdOf(node, document)
            : throw new SceneYamlException($"{key} が無い", document.Line);
    }

    private static long FileIdOf(YamlNode node, Document document)
    {
        return TryFileId(node, out var id) ? id : throw new SceneYamlException("{fileID: ...} の形でない", document.Line);
    }
}
