using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>すでにインスタンスのエンティティから Prefab を作るときの、作り方。</summary>
public enum PrefabCreateKind
{
    Cancel,
    Original,
    Variant,
}

/// <summary>「Original Prefab」か「Prefab Variant」かを聞く窓口（画面はダイアログ、テストは決まった答え）。</summary>
public interface IPrefabCreateChoice
{
    PrefabCreateKind Ask(string entityName);
}

/// <summary>
/// Hierarchy のエンティティと子孫から <c>.prefab</c> と <c>.meta</c> を作り、元のエンティティをそのインスタンスにする。
/// 展開したエンティティの ID は、インスタンスと Prefab の fileID で決まるので、元のエンティティは消して、同じ親の同じ位置に作り直す。
/// 外から中を指していた参照は、新しい ID に付け替える。中から外を指す参照は、Prefab に持てないので外す。
/// Undo は、シーンだけを元に戻す（作ったファイルは残す）。ファイルは、シーンを変える前に書き、書けなければ何も変えない。
/// 書いたファイルは <see cref="FileWritten"/> で知らせるので、ファイル監視が二重に取り込まない。UI スレッドだけで使う。
/// </summary>
public sealed class PrefabCreator(
    SceneDocument document, UndoStack undo, AssetDatabase database, SchemaDocument schema,
    IPrefabCreateChoice? choice = null, Action<string>? warn = null)
{
    private const string CommandName = "Create Prefab";
    private const string DefaultName = "New Prefab";
    private const string Extension = ".prefab";

    /// <summary>Variant のファイルの名前に、元の名前のあとへ付ける文字。</summary>
    public const string VariantSuffix = " Variant";

    /// <summary>ファイルを書いたとき（絶対パス）。</summary>
    public event Action<string>? FileWritten;

    /// <param name="entity">Prefab の根にするエンティティ。</param>
    /// <param name="folder">作るフォルダ（プロジェクトの根からの相対パス）。無ければ作る。</param>
    /// <returns>作った Prefab。断ったとき、取り消されたとき、書けなかったときは null。</returns>
    public CreatedAsset? CreateFromEntity(EntityData entity, string folder)
    {
        ArgumentNullException.ThrowIfNull(entity);
        return CreateFromEntities([entity.Id], folder) is [var created] ? created : null;
    }

    /// <summary>
    /// 選んだエンティティごとに 1 つの Prefab を作る（別の選んだものの子孫は、親の Prefab に入る）。まとめて 1 回の Undo で戻る。
    /// </summary>
    public IReadOnlyList<CreatedAsset> CreateFromEntities(IReadOnlyList<EntityId> ids, string folder)
    {
        ArgumentNullException.ThrowIfNull(ids);
        var created = new List<CreatedAsset>();
        var commands = new List<IUndoableCommand>();
        foreach (var id in HierarchyOrder.TopLevel(document, ids))
        {
            if (Prepare(document.Find(id)!, folder) is var (asset, command))
            {
                created.Add(asset);
                commands.Add(command);
            }
        }
        if (commands.Count > 0)
        {
            undo.Execute(commands.Count == 1 ? commands[0] : new CompositeCommand(CommandName, commands));
        }
        return created;
    }

    /// <summary>
    /// 元の Prefab のインスタンス 1 つだけを持つ Prefab（Variant）を作る。シーンは変えない。
    /// </summary>
    /// <param name="sourcePath">元の Prefab（プロジェクトの根からの相対パス）。</param>
    /// <param name="path">作るファイル。同じ名前があれば、番号を付ける。</param>
    /// <returns>作った Prefab。元の Prefab が読めないとき、書けなかったときは null。</returns>
    public CreatedAsset? CreateVariant(string sourcePath, string path)
    {
        var name = Path.GetFileNameWithoutExtension(path);
        try
        {
            if (!database.TryGetGuid(AssetDatabase.Normalize(sourcePath), out var guid)
                || PrefabSerializer.Loader(database, schema)(guid.ToString()) is not { } source)
            {
                warn?.Invoke($"{name}: 元の Prefab が無い: {sourcePath}");
                return null;
            }
            // 根ごと元の Prefab のインスタンスにして書く（ファイルには、PrefabInstance と上書きだけが残る）。
            var instance = new PrefabInstanceData(EntityId.NewId().LowBits(), guid.ToString());
            var text = PrefabSerializer.Write(new PrefabAsset(PrefabInstanceBuilder.Build(source, instance, schema)), schema, database);
            return WriteFile(Path.GetDirectoryName(AssetDatabase.Normalize(path)) ?? string.Empty, name, text);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or SceneYamlException)
        {
            warn?.Invoke($"{name}: Prefab Variant を作れなかった: {exception.Message}");
            return null;
        }
    }

    // ファイルを書き、シーンを変えるコマンドを作る（シーンはまだ変えない）。
    private (CreatedAsset Asset, IUndoableCommand Command)? Prepare(EntityData root, string folder)
    {
        var name = new EntityInfoView(root.FindComponent(EntityInfoView.TypeName)!).Name;
        var variant = false;
        if (root.PrefabLink is { } link)
        {
            if (root.Parent is { } parent && ReferenceEquals(document.Find(parent)?.PrefabLink?.Instance, link.Instance))
            {
                warn?.Invoke($"{name}: Prefab のインスタンスの中のエンティティからは、Prefab を作れない（インスタンスの根から作る）");
                return null;
            }
            switch (choice?.Ask(name) ?? PrefabCreateKind.Original)
            {
                case PrefabCreateKind.Cancel:
                    return null;
                case PrefabCreateKind.Variant:
                    variant = true;
                    break;
            }
        }

        var subtree = Subtree(document, root);
        var inside = subtree.Select(entity => entity.Id).ToHashSet();
        // 根が属するインスタンスは外す（新しい Prefab の根は、ほかの Prefab のインスタンスにならない）。
        // その下にある別のインスタンスは、結び付きと上書きごと写して、入れ子として残す。
        // Variant は、根のインスタンスも上書きごと残す（元の Prefab を引き継ぐ）。
        var text = PrefabSerializer.Write(
            new PrefabAsset(subtree.Select(entity => new EntityData(
                entity.Id, entity == root ? null : entity.Parent, entity.Components.Select(component => Detach(component, inside)))
            {
                PrefabLink = !variant && ReferenceEquals(entity.PrefabLink?.Instance, root.PrefabLink?.Instance) ? null : entity.PrefabLink,
            })),
            schema,
            database);
        // 書いたものを読み戻して展開する（シーンを読み直したときと、同じエンティティになる）。
        PrefabAsset prefab;
        try
        {
            prefab = PrefabSerializer.Read(text, schema, PrefabSerializer.Loader(database, schema), database);
        }
        catch (SceneYamlException exception)
        {
            // 入れ子の元の Prefab が無い。ファイルを書く前に断る。
            warn?.Invoke($"{name}: Prefab を作れなかった: {exception.Message}");
            return null;
        }
        CreatedAsset asset;
        try
        {
            asset = WriteFile(folder, variant ? name + VariantSuffix : name, text);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            warn?.Invoke($"{name}: Prefab を書けなかった: {exception.Message}");
            return null;
        }
        var instance = new PrefabInstanceData(EntityId.NewId().LowBits(), asset.Guid.ToString());
        return (asset, new LinkCommand(document, root.Id, PrefabInstanceBuilder.Build(prefab, instance, schema)));
    }

    private CreatedAsset WriteFile(string folder, string entityName, string text)
    {
        var folderPath = AssetDatabase.Normalize(folder).TrimEnd('/');
        var directory = database.FullPath(folderPath);
        var baseName = string.Join('_', entityName.Split(Path.GetInvalidFileNameChars())).Trim();
        var unique = AssetNaming.MakeUnique(directory, baseName.Length == 0 ? DefaultName : baseName, Extension);
        var path = folderPath + "/" + unique + Extension;
        var full = database.FullPath(path);
        Directory.CreateDirectory(directory);
        File.WriteAllText(full, text);
        FileWritten?.Invoke(full);
        database.Track(path);   // .meta を書く
        return database.TryGetGuid(path, out var guid)
            ? new CreatedAsset(path, guid)
            : throw new IOException($"{path} を GUID の表に載せられなかった");
    }

    // 根から深さ優先（親が先、兄弟は並びの順）。
    private static List<EntityData> Subtree(SceneDocument document, EntityData root)
    {
        var result = new List<EntityData>();
        var pending = new Stack<EntityData>([root]);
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

    // 写しを作り、Prefab の外を指す参照を外す（外のエンティティは Prefab のファイルに無いので、残すと読めない）。
    private static ComponentData Detach(ComponentData source, HashSet<EntityId> inside)
    {
        var copy = source.Clone();
        foreach (var (node, _) in PrefabInstanceBuilder.EntityReferences(copy).Where(reference => !inside.Contains(reference.Id)).ToList())
        {
            if (node.Parent is null)
            {
                copy.Set(copy.Values.First(pair => ReferenceEquals(pair.Value, node)).Key, null);
            }
            else
            {
                node.ReplaceWith<JsonNode?>(null);
            }
        }
        return copy;
    }

    /// <summary>元の部分木を消して、展開したインスタンスを同じ場所に作る。Undo は、同じ ID とつながりで元の部分木を作り直す。</summary>
    [EditorCommand("Prefab.Link")]
    private sealed class LinkCommand(SceneDocument document, EntityId root, IReadOnlyList<EntityData> built) : IUndoableCommand
    {
        private List<Saved>? _saved;
        private List<Repointed> _repointed = [];

        public string Name => CommandName;

        /// <exception cref="KeyNotFoundException">エンティティが無い。</exception>
        public void Do()
        {
            var rootData = document.Find(root) ?? throw new KeyNotFoundException($"エンティティが無い: {root}");
            // 写しは Do のたびに取り直す（Redo の前の状態は、Undo で戻した状態と同じ）。
            var saved = Subtree(document, rootData).ConvertAll(entity => new Saved(
                entity.Id, entity.Parent, IndexOf(entity), [.. entity.Components.Select(component => component.Clone())], entity.PrefabLink));
            // 元の ID から展開後の ID を引く（Prefab の fileID は、元の ID の下位 64 bit）。
            var created = built.ToDictionary(entity => entity.PrefabLink!.Source.LowBits(), entity => entity.Id);
            var ids = saved.ToDictionary(entity => entity.Id, entity => created[entity.Id.LowBits()]);
            var repointed = FindReferences(ids);

            using var group = document.BeginChangeGroup();
            document.DestroyEntity(root);
            foreach (var entity in built)
            {
                // 根は元の場所へ。子は、親が先、兄弟は並びの順に来るので、末尾に足していけば元の並びになる。
                document.CreateEntity(
                    entity.Id, entity.Parent ?? saved[0].Parent, entity.Parent is null ? saved[0].Index : int.MaxValue,
                    entity.Components.Select(component => component.Clone())).PrefabLink = entity.PrefabLink;
            }
            foreach (var reference in repointed)
            {
                document.SetFields(reference.Owner, reference.TypeName, reference.After);
            }
            _saved = saved;
            _repointed = repointed;
        }

        public void Undo()
        {
            if (_saved is null)
            {
                throw new InvalidOperationException("Do の前に Undo はできない");
            }
            using var group = document.BeginChangeGroup();
            document.DestroyEntity(built[0].Id);
            foreach (var entity in _saved)
            {
                document.CreateEntity(entity.Id, entity.Parent, entity.Index, entity.Components.Select(component => component.Clone()))
                    .PrefabLink = entity.Link;
            }
            foreach (var reference in _repointed)
            {
                document.SetFields(reference.Owner, reference.TypeName, reference.Before);
            }
        }

        private int IndexOf(EntityData entity)
        {
            var siblings = entity.Parent is { } parent ? document.Find(parent)!.Children : document.Roots;
            return siblings.ToList().IndexOf(entity.Id);
        }

        // 部分木の外のコンポーネントが、部分木の中を指しているフィールド（付け替える前と後の値）。
        private List<Repointed> FindReferences(Dictionary<EntityId, EntityId> ids)
        {
            var result = new List<Repointed>();
            foreach (var entity in document.Entities().Where(entity => !ids.ContainsKey(entity.Id)))
            {
                foreach (var component in entity.Components)
                {
                    var copy = component.Clone();
                    var found = false;
                    foreach (var (node, id) in PrefabInstanceBuilder.EntityReferences(copy))
                    {
                        if (ids.TryGetValue(id, out var mapped))
                        {
                            node["entity"] = mapped.ToString();
                            found = true;
                        }
                    }
                    if (!found)
                    {
                        continue;
                    }
                    var changed = copy.Values.Keys.Where(field => !JsonNode.DeepEquals(copy.Get(field), component.Get(field))).ToList();
                    result.Add(new Repointed(
                        entity.Id, component.TypeName,
                        [.. changed.Select(field => (field, component.Get(field)?.DeepClone()))],
                        [.. changed.Select(field => (field, copy.Get(field)))]));
                }
            }
            return result;
        }

        private sealed record Saved(EntityId Id, EntityId? Parent, int Index, List<ComponentData> Components, PrefabLink? Link);

        private sealed record Repointed(
            EntityId Owner, string TypeName, List<(string Path, JsonNode? Value)> Before, List<(string Path, JsonNode? Value)> After);
    }
}
