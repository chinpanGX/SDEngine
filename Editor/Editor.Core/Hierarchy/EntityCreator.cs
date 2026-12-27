using System.Numerics;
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
        var command = new CreateEntityCommand(document, EntityId.NewId(), target, name ?? template.Name, components);
        return new EntityCreation(command.Id, canvas is null ? command : new CompositeCommand(command.Name, [canvas, command]));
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
