using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>作るエンティティの ID と、まだ実行していないコマンド。Canvas を一緒に作るときも、ID は項目のエンティティを指す。</summary>
public readonly record struct EntityCreation(EntityId Id, IUndoableCommand Command);

/// <summary>
/// 作成メニューと CLI が共通で使う、親の決め方とコマンドの組み立て。
/// </summary>
public static class EntityCreator
{
    /// <summary>
    /// 親を決めて、1 回の Undo になるコマンドを作る。Canvas の要る項目は、候補（<paramref name="parent"/>、無ければ <paramref name="selected"/>）が
    /// Canvas の子孫ならその子、そうでなければシーンの最初の Canvas の子にする。Canvas が無ければ、Canvas も作る。
    /// </summary>
    /// <param name="parent">親にするエンティティ。シーンに無ければ、無いものとして扱う。</param>
    /// <param name="name">Undo の表示名だけに使う。null なら項目の名前。エンティティの名前は変わらない。</param>
    /// <param name="position">決まった親を受けて、<c>localPosition</c> を返す。null なら既定値のまま。</param>
    /// <param name="prefabRoot">編集中の Prefab の根。Prefab は根が 1 つでないと保存できないので、親の決まらない Canvas をここに置く。</param>
    public static EntityCreation Build(
        SceneDocument document, SchemaDocument schema, EntityTemplate template, EntityId? parent, EntityId? selected = null,
        string? name = null, Func<EntityId?, Vector3>? position = null, EntityId? prefabRoot = null)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(schema);
        ArgumentNullException.ThrowIfNull(template);
        var target = parent is { } given && document.Contains(given) ? parent : null;
        CreateEntityCommand? canvas = null;
        if (template.NeedsCanvas)
        {
            var candidate = target ?? selected;
            target = IsInCanvas(document, candidate) ? candidate : FirstCanvas(document);
            if (target is null)
            {
                var canvasTemplate = EntityTemplates.Get("Canvas");
                canvas = new CreateEntityCommand(document, EntityId.NewId(), prefabRoot, canvasTemplate.Name, canvasTemplate.Build(schema));
                target = canvas.Id;
            }
        }
        else if (template.IsUi)
        {
            target ??= prefabRoot;
        }

        var components = template.Build(schema);
        if (position is not null && components.FirstOrDefault(component => component.TypeName == TransformView.TypeName) is { } transform)
        {
            new TransformView(transform).LocalPosition = position(target);
        }
        // ID を 1 回だけ発番し、参照を入れてから、コマンドを作る（コマンドは、受けたコンポーネントの写しを持つ）。
        // ID と参照はコマンドの中にあるので、Redo でも同じになる。
        var parts = new List<Part> { new("", EntityId.NewId(), target, name ?? template.Name, components) };
        CollectParts(schema, parts[0].Id, template.Children ?? [], parts);
        foreach (var reference in template.References ?? [])
        {
            var from = parts.First(part => part.Key == reference.From).Components.First(component => component.TypeName == reference.Component);
            from.Set(reference.Field, new JsonObject { ["entity"] = parts.First(part => part.Key == reference.To).Id.ToString() });
        }
        var creations = parts.Select(part => new CreateEntityCommand(document, part.Id, part.Parent, part.Name, part.Components)).ToList();
        // 親は、いつも子より先に作る。
        List<IUndoableCommand> commands = canvas is null ? [.. creations] : [canvas, .. creations];
        return new EntityCreation(parts[0].Id, commands.Count == 1 ? commands[0] : new CompositeCommand(creations[0].Name, commands));
    }

    private sealed record Part(string Key, EntityId Id, EntityId? Parent, string Name, IReadOnlyList<ComponentData> Components);

    // 親、その子孫、次の兄弟の順に並べる。
    private static void CollectParts(SchemaDocument schema, EntityId parent, IReadOnlyList<EntityPart> children, List<Part> parts)
    {
        foreach (var child in children)
        {
            var part = new Part(child.Key, EntityId.NewId(), parent, child.Name, child.Build(schema));
            parts.Add(part);
            CollectParts(schema, part.Id, child.Children, parts);
        }
    }

    private static bool IsInCanvas(SceneDocument document, EntityId? id)
    {
        while (id is { } current && document.Find(current) is { } entity)
        {
            if (entity.FindComponent("Canvas") is not null)
            {
                return true;
            }
            id = entity.Parent;
        }
        return false;
    }

    private static EntityId? FirstCanvas(SceneDocument document)
    {
        return document.Entities().FirstOrDefault(entity => entity.FindComponent("Canvas") is not null)?.Id;
    }
}
