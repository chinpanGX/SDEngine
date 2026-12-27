using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>
/// Prefab のインスタンスの上書きを、元の Prefab のファイルに書く（Apply）か、捨てて元の Prefab の値に戻す（Revert）。
/// Apply は、開いているシーンにある、同じ Prefab のほかのインスタンスも作り直す。どちらも Undo 1 回で戻る。
/// </summary>
/// <param name="document">開いているシーン。</param>
/// <param name="undo">Undo の履歴。</param>
/// <param name="database">GUID から Prefab のファイルを引く。</param>
/// <param name="schema">コンポーネントの型情報。</param>
/// <param name="warn">できなかった理由を出す先。無くてもよい。</param>
public sealed class PrefabApplyRevert(
    SceneDocument document, UndoStack undo, AssetDatabase database, SchemaDocument schema, Action<string>? warn = null)
{
    /// <summary>Prefab のファイルを書いたとき（絶対パス）。自分で書いた変更を、外からの変更と区別するのに使う。</summary>
    public event Action<string>? FileWritten;

    /// <summary>上書きの記録を変えたとき（Apply、Revert、その Undo と Redo）。値が変わらなくても起きる。</summary>
    public event Action? Changed;

    /// <summary>プロパティ 1 つの上書きを、元の Prefab に書く。書いたら真。</summary>
    /// <param name="entity">インスタンスのエンティティ。</param>
    /// <param name="typeName">コンポーネントの型。</param>
    /// <param name="fieldName">フィールドの名前（型情報の名前）。</param>
    /// <param name="targetPrefab">Apply 先の Prefab の GUID。null は、インスタンスの元の Prefab。</param>
    public bool ApplyProperty(EntityId entity, string typeName, string fieldName, string? targetPrefab = null)
    {
        return Run(entity, true, targetPrefab, link => PickComponent(link, typeName, fieldName));
    }

    /// <summary>プロパティ 1 つの上書きを捨てる。捨てたら真。</summary>
    public bool RevertProperty(EntityId entity, string typeName, string fieldName)
    {
        return Run(entity, false, null, link => PickComponent(link, typeName, fieldName));
    }

    /// <summary>
    /// 複数の道筋（<c>anchoredPosition.x</c> のような要素も可）の上書きを、1 回の操作で元の Prefab に書く。書いたら真。
    /// </summary>
    public bool ApplyProperties(EntityId entity, string typeName, IReadOnlyList<string> fieldNames)
    {
        return Run(entity, true, null, link => PickProperties(link, typeName, fieldNames));
    }

    /// <summary>複数の道筋の上書きを、1 回の操作で捨てる。捨てたら真。</summary>
    public bool RevertProperties(EntityId entity, string typeName, IReadOnlyList<string> fieldNames)
    {
        return Run(entity, false, null, link => PickProperties(link, typeName, fieldNames));
    }

    /// <summary>コンポーネント 1 つの上書き（値、足した、消した）を、元の Prefab に書く。書いたら真。</summary>
    public bool ApplyComponent(EntityId entity, string typeName, string? targetPrefab = null)
    {
        return Run(entity, true, targetPrefab, link => PickComponent(link, typeName, null));
    }

    /// <summary>コンポーネント 1 つの上書きを捨てる。捨てたら真。</summary>
    public bool RevertComponent(EntityId entity, string typeName)
    {
        return Run(entity, false, null, link => PickComponent(link, typeName, null));
    }

    /// <summary>インスタンスに足した子のエンティティを、元の Prefab に入れる。入れたら真。</summary>
    public bool ApplyAddedEntity(EntityId child, string? targetPrefab = null)
    {
        return AddedParent(child) is { } parent && Run(parent, true, targetPrefab, _ => PickChild(child));
    }

    /// <summary>インスタンスに足した子のエンティティを消す。消したら真。</summary>
    public bool RevertAddedEntity(EntityId child)
    {
        return AddedParent(child) is { } parent && Run(parent, false, null, _ => PickChild(child));
    }

    /// <summary>インスタンスの全部の上書きを、元の Prefab に書く。書いたら真。</summary>
    public bool ApplyAll(EntityId member, string? targetPrefab = null)
    {
        return Run(member, true, targetPrefab, PickAll);
    }

    /// <summary>インスタンスの全部の上書きを捨てる。捨てたら真。</summary>
    public bool RevertAll(EntityId member)
    {
        return Run(member, false, null, PickAll);
    }

    /// <summary>元の Prefab を読む（上書きの一覧の、元の値に使う）。読めなければ null。</summary>
    public PrefabAsset? Load(string guid)
    {
        return Read(guid)?.Prefab;
    }

    private bool Run(EntityId member, bool apply, string? targetPrefab, Func<PrefabLink, Pick> choose)
    {
        if (document.Find(member)?.PrefabLink is not { } link)
        {
            return false;
        }

        var instance = link.Instance;
        if (targetPrefab is not null && targetPrefab != instance.SourcePrefab)
        {
            warn?.Invoke("Apply できない: Apply 先に選べるのは、インスタンスの元の Prefab だけ");
            return false;
        }

        var pick = choose(link);
        if (pick.IsEmpty || Read(instance.SourcePrefab) is not { } loaded)
        {
            return false;
        }

        var (fullPath, text, prefab) = loaded;
        var rootFileId = prefab.Root.Id.LowBits();

        // Apply は、同じ Prefab のほかのインスタンスにも反映する。Revert は、そのインスタンスだけ。
        var instances = apply
            ? document.Entities().Select(entity => entity.PrefabLink?.Instance).OfType<PrefabInstanceData>()
                .Where(other => other.SourcePrefab == instance.SourcePrefab).Distinct().ToList()
            : [instance];
        var targets = instances
            .Select(other => (Instance: other, Root: PrefabInstanceBuilder.EntityIdFor(other.FileId, rootFileId)))
            .Where(target => document.Contains(target.Root))
            .ToList();
        if (targets.All(target => !ReferenceEquals(target.Instance, instance)))
        {
            return false;
        }

        var before = new State(
            apply ? fullPath : null,
            apply ? text : null,
            targets.Select(target => new InstanceState(target.Root, new PrefabOverrides.Snapshot(target.Instance), Capture(target.Root))).ToList());

        string? newText = null;
        if (apply)
        {
            WriteInto(prefab, instance, pick);
            if (pick.IsEmpty)
            {
                return false;
            }

            // 書いた文字列から読み直す（足したエンティティの ID が、ファイルに残る形になる）。
            newText = PrefabSerializer.Write(new PrefabAsset(prefab.Document.Entities()), schema, database);
            prefab = PrefabSerializer.Read(newText, schema, PrefabSerializer.Loader(database, schema), database);
        }

        instance.Modifications.RemoveAll(pick.Modifications.Contains);
        instance.AddedComponents.RemoveAll(pick.AddedComponents.Contains);
        instance.RemovedComponents.RemoveAll(pick.RemovedComponents.Contains);
        instance.RemovedGameObjects.RemoveAll(pick.RemovedGameObjects.Contains);

        var expanded = new List<InstanceState>();
        foreach (var (other, root) in targets)
        {
            var entities = Expand(prefab, other, root, ReferenceEquals(other, instance) ? pick : null);
            expanded.Add(new InstanceState(root, new PrefabOverrides.Snapshot(other), entities));
        }

        var after = new State(apply ? fullPath : null, newText, expanded);
        if (!Restore(after))
        {
            foreach (var state in before.Instances)
            {
                state.Overrides.Restore();
            }

            return false;
        }

        undo.Push(new SwapCommand(this, apply ? "Apply to Prefab" : "Revert Prefab Overrides", before, after));
        return true;
    }

    private static Pick PickComponent(PrefabLink link, string typeName, string? fieldName)
    {
        var instance = link.Instance;
        var target = PrefabOverrides.Target(link, typeName);
        var pick = new Pick();
        if (fieldName is not null)
        {
            // ベクトルの要素ごとの上書きも、同じプロパティに入れる。
            var name = SceneYaml.YamlName(fieldName);
            pick.Modifications.AddRange(instance.Modifications.Where(modification => modification.Target == target
                && (modification.PropertyPath == name || modification.PropertyPath.StartsWith(name + ".", StringComparison.Ordinal))));
            return pick;
        }

        var added = new AddedComponent(link.SourceFileId, typeName);
        pick.Modifications.AddRange(instance.Modifications.Where(modification => modification.Target == target));
        pick.AddedComponents.AddRange(instance.AddedComponents.Where(component => component == added));
        pick.RemovedComponents.AddRange(instance.RemovedComponents.Where(removed => removed == target));
        return pick;
    }

    private static Pick PickProperties(PrefabLink link, string typeName, IReadOnlyList<string> fieldNames)
    {
        var pick = new Pick();
        // 道筋が重なっても（フィールドと、その要素）、同じ上書きは 1 回だけ入れる。
        pick.Modifications.AddRange(
            fieldNames.SelectMany(fieldName => PickComponent(link, typeName, fieldName).Modifications).Distinct());
        return pick;
    }

    private static Pick PickChild(EntityId child)
    {
        var pick = new Pick();
        pick.AddedChildren.Add(child);
        return pick;
    }

    private Pick PickAll(PrefabLink link)
    {
        var instance = link.Instance;
        var pick = new Pick();
        pick.Modifications.AddRange(instance.Modifications);
        pick.AddedComponents.AddRange(instance.AddedComponents);
        pick.RemovedComponents.AddRange(instance.RemovedComponents);
        pick.RemovedGameObjects.AddRange(instance.RemovedGameObjects);
        pick.AddedChildren.AddRange(document.Entities()
            .Where(entity => ReferenceEquals(entity.PrefabLink?.Instance, instance))
            .SelectMany(entity => entity.Children)
            .Where(child => !ReferenceEquals(document.Find(child)?.PrefabLink?.Instance, instance)));
        return pick;
    }

    private EntityId? AddedParent(EntityId child)
    {
        return document.Find(child) is { Parent: { } parent } entity && PrefabOverrides.IsAddedChild(entity, document.Find(parent))
            ? parent
            : null;
    }

    private (string FullPath, string Text, PrefabAsset Prefab)? Read(string guid)
    {
        if (!AssetGuid.TryParse(guid, out var id) || !database.TryGetPath(id, out var path))
        {
            warn?.Invoke($"Prefab を読めない: プロジェクトに無い（{guid}）");
            return null;
        }

        try
        {
            var fullPath = database.FullPath(path);
            var text = File.ReadAllText(fullPath);
            return (fullPath, text, PrefabSerializer.Read(text, schema, PrefabSerializer.Loader(database, schema), database));
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or SceneYamlException)
        {
            warn?.Invoke($"Prefab を読めない（{path}）: {exception.Message}");
            return null;
        }
    }

    // 選んだ上書きを、読んだ Prefab に当てる。当てられなかったものは選んだ中から外す（インスタンスに残る）。
    private void WriteInto(PrefabAsset prefab, PrefabInstanceData instance, Pick pick)
    {
        var target = prefab.Document;
        var byFileId = prefab.Entities.ToDictionary(entity => entity.Id.LowBits());
        var toPrefab = prefab.Entities.ToDictionary(
            entity => PrefabInstanceBuilder.EntityIdFor(instance.FileId, entity.Id.LowBits()), entity => entity.Id);
        var components = new Dictionary<long, (EntityData Entity, ComponentData Data)>();
        foreach (var entity in prefab.Entities)
        {
            foreach (var component in entity.Components)
            {
                var fileId = component.TypeName == EntityInfoView.TypeName
                    ? entity.Id.LowBits()
                    : SceneYaml.ComponentFileId(entity.Id, component.TypeName);
                components[fileId] = (entity, component);
            }
        }

        // 入れ子の Prefab の中の足す・消すは、中のインスタンスの上書きになる。ここでは入れずに、インスタンスに残す。
        var kept = pick.RemovedComponents.RemoveAll(
                removed => components.TryGetValue(removed, out var found) && found.Entity.PrefabLink is not null)
            + pick.RemovedGameObjects.RemoveAll(removed => byFileId.TryGetValue(removed, out var gone) && gone.PrefabLink is not null)
            + pick.AddedComponents.RemoveAll(added => byFileId.TryGetValue(added.Target, out var owner) && owner.PrefabLink is not null);
        if (kept > 0)
        {
            warn?.Invoke("Apply できない: 入れ子の Prefab の中のコンポーネントとエンティティの足す・消すは、外の Prefab に入れられない");
        }

        pick.Modifications.RemoveAll(modification =>
        {
            if (!components.TryGetValue(modification.Target, out var found)
                || !PrefabInstanceBuilder.Apply(found.Data, modification, schema))
            {
                return true;
            }

            // 入れ子の中のエンティティの値は、中のインスタンスの上書きとして書かれる（値を当てるだけでは、書くときに消える）。
            // 外の Prefab で足したコンポーネントは、中身ごと外のファイルにあるので、当てた値がそのまま書かれる。
            if (found.Entity.PrefabLink is { } inner && !inner.Instance.AddedComponents.Any(
                    added => added.Target == inner.SourceFileId && added.TypeName == found.Data.TypeName))
            {
                PrefabOverrides.Set(
                    inner.Instance, modification with { Target = PrefabOverrides.Target(inner, found.Data.TypeName) });
            }

            return false;
        });

        foreach (var removed in pick.RemovedComponents)
        {
            // Transform と名前は、どのエンティティにも要る。
            if (components.TryGetValue(removed, out var found)
                && found.Data.TypeName is not (TransformView.TypeName or EntityInfoView.TypeName))
            {
                target.RemoveComponent(found.Entity.Id, found.Data.TypeName);
            }
        }

        foreach (var removed in pick.RemovedGameObjects)
        {
            if (byFileId.TryGetValue(removed, out var gone) && gone.Parent is not null && target.Contains(gone.Id))
            {
                target.DestroyEntity(gone.Id);
            }
        }

        // 足した子の ID を先に決める（足したコンポーネントと子どうしの参照を、Prefab の中の ID に付け替えるため）。
        var subtrees = new List<List<EntityData>>();
        foreach (var child in pick.AddedChildren.ToList())
        {
            var subtree = document.Find(child) is { } root ? Subtree(root) : [];
            var nested = subtree.Any(entity => entity.PrefabLink is not null);
            if (nested)
            {
                warn?.Invoke("Apply できない: ほかの Prefab のインスタンスを含む子は、元の Prefab に入れられない");
            }

            if (nested || subtree.Count == 0 || subtree[0].Parent is not { } parent
                || !toPrefab.TryGetValue(parent, out var prefabParent) || !target.Contains(prefabParent))
            {
                pick.AddedChildren.Remove(child);
                continue;
            }

            foreach (var entity in subtree)
            {
                toPrefab[entity.Id] = EntityId.NewId();
            }

            subtrees.Add(subtree);
        }

        foreach (var added in pick.AddedComponents.ToList())
        {
            var component = document.Find(PrefabInstanceBuilder.EntityIdFor(instance.FileId, added.Target))?.FindComponent(added.TypeName);
            if (component is null || !byFileId.TryGetValue(added.Target, out var owner) || !target.Contains(owner.Id)
                || owner.FindComponent(added.TypeName) is not null)
            {
                pick.AddedComponents.Remove(added);
                continue;
            }

            target.AddComponent(owner.Id, Remap(component.Clone(), toPrefab));
        }

        foreach (var entity in subtrees.SelectMany(subtree => subtree))
        {
            target.CreateEntity(
                toPrefab[entity.Id],
                toPrefab[entity.Parent!.Value],
                int.MaxValue,
                entity.Components.Select(component => Remap(component.Clone(), toPrefab)));
        }
    }

    private static ComponentData Remap(ComponentData component, Dictionary<EntityId, EntityId> ids)
    {
        foreach (var (node, id) in PrefabInstanceBuilder.EntityReferences(component).ToList())
        {
            if (ids.TryGetValue(id, out var mapped))
            {
                node["entity"] = mapped.ToString();
            }
        }

        return component;
    }

    // インスタンスを、今の Prefab と残った上書きから作り直した形。インスタンスに足した子は、選んだもの以外をそのまま残す。
    private List<Saved> Expand(PrefabAsset prefab, PrefabInstanceData instance, EntityId root, Pick? pick)
    {
        var built = PrefabInstanceBuilder.Build(prefab, instance, schema);
        var byId = built.ToDictionary(entity => entity.Id);
        var gone = new HashSet<EntityId>(pick?.AddedChildren ?? []);
        var saved = new List<Saved>();
        foreach (var entity in Subtree(document.Find(root)!))
        {
            var isMember = ReferenceEquals(entity.PrefabLink?.Instance, instance);
            if (gone.Contains(entity.Id) || (entity.Parent is { } parent && gone.Contains(parent)) || (isMember && !byId.ContainsKey(entity.Id)))
            {
                gone.Add(entity.Id);
                continue;
            }

            saved.Add(isMember
                ? new Saved(entity.Id, entity.Parent, IndexOf(entity), Merge(entity, byId[entity.Id], instance, pick), entity.PrefabLink)
                : Capture(entity));
        }

        var kept = saved.Select(state => state.Id).ToHashSet();
        foreach (var source in built)
        {
            // Prefab に増えたエンティティ。親の末尾に足す。
            if (!kept.Contains(source.Id) && source.Parent is { } parent && kept.Contains(parent))
            {
                saved.Add(new Saved(source.Id, parent, int.MaxValue, source.Components.Select(component => component.Clone()).ToList(), source.PrefabLink));
                kept.Add(source.Id);
            }
        }

        return saved;
    }

    private List<ComponentData> Merge(EntityData entity, EntityData source, PrefabInstanceData instance, Pick? pick)
    {
        var components = new List<ComponentData>();
        foreach (var built in source.Components)
        {
            var copy = built.Clone();
            if (entity.FindComponent(copy.TypeName) is { } current && schema.FindComponent(copy.TypeName) is { } componentSchema)
            {
                // 並びとエンティティの参照は、上書きに記録しない。元の Prefab の値にすると失うので、今の値を残す。
                foreach (var field in componentSchema.Fields)
                {
                    if ((field.FieldType == "list" || field.Reference?.Kind == ReferenceKind.Entity)
                        && current.Values.TryGetValue(field.Name, out var value))
                    {
                        copy.Set(field.Name, value?.DeepClone());
                    }
                }
            }

            components.Add(copy);
        }

        var sourceFileId = entity.PrefabLink!.SourceFileId;
        foreach (var current in entity.Components)
        {
            var added = new AddedComponent(sourceFileId, current.TypeName);
            if (components.Any(component => component.TypeName == current.TypeName))
            {
                // 元の Prefab が同じ型を持った。足した記録は要らない。
                instance.AddedComponents.Remove(added);
            }
            else if (instance.AddedComponents.Contains(added) && pick?.AddedComponents.Contains(added) != true)
            {
                components.Add(current.Clone());
            }
        }

        return components;
    }

    private List<Saved> Capture(EntityId root)
    {
        return Subtree(document.Find(root)!).Select(Capture).ToList();
    }

    private Saved Capture(EntityData entity)
    {
        return new Saved(
            entity.Id, entity.Parent, IndexOf(entity), entity.Components.Select(component => component.Clone()).ToList(), entity.PrefabLink);
    }

    // シーンのインスタンスを、その場で保存した形に合わせる（残るエンティティの ID と選択を変えない）。
    private void Sync(EntityId root, List<Saved> saved)
    {
        var keep = saved.Select(state => state.Id).ToHashSet();
        if (document.Find(root) is { } current)
        {
            foreach (var entity in Subtree(current).Where(entity => !keep.Contains(entity.Id)))
            {
                if (document.Contains(entity.Id))
                {
                    document.DestroyEntity(entity.Id);
                }
            }
        }

        foreach (var state in saved)
        {
            if (document.Find(state.Id) is not { } entity)
            {
                if (state.Parent is not { } parent || document.Contains(parent))
                {
                    var created = document.CreateEntity(state.Id, state.Parent, state.Index, state.Components.Select(component => component.Clone()));
                    created.PrefabLink = state.Link;
                }

                continue;
            }

            var extras = entity.Components.Select(component => component.TypeName)
                .Where(type => state.Components.All(component => component.TypeName != type)).ToList();
            foreach (var type in extras)
            {
                document.RemoveComponent(entity.Id, type);
            }

            for (var index = 0; index < state.Components.Count; index++)
            {
                var want = state.Components[index];
                if (entity.FindComponent(want.TypeName) is not { } have)
                {
                    document.AddComponent(entity.Id, want.Clone(), index);
                    continue;
                }

                var changed = want.Values
                    .Where(pair => have.Values.TryGetValue(pair.Key, out var value) && !JsonNode.DeepEquals(pair.Value, value))
                    .Select(pair => (Path: pair.Key, Value: pair.Value?.DeepClone()))
                    .ToList();
                if (changed.Count > 0)
                {
                    document.SetFields(entity.Id, want.TypeName, changed);
                }
            }
        }
    }

    // Prefab のファイルが書けないときは、何も変えない（シーンとファイルが食い違わないように、先に書く）。
    private bool Restore(State state)
    {
        if (state.FullPath is not null && state.Text is not null)
        {
            try
            {
                File.WriteAllText(state.FullPath, state.Text);
            }
            catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
            {
                warn?.Invoke($"Prefab を書けない（{state.FullPath}）: {exception.Message}");
                return false;
            }

            FileWritten?.Invoke(state.FullPath);
        }

        using (document.BeginChangeGroup())
        {
            foreach (var instance in state.Instances)
            {
                Sync(instance.Root, instance.Entities);
                instance.Overrides.Restore();
            }
        }

        Changed?.Invoke();
        return true;
    }

    private List<EntityData> Subtree(EntityData root)
    {
        var result = new List<EntityData>();
        var pending = new Stack<EntityData>();
        pending.Push(root);
        while (pending.Count > 0)
        {
            var entity = pending.Pop();
            result.Add(entity);
            foreach (var child in entity.Children.Reverse())
            {
                pending.Push(document.Find(child)!);
            }
        }

        return result;
    }

    private int IndexOf(EntityData entity)
    {
        var siblings = entity.Parent is { } parent ? document.Find(parent)!.Children : document.Roots;
        return siblings.ToList().IndexOf(entity.Id);
    }

    // Apply か Revert で選んだ上書き。
    private sealed class Pick
    {
        public List<PropertyModification> Modifications { get; } = [];

        public List<AddedComponent> AddedComponents { get; } = [];

        public List<long> RemovedComponents { get; } = [];

        public List<long> RemovedGameObjects { get; } = [];

        public List<EntityId> AddedChildren { get; } = [];

        public bool IsEmpty =>
            Modifications.Count + AddedComponents.Count + RemovedComponents.Count + RemovedGameObjects.Count + AddedChildren.Count == 0;
    }

    private sealed record Saved(EntityId Id, EntityId? Parent, int Index, List<ComponentData> Components, PrefabLink? Link);

    private sealed record InstanceState(EntityId Root, PrefabOverrides.Snapshot Overrides, List<Saved> Entities);

    // Prefab のファイルの文字列（Revert は null）と、作り直したインスタンスの形。Undo と Redo は、これを入れ替える。
    private sealed record State(string? FullPath, string? Text, List<InstanceState> Instances);

    [EditorCommand("Prefab.Swap")]
    private sealed class SwapCommand(PrefabApplyRevert owner, string name, State before, State after) : IUndoableCommand
    {
        public string Name => name;

        public void Do()
        {
            _ = owner.Restore(after);
        }

        public void Undo()
        {
            _ = owner.Restore(before);
        }
    }
}
